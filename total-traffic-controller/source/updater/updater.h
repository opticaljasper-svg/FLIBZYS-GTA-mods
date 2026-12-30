// FLIBZY's mods keep themselves up to date. Each mod has this inside and looks after its own files only.
// At the start it reads one small signed list from FLIBZY's GitHub page. A newer version of this mod is downloaded, checked against the list, and takes the
// old one's place at once; it runs from the next start of the game on. Nothing about the player or the game is sent. Off: automatic=0 in "FLIBZY updates.ini".
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace updater {

struct Mod { const char *id, *name, *version; };  // ID: its main file's name without .asi

// From DllMain: only registers a script. scriptUnregister(module) ends it with the mod's others.
void attach(HMODULE module, const Mod& mod);

// ---------- The parts, for the tests ----------
struct File { std::string name, path; uint32_t size = 0; uint8_t hash[32] = {}; };
struct Release { std::string version; std::vector<File> files; };

bool newer(const std::string& theirs, const std::string& ours);  // numbers between points; a test version ("-dev") is never updated
// The list: 128 hex digits of signature, a line feed, then the signed text. FALSE: not signed with FLIBZY's key, or not understood.
bool readList(const std::string& list, const uint8_t (&key)[64], const std::string& id, Release& out);
bool sha256(const void* data, size_t size, uint8_t (&out)[32]);
extern const uint8_t kKey[64];

using Fetch = bool (*)(const std::string& path, size_t most, std::string& out);  // PATH: from the top of the GitHub page
bool fetch(const std::string& path, size_t most, std::string& out);
void stop();  // any thread: a running download gives up at once
bool stopped();

enum class Result { Off, UpToDate, Ready, Waiting, Late, Failed };
struct Work {
    std::wstring folder;  // the mods folder
    Mod mod;
    const uint8_t (*key)[64];
    Fetch get;
};
// Downloads into folder\FLIBZY updates\ and leaves the signed list beside it. Changes no mod.
Result download(const Work& w, std::string& version);
// Puts what download() left there in place; the old ones stay as .previous. Not on the script thread: it may wait a moment. FALSE: nothing there, or nothing changed.
bool putInPlace(const Work& w, std::string* version = nullptr);

}  // namespace updater
