// "FLIBZY's Total Traffic Controller" in the game's pause menu, in VISE's own list there (VISE 0.9.8 and newer). A file apart: the mod itself works
// without it, and has its own key. This one holds no settings and draws nothing: it opens the mod's panel over the pause menu and
// says when it has closed. No game calls in here.
#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <cstring>

#include "../src/vise_host.h"

namespace {

const vise::Host* g_host = nullptr;
vise::Handle g_entry{}, g_hud{};
std::atomic<bool> g_open{false};

vise::Text text(const char* s) { return {s, strlen(s)}; }

// One of the mod's functions. It may be loaded after this, or taken away: asked for each time, and held meanwhile.
int ask(const char* name) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(0, L"totaltrafficcontroller.asi", &module)) return 0;
    const FARPROC found = GetProcAddress(module, name);
    const int answer = found ? reinterpret_cast<int(__cdecl*)()>(reinterpret_cast<void*>(found))() : 0;
    FreeLibrary(module);
    return answer;
}

// VODKA reads PlayStation controllers itself and keeps them from SDL and XInput, the two places VISE's list in the pause menu asks:
// a DualSense couldn't move in it. So where VISE's own code asks XInput, and only there (VISE 0.9.8 asks for nothing but that
// list), a free slot answers with the pad the mod reads. Nothing in VISE's files changes.
using GetPad = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
std::atomic<GetPad> g_real{nullptr};
std::atomic<int> g_asking{0};
std::atomic<ULONGLONG> g_again[XUSER_MAX_COUNT];  // an empty slot is slow to ask: every two seconds, as VISE does by itself
void** g_place = nullptr;

DWORD WINAPI padFor(DWORD slot, XINPUT_STATE* out) {
    ++g_asking;
    const GetPad real = g_real;
    const ULONGLONG now = GetTickCount64();
    DWORD answer = ERROR_DEVICE_NOT_CONNECTED;
    if (real && (slot >= XUSER_MAX_COUNT || now >= g_again[slot])) {
        answer = real(slot, out);
        if (slot < XUSER_MAX_COUNT) g_again[slot] = answer == ERROR_SUCCESS ? 0 : now + 2000;
    }
    if (answer != ERROR_SUCCESS && out && slot < XUSER_MAX_COUNT) {
        if (const int buttons = ask("vice_traffic_pause_pad")) {
            *out = {};
            out->Gamepad.wButtons = static_cast<WORD>(buttons);
            answer = ERROR_SUCCESS;
        }
    }
    --g_asking;
    return answer;
}

// Where a loaded module keeps the address of a function it takes from another; nullptr: it doesn't take it.
void** importOf(HMODULE module, const char* wanted) {
    BYTE* const base = reinterpret_cast<BYTE*>(module);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& list = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!list.VirtualAddress) return nullptr;
    for (const auto* from = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + list.VirtualAddress); from->Name; from++) {
        if (_strnicmp(reinterpret_cast<const char*>(base + from->Name), "xinput", 6) || !from->OriginalFirstThunk) continue;
        const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + from->OriginalFirstThunk);
        auto* place = reinterpret_cast<IMAGE_THUNK_DATA*>(base + from->FirstThunk);
        for (; name->u1.AddressOfData; name++, place++) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            if (!strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, wanted)) return reinterpret_cast<void**>(&place->u1.Function);
        }
    }
    return nullptr;
}
bool put(void* now, void* before) {
    DWORD old = 0;
    if (!VirtualProtect(g_place, sizeof(void*), PAGE_READWRITE, &old)) return false;
    const bool done = InterlockedCompareExchangePointer(g_place, now, before) == before;
    VirtualProtect(g_place, sizeof(void*), old, &old);
    return done;
}
bool fromXInput(const void* function) {
    HMODULE owner = nullptr;
    char path[MAX_PATH] = {};
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(function), &owner) || !GetModuleFileNameA(owner, path, MAX_PATH)) return false;
    const char* name = strrchr(path, '\\');
    return !_strnicmp(name ? name + 1 : path, "xinput", 6);
}
bool lendPad() {
    const HMODULE vise = GetModuleHandleW(L"vise_core.dll");
    g_place = vise ? importOf(vise, "XInputGetState") : nullptr;
    if (!g_place) return false;
    void* const before = *g_place;
    if (!fromXInput(before)) return g_place = nullptr, true;  // the speedometer's menu file already does this
    g_real = reinterpret_cast<GetPad>(before);
    if (put(reinterpret_cast<void*>(&padFor), before)) return true;
    g_place = nullptr;
    return false;
}
void takePadBack() {
    if (!g_place) return;
    if (put(reinterpret_cast<void*>(g_real.load()), reinterpret_cast<void*>(&padFor))) {
        for (int i = 0; g_asking && i < 100; i++) Sleep(1);
    } else {  // another mod came after and still calls this one: it has to stay loaded
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&padFor), &self);
    }
    g_place = nullptr;
}

// ---------- The row ----------
void note(int level, const char* what) { g_host->log(g_host->context, level, text(what)); }

int32_t __cdecl selected(void*, vise::Handle entry) {
    if (g_open.exchange(false)) {  // never closed, as far as this file knows: it would block the row for good
        note(3, "FLIBZY's Total Traffic Controller: its page was still open: closed and opened again");
        ask("vice_traffic_pause_cancel");
    }
    if (!ask("vice_traffic_pause_open")) {
        note(3, "FLIBZY's Total Traffic Controller: totaltrafficcontroller.asi isn't running, so its settings can't be opened");
        return 1;
    }
    if (g_host->set_pause_page_active(g_host->context, entry, 1) != 0) {
        note(3, "FLIBZY's Total Traffic Controller: VISE didn't let it open its page");
        ask("vice_traffic_pause_cancel");
        return 1;
    }
    g_open = true;
    return 1;
}
// The pause menu does nothing while the panel is open: its keys are the panel's.
int32_t __cdecl commanded(void*, vise::Handle, const vise::Command*) { return g_open ? 1 : 0; }

void __cdecl frame(void*, const void*) {
    if (!g_open || ask("vice_traffic_pause_frame")) return;
    g_open = false;
    // From this thread too: VISE only sets a flag under its lock, and closes its own list from here the same way (0.9.8).
    if (g_host->return_to_pause_entry(g_host->context, g_entry) == 0) return;
    if (g_host->set_pause_page_active(g_host->context, g_entry, 0) != 0) note(3, "FLIBZY's Total Traffic Controller: VISE didn't take the pause menu back");
}

}  // namespace

extern "C" __declspec(dllexport) int __cdecl vise_plugin_init(const vise::Host* host, vise::Info* info) {
    if (!host || !info || host->major != 1) return 2;
    *info = {sizeof *info, 1, static_cast<uint16_t>(host->minor < 5 ? host->minor : 5), text("FLIBZY's Total Traffic Controller Menu"), text("1.0"), text("")};
    if (host->minor < 5 || host->size < sizeof(vise::Host)) return 0;  // too old for it: the mod works without its settings
    g_host = host, g_open = false;
    const vise::Entry entry = {sizeof entry, 0, text("FLIBZY's Total Traffic Controller"), selected, commanded, nullptr};
    if (host->register_hud(host->context, frame, nullptr, &g_hud) != 0) return 0;
    const int status = host->register_pause_entry(host->context, &entry, &g_entry);
    if (status != 0) host->unregister_hud(host->context, g_hud);
    else if (!lendPad()) host->log(host->context, 3, text("FLIBZY's Total Traffic Controller: a PlayStation controller may not work in VISE Plugins"));
    host->log(host->context, status ? 3 : 2, text(status ? "FLIBZY's Total Traffic Controller: VISE refused its row in the pause menu" : "FLIBZY's Total Traffic Controller: its settings are in the pause menu, VISE Plugins"));
    return 0;
}

extern "C" __declspec(dllexport) void __cdecl vise_plugin_shutdown(const vise::Host*) {
    takePadBack();
    if (g_open.exchange(false)) ask("vice_traffic_pause_cancel");
}

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID exiting) {
    // Taken away without vise_plugin_shutdown, as VISE may do after a fault: its code mustn't be left calling this file.
    // Only the address goes back, no waiting in here; and with VISE itself gone, or the game closing, there is nothing to do.
    if (reason == DLL_PROCESS_DETACH && !exiting && g_place && GetModuleHandleW(L"vise_core.dll")) put(reinterpret_cast<void*>(g_real.load()), reinterpret_cast<void*>(&padFor));
    return TRUE;
}
