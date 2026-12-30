#include "pads.h"

#include <windows.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "kerosene_addon.h"

namespace sp::pads {
namespace {

constexpr uint16_t kSony = 0x054C, kDualSense = 0x0CE6, kEdge = 0x0DF2, kDualShock[] = {0x05C4, 0x09CC, 0x0BA0};
bool dualSense(uint16_t product) { return product == kDualSense || product == kEdge; }
bool known(uint16_t product) { return dualSense(product) || std::find(std::begin(kDualShock), std::end(kDualShock), product) != std::end(kDualShock); }

struct Shared {
    std::mutex lock;
    Pad pad;  // under the lock
    std::thread thread;
    HANDLE stop = nullptr;
};
Shared& shared() {
    static Shared* s = new Shared;  // never destroyed: the thread may still be there when the game exits
    return *s;
}

class SonyPad {
public:
    ~SonyPad() { close(); }
    bool open() const { return file_ != INVALID_HANDLE_VALUE; }
    void find() {
        GUID hid;
        HidD_GetHidGuid(&hid);
        const HDEVINFO all = SetupDiGetClassDevsW(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (all == INVALID_HANDLE_VALUE) return;
        SP_DEVICE_INTERFACE_DATA one = {};
        one.cbSize = sizeof one;
        for (DWORD i = 0; !open() && SetupDiEnumDeviceInterfaces(all, nullptr, &hid, i, &one); i++) {
            alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) unsigned char room[2048];
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(room);
            detail->cbSize = sizeof *detail;
            if (!SetupDiGetDeviceInterfaceDetailW(all, &one, detail, sizeof room, nullptr, nullptr)) continue;
            std::wstring path = detail->DevicePath;
            std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (path.find(L"054c") != std::wstring::npos) tryOpen(detail->DevicePath);  // nobody else's devices are opened
        }
        SetupDiDestroyDeviceInfoList(all);
    }
    HANDLE event() const { return ready_; }
    // After the event: the report that came. FALSE: the pad is gone, or it wasn't one.
    bool take(Pad& pad) {
        DWORD got = 0;
        const bool ok = GetOverlappedResult(file_, &wait_, &got, FALSE) != FALSE;
        const bool good = ok && parse(report_.data(), got, product_, pad);
        if (!ok || !ask()) close();
        return good;
    }

private:
    void tryOpen(const wchar_t* path) {
        file_ = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (!open()) return;
        HIDD_ATTRIBUTES about = {};
        about.Size = sizeof about;
        PHIDP_PREPARSED_DATA data = nullptr;
        HIDP_CAPS caps = {};
        bool good = HidD_GetAttributes(file_, &about) && about.VendorID == kSony && known(about.ProductID) && HidD_GetPreparsedData(file_, &data);
        if (good) good = HidP_GetCaps(data, &caps) == HIDP_STATUS_SUCCESS && caps.UsagePage == 1 && caps.Usage == 5 && caps.InputReportByteLength >= 10;
        if (data) HidD_FreePreparsedData(data);
        if (good && !ready_) ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        product_ = about.ProductID;
        report_.assign(caps.InputReportByteLength, 0);
        if (!good || !ready_ || !ask()) close();
    }
    bool ask() {
        wait_ = {};
        wait_.hEvent = ready_;
        ResetEvent(ready_);
        return ReadFile(file_, report_.data(), static_cast<DWORD>(report_.size()), nullptr, &wait_) || GetLastError() == ERROR_IO_PENDING;
    }
    void close() {
        if (open()) {
            DWORD got = 0;
            if (CancelIoEx(file_, &wait_)) GetOverlappedResult(file_, &wait_, &got, TRUE);  // Windows is done with report_
            CloseHandle(file_);
        }
        file_ = INVALID_HANDLE_VALUE;
        if (ready_) CloseHandle(ready_);
        ready_ = nullptr;
    }
    HANDLE file_ = INVALID_HANDLE_VALUE, ready_ = nullptr;
    OVERLAPPED wait_{};
    uint16_t product_ = 0;
    std::vector<uint8_t> report_;
};

void fromXInput(const XINPUT_GAMEPAD& x, Pad& pad) {
    const auto stick = [](SHORT v) { return std::max(-1.0f, static_cast<float>(v) / 32767); };
    pad = {};
    pad.connected = true;
    pad.buttons = x.wButtons & 0xF3FFu;
    pad.lx = stick(x.sThumbLX), pad.ly = stick(x.sThumbLY), pad.rx = stick(x.sThumbRX), pad.ry = stick(x.sThumbRY);
    pad.lt = static_cast<float>(x.bLeftTrigger) / 255, pad.rt = static_cast<float>(x.bRightTrigger) / 255;
    finish(pad);
}

void run() {
    using Get = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    // Windows' own, by its whole path: VODKA has one with the same name, which may show a PlayStation pad as an Xbox one.
    wchar_t path[MAX_PATH] = {};
    const UINT length = GetSystemDirectoryW(path, MAX_PATH - 20);
    const HMODULE library = length ? LoadLibraryW((std::wstring(path, length) + L"\\xinput1_4.dll").c_str()) : nullptr;
    const Get get = library ? reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(library, "XInputGetState"))) : nullptr;
    const HANDLE stop = shared().stop;
    {
        SonyPad sony;
        Pad all[5];  // four of XInput's, and Sony's
        int last = 4;
        ULONGLONG look = 0, sonyHeard = 0, sonyTouched = 0;
        for (;;) {
            const HANDLE events[] = {stop, sony.event()};
            const DWORD why = WaitForMultipleObjects(sony.open() ? 2 : 1, events, FALSE, 8);
            if (why == WAIT_OBJECT_0 || why == WAIT_FAILED) break;
            const ULONGLONG t = GetTickCount64();
            const bool search = t >= look;  // asking for a pad that isn't there is slow: every two seconds
            if (search) look = t + 2000;
            const auto put = [&](int i, const Pad& pad) {
                const bool used = touched(all[i], pad);
                if (used && i == 4) sonyTouched = t;
                // Steam and DS4Windows show a PlayStation pad a second time, as an Xbox one: the real one goes first
                if ((used && (i == 4 || !all[4].connected || t - sonyTouched > 200)) || !all[last].connected) last = i;
                all[i] = pad;
            };
            if (why == WAIT_OBJECT_0 + 1) {
                if (Pad pad; sony.take(pad)) put(4, pad), sonyHeard = t;
            }
            if (!sony.open() && search) sony.find(), sonyHeard = t;
            if (all[4].connected && (!sony.open() || t - sonyHeard > 1000)) all[4] = {};
            for (DWORD i = 0; get && i < 4; i++) {
                if (!all[i].connected && !search) continue;
                XINPUT_STATE state = {};
                if (get(i, &state) != ERROR_SUCCESS) { all[i] = {}; continue; }
                Pad pad;
                fromXInput(state.Gamepad, pad);
                put(static_cast<int>(i), pad);
            }
            for (int i = 0; i < 5 && !all[last].connected; i++)
                if (all[i].connected) last = i;
            const std::lock_guard<std::mutex> hold(shared().lock);
            shared().pad = all[last];
        }
    }
    if (library) FreeLibrary(library);
    const std::lock_guard<std::mutex> hold(shared().lock);
    shared().pad = {};
}

float play(float v) {
    constexpr float kPlay = 0.15f;
    const float size = std::fabs(v);
    return size <= kPlay ? 0 : std::copysign(std::min(1.0f, (size - kPlay) / (1 - kPlay)), v);
}

// A crash in a controller's driver would be the game's: without the pad, the keyboard goes on.
void forget() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    shared().pad = Pad();
}
void guardedRun() {
    __try {
        run();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        forget();  // its last buttons would stay pressed
    }
}
}  // namespace

void finish(Pad& pad) {
    pad.lx = play(pad.lx), pad.ly = play(pad.ly), pad.rx = play(pad.rx), pad.ry = play(pad.ry);
    if (pad.lt > 0.3f) pad.buttons |= KEROSENE_PAD_LT;
    if (pad.rt > 0.3f) pad.buttons |= KEROSENE_PAD_RT;
}

bool touched(const Pad& a, const Pad& b) {
    const auto pushed = [](const Pad& p) { return std::max({std::fabs(p.lx), std::fabs(p.ly), std::fabs(p.rx), std::fabs(p.ry)}) > 0.4f; };
    return b.connected && ((b.buttons & ~a.buttons) || (pushed(b) && !pushed(a)));
}

bool parse(const uint8_t* r, size_t size, uint16_t product, Pad& pad) {
    // Where the sticks, the triggers and the buttons are. Over Bluetooth both pads start with a short report laid out
    // like the DualShock's, and go over to a long one when a game asks for it.
    size_t sticks = 1, triggers = 8, buttons = 5;
    if (size < 10) return false;
    if (dualSense(product)) {
        if (r[0] == 0x31) sticks = 2, triggers = 6, buttons = 9;
        else if (r[0] != 0x01) return false;
        else if (size == 64) triggers = 5, buttons = 8;  // by cable
    } else {
        if (r[0] == 0x11) sticks = 3, triggers = 10, buttons = 7;
        else if (r[0] != 0x01) return false;
    }
    if (size < std::max(triggers + 2, buttons + 3)) return false;
    const auto stick = [](uint8_t v) { return std::clamp((static_cast<float>(v) - 127.5f) / 127.5f, -1.0f, 1.0f); };
    pad = {};
    pad.connected = pad.sony = true;
    pad.lx = stick(r[sticks]), pad.ly = -stick(r[sticks + 1]), pad.rx = stick(r[sticks + 2]), pad.ry = -stick(r[sticks + 3]);
    pad.lt = static_cast<float>(r[triggers]) / 255, pad.rt = static_cast<float>(r[triggers + 1]) / 255;
    constexpr uint32_t up = KEROSENE_PAD_UP, down = KEROSENE_PAD_DOWN, left = KEROSENE_PAD_LEFT, right = KEROSENE_PAD_RIGHT;
    constexpr uint32_t round[] = {up, up | right, right, right | down, down, down | left, left, left | up};
    if (const int way = r[buttons] & 15; way < 8) pad.buttons |= round[way];
    constexpr struct { int byte; uint8_t bit; uint32_t button; } map[] = {
        {0, 0x10, KEROSENE_PAD_X}, {0, 0x20, KEROSENE_PAD_A}, {0, 0x40, KEROSENE_PAD_B}, {0, 0x80, KEROSENE_PAD_Y},
        {1, 0x01, KEROSENE_PAD_LB}, {1, 0x02, KEROSENE_PAD_RB}, {1, 0x10, KEROSENE_PAD_BACK}, {1, 0x20, KEROSENE_PAD_START},
        {1, 0x40, KEROSENE_PAD_L3}, {1, 0x80, KEROSENE_PAD_R3}};
    for (const auto& m : map)
        if (r[buttons + static_cast<size_t>(m.byte)] & m.bit) pad.buttons |= m.button;
    finish(pad);
    return true;
}

void start() {
    Shared& s = shared();
    if (s.thread.joinable()) return;
    if (!s.stop) s.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s.stop) return;
    ResetEvent(s.stop);
    try {
        s.thread = std::thread(guardedRun);
    } catch (const std::system_error&) {
    }
}
void stop() {
    Shared& s = shared();
    if (!s.thread.joinable()) return;
    SetEvent(s.stop);
    if (WaitForSingleObject(s.thread.native_handle(), 200) == WAIT_OBJECT_0) s.thread.join();
    else {  // still in here: the file has to stay loaded
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&guardedRun), &self);
        s.thread.detach();
    }
}
Pad now() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    return shared().pad;
}

}  // namespace sp::pads
