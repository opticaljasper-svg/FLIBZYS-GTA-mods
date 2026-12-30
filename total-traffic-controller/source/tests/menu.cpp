// The menu file with a pretend VISE: it loads, puts its row, opens the mod's panel and closes. Without totaltrafficcontroller.asi it must stay shut.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../src/vise_host.h"

static int g_bad;
#define CHECK(x) do { if (!(x)) printf("FAIL line %d: %s\n", __LINE__, #x), g_bad++; } while (0)

static vise::Drawn g_frame;
static vise::Entry g_entry;
static int g_active, g_returned, g_refuse;
static std::string g_log;

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    vise::Host h{};
    h.size = sizeof h, h.major = 1, h.minor = 8;
    h.log = [](void*, int, vise::Text t) { g_log.append(t.data, t.size) += '\n'; };
    h.register_hud = [](void*, vise::Drawn f, void*, vise::Handle* o) { g_frame = f, *o = {1, 1}; return 0; };
    h.unregister_hud = [](void*, vise::Handle) { return 0; };
    h.register_pause_entry = [](void*, const vise::Entry* e, vise::Handle* o) { g_entry = *e, *o = {2, 1}; return 0; };
    h.set_pause_page_active = [](void*, vise::Handle, int32_t on) { if (g_refuse) return 7; g_active = on; return 0; };
    h.return_to_pause_entry = [](void*, vise::Handle) { g_returned++, g_active = 0; return 0; };
    const HMODULE menu = LoadLibraryW(argv[1]);
    CHECK(menu);
    if (!menu) return 1;
    const auto init = reinterpret_cast<int(__cdecl*)(const vise::Host*, vise::Info*)>(reinterpret_cast<void*>(GetProcAddress(menu, "vise_plugin_init")));
    const auto down = reinterpret_cast<void(__cdecl*)(const vise::Host*)>(reinterpret_cast<void*>(GetProcAddress(menu, "vise_plugin_shutdown")));
    vise::Info info{};
    CHECK(init(&h, &info) == 0 && g_frame && g_entry.selected);
    CHECK(std::string(g_entry.label.data, g_entry.label.size) == "FLIBZY's Total Traffic Controller");
    g_frame(nullptr, nullptr);
    CHECK(!g_returned);
    g_entry.selected(nullptr, {2, 1});
    CHECK(!g_active && g_log.find("isn't running") != std::string::npos);

    // With the mod's file there (loaded without ViceHook: only its settings are asked)
    const std::wstring mod = std::wstring(argv[1]).substr(0, std::wstring(argv[1]).find_last_of(L"\\/") + 1) + L"pretend\\totaltrafficcontroller.asi";
    const HMODULE game = LoadLibraryW(mod.c_str());
    CHECK(game);
    if (game) {
        const auto call = [&](const char* name) { return reinterpret_cast<int(__cdecl*)()>(reinterpret_cast<void*>(GetProcAddress(game, name)))(); };
        const auto going = reinterpret_cast<void(__cdecl*)(int)>(reinterpret_cast<void*>(GetProcAddress(game, "pretend")));
        going(1), g_entry.selected(nullptr, {2, 1});
        CHECK(g_active == 1 && call("opened") == 1);
        g_frame(nullptr, nullptr), g_frame(nullptr, nullptr);
        CHECK(g_active == 1 && !g_returned && g_entry.commanded(nullptr, {2, 1}, nullptr) == 1);
        going(0), g_frame(nullptr, nullptr), g_frame(nullptr, nullptr);
        CHECK(g_returned == 1 && !g_active);
        // Chosen again while it thinks it is still open: it must open, not go deaf
        going(1), g_entry.selected(nullptr, {2, 1}), g_entry.selected(nullptr, {2, 1});
        CHECK(g_active == 1 && call("opened") == 3 && call("cancelled") == 1 && g_log.find("still open") != std::string::npos);
        going(0), g_frame(nullptr, nullptr);
        // VISE refuses the page: said, and the panel doesn't stay
        going(1), g_refuse = 1, g_entry.selected(nullptr, {2, 1}), g_refuse = 0;
        CHECK(call("cancelled") == 2 && !g_active && g_log.find("didn't let it open") != std::string::npos);
        g_entry.selected(nullptr, {2, 1});
        FreeLibrary(game);
        g_frame(nullptr, nullptr);  // the mod went away while the page was open
        CHECK(g_returned == 3 && !g_active);
    }
    down(&h);
    FreeLibrary(menu);
    printf("menu: %d failed\n", g_bad);
    return g_bad != 0;
}
