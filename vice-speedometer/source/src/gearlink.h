// The lever of Midnight Flub's own automatic, for Vice Speedometer to show: eight bytes that both mods can see and only Midnight Flub writes.
// The same file is in both mods. Either works without the other, and neither calls into the other, so it doesn't matter which is loaded or goes first.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cwchar>

namespace gearlink {

constexpr uint64_t kFresh = 500;  // ms: older than this, whoever wrote it has stopped
constexpr uint64_t pack(char lever, uint64_t now) { return now << 8 | static_cast<uint8_t>(lever); }
constexpr char unpack(uint64_t said, uint64_t now) {  // 'P', 'R', 'N', 'D', or 0: none
    const char lever = static_cast<char>(said & 0xFF);
    const uint64_t at = said >> 8;
    return at && now <= at + kFresh && at <= now + kFresh && (lever == 'P' || lever == 'R' || lever == 'N' || lever == 'D') ? lever : '\0';
}

class Link {
public:
    explicit Link(bool writes) : writes_(writes) {}
    ~Link() { close(); }
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;
    void tell(char lever) {  // each frame
        if (open()) reinterpret_cast<std::atomic<uint64_t>*>(at_)->store(pack(lever, GetTickCount64()));
    }
    char lever() { return open() ? unpack(reinterpret_cast<const std::atomic<uint64_t>*>(at_)->load(), GetTickCount64()) : '\0'; }
    void close() {
        if (at_) UnmapViewOfFile(at_);
        if (map_) CloseHandle(map_);
        at_ = nullptr, map_ = nullptr, next_ = 0;
    }

private:
    bool open() {
        const uint64_t now = GetTickCount64();
        if (at_ || now < next_) return at_ != nullptr;
        next_ = now + 1000;  // the other mod may come later, or never
        wchar_t name[64];
        swprintf_s(name, L"Local\\FLIBZY.GearLink.%lu", GetCurrentProcessId());
        map_ = writes_ ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(uint64_t), name) : OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        if (map_) at_ = MapViewOfFile(map_, writes_ ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, sizeof(uint64_t));
        if (map_ && !at_) CloseHandle(map_), map_ = nullptr;
        return at_ != nullptr;
    }
    bool writes_;
    HANDLE map_ = nullptr;
    void* at_ = nullptr;
    uint64_t next_ = 0;
};

}  // namespace gearlink
