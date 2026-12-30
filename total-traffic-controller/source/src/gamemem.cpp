// Read only. The menus: the same as in Vice Speedometer.
#include "gamemem.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace sp::gamemem {
namespace {

constexpr uint32_t kBuild = 0x6AF783D4;  // the PE time stamp of 1.0.2.1
std::atomic<uintptr_t> g_base{0};
std::atomic<uint32_t> g_size{0};         // of the game in memory

template <typename T>
bool get(uintptr_t at, T& out) {
    SIZE_T read = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof out, &read) && read == sizeof out;
}
bool getMany(uintptr_t at, void* out, size_t bytes) {
    SIZE_T read = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, bytes, &read) && read == bytes;
}
bool getPointer(uintptr_t at, uintptr_t& out) {
    return get(at, out) && out >= 0x10000 && out <= 0x7FFFFFFEFFFFull && !(out & 7);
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

// The game's lists of vehicles and of people, laid out as VISE reads them (scarlett_runtime.cpp, 0.9.8). A place is taken when
// its state has all the bits of the mask, in both lists: the game's 0x4FDEC90, and seen in the running game on 2026-12-23, where
// those are exactly as many as "used" says. A free one has the number of the next free one there.
struct Pool { uintptr_t items; uint32_t size, most, used, a; uintptr_t pages; uint64_t free; uintptr_t states; uint32_t mask, b; };
static_assert(sizeof(Pool) == 0x38);
constexpr uintptr_t kCars = 0xABBE8C8, kPeople = 0xABB6918;
constexpr size_t kItem = 0x100;
bool pool(uintptr_t base, uintptr_t which, Pool& p) {
    uintptr_t at = 0;
    if (!base || !getPointer(base + which, at) || !get(at, p) || p.items < 0x10000 || p.states < 0x10000 || !p.most || p.most > 4096) return false;
    return which == kCars ? p.size == kItem && p.mask == 0x1FFFF : p.size >= kItem && p.size <= 0x1000 && p.mask != 0;
}
bool taken(const Pool& p, uint32_t state) { return (state & p.mask) == p.mask; }
template <typename T>
T in(const uint8_t* item, size_t at) {
    T v;
    memcpy(&v, item + at, sizeof v);
    return v;
}
// What is the same for all of a list is read once each time the list is (readAll): reading is slow, and there are hundreds.
template <typename Key, typename Value, size_t N>
struct Once {
    struct { Key key; Value value; bool good; } all[N];
    size_t count = 0;
    template <typename Read>
    const Value* find(const Key& key, Read&& read) {
        for (size_t i = 0; i < count; i++)
            if (all[i].key == key) return all[i].good ? &all[i].value : nullptr;
        const size_t at = count < N ? count++ : N - 1;
        all[at].key = key, all[at].value = {}, all[at].good = read(all[at].value);
        return all[at].good ? &all[at].value : nullptr;
    }
};
struct ColumnKey { uintptr_t table; uint32_t column; bool operator==(const ColumnKey& o) const { return table == o.table && column == o.column; } };
struct Column { uint32_t columns; uintptr_t map, start; uint64_t size; };
Once<ColumnKey, Column, 16> g_columns;
Once<uintptr_t, bool, 64> g_functions;
Once<uintptr_t, uintptr_t, 4> g_marks;
void readAnew() { g_columns.count = g_functions.count = g_marks.count = 0; }

// The game keeps the parts of things in tables, one per kind of thing: a map says which row of a column is whose. The row, or 0.
uintptr_t part(uintptr_t table, uint32_t id, uint32_t column) {
    const Column* c = g_columns.find({table, column}, [&](Column& out) {
        uintptr_t parts = 0;
        struct { uintptr_t start; uint64_t size; } rows = {};
        if (!get(table + 0x14, out.columns) || column >= out.columns || out.columns > 0x400 || !getPointer(table + 0x20, out.map) || !getPointer(table + 0x30, parts)) return false;
        if (!get(parts + 16 * static_cast<uintptr_t>(column), rows)) return false;
        out.start = rows.start, out.size = rows.size;
        return rows.start >= 0x10000 && !(rows.start & 7) && rows.size && rows.size < 0x100000;
    });
    uint16_t slot = 0xFFFF;
    if (!c || !get(c->map + 2 * (static_cast<uintptr_t>(id & 0x1FFFF) * c->columns + column), slot) || slot == 0xFFFF) return 0;
    return c->start + slot * c->size;
}
// Its functions are the game's, so it isn't still being put together.
bool built(uintptr_t base, const uint8_t* item) {
    const uintptr_t table = in<uintptr_t>(item, 0), end = base + g_size;
    if (table < base || table >= end - 16 || (table & 7)) return false;
    return g_functions.find(table, [&](bool&) {
        uintptr_t second = 0;
        return get(table + 8, second) && second >= base && second < end;
    }) != nullptr;
}
// Those with this mark both searches leave out before they look at any part (0x4E238F0)
bool marked(uintptr_t base, uint32_t id) {
    const uintptr_t* marks = g_marks.find(base + 0x7C331C8, [&](uintptr_t& out) { return get(base + 0x7C331C8, out); });
    uint8_t mark = 0;
    return (id & 0x1FFFF) != 0x1FFFF && marks && get(*marks + (id & 0x1FFFF), mark) && mark & 2;
}
// The other sort it leaves out: 5 and 6 in a second table (0x4E23920)
bool leftOut(uintptr_t base, uint32_t id) {
    const uintptr_t* levels = g_marks.find(base + 0x7C331D8, [&](uintptr_t& out) { return get(base + 0x7C331D8, out); });
    uint8_t level = 0;
    return (id & 0x1FFFF) != 0x1FFFF && levels && get(*levels + (id & 0x1FFFF), level) && (level == 5 || level == 6);
}
// Whether GET_CLOSEST_PED can come across the person: they have what it takes for granted (0x4DA10F0 and what follows 0x4BEBB60).
bool wholePerson(uintptr_t base, const uint8_t* item) {
    const uint32_t id = in<uint32_t>(item, 0x9C);
    if (marked(base, id)) return true;
    const uintptr_t row = (id >> 17 & 0x1F) == 3 ? part(base + 0xABBEEB8, id, 0x46) : 0;
    uintptr_t tasks = 0;
    int32_t now = 0;
    uint64_t entry = 0;
    return row && built(base, item) && getPointer(row + 0x650, tasks) && get(tasks + 0x10, now) && now < 0x1000 && get(tasks + 0x48, entry) && (now < 0 || get(tasks + 0x20 + 8 * static_cast<uintptr_t>(now), entry));
}
// Whether the vehicle has the part GET_CLOSEST_VEHICLE takes for granted, filled in (0x4EB3780, 0x4AAD563), and everybody in it
// is whole too: it asks the same about them as GET_CLOSEST_PED.
bool wholeCar(uintptr_t base, uintptr_t at, const uint8_t* item, const Pool& crowd, bool& empty) {
    const uint32_t id = in<uint32_t>(item, 0x9C);
    const uintptr_t table = base + 0xABBF3B0 + 0x238 * static_cast<uintptr_t>(id >> 17 & 0x1F);
    uint8_t column = 0xFF;
    uintptr_t whose = 0;
    uint32_t seats[16];
    if (!built(base, item) || !get(table + 0x77, column) || column == 0xFF) return false;
    const uintptr_t row = part(table, id, column);
    if (!row || !get(row + 8, whose) || (whose & ~uintptr_t{15}) != at || !get(row + 0x84, seats)) return false;
    empty = std::all_of(std::begin(seats), std::end(seats), [](uint32_t who) { return who == 0x1FFFF; });
    for (const uint32_t who : seats) {
        const uint32_t slot = who & 0x1FFFF;
        uint32_t state = 0;
        if (who == 0x1FFFF) continue;
        if (slot >= crowd.most || !get(crowd.states + 4 * static_cast<uintptr_t>(slot), state)) return false;
        if (!taken(crowd, state) || (state & 0x7FE0000) != (who & 0xFFFE0000)) continue;  // no longer there: the game skips it too
        uint8_t person[kItem];
        if (!get(crowd.items + static_cast<uintptr_t>(slot) * crowd.size, person) || !wholePerson(base, person)) return false;
        // Of those sitting in it another part is used as well (0x4D4F66)
        if (!marked(base, in<uint32_t>(person, 0x9C)) && !part(base + 0xABBEEB8, in<uint32_t>(person, 0x9C), 0x12)) return false;
    }
    return true;
}
// The game only gives a list the memory it has needed so far, so what lies further on can't be read (seen on 2026-12-23: 256 of
// 700 places). Which items could: in blocks, as most of what isn't there is a long stretch, and one by one where a block can't.
std::vector<bool> readItems(uintptr_t at, size_t size, std::vector<uint8_t>& out) {
    const size_t count = out.size() / size, block = std::max<size_t>(1, 0x1000 / size);
    std::vector<bool> there(count, true);
    if (getMany(at, out.data(), out.size())) return there;
    for (size_t i = 0; i < count; i += block) {
        const size_t some = std::min(block, count - i);
        if (getMany(at + i * size, out.data() + i * size, some * size)) continue;
        for (size_t k = i; k < i + some; k++) there[k] = getMany(at + k * size, out.data() + k * size, size);
    }
    return there;
}
bool readAll(uintptr_t which, std::vector<Thing>& out) {
    out.clear(), readAnew();
    const uintptr_t base = g_base;
    Pool p{}, crowd{};
    if (!pool(base, which, p) || !pool(base, kPeople, crowd)) return false;
    std::vector<uint32_t> states(p.most);
    std::vector<uint8_t> items(static_cast<size_t>(p.most) * p.size);
    if (!getMany(p.states, states.data(), states.size() * 4)) return false;
    const std::vector<bool> there = readItems(p.items, p.size, items);
    const uint8_t type = which == kCars ? 2 : 3;
    for (uint32_t i = 0; i < p.most; i++) {
        const uint8_t* item = items.data() + static_cast<size_t>(i) * p.size;
        const bool readable = there[i];
        Thing c;
        c.slot = i, c.state = states[i];
        if (!taken(p, states[i])) {
            // Its place is free again, but what was there may not have left the game's other lists yet
            if (!readable || item[0x30] != type || (in<uint32_t>(item, 0x9C) & 0x1FFFF) != i || !built(base, item)) continue;
            c.leaving = true;
        } else if (!readable) {
            c.placed = false, out.push_back(c);
            continue;
        }
        c.type = item[0x30];
        // The place is kept within a square of 32 m, and which square
        c.x = in<float>(item, 0x70) + 32.0f * in<int16_t>(item, 0x7C), c.y = in<float>(item, 0x74) + 32.0f * in<int16_t>(item, 0x7E), c.z = in<float>(item, 0x78);
        c.placed = item[0x30] == type && std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z);
        if (c.leaving && !c.placed) continue;
        if (c.placed && !c.leaving) {
            if (!get(in<uintptr_t>(item, 0x20) + 0x60, c.key)) c.key = 0;
            c.whole = c.key && (which == kCars ? wholeCar(base, p.items + static_cast<uintptr_t>(i) * p.size, item, crowd, c.empty) : wholePerson(base, item));
        }
        if (which == kPeople && !c.leaving) c.skipped = marked(base, in<uint32_t>(item, 0x9C)) || leftOut(base, in<uint32_t>(item, 0x9C));
        // Part 0x1E, as 0x4E68150 finds it; the version in use is noted there (0x3D4550F)
        c.id = in<uint32_t>(item, 0x9C);
        if (const uint32_t id = c.id; which == kCars && c.placed && !c.leaving && (id >> 17 & 0x1F) == 2)
            if (const uintptr_t row = part(base + 0xABBDFD0, id, 0x1E)) c.dressable = get(row + 0x2E4, c.version);
        out.push_back(c);
    }
    return true;
}
// Still the same one in its place
bool there(const Thing& c) {
    Pool p{};
    uint32_t state = 0, id = 0;
    return c.id && c.dressable && pool(g_base, kCars, p) && c.slot < p.most && get(p.states + 4 * static_cast<uintptr_t>(c.slot), state) && state == c.state && taken(p, state) &&
           get(p.items + static_cast<uintptr_t>(c.slot) * p.size + 0x9C, id) && id == c.id;
}
// The own parts of a vehicle: how many at +0x304 of its part 0x1E, a list of pointers at +0x308, and each has its number at +0x20 (seen 2026-12-25)
bool readParts(const Thing& c, std::vector<uint32_t>& out) {
    out.clear();
    const uintptr_t base = g_base, row = there(c) ? part(base + 0xABBDFD0, c.id, 0x1E) : 0;
    uint32_t count = 0;
    uintptr_t list = 0;
    if (!row || !get(row + 0x304, count) || !count || count > 256 || !getPointer(row + 0x308, list)) return false;
    std::vector<uintptr_t> all(count);
    if (!getMany(list, all.data(), all.size() * sizeof(uintptr_t))) return false;
    for (const uintptr_t at : all) {
        uint32_t number = 0;
        if (!at || (at & 7) || !get(at + 0x20, number)) return out.clear(), false;
        out.push_back(number);
    }
    return true;
}
float readPower(const Thing& c) {
    const uintptr_t row = there(c) ? part(g_base + 0xABBDFD0, c.id, 0x12) : 0;
    float power = 0;
    return row && get(row + 0x174, power) && power >= 1 && power < 100000 ? power : 0;
}
// +0x680 of its part 0xD, where 0x1401A2A90 looks for them
uintptr_t readTags(const Thing& c, uint32_t (&now)[kTags]) {
    const uintptr_t row = there(c) ? part(g_base + 0xABBDFD0, c.id, 0xD) : 0;
    return row && get(row + 0x680, now) ? row + 0x680 : 0;
}
// Its script handle is in one of the extras that hang on it: a list from +0x10, bits at +0x18 say which kinds there are. The kind is the number at
// 0x7445E14, and an extra says its own with a function of just "mov eax, [that number]; ret" (0x144E8F440, 0x1404456C9).
bool readHandle(const Thing& c, uint64_t (&out)[2]) {
    const uintptr_t base = g_base;
    Pool p{};
    uint32_t state = 0, kind = 0, kinds = 0;
    if (!c.whole || !pool(base, kCars, p) || c.slot >= p.most || !get(p.states + 4 * static_cast<uintptr_t>(c.slot), state) || state != c.state || !taken(p, state)) return false;
    const uintptr_t at = p.items + static_cast<uintptr_t>(c.slot) * p.size, end = base + g_size;
    uintptr_t node = 0;
    if (!get(base + 0x7445E14, kind) || kind > 0x3D || !get(at + 0x18 + 4 * static_cast<uintptr_t>(kind >> 5), kinds) || !(kinds >> (kind & 31) & 1)) return false;
    if (!getPointer(at + 0x10, node)) return false;
    for (int i = 0; i < 64; i++) {
        uintptr_t extra = 0, table = 0, says = 0;
        uint8_t code[7] = {};
        int32_t off = 0;
        if (!getPointer(node, extra) || !getPointer(extra, table) || table < base || table >= end - 16 || !get(table + 8, says) || says < base || says >= end - 7 || !get(says, code)) return false;
        memcpy(&off, code + 2, 4);
        if (code[0] == 0x8B && code[1] == 0x05 && code[6] == 0xC3 && says + 6 + static_cast<intptr_t>(off) == base + 0x7445E14)
            return get(extra + 8, out) && out[0] && out[1];
        if (!getPointer(node + 8, node)) return false;
    }
    return false;
}
// As the game finds a model (0x1400BF810, 0x4E929D0) and the first of its marks (0x4E92980)
uintptr_t findModel(uint64_t key) {
    const uintptr_t base = g_base;
    uint32_t buckets = 0, count = 0, id = 0, size = 0;
    uintptr_t keys = 0, ids = 0, models = 0, model = 0;
    uint64_t same = 0;
    if (!base || !key || !get(base + 0x76D5CD4, buckets) || !buckets || buckets > 0x100000) return 0;
    const uintptr_t bucket = base + 0x76D5CD8 + 0x58 * static_cast<uintptr_t>(key % buckets);
    if (!get(bucket + 4, count) || !count || count > 4096 || !getPointer(bucket + 8, keys) || !get(bucket + 0x18, ids)) return 0;
    std::vector<uint64_t> all(count);
    if (!getMany(keys, all.data(), all.size() * 8)) return 0;
    const auto at = std::find(all.begin(), all.end(), key);
    if (at == all.end() || !get(ids + 4 * static_cast<uintptr_t>(at - all.begin()), id) || (id & 0x3FFFFF) == 0x3FFFFF) return 0;
    if (!getPointer(base + 0x76D5C98, models) || !get(base + 0x76D5CA0, size) || !size || size > 0x1000 || !getPointer(models + static_cast<uintptr_t>(id & 0x3FFFFF) * size, model)) return 0;
    return get(model + 0x60, same) && same == key ? model : 0;
}
int readKeptOut(uint64_t key) {
    const uintptr_t model = findModel(key);
    uint32_t mark = 0;
    uint8_t type = 0;
    if (!model || !get(model + 0x99, type) || !get(model + ((type & 7) == 6 ? 0x28C : 0x148), mark)) return -1;
    return static_cast<int>(mark & 1);
}
bool readCars(std::vector<Thing>& out) { return readAll(kCars, out); }
bool readPeople(std::vector<Thing>& out) { return readAll(kPeople, out); }
// The roads, laid out as in VISE's notes (docs/re-deep/zones-pathfind-scripts-1.0.2.1.md) and the game's own search
// (0x501AE20): 60 by 80 squares of 512 m, each with its points of 0x34 bytes, or nothing while it isn't loaded.
bool readRoads(float x, float y, float nearest, float farthest, std::vector<RoadPoint>& out) {
    constexpr size_t kPoint = 0x34, kMost = 20000;
    out.clear();
    const uintptr_t base = g_base;
    uintptr_t all = 0;
    if (!base || !std::isfinite(x) || !std::isfinite(y) || !getPointer(base + 0xA9E88C0, all)) return false;
    const auto column = [](float v) { return std::clamp(static_cast<int>(std::floor(v / 512)) + 30, 0, 59); };
    const auto row = [](float v) { return std::clamp(static_cast<int>(std::floor(v / 512)) + 40, 0, 79); };
    std::vector<uint8_t> points;
    for (int r = row(y - farthest); r <= row(y + farthest); r++)
        for (int c = column(x - farthest); c <= column(x + farthest); c++) {
            uintptr_t square = 0, start = 0;
            uint16_t count = 0;
            if (!getPointer(all + 0xC30 + 8 * static_cast<uintptr_t>(r * 60 + c), square) || !get(square + 8, count) || !count || !getPointer(square, start)) continue;
            points.resize(count * kPoint);
            if (!getMany(start, points.data(), points.size())) continue;
            for (size_t i = 0; i < count && out.size() < kMost; i++) {
                const uint8_t* p = points.data() + i * kPoint;
                if (in<uint32_t>(p, 0x0C) & 8) continue;       // water
                if (p[0x2C] != 2 || p[0x2E]) continue;         // a crossing or a dead end; a special one
                const RoadPoint at = {in<float>(p, 0), in<float>(p, 4), in<float>(p, 8)};
                if (const float d = std::hypot(at.x - x, at.y - y); std::isfinite(at.z) && d >= nearest && d <= farthest) out.push_back(at);
            }
        }
    return true;
}

}  // namespace

uintptr_t (*findGame)() = findModule;
int (*keptOut)(uint64_t) = readKeptOut;
bool (*handleOf)(const Thing&, uint64_t (&)[2]) = readHandle;
bool (*partsOf)(const Thing&, std::vector<uint32_t>&) = readParts;
uintptr_t (*tagsAt)(const Thing&, uint32_t (&)[kTags]) = readTags;
float (*powerOf)(const Thing&) = readPower;
uintptr_t (*modelAt)(uint64_t) = findModel;
bool (*cars)(std::vector<Thing>&) = readCars;
bool (*people)(std::vector<Thing>&) = readPeople;
bool (*roads)(float, float, float, float, std::vector<RoadPoint>&) = readRoads;

bool open() {
    const uintptr_t base = findGame();
    uint32_t header = 0, size = 0;
    const bool good = base && stamped(base) && get(base + 0x3C, header) && get(base + header + 0x50, size) && size > 0xABBEECC;
    g_size = good ? size : 0, g_base = good ? base : 0;
    return good;
}
void close() { g_base = 0; }
bool ready() { return g_base != 0; }
uintptr_t base() { return g_base; }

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

}  // namespace sp::gamemem
