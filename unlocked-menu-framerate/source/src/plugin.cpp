// FLIBZY's Unlocked Menu Framerate: no FPS cap while the pause menu or the map is open. Story mode, build 1.0.2.1 only.
// No menu and no settings, as the user wishes: it works while it is installed.
// The game holds the scripts in its menus, so a thread of the mod's own looks and changes the cap, with VODKA's own function (see cap.h).
#include <atomic>
#include <cstdio>
#include <utility>

#include "main.h"
#include "cap.h"

#include <tlhelp32.h>

#define MOD_VERSION "1.0"

namespace mf {
namespace {

HMODULE g_module;
std::atomic<bool> g_leaving{false};
HANDLE g_stop = nullptr;

void say(const char* text) {
    char line[300];
    snprintf(line, sizeof line, "[Unlocked Menu Framerate] %s", text);
    logLine(line);
}
// ---------- The game: whether a menu is open. Read only ----------
constexpr uint32_t kBuild = 0x6AF783D4;                                         // the PE time stamp of 1.0.2.1
constexpr uintptr_t kPause = 0x7446278;                                         // seen rising with the pause menu (Vice Speedometer)
constexpr uintptr_t kStep = 0x6849844;                                          // float: the least step of the game's clock. Seen 1/30 with F10 at 30, 1/120 at 120
constexpr uintptr_t kOthers[] = {0x9848C01, 0xABBE2E0, 0xABBE2E1, 0x9E2FF10};  // said to go with menus too: only written down, to learn what they are
uintptr_t g_game = 0;
template <typename T>
bool get(uintptr_t at, T& out) {
    SIZE_T read = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &read) && read == sizeof out;
}
uintptr_t findGame() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (all == INVALID_HANDLE_VALUE) return 0;
    uintptr_t found = 0;
    MODULEENTRY32W m = {};
    m.dwSize = sizeof m;
    for (BOOL more = Module32FirstW(all, &m); more && !found; more = Module32NextW(all, &m)) {
        const auto base = reinterpret_cast<uintptr_t>(m.modBaseAddr);
        uint32_t header = 0, stamp = 0;
        if (m.modBaseSize > 0xABBEECC && get(base + 0x3C, header) && header < 0x1000 && get(base + header + 8, stamp) && stamp == kBuild) found = base;
    }
    CloseHandle(all);
    return found;
}
bool menuOpen() {
    uint8_t flag = 0;
    return get(g_game + kPause, flag) && flag;
}
bool readStep(float& v) { return get(g_game + kStep, v); }
bool writeStep(float v) {
    __try {
        *reinterpret_cast<volatile float*>(g_game + kStep) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Only a page of the game's data that can be written to anyway: its protection is never changed
bool stepThere() {
    MEMORY_BASIC_INFORMATION m = {};
    return VirtualQuery(reinterpret_cast<const void*>(g_game + kStep), &m, sizeof m) && m.State == MEM_COMMIT && (m.Protect & 0xFF) == PAGE_READWRITE && !(m.Protect & PAGE_GUARD);
}
uint32_t others() {
    uint32_t bits = 0;
    uint8_t flag = 0;
    for (int i = 0; i < 4; i++)
        if (get(g_game + kOthers[i], flag) && flag) bits |= 1u << i;
    return bits;
}

// ---------- VODKA: its cap ----------
uintptr_t g_set = 0, g_state0 = 0;
bool findCap() {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    const IMAGE_SECTION_HEADER *code = nullptr, *data = nullptr;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!memcmp(s[i].Name, ".text", 6)) code = &s[i];
        if (!memcmp(s[i].Name, ".data", 6)) data = &s[i];
    }
    Found f;
    if (!code || !data || !search(reinterpret_cast<const uint8_t*>(base + code->VirtualAddress), code->Misc.VirtualSize, f)) return false;
    const uintptr_t state = code->VirtualAddress + f.state;
    if (state < data->VirtualAddress || state + 0x200 > static_cast<uintptr_t>(data->VirtualAddress) + data->Misc.VirtualSize) return false;
    g_set = base + code->VirtualAddress + f.function, g_state0 = base + state;
    return true;
}
bool readCap(Cap& c) { return get(g_state0, c.mine) && get(g_state0 + 4, c.fps) && get(g_state0 + 0x150, c.s) && get(g_state0 + 0x158, c.ns); }
bool setCap(uint32_t fps) {
    __try {
        reinterpret_cast<void (*)(uint32_t)>(g_set)(fps);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uint32_t screenRate() {
    DEVMODEW mode = {};
    mode.dmSize = sizeof mode;
    MONITORINFOEXW on = {};
    on.cbSize = sizeof on;
    const HWND front = GetForegroundWindow();
    DWORD process = 0;
    if (front) GetWindowThreadProcessId(front, &process);
    const bool ours = process == GetCurrentProcessId() && GetMonitorInfoW(MonitorFromWindow(front, MONITOR_DEFAULTTOPRIMARY), &on);
    return EnumDisplaySettingsW(ours ? on.szDevice : nullptr, ENUM_CURRENT_SETTINGS, &mode) ? mode.dmDisplayFrequency : 60;
}

void watch() {
    Raiser r;
    r.read = readCap, r.set = setCap;
    Clock clock;
    clock.read = readStep, clock.write = writeStep;
    bool toldClock = false;
    int lines = 100, last = 0, checkIn = 0;
    uint32_t flags = others();
    for (bool going = true, open = false; going || (r.before() && last++ < 10);) {  // at the end some more tries, were it not readable just then
        if (!going) Sleep(5);
        else going = WaitForSingleObject(g_stop, 50) == WAIT_TIMEOUT;
        const bool menu = going && menuOpen();
        const bool opened = menu && !open;
        if (const uint32_t f = others(); lines > 0 && (f != flags || menu != open)) {
            char line[80];
            snprintf(line, sizeof line, "menu %d, other flags %X -> %X", menu, flags, f);
            lines--, flags = f, say(line);
        }
        open = menu;
        static uint32_t rate = 60;
        if (opened) rate = screenRate();
        const uint32_t before = r.before(), raised = r.raisedTo();
        char text[200] = "";
        const bool ready = clock.ready();  // without it the map would move too fast: then nothing is raised
        if (menu && !ready && !std::exchange(toldClock, true)) say("the game's clock isn't as expected: the cap stays");
        const Raiser::Event event = r.step(menu, going && ready, rate);
        if (event == Raiser::Raised) clock.raise(r.raisedTo());
        else if (r.before()) clock.keep();
        else if (event == Raiser::TheirsNow) {
            Cap c;
            clock.back(readCap(c) && c.mine ? c.fps : 0);
        } else clock.back();
        switch (event) {
            case Raiser::Raised: snprintf(text, sizeof text, "menu open: cap %u -> %u (screen %u)", r.before(), r.raisedTo(), rate); break;
            case Raiser::PutBack: snprintf(text, sizeof text, "cap back: %u -> %u", raised, before); break;
            case Raiser::TheirsNow: snprintf(text, sizeof text, "the cap was changed in F10 meanwhile: left alone"); break;
            case Raiser::Broken: snprintf(text, sizeof text, "the cap couldn't be read or changed: the mod stops until the next start"); break;
            case Raiser::Nothing: break;
        }
        if (*text) say(text);
        if (raised != r.raisedTo()) checkIn = 4;  // a moment later: whether VODKA has kept it, or the game has asked for its own time
        else if (checkIn && !--checkIn) {
            Cap c;
            float step = 0;
            readStep(step);
            if (readCap(c)) snprintf(text, sizeof text, "now: cap %u, %.2f ms a frame, the game's clock %.2f ms", c.fps, static_cast<double>(c.s) * 1000 + c.ns / 1e6, step * 1000.0), say(text);
        }
    }
    if (r.before()) setCap(r.before());  // never readable: back all the same
    for (int i = 0; i < 10 && clock.raised(); i++) {
        if (i) Sleep(5);
        clock.back();
    }
}
// Holds the mod loaded until it is done: nobody may wait for a thread while mods are being reloaded
DWORD WINAPI thread(LPVOID self) {
    watch();
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}
bool start() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&thread), &self)) return false;
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE t = g_stop && !g_leaving ? CreateThread(nullptr, 0, thread, self, 0, nullptr) : nullptr;
    if (!t) return FreeLibrary(self), false;
    CloseHandle(t);
    return true;
}

void main() {
    for (int i = 0; i < 10 && !(g_game = findGame()); i++) scriptWait(1000);  // Windows refuses now and then
    Cap c;
    const char* why = !g_game ? "this isn't game build 1.0.2.1" : !stepThere() ? "the game's clock isn't where it was" : !findCap() ? "this VODKA isn't one it knows" : !readCap(c) || !sensible(c) ? "VODKA's cap isn't as expected" : !start() ? "its thread didn't start" : nullptr;
    char text[200];
    if (why) snprintf(text, sizeof text, "loaded " MOD_VERSION ", but %s: it changes nothing", why);
    else if (c.mine) snprintf(text, sizeof text, "loaded " MOD_VERSION ", ready: cap %u", c.fps);
    else snprintf(text, sizeof text, "loaded " MOD_VERSION ", ready, but F10 has no frame rate limit chosen: choose one there");
    say(text);
    for (;;) scriptWait(1000);  // all else is on its own thread
}
// Before a reload, on the script thread: only tells the thread, which puts the cap back
void leave() {
    g_leaving = true;
    if (g_stop) SetEvent(g_stop);
}

}  // namespace
}  // namespace mf

// DllMain only registers.
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID exiting) {
    if (reason == DLL_PROCESS_ATTACH) {
        mf::g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, mf::main);
        unloadHandlerRegister(module, mf::leave);
    } else if (reason == DLL_PROCESS_DETACH && !exiting) {
        scriptUnregister(module);
    }
    return TRUE;
}
