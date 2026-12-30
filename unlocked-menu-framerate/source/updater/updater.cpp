#include "updater.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <atomic>
#include <cstring>
#include <type_traits>

#include "key.h"

namespace updater {
namespace {

constexpr wchar_t kHost[] = L"raw.githubusercontent.com";
constexpr char kTop[] = "/opticaljasper-svg/FLIBZYS-GTA-mods/main/";
constexpr char kList[] = "updates/list.txt";
constexpr size_t kListMost = 64 * 1024, kFileMost = 64u * 1024 * 1024;

std::wstring wide(const std::string& s) { return {s.begin(), s.end()}; }  // only for names that are plain letters (see plainName)
// A file's name and nothing else: no folder, no drive, nothing Windows reads differently
bool plainName(const std::string& s) {
    if (s.size() < 5 || s.size() > 60 || s.compare(s.size() - 4, 4, ".asi")) return false;
    for (const char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')) return false;
    return s.find("..") == std::string::npos && s[0] != '.';
}
bool plainPath(const std::string& s) {
    if (s.empty() || s.size() > 200 || s[0] == '/') return false;
    for (const char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == '/')) return false;
    return s.find("..") == std::string::npos;
}
int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
bool fromHex(const std::string& s, uint8_t* out, size_t n) {
    if (s.size() != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        const int a = digit(s[i * 2]), b = digit(s[i * 2 + 1]);
        if (a < 0 || b < 0) return false;
        out[i] = static_cast<uint8_t>(a * 16 + b);
    }
    return true;
}
std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> w;
    for (size_t i = 0; i < line.size();) {
        const size_t end = line.find(' ', i);
        const size_t stop = end == std::string::npos ? line.size() : end;
        if (stop > i) w.push_back(line.substr(i, stop - i));
        i = stop + 1;
    }
    return w;
}
bool number(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    out = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + static_cast<uint32_t>(c - '0');
    }
    return true;
}
bool parts(const std::string& s, std::vector<uint32_t>& out) {
    out.clear();
    for (size_t i = 0; i <= s.size();) {
        const size_t end = s.find('.', i), stop = end == std::string::npos ? s.size() : end;
        uint32_t v = 0;
        if (!number(s.substr(i, stop - i), v)) return false;
        out.push_back(v), i = stop + 1;
    }
    while (!out.empty() && !out.back()) out.pop_back();  // 1.0 is 1
    return true;
}
bool signedBy(const uint8_t (&key)[64], const std::string& text, const uint8_t (&signature)[64]) {
    uint8_t hash[32];
    if (!sha256(text.data(), text.size(), hash)) return false;
    struct { BCRYPT_ECCKEY_BLOB head; uint8_t xy[64]; } blob = {{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32}, {}};
    static_assert(sizeof blob == 72);
    memcpy(blob.xy, key, 64);
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE k = nullptr;
    bool good = false;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &k, reinterpret_cast<PUCHAR>(&blob), sizeof blob, 0) == 0) {
            good = BCryptVerifySignature(k, nullptr, hash, 32, const_cast<PUCHAR>(signature), 64, 0) == 0;
            BCryptDestroyKey(k);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return good;
}
bool readFile(const std::wstring& path, size_t most, std::string& out) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    DWORD got = 0;
    bool good = GetFileSizeEx(f, &size) && size.QuadPart >= 0 && static_cast<uint64_t>(size.QuadPart) <= most;
    if (good) {
        out.resize(static_cast<size_t>(size.QuadPart));
        good = ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(f);
    return good;
}
bool writeFile(const std::wstring& path, const std::string& data) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool good = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &put, nullptr) && put == data.size() && FlushFileBuffers(f);
    return CloseHandle(f) && good;
}
bool there(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool isIt(const File& f, const std::string& data) {
    uint8_t hash[32];
    return data.size() == f.size && sha256(data.data(), data.size(), hash) && !memcmp(hash, f.hash, 32);
}
// Something may hold a file for a moment (an antivirus looking at a new one)
bool moveFile(const std::wstring& from, const std::wstring& to, DWORD how) {
    for (int i = 0; i < 8; i++) {
        if (i) Sleep(100);
        if (MoveFileExW(from.c_str(), to.c_str(), how | MOVEFILE_WRITE_THROUGH)) return true;
    }
    return false;
}
std::wstring box(const Work& w) { return w.folder + L"\\FLIBZY updates\\"; }
std::wstring listOf(const Work& w) { return box(w) + wide(w.mod.id) + L".list"; }
std::wstring fresh(const Work& w, const File& f) { return box(w) + wide(f.name) + L".new"; }  // never ends with .asi: it would be loaded

}  // namespace

const uint8_t kKey[64] = FLIBZY_KEY;

bool sha256(const void* data, size_t size, uint8_t (&out)[32]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (size > 0xFFFFFFFF || BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool good = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0;
    if (good) {
        good = BCryptHashData(h, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(size), 0) == 0 && BCryptFinishHash(h, out, 32, 0) == 0;
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return good;
}

bool newer(const std::string& theirs, const std::string& ours) {
    std::vector<uint32_t> a, b;
    return parts(theirs, a) && parts(ours, b) && a > b;
}

bool readList(const std::string& list, const uint8_t (&key)[64], const std::string& id, Release& out) {
    uint8_t signature[64];
    if (list.size() < 130 || list[128] != '\n' || !fromHex(list.substr(0, 128), signature, 64)) return false;
    const std::string text = list.substr(129);
    if (!signedBy(key, text, signature)) return false;
    out = {};
    bool first = true, mine = false;
    for (size_t i = 0; i < text.size();) {
        const size_t end = text.find('\n', i), stop = end == std::string::npos ? text.size() : end;
        const std::vector<std::string> w = words(text.substr(i, stop - i));
        i = stop + 1;
        if (first) {
            if (w != std::vector<std::string>{"FLIBZY", "updates", "1"}) return false;
            first = false;
        } else if (w.size() == 3 && w[0] == "mod") {
            mine = w[1] == id;
            if (mine) out.version = w[2];
        } else if (mine && w.size() == 5 && w[0] == "file") {
            File f;
            f.name = w[1], f.path = w[4];
            if (!plainName(f.name) || !plainPath(f.path) || !number(w[2], f.size) || !f.size || f.size > kFileMost || !fromHex(w[3], f.hash, 32)) return false;
            out.files.push_back(f);
        }
    }
    // The first file is the mod itself
    return !out.version.empty() && !out.files.empty() && out.files[0].name == id + ".asi";
}

// Windows' own, by its full path and only when it is needed: some mod loaders put a stand-in with that name beside the game
struct Http {
    decltype(&WinHttpOpen) open;
    decltype(&WinHttpSetTimeouts) timeouts;
    decltype(&WinHttpConnect) connect;
    decltype(&WinHttpOpenRequest) request;
    decltype(&WinHttpSetOption) option;
    decltype(&WinHttpSendRequest) send;
    decltype(&WinHttpReceiveResponse) receive;
    decltype(&WinHttpQueryHeaders) headers;
    decltype(&WinHttpReadData) read;
    decltype(&WinHttpCloseHandle) close;
    bool load() {
        wchar_t path[MAX_PATH + 16];
        const UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n >= MAX_PATH) return false;
        wcscpy_s(path + n, 16, L"\\winhttp.dll");
        const HMODULE m = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto get = [m](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)))) != nullptr; };
        return m && get(open, "WinHttpOpen") && get(timeouts, "WinHttpSetTimeouts") && get(connect, "WinHttpConnect") && get(request, "WinHttpOpenRequest") && get(option, "WinHttpSetOption") &&
               get(send, "WinHttpSendRequest") && get(receive, "WinHttpReceiveResponse") && get(headers, "WinHttpQueryHeaders") && get(read, "WinHttpReadData") && get(close, "WinHttpCloseHandle");
    }
};
Http g_http;
std::atomic<bool> g_stop{false};
std::atomic<HINTERNET> g_asking{nullptr};  // whoever takes it out closes it

void stop() {
    g_stop = true;
    if (const HINTERNET h = g_asking.exchange(nullptr)) g_http.close(h);  // ends a call that is waiting for the network
}
bool stopped() { return g_stop; }

bool fetch(const std::string& path, size_t most, std::string& out) {
    out.clear();
    static const bool loaded = g_http.load();
    if (!loaded || g_stop) return false;
    const Http& w = g_http;
    bool good = false;
    const HINTERNET net = w.open(L"FLIBZY-updater/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!net) return false;
    w.timeouts(net, 10000, 10000, 10000, 15000);
    const ULONGLONG until = GetTickCount64() + 90000;  // a file is about 1 MB
    const HINTERNET to = w.connect(net, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    const HINTERNET ask = to ? w.request(to, L"GET", wide(kTop + path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    g_asking = ask;
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, nothing = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (ask && !g_stop && w.option(ask, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never) && w.option(ask, WINHTTP_OPTION_DISABLE_FEATURE, &nothing, sizeof nothing) &&
        w.send(ask, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && w.receive(ask, nullptr)) {
        DWORD status = 0, size = sizeof status;
        good = w.headers(ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) && status == 200;
        std::vector<char> part(64 * 1024);
        for (DWORD got = 1; good && got;) {
            good = !g_stop && GetTickCount64() < until && w.read(ask, part.data(), static_cast<DWORD>(part.size()), &got) && out.size() + got <= most;
            if (good) out.append(part.data(), got);
        }
    }
    if (const HINTERNET h = g_asking.exchange(nullptr)) w.close(h);
    if (to) w.close(to);
    w.close(net);
    return good;
}

Result download(const Work& w, std::string& version) {
    std::string list;
    Release r;
    if (!w.get(kList, kListMost, list) || !readList(list, *w.key, w.mod.id, r)) return Result::Failed;
    version = r.version;
    if (!newer(r.version, w.mod.version)) return Result::UpToDate;
    if (!there(w.folder + L"\\" + wide(w.mod.id) + L".asi")) return Result::Failed;  // the player took it out, or gave it another name
    CreateDirectoryW((w.folder + L"\\FLIBZY updates").c_str(), nullptr);
    DeleteFileW(listOf(w).c_str());  // first: without its list nothing half done is put in place
    for (const File& f : r.files) {
        if (!there(w.folder + L"\\" + wide(f.name))) continue;  // a part the player doesn't use
        std::string data;
        if (readFile(fresh(w, f), kFileMost, data) && isIt(f, data)) continue;  // from last time
        if (stopped() || !w.get(f.path, f.size, data) || !isIt(f, data) || !writeFile(fresh(w, f), data)) return Result::Failed;
    }
    return writeFile(listOf(w), list) ? Result::Ready : Result::Failed;
}

bool putInPlace(const Work& w, std::string* version) {
    std::string list;
    Release r;
    if (!readFile(listOf(w), kListMost, list)) return false;
    bool good = readList(list, *w.key, w.mod.id, r) && newer(r.version, w.mod.version);
    std::vector<const File*> todo;
    for (const File& f : r.files) {
        if (!good) break;
        if (!there(w.folder + L"\\" + wide(f.name))) continue;
        std::string data;
        good = readFile(fresh(w, f), kFileMost, data) && isIt(f, data);
        todo.push_back(&f);
    }
    good = good && !todo.empty() && todo[0] == &r.files[0];
    // All of them or none. A file in use can be renamed, not overwritten: so the old one moves aside first
    size_t done = 0;
    for (; good && done < todo.size(); done++) {
        const std::wstring now = w.folder + L"\\" + wide(todo[done]->name), old = box(w) + wide(todo[done]->name) + L".previous";
        if (!moveFile(now, old, MOVEFILE_REPLACE_EXISTING)) break;
        if (!moveFile(fresh(w, *todo[done]), now, 0)) {
            moveFile(old, now, 0);
            break;
        }
    }
    const bool all = good && done == todo.size();
    if (good && !all)
        while (done--) {
            const std::wstring now = w.folder + L"\\" + wide(todo[done]->name), old = box(w) + wide(todo[done]->name) + L".previous";
            if (moveFile(now, fresh(w, *todo[done]), MOVEFILE_REPLACE_EXISTING)) moveFile(old, now, 0);
        }
    if (all || !good) DeleteFileW(listOf(w).c_str());  // done, or of no use; if only a file was in use it is tried again at the next start
    if (all && version) *version = r.version;
    return all;
}

}  // namespace updater
