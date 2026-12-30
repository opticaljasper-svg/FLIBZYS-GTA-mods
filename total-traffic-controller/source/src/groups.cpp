#include "groups.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <iterator>
#include <unordered_map>

namespace sp::groups {
namespace {

constexpr uintptr_t kSlots = 0xA1EFCC4, kLists = 0xA1E89D8, kManager = 0xA9EC8E0, kModels = 0x76D5C98;
constexpr uint32_t kSlotSize = 0x100, kEntrySize = 0x48, kMostSlots = 256, kMostEntries = 256;
std::atomic<uintptr_t> g_base{0};

bool copy(uintptr_t at, void* out, size_t bytes) {
    SIZE_T done = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, bytes, &done) && done == bytes;
}
template <typename T>
bool get(uintptr_t at, T& out) { return copy(at, &out, sizeof out); }
bool isPointer(uintptr_t p) { return p >= 0x10000 && p <= 0x7FFFFFFEFFFFull; }
bool getPointer(uintptr_t at, uintptr_t& out) { return get(at, out) && isPointer(out) && !(out & 3); }
template <typename T>
T in(const uint8_t* data, size_t at) {
    T v;
    memcpy(&v, data + at, sizeof v);
    return v;
}

uint64_t keyOf(uintptr_t base, uint32_t model) {
    uintptr_t models = 0, one = 0;
    uint32_t size = 0;
    uint64_t key = 0;
    model &= 0x3FFFFF;
    if (model == 0x3FFFFF || !getPointer(base + kModels, models) || !get(base + kModels + 8, size) || !size || size > 0x1000) return 0;
    return getPointer(models + static_cast<uintptr_t>(model) * size, one) && get(one + 0x60, key) ? key : 0;
}
// As the game looks a group up (0x1452AFEF0), in a copy of its sorted list.
struct Name { uint32_t hash, index; };
bool names(uintptr_t base, std::vector<Name>& out) {
    uintptr_t manager = 0, list = 0;
    uint16_t count = 0;
    if (!getPointer(base + kManager, manager) || !get(manager + 0xB0, count) || !count || !getPointer(manager + 0xA8, list)) return false;
    out.resize(count);
    return copy(list, out.data(), out.size() * sizeof(Name));
}
// The groups of list ITEM of area BLOCK. FALSE: there is no such list
bool readList(uintptr_t base, const std::vector<Name>& all, uint32_t block, uint32_t item, std::vector<uint32_t>& out) {
    uintptr_t top = 0, blocks = 0, lists = 0, groups = 0;
    uint16_t most = 0;
    uint32_t some = 0, many = 0;
    if (!getPointer(base + kLists, top) || !get(top + 8, most) || block >= most || !getPointer(top, blocks) || !get(blocks + uintptr_t{block} * 0x18 + 0x0C, some) || item >= some ||
        !getPointer(blocks + uintptr_t{block} * 0x18 + 0x10, lists) || !get(lists + uintptr_t{item} * 0x58 + 0x0C, many) || !many || many > 256 || !getPointer(lists + uintptr_t{item} * 0x58 + 0x10, groups)) return false;
    std::vector<uint8_t> list(static_cast<size_t>(many) * 0x38);
    if (!copy(groups, list.data(), list.size())) return false;
    for (uint32_t g = 0; g < many; g++) {
        const uint32_t hash = in<uint32_t>(list.data(), g * size_t{0x38});
        const auto found = std::lower_bound(all.begin(), all.end(), hash, [](const Name& n, uint32_t h) { return n.hash < h; });
        if (list[g * size_t{0x38} + 4] && found != all.end() && found->hash == hash) out.push_back(found->index);
    }
    return true;
}
bool readSlots(std::vector<Slot>& out) {
    out.clear();
    const uintptr_t base = g_base;
    uint32_t count = 0;
    uintptr_t at = 0;
    if (!base || !get(base + kSlots, count) || !count || count > kMostSlots || !getPointer(base + kSlots + 4, at)) return false;
    std::vector<uint8_t> data(static_cast<size_t>(count) * kSlotSize);
    std::vector<uint32_t> seen;  // the numbers of the lists of slots
    std::vector<Name> all;
    if (!copy(at, data.data(), data.size()) || !names(base, all)) return false;
    for (uint32_t s = 0; s < count; s++) {
        const uint8_t* d = data.data() + static_cast<size_t>(s) * kSlotSize;
        Slot slot;
        slot.index = s, slot.kind = in<uint32_t>(d, 0x10), slot.key = keyOf(base, in<uint32_t>(d, 0x64));
        const uint32_t number = in<uint32_t>(d, 0x18);
        if (slot.kind == 1 && number < 0x4000) {
            slot.groups.push_back(number);
        } else if (slot.kind == 2 && number != 0x4000) {
            if (!readList(base, all, number >> 6, number & 63, slot.groups)) continue;
            seen.push_back(number);
        }
        out.push_back(std::move(slot));
    }
    // The other lists of the same areas: most of what drives comes from those, one after another
    std::vector<uint32_t> areas;
    for (const uint32_t number : seen)
        if (std::find(areas.begin(), areas.end(), number >> 6) == areas.end()) areas.push_back(number >> 6);
    for (const uint32_t area : areas)
        for (uint32_t item = 0; item < 64; item++) {
            if (std::find(seen.begin(), seen.end(), area << 6 | item) != seen.end()) continue;
            Slot rest;
            rest.kind = kOfTheArea, rest.index = 0x10000 + (area << 6 | item);
            if (readList(base, all, area, item, rest.groups) && !rest.groups.empty()) out.push_back(std::move(rest));
        }
    return true;
}
bool head(uint32_t index, Group& out, uint32_t& count) {
    const uintptr_t base = g_base;
    uintptr_t manager = 0, groups = 0;
    uint16_t many = 0;
    out = {};
    out.index = index;
    if (!base || index >= 0x4000 || !getPointer(base + kManager, manager) || !getPointer(manager + 0x90, groups) || !getPointer(groups + 8 * static_cast<uintptr_t>(index), out.at)) return false;
    if (!get(out.at + 8, out.hash) || !get(out.at + 0x18, many) || !many || many > kMostEntries || !getPointer(out.at + 0x10, out.entries)) return false;
    count = many;
    return true;
}
bool readGroup(uint32_t index, Group& out) {
    uint32_t count = 0;
    if (!head(index, out, count)) return false;
    std::vector<uint8_t> data(static_cast<size_t>(count) * kEntrySize);
    if (!copy(out.entries, data.data(), data.size())) return false;
    for (uint32_t i = 0; i < count; i++) out.all.push_back({in<uint64_t>(data.data(), i * size_t{kEntrySize}), in<uint64_t>(data.data(), i * size_t{kEntrySize} + 8)});
    return true;
}
// All 8 bytes at once and only over what is expected: the game may be reading it on another thread. __try: it could go meanwhile.
bool exchange(uintptr_t at, uint64_t before, uint64_t value) {
    __try {
        return InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(value), static_cast<LONG64>(before)) == static_cast<LONG64>(before);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Of this one page. VirtualQuery goes through all pages of the block it is in: 17 ms each for 768 MB (measured), and the game stood still for it.
bool writable(uintptr_t at) {
    PSAPI_WORKING_SET_EX_INFORMATION one = {};
    one.VirtualAddress = reinterpret_cast<void*>(at);
    if (K32QueryWorkingSetEx(GetCurrentProcess(), &one, sizeof one) && one.VirtualAttributes.Valid) return one.VirtualAttributes.Win32Protection == PAGE_READWRITE;
    MEMORY_BASIC_INFORMATION page = {};
    return VirtualQuery(reinterpret_cast<const void*>(at), &page, sizeof page) && page.State == MEM_COMMIT && (page.Protect & 0xFF) == PAGE_READWRITE && !(page.Protect & PAGE_GUARD);
}
bool writeTag(uintptr_t at, uint32_t before, uint32_t mark) {
    uint32_t there = 0;
    if (!g_base || !isPointer(at & ~uintptr_t{7}) || (at & 3) || !get(at, there) || there != before || !(there & mark) || !writable(at)) return false;
    __try {
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), static_cast<LONG>(before & ~mark), static_cast<LONG>(before)) == static_cast<LONG>(before);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool writeEntry(const Group& g, uint32_t i, bool look, uint64_t before, uint64_t value) {
    Group now;
    uint32_t count = 0;
    if (!head(g.index, now, count) || now.at != g.at || now.hash != g.hash || now.entries != g.entries || i >= count) return false;
    const uintptr_t at = g.entries + static_cast<uintptr_t>(i) * kEntrySize + (look ? 8 : 0);
    if (at & 7) return false;
    uint64_t there = 0;
    if (!get(at, there) || there != before) return false;
    return writable(at) && exchange(at, before, value);
}

// ---------- What the shops have for a vehicle ----------
constexpr uintptr_t kHeap = 0xAB83EC0, kKitted = 0xA922F30, kKittedTable = 0x63E6360, kVehicleTable = 0x63DF690, kKitTable = 0x63E30F0, kSetTable = 0x63E3070, kMadeFromTable = 0x63E2F80;
constexpr uint32_t kEngineSet = 0x0B96D453, kUnusedSet = 0x610A6658, kEngineSlot = 0x1324C9DA, kStages[] = {0xE138DC3E, 0xEFEB79A3, 0x2711E7F7, 0xB46A82A2};
// An object of the game's is known by the table of functions it starts with
bool is(uintptr_t at, uintptr_t table) {
    uintptr_t there = 0;
    return get(at, there) && there == g_base + table;
}
bool readKits(uint64_t car, std::vector<uintptr_t>& out) {
    uintptr_t heap = 0, all = 0, places = 0, kits = 0;
    uint32_t count = 0, many = 0;
    if (!g_base || !getPointer(g_base + kHeap, heap) || !getPointer(g_base + kKitted, all) || !is(all, kKittedTable) || !get(all + 0x14, count) || !count || count > 4096 || !getPointer(all + 0x18, places)) return false;
    for (uint32_t low = 0, high = count; low < high;) {
        const uint32_t mid = (low + high) / 2;
        uint32_t place = 0;
        uint64_t key = 0;
        if (!get(places + 4 * uintptr_t{mid}, place) || !place || !is(heap + place, kVehicleTable) || !get(heap + place + 0x20, key)) return false;
        if (key != car) {
            key < car ? low = mid + 1 : high = mid;
            continue;
        }
        if (!get(heap + place + 0x40, many) || !many || many > 16 || !getPointer(heap + place + 0x48, kits)) return false;
        out.resize(many);
        return copy(kits, out.data(), many * sizeof(uintptr_t)) && std::all_of(out.begin(), out.end(), [](uintptr_t kit) { return isPointer(kit) && is(kit, kKitTable); });
    }
    return false;
}
// Where the kit has the pointer to the set called KEY. FALSE: the kit isn't as expected. AT 0: it has none.
bool findSet(uintptr_t kit, uint32_t key, uintptr_t& at, uintptr_t& set) {
    uint32_t count = 0;
    uintptr_t list = 0;
    at = set = 0;
    if (!get(kit + 0x58, count) || !count || count > 1024 || !getPointer(kit + 0x60, list) || (list & 7)) return false;
    std::vector<uintptr_t> sets(count);
    if (!copy(list, sets.data(), sets.size() * sizeof(uintptr_t))) return false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t its = 0;
        if (!isPointer(sets[i]) || !get(sets[i] + 0x20, its)) return false;
        if (its == key) return at = list + 8 * uintptr_t{i}, set = sets[i], is(set, kSetTable);
    }
    return true;
}
// The engine stages as they were read: for the engine's slot alone, these four parts, and shops show them
bool stages(uintptr_t set) {
    uintptr_t from = 0, slotList = 0, parts = 0;
    uint32_t key = 0, marks = 1, slotCount = 0, slot = 0, count = 0, shops = 0, has[4] = {};
    return getPointer(set + 0x10, from) && is(from, kMadeFromTable) && get(from + 8, key) && key == kEngineSet && get(from + 0x0C, marks) && !marks && get(from + 0x10, slotCount) && slotCount == 1 &&
           getPointer(from + 0x18, slotList) && get(slotList, slot) && slot == kEngineSlot && get(from + 0x20, count) && count == 4 && getPointer(from + 0x28, parts) && get(parts, has) && !memcmp(has, kStages, sizeof has) &&
           get(from + 0x40, shops) && shops;
}
Offered offer(uint64_t car, const uint64_t* like, size_t likes, std::vector<Swap>& done) {
    std::vector<uintptr_t> kits, theirs;
    std::vector<Swap> todo;
    uintptr_t at = 0, there = 0, engine = 0;
    if (!readKits(car, kits)) return Offered::NotKnown;
    bool without = false;
    std::vector<uintptr_t> has;
    for (const uintptr_t kit : kits) {
        if (!findSet(kit, kEngineSet, at, there)) return Offered::NotKnown;
        if (at) {
            has.push_back(at);
            continue;
        }
        if (!findSet(kit, kUnusedSet, at, there)) return Offered::NotKnown;
        if (at) todo.push_back({at, there, 0});
        else without = true;
    }
    // What was swapped in lists the game has since loaded anew is no longer the mod's
    done.erase(std::remove_if(done.begin(), done.end(), [&](const Swap& s) { return std::find(has.begin(), has.end(), s.at) == has.end(); }), done.end());
    for (size_t i = 0; i < likes && !engine && !todo.empty(); i++) {
        theirs.clear();
        if (!readKits(like[i], theirs)) continue;
        for (const uintptr_t kit : theirs)
            if (!engine && findSet(kit, kEngineSet, at, there) && at && stages(there)) engine = there;
    }
    if (!todo.empty() && !engine) return Offered::NotKnown;
    for (Swap& s : todo) {
        s.value = engine;
        if (writable(s.at) && exchange(s.at, s.before, s.value)) done.push_back(s);
        else without = true;
    }
    return without ? Offered::Refused : Offered::There;
}

void putBack(uint64_t car, std::vector<Swap>& done) {
    std::vector<uintptr_t> kits;
    uintptr_t at = 0, there = 0;
    if (!done.empty() && readKits(car, kits))
        for (const uintptr_t kit : kits)
            for (const Swap& s : done)
                if (findSet(kit, kEngineSet, at, there) && at == s.at && there == s.value && writable(at)) exchange(at, s.value, s.before);
    done.clear();
}

// ---------- The Patriot's transmission level 3 ----------
constexpr uintptr_t kRecords = 0x8FE66B8, kRecordTable = 0x6559A90, kEffectTable = 0x655BBE0, kGearTable = 0x6559A30;
constexpr uint32_t kPatriotGears = 0x622F3218;
// All records by their keys. Looked through once, and again only when the game has another list
struct Known { uintptr_t list = 0; size_t count = 0; bool stale = false; std::unordered_map<uint32_t, std::pair<size_t, uintptr_t>> at; } g_known;  // AT: its place in the list, and where
bool allRecords() {
    uintptr_t list = 0;
    uint16_t count = 0;
    if (!g_base || !get(g_base + kRecords + 8, count) || !count || count > 8192 || !getPointer(g_base + kRecords, list)) return false;
    if (g_known.list == list && g_known.count == count && !g_known.stale) return true;
    std::vector<uintptr_t> all(count);
    if (!copy(list, all.data(), all.size() * sizeof(uintptr_t))) return false;
    g_known = {list, count, false, {}};
    for (size_t i = 0; i < all.size(); i++) {
        const uintptr_t at = all[i];
        uint32_t key = 0;
        if (!isPointer(at) || (at & 7) || !get(at + 8, key)) continue;
        g_known.at[key] = {i, at};
    }
    return true;
}
// Only while the list still has it in its place: a list loaded anew may lie where the old one was, and the old records may still look whole
uintptr_t recordOf(uint32_t key) {
    const auto it = g_known.at.find(key);
    if (it == g_known.at.end()) return g_known.stale = true, 0;  // the list may have been read while the game was filling it
    const auto [place, at] = it->second;
    uintptr_t there = 0;
    uint32_t its = 0;
    if (get(g_known.list + 8 * place, there) && there == at && get(at + 8, its) && its == key) return at;
    g_known.stale = true;  // looked through anew the next time; until then the others can still be found
    return 0;
}
bool twice(uintptr_t at, uint32_t& n) {
    uint32_t both[2] = {};
    return get(at, both) && (n = both[0]) == both[1];
}
template <typename T>
uint64_t eight(const T& of) {
    static_assert(sizeof(T) == 8);
    uint64_t v;
    memcpy(&v, &of, 8);
    return v;
}
void undo(std::vector<Swap>& done) {
    for (; !done.empty(); done.pop_back())
        if (writable(done.back().at)) exchange(done.back().at, done.back().value, done.back().before);
}
uintptr_t patriotGears() {
    const auto find = [] { return allRecords() ? recordOf(kPatriotGears) : 0; };
    const uintptr_t at = find();
    return at ? at : find();  // out of date is noticed at the first try
}
// What the box has: the top speed it is laid out for, the gears with reverse, and how many of them
struct Box { float speed, gears[6]; uint16_t count; };
constexpr Box kTheirs = {100.f, {-3.8f, 3.7f, 2.32f, 1.65f, 1.27f, 1.f}, 7}, kOurs = {47.f, {-3.5f, 3.5f, 2.25f, 1.5f, 1.f, 1.f}, 5};
template <typename T>
struct Two { T a, b; };
// The five places of it that are changed, as they are with THEIRS and with OURS. FALSE: it isn't a box the mod knows
bool boxOf(std::vector<Swap>& all, bool& ours) {
    uintptr_t list = 0, groups[2] = {}, ratios = 0;
    uint32_t many = 0;
    const uintptr_t record = patriotGears();
    if (!record || !is(record, kRecordTable) || !twice(record + 0x10, many) || many != 2 || !getPointer(record + 0x18, list) || (list & 7) || !copy(list, groups, sizeof groups)) return false;
    const uintptr_t box = groups[1];
    float last = 0;
    uint16_t room = 0;
    if (!is(groups[0], kEffectTable) || !is(box, kGearTable) || (box & 7) || !getPointer(box + 0x10, ratios) || (ratios & 7) || !get(box + 0x1A, room) || room != 7 || !get(ratios + 24, last) || last != .82f) return false;
    const auto places = [&](const Box& of) {
        return std::array<uint64_t, 5>{eight(Two<float>{of.speed, 0}), eight(Two<float>{of.gears[0], of.gears[1]}), eight(Two<float>{of.gears[2], of.gears[3]}), eight(Two<float>{of.gears[4], of.gears[5]}), of.count | uint64_t{7} << 16};
    };
    const uintptr_t at[5] = {box + 8, ratios, ratios + 8, ratios + 16, box + 0x18};
    const auto theirs = places(kTheirs), mine = places(kOurs);
    int as[2] = {};
    all.clear();
    for (size_t i = 0; i < 5; i++) {
        uint64_t now = 0;
        if (!get(at[i], now) || (now != theirs[i] && now != mine[i])) return false;
        if (theirs[i] == mine[i]) continue;
        as[now == mine[i]]++;
        all.push_back({at[i], theirs[i], mine[i]});
    }
    if (as[0] && as[1]) return false;  // half and half: not left by the mod, which undoes what it can't finish
    ours = as[1] > 0;
    return true;
}
bool makeBest(std::vector<Swap>& done) {
    std::vector<Swap> all;
    bool ours = false;
    if (!boxOf(all, ours)) return false;
    if (ours) return done = all, true;  // also when the mod was loaded anew without having put them back
    done.clear();
    for (const Swap& s : all) {
        if (!writable(s.at) || !exchange(s.at, s.before, s.value)) return undo(done), false;
        done.push_back(s);
    }
    return true;
}
// Only while the box is still the one that was changed: had the game loaded its records anew, the old place may be anything
void makeOwn(std::vector<Swap>& done) {
    if (done.empty() || !allRecords()) return;
    std::vector<Swap> all;
    bool ours = false;
    if (boxOf(all, ours) && ours) undo(all);
    done.clear();
}

}  // namespace

void open(uintptr_t base) { g_base = base; }
bool (*slots)(std::vector<Slot>&) = readSlots;
bool (*read)(uint32_t, Group&) = readGroup;
bool (*write)(const Group&, uint32_t, bool, uint64_t, uint64_t) = writeEntry;
bool (*untag)(uintptr_t, uint32_t, uint32_t) = writeTag;
Offered (*offerEngine)(uint64_t, const uint64_t*, size_t, std::vector<Swap>&) = offer;
void (*takeBack)(uint64_t, std::vector<Swap>&) = putBack;
bool (*bestGears)(std::vector<Swap>&) = makeBest;
void (*ownGears)(std::vector<Swap>&) = makeOwn;

}  // namespace sp::groups
