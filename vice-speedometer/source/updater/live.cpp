// The updater in the game: when it runs, and what the player sees.
#include <atomic>
#include <cstdio>
#include <cstring>

#include "main.h"
#include "toast.h"
#include "updater.h"

namespace updater {
namespace {

Work g_work;
HMODULE g_module = nullptr;
std::atomic<int> g_state{0};  // 0 not yet, 1 running, 2 finished
Result g_result = Result::Off;
std::string g_version;

bool findFolder() {
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(g_module, path, 1024);
    if (!n || n >= 1024) return false;
    std::wstring f(path, n);
    f.resize(f.find_last_of(L'\\'));
    // VISE may load a copy from a folder of its own inside the mods folder
    const size_t last = f.find_last_of(L'\\');
    if (last != std::wstring::npos && !_wcsicmp(f.c_str() + last + 1, L".vise-hot")) f.resize(last);
    g_work.folder = f;
    return true;
}
std::wstring settings() { return g_work.folder + L"\\FLIBZY updates.ini"; }
bool wanted(bool& firstTime) {
    wchar_t none[2];
    if (GetEnvironmentVariableW(L"FLIBZY_NO_UPDATES", none, 2)) return false;  // while building and testing
    if (strstr(g_work.mod.version, "-")) return false;                         // a test version
    firstTime = GetFileAttributesW(settings().c_str()) == INVALID_FILE_ATTRIBUTES;
    if (firstTime) {
        const char text[] = "; FLIBZY's mods check github.com/opticaljasper-svg/FLIBZYS-GTA-mods for a newer version when the game starts.\r\n"
                            "; Nothing about you or your game is sent, but GitHub sees your IP address, as any website does.\r\n"
                            "; 1: updates install themselves. 0: never go online.\r\n[updates]\r\nautomatic=1\r\n";
        const HANDLE f = CreateFileW(settings().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        DWORD put = 0;
        if (f != INVALID_HANDLE_VALUE) WriteFile(f, text, sizeof text - 1, &put, nullptr), CloseHandle(f);
        else if (GetLastError() != ERROR_FILE_EXISTS) return false;  // nowhere to switch it off: then it stays off
        else firstTime = false;                                      // another of the mods was quicker
    }
    return GetPrivateProfileIntW(L"updates", L"automatic", 0, settings().c_str()) == 1;
}
DWORD WINAPI work(LPVOID self) {
    try {
        if (putInPlace(g_work, &g_version)) g_result = Result::Late;
        else if (g_result = download(g_work, g_version); g_result == Result::Ready && (stopped() || !putInPlace(g_work))) g_result = Result::Waiting;
    } catch (...) { g_result = Result::Failed; }  // no memory: the game goes on
    g_state = 2;
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}
void say(const char* text) {
    char line[300];
    snprintf(line, sizeof line, "[%s] %s", g_work.mod.name, text);
    logLine(line);
}
void tell() {
    const char* const own = "FLIBZY's ";
    const char* const name = g_work.mod.name;
    toast::show(("v" + g_version + " installed (was v" + g_work.mod.version + ")\nIt starts the next time you open the game.").c_str(), (std::string(strncmp(name, own, strlen(own)) ? name : name + strlen(own)) + " Update").c_str(), 10);
}
void script() {
    char text[260];
    bool firstTime = false;
    if (findFolder() && wanted(firstTime)) {
        scriptWait(15000);  // the game has enough to do at first
        if (firstTime) toast::show("FLIBZY's mods now update themselves.\nYou can disable this in \"FLIBZY updates.ini\" in your mods folder.", "FLIBZY's Auto Updater", 10);
        HMODULE self = nullptr;  // stays loaded until the thread is done
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&work), &self)) {
            g_state = 1;
            const HANDLE t = CreateThread(nullptr, 0, work, self, 0, nullptr);
            if (t) CloseHandle(t);
            else g_state = 0, FreeLibrary(self);
        }
        while (g_state == 1) scriptWait(500);
        if (g_state == 2) switch (g_result) {
            case Result::Ready:
                tell();
                snprintf(text, sizeof text, "update %s -> %s installed: it starts with the next game", g_work.mod.version, g_version.c_str());
                say(text);
                break;
            case Result::UpToDate: snprintf(text, sizeof text, "up to date (%s)", g_work.mod.version), say(text); break;
            case Result::Failed: say("couldn't check for updates: tried again at the next start"); break;
            case Result::Late: say("the update from last time is in: it starts with the next game"), tell(); break;  // downloaded then, but the file couldn't be changed
            case Result::Waiting: say("an update is downloaded, but the file is in use: it goes in at the next start"); break;
            case Result::Off: break;
        }
    }
    for (;;) scriptWait(5000);
}

}  // namespace

void attach(HMODULE module, const Mod& mod) {
    g_module = module, g_work.mod = mod, g_work.key = &kKey, g_work.get = fetch;
    scriptRegisterAdditionalThread(module, script);
    toast::attach(module, mod.name);
    unloadHandlerRegister(module, stop);  // or the thread would keep this copy loaded, and a reload wouldn't start the mod again
}
}  // namespace updater
