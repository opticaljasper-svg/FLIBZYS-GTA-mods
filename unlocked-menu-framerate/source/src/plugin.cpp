// FLIBZY's Unlocked Menu Framerate: no FPS cap while the pause menu or the map is open. Story mode, build 1.0.2.1 only.
// No menu and no settings: it works while it is installed.
// The game holds the scripts in its menus, so a thread of the mod's own looks and changes the cap, with VODKA's own function (see cap.h).
#include <atomic>
#include <cstdio>
#include <utility>
#include <vector>

#include "main.h"
#include "toast.h"
#include "cap.h"
#include "updater.h"

#include <tlhelp32.h>

#define MOD_VERSION "1.1.1"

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
// Legacy: a state and two functions of VODKA's program. Native: one number in a library beside it, asked again for every frame
uintptr_t g_set = 0, g_giveBack = 0, g_state0 = 0, g_most = 0;
uintptr_t g_ask = 0, g_data = 0;  // Native: the function that reads the number, and where VODKA's own numbers are
size_t g_dataSize = 0;
struct Module {
    uintptr_t code = 0, data = 0;
    size_t codeSize = 0, dataSize = 0;
    const RUNTIME_FUNCTION* list = nullptr;  // where each function starts, by Windows' own list
    size_t count = 0;
    uintptr_t base = 0;
};
bool look(uintptr_t base, Module& m) {
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 nt;
    if (!get(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || dos.e_lfanew > 0x1000 || !get(base + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE) return false;
    const uintptr_t sections = base + dos.e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    m = {};
    m.base = base;
    for (int i = 0; i < nt.FileHeader.NumberOfSections; i++) {
        IMAGE_SECTION_HEADER s;
        if (!get(sections + i * sizeof s, s)) return false;
        if (!memcmp(s.Name, ".text", 6)) m.code = base + s.VirtualAddress, m.codeSize = s.Misc.VirtualSize;
        if (!memcmp(s.Name, ".data", 6)) m.data = base + s.VirtualAddress, m.dataSize = s.Misc.VirtualSize;
    }
    const IMAGE_DATA_DIRECTORY& list = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (list.VirtualAddress) m.list = reinterpret_cast<const RUNTIME_FUNCTION*>(base + list.VirtualAddress), m.count = list.Size / sizeof(RUNTIME_FUNCTION);
    return m.code && m.data;
}
bool inData(const Module& m, uintptr_t at, size_t size) { return at >= m.data && size <= m.dataSize && at - m.data <= m.dataSize - size; }
bool legacyIn(const Module& m) {
    const auto bytes = reinterpret_cast<const uint8_t*>(m.code);
    const uintptr_t first = m.code - m.base;
    Found f;
    if (!search(bytes, m.codeSize, f)) {
        // Another VODKA: by what the two functions do
        std::vector<Function> all;
        for (size_t i = 0; i < m.count; i++)
            if (m.list[i].BeginAddress >= first && m.list[i].EndAddress >= first) all.push_back({static_cast<uint32_t>(m.list[i].BeginAddress - first), static_cast<uint32_t>(m.list[i].EndAddress - first)});
        if (!searchByWork(bytes, m.codeSize, all.data(), all.size(), f)) return false;
        say("a VODKA it hasn't seen: its frame rate limit was found all the same");
    }
    if (!inData(m, m.code + f.state, 0x200)) return false;
    g_set = m.code + f.function, g_giveBack = m.code + f.giveBack, g_state0 = m.code + f.state;
    return true;
}
bool nativeIn(const Module& m) {
    size_t most = 0, ask = 0;
    MEMORY_BASIC_INFORMATION page = {};
    if (!searchNative(reinterpret_cast<const uint8_t*>(m.code), m.codeSize, most, &ask) || !inData(m, m.code + most, 4)) return false;
    if (!VirtualQuery(reinterpret_cast<const void*>(m.code + most), &page, sizeof page) || page.State != MEM_COMMIT || ((page.Protect & 0xFF) != PAGE_READWRITE && (page.Protect & 0xFF) != PAGE_WRITECOPY) || (page.Protect & PAGE_GUARD)) return false;  // WRITECOPY: nobody has written there yet
    g_most = m.code + most, g_ask = ask ? m.code + ask : 0, g_data = (m.data + 7) & ~uintptr_t{7}, g_dataSize = m.dataSize - 8;
    say("a Native renderer: its frame rate limit was found");
    return true;
}
bool keep(const Module& m) {  // loaded as long as the game runs
    HMODULE same = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(m.code), &same) != 0;
}
bool capIn(const Module& m) {  // some module's code may not be readable everywhere
    __try {
        return (legacyIn(m) || nativeIn(m)) && keep(m);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool findCap() {
    Module m;
    const HMODULE known[] = {GetModuleHandleW(nullptr), GetModuleHandleW(L"hustler_game.dll")};
    for (const HMODULE h : known) if (h && reinterpret_cast<uintptr_t>(h) != g_game && look(reinterpret_cast<uintptr_t>(h), m) && capIn(m)) return true;
    // Under another name: what isn't the game's nor Windows' own
    std::vector<uintptr_t> all;
    wchar_t windows[MAX_PATH] = L"";
    const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    HANDLE list = INVALID_HANDLE_VALUE;  // Windows refuses now and then
    for (int i = 0; i < 20 && list == INVALID_HANDLE_VALUE; i++) list = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (list == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W e = {};
    e.dwSize = sizeof e;
    for (BOOL more = Module32FirstW(list, &e); more; more = Module32NextW(list, &e)) {
        const auto base = reinterpret_cast<uintptr_t>(e.modBaseAddr);
        if (base != g_game && e.hModule != known[0] && e.hModule != known[1] && e.modBaseSize > 0x200000 && e.modBaseSize < 0x8000000 && !(length && length < MAX_PATH && !_wcsnicmp(e.szExePath, windows, length))) all.push_back(base);
    }
    CloseHandle(list);
    for (const uintptr_t base : all) {
        if (look(base, m) && capIn(m)) return true;
        scriptWait(0);  // a frame between them
    }
    return false;
}
// Native's frame clock: VODKA, or the port, keeps its address among its own numbers. Known by the address of that function in it, which nothing else there has
constexpr uintptr_t kAskAts[] = {0xB0, 0x58, 0x68};       // the function: in VODKA 1.1.5 and Darner's native mode; in Victory 1.1.0 and Suspect 3.3.0, alone or with two counts before it
constexpr uintptr_t kAskedAfter = 0x38, kUsedAfter = 0x48;  // from there: s and ns (+8) asked for, and in use
uintptr_t g_askAt = kAskAts[0];
uintptr_t g_holder = 0;                                                               // where its address is kept
uintptr_t frameClock() {
    uintptr_t at = 0, function = 0;
    return g_holder && get(g_holder, at) && !(at & 7) && get(at + g_askAt, function) && function == g_ask ? at : 0;
}
bool findClock() {  // on the mod's own thread: some milliseconds
    if (!g_ask || frameClock()) return g_ask != 0;
    g_holder = 0;
    uintptr_t one = 0, holder = 0;
    uintptr_t part[512];
    for (size_t i = 0; i + sizeof part <= g_dataSize; i += sizeof part) {
        SIZE_T read = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(g_data + i), part, sizeof part, &read) || read != sizeof part) continue;
        for (size_t k = 0; k < 512; k++) {
            uintptr_t where[(0xB0 - 0x58) / 8 + 1];  // from the nearest of them to the farthest
            if (part[k] < 0x10000 || part[k] >= 0x7FFFFFFF0000 || (part[k] & 7) || !get(part[k] + 0x58, where)) continue;
            uintptr_t at = 0;
            for (const uintptr_t a : kAskAts) if (where[(a - 0x58) / 8] == g_ask) at = a;
            if (!at) continue;
            if (one && one + g_askAt != part[k] + at) return false;  // two of them: neither is touched
            one = part[k], holder = g_data + i + k * 8, g_askAt = at;
        }
    }
    g_holder = holder;
    return one != 0;
}
bool readPace(Pace& p) {
    const uintptr_t c = frameClock();
    return c && get(c + g_askAt + kAskedAfter, p.askedS) && get(c + g_askAt + kAskedAfter + 8, p.askedNs) && get(c + g_askAt + kUsedAfter, p.usedS) && get(c + g_askAt + kUsedAfter + 8, p.usedNs);
}
bool swapAsked(uint32_t from, uint32_t to) {
    const uintptr_t c = frameClock();
    if (!c) return false;
    __try {
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(c + g_askAt + kAskedAfter + 8), static_cast<LONG>(to), static_cast<LONG>(from)) == static_cast<LONG>(from);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
uint32_t g_seen = 0;  // Native: what the number was when it was read last
bool readCap(Cap& c) {
    if (g_most) {
        uint32_t fps = 0;
        if (!get(g_most, fps)) return false;
        g_seen = fps;
        c = {fps ? 1u : 0u, fps, 0, fps ? (1000000000 + fps / 2) / fps : 0, 0};  // 0: as the screen likes (Sync), nothing to lift
        return true;
    }
    uint64_t s = 0;
    uint32_t ns = 0;
    if (!get(g_state0, c.mine) || !get(g_state0 + 4, c.fps) || !get(g_state0 + 0x150, c.s) || !get(g_state0 + 0x158, c.ns) || !get(g_state0 + 0x48, s) || !get(g_state0 + 0x50, ns)) return false;
    c.own = c.mine || ns == 0xFFFFFFFF ? 0 : rateOf(s, ns);
    return true;
}
bool writeMost(uint32_t fps) {
    __try {
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(g_most), static_cast<LONG>(fps), static_cast<LONG>(g_seen));  // chosen in F10 this very moment: that stays
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool giveBack(uint32_t fps) {
    if (g_most) return writeMost(fps);
    __try {
        reinterpret_cast<void (*)(uint32_t, uint32_t)>(g_giveBack)(1, fps);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool setCap(uint32_t fps) {
    if (g_most) return writeMost(fps);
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

std::atomic<bool> g_counting{false};    // the script counts the game's frames: VODKA's own numbers only say what it aims at (+0xE0 is a place in time, not a count)
std::atomic<uint32_t> g_frames{0};
std::atomic<const char*> g_trouble{nullptr};  // what the thread found wrong, said by the script

void watch() {
    Raiser r;
    r.read = readCap, r.set = setCap, r.giveBack = giveBack;
    Clock clock;
    clock.read = readStep, clock.write = writeStep;
    Asked asked;
    asked.read = readPace, asked.swap = swapAsked;
    bool toldClock = false, toldPace = false;
    uint32_t framesFrom = 0;
    ULONGLONG since = 0;  // the real frames are counted from here
    constexpr int kCount = 20;
    int lines = 100, last = 0, checkIn = 0, searches = 3;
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
        if (menu && !ready && !std::exchange(toldClock, true)) say("the game's clock isn't as expected: the cap stays"), g_trouble = "The game's clock isn't as expected, so the menu keeps its frame rate limit.";
        const Raiser::Event event = r.step(menu, going && ready, rate);
        if (event == Raiser::Raised) clock.raise(r.raisedTo());
        else if (r.before()) clock.keep();
        else if (event == Raiser::TheirsNow) {
            Cap c;
            clock.back(readCap(c) && c.mine ? c.fps : 0);
        }
        const bool paceBefore = asked.lifted();
        if (g_most) {
            // Also with nothing to raise in F10 (Sync, or a limit as high as the screen's): the game's own time is the one that counts then
            const bool lift = menu && going && ready && !r.broken() && !r.left();
            if (opened && lift && searches > 0) {
                if (findClock()) searches = 3;
                else if (--searches, !std::exchange(toldPace, true)) say("the frame clock wasn't found: the game's own limit stays");
            }
            if (lift) {
                Cap c;
                const uint32_t fps = std::max(target(rate), readCap(c) && c.mine ? c.fps : 0u);
                asked.lift(fps);
                if (!r.before() && asked.lifted()) {
                    if (clock.raised()) clock.keep();
                    else clock.raise(fps);
                }
                if (!paceBefore && asked.lifted()) snprintf(text, sizeof text, "the game itself asked for %.2f ms a frame: lifted too", asked.theirs() / 1e6), say(text), *text = 0;
            } else asked.back();
        }
        if (!r.before() && !asked.lifted()) clock.back();
        switch (event) {
            case Raiser::Raised: snprintf(text, sizeof text, "menu open: cap %u -> %u (screen %u)", r.before(), r.raisedTo(), rate); break;
            case Raiser::PutBack: snprintf(text, sizeof text, "cap back: %u -> %u", raised, before); break;
            case Raiser::TheirsNow: snprintf(text, sizeof text, "the cap was changed in F10 meanwhile: left alone"); break;
            case Raiser::Broken: snprintf(text, sizeof text, "the cap couldn't be read or changed: the mod stops until the next start"), g_trouble = "The frame rate limit couldn't be changed, so it is off until you restart the game."; break;
            case Raiser::Nothing: break;
        }
        if (*text) say(text);
        if (raised != r.raisedTo() || paceBefore != asked.lifted()) checkIn = kCount + 8, g_counting = true;  // a moment later: whether VODKA has kept it, or the game has asked for its own time
        else if (checkIn && --checkIn == kCount) framesFrom = g_frames, since = GetTickCount64();
        else if (checkIn == 1) {
            checkIn = 0, g_counting = false;
            const ULONGLONG ms = GetTickCount64() - since;
            const double frames = ms ? (g_frames - framesFrom) * 1000.0 / static_cast<double>(ms) : 0;
            Cap c;
            float step = 0;
            readStep(step);
            if (!readCap(c)) continue;
            Pace p;
            if (frames < 5) snprintf(text, sizeof text, "now: cap %u, %.2f ms a frame in use, the game's clock %.2f ms; the game's scripts rest here, so its frames can't be counted", c.mine ? c.fps : c.own, g_most && readPace(p) ? static_cast<double>(p.usedS) * 1000 + p.usedNs / 1e6 : static_cast<double>(c.s) * 1000 + c.ns / 1e6, step * 1000.0);
            else if (g_most && readPace(p)) snprintf(text, sizeof text, "now: cap %u, %.2f ms a frame in use, the game's clock %.2f ms; the game made %.0f frames a second", c.mine ? c.fps : c.own, static_cast<double>(p.usedS) * 1000 + p.usedNs / 1e6, step * 1000.0, frames);
            else snprintf(text, sizeof text, "now: cap %u, %.2f ms a frame, the game's clock %.2f ms; the game made %.0f frames a second", c.mine ? c.fps : c.own, static_cast<double>(c.s) * 1000 + c.ns / 1e6, step * 1000.0, frames);
            say(text);
        }
    }
    r.lastTry();  // never readable: back all the same
    for (int i = 0; i < 10 && (clock.raised() || asked.lifted()); i++) {
        if (i) Sleep(5);
        clock.back(), asked.back();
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
    else if (c.own) snprintf(text, sizeof text, "loaded " MOD_VERSION ", ready: the game's own cap, %u", c.own);
    else snprintf(text, sizeof text, "loaded " MOD_VERSION ", ready: no frame rate limit in F10%s", g_most ? "" : ", nothing to lift for now");
    say(text);
    snprintf(text, sizeof text, "It can't work here: %s.", why ? why : "");
    toast::loaded(MOD_VERSION, why ? text : nullptr);
    for (;; scriptWait(g_counting ? 0 : 200), g_frames++)  // all else is on its own thread. 0: once every frame
        if (const char* trouble = g_trouble.exchange(nullptr)) toast::loaded(MOD_VERSION, trouble);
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
        updater::attach(module, {"menuframerate", "Unlocked Menu Framerate", MOD_VERSION});
        unloadHandlerRegister(module, mf::leave);
    } else if (reason == DLL_PROCESS_DETACH && !exiting) {
        scriptUnregister(module);
    }
    return TRUE;
}
