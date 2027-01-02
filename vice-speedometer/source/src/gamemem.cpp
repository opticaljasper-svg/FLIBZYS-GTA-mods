#include "gamemem.h"

#include "logic.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace sp::gamemem {
namespace {

constexpr uint32_t kBuild = 0x6AF783D4;  // the PE time stamp of 1.0.2.1
constexpr float kRpmPerRadian = 9.549297f;
std::atomic<uintptr_t> g_base{0};

template <typename T>
bool get(uintptr_t at, T& out) {
    SIZE_T read = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &read) && read == sizeof out;
}
bool isPointer(uintptr_t p) { return p >= 0x10000 && p <= 0x7FFFFFFEFFFFull && !(p & 7); }
bool getPointer(uintptr_t at, uintptr_t& out) { return get(at, out) && isPointer(out); }
template <typename T, size_t N>
T in(const uint8_t (&block)[N], size_t at) {
    T out{};
    memcpy(&out, block + at, sizeof out);
    return out;
}
bool stamped(uintptr_t base) {
    uint16_t mz = 0;
    uint32_t header = 0, pe = 0, stamp = 0;
    return get(base, mz) && mz == IMAGE_DOS_SIGNATURE && get(base + 0x3C, header) && header < 0x1000 && get(base + header, pe) && pe == IMAGE_NT_SIGNATURE &&
           get(base + header + 8, stamp) && stamp == kBuild;
}

// By its stamp, not its name: VODKA loads the game from a copy called larp-image-<something>.dll.
uintptr_t findModule() {
    HANDLE all = INVALID_HANDLE_VALUE;  // Windows may refuse while something else is being loaded
    for (int i = 0; i < 20 && all == INVALID_HANDLE_VALUE; i++) all = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (all == INVALID_HANDLE_VALUE) return 0;
    uintptr_t found = 0;
    MODULEENTRY32W m = {};
    m.dwSize = sizeof m;
    for (BOOL more = Module32FirstW(all, &m); more && !found; more = Module32NextW(all, &m))
        if (const auto base = reinterpret_cast<uintptr_t>(m.modBaseAddr); m.modBaseSize > 0xABBEECC && stamped(base)) found = base;
    CloseHandle(all);
    return found;
}

// A part of an entity: the game keeps each kind of part in a table of its own.
bool partIn(uintptr_t table, uint32_t id, uint32_t kind, uint64_t least, uintptr_t& out) {
    // All of a table's head at once: each reading costs about 0.5 us, however long it is
    uint8_t head[0x24] = {};
    if (!get(table, head)) return false;
    const auto kinds = in<uint32_t>(head, 0);
    const auto map = in<uintptr_t>(head, 0x0C), pools = in<uintptr_t>(head, 0x1C);
    if (kind >= kinds || kinds > 0x400 || !isPointer(map) || !isPointer(pools)) return false;
    uint16_t slot = 0xFFFF;
    if (!get(map + 2 * (static_cast<uintptr_t>(id & 0x1FFFF) * kinds + kind), slot) || slot == 0xFFFF) return false;
    struct { uintptr_t start; uint64_t size; } pool{};
    if (!get(pools + 16 * static_cast<uintptr_t>(kind), pool) || pool.start < 0x10000 || (pool.start & 7) || pool.size < least || pool.size > 0x40000) return false;
    out = pool.start + slot * pool.size;
    return !(out & 7);
}
bool isKind(uint32_t id, bool vehicle) { return (id & 0x3E0000) == (vehicle ? 0x40000u : 0x60000u) && !(id & 0x10000); }
bool part(uintptr_t base, uint32_t id, bool vehicle, uint32_t kind, uint64_t least, uintptr_t& out) {
    return isKind(id, vehicle) && partIn(base + (vehicle ? 0xABBDFE4 : 0xABBEECC), id, kind, least, out);
}

// The vehicle the player's ped is in, by its own two notes about it.
bool vehicleOf(uintptr_t base, uintptr_t& vehicle) {
    uintptr_t ped = 0, about = 0;
    uint8_t type = 0, seated = 0, start[0x70] = {};  // the ped's, from 0x30 on
    uint32_t flags = 0;
    if (!getPointer(base + 0xAB56E38, ped) || !get(ped + 0x30, start) || start[0] != 3) return false;
    const auto id = in<uint32_t>(start, 0x6C);
    const auto isVehicle = [&] { return get(vehicle + 0x30, type) && type == 2; };
    if (part(base, id, false, 0x47, 0x8A0, about) && get(about + 0x10, flags) && (flags & 0x20) && getPointer(about + 0x898, vehicle) && isVehicle()) return true;
    return part(base, id, false, 0x46, 0xDB3, about) && get(about + 0xDB2, seated) && (seated & 1) && getPointer(about + 0xDA0, vehicle) && isVehicle();
}

}  // namespace

uintptr_t (*findGame)() = findModule;
int (*gearCount)() = [] { return readEngine().gears; };

bool open() {
    const uintptr_t base = findGame();
    g_base = base && stamped(base) ? base : 0;
    return g_base != 0;
}
void close() { setCorner(0), g_base = 0; }
bool ready() { return g_base != 0; }

Engine readEngine() {
    const uintptr_t base = g_base;
    Engine e;
    uintptr_t vehicle = 0, about = 0, engine = 0;
    uint32_t after = 0;
    uint8_t body[0x5F] = {};  // the vehicle's, from 0x9C on
    if (!base || !vehicleOf(base, vehicle) || !get(vehicle + 0x9C, body)) return e;
    const auto id = in<uint32_t>(body, 0);
    if (struct { int32_t now, a, b, c, count, d, e, f, reverse, first; } g{}; part(base, id, true, 0x10, 0xFC, about) && get(about + 0xD4, g)) {
        const bool sane = g.count >= 1 && g.count <= 32 && g.first >= 0 && g.first < g.count && g.now >= -1 && g.now < g.count;
        const int gear = g.reverse >= 0 && g.reverse < g.first && g.now == g.reverse ? -1 : g.now < g.first ? 0 : g.now - g.first + 1;
        if (sane && gear <= 10) e.gearKnown = true, e.gear = gear, e.gears = g.count;
    }
    uint8_t motor[0x54] = {}, turning[0x40] = {};  // the part from 0xA4 on, and what it points to from 0x34 on
    const bool hasMotor = part(base, id, true, 0x12, 0xF8, about) && get(about + 0xA4, motor);
    engine = in<uintptr_t>(motor, 0x4C);
    if (hasMotor && isPointer(engine) && get(engine + 0x34, turning))
        if (const auto now = in<float>(turning, 0), most = in<float>(turning, 0x3C); std::isfinite(now) && std::isfinite(most) && most >= 50 && most <= 4000 && now >= 0 && now <= 1.6f * most)
            e.revsKnown = true, e.rpm = now * kRpmPerRadian, e.maxRpm = most * kRpmPerRadian;
    // Nitrous: what is left and what the tank holds, where _SET_NITROUS_LEVEL, _OVERRIDE_NITROUS_CAPACITY and _HAS_NITROUS look.
    // Watched in the game on 2026-12-23 while the player used it: tests/data/nitrous-2026-12-23.log
    if (const struct { float left, holds; } tank{in<float>(motor, 0), in<float>(motor, 4)}; hasMotor)
        if (std::isfinite(tank.left) && std::isfinite(tank.holds) && tank.holds > 0.001f && tank.holds < 10000 && tank.left > -0.05f * tank.holds && tank.left < 1.05f * tank.holds)
            e.nosKnown = true, e.nos = 100 * (tank.left < 0 ? 0 : tank.left > tank.holds ? 1 : tank.left / tank.holds);
    // Its kind, where the game itself looks to tell planes, helicopters and airships from the rest
    if (const uint8_t type = body[0x5E]; type <= 14) e.type = type;
    // Another vehicle took its place meanwhile: these numbers may be half of each.
    if (!get(vehicle + 0x9C, after) || after != id) return {};
    return e;
}

// The game's functions read the same places: GET_ENTITY_ROTATION the entity's sides at +0x40 (right, nose, up), and
// GET_LANDING_GEAR_STATE part 0x1A, whose state it looks up in a list (disassembly, 2026-12-27).
Pose readPose() {
    const uintptr_t base = g_base;
    Pose p;
    uintptr_t vehicle = 0, about = 0;
    uint32_t id = 0, after = 0;
    float side[3][4] = {};
    if (!base || !vehicleOf(base, vehicle) || !get(vehicle + 0x9C, id) || !get(vehicle + 0x40, side)) return p;
    const auto times = [&side](int a, int b) { return side[a][0] * side[b][0] + side[a][1] * side[b][1] + side[a][2] * side[b][2]; };
    for (int i = 0; i < 3; i++)
        if (!(std::fabs(times(i, i) - 1) < 0.05f) || !(std::fabs(times(i, (i + 1) % 3)) < 0.05f)) return p;  // not three sides square to each other
    if (struct { uint32_t count; uint8_t between[0x28]; uint32_t state; } legs{}; part(base, id, true, 0x1A, 0x44, about) && get(about + 0x14, legs) && legs.count > 0 && legs.count < 100) {
        constexpr int states[] = {1, 2, 1, 2, 3, 3, 3, 3, 4};
        p.legs = legs.state >= 5 && legs.state <= 13 ? states[legs.state - 5] : 0;
    }
    if (!get(vehicle + 0x9C, after) || after != id) return {};
    p.known = true;
    p.heading = compass(side[1][0], side[1][1]);
    p.pitch = std::asin(std::clamp(side[1][2], -1.0f, 1.0f)) * kDegrees;
    p.roll = std::atan2(-side[0][2], side[2][2]) * kDegrees;
    return p;
}

// Where the game's own functions look (SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER, IS_VEHICLE_STOLEN, _RESET_VEHICLE_NUMBER_PLATE_TEXT,
// _GET_VEHICLE_YEAR_FROM_MODEL), and seen in the game on 2026-12-22 with street cars and one registered at a Pay 'n' Spray.
CarFile readCar() {
    const uintptr_t base = g_base;
    CarFile c;
    uintptr_t vehicle = 0, about = 0;
    uint32_t id = 0, after = 0, flags = 0;
    uint8_t kind = 0xFF;
    if (!base || !vehicleOf(base, vehicle) || !get(vehicle + 0x9C, id) || !isKind(id, true)) return c;
    // What the game knows of its model, and in it the hash of the sort its files give it (read in the running game 2026-12-25)
    if (uint32_t sort = 0; getPointer(vehicle + 0x20, about) && get(about + 0x120, sort)) c.army = sort == 0x5308FFD7;
    const uintptr_t table = base + 0xABBF834;
    // A vehicle nobody has used yet has no part for the flags
    if (get(table + 0x42, kind) && kind != 0xFF && partIn(table, id, kind, 0xE4, about) && get(about + 0xE0, flags)) c.owned = flags & 2, c.stolen = flags & 8;
    if (char text[8]; get(table + 0x64, kind) && kind != 0xFF && partIn(table, id, kind, 0x510, about) && get(about + 0x508, text)) {
        bool good = true, blank = true;
        for (const char ch : text) good = good && ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' '), blank = blank && ch == ' ';
        if (good && !blank) memcpy(c.plate, text, sizeof text);
    }
    if (!get(vehicle + 0x9C, after) || after != id) return {};
    c.known = true, c.id = id;
    return c;
}

int readYear(uint64_t model) {
    const uintptr_t base = g_base;
    uintptr_t list = 0, offsets = 0, start = 0, about = 0;
    uint32_t count = 0;
    if (!base || !model || !getPointer(base + 0xA922F30, list) || !get(list + 0x14, count) || count > 5000 || !getPointer(list + 0x18, offsets) || !getPointer(base + 0xAB83EC0, start)) return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = 0;
        uint64_t key = 0;
        if (!get(offsets + 4 * static_cast<uintptr_t>(i), offset) || !offset || !get(start + offset + 0x20, key) || key != model) continue;
        uint8_t there = 0;
        int32_t year = 0;
        if (!get(start + offset + 0x19, there) || there != 1 || !getPointer(start + offset + 0x10, about) || !get(about + 0x14, year)) return 0;
        return year >= 1900 && year <= 2100 ? year : 0;
    }
    return 0;
}

uint32_t readMenus() {
    const uintptr_t base = g_base;
    if (!base) return 0;
    uint32_t bits = 0, bit = 1;
    uint8_t flag = 0;
    constexpr uintptr_t kFlags[] = {0x9848C01, 0xABBE2E0, 0xABBE2E1, 0x7446278};
    for (const uintptr_t at : kFlags) {
        if (get(base + at, flag) && flag) bits |= bit;
        bit <<= 1;
    }
    // The menus of the d-pad (left, right and down), while they're open: seen in the game on 2026-12-22, together with the
    // buttons. It rises with the pause menu too.
    if (get(base + 0x9E2FF10, flag) && flag == 1) bits |= kPadMenu;
    return bits;
}

bool readCinema() {
    const uintptr_t base = g_base;
    uintptr_t usual = 0;
    uint8_t cameras[0x80] = {};  // the one in use is the last of them
    if (!base || !get(base + 0x98C1470, cameras)) return false;
    const auto now = in<uintptr_t>(cameras, 0x78);
    if (isPointer(now) && getPointer(base + 0x99FECE8, usual) && now != usual) return true;
    for (int i = 0; i < 2; i++) {
        uint64_t state = 0;
        const auto other = in<uintptr_t>(cameras, 8 * static_cast<size_t>(i));
        if (!isPointer(other)) continue;
        if (other == now) return true;
        if (get(other + 0x258, state) && !(state >> 48 & 0xFF) && static_cast<uint32_t>(state) < 3) return true;
    }
    return false;
}

// The list the game shows them from: found by its name among those of its scripts, the object by its number in the table of
// theirs, and checked by its class. VISE's source (core/src/game_ui.cpp) told where; seen in the game on 2026-12-28.
// The phone in the player's hand: the game's list of its screens by name has the phone's own as long as it is out, in its apps too. Seen in the game on
// 2026-12-31, three times out and away; the function 0x7030AF245D52AA90 said "no" again after a moment, with the phone still in the hand
int readPhone() {
    constexpr uint32_t kName = 0x5AF9E133, kClass = 0x910D6A0F;
    const uintptr_t base = g_base;
    uint32_t groups = 0, hash = kName;
    uintptr_t names = 0;
    if (!base || !get(base + 0x9E24948, groups) || !groups || groups > 4096 || (groups & (groups - 1)) || !getPointer(base + 0x9E24950, names)) return -1;
    hash = (hash ^ hash >> 16) * 0x85EBCA6B, hash = (hash ^ hash >> 13) * 0xC2B2AE35, hash ^= hash >> 16;
    for (uint32_t i = 0; i < std::min(groups, 16u); i++) {
        struct { uint8_t used[16]; struct { uint32_t name, gap; uintptr_t about; uint64_t more; } entry[16]; } group;
        static_assert(sizeof group == 0x190);
        if (!get(names + sizeof group * static_cast<uintptr_t>((hash >> 7) + i & (groups - 1)), group)) return -1;
        bool last = false;
        for (int n = 0; n < 16; n++) {
            last = last || group.used[n] == 0x80;
            if (group.used[n] != (hash & 0x7F) || group.entry[n].name != kName) continue;
            uint32_t type = 0;
            return group.entry[n].about >= 0x10000 && get(group.entry[n].about + 0x4C8, type) && type == kClass ? 1 : -1;
        }
        if (last) return 0;
    }
    return -1;
}

int readNotices() {
    constexpr uint32_t kName = 0x82EA56E5, kClass = 0x16978FA7, kGroup = 0x190;
    const uintptr_t base = g_base;
    uint32_t groups = 0, hash = kName;
    uintptr_t names = 0, objects = 0, table = 0, kind = 0, list = 0;
    if (!base || !get(base + 0x9E24948, groups) || !groups || groups > 4096 || (groups & (groups - 1)) || !getPointer(base + 0x9E24950, names) || !getPointer(base + 0xABC3C30, objects)) return -1;
    hash = (hash ^ hash >> 16) * 0x85EBCA6B, hash = (hash ^ hash >> 13) * 0xC2B2AE35, hash ^= hash >> 16;
    for (uint32_t i = 0; i < std::min(groups, 16u); i++) {
        struct { uint8_t used[16]; struct { uint32_t name, gap; uintptr_t about; uint64_t more; } entry[16]; } group;
        static_assert(sizeof group == kGroup);
        if (!get(names + kGroup * static_cast<uintptr_t>((hash >> 7) + i & (groups - 1)), group)) return -1;
        bool last = false;
        for (int n = 0; n < 16; n++) {
            last = last || group.used[n] == 0x80;
            if (group.used[n] != (hash & 0x7F) || group.entry[n].name != kName) continue;
            struct { uint32_t handle, thread, type; } about{};
            uint32_t step = 0, type = 0;
            int32_t count = 0;
            uint64_t object = 0;
            if (group.entry[n].about < 0x10000 || !get(group.entry[n].about + 0x4C0, about) || (about.handle & 0x8000000F) != 0x80000002 || about.type != kClass) return -1;
            if (!getPointer(objects + 0x1590 + 2 * 0x40, table) || !get(objects + 0x159C + 2 * 0x40, step) || step < 8 || step > 64) return -1;
            if (!get(table + static_cast<uintptr_t>(about.handle >> 4 & 0xFFFF) * step, object)) return -1;
            object &= (1ull << 56) - 1;
            if (!getPointer(object, kind) || !get(kind + 0x18, type) || type != kClass || !getPointer(object + 0x28, list) || !get(list + 0x10, count)) return -1;
            return count >= 0 && count <= 256 ? count : -1;
        }
        if (last) break;
    }
    return -1;
}

// ---------- The HUD's bottom right corner ----------
// Read in the running game on 2026-12-31: a tree of parts. The corner (928 x 1009) holds one panel (864 x 953) at its bottom, with a margin of 56 below it. In a race the game works out the places
// anew all the time, so a place that is written is gone at once. The margins are what it works them out from. The panel's own margin below counts for nothing: the corner has it
// stand at the top (0x140591860). The corner itself stands at the bottom of its slot: a larger margin below the CORNER puts all of it higher.
namespace {
constexpr uintptr_t kHudRoot = 0x74E40B0, kCornerClass = 0x6312440, kPanelClass = 0x6310470;
constexpr uint32_t kCornerName = 0x3E2D9D4B, kNotShown = 0xC00, kToPlace = 0x40;
constexpr size_t kBelow = 0x3C, kAbove = 0x34, kOffsetY = 0xAC, kY = 0x124, kHeight = 0x11C;  // the margins; the place in the parent, and on the screen
constexpr size_t kAlign = 0x64, kSlot = 0xA4, kSize = 0xB4;  // up and down: how it stands in its slot (2: at the bottom), how high that is, and itself
struct Piece {
    uint8_t all[0x178];
    float f(size_t at) const { return in<float>(all, at); }
    uint32_t flags() const { return in<uint32_t>(all, 0x148); }
    uint32_t count() const { return in<uint32_t>(all, 0x16C); }
    uintptr_t list() const { return in<uintptr_t>(all, 0x170); }
};
struct {
    uintptr_t panel = 0, corner = 0;  // the ones that are moved, 0: none
    Way way = Way::Margin;
    float home = 0, given = 0;     // the number that is changed: as the game had it, and ours
    float foot = 0;                // where the corner ended on the screen before
    int undone = 0;
    bool failed = false;
} g_moved;

bool sane(float v, float most) { return std::isfinite(v) && std::fabs(v) <= most; }
bool firstChild(const Piece& p, uintptr_t& out) { return p.count() && p.count() <= 64 && isPointer(p.list()) && getPointer(p.list(), out); }
bool isCorner(uintptr_t base, uintptr_t at, Piece& p) { return get(at, p) && in<uintptr_t>(p.all, 0) == base + kCornerClass && in<uint32_t>(p.all, 0x84) == kCornerName; }
bool findCorner(uintptr_t base, Piece& corner, uintptr_t& at, Piece& panel, Piece& canvas, uintptr_t* holder = nullptr) {  // AT: of the panel, HOLDER: of the corner
    at = base + kHudRoot;
    uintptr_t one = 0;
    Piece root;
    if (!get(at, root) || !firstChild(root, at) || !get(at, root) || !firstChild(root, at) || !get(at, canvas) || !isPointer(canvas.list())) return false;
    const uint32_t n = std::min(canvas.count(), 32u);
    for (uint32_t i = 0; i < n; i++)
        if (getPointer(canvas.list() + 8 * i, one) && isCorner(base, one, corner)) {
            const auto good = [&] { return get(at, panel) && in<uintptr_t>(panel.all, 0) == base + kPanelClass && panel.f(kBelow) >= 0 && panel.f(kBelow) < 4000; };
            if (holder) *holder = one;
            if (!corner.count() || corner.count() > 64 || !isPointer(corner.list())) return false;
            for (uint32_t k = 0; g_moved.panel && k < corner.count(); k++)  // ours, whatever has come beside it: it has to be able to go back
                if (getPointer(corner.list() + 8 * k, at) && at == g_moved.panel) return good();
            return corner.count() == 1 && getPointer(corner.list(), at) && good();
        }
    return false;
}
// What the game itself calls after such a change: it and all in it have to be placed on the screen again. Its next pass then reckons the place anew from the margins and the offset
// (0x14530EAF0). The offset it puts back to 0 by itself, the margin stays: so the margin is the way, and only the placing was missing
bool callGame(uintptr_t game, uintptr_t part, Way) {
    constexpr uint8_t kPlace[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x41, 0x00};
    const uintptr_t at = game + 0x76BEE0;
    uint8_t now[sizeof kPlace];
    if (!get(at, now) || memcmp(now, kPlace, sizeof now)) return false;
    if (!part) return true;
    __try {
        reinterpret_cast<void (*)(uintptr_t)>(at)(part);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
constexpr size_t numberOf(Way way) { return way == Way::Margin ? kBelow : kOffsetY; }
// The box of all that shows, from the part's own corner. LEFT: how many pieces may still be looked at
void boxOfAll(const Piece& p, const Piece& part, int depth, int& left, float (&box)[4]) {
    uintptr_t kids[64];
    const uint32_t n = p.count();
    if (!n || n > 64) {
        const float x = p.f(0x120) - part.f(0x120), y = p.f(0x124) - part.f(0x124), w = p.f(0x118), h = p.f(0x11C);
        if (n || !sane(x, 9000) || !sane(y, 9000) || !sane(w, 9000) || !sane(h, 9000) || w <= 0 || h <= 0) return;  // one that has never been shown can hold anything
        box[0] = std::min(box[0], x), box[1] = std::min(box[1], y), box[2] = std::max(box[2], x + w), box[3] = std::max(box[3], y + h);
        return;
    }
    SIZE_T read = 0;
    if (depth > 12 || !isPointer(p.list()) || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(p.list()), kids, n * sizeof kids[0], &read) || read != n * sizeof kids[0]) return;
    for (uint32_t i = 0; i < n && left > 0; i++) {
        Piece kid;
        if (!isPointer(kids[i]) || !get(kids[i], kid)) continue;
        left--;
        if (!(kid.flags() & kNotShown) && kid.all[0x157]) boxOfAll(kid, part, depth + 1, left, box);
    }
}
}  // namespace
bool (*tellGame)(uintptr_t, uintptr_t, Way) = callGame;
bool cornerMoved() { return g_moved.panel != 0; }
bool cornerFailed() { return g_moved.failed; }
bool cornerNumbers(CornerNumbers& n) {
    uintptr_t at = 0;
    Piece corner, panel, canvas;
    if (!g_base || !findCorner(g_base, corner, at, panel, canvas)) return false;
    return n = {corner.f(kBelow), panel.f(kOffsetY), corner.f(kHeight), panel.f(kY), corner.flags(), in<uint32_t>(corner.all, 0x14C), in<uint32_t>(corner.all, kAlign), corner.f(kOffsetY), corner.f(kSlot), corner.f(kSize), corner.f(kY)}, true;
}
int cornerUndone() { return g_moved.undone; }

Corner readCorner() {
    Corner c;
    const uintptr_t base = g_base;
    uintptr_t at = 0;
    Piece corner, panel, canvas;
    if (!base || !findCorner(base, corner, at, panel, canvas)) return c;
    c.found = true;
    c.hudW = canvas.f(0x118), c.hudH = canvas.f(kHeight);
    if (!(c.hudW >= 600 && c.hudW <= 16000 && c.hudH >= 400 && c.hudH <= 9000) || (corner.flags() & kToPlace)) return c;
    for (const size_t i : {kHeight, kY, size_t{0x120}}) if (!sane(corner.f(i), 16000) || !sane(panel.f(i), 16000)) return c;
    if (corner.f(kY) + corner.f(kHeight) > c.hudH + 2) return c;  // it grew down over the screen's edge with our margin: nothing in it went up
    // Its place has to follow from its margin as it is understood here, or else nothing is known
    const bool byMargin = g_moved.way == Way::Margin, ours = g_moved.panel == at && std::fabs((byMargin ? corner : panel).f(numberOf(g_moved.way)) - g_moved.given) < 0.01f;
    const float below = ours && byMargin ? g_moved.home : corner.f(kBelow), offset = ours && !byMargin ? g_moved.home : panel.f(kOffsetY), most = ours ? std::fabs(g_moved.given - g_moved.home) : 0;
    if (in<uint32_t>(corner.all, kAlign) != 2 || !sane(below, 4000) || !sane(offset, 9000)) return c;
    // How much higher the corner is than it would be without us: seen on the screen once it is moved, whichever way its slot grows
    const float stands = ours && byMargin ? g_moved.foot - corner.f(kY) - corner.f(kHeight) : corner.f(kOffsetY) + corner.f(kSlot) - corner.f(kSize) - below - corner.f(kY);
    const float went = stands + corner.f(kY) + panel.f(kAbove) + offset - panel.f(kY);                   // and with it what is in it
    if (!(went > -2 && went < most + 2)) return c;
    c.known = true, c.went = went;
    if ((corner.flags() | panel.flags()) & kNotShown) return c;
    float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    int left = 300;
    if (panel.count()) boxOfAll(panel, panel, 0, left, box);
    if (box[2] <= box[0] || box[3] <= box[1]) return c;
    c.shown = true, c.x = panel.f(0x120) + box[0], c.y = panel.f(kY) + went + box[1], c.w = box[2] - box[0], c.h = box[3] - box[1];
    return c;
}

bool setCorner(float up, Way way) {
    const uintptr_t base = g_base;
    if (!(up > 0) && !g_moved.panel) return true;
    if (up > 0 && (g_moved.failed || !tellGame(base, 0, way))) {  // not this way: what is moved goes back
        setCorner(0, way);
        return false;
    }
    if (g_moved.panel && up > 0 && g_moved.way != way) setCorner(0, way);  // back first, the way it came
    uintptr_t at = 0, holder = 0;
    Piece corner, panel, canvas;
    if (!base) return false;
    const bool whole = findCorner(base, corner, at, panel, canvas, &holder);
    if (!whole && (!holder || up > 0 || g_moved.way != Way::Margin)) return false;  // for a moment, maybe: where its home is isn't forgotten. The corner's margin goes back whatever is in it
    if (!g_moved.panel) g_moved.way = way;
    const size_t number = numberOf(g_moved.way);
    const bool byMargin = g_moved.way == Way::Margin;
    const uintptr_t its = byMargin ? holder : at;  // whose number it is
    const float now = (byMargin ? corner : panel).f(number);
    if (!sane(now, 9000)) return false;
    if (byMargin ? g_moved.corner != holder : g_moved.panel != at) g_moved.home = g_moved.given = now, g_moved.foot = corner.f(kY) + corner.f(kHeight);  // another one than before: never touched
    g_moved.panel = at, g_moved.corner = holder;
    if (std::fabs(now - g_moved.given) >= 0.01f) g_moved.undone++, g_moved.home = g_moved.given = now;
    const float want = !(up > 0) ? g_moved.home : g_moved.way == Way::Margin ? g_moved.home + up : g_moved.home - up;
    if (std::fabs(want - now) >= 0.01f) {
        SIZE_T wrote = 0;
        if (!WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(its + number), &want, sizeof want, &wrote) || wrote != sizeof want) return false;
        g_moved.given = want;
        if (!g_moved.failed) g_moved.failed = !tellGame(base, its, g_moved.way);
    }
    if (!(up > 0)) g_moved.panel = g_moved.corner = 0;
    return !g_moved.failed;
}

}  // namespace sp::gamemem
