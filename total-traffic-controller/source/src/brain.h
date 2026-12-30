// What to add and when: no game calls in here, so it can be tested on its own.
#pragma once
#include <cmath>
#include <cstdint>

namespace vt {

// The settings. All: how much traffic there is; the others are the kinds. Each has the game's own vehicles and those the mod adds.
enum Row { All, Everyday, Pickups, Sports, Super, Classics, Custom, Work, Bikes, Kinds, Extra = Kinds, Parked, Rows };  // Extra: how much of what the mod adds, of every kind. Parked: the game's own along the streets
enum Level { Off, Low, Normal, High, Extreme, Levels };
// What the menus show. Not the custom cars: they are what they are by their paint, and how the game keeps that isn't known yet
constexpr int kShown[] = {All, Everyday, Pickups, Sports, Super, Classics, Work, Bikes, Extra, Parked}, kShownRows = Rows - 1;
static_assert(sizeof kShown / sizeof kShown[0] == kShownRows);
constexpr const char* kRowNames[Rows] = {"Traffic density", "Vanilla vehicles", "Pickups and off-road", "Sports and muscle", "Supercars", "Classics", "Custom cars", "Work and business", "Motorcycles", "Additional Traffic Spawns", "Parked cars"};
constexpr const char* kRowAbout[Rows] = {"How busy the roads are overall", "Sedans, coupes, SUVs, minivans, taxis", "Trucks, Jeeps and buggies", "Fast street cars, old and new muscle", "Rare, fast and very expensive", "Old favorites, old muscle too", "Special paint jobs and parts", "Vans, semis, buses, farm, building", "Sport bikes, choppers, dirt bikes", "Extra cars the game doesn't spawn by default", "Along the streets and in parking lots"};
constexpr const char* kLevelNames[] = {"Off", "Low", "Normal", "High", "Extreme"};
constexpr int kLevelPercent[] = {0, 25, 100, 150, 200};  // of Normal, no more than twice: beyond, the game can't load them all (seen 2026-12-24); shown for All only: of the parked ones it is a chance, not an amount
constexpr bool hasPercent(int row) { return row == All; }
// Each setting is a slider: 0 is off, 100 the game's usual, 200 all there can be. The levels are where it was before, and what the rest of this file goes by.
constexpr int kUsual = 100, kMostAmount = 200, kStep = 10;
constexpr int levelFrom(int amount) { return amount <= 0 ? Off : amount < kUsual ? Low : amount == kUsual ? Normal : amount <= 150 ? High : Extreme; }

struct Pick {
    const char* name;
    int firstModel, models;  // in kModels. More than one: which it is isn't sure yet, and the first is used
    uint32_t look;           // the ready-made version that is that special car, 0: the plain model
    int row, rarity, time, pool;
    uint64_t areas;          // a bit per area; bit 63: highways
    bool own = false;        // one the game has in its traffic anyway: added when there is to be more of its kind, or little else
};
struct Model { uint64_t key; const char* name; };
struct Own { uint64_t key; int row; bool police; };  // police: they have the same model
struct Pool { int first, count; };
struct Place { float x, y; uint64_t areas; int hood; };
struct Spot { float x, y, radius; int area, hood; };  // hood 0: says nothing about that
struct StyleOf { uint64_t key; int style; };
struct AlsoOf { uint64_t key; uint32_t kinds; };  // a bit per kind it counts as besides its own: an old muscle car is a classic too

// What sort of neighborhood it is, and what sort of vehicle: which of a kind the mod puts in goes by how well the two fit
enum Hood { HoodAny, HoodRich, HoodCenter, HoodBeach, HoodSuburb, HoodPoor, HoodIndustry, HoodCountry, HoodCoast, Hoods };
constexpr const char* kHoodNames[] = {"anywhere", "rich", "center", "beach", "suburb", "poor", "industry", "country", "coast"};
enum Style { StyleAny, StyleLuxury, StyleSporty, StylePlain, StyleOld, StyleCollector, StyleMuscle, StyleTruck, StyleOldTruck, StyleOffroad, StyleVan, StyleHeavy, StyleSportBike, StyleCruiser, StyleDirt, Styles };
constexpr int kFit[Styles][Hoods] = {  // of 100; never 0, as a kind that is asked for has to come anywhere
    // any rich center beach suburb poor industry country coast
    {50, 50, 50, 50, 50, 50, 50, 50, 50},        // no style of its own
    {40, 100, 70, 60, 20, 4, 5, 4, 20},          // supercars and other expensive ones
    {60, 80, 100, 90, 50, 30, 20, 15, 40},       // modern sports cars
    {100, 60, 100, 80, 100, 70, 70, 50, 70},     // ordinary and modern
    {70, 5, 30, 30, 50, 100, 70, 70, 70},        // old and cheap
    {50, 90, 50, 100, 40, 15, 10, 20, 60},       // classics someone looks after
    {60, 15, 50, 60, 50, 90, 60, 90, 60},        // old muscle and lowriders
    {70, 50, 50, 40, 90, 50, 80, 100, 90},       // modern pickups
    {60, 4, 15, 20, 40, 80, 80, 100, 80},        // old pickups
    {40, 15, 15, 60, 40, 30, 30, 100, 90},       // off-road
    {80, 25, 80, 50, 70, 80, 100, 50, 60},       // vans and buses
    {60, 4, 30, 10, 25, 40, 100, 70, 40},        // trucks
    {70, 60, 100, 90, 50, 60, 50, 20, 50},       // sport bikes
    {70, 25, 50, 70, 50, 60, 60, 90, 100},       // choppers and cruisers
    {30, 4, 10, 15, 30, 30, 30, 100, 50},        // dirt bikes
};
constexpr uint64_t kHighways = 1ull << 63;

constexpr double kWeight[] = {100, 40, 12, 3};          // common, uncommon, rare, very rare
constexpr int kRollEvery = 5000;                        // ms
constexpr double kRollWhole = 800;                      // a weight of 100 is one every 40 s or so, before the pace below
constexpr uint64_t kRest[] = {60000, 120000, 300000, 600000};  // the same one doesn't come again before this,
constexpr int kRestShorter[Levels] = {1, 1, 1, 3, 10};         // divided by this
// How many of each kind the mod keeps around at once, and of all together (that of the highest setting; All makes it more or less).
constexpr int kMostOf[Rows][Levels] = {{}, {0, 1, 3, 14, 28}, {0, 1, 3, 14, 28}, {0, 1, 3, 14, 28}, {0, 1, 2, 12, 24}, {0, 1, 2, 12, 24}, {0, 1, 1, 8, 16}, {0, 1, 2, 7, 13}, {0, 1, 2, 10, 20}};
constexpr int kMostTogether[Levels] = {0, 6, 8, 32, 60};
constexpr int kMostAtOnce = 60;
// By All: so many more of the game's own are added, each kind its share of them. What the game does by itself has a limit.
constexpr int kFlood[Levels] = {0, 0, 0, 14, 40};
// With most of the traffic switched off, the kinds that are on have to fill the roads: the game has few models of some.
constexpr int kFillOf[Levels] = {0, 1, 14, 30, 50}, kFillTogether[Levels] = {0, 6, 20, 40, 60};
constexpr int kFillEvery = 800, kHighEvery = 1500, kExtremeEvery = 700;  // ms, instead of kRollEvery
constexpr double kShare[Rows] = {0, .45, .2, .1, .02, .05, 0, .13, .05};  // of the game's traffic, more or less
constexpr double kAddedShare[Levels] = {0, .05, .25, .5, .75};  // by Extra: how often one of the mod's is chosen where the game's own can be too
constexpr double kOwnWeight[Levels] = {0, 0, 100, 25, 12};  // next to the mod's: those are to be seen on High and Extreme
struct Pace { double times, least, most; };             // each roll's chance: by weight times this, but between these two
constexpr Pace kPace[Levels] = {{0, 0, 0}, {.6, .006, .1}, {2.5, .02, .3}, {6, .06, .6}, {1000, 1, 1}};
constexpr double kElsewhere = 0.1;                      // the weight of one outside its areas
constexpr bool travels(int pool) { return pool < 4 || pool > 6; }  // not the tractor, the golf carts nor the telehandler

struct Now {
    uint64_t areas = 0;
    int hour = 12;
    int levels[Rows] = {Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal};
    bool fill = false;  // see filling()
    bool only = false;  // none of the game's own, only the mod's
    uint64_t time = 0;
};
struct State {  // of one vehicle of the list
    int out = 0;  // how many
    bool broken = false;
    uint64_t left = 0;       // when the last one did, 0: none has
    uint64_t notBefore = 0;  // after something went wrong
};

constexpr bool rightTime(int time, int hour) {
    const bool day = hour >= 6 && hour < 20;
    return time == 0 || (time == 1) == day;
}

// With every kind off, what the mod adds comes by Extra alone: it is a kind of its own then.
constexpr bool alone(const int (&levels)[Rows]) {
    for (int r = Everyday; r < Kinds; r++)
        if (levels[r] != Off) return false;
    return levels[Extra] != Off;
}
// Whether so much is switched off that the kinds on have to fill the roads.
constexpr bool filling(const int (&levels)[Rows], bool only = false) {
    double open = 0;
    bool any = false;
    for (int r = Everyday; r < Kinds; r++) open += levels[r] == Off ? 0 : levels[r] == Low ? kShare[r] / 4 : kShare[r], any |= levels[r] >= Normal;
    if (alone(levels)) return levels[All] != Off && levels[Extra] >= Normal;
    return levels[All] != Off && any && (only || open < .5);
}
// On Low the game's own of a kind may come a quarter of the time: 15 s of each minute, not all kinds in the same.
constexpr bool keptOffAt(int amount, int row, uint64_t time) { return amount < kUsual && (time / 1000 + 7ull * row) % 60 >= static_cast<uint64_t>(amount * 60 / 100); }
constexpr bool keptOff(int level, int row, uint64_t time) { return keptOffAt(kLevelPercent[level], row, time); }

// The level for those the mod adds of a kind: the kind's, moved by Extra. Off or Low in either is Off or Low.
constexpr int added(int kind, int extra) {
    if (kind == Off || extra == Off) return Off;
    if (kind == Low || extra == Low) return Low;
    return kind + extra - Normal < Extreme ? kind + extra - Normal : Extreme;
}
constexpr int mine(const int (&levels)[Rows], int kind) { return alone(levels) ? levels[Extra] : added(levels[kind], levels[Extra]); }
// Whether the game's own of a kind are added too.
constexpr bool ownToo(const Now& now, int kind) {
    const int own = now.levels[kind];
    return kind != Custom && !now.only && own != Off && (own >= High || (own >= Normal && (now.fill || kFlood[now.levels[All]] > 0)));
}
// And for all of a kind.
constexpr int levelFor(const Now& now, int kind) {
    const int own = now.levels[kind], ours = mine(now.levels, kind);
    return ownToo(now, kind) && own > ours ? own : ours;
}
// How many of a kind there may be.
constexpr int mostOf(const Now& now, int kind) {
    const int level = levelFor(now, kind), all = now.levels[All];
    if (now.fill && level >= Normal) return kFillOf[all > Normal && level + all - Normal < Extreme ? level + all - Normal : all > Normal ? static_cast<int>(Extreme) : level];
    return kMostOf[kind][level] + (ownToo(now, kind) ? static_cast<int>(kFlood[all] * kShare[kind] + .5) : 0);
}
constexpr int mostTogether(const Now& now) {
    int highest = Off, all = now.levels[All];
    for (int r = Everyday; r < Kinds; r++) highest = levelFor(now, r) > highest ? levelFor(now, r) : highest;
    if (now.fill && all > Normal && highest >= Normal) highest = highest + all - Normal < Extreme ? highest + all - Normal : static_cast<int>(Extreme);
    int most = (now.fill ? kFillTogether : kMostTogether)[highest];
    if (all < Normal) most = most * kLevelPercent[all] / 100;
    if (highest >= Normal && !now.fill) most += kFlood[all];
    return most < kMostAtOnce ? most : kMostAtOnce;
}
// How soon to choose again.
constexpr int rollEvery(const Now& now) {
    int highest = now.levels[All];
    for (int r = Everyday; r < Kinds; r++) highest = now.levels[All] != Off && levelFor(now, r) > highest ? levelFor(now, r) : highest;
    return highest == Extreme ? kExtremeEvery : now.fill ? kFillEvery : highest == High ? kHighEvery : kRollEvery;
}

// SAME: how many there may be of one plain model.
template <int N>
double chance(const Pick (&list)[N], const State (&state)[N], const Now& now, int i, int same) {
    const Pick& v = list[i];
    const State& s = state[i];
    const int level = v.own ? now.levels[v.row] : mine(now.levels, v.row);
    const bool busy = level >= High || (now.fill && level >= Normal);
    if (level == Off || now.levels[All] == Off || s.broken || now.time < s.notBefore || !rightTime(v.time, now.hour)) return 0;
    // Never two of the same special car. Of the plain ones rather those that aren't there yet
    if (s.out >= (v.look ? 1 : v.own ? same : busy ? same : 1)) return 0;
    const double again = 1.0 / (1 + 3 * s.out);
    if (v.own) return ownToo(now, v.row) ? kOwnWeight[level] * kWeight[v.rarity] / 100 * again : 0;
    if (s.left && now.time < s.left + kRest[v.rarity] / (now.fill && level >= Normal ? 20 : kRestShorter[level])) return 0;  // by the setting of now, not of when it left
    if (v.areas & now.areas) return kWeight[v.rarity] * again;
    return busy && travels(v.pool) ? kWeight[v.rarity] * kElsewhere * again : 0;
}
// So many of one plain model that the kind can be full: some kinds have few.
template <int N>
int sameOf(const Pick (&list)[N], const State (&state)[N], const Now& now, int kind) {
    int plain = 0;
    for (int i = 0; i < N; i++) {
        const Pick& v = list[i];
        plain += v.row == kind && !v.look && !state[i].broken && rightTime(v.time, now.hour) && (v.own ? ownToo(now, kind) : mine(now.levels, kind) != Off);
    }
    const int needed = plain ? (mostOf(now, kind) + plain - 1) / plain : 0;
    return needed > 2 ? needed : 2;
}

// Two random numbers from 0 to 1 in, a vehicle of the list out, or -1: nothing this time. First which kind, then which of them.
template <int N>
int choose(const Pick (&list)[N], const State (&state)[N], const Now& now, double whether, double which) {
    int all = 0, out[Rows] = {}, same[Rows] = {};
    for (int i = 0; i < N; i++) all += state[i].out, out[list[i].row] += state[i].out;
    if (all >= mostTogether(now)) return -1;
    for (int r = Everyday; r < Kinds; r++) same[r] = sameOf(list, state, now, r);
    double sum[Rows] = {}, odds[Rows] = {}, odd = 0;
    const auto odds1 = [&](int i) { return chance(list, state, now, i, same[list[i].row]); };
    for (int i = 0; i < N; i++) sum[list[i].row] += odds1(i);
    for (int r = Everyday; r < Kinds; r++) {
        const int level = levelFor(now, r);
        if (sum[r] <= 0 || out[r] >= mostOf(now, r)) continue;
        const Pace& pace = kPace[level];
        const double p = sum[r] / kRollWhole * pace.times;
        odd += odds[r] = now.fill && level >= Normal ? 1 : kFlood[now.levels[All]] && ownToo(now, r) && level == Normal ? .05 + kShare[r] : p < pace.least ? pace.least : p > pace.most ? pace.most : p;
    }
    if (odd <= 0) return -1;
    double at = whether * (odd > 1 ? odd : 1);
    int row = -1;
    for (int r = Everyday; r < Kinds && row < 0; r++)
        if (odds[r] > 0 && (at -= odds[r]) < 0) row = r;
    if (row < 0) return -1;
    // The mod's are few and the game's own many: first which of the two, or Extra would change nothing
    double ours = 0;
    for (int i = 0; i < N; i++) ours += list[i].row == row && !list[i].own ? odds1(i) : 0;
    const bool both = ours > 0 && sum[row] - ours > 1e-6;
    const double share = kAddedShare[now.levels[Extra]];
    const bool own = both && which >= share;
    if (both) which = own ? (which - share) / (1 - share) : which / share;
    double left = which * (!both ? sum[row] : own ? sum[row] - ours : ours);
    int last = -1;
    for (int i = 0; i < N; i++) {
        const double c = list[i].row == row && (!both || list[i].own == own) ? odds1(i) : 0;
        if (c <= 0) continue;
        last = i;
        if ((left -= c) < 0) return i;
    }
    return last;
}

// The areas of the nearest known place, and those whose circle it is in. Where that place is in none of the list's areas, those
// of the nearest one that is: between towns there is something to see too.
template <int N, int M>
uint64_t areasAt(const Place (&places)[N], const Spot (&spots)[M], float x, float y) {
    constexpr float kNear = 1000, kAround = 3000;
    float best = kNear * kNear, around = kAround * kAround;
    uint64_t areas = 0, beyond = 0;
    for (const Place& p : places) {
        const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
        if (d < best) best = d, areas = p.areas;
        if (d < around && p.areas) around = d, beyond = p.areas;
    }
    for (const Spot& s : spots)
        if ((s.x - x) * (s.x - x) + (s.y - y) * (s.y - y) < s.radius * s.radius) areas |= 1ull << s.area;
    return areas ? areas : beyond;
}

// The sort of neighborhood: that of the nearest known place, or of the circle it is in. Far from all of them: the country.
template <int N, int M>
int hoodAt(const Place (&places)[N], const Spot (&spots)[M], float x, float y) {
    float best = 3000.0f * 3000.0f;
    int hood = HoodCountry;
    for (const Place& p : places)
        if (const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y); d < best) best = d, hood = p.hood;
    for (const Spot& s : spots)
        if (s.hood && (s.x - x) * (s.x - x) + (s.y - y) * (s.y - y) < s.radius * s.radius) hood = s.hood;
    return hood;
}

struct Random {
    uint64_t s;
    explicit Random(uint64_t seed) : s(seed ? seed : 88172645463325252ull) {}
    double next() {  // 0 to 1, without 1
        s ^= s << 13, s ^= s >> 7, s ^= s << 17;
        return static_cast<double>(s >> 11) / 9007199254740992.0;
    }
};

}  // namespace vt
