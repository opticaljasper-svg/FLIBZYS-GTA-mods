// The mod in a pretend game: a straight world of roads, a player, and the calls the mod makes. No real game.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "controls.h"
#include "natives.h"

#include "data.h"
#include "gamemem.h"
#include "mixer.h"
#include "mod.h"
#include "overlay.h"
#include "panel.h"

void testMain();
void testLeave();
void testMakes(bool on);
int testMixed();
void testControl();
void testPause();
void testFrames();
void testUiFrame(double);
extern "C" { int __cdecl vice_traffic_pause_open(); int __cdecl vice_traffic_pause_frame(); int __cdecl vice_traffic_pause_pad(); }
static int vice_traffic_level(int row) { return vt::levelOf(row); }
static void vice_traffic_set(int row, int level) { vt::setLevel(row, level); }
static void vice_traffic_reset() { vt::resetLevels(); }
static void vice_traffic_show() { vt::previewShow(); }
static void vice_traffic_preview(int step) { vt::previewStep(step); }

static int g_bad, g_checks;
#define CHECK(x) do { g_checks++; if (!(x)) printf("FAIL line %d: %s\n", __LINE__, #x), g_bad++; } while (0)

struct Thing { bool car = false; uint64_t key = 0; Vector3 at{}; float heading = 0, speed = 0; uint64_t driver = 0; bool wander = false, kept = true, dead = false; std::set<uint32_t> parts; uint64_t wholeAt = 0; bool nowhere = false; uint32_t version = 0; uint32_t tags[5] = {0x00801000, 0, 0x40020000, 0x00008000, 0}; };
static struct World {
    std::map<uint64_t, Thing> things;
    uint64_t next = 100, now = 1000, until = 0, playerCar = 0;
    Vector3 me{};
    float speed = 0;
    int hour = 12;
    bool mission = false, cutscene = false, loading = false, flowKnown = true, refuseLook = false, noParts = false, noHandles = false, busy = false, inUnload = false, lateCars = false, latePeds = false, flowRunning = true, refusePed = false, onScreen = false, seen = false, nodes = true, missing = false;
    bool viceHook = false, noPartList = false, noMap = false, leftovers = false, noCars = false, noPeople = false;  // no VISE; the game's roads or vehicles can't be read
    bool half = false;                // the game's search gives handles with an unfinished part
    int answer = 1;                   // of what makes them: 1 as it should be, 0 always busy, -1 refused
    bool noModel = false, noVisePeds = false, vise = true;
    int asksPeople = 0, badAsks = 0, looks = 0, released = 0, requested = 0;
    std::string making = "car";
    int stubborn = 0;                 // 1: the first way of deleting does nothing; 2: neither does the other
    int creates = 0, dressed = 0, plainSpawns = 0, loads = 0;
    uint64_t makingUntil = 0;
    int density = 0, onRoads = 0, controls = 0, natives = 0, menuRows = 0, asked = 0;
    float times = 0, roadTimes = 0, parkedTimes = 0, parkedCap = 1;
    int parked = 0;
    float power = 0; uint64_t powerOf = 0; int powers = 0;  // asked for a vehicle's engine
    int partsOff = 0;                 // taken off a vehicle
    bool emptiesGrip = false;         // taking one grip off takes both
    bool broken = false;              // the windows
    bool sticky = false;              // and back on at once
    uint32_t blocked = 0;
    std::set<int> keysKept;
    std::set<uint32_t> disabled;
    bool stillNow = false, noGround = false;
    uint64_t groundAt = 0;
    std::vector<std::string> log;
    int spawned = 0, most = 0;
    std::map<uint64_t, int> byKey;
    uint64_t lastCar = 0;
    std::set<uint64_t> deleted, claimed;  // a native on a deleted one is a fault in the real game
    float cap = 1;
    std::set<uint64_t> keptOut, storys;  // models the traffic leaves out: by anybody, and by the story itself
    int keeps = 0, stars = 0, noKept = 0;  // noKept: none are made of a model that is kept out: 1 refused, 2 never come
    std::set<uint64_t> foreign, made;   // not the mod's: never to be deleted; and what the game made for it
    struct Due { uint64_t at, key; Vector3 pos; float heading; bool car; };
    std::vector<Due> due;
    std::function<void()> step;
    std::function<void(const char*)> during;  // in the middle of making something
} g;
constexpr uint64_t kMe = 7;
struct Stop {};

uint64_t testTime() { return g.now; }
bool testHold() { return g.now >= g.until; }
bool testVise() { return g.vise && !g.viceHook; }
static Entity handle(uint64_t id) { Entity e{}; memcpy(&e, &id, 8); return e; }
static uint64_t idOf(const Entity& e) { uint64_t i; memcpy(&i, &e, 8); return i; }
// Some more may be kept off, of which there are enough for now
static bool alike(int kept, int asked) { return kept >= asked && kept <= asked + 18; }
static int carsOut() { int n = 0; for (auto& [k, t] : g.things) n += t.car && t.kept; return n; }
static bool said(const char* what) { return std::any_of(g.log.begin(), g.log.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; }); }

// ---------- ViceHook ----------
void logLine(const char* t) { g.log.push_back(t); }
void showNotification(const char* t) { g.log.push_back(std::string("toast: ") + t); }
void scriptWait(DWORD ms) {
    const DWORD d = std::max<DWORD>(ms, 16);
    g.now += d;
    for (auto& [k, t] : g.things)
        if (t.car && t.wander) t.at.x += -std::sin(t.heading) * t.speed * d / 1000, t.at.y += std::cos(t.heading) * t.speed * d / 1000;
    g.most = std::max(g.most, carsOut());
    for (size_t i = 0; i < g.due.size();) {
        if (g.now < g.due[i].at) { i++; continue; }
        const World::Due d2 = g.due[i];
        g.due.erase(g.due.begin() + static_cast<std::ptrdiff_t>(i));
        g.things[++g.next] = {d2.car, d2.key, d2.pos, d2.heading, 0};
        g.things[g.next].wholeAt = g.now + 120;
        g.made.insert(g.next);
        g.things[g.next].parts = {1, 2, 3};  // as it comes
        if (d2.car) g.spawned++, g.byKey[d2.key]++;
    }
    // Once let go of, the game itself takes them away when they are far
    for (auto i = g.things.begin(); i != g.things.end();) {
        if (!i->second.car || i->second.kept || !i->second.wander || i->first == g.playerCar || i->first == g.lastCar || g.foreign.count(i->first) || std::hypot(i->second.at.x - g.me.x, i->second.at.y - g.me.y) < 390) { ++i; continue; }
        g.things.erase(i->second.driver), i = g.things.erase(i);
    }
    if (g.during && ms == 100 && g.now < g.makingUntil) g.during(g.making.c_str());
    if (g.step) g.step();
    testControl();  // the other script loop
    if (g.now >= g.until && (ms == 150 || ms == 1000)) throw Stop{};  // between turns, not halfway through making a car
}
void keyboardHandlerRegister(KeyboardHandler) {}
void keyboardHandlerUnregister(KeyboardHandler) {}
void blockGameInput(uint32_t what) { g.blocked |= what; }
void blockGameKey(int vk) { g.keysKept.insert(vk); }
BOOL getPadState(VhPad*) { CHECK(!g.stillNow); return FALSE; }
int getPadKind() { return 0; }
int menuPageAdd(HMODULE, const char*) { return 1; }
int menuItemAdd(int, const VhMenuItem* i) { CHECK(i->size == sizeof *i && i->label && i->callback); return g.menuRows++; }
BOOL menuItemSet(int, int item, int value) { CHECK(item <= vt::Rows && value >= 0 && value <= vt::kMostAmount); return TRUE; }
constexpr uint64_t kCreate = 0x5649534543525631ull, kCreatePed = 0x5649534550454431ull;
BOOL nativeExists(uint64_t id) { return !g.missing && !(g.viceHook && (id == kCreate || id == kCreatePed)) && !(g.noVisePeds && id == kCreatePed); }
BOOL getFlowState(VhFlow* f) { *f = {}; if (!g.flowKnown) return FALSE; f->running = g.flowRunning, f->ticking = g.flowRunning && !g.mission; return TRUE; }
// As VISE 0.9.8 does it: ask, and then take the nearest one of that model, whoever's it is; after 40 frames, give up.
static uint64_t nearest(bool car, uint64_t key, const Vector3& at, float radius) {
    uint64_t best = 0;
    float d = radius;
    for (auto& [k, t] : g.things)
        if (t.car == car && (!key || t.key == key) && k != kMe && std::hypot(t.at.x - at.x, t.at.y - at.y) < d) best = k, d = std::hypot(t.at.x - at.x, t.at.y - at.y);
    return best;
}
static BOOL spawnAny(bool car, uint64_t key, Vector3 at, float heading, Entity* out) {
    *out = {};
    if (g.inUnload) return FALSE;
    g.due.push_back({g.now + ((car ? g.lateCars : g.latePeds) ? 3000 : 200), key, at, heading, car});
    for (int i = 0; i < 40; i++) {
        scriptWait(0);
        if (g.during) g.during(car ? "car" : "ped");
        if (const uint64_t e = nearest(car, key, at, car ? 12.f : 10.f)) { *out = handle(e); return TRUE; }
    }
    return FALSE;
}
BOOL spawnVehicle(uint64_t key, Vector3 at, float heading, Vehicle* out) { CHECK(g.viceHook); g.plainSpawns++; return spawnAny(true, key, at, heading, out); }
BOOL spawnPed(uint64_t key, Vector3 at, float heading, Ped* out) { CHECK(g.viceHook); return g.refusePed ? FALSE : spawnAny(false, key, at, heading, out); }
int getVehicleParts(Vehicle v, uint32_t* out, int cap) {
    const auto i = g.things.find(idOf(v));
    if (i == g.things.end() || g.noParts) return -1;
    int n = 0;
    for (const uint32_t p : i->second.parts) { if (n < cap) out[n] = p; n++; }
    return n;
}
BOOL removeVehiclePart(Vehicle v, uint32_t p) {
    const auto i = g.things.find(idOf(v));
    CHECK(i != g.things.end() && i->second.car);
    if (i == g.things.end()) return FALSE;
    g.partsOff++;
    if (std::exchange(g.emptiesGrip, false)) i->second.parts.erase(0x151AA2D5u);
    return g.sticky ? TRUE : static_cast<BOOL>(i->second.parts.erase(p) != 0);
}
constexpr uint32_t kYellowPaint = 0xAA45A056;
static uint32_t paintIn(const std::set<uint32_t>& parts) { for (const uint32_t p : {77u, 0xCD483452u, 0x40B51B42u, kYellowPaint}) if (parts.count(p)) return p; return 0; }
BOOL addVehiclePart(Vehicle v, uint32_t p) {
    if (g.refuseLook) return FALSE;
    std::set<uint32_t>& parts = g.things[idOf(v)].parts;
    if (p == 0xCD483452u || p == 0x40B51B42u || p == kYellowPaint) parts.erase(paintIn(parts));  // one paint in the slot
    parts.insert(p);
    return TRUE;
}

// The game's vehicles and roads as gamemem reads them
static bool pretend(bool car, std::vector<sp::gamemem::Thing>& out) {
    out.clear(), g.looks++;
    for (auto& [k, t] : g.things) {
        if (t.car != car) continue;
        sp::gamemem::Thing c{t.at.x, t.at.y, t.at.z, t.key, g.now >= t.wholeAt, static_cast<uint32_t>(k), static_cast<uint32_t>(k) + 5, !t.nowhere};
        const auto in = g.things.find(t.driver);
        if (car && in != g.things.end() && g.now < in->second.wholeAt) c.whole = false;
        c.empty = car && !t.driver, c.dressable = car && !g.noParts && g.now >= t.wholeAt + 250, c.version = t.version;
        if (t.nowhere) c.x = c.y = c.z = 0, c.key = 0, c.whole = false;
        out.push_back(c);
    }
    if (!car) out.push_back({g.me.x, g.me.y, g.me.z, 1, true, 1, 2});
    // Every other road is full of what is left of vehicles and people that are gone
    if (g.leftovers)
        for (float x = std::round((g.me.x - 500) / 200) * 200; x <= g.me.x + 500; x += 200)
            for (float y = std::round((g.me.y - 500) / 20) * 20; y <= g.me.y + 500; y += 20) {
                sp::gamemem::Thing c{x, y, 0, 0, false, 9999, 9999};
                c.leaving = true, out.push_back(c);
            }
    return !(car ? g.noCars : g.noPeople);
}
static bool pretendCars(std::vector<sp::gamemem::Thing>& out) { return pretend(true, out); }
static bool pretendPeople(std::vector<sp::gamemem::Thing>& out) { return pretend(false, out); }
static bool pretendRoads(float x, float y, float from, float farthest, std::vector<sp::gamemem::RoadPoint>& out) {
    out.clear();
    for (float a = std::round((x - farthest) / 100) * 100; g.nodes && a <= x + farthest; a += 100)
        for (float b = std::round((y - farthest) / 20) * 20; b <= y + farthest; b += 20)
            if (const float d = std::hypot(a - x, b - y); d >= from && d <= farthest) out.push_back({a, b, 0});
    return !g.noMap;
}
static bool pretendHandle(const sp::gamemem::Thing& c, uint64_t (&out)[2]) { const Entity e = handle(c.slot); return !g.noHandles && g.things.count(c.slot) ? (out[0] = e.a, out[1] = e.b, true) : false; }
static bool pretendParts(const sp::gamemem::Thing& c, std::vector<uint32_t>& out) {
    const auto i = g.things.find(c.slot);
    if (out.clear(); i == g.things.end() || g.noParts || g.noPartList) return false;
    return out.assign(i->second.parts.begin(), i->second.parts.end()), true;
}
static uintptr_t pretendTags(const sp::gamemem::Thing& c, uint32_t (&now)[sp::gamemem::kTags]) {
    const auto i = g.things.find(c.slot);
    if (i == g.things.end()) return 0;
    return memcpy(now, i->second.tags, sizeof now), reinterpret_cast<uintptr_t>(i->second.tags);
}
static bool pretendUntag(uintptr_t at, uint32_t before, uint32_t mark) {
    uint32_t* const word = reinterpret_cast<uint32_t*>(at);
    CHECK(*word == before && mark == 0x8000 && !g.inUnload);
    return *word &= ~mark, true;
}
static int pretendKeptOut(uint64_t key) { return static_cast<int>(g.keptOut.count(key)); }
// Whether a ready-made version is of that model: the game ignores the others
static bool fits(uint32_t version, uint64_t model) {
    return std::any_of(std::begin(vt::kVehicles), std::end(vt::kVehicles), [&](const vt::Pick& v) { return v.look == version && vt::kModels[v.firstModel].key == model; });
}

static uint64_t g_id, g_arg[32], g_ret[8];
static int g_n;
static std::set<uint64_t> g_unknown;
void nativeInit(uint64_t id) { g_id = id, g_n = 0; }
void nativePush64(uint64_t v) { g_arg[g_n++] = v; }
template <typename T> static T arg(int i) { T v; memcpy(&v, &g_arg[i], sizeof v); return v; }
template <typename T> static void ret(T v) { memcpy(g_ret, &v, sizeof v); }
uint64_t* nativeCall() {
    memset(g_ret, 0, sizeof g_ret);
    const uint64_t a = g_arg[0];
    const auto it = g.things.find(a);
    Thing* t = it == g.things.end() ? nullptr : &it->second;
    g.natives++;
    if (g.inUnload) return g_ret;  // VISE refuses natives there
    CHECK(!(g_n > 0 && g.deleted.count(a)) && !(g_n > 2 && g_id != 0x58807E9B3CC54789ull && g.deleted.count(g_arg[2])));
    switch (g_id) {
    case 0x6471F11FF69D8A77ull: ret(kMe); break;                                     // PLAYER_PED_ID
    case 0x5729033625EDA6F2ull: ret<int>(g.cutscene); break;
    case 0x20D007B80AB8D37Full: ret<int>(0); break;
    case 0x6F9A64F38E2B40A7ull: ret<int>(g.loading); break;
    case 0x18AFB44582A4E077ull: ret<int>(t && t->dead); break;                       // IS_ENTITY_DEAD
    case 0x91D0AAF83DCF226Aull: ret(t ? t->heading : 0.0f); break;                                    // heading
    case 0x05D67639D16BE4A0ull: ret<int>(g.seen); break;                             // IS_SPHERE_VISIBLE
    case 0xEC63BA54940423B9ull: ret<int>(!g.noGround || (g.groundAt && g.now > g.groundAt)); break;                                  // ground there
    case 0x272487E09EC3EA2Aull: ret<int>(g.onScreen); break;
    case 0xE5D157829F6B52FEull: {
        uint64_t in = a == kMe ? g.playerCar : 0;
        if (a != kMe) for (auto& [k, c] : g.things) if (c.car && c.driver == a) in = k;
        ret(in);
        break;
    }
    case 0x8F49AC9944BF22DDull: ret<uint64_t>(t ? t->driver : 0); break;
    case 0x61E3F9C208A4F29Dull: g.things[g_arg[2]].driver = a; break;
    case 0x62CC82FFB7FEBD6Aull: { Thing& c = g.things[g_arg[2]]; c.wander = true, c.speed = arg<float>(4); CHECK(static_cast<uint32_t>(g_arg[5]) == 0x104087); break; }
    case 0x03D84ECC9F9C8B14ull: g.density++, g.times = arg<float>(0); break;
    case 0x48E24B3273B0167Dull: g.onRoads++, g.roadTimes = arg<float>(0); break;
    case 0x6F1E15F3E06E2BBBull: g.density++, g.times = arg<float>(0); break;
    case 0xF863094301664992ull: CHECK(g_n == 3 && !g_arg[2]); g.controls++, g.disabled.insert(static_cast<uint32_t>(g_arg[1])); break;
    case 0x9D5FCC36F5C8DF0Eull: g.asked++; if (!g.groundAt) g.groundAt = g.now + 1000; break;
    case 0xBF48C5826C1F247Bull: {
        CHECK(g_n == 8 && !(g_arg[6] & 15) && !(g_arg[7] & 15));
        if (!g.nodes) break;
        Vector3 n = arg<Vector3>(0);
        n.x += 37, n.y -= 21;
        *reinterpret_cast<Vector3*>(g_arg[6]) = n, ret<int>(1);
        break;
    }
    case 0x3D4E6E6637D30DF7ull: ret<int>(g.hour); break;
    case 0xF4F4E615D069188Dull: ret(g.lastCar); break;
    case 0xC9BAE7E4AD0BA2FCull:
        CHECK(g_n == 5 && static_cast<int>(g_arg[4]) == 71 && g_arg[3]);
        for (auto& [k, c] : g.things) {  // the real game crashes there: on one half made, or with somebody half made in it
            if (g.viceHook || !c.car || c.key != g_arg[3] || std::hypot(c.at.x - arg<Vector3>(0).x, c.at.y - arg<Vector3>(0).y) > arg<float>(2)) continue;
            const auto in = g.things.find(c.driver);
            CHECK(!c.nowhere && g.now >= c.wholeAt && (in == g.things.end() || g.now >= in->second.wholeAt));
        }
        ret(nearest(true, g_arg[3], arg<Vector3>(0), arg<float>(2)));
        if (g.half) reinterpret_cast<uint32_t*>(g_ret)[3] = 0xFFFFFFFF;
        break;
    case 0x58807E9B3CC54789ull: {
        CHECK(g_n == 10 && !(g_arg[5] & 15)); g.asksPeople++;
        for (auto& [k, c] : g.things) CHECK(g.viceHook || c.car || (!c.nowhere && g.now >= c.wholeAt) || std::hypot(c.at.x - arg<Vector3>(0).x, c.at.y - arg<Vector3>(0).y) > arg<float>(2));
        const uint64_t e = nearest(false, 0, arg<Vector3>(0), arg<float>(2));
        *reinterpret_cast<Entity*>(g_arg[5]) = handle(e), ret<int>(e != 0);
        if (g.half) reinterpret_cast<uint32_t*>(g_arg[5])[2] = 0xFFFFFFFF;
        break;
    }
    case kCreate: case kCreatePed: {
        const bool car = g_id == kCreate;
        CHECK(g_n == 4 && g.loads > 0);
        if (g.answer != 1 || (!car && g.refusePed)) { g.badAsks++, ret<int>(g.answer != 1 ? g.answer : -1); break; }
        if (car && g.noKept && g.keptOut.count(a)) { ret<int>(g.noKept == 1 ? -1 : 1); break; }
        if (++g.creates % 3 == 0) { ret<int>(0); break; }  // busy
        g.due.push_back({g.now + ((car ? g.lateCars : g.latePeds) ? 9000 : 200), a, arg<Vector3>(1), arg<float>(3), car}), g.makingUntil = g.now + 4000, g.making = car ? "car" : "ped";
        ret<int>(1);
        break;
    }
    case 0x9DB903CF05D701C5ull: g.loads++, g.requested++; break;
    case 0x622A2E49ED7C4747ull: { static int asked; ret<int>(!g.noModel && ++asked % 2 == 0); break; }
    case 0xD742B065B5269106ull: CHECK(a); g.released++; break;
    case 0x2A3EF9B7C56C783Aull: CHECK(g_n == 3 && t); ret<int>(t && t->parts.count(static_cast<uint32_t>(g_arg[2]))); break;
    case 0x37B27ED0E86B4B03ull: CHECK(g_n == 3 && t && !t->car && g.claimed.count(a) && !g.foreign.count(a)); break;
    case 0x5F92584040AFFA8Bull: CHECK(g_n == 3 && t && t->car && g.now >= t->wholeAt); ret<uint32_t>(static_cast<uint32_t>(g_arg[2]) == 0xFDB508CBu && t ? paintIn(t->parts) : 0u); break;
    case 0xB0DB962C379802EBull: case 0x14E9193CDDCCA2CFull: CHECK(g_n == 2 && t && t->car); ret<int>(1); break;  // locked, stolen
    case 0xC1FA4ED3F186EF59ull: CHECK(g_n == 3 && t && t->car && g_arg[2] < 4); ret<int>(!g.broken); break;  // a window
    case 0xCC9674C536710C5Cull: {  // a paint's color
        CHECK(g_n == 4 && !(g_arg[1] & 15) && !(g_arg[2] & 15) && !(g_arg[3] & 15));
        const int light = a == 0xCD483452u ? 230 : 12;  // a white one, a black one and a yellow one; the others' colors it doesn't know
        if (a == 77) *reinterpret_cast<int*>(g_arg[1]) = 10, *reinterpret_cast<int*>(g_arg[2]) = 20, *reinterpret_cast<int*>(g_arg[3]) = 30;
        if (a == 0xCD483452u || a == 0x40B51B42u) for (int i = 1; i < 4; i++) *reinterpret_cast<int*>(g_arg[i]) = light;
        if (a == kYellowPaint) *reinterpret_cast<int*>(g_arg[1]) = 253, *reinterpret_cast<int*>(g_arg[2]) = 203, *reinterpret_cast<int*>(g_arg[3]) = 24;
        ret<int>(a == 77 || a == 0xCD483452u || a == 0x40B51B42u || a == kYellowPaint);
        break;
    }
    case 0x6641A3E95C5A9BCFull: {
        const uint32_t version = static_cast<uint32_t>(g_arg[2]);
        CHECK(g_n == 3 && t && fits(version, t->key) && !g.noParts && g.now >= t->wholeAt + 250);  // the real game crashes without that part
        if (t) t->version = g.refuseLook ? 99 : version, t->parts.insert(version), g.dressed += !g.refuseLook;
        break;
    }
    case 0x73B58F071DF56F62ull: {
        const uint64_t e = *reinterpret_cast<uint64_t*>(a);
        CHECK(e != g.playerCar && e != g.lastCar && g.things.count(e) && g.made.count(e) && g.claimed.count(e) && !g.foreign.count(e));
        if (g.stubborn < 2) g.deleted.insert(e), g.things.erase(e);
        break;
    }
    case 0x341ECCCD9DD4E67Full: CHECK(g_n == 2 && t); ret<int>(g.claimed.count(a) != 0); break;
    case 0x7991D342A806DA20ull:
        CHECK(g_n == 2 && !g.storys.count(a) && std::any_of(std::begin(vt::kOwn), std::end(vt::kOwn), [&](const vt::Own& o) { return o.key == a || a == vt::Mixer::kThePatriot; }));
        g.keeps++, g_arg[1] ? void(g.keptOut.insert(a)) : void(g.keptOut.erase(a));
        break;
    case 0xAD41E5E73182066Bull: CHECK(g_n == 3 && t && t->car && (arg<float>(2) == 0 || arg<float>(2) >= .3999f) && arg<float>(2) < 1); g.power = arg<float>(2), g.powerOf = a, g.powers++; break;
    case 0xBADBA0A62170658Bull: CHECK(g_n == 2 && t && t->car); ret<int>(0); break;  // its alarm
    case 0xF6740262543ACD06ull: ret<int>(g.stars); break;
    case 0x6DEF2C9A2589560Cull: ret<uint64_t>(t ? t->key : 0); break;
    case 0x3465D18749B305EBull: case 0xF043FD1068E2C789ull: break;
    case 0x18DF83E9A16B15F6ull: {
        CHECK(g_n == 2 && a != kMe && a != g.playerCar && a != g.lastCar && t && !g.foreign.count(a) && g.made.count(a) && g.claimed.count(a));
        if (!g.stubborn) g.deleted.insert(a), g.things.erase(a);
        break;
    }
    case 0xF7D1A79123E63D77ull: CHECK(g_n == 4 && t && !g.foreign.count(a)); g.claimed.insert(a); break;
    case 0xFA3FF61B2CBDA50Cull: g.cap = arg<float>(0); break;
    case 0xE0650B81A99AC517ull: g.parkedCap = arg<float>(0); break;
    case 0xC729E2B501205689ull: g.parked++, g.parkedTimes = arg<float>(0); break;
    case 0xBE729DC69D64058Bull: case 0xC9AB631CDA6A22BDull: { const uint64_t e = *reinterpret_cast<uint64_t*>(a); CHECK(g.things.count(e) && (g.mission || g.claimed.count(e))); g.things[e].kept = false; break; }
    case 0x34DBCCABDC3002B3ull: {                                                    // roads run north every 100 m
        if (!g.nodes) break;
        const Vector3 p = arg<Vector3>(0);
        Vector3 n = p;
        n.x = std::round(p.x / 100) * 100, n.y = std::round(p.y / 20) * 20;
        CHECK(!(g_arg[2] & 15) && !(g_arg[3] & 15));
        *reinterpret_cast<Vector3*>(g_arg[2]) = n, *reinterpret_cast<float*>(g_arg[3]) = 0.f;
        ret<int>(1);
        break;
    }
    default:
        if (g_id == 0xD1F0E9882BD42914ull) ret<int>(a == kMe || t);
        else if (g_id == 0x6C660BB25792A0F9ull) ret(a == kMe ? g.me : t ? t->at : Vector3{});
        else if (g_id == 0x5ACC207E04945AEFull) ret(a == kMe ? g.speed : t ? t->speed : 0.0f);
        else g_unknown.insert(g_id);
    }
    return g_ret;
}
void scriptRegister(HMODULE, void (*)()) {}
void scriptUnregister(HMODULE) {}
void scriptRegisterAdditionalThread(HMODULE, void (*)()) {}
void unloadHandlerRegister(HMODULE, void (*)()) {}

// The mod goes on where it was; with reloaded, it is a new copy that finds what the one before noted.
static void run(double minutes, bool reloaded = false) {
    if (!reloaded) SetEnvironmentVariableA("TOTALTRAFFICCONTROLLER_OUT", nullptr);
    g.until = g.now + static_cast<uint64_t>(minutes * 60000); try { testMain(); } catch (const Stop&) {}
}
static void go(float x, float y) { g.me = Vector3{}; g.me.x = x, g.me.y = y; }
// A new world; the clock goes on, past every rest.
static void fresh() { SetEnvironmentVariableA("TOTALTRAFFICCONTROLLER_OUT", nullptr); testLeave(); const uint64_t now = g.now, next = g.next; g = {}; g.now = now + 3600000, g.next = next; }
static void runUntilOneIsOut() { for (int i = 0; i < 600 && !carsOut(); i++) run(1); }

static uint64_t bitOf(const char* name) { for (size_t i = 0; i < std::size(vt::kAreaNames); i++) if (!strcmp(vt::kAreaNames[i], name)) return 1ull << i; return 0; }

static std::wstring settingsFile() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring all = path;
    return all.substr(0, all.find_last_of(L'\\') + 1) + L"TotalTrafficController\\config.ini";
}
static int kept(const wchar_t* key) { return static_cast<int>(GetPrivateProfileIntW(wcscmp(key, L"only_added") ? L"amounts" : L"kinds", key, 9, settingsFile().c_str())); }


// ---------- The settings panel ----------
static struct Hands { std::set<int> keys; sp::pads::Pad pad; bool mouse = false, front = true, shown = true, other = false; float x = 0, y = 0; } hand;
static void ui(int frames = 1) { for (int i = 0; i < frames; i++) testUiFrame(1 / 60.0); }
static void tap(int vk) { hand.keys = {vk}, ui(), hand.keys.clear(), ui(); }
static void push(uint32_t buttons) { hand.pad.connected = hand.pad.sony = true, hand.pad.buttons = buttons, ui(), hand.pad.buttons = 0, ui(20); }
static void combo(uint32_t first, uint32_t second) { hand.pad.connected = hand.pad.sony = true, hand.pad.buttons = first, ui(3), hand.pad.buttons |= second, ui(3), hand.pad.buttons = 0, ui(20); }
static void click(float x, float y) { hand.mouse = true, hand.x = (24 + x) / 1920, hand.y = (16 + y) / 1080, tap(VK_LBUTTON), hand.mouse = false; }
static void picture(const char* name) {
    float box[4];
    vt::panel::area(box);
    const vt::overlay::Picture p = vt::overlay::pictureOf(vt::panel::scene(), box, 2);
    CHECK(p.w > 100 && p.pixels.size() == static_cast<size_t>(p.w) * static_cast<size_t>(p.h));
    if (p.pixels.empty()) return;
    const auto stride = (static_cast<size_t>(p.w) * 3 + 3) & ~size_t{3};
    std::vector<uint8_t> out(stride * static_cast<size_t>(p.h));
    for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) {
        const uint32_t c = p.pixels[static_cast<size_t>(y) * static_cast<size_t>(p.w) + static_cast<size_t>(x)], keep = 255 - (c >> 24), back[] = {120, 110, 95};
        for (size_t k = 0; k < 3; k++) out[static_cast<size_t>(p.h - 1 - y) * stride + static_cast<size_t>(x) * 3 + k] = static_cast<uint8_t>(std::min<uint32_t>(255, (c >> (8 * k) & 255) + back[k] * keep / 255));
    }
    BITMAPFILEHEADER f = {};
    BITMAPINFOHEADER i = {};
    f.bfType = 0x4D42, f.bfOffBits = sizeof f + sizeof i, f.bfSize = f.bfOffBits + static_cast<DWORD>(out.size());
    i.biSize = sizeof i, i.biWidth = p.w, i.biHeight = p.h, i.biPlanes = 1, i.biBitCount = 24;
    if (FILE* file = nullptr; !fopen_s(&file, name, "wb") && file) fwrite(&f, sizeof f, 1, file), fwrite(&i, sizeof i, 1, file), fwrite(out.data(), out.size(), 1, file), fclose(file);
}
static void panelTests() {
    using namespace vt;
    overlay::allowed = [] { return false; };
    panel::windows = {[] { return hand.front; }, [](int vk) { return hand.keys.count(vk) > 0; }, [] { return hand.pad; }, [](float& x, float& y) { x = hand.x, y = hand.y; return hand.mouse; }, [] { return hand.shown; }, [] { return false; }, [] { return false; }, [] { return hand.other; }};
    fresh(), resetLevels();
    ui(2);
    CHECK(!panel::isOpen() && g.controls == 0 && g.blocked == 0);
    // Home opens and closes it; meanwhile the game gets everything but the driving
    tap(VK_HOME);
    CHECK(panel::isOpen() && g.controls > 50 && (g.blocked & VH_BLOCK_MOUSE) && g.keysKept.count(VK_ESCAPE) && !g.keysKept.count('W'));
    CHECK(!g.disabled.count(0));
    CHECK(panel::scene().lines[0].name == "Traffic density");
    for (const panel::Line& l : panel::scene().lines) CHECK(!l.about.empty());
    picture("panel-traffic.bmp");
    tap(VK_HOME), ui(120);
    g.controls = 0, g.blocked = 0, g.keysKept.clear(), ui(5);
    CHECK(!panel::isOpen() && !g.controls && !g.blocked && !g.keysKept.count(VK_ESCAPE));
    // Rows: with the keys
    tap(VK_HOME), tap(VK_RIGHT);
    CHECK(amountOf(All) == 110 && panel::scene().lines[0].value == "110%" && panel::scene().lines[0].kind == panel::Line::Slider);
    for (int i = 0; i < 12; i++) tap(VK_RIGHT);
    CHECK(amountOf(All) == 200 && levelOf(All) == Extreme && panel::scene().lines[0].value == "200%" && panel::scene().lines[0].at == panel::scene().lines[0].of);
    for (int i = 0; i < 25; i++) tap(VK_LEFT);
    CHECK(amountOf(All) == 0 && levelOf(All) == Off && panel::scene().lines[0].value == "Off");
    tap(VK_RETURN);  // back to the usual
    CHECK(amountOf(All) == 100 && panel::scene().lines[0].value == "Normal");
    tap(VK_LEFT);
    for (int i = 0; i < 7; i++) tap(VK_DOWN);
    for (const panel::Line& l : panel::scene().lines) CHECK(l.name != "Custom cars");
    CHECK(panel::scene().lines[7].name == "Motorcycles");
    for (int i = 0; i < 25; i++) tap(VK_RIGHT);
    CHECK(amountOf(Bikes) == 200 && panel::scene().lines[7].value == "Max");
    // How much the mod adds: a row like the others
    tap(VK_DOWN);
    CHECK(panel::scene().lines[8].name == "Additional Traffic Spawns" && panel::scene().lines.size() == kShownRows + 1);
    tap(VK_RIGHT);
    CHECK(amountOf(Extra) == 110);
    for (int i = 0; i < 12; i++) tap(VK_LEFT);
    CHECK(levelOf(Extra) == Off);
    setOnlyAdded(true);
    // The parked ones: the last of the rows
    tap(VK_DOWN), tap(VK_RIGHT);
    CHECK(panel::scene().lines[9].name == "Parked cars" && amountOf(Parked) == 110 && !panel::scene().help[0].empty());
    // Every kind says something of its own at each place, and it fits
    for (int row = 0; row < Rows; row++) for (const int amount : {0, 50, 100, 150, 200}) setAmount(row, amount);
    resetLevels(), setAmount(Bikes, 200), setAmount(Extra, 0), setAmount(Parked, 110), setOnlyAdded(true);
    // Reset asks once more
    tap(VK_DOWN), tap(VK_RETURN);
    CHECK(amountOf(Bikes) == 200);
    tap(VK_RETURN);
    CHECK(levelOf(Bikes) == Normal && levelOf(All) == Normal && levelOf(Extra) == Normal && levelOf(Parked) == Normal && !onlyAdded());
    tap(VK_ESCAPE);
    CHECK(!panel::isOpen());
    ui(120);
    // The controller: right stick and d-pad right open it, L1 and R1 change the tab, Circle closes it
    combo(KEROSENE_PAD_R3, KEROSENE_PAD_RIGHT);
    CHECK(panel::isOpen() && levelOf(All) == Normal);
    ui(60);
    push(KEROSENE_PAD_RIGHT);
    CHECK(amountOf(All) == 110);
    push(KEROSENE_PAD_RB);
    CHECK(panel::scene().tab == 1);
    picture("panel-controls.bmp");
    push(KEROSENE_PAD_RB);
    CHECK(panel::scene().tab == 2 && panel::scene().lines[0].of == previewCount());
    picture("panel-test.bmp");
    push(KEROSENE_PAD_DOWN), push(KEROSENE_PAD_DOWN);
    CHECK(panel::scene().lines[2].name == "Only added cars" && !onlyAdded());
    push(KEROSENE_PAD_A);
    CHECK(onlyAdded() && panel::scene().lines[2].on);
    push(KEROSENE_PAD_LEFT);
    CHECK(!onlyAdded());
    // Nothin' but Patriots: a switch, and Reset takes it off
    push(KEROSENE_PAD_DOWN);
    CHECK(panel::scene().lines[3].name == "Nothin' but Patriots" && panel::scene().lines[3].kind == panel::Line::Toggle && !panel::scene().lines[3].on && !onlyPatriots());
    push(KEROSENE_PAD_RIGHT);
    CHECK(onlyPatriots() && panel::scene().lines[3].on);
    picture("panel-patriots.bmp");
    push(KEROSENE_PAD_LEFT);
    CHECK(!onlyPatriots());
    push(KEROSENE_PAD_A);
    CHECK(onlyPatriots());
    resetLevels();
    CHECK(!onlyPatriots());
    CHECK(panel::scene().lines.size() == 4);  // the boost to be found is found, and its row gone
    push(KEROSENE_PAD_B);
    CHECK(!panel::isOpen());
    ui(120), g.controls = 0, ui(3);
    CHECK(!g.controls);
    // The d-pad first and then the stick click is the game's: it stays closed
    combo(KEROSENE_PAD_RIGHT, KEROSENE_PAD_R3);
    CHECK(!panel::isOpen());
    // Another mod's combo, or one of the two buttons, doesn't
    combo(KEROSENE_PAD_R3, KEROSENE_PAD_LEFT), push(KEROSENE_PAD_RIGHT), push(KEROSENE_PAD_R3);
    CHECK(!panel::isOpen());
    // The mouse
    // On a slider: there, and along with it while the button is down, also beside the panel; let go, and it stays
    tap(VK_HOME), click(282, 114 + 39.4f * 4.5f);
    CHECK(amountOf(Super) == 20);
    click(150, 114 + 39.4f * 4.5f); CHECK(amountOf(Super) == 20);
    hand.mouse = true, hand.x = (24 + 322) / 1920.f, hand.y = (16 + 114 + 39.4f * 4.5f) / 1080, hand.keys = {VK_LBUTTON}, ui();
    CHECK(amountOf(Super) == 100);
    hand.x = (24 + 352) / 1920.f, ui(); CHECK(amountOf(Super) == 160);
    hand.x = 900 / 1920.f, ui(); CHECK(amountOf(Super) == 200);
    hand.keys.clear(), ui(), hand.x = 0, ui(3); CHECK(amountOf(Super) == 200); hand.mouse = false;
    setAmount(Sports, 160), setAmount(Classics, 0), setAmount(Work, 40), picture("panel-traffic.bmp");
    click(150, 67);
    CHECK(panel::scene().tab == 1);
    // A new key; one that is taken is refused; Default brings Home back
    click(250, 141), ui(3), tap('B'), ui(3);
    CHECK(openers.key == 'B');
    click(250, 141), ui(3), tap(VK_F4), ui(3);
    CHECK(openers.key == 'B' && !usableKey(VK_F4) && !usablePad(0x0204));
    tap('B');
    CHECK(!panel::isOpen());
    ui(120), tap(VK_HOME);
    CHECK(!panel::isOpen());
    tap('B');
    CHECK(panel::isOpen());
    saveIfDue();
    CHECK(GetPrivateProfileIntW(L"controls", L"key", 0, settingsFile().c_str()) == 'B');
    // Both taken away: Home still opens it
    click(150, 67), click(250, 141), ui(3), tap(VK_ESCAPE), ui(3), click(250, 173), ui(3), tap(VK_ESCAPE), ui(3);
    CHECK(!openers.key && !openers.pad && panel::isOpen());
    tap(VK_ESCAPE), ui(120), tap(VK_HOME);
    CHECK(panel::isOpen());
    openers.key = kDefaultKey, openers.pad = kDefaultPad, openersChanged();
    // It never holds the keys for a panel nobody sees, nor beside the speedometer's, nor for ever
    hand.shown = false, ui(200);
    CHECK(!panel::isOpen());
    hand.shown = true, ui(120), tap(VK_HOME), hand.other = true, ui(30);
    CHECK(!panel::isOpen());
    ui(120), tap(VK_HOME);
    CHECK(!panel::isOpen());
    hand.other = false, ui(120), tap(VK_HOME);
    CHECK(panel::isOpen());
    ui(60 * 62);
    CHECK(!panel::isOpen());
    // Another window in front: no key of the player's opens it
    hand.front = false, tap(VK_HOME), hand.front = true, ui(3);
    CHECK(!panel::isOpen());
    // From the pause menu, where the script loop stands still. No game function may be called there
    CHECK(vice_traffic_pause_open() == 1 && panel::isOpen());
    Sleep(400);
    g.natives = 0, g.stillNow = true;
    hand.keys = {VK_RETURN};
    CHECK(vice_traffic_pause_frame() == 1);
    {
        // VISE's own list, as VISE 1.1.0 asks for it: a controller that isn't there is left alone for two seconds
        const sp::pads::Pad before = hand.pad;
        hand.pad = {};
        CHECK(vice_traffic_pause_pad() == 0);
        hand.pad.connected = hand.pad.sony = true, hand.pad.buttons = 2;
        CHECK(vice_traffic_pause_pad() == 0x10000);  // the panel is open: there, and nothing pressed
        CHECK(panel::listButtons(false) == 0x10002);
        int moved = 0, leftAlone = 0;
        bool was = false;
        for (int at = 0; at < 600; at++) {  // ten seconds, ten presses of a tenth of a second
            hand.pad.buttons = at % 60 < 6 ? 2 : 0;
            if (at < leftAlone) { was = false; continue; }
            const int answer = panel::listButtons(false);
            if (!answer) { leftAlone = at + 120, was = false; continue; }
            const bool down = (answer & 0xFFFF) == 2;
            moved += down && !was, was = down;
        }
        CHECK(moved == 10);
        hand.pad.sony = false;
        CHECK(panel::listButtons(false) == 0);  // an Xbox pad: VISE sees it by itself
        hand.pad = before;
    }
    hand.keys.clear(), vice_traffic_pause_frame();
    picture("panel-pause.bmp");
    const int before = amountOf(All);
    hand.keys = {VK_RIGHT}, vice_traffic_pause_frame(), hand.keys.clear(), vice_traffic_pause_frame();
    CHECK(amountOf(All) == before + 10);
    hand.keys = {VK_ESCAPE};
    CHECK(vice_traffic_pause_frame() == 1 && !panel::isOpen());  // Esc is still down: the pause menu must not get it
    Sleep(200);
    CHECK(vice_traffic_pause_frame() == 1);
    hand.keys.clear(), vice_traffic_pause_frame();
    CHECK(vice_traffic_pause_frame() == 0 && g.natives == 0);
    CHECK(GetPrivateProfileIntW(L"amounts", L"all", 9, settingsFile().c_str()) == static_cast<UINT>(before + 10));
    // The pause menu closed by itself under the page: the game goes on, and the page leaves
    CHECK(vice_traffic_pause_open() == 1);
    g.stillNow = false, ui(3);
    CHECK(panel::isOpen());
    Sleep(1050), ui();
    CHECK(!panel::isOpen() && vice_traffic_pause_frame() == 0);
    resetLevels(), saveIfDue();
}

// The readers themselves, against a made-up game laid out as they expect it
// ---------- The lists the game's traffic picks from ----------
// A pretend piece of the game's memory, laid out as groups.h says.
struct Lists {
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xAA00000, MEM_RESERVE, PAGE_READWRITE));
    uint8_t* heap = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x100000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    size_t used = 0;
    template <typename T> static void put(uint8_t* at, T v) { memcpy(at, &v, sizeof v); }
    uint8_t* take(size_t n) { uint8_t* p = heap + used; used += (n + 15) & ~size_t{15}; return p; }
    uint8_t* fixed(size_t at) { VirtualAlloc(base + at, 16, MEM_COMMIT, PAGE_READWRITE); return base + at; }
    std::vector<uint8_t*> entries;
    uint8_t *slot = nullptr, *manager = nullptr;
    explicit Lists(const std::vector<std::vector<uint64_t>>& groups) {
        manager = take(0xC0);
        uint8_t *names = take(groups.size() * 8), *all = take(groups.size() * 8), *top = take(16), *blocks = take(0x18), *lists = take(0x58 * 2), *of = take(0x38 * (groups.size() + 1));
        for (size_t n = 0; n < groups.size(); n++) {
            uint8_t *one = take(0x20), *e = take(groups[n].size() * 0x48);
            put(names + n * 8, static_cast<uint32_t>(100 + n)), put(names + n * 8 + 4, static_cast<uint32_t>(n)), put(all + n * 8, one);
            put(one + 8, static_cast<uint32_t>(100 + n)), put(one + 0x10, e), put(one + 0x18, static_cast<uint16_t>(groups[n].size()));
            for (size_t i = 0; i < groups[n].size(); i++) put(e + i * 0x48, groups[n][i]), put(e + i * 0x48 + 8, i % 2 ? uint64_t{0x1234500} + i : 0), put(e + i * 0x48 + 0x10, 1.0f);
            put(of + n * 0x38, static_cast<uint32_t>(100 + n)), of[n * 0x38 + 4] = 10;
            entries.push_back(e);
        }
        put(of + groups.size() * 0x38, 99999u), of[groups.size() * 0x38 + 4] = 10;  // one that isn't there
        put(manager + 0x90, all), put(manager + 0xA8, names), put(manager + 0xB0, static_cast<uint16_t>(groups.size()));
        put(top, blocks), put(top + 8, uint16_t{1}), put(blocks + 0x0C, 2u), put(blocks + 0x10, lists);
        put(lists + 0x58 + 0x0C, static_cast<uint32_t>(groups.size() + 1)), put(lists + 0x58 + 0x10, of);
        slot = take(0x300);
        put(slot + 0x10, 2u), put(slot + 0x18, 1u), put(slot + 0x64, 0x003FFFFFu);
        put(slot + 0x110, 1u), put(slot + 0x118, 0u), put(slot + 0x164, 0x00400001u);
        put(slot + 0x210, 2u), put(slot + 0x218, 0x4000u), put(slot + 0x264, 7u);
        uint8_t *models = take(8 * 0x18), *model = take(0x100);
        put(models + 0x18, model), put(model + 0x60, uint64_t{0x77});
        put(fixed(0xA1EFCC4), 3u), put(fixed(0xA1EFCC8), slot), put(fixed(0xA1E89D8), top), put(fixed(0xA9EC8E0), manager), put(fixed(0x76D5C98), models), put(fixed(0x76D5CA0), 0x18u);
        sp::groups::open(reinterpret_cast<uintptr_t>(base));
    }
    void open() const { sp::groups::open(reinterpret_cast<uintptr_t>(base)); }
    ~Lists() { sp::groups::open(0), VirtualFree(base, 0, MEM_RELEASE), VirtualFree(heap, 0, MEM_RELEASE); }
    std::vector<uint8_t> copy() const { return {heap, heap + used}; }
    uint64_t key(size_t n, size_t i) const { uint64_t k; return memcpy(&k, entries[n] + i * 0x48, 8), k; }
    uint64_t look(size_t n, size_t i) const { uint64_t k; return memcpy(&k, entries[n] + i * 0x48 + 8, 8), k; }
};
// What the shops have, laid out as groups.h says: vehicles 10 (two kits, as the Patriot), 20 (has the engine), 30 (none, and not the unused set), 40 (a wrong engine)
struct Shops {
    uint8_t* base = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0xAC00000, MEM_RESERVE, PAGE_READWRITE));
    uint8_t* heap = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    size_t used = 0x40;
    uint8_t *usual = nullptr, *unused = nullptr, *engine = nullptr, *wrong = nullptr, *places = nullptr, *all = nullptr;
    std::map<uint64_t, std::vector<uint8_t*>> lists;  // of each kit
    std::map<uint64_t, uint8_t*> cars;
    template <typename T> static void put(uint8_t* at, T v) { memcpy(at, &v, sizeof v); }
    uint8_t* take(size_t n, size_t table = 0) { uint8_t* p = heap + used; used += (n + 15) & ~size_t{15}; if (table) put(p, base + table); return p; }
    uint8_t* fixed(size_t at) { VirtualAlloc(base + at, 16, MEM_COMMIT, PAGE_READWRITE); return base + at; }
    uint8_t* set(uint32_t key, uint32_t slot, std::vector<uint32_t> parts, uint32_t marks, uint32_t shops) {
        uint8_t *s = take(0x30, 0x63E3070), *from = take(0x48, 0x63E2F80), *slots = take(4), *of = take(parts.size() * 4);
        put(s + 0x10, from), put(s + 0x20, key), put(from + 8, key), put(from + 0x0C, marks), put(from + 0x10, 1u), put(from + 0x18, slots), put(slots, slot);
        put(from + 0x20, static_cast<uint32_t>(parts.size())), put(from + 0x28, of), put(from + 0x40, shops), memcpy(of, parts.data(), parts.size() * 4);
        return s;
    }
    void car(uint64_t key, const std::vector<std::vector<uint8_t*>>& kits) {
        uint8_t *v = take(0x50, 0x63DF690), *of = take(kits.size() * 8);
        put(v + 0x20, key), put(v + 0x40, static_cast<uint32_t>(kits.size())), put(v + 0x48, of), cars[key] = v;
        for (size_t k = 0; k < kits.size(); k++) {
            uint8_t *kit = take(0x100, 0x63E30F0), *list = take(kits[k].size() * 8);
            put(of + k * 8, kit), put(kit + 0x58, static_cast<uint32_t>(kits[k].size())), put(kit + 0x60, list), memcpy(list, kits[k].data(), kits[k].size() * 8), lists[key].push_back(list);
        }
        size_t i = 0;
        for (const auto& one : cars) put(places + 4 * i++, static_cast<uint32_t>(one.second - heap));
        put(all + 0x14, static_cast<uint32_t>(cars.size()));
    }
    Shops() {
        places = take(64), all = take(0x40, 0x63E6360), put(all + 0x18, places), put(fixed(0xAB83EC0), heap), put(fixed(0xA922F30), all);
        usual = set(0x9D92380C, 0x03BC4FB4, {1, 2, 3}, 0, 0x7CFD), unused = set(0x610A6658, 0x63E56DDF, {0x8E156D2E}, 0, 0);
        engine = set(0x0B96D453, 0x1324C9DA, {0xE138DC3E, 0xEFEB79A3, 0x2711E7F7, 0xB46A82A2}, 0, 0xCFD), wrong = set(0x0B96D453, 0x1324C9DA, {1, 2, 3, 4}, 0, 0xCFD);
        car(10, {{usual, unused, usual}, {unused, usual}}), car(20, {{usual, engine}}), car(30, {{usual}}), car(40, {{wrong}});
        sp::groups::open(reinterpret_cast<uintptr_t>(base));
    }
    ~Shops() { sp::groups::open(0), VirtualFree(base, 0, MEM_RELEASE), VirtualFree(heap, 0, MEM_RELEASE); }
    uint8_t* at(uint64_t key, size_t kit, size_t i) { uint8_t* p; return memcpy(&p, lists[key][kit] + i * 8, 8), p; }
    std::vector<uint8_t> copy() const { return {heap, heap + 0x10000}; }
};
static void shopTests() {
    using sp::groups::Offered; using sp::groups::offerEngine;
    std::vector<sp::groups::Swap> done;
    const uint64_t like[] = {99, 30, 40, 20}, bad[] = {99, 30, 40};
    CHECK(offerEngine(10, like, 4, done) == Offered::NotKnown);  // not open yet
    Shops s;
    const auto was = s.copy();
    // A vehicle that isn't there, one without the unused set, and no good engine to be had: nothing is touched
    CHECK(offerEngine(11, like, 4, done) == Offered::NotKnown && offerEngine(1, like, 4, done) == Offered::NotKnown && offerEngine(100, like, 4, done) == Offered::NotKnown);
    CHECK(offerEngine(30, like, 4, done) == Offered::Refused && offerEngine(10, bad, 3, done) == Offered::NotKnown && done.empty() && s.copy() == was);
    // Both kits, in that place only; the second time there is nothing left to do
    CHECK(offerEngine(10, like, 4, done) == Offered::There && done.size() == 2);
    CHECK(s.at(10, 0, 0) == s.usual && s.at(10, 0, 1) == s.engine && s.at(10, 0, 2) == s.usual && s.at(10, 1, 0) == s.engine && s.at(10, 1, 1) == s.usual && s.at(20, 0, 1) == s.engine);
    const auto now = s.copy();
    size_t differ = 0;
    for (size_t i = 0; i < was.size(); i += 8) differ += memcmp(&was[i], &now[i], 8) != 0;
    CHECK(differ == 2 && offerEngine(10, like, 4, done) == Offered::There && done.size() == 2 && s.copy() == now);
    { std::vector<sp::groups::Swap> its; CHECK(offerEngine(20, like, 4, its) == Offered::There && its.empty() && s.copy() == now); }  // has its own
    sp::groups::takeBack(10, done);
    CHECK(done.empty() && s.copy() == was);
    // The game put something else there meanwhile: that stays
    CHECK(offerEngine(10, like, 4, done) == Offered::There); Shops::put(s.lists[10][0] + 8, s.usual), sp::groups::takeBack(10, done);
    CHECK(s.at(10, 0, 1) == s.usual && s.at(10, 1, 0) == s.unused); Shops::put(s.lists[10][0] + 8, s.unused);
    CHECK(s.copy() == was);
    // Anything not as described: nothing is touched. Each time one thing is wrong
    const auto spoiled = [&](uint8_t* at, auto value) {
        const auto good = s.copy();
        Shops::put(at, value);
        const auto then = s.copy();
        CHECK(offerEngine(10, like, 4, done) == Offered::NotKnown && done.empty() && s.copy() == then);
        memcpy(s.heap, good.data(), good.size());
    };
    uint8_t *kit = nullptr, *list = s.lists[10][1], *from = nullptr, *kits = nullptr;
    memcpy(&kits, s.cars[10] + 0x48, 8), memcpy(&kit, kits + 8, 8), memcpy(&from, s.engine + 0x10, 8);
    spoiled(s.all, uint64_t{1}), spoiled(s.all + 0x14, 0u), spoiled(s.all + 0x14, 5000u), spoiled(s.all + 0x18, uint64_t{0}), spoiled(s.cars[10], uint64_t{5}), spoiled(s.places, 0u);
    spoiled(s.cars[10] + 0x40, 0u), spoiled(s.cars[10] + 0x40, 17u), spoiled(kits + 8, uint64_t{0x20000}), spoiled(kit, uint64_t{5}), spoiled(kit + 0x58, 0u), spoiled(kit + 0x58, 5000u), spoiled(kit + 0x60, uint64_t{0});
    spoiled(list + 8, uint64_t{0}), spoiled(s.unused, uint64_t{5}), spoiled(s.engine, uint64_t{5});
    spoiled(from, uint64_t{5}), spoiled(from + 8, 1u), spoiled(from + 0x0C, 0x10000u), spoiled(from + 0x10, 2u), spoiled(from + 0x20, 3u), spoiled(from + 0x28, uint64_t{0}), spoiled(from + 0x40, 0u);
    // The lists loaded anew elsewhere: the old places are no longer the mod's, and stay as they are
    { CHECK(offerEngine(10, like, 4, done) == Offered::There && done.size() == 2);
      uint8_t* const anew = s.take(16);
      Shops::put(anew, s.unused), Shops::put(anew + 8, s.usual), Shops::put(kit + 0x60, anew);
      auto kept = done;
      sp::groups::takeBack(10, kept);
      CHECK(kept.empty() && s.at(10, 0, 1) == s.unused && s.at(10, 1, 0) == s.engine);
      CHECK(offerEngine(10, like, 4, done) == Offered::There && done.size() == 2 && done[0].at == reinterpret_cast<uintptr_t>(s.lists[10][0] + 8) && done[1].at == reinterpret_cast<uintptr_t>(anew));
      sp::groups::takeBack(10, done);
      CHECK(!memcmp(anew, &s.unused, 8) && s.at(10, 0, 1) == s.unused && s.at(10, 1, 0) == s.engine);
      memcpy(s.heap, was.data(), was.size()); }
    // One of the two can't be written: that one is tried again
    { auto* const fixed = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
      DWORD old1 = 0;
      Shops::put(fixed, s.unused), Shops::put(fixed + 8, s.usual), Shops::put(kit + 0x60, fixed), VirtualProtect(fixed, 0x1000, PAGE_READONLY, &old1);
      CHECK(offerEngine(10, like, 4, done) == Offered::Refused && done.size() == 1 && s.at(10, 0, 1) == s.engine && !memcmp(fixed, &s.unused, 8));
      VirtualProtect(fixed, 0x1000, PAGE_READWRITE, &old1);
      CHECK(offerEngine(10, like, 4, done) == Offered::There && done.size() == 2 && !memcmp(fixed, &s.engine, 8));
      sp::groups::takeBack(10, done);
      CHECK(!memcmp(fixed, &s.unused, 8) && s.at(10, 0, 1) == s.unused);
      memcpy(s.heap, was.data(), was.size()), VirtualFree(fixed, 0, MEM_RELEASE); }
    // Memory that can't be written is left alone
    DWORD old = 0;
    VirtualProtect(s.heap, 0x10000, PAGE_READONLY, &old);
    CHECK(offerEngine(10, like, 4, done) == Offered::Refused && done.empty() && s.copy() == was);
    VirtualProtect(s.heap, 0x10000, PAGE_READWRITE, &old);
    CHECK(offerEngine(10, like, 4, done) == Offered::There && done.size() == 2); sp::groups::takeBack(10, done);
    CHECK(s.copy() == was);
}
// The parts' records as the game has them, and what bestGears makes of them
struct Records {
    Shops s;
    uint8_t *list = nullptr, *records[2] = {}, *items[2] = {}, *groups[2] = {}, *lists[2] = {}, *pairs[2] = {}, *box = nullptr, *gears = nullptr;
    static constexpr uint32_t kKeys[2] = {0xFBEF2E18, 0x622F3218};  // level 3, and the Patriot's, which has a gearbox too
    Records() {
        list = s.take(8 * 20);
        for (int i = 0; i < 2; i++) {
            uint8_t* const r = records[i] = s.take(0x48, 0x6559A90);
            const uint32_t many = i ? 2 : 1;
            lists[i] = s.take(16), groups[i] = s.take(0x18, 0x655BBE0), pairs[i] = s.take(0x50), items[i] = s.take(0xA0);
            Shops::put(list + 8 * (i * 2 + 1), r), Shops::put(r + 8, kKeys[i]), Shops::put(r + 0x10, many), Shops::put(r + 0x14, many), Shops::put(r + 0x18, lists[i]), Shops::put(lists[i], groups[i]);
            Shops::put(groups[i] + 8, 2u), Shops::put(groups[i] + 12, 2u), Shops::put(groups[i] + 0x10, pairs[i]);
            Shops::put(pairs[i], 0x6FDD2F18u), Shops::put(pairs[i] + 0x18, 2u), Shops::put(pairs[i] + 0x1C, 2u), Shops::put(pairs[i] + 0x20, items[i]);
            const auto item = [&](uint32_t at, uint32_t what, float v) { Shops::put(items[i] + 0x50 * at, what), Shops::put(items[i] + 0x50 * at + 4, 2u), Shops::put(items[i] + 0x50 * at + 8, v); };
            item(0, 0x70AC2122, -.75f), item(1, 0x2247B8D5, -.45f);
        }
        box = s.take(0x40, 0x6559A30), gears = s.take(0x20), Shops::put(box + 8, 100.f), Shops::put(box + 0x10, gears), Shops::put(box + 0x18, uint16_t{7}), Shops::put(box + 0x1A, uint16_t{7}), Shops::put(box + 0x20, -1.f), Shops::put(lists[1] + 8, box);
        for (int i = 0; const float ratio : {-3.8f, 3.7f, 2.32f, 1.65f, 1.27f, 1.f, .82f}) Shops::put(gears + 4 * i++, ratio);
        Shops::put(s.fixed(0x8FE66B8), list), Shops::put(s.base + 0x8FE66C0, uint16_t{20});
    }
    template <typename T> static T at(const uint8_t* p) { T v; return memcpy(&v, p, sizeof v), v; }
    // What the game copies of a box: the top speed, and as many gears as it counts
    static std::vector<float> read(const uint8_t* box) {
        std::vector<float> all{at<float>(box + 8)};
        for (int i = 0; i < at<uint16_t>(box + 0x18); i++) all.push_back(at<float>(at<const uint8_t*>(box + 0x10) + 4 * i));
        return all;
    }
    static bool four(const uint8_t* box) { return read(box) == std::vector<float>{47, -3.5f, 3.5f, 2.25f, 1.5f, 1}; }
};
static void recordTests() {
    using sp::groups::bestGears; using sp::groups::ownGears;
    std::vector<sp::groups::Swap> done;
    sp::groups::open(0);
    CHECK(!bestGears(done) && done.empty());
    Records r;
    sp::groups::open(reinterpret_cast<uintptr_t>(r.s.base));
    const auto was = r.s.copy();
    for (int again = 0; again < 2; again++) {
        CHECK(bestGears(done) && done.size() == 5 && Records::four(r.box));
        // Only numbers in the box and its gears: no list, no place to go by, nor how much room there is
        for (const sp::groups::Swap& w : done) CHECK((w.at >= reinterpret_cast<uintptr_t>(r.gears) && w.at < reinterpret_cast<uintptr_t>(r.gears) + 24) || w.at == reinterpret_cast<uintptr_t>(r.box) + 8 || w.at == reinterpret_cast<uintptr_t>(r.box) + 0x18);
        CHECK(Records::at<uint8_t*>(r.box + 0x10) == r.gears && Records::at<uint16_t>(r.box + 0x1A) == 7 && Records::at<float>(r.box + 0x20) == -1 && Records::at<uint32_t>(r.box + 0xC) == 0);
        const auto then = r.s.copy();
        CHECK(bestGears(done) && done.size() == 5 && r.s.copy() == then);  // a second time: nothing
        done.clear(); CHECK(bestGears(done) && done.size() == 5 && r.s.copy() == then);  // the mod loaded anew without having put them back
        ownGears(done); CHECK(done.empty() && r.s.copy() == was);
        ownGears(done); CHECK(r.s.copy() == was);
    }
    // More pull in first than level 2 (188.9 / 38.8 * 2.78, the most it has), a faster top, and no gap wider than its widest
    {
        CHECK(bestGears(done));
        const std::vector<float> all = Records::read(r.box);
        CHECK(188.9f / all[0] * all[2] / all.back() > 188.9f / 38.8f * 2.78f && all[0] > 44.3f);
        const float last = 188.9f / (all[0] * 1.14f);
        CHECK(372 / last > 100 && 372 / last < 110 && last * all[2] > 188.9f / (38.8f * 1.12f) * 2.78f);
        for (size_t i = 3; i < all.size(); i++) CHECK(all[i] < all[i - 1] && all[i - 1] / all[i] < 2.78f / 1.52f);
        ownGears(done);
    }
    // Anything not as expected: nothing is changed
    const auto spoiled = [&](uint8_t* at, auto to) {
        const auto before = Records::at<decltype(to)>(at);
        Shops::put(at, to);
        const auto then = r.s.copy();
        for (int i = 0; i < 2; i++) CHECK(!bestGears(done) && done.empty() && r.s.copy() == then);
        Shops::put(at, before);
    };
    spoiled(r.records[1] + 8, 5u), spoiled(r.records[1] + 0x10, 3u), spoiled(r.records[1] + 0x14, 3u), spoiled(r.records[1], uint64_t{5}), spoiled(r.records[1] + 0x18, uint64_t{0}), spoiled(r.groups[1], uint64_t{5});
    spoiled(r.box, uint64_t{5}), spoiled(r.box + 8, 90.f), spoiled(r.box + 0xC, 1u), spoiled(r.box + 0x18, uint16_t{4}), spoiled(r.box + 0x1A, uint16_t{8}), spoiled(r.box + 0x10, uint64_t{0}), spoiled(r.box + 0x18, uint16_t{5});
    for (int i = 0; i < 7; i++) spoiled(r.gears + 4 * i, 1.1f);
    CHECK(bestGears(done) || bestGears(done)); ownGears(done); CHECK(r.s.copy() == was);
    // Not readable for a moment: kept, and put back at the next try
    CHECK(bestGears(done)); Shops::put(r.s.base + 0x8FE66C0, uint16_t{0});
    { const auto then = r.s.copy(); ownGears(done); CHECK(done.size() == 5 && r.s.copy() == then); }
    Shops::put(r.s.base + 0x8FE66C0, uint16_t{20}), ownGears(done); CHECK(done.empty() && r.s.copy() == was);
    // The game is clearing its records: the places are zeros already. Nothing is written
    for (const bool back : {false, true}) {
        CHECK(bestGears(done)); Shops::put(r.lists[0], uint64_t{0}), Shops::put(r.lists[1], uint64_t{0}), Shops::put(r.lists[1] + 8, uint64_t{0});
        const auto then = r.s.copy();
        if (back) ownGears(done); else CHECK(!bestGears(done) && !bestGears(done));
        CHECK(r.s.copy() == then); ownGears(done); CHECK(done.empty() && r.s.copy() == then);
        memcpy(r.s.heap, was.data(), was.size());
    }
    // The Patriot's record and box loaded anew, the list where it was: the old ones aren't touched any more, the new one gets it at once
    for (const bool back : {false, true}) {
        CHECK(bestGears(done));
        uint8_t *const copy = r.s.take(0x48), *const l = r.s.take(16), *const box = r.s.take(0x40), *const gears = r.s.take(0x20);
        memcpy(copy, r.records[1], 0x48), memcpy(box, was.data() + (r.box - r.s.heap), 0x40), memcpy(gears, was.data() + (r.gears - r.s.heap), 0x20);
        Shops::put(box + 0x10, gears), Shops::put(l, r.groups[1]), Shops::put(l + 8, box), Shops::put(copy + 0x18, l), Shops::put(r.list + 8 * 3, copy);
        const auto then = r.s.copy();
        if (back) { ownGears(done); CHECK(done.empty() && r.s.copy() == then); }
        else {
            CHECK(bestGears(done) && done.size() == 5 && Records::four(box) && Records::four(r.box));
            ownGears(done); CHECK(done.empty() && r.s.copy() == then);
        }
        Shops::put(r.list + 8 * 3, r.records[1]), memcpy(r.s.heap, was.data(), was.size());
    }
    CHECK(bestGears(done) || bestGears(done)); ownGears(done);
    memcpy(r.s.heap, was.data(), was.size());
    // What can't be written is left alone
    DWORD old = 0;
    VirtualProtect(r.s.heap, was.size(), PAGE_READONLY, &old);
    CHECK(!bestGears(done) && done.empty() && r.s.copy() == was);
    VirtualProtect(r.s.heap, was.size(), old, &old);
    sp::groups::open(0);
}
static int rowOfKey(uint64_t key) { for (const vt::Own& o : vt::kOwn) if (o.key == key) return o.row; for (const vt::Pick& v : vt::kVehicles) if (!v.own && !v.look && vt::kModels[v.firstModel].key == key) return v.row; return -1; }
static bool policeKey(uint64_t key) { for (const vt::Own& o : vt::kOwn) if (o.key == key) return o.police; return false; }
static uint32_t kindBits(uint64_t key) { const int r = rowOfKey(key); uint32_t of = r > 0 ? 1u << r : 0; for (const vt::AlsoOf& a : vt::kAlso) if (r > 0 && a.key == key) of |= a.kinds; return of; }
static bool isKind(uint64_t key, int row) { return kindBits(key) >> row & 1; }
static vt::Mixer mixer() {
    vt::Mixer m;
    m.country = vt::kCountry;
    for (const vt::StyleOf& s : vt::kStyles) m.styles[s.key] = s.style;
    m.rowOf = [](uint64_t key) { return std::max(0, rowOfKey(key)); }, m.police = policeKey;
    std::set<uint64_t> ours;
    for (const vt::Pick& v : vt::kVehicles) if (!v.own && !v.look && v.row != vt::Custom) m.added[v.row].push_back({vt::kModels[v.firstModel].key, vt::kWeight[v.rarity], v.areas}), ours.insert(vt::kModels[v.firstModel].key);
    for (const vt::Own& o : vt::kOwn) if (!o.police && !vt::special(o.key) && !ours.count(o.key)) for (int r = vt::Everyday; r < vt::Kinds; r++) if (isKind(o.key, r)) m.own[r].push_back(o.key);
    for (const vt::AlsoOf& a : vt::kAlso) m.also[a.key] = a.kinds;
    return m;
}
static bool oursKey(uint64_t key) { for (const vt::Pick& v : vt::kVehicles) if (!v.own && !v.look && vt::kModels[v.firstModel].key == key) return true; return false; }
static std::vector<uint64_t> someOf(int row, bool police, size_t many) {
    std::vector<uint64_t> out;
    for (const vt::Own& o : vt::kOwn) if (o.row == row && o.police == police && out.size() < many) out.push_back(o.key);
    return out;
}
static void groupTests() {
    using namespace vt;
    const auto cars = someOf(Everyday, false, 12), work = someOf(Work, false, 8), police = someOf(Everyday, true, 3), supers = someOf(Super, false, 5);
    CHECK(cars.size() == 12 && work.size() == 8 && supers.size() == 5);
    std::vector<uint64_t> two(cars.begin(), cars.begin() + 2), taxis(8, cars[0]), mixed(cars.begin(), cars.begin() + 4);
    mixed.insert(mixed.end(), work.begin(), work.begin() + 4);
    const std::vector<std::vector<uint64_t>> given = {cars, work, two, taxis, mixed, supers, police};
    Lists l(given);
    const std::vector<uint8_t> before = l.copy();
    std::vector<sp::groups::Slot> slots;
    CHECK(sp::groups::slots(slots) && slots.size() == 3 && slots[0].groups.size() == 7 && !slots[0].key && slots[1].key == 0x77 && slots[1].groups == std::vector<uint32_t>{0} && slots[2].groups.empty());
    sp::groups::Group one0;
    CHECK(sp::groups::read(0, one0) && one0.hash == 100 && one0.all.size() == 12 && one0.all[3].key == cars[3] && one0.all[3].look == 0x1234503 && !sp::groups::read(7, one0) && !sp::groups::read(0x4000, one0));
    CHECK(sp::groups::read(0, one0) && !sp::groups::write(one0, 0, false, 1, 2) && !sp::groups::write(one0, 12, false, cars[0], 2) && l.copy() == before);
    using Amounts = int[Rows];
    const auto usual = [](Amounts& a) { for (int& v : a) v = 100; };
    CHECK(planOf({100, 100, 100, 100, 100, 100, 100, 100, 100, 0, 100}, false).on == false && !planOf({0, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200}, false).on);
    static_assert(levelFrom(0) == Off && levelFrom(10) == Low && levelFrom(90) == Low && levelFrom(100) == Normal && levelFrom(110) == High && levelFrom(150) == High && levelFrom(160) == Extreme && levelFrom(200) == Extreme);
    // Whatever the settings: police cars stay, no model ever has a look that isn't its own, as long as before, and all of it back afterwards
    Random dice(5);
    const auto sound = [&] {
        for (size_t k = 0; k < given.size(); k++) for (size_t i = 0; i < given[k].size(); i++) CHECK(!l.look(k, i) || l.key(k, i) == given[k][i]);
        for (size_t i = 0; i < police.size(); i++) CHECK(l.key(6, i) == police[i]);
    };
    for (int round = 0; round < 1500; round++) {
        Mixer m = mixer();
        Amounts a;
        for (int& v : a) v = dice.next() < .35 ? 0 : dice.next() < .4 ? 100 : static_cast<int>(dice.next() * 21) * 10;
        const bool only = dice.next() < .2;
        m.hood = round % Hoods;
        double around[Rows];
        m.fitting(around);
        m.here = round % 3 ? bitOf("Leaf Links") | bitOf("Ambrosia") | bitOf("Construction sites") : bitOf("Downtown") | bitOf("Ocean Beach");
        for (int turn = 0; turn < 6; turn++) m.turn(planOf(a, only, around)), sound();
        CHECK(!m.refused && (planOf(a, only).on || l.copy() == before));
        for (size_t k = 0; k < given.size() - 1; k++) for (size_t i = 0; i < given[k].size(); i++) {
            const uint64_t key = l.key(k, i);
            CHECK(key == given[k][i] || (!special(given[k][i]) && (!special(key) || slow(key))));  // the game's special ones stay, and no monster truck is put in
            if (key == given[k][i]) continue;
            const int r = rowOfKey(key);
            // Nothing of a kind that is off is put in, nor what the mod adds when that is off
            bool on = false;
            for (int k2 = Everyday; k2 < Kinds; k2++) on |= isKind(key, k2) && k2 != Custom && a[k2] > 0;
            CHECK(r > 0 && r != Custom && (on || (oursKey(key) && a[Extra] > 0)) && (!oursKey(key) || a[Extra] > 0) && (!only || oursKey(key)));
            CHECK(round % 3 || std::find(std::begin(kBuilders), std::end(kBuilders), key) == std::end(kBuilders));  // no dump trucks put in the city
            CHECK(!slow(key) || (round % 3 && oursKey(key)));  // golf carts and tractors: the mod's, and only in their areas
        }
        if (round % 2) m.putBack(); else for (int turn = 0; turn < 4; turn++) m.turn({});
        CHECK(l.copy() == before && m.changed() == 0);
    }
    // Whatever is on, no group is left with only models that are kept off: the roads would be empty there
    for (int round = 0; round < 1500; round++) {
        Mixer m = mixer();
        Amounts a;
        for (int& v : a) v = dice.next() < .6 ? 0 : static_cast<int>(dice.next() * 21) * 10;
        if (round < 40) { for (int& v : a) v = 0; a[round % 8 + 1] = round < 16 ? 90 : 10, a[Extra] = round % 3 * 50; }  // one kind just below the usual
        a[All] = 100, a[Custom] = round % 2 * 100;
        bool any = a[Extra] > 0;
        for (int r = Everyday; r < Kinds; r++) any |= r != Custom && a[r] > 0;
        const bool only = a[Extra] > 0 && dice.next() < .2;
        bool can = !only;  // only the mod's, of kinds that are all off, are none
        const Plan plan = planOf(a, only);
        for (const bool u : plan.usable) can |= u;
        for (int turn = 0; turn < 6; turn++) m.turn(plan);
        for (size_t k = 0; any && can && k < given.size() - 1; k++) {
            int free = 0;
            for (size_t i = 0; i < given[k].size(); i++) {
                const uint64_t key = l.key(k, i), at = static_cast<uint64_t>(round) * 7000;
                for (int r = Everyday; r < Kinds; r++) if (isKind(key, r)) free += special(key) || (oursKey(key) && plan.usable[r]) || (!plan.only && !rests(a, plan.filled, r, at));
            }
            CHECK(free > 0 || !plan.filled);
            if (!plan.filled && !plan.only) for (int r = Everyday; r < Kinds; r++) CHECK(r == Custom || a[r] > 0);
        }
        m.putBack();
        CHECK(l.copy() == before);
    }
    // All of them turned down alike changes nothing, and one a little lower is filled up by the others: never thinned by the clock
    for (int amount = 10; amount < 100; amount += 10) {
        const Plan all = planOf({100, amount, amount, amount, amount, amount, 100, amount, amount, 0, 100}, false);
        const Plan one = planOf({100, amount, 100, 100, 100, 100, 100, 100, 100, 0, 100}, false);
        CHECK(all.filled && one.filled && one.gone[Everyday] > 0 && !one.fill[Custom]);
        for (int r = Everyday; r < Kinds; r++) CHECK(r == Custom || all.gone[r] == 0);
    }
    // A group no slot has any more is put back after a minute
    { Mixer n = mixer();
      Amounts a = {100, 0, 0, 0, 200, 0, 0, 0, 0, 0, 100};
      for (int turn = 0; turn < 6; turn++) n.turn(planOf(a, false));
      CHECK(n.changed() > 20);
      const auto real = sp::groups::slots;
      sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out.clear(); return true; };
      for (int turn = 0; turn < 100; turn++) n.turn(planOf(a, false));
      CHECK(n.changed() > 20);
      for (int turn = 0; turn < 40; turn++) n.turn(planOf(a, false));
      CHECK(n.changed() == 0 && l.copy() == before);
      sp::groups::slots = real; }
    // One kind alone is the only one there, whichever it is and wherever; also with a slider in the middle
    for (int row = Everyday; row < Kinds; row++) {
        if (row == Custom) continue;
        for (const int amount : {100, 150, 200}) for (const int extra : {0, 100}) {
            Mixer m = mixer();
            Amounts a = {};
            a[All] = 100, a[row] = amount, a[Extra] = extra;
            for (int turn = 0; turn < 6; turn++) m.turn(planOf(a, false));
            for (size_t k = 0; k < given.size() - 1; k++) for (size_t i = 0; i < given[k].size(); i++) CHECK(special(given[k][i]) ? l.key(k, i) == given[k][i] : isKind(l.key(k, i), row) || (extra && oursKey(l.key(k, i))));
            m.putBack();
            CHECK(l.copy() == before);
        }
    }
    // An old muscle car is a classic too: with either on it is let in, and with neither it isn't
    { const auto key = [](const char* name) { for (const Model& m2 : kModels) if (!strcmp(m2.name, name)) return m2.key; CHECK(!"known"); return uint64_t{0}; };
      const uint64_t gauntlet = key("gauntlet5");
      CHECK(!oursKey(key("blista2")) && !oursKey(key("coquette2")) && rowOfKey(key("blista2")) == Everyday);  // the game has both itself
      Mixer n = mixer();
      CHECK(kindBits(gauntlet) == (1u << Sports | 1u << Classics) && n.kinds(gauntlet) == kindBits(gauntlet) && kindBits(key("infernus2")) == (1u << Classics | 1u << Sports | 1u << Super));
      for (const int row : {static_cast<int>(Sports), static_cast<int>(Classics)}) CHECK(std::count(n.own[row].begin(), n.own[row].end(), gauntlet) == 1);
      CHECK(!std::count(n.own[Everyday].begin(), n.own[Everyday].end(), gauntlet));
      for (const AlsoOf& a2 : kAlso) CHECK(rowOfKey(a2.key) > 0 && a2.kinds && !(a2.kinds >> rowOfKey(a2.key) & 1) && !(a2.kinds >> Kinds) && !(a2.kinds & (1u << All | 1u << Custom))); }
    // Whether the game's own lists here have a model too, told from what the mod has put in
    for (int what = 0; what < 4; what++) {  // the game has it, only the mod has, nothing is on, the lists can't be read
        const auto real = sp::groups::slots;
        if (what == 3) sp::groups::slots = [](std::vector<sp::groups::Slot>&) { return false; };
        Mixer n = mixer();
        Amounts a;
        usual(a), a[Extra] = what == 2 ? 100 : 200;
        const Plan plan = what == 2 ? Plan{} : planOf(a, false);
        n.asked = given[0][3];
        for (int turn = 0; turn < 6; turn++) {
            n.turn(plan);
            if (what == 1)
                for (size_t k = 0; k < given.size() - 1; k++) for (size_t i = 0; i < given[k].size(); i++) if (l.key(k, i) != given[k][i]) n.asked = l.key(k, i);
        }
        CHECK(what != 1 || (n.changed() > 0 && oursKey(n.asked)));
        CHECK(n.theirs == (what != 1));
        n.putBack();
        CHECK(l.copy() == before);
        sp::groups::slots = real;
    }
    // What the mod adds goes by Additional alone: none of it with that off, however high its kind is, and it comes with its kind off
    for (const int extra : {0, 200}) {
        Mixer n = mixer();
        Amounts a;
        usual(a), a[Classics] = a[Super] = extra ? 0 : 200, a[Extra] = extra;
        for (int turn = 0; turn < 6; turn++) n.turn(planOf(a, false));
        int in = 0, off = 0;
        for (size_t k = 0; k < given.size() - 1; k++) for (size_t i = 0; i < given[k].size(); i++) if (l.key(k, i) != given[k][i]) in += oursKey(l.key(k, i)), off += oursKey(l.key(k, i)) && (rowOfKey(l.key(k, i)) == Classics || rowOfKey(l.key(k, i)) == Super);
        CHECK(extra ? in > 10 && off > 2 : in == 0);
        n.putBack();
        CHECK(l.copy() == before);
    }
    // From one setting to any other, stopped in the middle too
    Mixer m = mixer();
    Amounts full;
    usual(full), full[Super] = 200;
    const Plan flood = planOf(full, false);
    CHECK(flood.want[Super] > .9);
    for (int k = 0; k < 3000; k++) {
        Amounts a;
        for (int& v : a) v = dice.next() < .4 ? 100 : static_cast<int>(dice.next() * 21) * 10;
        m.turn(planOf(a, false)), sound();
    }
    m.putBack();
    CHECK(l.copy() == before && !m.refused);
    Amounts alone4 = {100, 0, 0, 0, 200, 0, 0, 0, 0, 100, 100};
    const Plan part = planOf(alone4, false);  // every entry becomes a supercar
    // The game changes an entry itself, or moves the group, or the whole of it goes: that is left as it is
    for (int turn = 0; turn < 4; turn++) m.turn(part);
    CHECK(m.changed() > 5);
    for (size_t i = 0; i < cars.size(); i++) Lists::put(l.entries[0] + i * 0x48, uint64_t{4242});
    { Mixer seen = m; seen.turn(part); CHECK(seen.refused > 5 && l.key(0, 0) == 4242); }  // it notices by itself too
    m.putBack();
    for (size_t i = 0; i < cars.size(); i++) CHECK(l.key(0, i) == 4242);
    CHECK(m.refused > 0);
    memcpy(l.heap, before.data(), before.size()), m = mixer();
    for (int turn = 0; turn < 4; turn++) m.turn(part);
    uint8_t* const moved = l.take(cars.size() * 0x48);
    memcpy(moved, before.data() + (l.entries[0] - l.heap), cars.size() * 0x48);
    uint8_t* one; memcpy(&one, l.manager + 0x90, 8), memcpy(&one, one, 8), Lists::put(one + 0x10, moved);
    const std::vector<uint8_t> asMoved(moved, moved + cars.size() * 0x48);
    m.putBack();
    CHECK(!memcmp(moved, asMoved.data(), asMoved.size()));
    // Moved again and again: what was changed in the old places isn't kept
    m = mixer();
    for (int k = 0; k < 40; k++) {
        for (int turn = 0; turn < 4; turn++) m.turn(part);
        CHECK(m.changed() > 5 && m.changed() <= 60);
        uint8_t* const next = l.take(asMoved.size());
        memcpy(next, asMoved.data(), asMoved.size()), Lists::put(one + 0x10, next);
    }
    m.putBack();
    CHECK(m.changed() == 0);
    Lists::put(l.manager + 0xB0, uint16_t{0}), m = mixer(), m.turn(part);
    CHECK(m.changed() == 0 && m.seen.slots == 0);
    sp::groups::open(0), m.turn(part);
    CHECK(m.changed() == 0);
    // Where it may not be written
    { Lists r({cars});
      DWORD old = 0;
      const auto was = r.copy();
      VirtualProtect(r.heap, 0x100000, PAGE_READONLY, &old);
      Mixer n = mixer();
      for (int turn = 0; turn < 200; turn++) n.turn(part);
      CHECK(n.changed() == 0 && n.refused >= 300 && n.refused < 340 && r.copy() == was); }
    // What sort of neighborhood a place is
    { const auto at = [](const char* name) { for (const auto& a : kAreaNames) if (!strcmp(a, name)) return true; return false; };
      CHECK(at("Vice City"));
      CHECK(hoodAt(kPlaces, kSpots, 906, 661) == HoodRich);       // Starfish Island
      CHECK(hoodAt(kPlaces, kSpots, 730, 2318) == HoodRich);      // Leaf Links
      CHECK(hoodAt(kPlaces, kSpots, 1746, 782) == HoodBeach);     // Ocean Beach
      CHECK(hoodAt(kPlaces, kSpots, -1047, 1344) == HoodPoor);    // La Perle
      CHECK(hoodAt(kPlaces, kSpots, -2578, -564) == HoodIndustry);// the airport
      CHECK(hoodAt(kPlaces, kSpots, -2614, -3248) == HoodPoor);   // Hamlet
      CHECK(hoodAt(kPlaces, kSpots, -3194, 7006) == HoodCountry); // Lummox County
      CHECK(hoodAt(kPlaces, kSpots, -2453, -5787) == HoodCoast);  // Key Lento
      CHECK(hoodAt(kPlaces, kSpots, 30000, 30000) == HoodCountry); }
    // The groups of the real game, as saved on 2026-12-23: which of them would change, and how much
    if (FILE* f = nullptr; !fopen_s(&f, "..\\TrafficVariety\\game-data\\TrafficReader.txt", "r") && f) {
        std::vector<std::vector<uint64_t>> all;
        char line[4096];
        while (fgets(line, sizeof line, f)) {
            unsigned long long key = 0;
            if (line[0] == 'G') all.emplace_back();
            else if (sscanf_s(line, "E %llx", &key) == 1 && !all.empty()) all.back().push_back(key);
        }
        fclose(f);
        std::vector<std::vector<uint64_t>> some;
        for (auto& g2 : all) if (!g2.empty() && some.size() < 250) some.push_back(g2);
        Lists real(some);
        const auto was = real.copy();
        const auto rows = [&](int only) {  // how often the game would choose each kind there: a group, then one of its models
            double sum = 0, all2 = 0;
            for (size_t k = 0; k < some.size(); k++) {
                std::set<uint64_t> models;
                for (size_t i = 0; i < some[k].size(); i++) if (!special(some[k][i])) models.insert(real.key(k, i));  // without the game's special ones: those stay
                double in = 0, known = 0;
                for (const uint64_t key : models) known += rowOfKey(key) > 0, in += only == Extra ? oursKey(key) : isKind(key, only);
                if (known > 0) sum += in / static_cast<double>(models.size()), all2 += 1;
            }
            return 100 * sum / all2;
        };
        {   // By neighborhood: of what the mod puts in, how much is of each sort
            const Mixer names = mixer();
            const auto style = [&](uint64_t key) { const auto s = names.styles.find(key); return s == names.styles.end() ? static_cast<int>(StyleAny) : s->second; };
            double expensive[Hoods] = {}, old[Hoods] = {}, trucks[Hoods] = {}, shown[Hoods] = {}, five3[Hoods] = {};
            const auto share = [&](const Amounts& a, bool only, int hood, auto&& is) {
                Mixer n = mixer();
                n.hood = hood, n.here = hood >= HoodCountry ? kCountry : 0;
                double fitting[Rows];
                n.fitting(fitting);
                for (int turn = 0; turn < 4; turn++) n.turn(planOf(a, only, fitting));
                int in = 0, all3 = 0;
                for (size_t g3 = 0; g3 < some.size(); g3++) for (size_t i = 0; i < some[g3].size(); i++) if (const uint64_t key = real.key(g3, i); key != some[g3][i]) in += is(key), all3++;
                n.putBack();
                CHECK(real.copy() == was && all3 > 100);
                return 100.0 * in / std::max(1, all3);
            };
            for (int h = HoodRich; h < Hoods; h++) {
                Amounts a;
                usual(a);
                a[Extra] = 0;
                for (int r = Everyday; r < Kinds; r++) if (r != Custom) a[r] = 130;
                expensive[h] = share(a, false, h, [&](uint64_t key) { return style(key) == StyleLuxury; });
                old[h] = share(a, false, h, [&](uint64_t key) { return style(key) == StyleOld || style(key) == StyleMuscle || style(key) == StyleOldTruck; });
                trucks[h] = share(a, false, h, [&](uint64_t key) { return style(key) == StyleTruck || style(key) == StyleOldTruck || style(key) == StyleOffroad; });
                Amounts b = {};
                b[All] = 100, b[Extra] = 100;
                shown[h] = share(b, false, h, [&](uint64_t key) { return oursKey(key) && !slow(key) && rowOfKey(key) != Bikes && !rare(key, 0); });
                five3[h] = share(b, false, h, [&](uint64_t key) { return plain(key) && key != 0x4956E53AFB9AE09Aull && key != 0x17CBD2686317A450ull; });
                printf("  %-9s expensive %2.0f%%  old %2.0f%%  pickups and off-road %2.0f%%   only the mod's: normal looking %2.0f%%, of them Woodland, Parkland and Lasso %2.0f%%\n", kHoodNames[h], expensive[h], old[h], trucks[h], shown[h], five3[h]);
                CHECK(five3[h] > 5 && five3[h] < 40);
                CHECK(shown[h] > 35);
            }
            CHECK(expensive[HoodRich] > 3 * expensive[HoodPoor] && expensive[HoodRich] > 2 * expensive[HoodCountry]);
            CHECK(old[HoodPoor] > 1.7 * old[HoodRich] && trucks[HoodCountry] > 1.5 * trucks[HoodCenter]);
            for (const bool alone2 : {false, true}) {
                Amounts e;
                usual(e), e[Extra] = 200;
                double modern = 0, old70 = 0, city = 0, country2 = 0;
                printf("  Riatas at Max%s, modern and '70:", alone2 ? ", only the mod's" : "");
                for (int h = HoodRich; h < Hoods; h++) {
                    const double nowOne = share(e, alone2, h, [&](uint64_t key) { return key == 0x1798B68C10F9C5D6ull; }), thenOne = share(e, alone2, h, [&](uint64_t key) { return key == 0xFD9FB6022CD2E727ull; });
                    printf(" %s %.1f%% %.1f%%", kHoodNames[h], nowOne, thenOne), modern += nowOne / (Hoods - HoodRich), old70 += thenOne / (Hoods - HoodRich), (h >= HoodCountry ? country2 : city) += nowOne / (h >= HoodCountry ? 2 : Hoods - HoodRich - 2);
                }
                printf("; on average %.1f%% %.1f%%\n", modern, old70);
                CHECK((alone2 ? country2 > 1.3 * old70 : modern > 2.5 * old70) && old70 > .1 && old70 < 4 && modern < 20);
                CHECK(country2 > 1.8 * city);  // "a bit lower outside Vice City proper and a lot lower in it"
            }
            for (const int bikesAt : {0, 100, 200}) {
                Amounts e = {};
                e[All] = 200, e[Extra] = 200, e[Bikes] = bikesAt;
                double partOf = 0, groups2 = 0, inTheirs = 0, theirs2 = 0;
                Mixer n = mixer();
                n.hood = HoodCenter;
                double fitting[Rows];
                n.fitting(fitting);
                for (int turn = 0; turn < 4; turn++) n.turn(planOf(e, false, fitting));
                for (size_t g3 = 0; g3 < some.size(); g3++) {
                    if (some[g3].empty()) continue;
                    double bikes2 = 0, before2 = 0;
                    for (size_t i = 0; i < some[g3].size(); i++) bikes2 += rowOfKey(real.key(g3, i)) == Bikes, before2 += rowOfKey(some[g3][i]) == Bikes;
                    bikes2 /= static_cast<double>(some[g3].size()), partOf += bikes2, groups2++;
                    if (before2 == static_cast<double>(some[g3].size())) inTheirs += bikes2, theirs2++;
                }
                n.putBack();
                partOf *= 100 / groups2, inTheirs *= 100 / std::max(1., theirs2);
                printf("  the mod's at Max, Motorcycles at %d: %.0f%% motorcycles, %.0f%% in the %.0f groups of only motorcycles\n", bikesAt, partOf, inTheirs, theirs2);
                CHECK(theirs2 >= 2 && (bikesAt ? inTheirs > 60 : partOf < 18 && inTheirs < 40));
            }
            for (const int amount3 : {150, 200}) for (const bool alone2 : {false, true}) {
                Amounts e;
                usual(e), e[Extra] = amount3;
                double each[3] = {};
                const uint64_t which[] = {0x2334AD44ED971FF4ull, 0x98616824B640027Aull, 0xA7F6AF9F0637077Cull};  // schutzen, thrax, cheetah2
                for (int k3 = 0; k3 < 3; k3++) for (int h = HoodRich; h < Hoods; h++) each[k3] += share(e, alone2, h, [&](uint64_t key) { return key == which[k3]; }) / (Hoods - HoodRich);
                printf("  Additional at %d%s: Schutzen %.2f%%, Thrax %.2f%%, '95 Cheetah %.2f%%\n", amount3, alone2 ? ", only the mod's" : "", each[0], each[1], each[2]);
                CHECK(each[0] > .3 && each[0] < 1.75 * each[1] && each[1] < 1.75 * each[0] && each[2] < .75 * each[0]);  // and since 2026-12-27 the '95 Cheetah less
            }
            // Supercars alone are mainly those the kind is about, also where none of them fits
            for (const int amount2 : {100, 200}) for (const int h : {HoodRich, HoodPoor, HoodCountry}) {
                Amounts c = {};
                c[All] = 100, c[Super] = amount2;
                const double real2 = share(c, false, h, [&](uint64_t key) { return rowOfKey(key) == Super; });
                printf("  supercars alone at %d, %s: %.0f%% of the kind itself\n", amount2, kHoodNames[h], real2);
                CHECK(real2 > 70);
            }
            Amounts top;
            usual(top), top[Super] = 160, top[Extra] = 0;  // the slider wins, wherever it is
            for (const int h : {HoodPoor, HoodCountry, HoodIndustry}) {
                const double now = share(top, false, h, [&](uint64_t key) { return isKind(key, Super); });
                CHECK(now > 65);
            }
        }
        real.open();
        for (int row = Everyday; row <= Extra; row++) {
            if (row == Custom) continue;
            const double none = rows(row);
            double last = -1;
            printf("  %-26s usual %2.0f%%", kRowNames[row], none);
            for (const int amount : {100, 130, 160, 200}) {
                Mixer n = mixer();
                Amounts a;
                usual(a), a[Extra] = 0, a[row] = amount;  // the mod's take their own part of it
                for (int turn = 0; turn < 4; turn++) n.turn(planOf(a, false));
                const double now = rows(row);
                printf("   at %d: %2.0f%%", amount, now);
                CHECK(!n.refused && now >= last - 1 && (amount < 200 || now > (row == Extra ? 40 : 75)));
                last = now;
                n.putBack();
                CHECK(real.copy() == was);
            }
            Mixer n = mixer();
            Amounts a = {};
            a[All] = 100, a[row] = 100;
            for (int turn = 0; turn < 4; turn++) n.turn(planOf(a, false));
            printf("   alone: %2.0f%%\n", rows(row));
            CHECK(rows(row) > 75);
            if (row == Extra) {  // mostly cars, no golf carts in the city, a few in the country
                const auto golf = [&] { int k = 0, all3 = 0; for (size_t g3 = 0; g3 < some.size(); g3++) for (size_t i = 0; i < some[g3].size(); i++) k += slow(real.key(g3, i)) && oursKey(real.key(g3, i)), all3++; return 100.0 * k / all3; };
                const double city = golf(), bikes = rows(Bikes);
                CHECK(bikes > 3 && bikes < 20);
                n.here = bitOf("Ambrosia");
                for (int turn = 0; turn < 4; turn++) n.turn(planOf(a, false));
                printf("  only the mod's: motorcycles %.0f%%, golf carts and tractors %.1f%% in the city, %.1f%% in the country\n", bikes, city, golf());
                CHECK(city < 1 && golf() > city && golf() < 8);
            }
            n.putBack();
        }
    } else CHECK(!"the saved list of groups");
}

static void memoryTests() {
    constexpr size_t kSize = 0xAC00000;
    auto* const game = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(game != nullptr);
    if (!game) return;
    const auto put = [](void* at, auto v) { memcpy(at, &v, sizeof v); };
    put(game, uint16_t{0x5A4D}), put(game + 0x3C, 0x80), put(game + 0x80, 0x4550u), put(game + 0x88, 0x6AF783D4u);
    put(game + 0x80 + 0x50, static_cast<uint32_t>(kSize));
    auto* const room = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));  // whose items lie on 16, as the game's
    CHECK(room != nullptr);
    if (!room) return;
    uint8_t *const items = room, *const folk = room + 0x1000, *const rows = room + 0x2000, *const folkRows = room + 0x4000;
    std::vector<uint8_t> about(0x100), pool(0x38), crowd(0x38), all(0xC30 + 4800 * 8), square(0x60), points(4 * 0x34), tasks(0x80);
    // As in the running game: a taken place has all 17 low bits, a free one the number of the next free one
    std::vector<uint32_t> states = {0x3FFFF, 0x20005, 0x5FFFF, 0x7FFFF, 0x9FFFF}, folkStates = {0x3FFFF, 0x5FFFF, 0x40003, 0x7FFFF};
    std::vector<uint16_t> map(5 * 3, 0xFFFF), folkMap(4 * 0x50, 0xFFFF);
    std::vector<uint64_t> parts(16, 0), folkParts(0x50 * 2, 0);
    put(game + 0xABBE8C8, pool.data()), put(&pool[0], items), put(&pool[8], 0x100u), put(&pool[12], 5u), put(&pool[0x28], states.data()), put(&pool[0x30], 0x1FFFFu);
    put(game + 0xABB6918, crowd.data()), put(&crowd[0], folk), put(&crowd[8], 0x100u), put(&crowd[12], 4u), put(&crowd[0x28], folkStates.data()), put(&crowd[0x30], 0x1FFFFu);
    uint8_t* const methods = game + 0x1000;
    put(methods + 8, game + 0x2000);
    const auto item = [&](uint8_t* c, uint8_t type, uint32_t id) {
        c[0x30] = type;
        put(c, methods), put(c + 0x20, about.data()), put(c + 0x70, 1.5f), put(c + 0x74, 2.5f), put(c + 0x78, 3.5f), put(c + 0x7C, int16_t{-10}), put(c + 0x7E, int16_t{4}), put(c + 0x9C, id);
    };
    for (uint32_t i = 0; i < 5; i++) item(items + i * 0x100, i == 3 ? 3 : 2, 2u << 17 | i);  // one isn't a vehicle yet
    for (uint32_t i = 0; i < 4; i++) item(folk + i * 0x100, 3, 3u << 17 | i);
    put(&about[0x60], 0x1234567890ull);
    put(items + 0x100, uint64_t{0}), put(folk + 0x200, uint64_t{0});  // the free places: never used
    uint8_t* const kind = game + 0xABBF3B0 + 2 * 0x238;
    put(kind + 0x14, 3u), put(kind + 0x77, uint8_t{1}), put(kind + 0x20, map.data()), put(kind + 0x30, parts.data());
    constexpr uint64_t kRow = 0x200;
    parts[2] = reinterpret_cast<uint64_t>(rows), parts[3] = kRow;
    map[0 * 3 + 1] = 7, map[4 * 3 + 1] = 2;  // the third has no such part
    for (const auto& [row, car] : {std::pair{7, 0}, {2, 4}}) {
        put(rows + row * kRow + 8, reinterpret_cast<uint64_t>(items + car * 0x100) | 3);
        for (int i = 0; i < 16; i++) put(rows + row * kRow + 0x84 + 4 * i, 0x1FFFFu);
    }
    uint8_t* const people = game + 0xABBEEB8;
    put(people + 0x14, 0x50u), put(people + 0x20, folkMap.data()), put(people + 0x30, folkParts.data());
    constexpr uint64_t kFolkRow = 0x700;
    folkParts[2 * 0x46] = reinterpret_cast<uint64_t>(folkRows), folkParts[2 * 0x46 + 1] = kFolkRow;
    folkParts[2 * 0x12] = reinterpret_cast<uint64_t>(folkRows), folkParts[2 * 0x12 + 1] = 0x100, folkMap[0 * 0x50 + 0x12] = 0;
    folkMap[0 * 0x50 + 0x46] = 1, folkMap[1 * 0x50 + 0x46] = 2;
    put(folkRows + kFolkRow + 0x650, tasks.data()), put(&tasks[0x10], -1);  // the second's is still empty, the fourth has none
    using namespace sp::gamemem;
    const auto before = findGame;
    static uint8_t* where;
    where = game, findGame = [] { return reinterpret_cast<uintptr_t>(where); };
    CHECK(open());
    std::vector<::sp::gamemem::Thing> list;
    const auto read = [&](bool ped) { return ped ? ::sp::gamemem::people(list) : ::sp::gamemem::cars(list); };
    const auto whole = [&](bool ped, size_t i) { return read(ped) && i < list.size() && list[i].whole; };
    CHECK(read(false) && list.size() == 4);
    if (list.size() == 4) {
        CHECK(list[0].x == 1.5f - 320 && list[0].y == 2.5f + 128 && list[0].z == 3.5f && list[0].key == 0x1234567890ull && list[0].whole && list[0].placed && list[0].slot == 0 && list[0].state == 0x3FFFF);
        CHECK(list[1].slot == 2 && !list[1].whole && list[1].placed && list[2].slot == 3 && !list[2].placed && !list[2].whole && list[3].whole);
    }
    CHECK(read(true) && list.size() == 3);
    if (list.size() == 3) CHECK(list[0].whole && list[0].slot == 0 && !list[1].whole && list[2].slot == 3 && !list[2].whole);
    // What is left in a free place: only to keep away from, as long as it looks like one
    put(items + 0x100, methods), put(folk + 0x200, methods);
    CHECK(read(false) && list.size() == 5 && list[1].slot == 1 && list[1].leaving && list[1].placed && !list[1].whole && !list[1].key && !list[0].leaving);
    CHECK(read(true) && list.size() == 4 && list[2].slot == 2 && list[2].leaving && !list[2].whole);
    put(items + 0x100 + 0x70, NAN); CHECK(read(false) && list.size() == 4);
    put(items + 0x100 + 0x70, 1.5f), put(items + 0x100 + 0x9C, 2u << 17 | 4); CHECK(read(false) && list.size() == 4);
    put(items + 0x100, uint64_t{0}), put(folk + 0x200, uint64_t{0});
    // Only the first part of the list has memory, as in the running game: that part is read, and a taken place without any is one
    // that could be anywhere
    auto* const part = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x40000, MEM_RESERVE, PAGE_READWRITE));
    CHECK(part && VirtualAlloc(part, 0x10000, MEM_COMMIT, PAGE_READWRITE));
    std::vector<uint32_t> many(700);
    for (uint32_t i = 0; i < 700; i++) many[i] = i + 1;
    memcpy(part, items, 0x500), many[0] = states[0], many[4] = states[4];
    put(rows + 7 * kRow + 8, part), put(rows + 2 * kRow + 8, part + 0x400);
    put(&pool[0], part), put(&pool[12], 700u), put(&pool[0x28], many.data());
    CHECK(read(false) && list.size() == 3 && list[0].whole && list[1].leaving && list.back().slot == 4 && list.back().whole);
    put(&pool[0], part + 0x80), memmove(part + 0x80, items, 0x500), put(rows + 7 * kRow + 8, part + 0x80), put(rows + 2 * kRow + 8, part + 0x480);
    many[254] = 0x3FFFF, memcpy(part + 0x80 + 254 * 0x100, items, 0x100);  // the last one with memory, in a list that doesn't start on a page
    CHECK(read(false) && list.size() == 4 && list.back().slot == 254 && list.back().placed);
    many[254] = 255, put(&pool[0], part), memcpy(part, items, 0x500), put(rows + 7 * kRow + 8, part), put(rows + 2 * kRow + 8, part + 0x400);
    memset(part + 0x500, 0, 0xFB00);
    many[600] = 0x3FFFF;
    CHECK(read(false) && list.size() == 4 && list.back().slot == 600 && !list.back().placed && !list.back().whole);
    put(&pool[0], items), put(&pool[12], 5u), put(&pool[0x28], states.data());
    put(rows + 7 * kRow + 8, items), put(rows + 2 * kRow + 8, items + 0x400);
    VirtualFree(part, 0, MEM_RELEASE);
    // The part a ready-made version goes on, and which one it has
    std::vector<uint16_t> looksMap(5 * 0x20, 0xFFFF);
    std::vector<uint64_t> looksParts(2 * 0x20, 0);
    std::vector<uint64_t> looksRows(0x100, 0);
    put(game + 0xABBDFD0 + 0x14, 0x20u), put(game + 0xABBDFD0 + 0x20, looksMap.data()), put(game + 0xABBDFD0 + 0x30, looksParts.data());
    looksParts[2 * 0x1E] = reinterpret_cast<uint64_t>(looksRows.data()), looksParts[2 * 0x1E + 1] = 0x300;
    CHECK(read(false) && !list[0].dressable);
    looksMap[0x1E] = 1, put(reinterpret_cast<uint8_t*>(looksRows.data()) + 0x300 + 0x2E4, 0xC632596Du);
    CHECK(read(false) && list[0].dressable && list[0].version == 0xC632596D && !list[1].dressable);
    // Whether the traffic leaves a model out
    std::vector<uint64_t> modelKeys = {111, 7ull + 3 * 13}, modelList(4, 0);
    std::vector<uint32_t> modelIds = {1, 0xC00002};  // with marks of its own above the number
    std::vector<uint8_t> carModel(0x300);
    put(game + 0x76D5CD4, 13u), put(game + 0x76D5CD8 + 0x58 * 7 + 4, 2u), put(game + 0x76D5CD8 + 0x58 * 7 + 8, modelKeys.data()), put(game + 0x76D5CD8 + 0x58 * 7 + 0x18, modelIds.data());
    put(game + 0x76D5C98, modelList.data()), put(game + 0x76D5CA0, 8u), modelList[2] = reinterpret_cast<uint64_t>(carModel.data()), carModel[0x99] = 0x0E;
    put(&carModel[0x60], 7ull + 3 * 13);
    const auto out = keptOut;
    CHECK(out(7ull + 3 * 13) == 0 && out(7ull + 13) == -1 && out(5) == -1 && out(0) == -1);
    carModel[0x28C] = 2; CHECK(out(7ull + 3 * 13) == 0);
    carModel[0x28C] = 3; CHECK(out(7ull + 3 * 13) == 1);
    carModel[0x99] = 5; CHECK(out(7ull + 3 * 13) == 0);
    carModel[0x148] = 1; CHECK(out(7ull + 3 * 13) == 1);
    // The parts and the tags of a vehicle, and one tag taken off
    { uint8_t* const row = reinterpret_cast<uint8_t*>(looksRows.data()) + 0x300;
      std::vector<uint64_t> own(3 * 8, 0), pointers(3), tagRows(0x100, 0);
      for (int i = 0; i < 3; i++) pointers[i] = reinterpret_cast<uint64_t>(&own[i * 8]), put(reinterpret_cast<uint8_t*>(&own[i * 8]) + 0x20, 0x100u + i);
      std::vector<uint32_t> got;
      CHECK(read(false) && list[0].id == (2u << 17) && !partsOf(list[0], got));
      put(row + 0x304, 3u), put(row + 0x308, pointers.data());
      CHECK(partsOf(list[0], got) && got == (std::vector<uint32_t>{0x100, 0x101, 0x102}) && !partsOf(list[1], got));
      put(row + 0x304, 257u); CHECK(!partsOf(list[0], got) && got.empty());
      put(row + 0x304, 3u), pointers[1] = 0; CHECK(!partsOf(list[0], got) && got.empty());
      uint32_t tags[kTags];
      CHECK(!tagsAt(list[0], tags));
      looksParts[2 * 0xD] = reinterpret_cast<uint64_t>(tagRows.data()), looksParts[2 * 0xD + 1] = 0x700, looksMap[0xD] = 0;
      uint8_t* const words = reinterpret_cast<uint8_t*>(tagRows.data()) + 0x680;
      const uint32_t has[kTags] = {0x00801000, 0, 0x40020000, 0x00008001, 0};
      memcpy(words, has, sizeof has);
      CHECK(read(false));
      const uintptr_t at = tagsAt(list[0], tags);
      CHECK(at == reinterpret_cast<uintptr_t>(words) && !memcmp(tags, has, sizeof has));
      sp::gamemem::Thing other = list[0];
      other.id++; CHECK(!tagsAt(other, tags) && !partsOf(other, got));
      other = list[0], other.state ^= 0x20000; CHECK(!tagsAt(other, tags));
      CHECK(!sp::groups::untag(at + 12, 0x8001, 0x8000));  // not open yet
      sp::groups::open(reinterpret_cast<uintptr_t>(game));
      CHECK(!sp::groups::untag(at + 12, 0x8000, 0x8000) && !sp::groups::untag(at + 12, 0x8001, 0x10) && !sp::groups::untag(at + 13, 0x8001, 0x8000) && !sp::groups::untag(0, 0, 1) && !memcmp(words, has, sizeof has));
      CHECK(sp::groups::untag(at + 12, 0x8001, 0x8000) && tagsAt(list[0], tags) && tags[3] == 1 && tags[0] == has[0] && tags[2] == has[2] && !tags[4]);
      auto* const fixed2 = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
      DWORD old = 0;
      put(fixed2, 0x8000u), VirtualProtect(fixed2, 0x1000, PAGE_READONLY, &old);
      CHECK(!sp::groups::untag(reinterpret_cast<uintptr_t>(fixed2), 0x8000, 0x8000));
      VirtualFree(fixed2, 0, MEM_RELEASE);
      CHECK(!sp::groups::untag(reinterpret_cast<uintptr_t>(fixed2), 0x8000, 0x8000));
      sp::groups::open(0);
      CHECK(modelAt(7ull + 3 * 13) == reinterpret_cast<uintptr_t>(carModel.data()) && !modelAt(5) && !modelAt(111));
      put(&carModel[0x60], 1ull); CHECK(!modelAt(7ull + 3 * 13) && out(7ull + 3 * 13) == -1); put(&carModel[0x60], 7ull + 3 * 13);
      looksMap[0xD] = 0xFFFF; }
    // The handle of a vehicle: in the second of its extras, which says what it is with a function of its own
    { CHECK(read(false) && list[0].whole);
      uint64_t half[2] = {};
      const auto of = handleOf;
      uint8_t* const code = game + 0x7445000;
      uint64_t other[2] = {reinterpret_cast<uint64_t>(game + 0x3000), 1}, extra[3] = {reinterpret_cast<uint64_t>(game + 0x3010), 0xAAAABBBBCCCCDDDDull, 0x22226B2F16158215ull};
      uint64_t second[2] = {reinterpret_cast<uint64_t>(extra), 0}, first[2] = {reinterpret_cast<uint64_t>(other), reinterpret_cast<uint64_t>(second)};
      const auto says = [&](uint8_t* at, uint32_t number) { at[0] = 0x8B, at[1] = 0x05, put(at + 2, static_cast<int32_t>(game + number - (at + 6))), at[6] = 0xC3; };
      put(code + 0xE14, 15u), says(game + 0x3100, 0x7445E20), says(game + 0x3120, 0x7445E14), put(game + 0x3008, game + 0x3100), put(game + 0x3018, game + 0x3120);
      uint64_t was[3]; memcpy(was, items + 0x10, 24);
      CHECK(!of(list[0], half));  // none hang on it
      put(items + 0x10, first), put(items + 0x18, 1u << 15);
      CHECK(of(list[0], half) && half[0] == extra[1] && half[1] == extra[2]);
      put(items + 0x18, 0u); CHECK(!of(list[0], half));
      put(items + 0x18, 1u << 15), extra[1] = 0; CHECK(!of(list[0], half));  // the game hasn't given it one yet
      extra[1] = 9, second[1] = reinterpret_cast<uint64_t>(first), extra[0] = other[0]; CHECK(!of(list[0], half));  // a ring without it: it ends
      extra[0] = 12345; CHECK(!of(list[0], half));
      extra[0] = reinterpret_cast<uint64_t>(game + 0x3010), second[1] = 0;
      ::sp::gamemem::Thing changed = list[0];
      changed.state += 0x20000; CHECK(!of(changed, half));
      changed = list[0], changed.whole = false; CHECK(!of(changed, half));
      changed = list[0], changed.slot = 1; CHECK(!of(changed, half));
      CHECK(of(list[0], half));
      memcpy(items + 0x10, was, 24); }
    modelList[2] = 0; CHECK(out(7ull + 3 * 13) == -1);
    // Rows that exist but are empty, or another's; tables of functions outside the game; no place yet
    uint8_t* const row = rows + 7 * kRow;
    put(row + 8, uint64_t{0}); CHECK(!whole(false, 0));
    put(row + 8, items + 0x100); CHECK(!whole(false, 0));
    put(row + 8, items); CHECK(whole(false, 0));
    put(items, uint64_t{0}); CHECK(!whole(false, 0));
    put(items, room); CHECK(!whole(false, 0));
    put(items, methods), put(methods + 8, uint64_t{0}); CHECK(!whole(false, 0) && !whole(true, 0));
    put(methods + 8, game + 0x2000); CHECK(whole(false, 0) && whole(true, 0));
    put(items + 0x70, NAN); CHECK(read(false) && !list[0].placed && !list[0].whole);
    put(items + 0x70, 1.5f);
    put(items + 0x20, uint64_t{0}); CHECK(read(false) && list[0].placed && !list[0].key && !list[0].whole);
    put(items + 0x20, about.data());
    // Who sits in it: whole, half made, gone by now, and out of the list
    put(row + 0x84 + 4 * 15, 0x20000u); CHECK(whole(false, 0));
    folkMap[0x12] = 0xFFFF; CHECK(!whole(false, 0) && whole(true, 0));  // the part only those sitting in one need
    folkMap[0x12] = 0; CHECK(whole(false, 0));
    put(row + 0x84 + 4 * 15, 0x40001u); CHECK(!whole(false, 0));
    put(row + 0x84 + 4 * 15, 0x20001u); CHECK(whole(false, 0));
    put(row + 0x84 + 4 * 15, 0x40002u); CHECK(whole(false, 0));
    put(row + 0x84 + 4 * 15, 0x29999u); CHECK(!whole(false, 0));
    put(row + 0x84 + 4 * 15, 0x1FFFFu);
    put(&tasks[0x10], 3); CHECK(whole(true, 0));
    put(&tasks[0x10], 0x7FFFFFFF); CHECK(!whole(true, 0));
    std::vector<uint8_t> marks(4, 0);
    put(game + 0x7C331C8, marks.data()), marks[0] = 1; CHECK(!whole(true, 0));
    marks[0] = 2; CHECK(whole(true, 0) && !whole(true, 1));  // left out by the game before it looks
    CHECK(list[0].skipped && !list[1].skipped);
    put(game + 0x7C331C8, uint64_t{0});
    put(game + 0x7C331D8, marks.data()), marks[0] = 4; CHECK(read(true) && !list[0].skipped);
    marks[0] = 5; CHECK(read(true) && list[0].skipped);
    put(game + 0x7C331D8, uint64_t{0});
    put(&tasks[0x10], -1);
    put(&crowd[8], 0x80u); CHECK(!read(true) && !read(false));  // laid out otherwise: not known
    put(&crowd[8], 0x100u), put(&pool[0x30], 5u); CHECK(!read(false) && read(true));
    VirtualFree(room, 0, MEM_RELEASE), put(game + 0xABBE8C8, uint64_t{0}), put(game + 0xABB6918, uint64_t{0});
    // The square of 300, -100 is column 30, row 39
    put(game + 0xA9E88C0, all.data()), put(&all[0xC30 + 8 * (39 * 60 + 30)], square.data()), put(&square[0], points.data()), put(&square[8], uint16_t{4});
    for (int i = 0; i < 4; i++) put(&points[i * 0x34], 300.f), put(&points[i * 0x34 + 4], -100.f - i), put(&points[i * 0x34 + 8], 9.f), points[i * 0x34 + 0x2C] = 2;
    put(&points[0x34 + 0x0C], 8u), points[2 * 0x34 + 0x2C] = 3;  // water; a crossing
    std::vector<RoadPoint> found;
    CHECK(roads(100, 0, 110, 260, found) && found.size() == 2 && found[0].x == 300 && found[1].y == -103);
    CHECK(roads(100, 0, 230, 260, found) && found.empty());
    CHECK(roads(-90000, 90000, 110, 260, found) && found.empty());
    close();
    CHECK(!read(false) && !read(true) && !roads(100, 0, 110, 260, found));
    findGame = before;
    VirtualFree(game, 0, MEM_RELEASE);
}

// WHICH: 0 to 3, each a part of it, to go at the same time: rich or poor areas and the busy roads with one of them, sticky or not
static void steerTests(int which) {
    using namespace vt;
    using Amounts = int[Rows];
    const auto usual = [](Amounts& a) { for (int& v : a) v = 100; };
    FILE* f = nullptr;
    if (fopen_s(&f, "..\\TrafficVariety\\game-data\\TrafficReader.txt", "r") || !f) return void(printf("  the game's groups aren't here: the roads aren't tried\n"));
    std::vector<std::vector<uint64_t>> all;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        unsigned long long key = 0;
        if (line[0] == 'G') all.emplace_back();
        else if (sscanf_s(line, "E %llx", &key) == 1 && !all.empty()) all.back().push_back(key);
    }
    fclose(f);
    std::erase_if(all, [](const auto& g2) { return g2.empty(); });
        // The game's side of it. An area has 13 lists of groups; each car comes from one of them, of a group by chance and a model of it that isn't kept off.
        // STICKY: rather one that is loaded, as the game may do: then the lists alone say less. A car stays for a minute or two.
        {
            Lists wide(all.size() > 900 ? std::vector<std::vector<uint64_t>>(all.begin(), all.begin() + 900) : all);
            static std::vector<sp::groups::Slot> held;
            const auto realSlots = sp::groups::slots;
            sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out = held; return true; };
            constexpr uint64_t kFive[] = {0x78BDE0055076A5DEull, 0xB0BE6E84D970FC62ull, 0xEBFC100021CE01E2ull, 0x4956E53AFB9AE09Aull, 0x17CBD2686317A450ull};  // woodland, parkland, lasso, sentinelclassic2, taco
            const auto five = [&](const auto& now3) {
                printf("    three or more of one of the five: at a light %.1f%%, within 300 m %.0f%%; woodland, parkland, lasso, '85 Sentinel, taco:", now3.fiveAt, now3.fiveAround);
                for (const uint64_t k : kFive) { const auto e = now3.each.find(k); printf(" %.1f%%", e == now3.each.end() ? 0 : 100 * e->second / std::max(1., now3.driven)); }
                printf("\n");
            };
            struct Result { double fewest = 1e9, cheetahLate = 0, fiveAt = 0, fiveAround = 0, sirius = 0, sirius3 = 0, trio = 0, ours = 0, early = 0, kinds = 0, most = 0, mostAt = 0, patriots = 0, patriotSeen = 0, comet = 0, cheetah = 0, sentinel = 0, driven = 0, ms = 0, resting = 0, mostResting = 0, begun = 0, close = 0, chose = 0, bikes = 0, none = 0, noneOf = 0; std::map<uint64_t, double> each; };
            const auto play = [&](const Amounts& a, bool steer, bool sticky, bool patriots2, int hood2, int kDriven = 45, int kParked = 60, int kRounds = 4, bool only = false) {
                Result out;
                int samples = 0;
                for (int round = 0; round < kRounds; round++) {
                    Random chance2(77 + round * 1000003ull), stop(5 + round);
                    for (int i = 0; i < 50; i++) chance2.next();
                    const Mixer names2 = mixer();
                    held.clear();
                    while (held.size() < 13) {
                        sp::groups::Slot list{held.size() < 6 ? 2u : sp::groups::kOfTheArea, 0, {}, static_cast<uint32_t>(held.size())};
                        while (list.groups.size() < 1 + held.size() % 4) {
                            const uint32_t g2 = static_cast<uint32_t>(chance2.next() * 900);
                            int known = 0;
                            sp::groups::Group one2;
                            if (!sp::groups::read(g2, one2)) continue;
                            for (const auto& e : one2.all) known += rowOfKey(e.key) > 0 && !policeKey(e.key) && !special(e.key) && rowOfKey(e.key) != Bikes;
                            if (known == static_cast<int>(one2.all.size()) && !(known == 1 && names2.counts(one2.all[0].key))) list.groups.push_back(g2);
                        }
                        held.push_back(list);
                    }
                    struct Seen2 { uint64_t key, until; bool driven; };
                    std::vector<Seen2> cars2;
                    std::vector<uint64_t> loaded;
                    Mixer n = mixer();
                    Streets streets;
                    n.hood = hood2;
                    double fitting[Rows];
                    n.fitting(fitting);
                    uint64_t patriotLast = 0;
                    for (uint64_t now = 500; now <= 900000; now += 500) {
                        n.clock = 5000 * round + static_cast<uint32_t>(now / 1000);
                        const auto began = std::chrono::steady_clock::now();
                        Plan plan = planOf(a, only, fitting, patriots2);
                        plan.boost = steer ? streets.boost : 0;
                        if (steer) streets.tell(n);
                        n.turn(plan);
                        out.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() / 1800 / kRounds;
                        std::erase_if(cars2, [&](const Seen2& c) { return now >= c.until; });
                        if (now % 1000 == 0) {
                            std::vector<Streets::Car> seen2;
                            for (const Seen2& c : cars2) seen2.push_back({c.key, c.driven});
                            streets.look(now, seen2, n, plan);
                        }
                        for (int k2 = 0; k2 < kDriven / 7; k2++) {
                            const bool driven = std::count_if(cars2.begin(), cars2.end(), [](const Seen2& c) { return c.driven; }) < kDriven;
                            if (!driven && static_cast<int>(cars2.size()) >= kDriven + kParked) break;
                            sp::groups::Group one2;
                            const auto& list = held[static_cast<size_t>(chance2.next() * 13)].groups;
                            std::vector<uint64_t> may2;
                            const size_t first = static_cast<size_t>(chance2.next() * static_cast<double>(list.size()));
                            for (size_t g2 = 0; g2 < list.size() && may2.empty(); g2++) {  // of another group, if one has none
                                if (!sp::groups::read(list[(first + g2) % list.size()], one2)) continue;
                                for (const auto& e : one2.all) if (!(steer && streets.rests(e.key, now)) && !(only && !n.counts(e.key))) may2.push_back(e.key);  // ONLY: the plugin keeps the game's own off
                                out.noneOf += !g2 && may2.empty();
                            }
                            out.chose++, out.none += may2.empty();
                            if (may2.empty()) continue;
                            uint64_t key = may2[static_cast<size_t>(chance2.next() * static_cast<double>(may2.size()))];
                            if (sticky && chance2.next() < .6) for (const uint64_t k3 : may2) if (std::count(loaded.begin(), loaded.end(), k3)) { key = k3; break; }
                            if (!std::count(loaded.begin(), loaded.end(), key)) loaded.push_back(key);
                            if (loaded.size() > 30) loaded.erase(loaded.begin());
                            out.bikes += rowOfKey(key) == Bikes;
                            cars2.push_back({key, now + 40000 + static_cast<uint64_t>(chance2.next() * 80000), driven});
                            if (key == Mixer::kThePatriot) { if (patriotLast && now > 120000) out.close += now - patriotLast < 60000; patriotLast = now, out.patriotSeen += 1. / kRounds; }
                            out.comet += (key == 0xD13C87879EDBAE35ull ? 1. : 0.) / kRounds, out.cheetah += (key == kCheetah ? 1. : 0.) / kRounds, out.cheetahLate += (key == kCheetah && now > 60000 ? 1. : 0.) / kRounds;
                        }
                        if ((now != 120000 && now < 240000) || now % 5000) continue;
                        std::map<uint64_t, int> many;
                        double mine2 = 0, all2 = 0;
                        for (const Seen2& c : cars2) if (c.driven) many[c.key]++, all2++, mine2 += n.counts(c.key), out.patriots += now >= 240000 && c.key == Mixer::kThePatriot, out.sentinel += now >= 240000 && c.key == 0x4956E53AFB9AE09Aull;
                        if (now == 120000) { out.early += 100 * mine2 / std::max(1., all2) / kRounds; continue; }
                        samples++, out.fewest = std::min(out.fewest, all2), out.ours += 100 * mine2 / std::max(1., all2), out.driven += all2, out.kinds += static_cast<double>(many.size()), out.resting += streets.resting(now), out.mostResting = std::max(out.mostResting, static_cast<double>(streets.resting(now)));
                        int top2 = 0;
                        for (const auto& [key, m2] : many) { top2 = std::max(top2, m2); out.each[key] += m2; }
                        // Twelve of them at a light: how often three or more are the same, and three the Sirius
                        std::vector<uint64_t> around;
                        for (const Seen2& c : cars2) if (c.driven) around.push_back(c.key);
                        for (int light = 0; light < 40 && !around.empty(); light++) {
                            std::map<uint64_t, int> here2;
                            int same = 0;
                            for (int q = 0; q < 12; q++) same = std::max(same, ++here2[around[static_cast<size_t>(stop.next() * static_cast<double>(around.size()))]]);
                            out.fiveAt += std::any_of(std::begin(kFive), std::end(kFive), [&](uint64_t k) { return here2[k] >= 3; }) ? 2.5 : 0;
                            out.trio += same >= 3 ? 2.5 : 0, out.sirius3 += here2[kSirius] >= 3 ? 2.5 : 0;
                        }
                        for (const uint64_t k : kFive) out.fiveAround += many.count(k) && many[k] >= 3 ? 20 : 0;  // each of the five: how often three or more are within 300 m
                        out.sirius += many.count(kSirius) ? many[kSirius] : 0;
                        out.most += top2, out.mostAt = std::max(out.mostAt, static_cast<double>(top2));
                    }
                    n.putBack(), out.begun += streets.begun / 15. / kRounds;
                }
                out.patriots *= 100 / std::max(1., out.driven), out.sentinel *= 100 / std::max(1., out.driven);
                for (auto& e : out.each) e.second /= samples;
                for (double* v : {&out.ours, &out.driven, &out.kinds, &out.most, &out.resting, &out.sirius, &out.sirius3, &out.trio, &out.fiveAt, &out.fiveAround}) *v /= samples;
                return out;
            };
            struct Case { const char* name; int vanilla, others, extra; bool patriots; double least, most; };
            {
                Amounts a;
                usual(a);
                const Result now3 = play(a, true, which % 2 == 1, false, which < 2 ? HoodRich : HoodPoor, 45, 60, 4, true);
                printf("  only the mod's: %.0f driven, %.0f at the fewest; nothing left in %.1f%% of the lists; motorcycles %.0f%%\n", now3.driven, now3.fewest, 100 * now3.none / now3.chose, 100 * now3.bikes / now3.chose);
                CHECK(now3.fewest > 38 && now3.none < .2 * now3.chose);
            }
            // Few motorcycles, whether the slider is at Normal or Off
            for (const int level : {0, 110}) {
                Amounts a;
                usual(a), a[Bikes] = level;
                const Result now3 = play(a, true, which % 2 == 1, false, which < 2 ? HoodRich : HoodPoor);
                printf("  Motorcycles at %d: %.1f%%, the mod's %.0f%%\n", level, 100 * now3.bikes / now3.chose, now3.ours);
                CHECK(now3.bikes < (level ? .15 : .05) * now3.chose && now3.ours >= 20);
            }
            for (const Case& c : {Case{"all Normal", 100, 100, 100, false, 20, 33}, {"Additional at 110", 100, 100, 110, false, 20, 38}, {"Additional at Max", 100, 100, 200, false, 47, 60}, {"and Vanilla vehicles at Max", 200, 100, 200, false, 35, 47},
                                  {"Additional at Max, others at 50", 50, 50, 200, false, 62, 76}, {"Additional Off", 100, 100, 0, false, 0, 6}, {"Additional Off, Vanilla at Max", 200, 100, 0, false, 0, 6}, {"Nothin' but Patriots", 100, 100, 100, true, 95, 100}})
                for (const bool sticky : {which % 2 == 1}) for (const int hood2 : {static_cast<int>(which < 2 ? HoodRich : HoodPoor)}) {
                    Amounts a;
                    usual(a);
                    for (int r = Everyday; r < Kinds; r++) a[r] = r == Everyday ? c.vanilla : r == Custom ? 100 : c.others;
                    a[Extra] = c.extra;
                    const Result before3 = play(a, false, sticky, c.patriots, hood2), now3 = play(a, true, sticky, c.patriots, hood2);
                    printf("  %-32s %-5s%s: ours %.0f%% (after 2 min %.0f%%; without looking %.0f%%) of %.0f driven, %.0f different (%.0f), most of one %.1f, at worst %.0f (%.1f, %.0f); in 15 min %.1f Patriots, %.0f soon after another, %.1f '88 Comets, %.1f '95 Cheetahs; '85 Sentinel %.1f%%; %.0f resting, %.0f at most, %.1f new a minute; nothing left in %.1f%% of the lists, %.0f%% of the groups; %.2f ms\n",
                           c.name, kHoodNames[hood2], sticky ? ", sticky" : "", now3.ours, now3.early, before3.ours, now3.driven, now3.kinds, before3.kinds, now3.most, now3.mostAt, before3.most, before3.mostAt, now3.patriotSeen, now3.close, now3.comet, now3.cheetah, now3.sentinel, now3.resting, now3.mostResting, now3.begun, 100 * now3.none / now3.chose, 100 * now3.noneOf / now3.chose, now3.ms);
                    {   // which are the most, of all driven
                        std::vector<std::pair<double, uint64_t>> order;
                        for (const auto& [key, m2] : now3.each) order.push_back({100 * m2 / std::max(1., now3.driven), key});
                        std::sort(order.rbegin(), order.rend());
                        printf("    ");
                        for (size_t i = 0; i < order.size() && i < 14; i++) for (const vt::Model& m : kModels) if (m.key == order[i].second) { printf(" %s %.1f", m.name, order[i].first); break; }
                        printf("\n    at a light three or more alike %.0f%% (%.0f%%), three Sirius %.1f%%; %.1f of those around\n", now3.trio, before3.trio, now3.sirius3, now3.sirius);
                    }
                    five(now3);
                    CHECK(now3.fiveAt < (c.extra <= 100 ? 14 : c.extra <= 110 ? 10 : 26));
                    for (const uint64_t k : kFive) { const auto e = now3.each.find(k); CHECK(e == now3.each.end() || e->second < (fewer(k) ? c.extra <= 110 ? .02 : .04 : c.extra <= 110 ? .065 : .1) * now3.driven); }
                    CHECK(now3.sirius3 < 2 && now3.sirius < 2);
                    CHECK(!c.extra || c.patriots || now3.cheetah < 3);  // nor the '95 Cheetah "too much": of 15 minutes
                    CHECK(now3.none < .03 * now3.chose);
                    if (!c.patriots) printf("    motorcycles %.1f%%\n", 100 * now3.bikes / now3.chose);
                    CHECK(now3.bikes < .05 * now3.chose);
                    CHECK(now3.mostResting <= 35 && now3.begun <= 17 && (c.extra || c.patriots || c.vanilla != 100 || !now3.begun));
                    if (c.patriots) { CHECK(now3.patriots > 95); continue; }
                    CHECK(now3.ours >= c.least && now3.ours <= c.most);
                    CHECK(now3.driven > 38 && now3.kinds >= .8 * before3.kinds && now3.most < (c.least > 60 ? 13 : c.least > 40 ? 10 : 8));
                    CHECK(now3.close <= 5 && now3.patriotSeen < 6);  // of an hour: those already on their way when the first is seen
                    CHECK(which < 2 ? c.extra < 200 || now3.comet > 0 : !c.extra || now3.comet < .5);  // only where the rich are
                    CHECK(!c.extra || now3.comet < now3.patriotSeen + 1.5);
                }
            if (which >= 2) for (const Case& c : {Case{"all Normal", 100, 100, 100, false, 20, 33}, {"Additional at Max", 100, 100, 200, false, 47, 62}, {"Additional at Max, others at 50", 50, 50, 200, false, 60, 78}}) {
                Amounts a;
                usual(a);
                for (int r = Everyday; r < Kinds; r++) a[r] = r == Everyday ? c.vanilla : r == Custom ? 100 : c.others;
                a[Extra] = c.extra;
                const Result before3 = play(a, false, which % 2 == 1, false, HoodRich, 200, 200, 1), now3 = play(a, true, which % 2 == 1, false, HoodRich, 200, 200, 1);
                printf("  BUSY %-32s: ours %.0f%% (%.0f%%) of %.0f driven, %.0f different (%.0f), most of one %.1f, at worst %.0f (%.1f, %.0f); in 15 min %.1f Patriots, %.0f soon after another, %.1f '88 Comets, %.1f '95 Cheetahs; %.0f resting, %.0f at most, %.1f new a minute; nothing left in %.1f%% of the lists, %.0f%% of the groups; %.2f ms\n",
                       c.name, now3.ours, before3.ours, now3.driven, now3.kinds, before3.kinds, now3.most, now3.mostAt, before3.most, before3.mostAt, now3.patriotSeen, now3.close, now3.comet, now3.cheetah, now3.resting, now3.mostResting, now3.begun, 100 * now3.none / now3.chose, 100 * now3.noneOf / now3.chose, now3.ms);
                printf("    at a light three or more alike %.0f%% (%.0f%%), three Sirius %.1f%%; %.1f of those around; after the first minute %.0f '95 Cheetahs (%.0f)\n", now3.trio, before3.trio, now3.sirius3, now3.sirius, now3.cheetahLate, before3.cheetahLate);
                five(now3);
                CHECK(now3.fiveAt < 18);
                CHECK(now3.sirius3 < 2 && now3.cheetahLate < 5);  // the streets fill up in the first seconds, before the mod can look
                CHECK(now3.ours >= c.least && now3.ours <= c.most && now3.driven > 190);
                CHECK(now3.none < .03 * now3.chose && now3.kinds >= .8 * before3.kinds && now3.most < (c.extra > 100 ? 2.1 : 1.35) * before3.most && now3.mostResting <= 35 && now3.begun <= 17);
            }
            sp::groups::slots = realSlots;
        }
}

// With "brain", "steer0" to "steer3", "making", "lists" or "player" only that part, so that they can go at the same time ("game": the last three). All but
// the first have settings on the disk, beside the program: at the same time each needs a copy of it in a folder of its own.
int main(int argc, char** argv) {
    const char* part = argc > 1 ? argv[1] : nullptr;
    const bool brain = !part || !strcmp(part, "brain"), whole = !part || !strcmp(part, "game");
    const bool making = whole || !strcmp(part, "making"), ofLists = whole || !strcmp(part, "lists"), player = whole || !strcmp(part, "player"), game = making || ofLists || player;
    if (!brain && !game && strncmp(part, "steer", 5)) return printf("which part?\n"), 1;
    using namespace vt;
    memoryTests();
    if (brain) shopTests(), recordTests(), groupTests();
    for (int i = 0; i < 4; i++) if (!part || (!strncmp(part, "steer", 5) && part[5] == '0' + i)) steerTests(i);
    testMakes(true);
    sp::gamemem::partsOf = pretendParts, sp::gamemem::tagsAt = pretendTags, sp::groups::untag = pretendUntag, sp::gamemem::keptOut = pretendKeptOut, sp::gamemem::handleOf = pretendHandle, sp::gamemem::cars = pretendCars, sp::gamemem::people = pretendPeople, sp::gamemem::roads = pretendRoads;
    overlay::allowed = [] { return false; };
    if (game) {
    // A file with one good and one silly setting; then a change made before the mod itself has started
    CreateDirectoryW(settingsFile().substr(0, settingsFile().find_last_of(L'\\')).c_str(), nullptr);
    DeleteFileW(settingsFile().c_str());  // of a run before
    WritePrivateProfileStringW(L"traffic", L"everyday", L"0", settingsFile().c_str());  // from before the kinds: means nothing now
    WritePrivateProfileStringW(L"kinds", L"custom", L"3", settingsFile().c_str());
    WritePrivateProfileStringW(L"kinds", L"work", L"77", settingsFile().c_str());
    vice_traffic_set(Super, Low);
    CHECK(vice_traffic_level(Super) == Low && vice_traffic_level(Custom) == High && vice_traffic_level(Work) == Normal && vice_traffic_level(Everyday) == Normal && !onlyAdded());
    }
    constexpr int N = static_cast<int>(std::size(kVehicles));
    // The list
    static_assert(kOurs == 71 && N == kOurs + 136);
    int perRow[Rows] = {};
    uint64_t everywhere = 0;
    for (const vt::Pick& v : kVehicles) {
        perRow[v.row] += !v.own, everywhere |= v.areas;
        CHECK(v.row >= Everyday && v.row < Rows && v.own == (&v - kVehicles >= kOurs) && v.areas && v.models > 0 && v.rarity >= 0 && v.rarity < 4);
        CHECK(v.firstModel + v.models <= static_cast<int>(std::size(kModels)) && v.pool < static_cast<int>(std::size(kPools)));
    }
    CHECK(perRow[Bikes] == 16 && perRow[Work] == 13 && perRow[Super] == 2 && perRow[Custom] == 22 && perRow[All] == 0);
    // The game's own: each once; none of the police's is added, nor one that is in the list as it comes
    {
        std::set<uint64_t> all;
        int in[Rows] = {};
        for (const Own& o : kOwn) { CHECK(all.insert(o.key).second && o.row >= Everyday && o.row < Rows && o.row != Custom); in[o.row]++; }
        for (int row = Everyday; row < Kinds; row++) CHECK((in[row] > 5) == (row != Custom));
        for (int i = kOurs; i < N; i++) {
            CHECK(std::any_of(std::begin(kOwn), std::end(kOwn), [&](const Own& o) { return o.key == kModels[kVehicles[i].firstModel].key && o.row == kVehicles[i].row && !o.police; }));
            for (int k = 0; k < kOurs; k++) CHECK(kVehicles[k].look || kModels[k].key != kModels[kVehicles[i].firstModel].key);
        }
    }
    if (brain) {
    // What a kind's row and Extra make together
    {
        Now n;
        for (int k = Off; k < Levels; k++) {
            CHECK(added(k, Normal) == k && added(Normal, k) == k && added(k, Off) == Off && added(Off, k) == Off);
            for (int e = Off; e < Levels; e++) CHECK(added(k, e) >= Off && added(k, e) <= Extreme && (added(k, e) != Off) == (k != Off && e != Off));
        }
        CHECK(added(High, High) == Extreme && added(Extreme, Low) == Low && added(Low, Extreme) == Low);
        n.levels[Sports] = Extreme, n.levels[Extra] = Off;
        CHECK(levelFor(n, Sports) == Extreme && levelFor(n, Custom) == Off && levelFor(n, Bikes) == Off);
        n.only = true;
        CHECK(levelFor(n, Sports) == Off);
        n.only = false, n.levels[Extra] = Extreme;
        CHECK(levelFor(n, Bikes) == Extreme && levelFor(n, Custom) == Extreme);
    }
    // Every kind off: what the mod adds comes by Extra alone, of every kind, and nothing of the game's own
    {
        Now n;
        for (int r = Everyday; r < Kinds; r++) n.levels[r] = Off;
        for (int extra = Off; extra < Levels; extra++) {
            State st[N] = {};
            n.levels[Extra] = extra, n.areas = 1, n.fill = filling(n.levels);
            Random random(5);
            int rows[Rows] = {}, now = 0;
            for (n.time = 1000000; n.time < 1000000 + 600000; n.time += rollEvery(n)) {
                const double a = random.next(), b = random.next();
                const int w = choose(kVehicles, st, n, a, b);
                if (w < 0) continue;
                CHECK(!kVehicles[w].own);
                st[w].out++, now++, rows[kVehicles[w].row]++;
            }
            CHECK(extra == Off ? !now : extra == Low ? now >= 3 && now <= 6 : now >= (extra == Normal ? 15 : 35));
            if (extra == Extreme) for (int r = Everyday; r < Kinds; r++) CHECK(rows[r] > 0);
        }
        n.levels[All] = Off, n.levels[Extra] = Extreme, n.fill = filling(n.levels);
        State st[N] = {};
        CHECK(!n.fill && choose(kVehicles, st, n, 0, .5) == -1);
    }
    // Everything on Normal but the traffic itself: more of the game's own, by their shares, so mostly everyday cars
    for (const int all : {static_cast<int>(High), static_cast<int>(Extreme)}) {
        State st[N] = {};
        Now n;
        n.areas = 1, n.levels[All] = all;
        Random random(6);
        int rows[Rows] = {}, now = 0;
        for (n.time = 1000000; n.time < 1000000 + 300000; n.time += rollEvery(n)) {
            const double a = random.next(), b = random.next();
            if (const int w = choose(kVehicles, st, n, a, b); w >= 0) st[w].out++, now++, rows[kVehicles[w].row]++;
        }
        printf("  traffic density %s, the rest on Normal: %d, everyday %d, pickups %d, super %d\n", kLevelNames[all], now, rows[Everyday], rows[Pickups], rows[Super]);
        CHECK(now >= kFlood[all] && now <= kFlood[all] + kMostTogether[Normal] && rows[Everyday] > rows[Pickups] && rows[Super] <= 3);
    }
    // When the roads are filled
    {
        int l[Rows] = {Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal};
        CHECK(!filling(l) && filling(l, true));
        l[Bikes] = l[Super] = Off;
        CHECK(!filling(l));
        for (int i = Everyday; i < Kinds; i++) l[i] = i == Super ? Normal : Off;
        CHECK(filling(l));
        l[Super] = Low; CHECK(!filling(l) && !filling(l, true));
        l[Super] = Extreme, l[All] = Off; CHECK(!filling(l) && !filling(l, true));
        for (int row = Everyday; row < Kinds; row++) {
            int open = 0;
            for (uint64_t t = 0; t < 60; t++) open += !keptOff(Low, row, t * 1000);
            CHECK(open == 15 && !keptOff(Normal, row, 0) && !keptOff(Extreme, row, 0) && keptOff(Off, row, 0));
        }
    }
    // Areas
    for (size_t i = 0; i < std::size(kAreaNames); i++) {
        bool reach = false;
        for (const Place& p : kPlaces) reach |= (areasAt(kPlaces, kSpots, p.x, p.y) >> i & 1) != 0;
        for (const Spot& s : kSpots) reach |= (areasAt(kPlaces, kSpots, s.x, s.y) >> i & 1) != 0;
        CHECK(reach);
    }
    CHECK(areasAt(kPlaces, kSpots, 900000, 0) == 0);
    // Nothing for the country in the city: no place there counts as the country, but for a few at its very edge
    int edge = 0;
    for (const auto& p : kCity) edge += (areasAt(kPlaces, kSpots, p[0], p[1]) & kCountry) != 0;
    printf("  places in the city: %d, of them also the country: %d\n", static_cast<int>(std::size(kCity)), edge);
    CHECK(std::size(kCity) > 700 && edge <= 8);
    CHECK(areasAt(kPlaces, kSpots, 906, 661) & bitOf("Starfish Island"));
    // The odds: how often each area adds something, with nothing in the way
    for (size_t i = 0; i < std::size(kAreaNames); i++) {
        State st[N] = {};
        Now n;
        n.areas = 1ull << i;
        Random random(99 + i);
        int picks[4] = {};
        constexpr int kHours = 200;
        for (int k = 0; k < kHours * 720; k++) {
            n.time = 1000000ull + k * static_cast<uint64_t>(kRollEvery), n.hour = k / 180 % 24;
            for (State& s : st) if (s.out && random.next() < 0.015) s.out = 0;  // about five minutes each
            const double a = random.next(), b = random.next();
            const int w = choose(kVehicles, st, n, a, b);
            if (w < 0) continue;
            CHECK(kVehicles[w].areas & n.areas && rightTime(kVehicles[w].time, n.hour) && !st[w].out && (!st[w].left || n.time >= st[w].left + kRest[kVehicles[w].rarity]));
            st[w].out = 1, st[w].left = n.time, picks[kVehicles[w].rarity]++;
        }
        printf("  %-16s an hour: common %.1f, uncommon %.1f, rare %.1f, very rare %.2f\n", kAreaNames[i], picks[0] / double(kHours), picks[1] / double(kHours), picks[2] / double(kHours), picks[3] / double(kHours));
        CHECK(picks[0] + picks[1] + picks[2] + picks[3] > 0 || !strcmp(kAreaNames[i], "Vice City"));  // that one is for the districts without a name
    }
    {   // off means none, and on Normal never two custom cars
        State st[N] = {};
        Now n;
        n.areas = ~0ull;
        for (int& l : n.levels) l = Off;
        CHECK(choose(kVehicles, st, n, 0, .5) == -1);
        n.levels[All] = n.levels[Extra] = n.levels[Custom] = Normal;
        const int w = choose(kVehicles, st, n, 0, .5);
        CHECK(w >= 0 && kVehicles[w].row == Custom);
        if (w >= 0) st[w].out = 1;
        CHECK(choose(kVehicles, st, n, 0, .5) == -1);
        n.levels[Custom] = Off, n.levels[Bikes] = Normal;  // and at most two motorcycles
        for (int i = 0; i < 3; i++) {
            const int b = choose(kVehicles, st, n, 0, .5);
            CHECK((b >= 0) == (i < 2));
            if (b < 0) continue;
            CHECK(kVehicles[b].row == Bikes);
            st[b].out = 1;
        }
    }
    for (int row = Everyday; row < Kinds; row++)
        for (size_t area = 0; area < std::size(kAreaNames); area++)
            for (const int hour : {3, 12}) {
                double before = 0;
                for (int level = Low; level < Levels; level++) {
                    State st[N] = {};
                    Now n;
                    n.areas = 1ull << area, n.hour = hour, n.time = 1000000;
                    for (int& l : n.levels) l = Off;
                    n.levels[All] = n.levels[Extra] = Normal, n.levels[row] = level, n.fill = filling(n.levels);
                    Random random(7 + area * 50 + row);
                    double around = 0;
                    int soon = 0;
                    for (int k = 0; k < 2400; k++, n.time += rollEvery(n)) {
                        for (int i = 0; i < N; i++) if (st[i].out && random.next() < 0.01 * rollEvery(n) / 2000) st[i].out--, st[i].left = n.time;
                        const double a = random.next(), b = random.next();
                        if (const int w = choose(kVehicles, st, n, a, b); w >= 0) {
                            st[w].out++;
                            CHECK(kVehicles[w].row == row && st[w].out <= (kVehicles[w].look ? 1 : sameOf(kVehicles, st, n, row)));
                        }
                        int now = 0;
                        for (const State& s : st) now += s.out;
                        CHECK(now <= kFillOf[level]);
                        around += now / 2400.0;
                        if (k == 85) soon = now;
                    }
                    CHECK(level < Normal || around >= before * .93);  // the few custom cars are nearly all there on High already
                    if (level == Extreme) CHECK(soon >= (row == Custom ? 10 : 40) && around > (row == Custom ? 10 : 35));
                    if (level == Extreme && area == 0) printf("  %s alone on Extreme, %d h: %d after a minute, %.1f on average\n", kRowNames[row], hour, soon, around);
                    before = around;
                }
            }
    // What has just left on Normal or Off doesn't keep Extreme waiting
    for (int row = Everyday; row < Kinds; row++) {
        State st[N] = {};
        Now n;
        n.areas = 1, n.time = 5000000;
        for (int& l : n.levels) l = Off;
        for (State& s : st) s.left = n.time;
        n.levels[All] = n.levels[Extra] = n.levels[row] = Normal, n.time += 59000;
        CHECK(choose(kVehicles, st, n, 0, .5) == -1);
        n.levels[row] = Extreme, n.time += 2000;
        CHECK(choose(kVehicles, st, n, .9, .5) >= 0);
    }
    // Between towns, the nearest place that has something to see
    CHECK(kLevelPercent[Low] == 25 && kLevelPercent[Normal] == 100 && kLevelPercent[High] == 150 && kLevelPercent[Extreme] == 200);
    { constexpr Place two[] = {{0, 0, 0}, {2000, 0, 4}}; const Spot none[] = {{90000, 90000, 1, 0}}; CHECK(areasAt(two, none, 10, 0) == 4 && areasAt(two, none, -5000, 0) == 0); }

    }
    if (!game) return printf("%d checks, %d failed\n", g_checks, g_bad), g_bad != 0;
    float cityX = 0, cityY = 0;
    for (const Place& p : kPlaces) if (p.areas & bitOf("Downtown")) { cityX = p.x, cityY = p.y; break; }
    const auto rowOf = [](uint64_t key) { for (const Own& o : kOwn) if (o.key == key) return o.row; return -1; };
    int own = 0, supers = 0, polices = 0;
    for (const Own& o : kOwn) if (!special(o.key)) own++, supers += isKind(o.key, Super), polices += o.police && !isKind(o.key, Super);
    if (making) {
    // The whole mod. Three hours in the middle of the city
    fresh(), go(cityX, cityY);
    vice_traffic_reset();
    run(180);
    CHECK(g.spawned > 20 && g.most <= kMostTogether[Normal] && g.most >= 2 && g.dressed > 0 && !g.plainSpawns);
    {   // The numbers only go to the log where they are asked for; the rest always does, with a space after the name
        const auto was = g.log;
        g.log.clear(), vt::detailed = false, vt::detail("a number"), vt::say("a word");
        CHECK(!said("a number") && said("[TotalTraffic] a word"));
        vt::detailed = true, vt::detail("a number");
        CHECK(said("[TotalTraffic] a number"));
        g.log = was;
    }
    CHECK(said("started, 71 vehicles") && said("added ") && said("free roam"));
    CHECK(g.density == 0);
    printf("  3 h downtown: %d added, at most %d at once\n", g.spawned, g.most);
    for (auto& [k, t] : g.things) CHECK(!t.car || !t.kept || (t.driver && t.wander && std::hypot(t.at.x - g.me.x, t.at.y - g.me.y) < 900));
    // Taken away while cars are out: nothing works there, so the copy that starts next clears up. Not the player's, not another's
    runUntilOneIsOut();
    g.inUnload = true;
    testLeave();
    g.inUnload = false;
    CHECK(carsOut() > 0);
    { const std::set<uint64_t> before = [] { std::set<uint64_t> all; for (auto& [k, t] : g.things) all.insert(k); return all; }();
      run(0.05, true);
      for (const uint64_t k : before) CHECK(!g.things.count(k)); }
    // The same in the middle of making a car: what arrives later is found too
    fresh(), go(cityX, cityY);
    struct Gone {};
    g.during = [](const char*) { throw Gone{}; };
    g.until = ~0ull;
    try { testMain(); } catch (const Gone&) {}
    g.during = nullptr, testLeave();
    CHECK(g.due.size() == 1 && g.things.empty());
    g.step = [] { for (auto& [k, t] : g.things) if (t.car && t.driver) g.foreign.insert(k); };
    run(0.2, true);
    CHECK(g.things.empty() && g.due.empty());

    // Somebody else's car of the very model at the very place, always: never touched
    for (int whose = 0; whose < 3; whose++) {
        fresh(), go(cityX, cityY);
        static int kind;
        kind = whose;
        static bool put;
        put = false;
        g.during = [](const char* what) {  // it gets there while the mod waits
            if (put || strcmp(what, "car") || g.due.empty()) return;
            put = true;
            Thing t{true, g.due[0].key, g.due[0].pos, kind == 0 ? 2.f : 0.f, kind == 0 ? 0.f : 0.f};
            t.at.x += 1;
            if (kind == 1) t.driver = 999, g.things[999] = {false, 5, t.at};
            g.things[++g.next] = t, g.foreign.insert(g.next);
            if (kind == 2) g.lastCar = g.next;
        };
        run(90);
        CHECK(put && !g.foreign.empty() && said("left alone"));
        for (const uint64_t k : g.foreign) CHECK(g.things.count(k) && g.things[k].kept && g.things[k].parts.empty());
        for (auto& [k, t] : g.things) CHECK(!t.car || t.driver || g.foreign.count(k));  // and the one that came too late is gone
    }
    // A place with a car or somebody on it isn't used
    fresh(), go(cityX, cityY);
    for (int x = -8; x <= 8; x++) for (int y = -40; y <= 40; y++) { Vector3 at = g.me; at.x = std::round(at.x / 100) * 100 + x * 100.f, at.y = std::round(at.y / 20) * 20 + y * 10.f; g.things[++g.next] = {(x & 1) != 0, 42, at}; g.foreign.insert(g.next); }
    run(60);
    CHECK(g.spawned == 0);
    // They arrive after the game gave up: taken away
    for (int what = 0; what < 2; what++) {
        fresh(), go(cityX, cityY);
        (what ? g.latePeds : g.lateCars) = true;
        run(60);
        CHECK(g.spawned > 0);
        g.lateCars = g.latePeds = false;
        for (int i = Everyday; i < Rows; i++) vice_traffic_set(i, Off);
        run(2);
        vice_traffic_reset();
        CHECK(g.things.empty());
    }
    // The player gets in, it vanishes, or a mission begins, while its driver is being made
    for (int what = 0; what < 4; what++) {
        fresh(), go(cityX, cityY);
        static int kind;
        kind = what;
        static bool done;
        done = false;
        g.during = [](const char* now) {
            if (done || strcmp(now, "ped")) return;
            done = true;
            for (auto& [k, t] : g.things) if (t.car && !t.driver) {
                if (kind == 0) g.playerCar = k, t.driver = kMe;
                if (kind == 1) { g.things.erase(k); break; }
            }
            if (kind == 2) g.mission = true;
            if (kind == 3) g.flowRunning = false;
        };
        for (int i = 0; i < 300 && !done; i++) run(1);
        CHECK(done && (what == 3 || said("something happened before its driver")));  // a short silence of the story changes nothing
        if (what == 0) CHECK(g.things.count(g.playerCar) && !g.things[g.playerCar].kept);
        if (what >= 2) { run(2); CHECK(g.things.empty()); }
    }
    // The story isn't known, or not running yet: nothing
    for (int what = 0; what < 2; what++) {
        fresh(), go(cityX, cityY);
        (what ? g.flowRunning : g.flowKnown) = false;
        run(60);
        CHECK(g.spawned == 0 && said("isn't known"));
    }
    // Switched off while they are near: deleted. Where deleting does nothing: said, and let go of. Where only the first way does
    // nothing, the other one takes them away
    for (int stubborn = 0; stubborn < 3; stubborn++) {
        fresh(), go(cityX, cityY), g.stubborn = stubborn;
        g.step = [] { for (auto& [k, t] : g.things) if (t.car && t.wander) t.at = g.me, t.at.y += 100, t.speed = 1; };
        runUntilOneIsOut(), run(1);
        CHECK(carsOut() > 0);
        for (int i = Everyday; i < Rows; i++) vice_traffic_set(i, Off);
        run(3);
        vice_traffic_reset();
        CHECK(carsOut() == 0 && said("a car is still there after being deleted") == (stubborn == 2));
        if (stubborn < 2) for (auto& [k, t] : g.things) CHECK(!t.car);
    }
    // Far behind the player they are let go of, driver and all, and nothing is deleted
    fresh(), go(cityX, cityY);
    run(120);
    CHECK(g.spawned > 5 && g.deleted.empty());
    // Cars of the game's half made, everywhere and of any model, all the time: never asked about, and ours still come
    fresh(), go(cityX, cityY);
    g.step = [] {
        static uint64_t turn;
        for (auto i = g.things.begin(); i != g.things.end();) g.foreign.count(i->first) && g.now > i->second.wholeAt ? i = g.things.erase(i) : ++i;
        if (++turn % 5) return;
        Thing t{true, kModels[turn / 5 % std::size(kModels)].key, g.me};
        t.at.x += static_cast<float>(turn % 37) * 14 - 250, t.at.y += static_cast<float>(turn % 41) * 13 - 260, t.wholeAt = g.now + 700;
        g.things[++g.next] = t, g.foreign.insert(g.next);
    };
    run(120);
    CHECK(g.spawned > 3 && said("added "));
    // The same with people, on foot and in the cars; some haven't even got a place yet
    for (int what = 0; what < 2; what++) {
        fresh(), go(cityX, cityY);
        static int kind;
        kind = what;
        g.step = [] {
            static uint64_t turn;
            for (auto i = g.things.begin(); i != g.things.end();) g.foreign.count(i->first) && g.now > i->second.wholeAt + 300 ? i = g.things.erase(i) : ++i;
            if (++turn % (kind ? 40 : 5)) return;
            Thing t{false, 5000 + turn % 7, g.me};
            t.at.x += static_cast<float>(turn % 37) * 14 - 250, t.at.y += static_cast<float>(turn % 41) * 13 - 260, t.wholeAt = g.now + 700, t.nowhere = kind == 1;
            g.things[++g.next] = t, g.foreign.insert(g.next);
            if (kind || turn % 10) return;
            Thing c{true, kModels[turn / 5 % std::size(kModels)].key, t.at};
            c.driver = g.next, c.wholeAt = 0;
            g.things[++g.next] = c, g.foreign.insert(g.next);
        };
        run(120);
        CHECK(g.spawned > 3 && said("added ") && g.asksPeople > 0);
    }
    // Always somebody walking by, nearer to where the driver is asked for than the driver: they still sit down, and nobody is touched
    fresh(), go(cityX, cityY);
    g.step = [] {
        for (auto i = g.things.begin(); i != g.things.end();) g.foreign.count(i->first) && g.now > i->second.wholeAt + 4000 ? i = g.things.erase(i) : ++i;
        for (World::Due& d : g.due) if (!d.car && d.pos._w == 0 && d.at > g.now) { Thing t{false, 77, d.pos}; t.wholeAt = g.now, g.things[++g.next] = t, g.foreign.insert(g.next), d.pos.x += 3.5f, d.pos._w = 1; }
    };
    run(120);
    CHECK(!g.foreign.empty() && said("added ") && !said("no driver") && !said("left alone"));
    // Handles with an unfinished part: never used, and what was made is taken away once they are right
    fresh(), go(cityX, cityY), g.half = true;
    g.step = [] { if (!g.due.empty()) g.until = 0; };
    run(60), g.step = nullptr;
    run(0.3, true);
    CHECK(g.spawned > 0 && !g.things.empty() && !said("added "));
    g.half = false, run(0.1, true);
    CHECK(g.things.empty());
    // It is always busy, refuses, or the model never comes: nothing made, nothing left watching, models let go of
    for (int what = 0; what < 3; what++) {
        fresh(), go(cityX, cityY);
        if (what < 2) g.answer = what - 1;
        g.noModel = what == 2;
        run(60);
        CHECK(g.spawned == 0 && said(what == 0 ? "refused to make it" : what == 1 ? "too busy" : "model didn't load") && (what == 2 || g.badAsks > 0) && g.requested > 0);
        char left[2000] = {};
        GetEnvironmentVariableA("TOTALTRAFFICCONTROLLER_OUT", left, sizeof left);
        CHECK(!strstr(left, "W "));
        for (int i = Everyday; i < Rows; i++) vice_traffic_set(i, Off);
        run(1), vice_traffic_reset();
        CHECK(g.requested == g.released);
    }
    // Taken away just after a model was asked for: the next copy lets go of it
    fresh(), go(cityX, cityY);
    g.step = [] { if (g.requested) throw Stop{}; };
    run(200);
    CHECK(g.requested == 1 && g.released == 0);
    g.step = nullptr, testLeave();
    for (int i = Everyday; i < Rows; i++) vice_traffic_set(i, Off);
    run(0.1, true), vice_traffic_reset();
    CHECK(g.released == 1);
    // After deleting, somebody half made stands there: asked again later, and never while they are half made
    fresh(), go(cityX, cityY), g.stubborn = 2;
    g.step = [] {
        static uint64_t turn;
        for (auto i = g.things.begin(); i != g.things.end();) g.foreign.count(i->first) && g.now > i->second.wholeAt ? i = g.things.erase(i) : ++i;
        if (++turn % 300 > 200) return;
        std::vector<Thing> more;
        if (turn % 20 == 0) for (auto& [k, t] : g.things) if (!g.foreign.count(k)) more.push_back({t.car, t.key, t.at, 0, 0, 0, false, true, false, {}, g.now + 500});
        for (Thing& t : more) t.at.x += 2, g.things[++g.next] = t, g.foreign.insert(g.next);
    };
    run(120);
    CHECK(g.spawned > 0);
    // The lists are read a few times a turn, however many places are tried
    fresh(), go(cityX, cityY), g.noGround = true, g.groundAt = ~0ull;
    { static int most, last; most = last = 0;
      g.step = [] { most = std::max(most, g.looks - last), last = g.looks; };
      run(60);
      CHECK(most > 0 && most <= 4); }
    // This VISE hasn't the call for people, or none of them: nothing of its crashing ones is used
    fresh(), go(cityX, cityY), g.noVisePeds = true;
    run(60);
    CHECK(g.things.empty() && !said("added ") && !g.plainSpawns);
    fresh(), go(cityX, cityY), g.noPeople = true;
    run(30);
    CHECK(g.spawned == 0 && said("can't be read"));
    // The game's vehicles can't be read: nothing is added. Its roads can't: places are looked for as before
    fresh(), go(cityX, cityY), g.noCars = true;
    run(30);
    CHECK(g.spawned == 0);
    fresh(), go(cityX, cityY), g.noMap = true;
    run(120);
    CHECK(g.spawned > 3);
    // What is left of others in the lists: nothing is made where the game couldn't be asked for it afterwards
    fresh(), go(cityX, cityY), g.leftovers = true;
    { static bool wrong; wrong = false;
      g.step = [] { for (auto& [k, t] : g.things) if (!g.foreign.count(k) && t.car && std::fabs(std::remainder(t.at.x, 200.0f)) < 15) wrong = true; };
      run(120);
      CHECK(g.spawned > 3 && !wrong && !said("in time")); }
    // Real ViceHook, which has no call of VISE's
    fresh(), go(cityX, cityY), g.viceHook = true;
    run(120);
    CHECK(g.plainSpawns > 3 && g.creates == 0 && said("added "));
    // A note about something that is another model by now: left alone
    fresh(), go(cityX, cityY);
    g.things[++g.next] = {true, 1234, g.me}, g.foreign.insert(g.next);
    { char note[80]; snprintf(note, sizeof note, "E %llx 0 77 0\nE 5 0 77 0\nrubbish\nW 1", static_cast<unsigned long long>(g.next)); SetEnvironmentVariableA("TOTALTRAFFICCONTROLLER_OUT", note); }
    run(0.05, true);
    CHECK(g.things.size() == 1);
    // Somebody of the driver's model walks by where one was asked for and never came
    fresh(), go(cityX, cityY), g.latePeds = true;
    g.step = [] { for (World::Due& d : g.due) if (!d.car && d.pos.x < 1e6f) { Thing t{false, d.key, d.pos, 2.f, 1.4f}; g.things[++g.next] = t, g.foreign.insert(g.next); d.pos.x = 2e6f; } };
    run(60);
    CHECK(!g.foreign.empty());
    for (const uint64_t k : g.foreign) CHECK(g.things.count(k));
    }
    if (ofLists) {
    // The game's own traffic
    fresh(), go(cityX, cityY);
    run(0.1);
    for (const int level : {static_cast<int>(Extreme), static_cast<int>(High), static_cast<int>(Normal), static_cast<int>(Low), static_cast<int>(Off)}) {
        vice_traffic_set(All, level), g.density = g.onRoads = g.menuRows = 0, g.until = 0;
        static int frames;
        frames = 0;
        g.step = [] { if (++frames > 20) throw Stop{}; };
        try { testFrames(); } catch (const Stop&) {}
        CHECK((g.density > 0) == (level != Normal) && g.density == g.onRoads && g.menuRows == kShownRows + 3);
        CHECK(g.cap == std::max(1.f, kLevelPercent[level] / 100.f) && (level == Normal || g.times == kLevelPercent[level] / 100.f));
    }
    vice_traffic_reset();
    // The parked ones, by their own row; as the game has them in missions; and less of all when the game's list gets full, not at once
    { static int frames;
      const auto play = [](int count) {
          static int most;
          frames = 0, most = count, g.density = g.parked = 0, g.until = 0;
          g.step = [] { if (++frames > most) throw Stop{}; };
          try { testFrames(); } catch (const Stop&) {}
          g.step = nullptr;
      };
      fresh(), go(cityX, cityY), run(0.1);
      for (const int level : {static_cast<int>(Extreme), static_cast<int>(High), static_cast<int>(Normal), static_cast<int>(Low), static_cast<int>(Off)}) {
          vice_traffic_set(Parked, level), play(20);
          CHECK((g.parked > 0) == (level != Normal) && !g.density && g.parkedCap == std::max(1.f, kLevelPercent[level] / 100.f) && (level == Normal || g.parkedTimes == kLevelPercent[level] / 100.f));
      }
      // No other setting changes them, whatever it is on
      for (int parked = Off; parked < Levels; parked++)
          for (int row = 0; row <= Rows; row++)  // the last: only the mod's
              for (int level = Off; level < Levels; level++) {
                  if (row == Parked) continue;
                  vice_traffic_reset(), vice_traffic_set(Parked, parked);
                  row == Rows ? setOnlyAdded(level % 2 != 0) : vice_traffic_set(row, level);
                  g.parkedTimes = 1, play(4);
                  CHECK(g.parkedTimes == kLevelPercent[parked] / 100.f && g.parkedCap == std::max(1.f, kLevelPercent[parked] / 100.f) && (row != All || level >= Normal || g.times == kLevelPercent[level] / 100.f));
              }
      // In a mission no more than twice as many of either, and all of them again afterwards; fewer stay fewer
      vice_traffic_reset(), vice_traffic_set(Parked, Extreme), vice_traffic_set(All, Extreme), g.mission = true, g.now += 200, play(600);
      CHECK(g.parkedTimes == 2 && g.times == 2);
      vice_traffic_set(Parked, Low), play(4);
      CHECK(g.parkedTimes == .25f);
      vice_traffic_set(Parked, Extreme), g.mission = false, run(0.1), play(600);
      CHECK(g.parkedTimes == 2);
      // Loading, dead or in a cutscene is no mission: places set up then get the whole amount
      g.loading = true, g.now += 200, run(0.1), play(600);
      CHECK(g.parkedTimes == 2 && g.times == 2);
      g.loading = false, g.cutscene = true, run(0.1), play(600);
      CHECK(g.parkedTimes == 2 && g.times == 2);
      g.cutscene = false, run(0.1), play(600);
      CHECK(g.times == 2 && g.roadTimes == 2 && g.parkedTimes == 2);
      for (int i = 0; i < 560; i++) { Thing t{true, 42, g.me}; t.at.x += 3000 + i * 20.f; g.things[++g.next] = t, g.foreign.insert(g.next); }
      run(0.05), play(3);
      CHECK(g.times < 2 && g.times > 1.2f && g.parkedTimes == 2);
      play(600);
      CHECK(g.times > 1.1f && g.times < 1.8f && g.parkedTimes == 2);
      vice_traffic_reset(); }
    // As it is in the game now: it makes nothing, and puts supercars into the lists; back in a mission, when paused, off or taken away
    { testMakes(false);
      static Lists* lists; static bool other;
      const auto cars = someOf(Everyday, false, 12);
      Lists l({cars});
      lists = &l;
      const std::vector<uint8_t> was = l.copy();
      static sp::groups::Slot slot;
      const auto realSlots = sp::groups::slots;
      const auto realRead = sp::groups::read;
      const auto realWrite = sp::groups::write;
      static bool (*readIt)(uint32_t, sp::groups::Group&); static bool (*writeIt)(const sp::groups::Group&, uint32_t, bool, uint64_t, uint64_t);
      readIt = realRead, writeIt = realWrite;
      sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out = {slot}; return true; };
      sp::groups::read = [](uint32_t i, sp::groups::Group& out) { sp::groups::open(reinterpret_cast<uintptr_t>(lists->base)); return readIt(i, out); };
      sp::groups::write = [](const sp::groups::Group& to, uint32_t i, bool look, uint64_t before, uint64_t value) { sp::groups::open(reinterpret_cast<uintptr_t>(lists->base)); return writeIt(to, i, look, before, value); };
      slot.kind = 2, slot.groups = {0}, slot.key = cars[0];
      fresh(), go(cityX, cityY), vice_traffic_reset(), vice_traffic_set(Super, Extreme), vice_traffic_set(Extra, Off);
      other = false;
      g.step = [] { other |= !g.keptOut.empty(); };
      run(3);
      int in = 0;
      for (size_t i = 0; i < cars.size(); i++) in += isKind(l.key(0, i), Super);
      CHECK(g.spawned == 0 && in >= 11 && other && said("models put in") && said("12 models, fits:") && l.copy() != was);  // other: one was kept off, so that the game chooses again
      g.step = nullptr, slot.key = l.key(0, 0);
      for (size_t i = 0; i < cars.size(); i++) if (isKind(l.key(0, i), Super)) slot.key = l.key(0, i);
      g.mission = true, run(0.2);
      CHECK(l.copy() == was && g.keptOut.empty());
      g.mission = false, run(0.02);
      CHECK(l.copy() == was);
      run(0.2);
      CHECK(l.copy() != was);
      g.loading = true, run(0.1);
      CHECK(l.copy() == was);
      g.loading = false;
      run(0.2);
      CHECK(l.copy() != was);
      vice_traffic_set(Super, Normal), vice_traffic_set(Extra, Off), run(0.1);
      CHECK(l.copy() == was);
      vice_traffic_set(Super, High), run(0.2);
      CHECK(l.copy() != was);
      testLeave();
      CHECK(l.copy() == was && testMixed() == 0);
      // Only supercars on: the game's others are kept off, none of those in the lists is
      fresh(), go(cityX, cityY), vice_traffic_reset();
      for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Super ? Extreme : Off);
      run(1);
      for (size_t i = 0; i < cars.size(); i++) CHECK((isKind(l.key(0, i), Super) || oursKey(l.key(0, i))) && !g.keptOut.count(l.key(0, i)));
      CHECK(g.keptOut.count(cars[0]) && l.copy() != was);
      vice_traffic_reset(), testLeave();
      sp::groups::slots = realSlots, sp::groups::read = realRead, sp::groups::write = realWrite;
      testMakes(true); }
    // The Patriot's engine upgrades in the shops: whatever the settings, in missions too, looked at again every 5 s, told once, and taken back at the end
    { static int asked, right; static sp::groups::Offered answer;
      const auto realOffer = sp::groups::offerEngine;
      sp::groups::offerEngine = [](uint64_t car, const uint64_t* like, size_t likes, std::vector<sp::groups::Swap>&) { asked++, right += car == 0x4F973E5E23201EB3ull && likes == 4 && like[0] == 0x0BC314DB3E5FF14Full; return answer; };
      fresh(), asked = right = 0, answer = sp::groups::Offered::NotKnown, vice_traffic_reset(), vice_traffic_set(Extra, Off), g.mission = true;
      run(.05); CHECK(asked == 1 && right == 1 && said("in the shops: the game's list isn't known yet"));
      answer = sp::groups::Offered::There, run(.1); CHECK(asked == 2 && right == 2 && said("in the shops: there"));
      g.mission = false, run(.2); CHECK(asked == 4);
      testLeave(), run(.2); CHECK(asked == 7);
      sp::groups::offerEngine = realOffer, vice_traffic_reset(), fresh(); }
    // The same with lists in memory: "Turn everything off" and leaving both take it back
    { static Shops* shops;
      Shops s;
      shops = &s;
      Shops* const patriots = shops;
      const uint64_t patriot = 0x4F973E5E23201EB3ull, truck = 0x0BC314DB3E5FF14Full;
      s.cars.clear(), s.lists.clear(), s.car(truck, {{s.usual, s.engine}}), s.car(patriot, {{s.usual, s.unused}, {s.unused}});
      static sp::groups::Offered (*real)(uint64_t, const uint64_t*, size_t, std::vector<sp::groups::Swap>&);
      real = sp::groups::offerEngine;
      sp::groups::offerEngine = [](uint64_t car, const uint64_t* like, size_t likes, std::vector<sp::groups::Swap>& done) { sp::groups::open(reinterpret_cast<uintptr_t>(shops->base)); return real(car, like, likes, done); };
      static void (*back)(uint64_t, std::vector<sp::groups::Swap>&);
      back = sp::groups::takeBack;
      sp::groups::takeBack = [](uint64_t car, std::vector<sp::groups::Swap>& done) { sp::groups::open(reinterpret_cast<uintptr_t>(shops->base)), back(car, done); };
      const auto in = [&] { return (patriots->at(patriot, 0, 1) == s.engine) + (patriots->at(patriot, 1, 0) == s.engine); };
      const auto none = [&] { return s.at(patriot, 0, 1) == s.unused && s.at(patriot, 1, 0) == s.unused; };
      fresh(), vice_traffic_reset(); CHECK(none());
      run(.02); CHECK(in() == 2 && said("in the shops: there"));
      testLeave(); CHECK(none());
      run(.02); CHECK(in() == 2);
      testPause(), run(.1); CHECK(none());
      vice_traffic_set(Extra, 50), run(.02); CHECK(in() == 2);
      testLeave(); CHECK(none());
      sp::groups::offerEngine = real, sp::groups::takeBack = back, vice_traffic_reset(), fresh(); }
    // Kinds that are off: the game's own of them are kept out, and only those; given back for the story, and the police's when it comes
    fresh(), go(cityX, cityY), g.keptOut.clear();
    run(5);
    CHECK(g.keeps == 0);
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Super ? Normal : Off);
    for (const Own& o : kOwn) if (o.row == Work && !special(o.key)) { g.storys = g.keptOut = {o.key}; break; }  // the story keeps one out itself
    run(0.2);
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers));
    for (const uint64_t k : g.keptOut) CHECK(!isKind(k, Super) && !special(k));
    run(6);
    printf("  supercars alone on Normal: %d around, %d made\n", carsOut(), g.spawned);
    CHECK(carsOut() >= 6 && carsOut() <= kFillOf[Normal]);
    for (auto& [k, t] : g.things) CHECK(!t.car || rowOf(t.key) == Super);
    g.stars = 2, run(0.1);
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers - polices));
    CHECK(std::none_of(g.keptOut.begin(), g.keptOut.end(), [](uint64_t k) { return policeKey(k); }));
    g.stars = 0, run(0.1);
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers));
    g.keptOut = g.storys, run(0.3);  // something in the game gave them back
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers));
    g.mission = true, run(0.1);
    CHECK(g.keptOut == g.storys);
    g.mission = false, run(0.3);
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers));
    // A mission that starts while a vehicle is being made: they are back at once, not when that is done
    { static uint64_t since, took; since = took = 0;
      g.during = [](const char*) { if (!since) g.mission = true, since = g.now; };
      g.step = [] { if (since && !took && g.keptOut == g.storys) took = g.now - since; };
      run(3);
      CHECK(since && took && took <= 250);
      g.during = nullptr, g.step = nullptr, g.mission = false; run(0.3); }
    CHECK(alike(static_cast<int>(g.keptOut.size()), own - supers));
    // Taken away meanwhile: the next copy knows, and gives them back
    { const std::set<uint64_t> kept = g.keptOut, storys = g.storys; testLeave(); vice_traffic_reset(); run(0.2, true); CHECK(kept.size() > 100 && g.keptOut == storys); }
    // A game that makes none of a model that is kept off: it is let in meanwhile, and they come all the same
    for (int what = 0; what < 2; what++) {
        fresh(), go(cityX, cityY), vice_traffic_reset();
        for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Custom ? Extreme : Off);
        vice_traffic_set(Extra, Extreme), g.noKept = what + 1;
        run(20);
        CHECK(g.most >= 10 && said("next time it is let in meanwhile"));
        if (g.most < 10) { printf("  %d: %d out\n", what, carsOut()); for (size_t i = 0; i < g.log.size() && i < 25; i++) puts(g.log[i].c_str()); }
        g.noKept = 0;
    }
    vice_traffic_reset();
    // Every kind off and Additional Traffic Spawns on Extreme, as the player tried it: they come, and only the mod's
    fresh(), go(cityX, cityY), g.keptOut.clear();
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, Off);
    vice_traffic_set(Extra, Extreme);
    run(3);
    printf("  additional spawns with every kind off, on Extreme: %d around after 3 minutes\n", carsOut());
    CHECK(carsOut() >= 25 && static_cast<int>(g.keptOut.size()) == own);
    for (auto& [k, t] : g.things) CHECK(!t.car || std::any_of(kModels, kModels + kOurModels, [&t2 = t](const Model& m) { return m.key == t2.key; }));
    }
    if (player) {
    // Its cars are never taken from under the player's eyes, also when their driver can't be made
    fresh(), go(cityX, cityY), vice_traffic_reset(), g.refusePed = g.onScreen = true;
    run(30);
    CHECK(g.spawned > 0 && carsOut() > 0 && g.deleted.empty());
    g.refusePed = g.onScreen = false, run(5);
    CHECK(!g.deleted.empty());
    for (auto& [k, t] : g.things) CHECK(!t.car || t.driver);
    // Too many of the game's own of one model, with few kinds on: kept off until there are fewer
    fresh(), go(cityX, cityY), g.keptOut.clear();
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Sports ? Normal : Off);
    { uint64_t key = 0;
      for (const Own& o : kOwn) if (o.row == Sports && !key) key = o.key;
      for (int i = 0; i < 9; i++) { Thing t{true, key, g.me}; t.at.x += 40, t.at.y += 10.f * i, t.driver = 999; g.things[++g.next] = t, g.foreign.insert(g.next); }
      run(.5);
      CHECK(g.keptOut.count(key));
      for (const uint64_t k : g.foreign) g.things.erase(k);
      g.foreign.clear(), run(50);  // its rest ends by itself
      for (int i = 0; i < 4 && g.keptOut.count(key); i++) run(1);  // the lists nudge any model for up to a minute now and then
      CHECK(!g.keptOut.count(key)); }
    vice_traffic_reset();
    // Low: about a quarter of the time
    fresh(), go(cityX, cityY);
    vice_traffic_set(Everyday, Low);
    { static int in, all; static uint64_t key; in = all = 0;
      for (const Own& o : kOwn) if (o.row == Everyday && kindBits(o.key) == 1u << Everyday) key = o.key;
      g.step = [] { all++, in += !g.keptOut.count(key); };
      run(30);
      CHECK(in > all * .2 && in < all * .3); }
    // Only the mod's: all of the game's kept out, and only those of the list added
    fresh(), go(cityX, cityY), vice_traffic_reset(), setOnlyAdded(true);
    run(20);
    CHECK(static_cast<int>(g.keptOut.size()) == own && carsOut() >= 6 && carsOut() <= kFillTogether[Normal]);
    for (auto& [k, t] : g.things) CHECK(!t.car || std::any_of(kModels, kModels + kOurModels, [&t2 = t](const Model& m) { return m.key == t2.key; }));
    printf("  only the mod's, all on Normal: %d around\n", carsOut());
    CHECK(said("only the mod's"));
    saveIfDue();
    CHECK(kept(L"only_added") == 1);
    vice_traffic_reset(), run(0.2);
    CHECK(g.keptOut.size() <= 18 && !onlyAdded());  // some there are enough of
    // None of what the mod adds: only the game's own, when a kind is to have more; and the other way round
    fresh(), go(cityX, cityY), vice_traffic_set(Extra, Off);
    run(20);
    CHECK(g.spawned == 0 && g.keptOut.empty());
    vice_traffic_set(Sports, Extreme);
    run(20);
    CHECK(carsOut() >= 3);
    for (auto& [k, t] : g.things) CHECK(!t.car || rowOf(t.key) == Sports);
    { int most[2];
      for (const int extra : {static_cast<int>(Low), static_cast<int>(Extreme)}) {
          fresh(), go(cityX, cityY), vice_traffic_reset(), vice_traffic_set(Extra, extra);
          run(20), most[extra == Extreme] = g.most;
          for (auto& [k, t] : g.things) CHECK(!t.car || std::any_of(kModels, kModels + kOurModels, [&t2 = t](const Model& m) { return m.key == t2.key; }));
      }
      printf("  additional spawns: at most %d on Low, %d on Extreme\n", most[0], most[1]);
      CHECK(most[0] >= 1 && most[0] <= 6 && most[1] >= 7 && most[1] <= kMostTogether[Extreme]); }
    // With one kind alone it has to be seen too, among the many of the game's own
    for (const int kind : {static_cast<int>(Super), static_cast<int>(Sports), static_cast<int>(Bikes)}) {
        double around[Levels] = {};
        for (const int extra : {static_cast<int>(Off), static_cast<int>(Low), static_cast<int>(High), static_cast<int>(Extreme)}) {
            fresh(), go(cityX, cityY), vice_traffic_reset();
            for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == kind ? Normal : Off);
            vice_traffic_set(Extra, extra);
            static int turns, ours, all;
            turns = ours = all = 0;
            g.step = [] {
                if (++turns % 100) return;
                for (auto& [k, t] : g.things) if (t.car) all++, ours += std::any_of(kModels, kModels + kOurModels, [&t2 = t](const Model& m) { return m.key == t2.key; });
            };
            run(20);
            around[extra] = ours / (turns / 100.0);
            CHECK(all / (turns / 100.0) > 4);
        }
        printf("  %s alone: %.1f of the mod's around with Extra Off, %.1f on Low, %.1f on High, %.1f on Extreme\n", kRowNames[kind], around[Off], around[Low], around[High], around[Extreme]);
        // Some of the game's own are of the same models as the mod's custom cars: what there is with Extra Off is only those
        CHECK((around[Off] == 0 || kind == Sports) && around[High] > around[Low] && around[Extreme] - around[Off] >= 1);
    }
    // Switched off, those out of sight go
    vice_traffic_set(Extra, Off), saveIfDue();
    CHECK(kept(L"additional") == Off);
    vice_traffic_reset();
    // All traffic off: nothing is added either. A crowded place is only filled up to the most
    fresh(), go(cityX, cityY), vice_traffic_set(All, Off);
    run(20);
    CHECK(g.spawned == 0);
    vice_traffic_reset(), fresh(), go(cityX, cityY), setOnlyAdded(true);
    for (int i = 0; i < 80; i++) { Thing t{true, 42, g.me}; t.at.x += 3 + static_cast<float>(i % 9), t.at.y += static_cast<float>(i); g.things[++g.next] = t, g.foreign.insert(g.next); }
    run(20);
    CHECK(g.most <= 80 + kFillTogether[Normal]);
    vice_traffic_reset();
    // Many at once: never more than the most
    fresh(), go(cityX, cityY);
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, Extreme);
    g.step = [] { static uint64_t turn; if (++turn % 200 == 0) for (const Place& p : kPlaces) if (p.areas & (1ull << (turn / 200 % std::size(kAreaNames)))) { go(p.x, p.y); break; } for (auto& [k, t] : g.things) if (t.car && t.wander) t.at = g.me, t.at.y += 300 + static_cast<float>(k % 9) * 15, t.speed = 1; };
    run(600);
    printf("  10 h of moving around on Extreme: at most %d at once\n", g.most);
    CHECK(g.most == kMostTogether[Extreme]);
    // The same with one kind alone, which fills the roads
    fresh(), go(cityX, cityY);
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Sports ? Extreme : Off);
    g.step = [] { for (auto& [k, t] : g.things) if (t.car && t.wander) t.at = g.me, t.at.y += 300 + static_cast<float>(k % 9) * 15, t.speed = 1; };
    run(20);
    printf("  sports cars alone on Extreme: %d around after 20 min\n", carsOut());
    CHECK(g.most == kFillOf[Extreme]);
    vice_traffic_reset();

    // The player gets into one: it's theirs, whatever happens after
    fresh(), go(cityX, cityY);
    g.step = [] { if (!g.playerCar) for (auto& [k, t] : g.things) if (t.car && t.wander) { g.playerCar = k, t.driver = kMe; break; } };
    run(30);
    CHECK(g.playerCar && g.things.count(g.playerCar) && !g.things[g.playerCar].kept && g.spawned > 3);

    // The tracker comes off a civilian Patriot, and off nothing else
    const auto listsBefore = sp::groups::slots;
    // Plain, a military look, soldiers in it, a look it doesn't know, another model, in a mission, a tracker that comes back, one of the game's own here,
    // nobody in it but soldiers near, nobody in it and soldiers far off, far from the player, the player's own, on Goose Key, without a look.
    // Each with no stars, with five and with six: only with six a soldier or a look makes it the military's
    float baseX = 0, baseY = 0;
    for (const Place& p : kPlaces) if (p.areas & bitOf("Goose Key")) { baseX = p.x, baseY = p.y; break; }
    for (int stars : {0, 5, 6}) for (int what = 0; what < 14; what++) {
        fresh(), g.stars = stars, what == 12 ? go(baseX, baseY) : go(cityX, cityY), vice_traffic_reset();
        g.step = nullptr;
        if (what != 7) sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out.clear(); return true; };
        run(0.2);
        const uint64_t truck = ++g.next, man = ++g.next;
        Thing t{true, what == 4 ? 0x1234ull : 0x4F973E5E23201EB3ull, g.me};
        t.at.x += what == 10 ? 200 : what == 12 ? 5 : what == 11 ? 0 : 30, g.onScreen = true, t.version = what == 13 ? 0u : what == 1 ? 0x17F1455Eu : what == 3 ? 0x5555u : 0xA2F424DEu;
        t.parts = {0x6CFDDD3Eu, 0x3A402C7Eu, 77u};
        if (what == 8 || what == 9) {
            Thing p{false, 0x3FDCA8BFD9F800AEull, t.at};
            p.at.y += what == 8 ? 60.f : 400.f, g.things[man] = p, g.foreign.insert(man);
        } else if (what != 3) {
            t.driver = man;
            Thing p{false, what == 2 ? 0x3FDCA8BFD9F800AEull : 0x4321ull, t.at};
            g.things[man] = p, g.foreign.insert(man);
        }
        g.things[truck] = t, g.foreign.insert(truck);
        if (what == 11) g.playerCar = truck, g.things[truck].driver = kMe;
        g.mission = what == 5, g.sticky = what == 6;
        run(.12);
        const std::set<uint32_t> left = g.things.count(truck) ? g.things[truck].parts : std::set<uint32_t>{};
        const bool army = what == 12 || (stars == 6 && (what == 1 || what == 2 || what == 3 || what == 8)), off = !army && what != 4 && what != 5 && what != 6;
        std::set<uint32_t> trackers = left;
        std::erase_if(trackers, [](uint32_t p) { return p != 0x6CFDDD3Eu && p != 0x3A402C7Eu; });
        CHECK(trackers == (off ? std::set<uint32_t>{} : std::set<uint32_t>{0x6CFDDD3Eu, 0x3A402C7Eu}) && left.size() == trackers.size() + 1);
        if (left.size() != (off ? 1u : 3u)) printf("  Patriot test %d, %d stars: %d parts left, still there: %d\n", what, stars, static_cast<int>(left.size()), static_cast<int>(g.things.count(truck)));
        CHECK(what == 6 ? g.partsOff >= 8 && g.partsOff <= 14 : g.partsOff == (off ? 2 : 0));
        // And the shops' tag; nothing else of its tags changes
        const Thing& now2 = g.things[truck];
        CHECK(now2.tags[3] == (army || what == 4 || what == 5 ? 0x8000u : 0u) && now2.tags[0] == 0x00801000 && now2.tags[2] == 0x40020000 && !now2.tags[1] && !now2.tags[4]);
        CHECK(what != 0 || said("has no tracker now"));
        CHECK(what != 6 || said("keeps coming back"));
        CHECK(what != 11 || left.count(77));  // the player's own keeps its color
        CHECK(!army || (said("of the military keeps its tracker") && left.count(77)));
        if (army) {  // driven off the base it is one like any other, and so are those that came for the player once the stars are gone
            if (what == 12) go(cityX, cityY), g.things[truck].at = g.me, g.things[truck].at.x += 30;
            g.stars = 0, run(1);
            CHECK(g.partsOff == 2 && !g.things[truck].tags[3]);
        } else if (off) {  // put back by the game, tracker and tag: off again
            g.things[truck].parts.insert(0x499DEBECu), g.things[truck].tags[3] = 0x8001, run(1);
            CHECK(!g.things[truck].parts.count(0x499DEBECu) && g.things[truck].tags[3] == 1);
        }
        g.stars = 0;
        if (what == 0 && !stars) {  // a new truck in its place is looked at anew
            g.partsOff = 2;
            g.things.erase(truck);
            run(0.1);
            g.things[truck] = t;
            run(0.5);
            CHECK(g.partsOff == 4 && g.things[truck].parts.size() == 1);
            // Many close together, some not whole, and one that the player takes before it was seen to: its color stays, its tracker goes
            for (const bool handles : {true, false}) {
                fresh(), go(cityX, cityY), vice_traffic_reset(), g.onScreen = true, g.noHandles = !handles;
                std::vector<uint64_t> row;
                for (int i = 0; i < 12; i++) {
                    Thing t2 = t;
                    t2.driver = 0, t2.at = g.me, t2.at.x += 20.f + 4 * static_cast<float>(i), t2.wholeAt = i == 6 ? g.now + 1000000000 : 0;
                    row.push_back(++g.next), g.things[g.next] = t2, g.foreign.insert(g.next);
                }
                run(0.03), g.playerCar = row[2], g.things[row[2]].driver = kMe, g.things[row[2]].at = g.me;
                run(0.6);
                int without = 0;
                for (const uint64_t k : row) without += !g.things[k].parts.count(0x6CFDDD3Eu);
                printf("  12 Patriots in a row, one not whole, %s: %d without a tracker\n", handles ? "with their handles" : "asked for", without);
                CHECK(handles ? without == 11 : without >= 3);
                CHECK(g.things[row[2]].parts.count(77) && !g.things[row[2]].parts.count(0x6CFDDD3Eu));
            }
            g.noHandles = false, fresh(), go(cityX, cityY), g.onScreen = true;
        }
        sp::groups::slots = listsBefore;
    }
    // Civilian Patriots come in all colors there are, yellow most often: here black, white and yellow. Not one the player would see changing, nor a military one
    sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out.clear(); return true; };
    for (const int how : {0, 1, 2}) {  // out of sight, close in sight, a military look
        std::map<uint32_t, int> colors;
        fresh(), go(cityX, cityY), vice_traffic_reset(), g.step = nullptr, g.onScreen = how == 1;
        for (int i = 0; i < 60; i++) {  // five times the 12 there are of these three colors
            const uint64_t truck = ++g.next;
            Thing t{true, 0x4F973E5E23201EB3ull, g.me};
            t.at.x += 30, t.version = how == 2 ? 0x17F1455Eu : 0xA2F424DEu, t.parts = {0x6CFDDD3Eu, 77u};
            g.things[truck] = t, g.foreign.insert(truck);
            run(0.2);
            colors[paintIn(g.things[truck].parts)]++;
            CHECK(g.things[truck].parts.size() == 1);
            g.things.erase(truck), g.foreign.erase(truck), run(0.02);
        }
        printf("  60 Patriots, case %d: %d its own color, %d white, %d black, %d yellow\n", how, colors[77], colors[0xCD483452u], colors[0x40B51B42u], colors[kYellowPaint]);
        CHECK(how ? colors[77] == 60 : !colors[77] && colors[0xCD483452u] <= 7 && colors[0x40B51B42u] <= 7 && colors[kYellowPaint] >= 48);
        CHECK(how || (said("its color is on") && !said("did NOT stay on")));
    }
    sp::groups::slots = listsBefore, g.onScreen = false;
    // Nothin' but Patriots: all of the game's own kept off but the buses, everything in the lists a Patriot, and all of it back afterwards
    { static Lists* lists;
      const auto cars = someOf(Everyday, false, 6), vans = someOf(Work, false, 8), police = someOf(Everyday, true, 2);
      std::vector<uint64_t> buses(std::begin(kBuses), std::end(kBuses)), placed(std::begin(kPlaced), std::end(kPlaced));
      std::erase_if(placed, [](uint64_t k) { return bus(k); });
      Lists l({cars, vans, buses, placed, police});
      lists = &l;
      const std::vector<uint8_t> was = l.copy();
      static bool (*readIt)(uint32_t, sp::groups::Group&); static bool (*writeIt)(const sp::groups::Group&, uint32_t, bool, uint64_t, uint64_t);
      const auto realSlots = sp::groups::slots; const auto realRead = sp::groups::read; const auto realWrite = sp::groups::write;
      readIt = realRead, writeIt = realWrite;
      sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out = {{2, 0, {0, 2}, 0}, {sp::groups::kOfTheArea, 0, {1, 3, 4}, 0x10001}}; return true; };
      sp::groups::read = [](uint32_t i, sp::groups::Group& out) { sp::groups::open(reinterpret_cast<uintptr_t>(lists->base)); return readIt(i, out); };
      sp::groups::write = [](const sp::groups::Group& to, uint32_t i, bool look, uint64_t before, uint64_t value) { sp::groups::open(reinterpret_cast<uintptr_t>(lists->base)); return writeIt(to, i, look, before, value); };
      testMakes(false), fresh(), go(cityX, cityY), vice_traffic_reset(), vice_traffic_set(All, Off), setOnlyPatriots(true);
      run(1);
      for (const size_t k : {size_t{0}, size_t{1}, size_t{3}}) for (size_t i = 0; i < (k == 0 ? cars : k == 1 ? vans : placed).size(); i++) CHECK(l.key(k, i) == Mixer::kThePatriot);
      for (size_t i = 0; i < buses.size(); i++) CHECK(l.key(2, i) == buses[i] && !g.keptOut.count(buses[i]));
      for (size_t i = 0; i < police.size(); i++) CHECK(l.key(4, i) == police[i]);
      CHECK(static_cast<int>(g.keptOut.size()) == static_cast<int>(std::size(kOwn) - std::size(kBuses)) && !g.keptOut.count(Mixer::kThePatriot));
      g.mission = true, run(.2);
      CHECK(g.keptOut.empty() && l.copy() == was);
      g.mission = false, run(.5);
      CHECK(l.copy() != was);
      setOnlyPatriots(false), vice_traffic_reset(), vice_traffic_set(Extra, Off), run(.5);
      CHECK(g.keptOut.empty() && l.copy() == was);
      vice_traffic_reset(), testLeave();
      sp::groups::slots = realSlots, sp::groups::read = realRead, sp::groups::write = realWrite, testMakes(true); }
    // The lists of nothing but military Patriots or buses are never changed, however many of them are around: only by Nothin' but Patriots (not the buses')
    { std::vector<std::vector<uint64_t>> of = {{Mixer::kThePatriot}, {Mixer::kThePatriot, Mixer::kThePatriot}};
      for (const uint64_t b : kBuses) of.push_back({b});
      const size_t fixedOnes = of.size();
      for (int i = 0; i < 6; i++) of.push_back(someOf(Everyday, false, 4));
      Lists l(of);
      const std::vector<uint8_t> was = l.copy();
      static std::vector<uint32_t> every;
      every.clear();
      for (uint32_t i = 0; i < of.size(); i++) every.push_back(i);
      const auto realSlots = sp::groups::slots;
      sp::groups::slots = [](std::vector<sp::groups::Slot>& out) { out.clear(); for (const uint32_t i : every) out.push_back({2, 0, {i}, i}); return true; };
      for (const int extra : {0, 100, 200}) for (const int vanilla : {0, 50, 100, 200}) {
          int a[Rows];
          for (int& v : a) v = 100;
          a[Everyday] = vanilla, a[Extra] = extra;
          Mixer n = mixer();
          Streets streets;
          double fitting[Rows];
          n.fitting(fitting);
          std::vector<Streets::Car> cars;
          for (int i = 0; i < 12; i++) cars.push_back({Mixer::kThePatriot, i % 2 == 0}), cars.push_back({kBuses[0], true}), cars.push_back({of[fixedOnes][0], true});
          for (uint64_t now = 500; now <= 60000; now += 500) {
              Plan plan = planOf(a, false, fitting);
              plan.boost = streets.boost;
              streets.tell(n), n.turn(plan);
              if (now % 1000 == 0) streets.look(now, cars, n, plan);
              for (size_t g2 = 0; g2 < fixedOnes; g2++) for (size_t i = 0; i < of[g2].size(); i++) CHECK(l.key(g2, i) == of[g2][i]);
          }
          CHECK((extra == 0 && vanilla == 100) || streets.rests(Mixer::kThePatriot, 60000));
          CHECK(!streets.rests(kBuses[0], 60000));  // public transport goes on
          for (int i = 0; i < 4; i++) n.turn(Plan{});
          CHECK(l.copy() == was);
      }
      sp::groups::slots = realSlots; }
    // As many as with Nothin' but Patriots: all are seen to within some seconds, few in one turn, and looked at only now and then afterwards
    { fresh(), go(cityX, cityY), vice_traffic_reset(), g.step = nullptr, g.onScreen = true;
      std::vector<uint64_t> row;
      for (int i = 0; i < 80; i++) {
          Thing t{true, Mixer::kThePatriot, g.me};
          t.at.x += 45 + 4 * static_cast<float>(i), t.parts = {0x6CFDDD3Eu, 77u}, row.push_back(++g.next), g.things[g.next] = t, g.foreign.insert(g.next);
      }
      const auto left = [&] { return static_cast<int>(std::count_if(row.begin(), row.end(), [](uint64_t k) { return g.things[k].parts.count(0x6CFDDD3Eu) || g.things[k].tags[3]; })); };
      run(.06); const int soon = left();
      run(.34); const int later = left();
      printf("  80 Patriots: %d with a tracker after 4 s, %d after 24 s, %d taken off, %d own color\n", soon, later, g.partsOff, static_cast<int>(std::count_if(row.begin(), row.end(), [](uint64_t k) { return g.things[k].parts.count(77); })));
      CHECK(soon >= 30 && !later && g.partsOff == 80);
      for (const uint64_t k : row) g.things[k].tags[3] = 0x8000;  // all put back again and again: it never gives up, but not all the time either
      run(.2); CHECK(!left()); g.onScreen = false; }
    // The player at the door of one, and in it: noted in the log. Its parts not known from memory: asked for
    for (const bool list2 : {true, false}) {
        fresh(), go(cityX, cityY), vice_traffic_reset(), g.step = nullptr, g.noPartList = !list2;
        const uint64_t truck = ++g.next;
        Thing t{true, Mixer::kThePatriot, g.me};
        t.at.x += 3, t.version = 0xA2F424DEu, t.parts = {0x6CFDDD3Eu, 77u}, g.things[truck] = t, g.foreign.insert(truck);
        run(1.6f);
        CHECK(said("the player stands at a Patriot") && !g.things[truck].parts.count(0x6CFDDD3Eu) && !g.things[truck].tags[3]);
        g.playerCar = truck, g.things[truck].driver = kMe, run(1);
        CHECK(said("the player is in: patriot3"));
        g.playerCar = 0, g.noPartList = false;
    }
    // A window smashed at the door is noted, once
    { fresh(), go(cityX, cityY), vice_traffic_reset(), g.step = nullptr;
      const uint64_t truck = ++g.next;
      Thing t{true, Mixer::kThePatriot, g.me};
      t.at.x += 3, t.version = 0xA2F424DEu, t.parts = {77u}, g.things[truck] = t, g.foreign.insert(truck);
      run(.1);
      CHECK(said("its parts: 0000004D") && !said("is broken now"));
      g.broken = true, run(.1);
      CHECK(std::count_if(g.log.begin(), g.log.end(), [](const std::string& l) { return l.find("is broken now") != std::string::npos; }) == 1); }
    // The engine stages of the shops: only in a Patriot, by the stage, and undone
    { fresh(), go(cityX, cityY), vice_traffic_reset(), g.step = nullptr;
      const uint64_t truck = ++g.next, other = ++g.next;
      Thing t{true, Mixer::kThePatriot, g.me};
      t.version = 0xA2F424DEu, t.parts = {77u};
      g.things[truck] = t, g.foreign.insert(truck);
      t.key = kModels[0].key, t.parts = {77u, 0x390A5705u, 0x20D4DD0Au}, g.things[other] = t, g.foreign.insert(other);
      const auto sit = [&](uint64_t in) { g.things[truck].driver = g.things[other].driver = 0, g.playerCar = in; if (in) g.things[in].driver = kMe; run(.05); };
      sit(truck); CHECK(!g.powers);  // none on it: the game isn't asked
      float before = 1;
      for (const uint32_t stage : {0x13910C13u, 0x21D5A89Cu, 0xEAB2BA57u, 0x390A5705u}) {
          g.things[truck].parts = {77u, stage}, run(.05);
          const float want = stage == 0xEAB2BA57u ? .4f : stage == 0x390A5705u ? .62f : 0;  // 3 and 4 only, 3 the milder
          CHECK(want != 0 ? g.powerOf == truck && std::abs(g.power - want) < 1e-5f : !g.powers); before = g.power;
      }
      const int asked = g.powers;
      run(.05); CHECK(g.powers > asked + 10 && g.power == before);  // held all the time
      { for (const uint32_t id : {0xE138DC3Eu, 0xEFEB79A3u, 0x2711E7F7u, 0xB46A82A2u}) { g.things[truck].parts = {77u, id}, run(.05); CHECK(std::abs(g.power - (id == 0x2711E7F7u ? .4f : id == 0xB46A82A2u ? .62f : 0.f)) < 1e-5f); }  // the stages the shops now have for it: 3 and 4 only
        // The transmission alone gets none
        for (const uint32_t gears : {0xFB581211u, 0x31CA7EF5u, 0x20D4DD0Au}) {
            g.things[truck].parts = {77u, gears}, run(.05); CHECK(g.power == 0);
            g.things[truck].parts = {77u, gears, 0xB46A82A2u}, run(.05); CHECK(std::abs(g.power - .62f) < 1e-5f);
        }
        g.things[truck].parts = {77u, 0xEAB2BA57u}, run(.05), g.things[truck].parts = {77u, 0x390A5705u}, run(.05); CHECK(g.power == before); }
      CHECK(said("parts on: 390A5705") && said("parts off: EAB2BA57"));
      g.noParts = true, run(.05), g.noParts = false; CHECK(g.power == before);  // not readable for a moment: as it was
      sit(other); CHECK(g.powerOf == truck && g.power == 0);  // left as it was, and another vehicle gets nothing
      const int then = g.powers;
      run(.05); CHECK(g.powers == then);
      sit(truck); CHECK(g.power == before);
      g.things[truck].parts = {77u}, run(.05); CHECK(g.power == 0);
      const int off = g.powers;
      run(.05); CHECK(g.powers == off);
      g.things[truck].parts = {77u, 0xEAB2BA57u}, run(.05); CHECK(g.power > 0);
      g.things.erase(truck), g.deleted.insert(truck), g.playerCar = 0, run(.05);  // gone under them: never asked about again
      g.deleted.clear();
      // Left while it can't be made out for a moment: tried again
      const uint64_t third = ++g.next;
      t.key = Mixer::kThePatriot, t.parts = {77u, 0x390A5705u}, g.things[third] = t, g.foreign.insert(third);
      sit(third); CHECK(g.powerOf == third && g.power > 0);
      g.things[third].wholeAt = g.now + 2500, g.things[third].driver = 0, g.playerCar = 0, run(.02);
      CHECK(g.power > 0);
      run(.05); CHECK(g.powerOf == third && g.power == 0);
      // Left while it can't be made out, back in, and the stage taken off or everything turned off: undone all the same
      for (const bool allOff : {false, true}) {
          g.things[third].parts = {77u, 0x390A5705u}, sit(third), g.things[third].driver = 0, g.things[third].wholeAt = g.now + 2500, g.playerCar = 0, run(.02); CHECK(g.power > 0);
          if (allOff) testPause();
          else g.things[third].parts = {77u};
          sit(third); CHECK(g.powerOf == third && g.power == 0);
          if (allOff) vice_traffic_set(Extra, 50);
          g.things[third].parts = {77u, 0x390A5705u}, run(.05); CHECK(g.power > 0);
      }
      // Left, and a cutscene right after: still undone once it is over
      sit(third), g.things[third].wholeAt = g.now + 9000, g.things[third].driver = 0, g.playerCar = 0, run(.01);
      g.cutscene = true, run(.15); CHECK(g.power > 0);
      g.cutscene = false, run(.1); CHECK(g.powerOf == third && g.power == 0);
      // Transmission level 3: four gears as long as the mod is on, also without a Patriot; its own again once off or unloaded
      { static bool usual, can; static int looks; usual = false, can = true, looks = 0;
        const auto bestGears = sp::groups::bestGears; const auto ownGears = sp::groups::ownGears;
        sp::groups::bestGears = [](std::vector<sp::groups::Swap>& done) { looks++; if (can && !usual) usual = true, done.push_back({}); return can; };
        sp::groups::ownGears = [](std::vector<sp::groups::Swap>& done) { if (can) usual = false, done.clear(); };
        g.log.clear(), sit(0), run(.05); CHECK(usual && said("transmission level 3: four gears"));
        looks = 0, run(1); CHECK(looks >= 55 && looks <= 61);  // about once a second
        for (bool* const what : {&g.cutscene, &g.loading}) { *what = true, looks = 0, run(.05); CHECK(usual && !looks); *what = false; }  // left as it is meanwhile
        testPause(), run(.05); CHECK(!usual);
        vice_traffic_set(Extra, 50), run(.05); CHECK(usual);
        can = false, run(.05); CHECK(said("its own, as it isn't as expected")); can = true, run(.05);
        testLeave(); CHECK(!usual); run(.05); CHECK(usual);  // the mod taken away, and loaded anew
        sp::groups::bestGears = bestGears, sp::groups::ownGears = ownGears; }
      // From stage 3 to 4, down to 2 and back: each its own, at once
      { sit(third);
        for (const auto& [engine, want] : {std::pair{0x2711E7F7u, .4f}, std::pair{0xB46A82A2u, .62f}, std::pair{0xEFEB79A3u, 0.f}, std::pair{0x2711E7F7u, .4f}}) {
            g.things[third].parts = {77u, engine, 0x20D4DD0Au}, run(.05); CHECK(g.powerOf == third && std::abs(g.power - want) < 1e-5f); }
        sit(0); CHECK(g.power == 0); }
      // The two milder lift kits: the grip of its own tires, once it drives, and nothing else changed
      for (const auto& [lift, grip] : {std::pair{0x6A52D3B9u, 0xA4066EE5u}, std::pair{0xDF853EA8u, 0xCC136E67u}}) {
          std::set<uint32_t>& on = g.things[third].parts;
          on = {77u, lift, grip}, g.things[third].speed = 0, sit(third), run(.1);
          CHECK(on == (std::set<uint32_t>{77u, lift, grip}));  // in the shop
          g.things[third].speed = 10, run(.1);
          CHECK(on == (std::set<uint32_t>{77u, lift, 0x151AA2D5u}));
          for (const int how : {0, 1}) {  // too fast, or somebody else at the wheel
              on = {77u, lift, grip}, g.things[third].speed = how ? 10.f : 40.f, g.things[third].driver = how ? 0 : kMe, run(.1);
              CHECK(on == (std::set<uint32_t>{77u, lift, grip}));
          }
          g.things[third].speed = 10, g.things[third].driver = kMe, g.emptiesGrip = true, run(.15);
          CHECK(on == (std::set<uint32_t>{77u, lift, 0x151AA2D5u}) && !g.emptiesGrip);  // never left without any
          on = {77u, lift, 0x707CCC52u}, run(.1); CHECK(on == (std::set<uint32_t>{77u, lift, 0x707CCC52u}));  // other tires with the lift still on
          on = {77u, grip}, run(.1); CHECK(on == (std::set<uint32_t>{77u, grip}));  // other tires of somebody's choice
          on = {77u, lift, grip}, g.refuseLook = true, g.log.clear(), run(.3);
          CHECK(std::count_if(g.log.begin(), g.log.end(), [](const std::string& l) { return l.find(": refused") != std::string::npos; }) == 3);  // it gives up
          g.refuseLook = false, on = {77u, lift, 0x707CCC52u}, run(.1);
          CHECK(on == (std::set<uint32_t>{77u, lift, 0x707CCC52u}));  // refused, and then other tires without getting out: they stay
          sit(0);
      }
      { std::set<uint32_t>& on = g.things[third].parts;  // the game puts it back every time: it gives up
        const auto stepBefore = g.step;
        g.things[third].speed = 10, g.log.clear(), g.step = [&] { on = {77u, 0x6A52D3B9u, 0xA4066EE5u, on.count(5) ? 6u : 5u}; };
        sit(third), run(1), g.step = stepBefore;
        const auto tries = std::count_if(g.log.begin(), g.log.end(), [](const std::string& l) { return l.find("Moderate lift kit") != std::string::npos; });
        CHECK(tries >= 3 && tries <= 20); sit(0); }
      { std::set<uint32_t>& on = g.things[third].parts;
        on = {77u, 0xAE72C718u, 0x151AA2D5u}, sit(third), run(.1); CHECK(on == (std::set<uint32_t>{77u, 0xAE72C718u, 0x151AA2D5u}));  // the highest one
        on = {77u, 0x390A5705u}, g.things[third].speed = 0, sit(0); }
      // Nothing is asked in a cutscene, while loading; paused, back to 1 once
      sit(third); CHECK(g.power > 0);
      for (bool* const what : {&g.cutscene, &g.loading}) {
          *what = true, run(.01);
          const int now = g.powers;
          run(.05); CHECK(g.powers == now);
          *what = false, run(.02); CHECK(g.powers > now && g.power > 0);
      }
      testPause(), run(.02); CHECK(g.power == 0);
      const int paused = g.powers;
      run(.05); CHECK(g.powers == paused);
      vice_traffic_set(Extra, 50), run(.05); CHECK(g.power > 0);  // a setting changed: it goes on
      // The tires: not in a cutscene, while loading or paused; and on again once a setting is changed
      { std::set<uint32_t>& on = g.things[third].parts;
        const std::set<uint32_t> mild = {77u, 0x6A52D3B9u, 0xA4066EE5u}, ownTires = {77u, 0x6A52D3B9u, 0x151AA2D5u};
        for (bool* const what : {&g.cutscene, &g.loading}) {
            on = mild, g.things[third].speed = 10, *what = true, sit(third), run(.1); CHECK(on == mild);
            *what = false, run(.1); CHECK(on == ownTires);
            sit(0);
        }
        on = mild, testPause(), sit(third), run(.1); CHECK(on == mild);
        vice_traffic_set(Extra, 50), run(.1); CHECK(on == ownTires); }
      vice_traffic_reset(), sit(0); }
    // Walking and driving go on with the panel open, and nothing else does
    for (const uint32_t c : {0x4D8FB4C1u, 0xFDA83190u, 0x8FD015D8u, 0xD27782E3u, 0x7065027Du, 0xB4E465B4u, 0x5B9FD4E2u}) CHECK(std::find(std::begin(sp::kOtherControls), std::end(sp::kOtherControls), c) == std::end(sp::kOtherControls));
    for (const uint32_t c : {0x8FFC75D6u, 0xD9D0E1C0u, 0xA987235Fu, 0x65D24C98u}) CHECK(std::find(std::begin(sp::kOtherControls), std::end(sp::kOtherControls), c) != std::end(sp::kOtherControls));
    // Not in a mission, a cutscene, a loading screen; and those out leave
    for (int what = 0; what < 3; what++) {
        fresh(), go(cityX, cityY);
        (what == 0 ? g.mission : what == 1 ? g.cutscene : g.loading) = true;
        run(30);
        CHECK(g.spawned == 0 && said(what == 0 ? "mission" : what == 1 ? "cutscene" : "loading"));
    }
    fresh(), go(cityX, cityY);
    g.step = [] { for (auto& [k, t] : g.things) if (t.car && t.wander) t.at = g.me, t.at.y += 100, t.speed = 1; };  // they stay near
    runUntilOneIsOut();
    g.mission = true, g.onScreen = true;
    run(3);
    CHECK(g.spawned > 0 && carsOut() > 0);  // not under the player's eyes
    g.onScreen = false;
    run(3);
    CHECK(carsOut() == 0);
    // In view they stay, and nothing is made where the player looks, but far off
    static std::set<uint64_t> known;
    fresh(), go(cityX, cityY), g.seen = true;
    run(120);
    CHECK(g.spawned == 0);
    // Every one is made on the right of a road, beyond where it would be noticed
    fresh(), go(cityX, cityY);
    known.clear();
    g.step = [] { for (auto& [k, t] : g.things) if (t.car && known.insert(k).second) CHECK(std::hypot(t.at.x - g.me.x, t.at.y - g.me.y) > 108 && std::hypot(t.at.x - g.me.x, t.at.y - g.me.y) < 285 && std::fabs(std::remainder(t.at.x, 100.f) - 2.5f) < .1f); };
    run(120);
    CHECK(known.size() > 5);
    // The ground isn't loaded that far: asked for, and used once it is there. And never where it doesn't come
    fresh(), go(cityX, cityY), g.noGround = true;
    run(60);
    CHECK(g.asked > 0 && g.spawned > 0);
    fresh(), go(cityX, cityY), g.noGround = true, g.groundAt = ~0ull;
    run(60);
    CHECK(g.asked > 0 && g.spawned == 0);
    // A driver who is pulled out, or a car that is gone: let go of, nothing deleted twice
    fresh(), go(cityX, cityY);
    g.step = [] { for (auto& [k, t] : g.things) if (t.car && t.wander && t.driver) { if (k % 3 == 0) t.driver = 0; else if (k % 3 == 1) { g.things.erase(k); break; } } };
    run(240);
    CHECK(g.spawned > 5);
    fresh(), go(cityX, cityY), g.nodes = false;
    run(30);
    CHECK(g.spawned == 0);

    // Refused looks and drivers leave nothing behind
    fresh(), go(cityX, cityY), g.refusePed = true;
    run(120);
    CHECK(g.spawned > 0 && g.things.empty());
    fresh(), go(cityX, cityY), g.refuseLook = true;
    run(120);
    CHECK(said("REFUSED") && said("added "));  // plain ones still come
    for (auto& [k, t] : g.things) CHECK(!t.car || t.driver);
    fresh(), go(cityX, cityY), g.missing = true;
    run(10);
    CHECK(g.spawned == 0 && said("missing native"));

    // The part a look goes on never comes: the game isn't asked, and the car isn't given up for good
    fresh(), go(cityX, cityY), g.noParts = true;
    run(60);
    CHECK(g.dressed == 0 && said("not ready for its look") && said("added "));
    g.noParts = false, run(120);
    CHECK(g.dressed > 0);
    // The car goes away while its look is waited for: noticed, and not given up for good
    fresh(), go(cityX, cityY), g.noParts = true;
    for (int i = Everyday; i < Kinds; i++) vice_traffic_set(i, i == Custom ? Extreme : Off);
    g.step = [] { for (auto it = g.things.begin(); it != g.things.end();) it = it->second.car && !g.foreign.count(it->first) && g.now > it->second.wholeAt + 400 ? g.things.erase(it) : std::next(it); };
    run(60);
    CHECK(g.spawned > 0 && g.dressed == 0 && said("not ready for its look") && carsOut() == 0);
    g.step = nullptr, g.noParts = false, run(120);
    CHECK(g.dressed > 0);
    vice_traffic_reset();
    // The game's lists are nearly full: nothing is added
    fresh(), go(cityX, cityY);
    for (int i = 0; i < 620; i++) { Thing t{true, 42, g.me}; t.at.x += 5000 + i * 20.f; g.things[++g.next] = t, g.foreign.insert(g.next); }
    run(30);
    CHECK(g.spawned == 0);
    // Everything off; then the look at one
    fresh(), go(cityX, cityY);
    for (int i = Everyday; i < Rows; i++) vice_traffic_set(i, Off);
    run(30);
    CHECK(g.spawned == 0);
    vice_traffic_set(All, Off);
    CHECK(vice_traffic_level(All) == Off);
    for (int i = 0; i < 3; i++) vice_traffic_preview(1), vice_traffic_show(), run(0.2);
    CHECK(g.spawned == 3 && carsOut() == 1 && said("toast: 4 of "));
    // The one shown is the player's once driven, and what stands there already isn't touched
    for (auto& [k, t] : g.things) if (t.car) g.playerCar = k;
    run(0.1);
    g.lastCar = g.playerCar, g.playerCar = 0, g.foreign.insert(g.lastCar);
    vice_traffic_show(), run(0.2);
    CHECK(said("too close") && g.things.count(g.lastCar) && g.spawned == 3);
    g.mission = true, vice_traffic_show(), run(0.2);
    CHECK(g.spawned == 3 && said("not shown: mission"));
    // The settings are kept in the file
    CHECK(kept(L"work") == Off && kept(L"all") == Off);
    vice_traffic_reset();
    CHECK(vice_traffic_level(Work) == Normal);
    panelTests();
    }
    fresh();
    for (const uint64_t id : g_unknown) printf("FAIL: a native the pretend game doesn't know: %016llX\n", id), g_bad++;
    printf("%d checks, %d failed\n", g_checks, g_bad);
    return g_bad != 0;
}
