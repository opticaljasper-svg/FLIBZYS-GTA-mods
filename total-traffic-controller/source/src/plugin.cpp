// FLIBZY's Total Traffic Controller: the player says how much there is of each kind of vehicle, and vehicles that never drive around are
// added to the traffic. Story mode only. It changes what the game's traffic picks from (mixer.h)
// and makes no vehicles itself (g_makes) but the one of the TEST tab. With every row on Normal only a few entries become one of the mod's.
// Two script loops: main adds the vehicles, several at a time (jobs.h), frames keeps kinds off the road and runs the settings panel (panel.h) and the game's own amount of traffic.
#include <windows.h>

#include <algorithm>
#include <iterator>
#include <atomic>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "kerosene_addon.h"
#include "meter.h"
#include "toast.h"
#ifndef VT_TESTS
#include "updater.h"
#endif
#include "natives.h"

#include "data.h"
#include "gamemem.h"
#include "jobs.h"
#include "mixer.h"
#include "paints.h"
#include "mod.h"
#include "overlay.h"
#include "pads.h"
#include "panel.h"

#define MOD_ID "flibzy.totaltrafficcontroller"
#define MOD_NAME "FLIBZY's Total Traffic Controller"
#define MOD_VERSION "1.0.3"

#ifdef VT_TESTS
uint64_t testTime();
#define VT_NOW testTime
bool testVise();
#define VT_VISE testVise()
bool testHold();  // what is being made is finished, and nothing new begun
#define VT_HOLD testHold()
#else
#define VT_NOW GetTickCount64
#define VT_HOLD false
// VISE's copy of ViceHook, and not ViceHook itself: only that one has this
#define VT_VISE (GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "vise_compat_vicehook_get_stats") != nullptr)
#endif

namespace vt {
Openers openers;
namespace {
constexpr char kTag[] = "[TotalTraffic] ";
void sayAll(const char* format, va_list args) {
    char text[400];
    memcpy(text, kTag, sizeof kTag);
    vsnprintf(text + sizeof kTag - 1, sizeof text - sizeof kTag + 1, format, args);
    logLine(text);
}
}  // namespace
void say(const char* format, ...) {
    va_list args;
    va_start(args, format);
    sayAll(format, args);
    va_end(args);
}
// Numbers and small steps, only for looking into a problem: detailed_log=1 under [log] in config.ini.
#ifdef VT_TESTS
bool detailed = true;
#else
bool detailed = false;
#endif
void detail(const char* format, ...) {
    if (!detailed) return;
    va_list args;
    va_start(args, format);
    sayAll(format, args);
    va_end(args);
}
namespace {

constexpr int kVehicleCount = static_cast<int>(std::size(kVehicles)), kOwnCount = static_cast<int>(std::size(kOwn));
// Where they are made: out of sight. On busy roads (a kind on High or more, or most of them off) further off too, and from kInView
// on also where the player could see it: on a long straight road there would be no other place.
constexpr float kNearest = 110, kFarthest = 260, kFarthestFast = 330, kFarthestBusy = 380, kFarthestBusyFast = 430, kInView = 300;
constexpr int kMostCars = 600, kMostPeople = 560;  // of the game's own and the mod's: beyond, none are added (it has room for 700 and 600)
constexpr float kLeave = 400, kLeaveBusy = 550;    // where they are let go of, once unseen
constexpr int kJobs = 8;                           // being made at once, at most
constexpr uint32_t kDriveStyle = 0x104087;                           // as the game's own traffic (docs/DRIVING.md)

HMODULE g_module = nullptr;
std::atomic<int> g_level[Rows] = {Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal, Normal};
std::atomic<int> g_amount[Rows] = {kUsual, kUsual, kUsual, kUsual, kUsual, kUsual, kUsual, kUsual, kUsual, kUsual, kUsual};  // where the sliders are: g_level goes by it, and it is what is saved
std::atomic<bool> g_patriots{false};  // the TEST tab's "Nothin' but Patriots", for as long as the game runs
std::atomic<bool> g_only{false};   // none of the game's own, only the mod's
std::atomic<bool> g_paused{false};  // Kerosene switched every effect off: as if the mod weren't there, until a setting is changed
// Whether one of the list may be added, or stay
bool wanted(const Pick& v) {
    if (g_paused || g_level[All] == Off) return false;
    int levels[Rows];
    for (int i = 0; i < Rows; i++) levels[i] = g_level[i];
    return v.own ? !g_only && levels[v.row] != Off : mine(levels, v.row) != Off;
}
std::atomic<bool> g_busy{false};   // busy roads, see kInView
std::atomic<int> g_vehicles{0};    // in the game's list
std::atomic<bool> g_mission{false};  // one is running, also behind a cutscene or a loading screen
std::atomic<bool> g_free{false};   // free roam, as the frames' loop last saw
std::atomic<unsigned> g_edits{0};  // counts the changes to the settings: saved once there are none for a second
std::atomic<bool> g_dirty{false}, g_ready{false}, g_syncDue{false};
std::atomic<int> g_preview{0};     // the model the settings' last row shows
std::atomic<int> g_showDue{-1};    // to be put next to the player once out of the menus

struct Added {
    Vehicle car;
    Ped driver;
    int which = -1;
    uint64_t person = 0, since = 0, movedAt = 0;
    int model = 0;
    bool ready = false;   // or a job has it still
    bool failed = false;  // without a driver, and to be taken away once unseen
};
Added g_out[kMostAtOnce];
bool g_kept[kOwnCount] = {};       // the game's own that this mod keeps off the road now
bool g_tooMany[kOwnCount] = {};    // so many of one model are around that others are to come
uint64_t g_lift[kOwnCount] = {};   // until when it isn't kept off, because one is being made
bool g_patriotKept = false;        // the same for the Patriot, which isn't one of the game's own here: never for longer than it takes to choose another
uint64_t g_patriotNudge = 0;
uint64_t g_nudge[kOwnCount] = {};  // until when it is kept off, so that the game chooses another
std::atomic<bool> g_addedIn[Rows] = {};  // the mod's of that kind are in the game's lists: those aren't kept off
std::atomic<uint64_t> g_here{0};      // the areas the player has been in for ten seconds
std::atomic<int> g_hood{HoodAny};     // and in the same sort of neighborhood
std::atomic<bool> g_filled{false};   // see Plan::filled
std::atomic<bool> g_makes{false};  // the way of before: vehicles made one by one. Only the tests still use it
bool g_needsLift = false;          // the game makes none of a model that is kept off
bool g_quiet = false;              // a mission or the like: none are added, and those out leave once unseen
Vehicle g_shown;                   // the one the preview made
uint64_t g_shownKey = 0;
State g_state[kVehicleCount];
struct { int rolls, picks, noRoad, distance, height, seen, taken, noGround, noPlace, failed, made, gone, left, vanished, late, stayed, unplaced, half, crowded, notOurs, points, around, parked, lifted, looks; double looking, longest; } g_count;  // the last two in ms
int g_nudges = 0;
std::atomic<bool> g_openDue{false};  // the panel, asked for in another menu

// Something asked for that may still arrive after spawnVehicle or spawnPed has given up.
struct Watch { uint64_t key = 0; Vector3 at; float heading = 0; bool ped = false; uint64_t until = 0; bool busy = false; };  // busy: a job looks for it itself
Watch g_watch[64];

bool yes(BOOL answer) { return (answer & 0xFF) != 0; }
float apart(const Vector3& a, const Vector3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
// A handle outlives what it names, and then every native called on it reads freed memory, this one too (VISE's notes): so one
// that is gone, or that the mod has deleted, is never asked about again. Three such faults in a row and the bridge would switch
// the native off for good, so a "no" is followed by a question with a sure answer.
bool exists(const Entity& e) {
    if (!e.valid()) return false;
    if (yes(ENTITY::DOES_ENTITY_EXIST(e))) return true;
    ENTITY::DOES_ENTITY_EXIST(PLAYER::PLAYER_PED_ID());
    return false;
}
bool gone(Entity& e) {  // and forgets it if it is
    if (exists(e)) return false;
    e = {};
    return true;
}

// VISE's spawnVehicle and spawnPed (0.9.8, compat/vicehook) don't know what they made: they give back the nearest one of that
// model, 12 and 10 m around. It can be somebody else's. So a place has to be empty before, and what comes back has to look new.
// Who is where is read from the game's lists; the game's own search, which crashes it on what isn't whole (gamemem.h), is only for
// turning one that is there into a handle, and only when everything it could come across is whole.
using Things = std::vector<sp::gamemem::Thing>;
Things g_cars, g_people;  // as last looked at
// All of them, now. Nothing found here may be used after a WAIT. Between two the game stands still, so once is enough.
struct { bool done = false, good = false; } g_looked[2];
void lookAgain() { g_looked[0] = g_looked[1] = {}; }
bool look(bool ped) {
    if (g_looked[ped].done) return g_looked[ped].good;
    LARGE_INTEGER began, ended, second;
    QueryPerformanceCounter(&began);
    g_looked[ped] = {true, ped ? sp::gamemem::people(g_people) : sp::gamemem::cars(g_cars)};
    QueryPerformanceCounter(&ended), QueryPerformanceFrequency(&second);
    const double took = 1000.0 * static_cast<double>(ended.QuadPart - began.QuadPart) / static_cast<double>(second.QuadPart);
    g_count.looks++, g_count.looking += took, g_count.longest = std::max(g_count.longest, took);
    if (g_looked[ped].good) return true;
    static bool told = false;
    if (!std::exchange(told, true)) say("the game's lists of vehicles and people can't be read: nothing is added without them");
    return false;
}
// A handle with an unfinished part names something still being made, and even asking whether it exists would crash (VISE's notes).
Entity sound(const Entity& e) {
    const auto good = [](uint64_t half) { return static_cast<uint32_t>(half) != 0xFFFFFFFFu && static_cast<uint32_t>(half >> 32) != 0xFFFFFFFFu; };
    return good(e.a) && good(e.b) ? e : Entity{};
}
// Whether something of the list is there; what has no place yet could be anywhere.
bool anyNear(const Things& all, const Vector3& at, float radius) {
    return std::any_of(all.begin(), all.end(), [&](const sp::gamemem::Thing& c) { return !c.leaving && (!c.placed || (std::hypot(c.x - at.x, c.y - at.y) < radius && std::fabs(c.z - at.z) < 15)); });
}
// Whether something that is no longer there lies so near that the game couldn't be asked for a new one here (see find).
bool leftNear(const Things& all, const Vector3& at, float radius) {
    return std::any_of(all.begin(), all.end(), [&](const sp::gamemem::Thing& c) { return c.leaving && std::hypot(c.x - at.x, c.y - at.y) < radius; });
}
// The same, looked at now; not knowing counts as yes.
bool carNear(const Vector3& at, float radius) { return !look(false) || anyNear(g_cars, at, radius); }
bool personNear(const Vector3& at, float radius) { return !look(true) || anyNear(g_people, at, radius); }
// The nearest one of a model, or nothing if there is none or it isn't safe to ask now. The game is asked at the very place where
// that one is and close around it, so that others walking or driving by neither come back instead nor stand in the way.
Entity find(bool ped, const Vector3& at, float radius, uint64_t key) {
    if (!key || !look(ped)) return {};
    const Things& all = ped ? g_people : g_cars;
    const sp::gamemem::Thing* best = nullptr;
    float nearest = radius;
    for (const sp::gamemem::Thing& c : all) {
        if (!c.placed) return g_count.unplaced++, Entity{};
        if (const float d = std::hypot(c.x - at.x, c.y - at.y); c.key == key && d < nearest) nearest = d, best = &c;
    }
    if (!best) return {};
    const Vector3 there = {best->x, best->y, best->z};
    constexpr float kAround = 3;
    for (const sp::gamemem::Thing& c : all)
        // It looks at a vehicle's model before its parts, but at everybody's parts
        if (!c.whole && (ped || !c.key || c.key == key) && std::hypot(c.x - there.x, c.y - there.y) < kAround + (ped ? 5 : 12)) return g_count.half++, Entity{};
    if (!ped) return sound(vh::invoke<Vehicle>(0xC9BAE7E4AD0BA2FCull, there, kAround, key, 71));
    alignas(16) Ped found = {};
    const BOOL got = vh::invoke<BOOL>(0x58807E9B3CC54789ull, there, kAround, 1, 1, reinterpret_cast<Any>(&found), 0, 0, int64_t{-1}, 0);
    return yes(got) ? sound(found) : Ped{};
}
uint64_t modelOf(const Entity& e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }
bool playerIn(const Vehicle& car) {
    const Vehicle now = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
    return now.valid() && now == car;
}
bool playersOwn(const Vehicle& car) { return car.valid() && (playerIn(car) || PLAYER::GET_PLAYERS_LAST_VEHICLE() == car); }
bool newCar(const Vehicle& car, uint64_t key, const Vector3& at, float heading) {
    if (!exists(car) || modelOf(car) != key || playersOwn(car) || exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1))) return false;
    const float turned = std::fabs(std::remainder(ENTITY::GET_ENTITY_HEADING(car) - heading, 6.2831853f));
    return apart(ENTITY::GET_ENTITY_COORDS(car, FALSE), at) < 8 && turned < 0.35f && ENTITY::GET_ENTITY_SPEED(car) < 6;
}
bool newPed(const Ped& ped, uint64_t key, const Vector3& at, float heading) {
    return exists(ped) && ped != PLAYER::PLAYER_PED_ID() && modelOf(ped) == key && !PED::GET_VEHICLE_PED_IS_USING(ped, FALSE).valid() && apart(ENTITY::GET_ENTITY_COORDS(ped, FALSE), at) < 4 &&
           std::fabs(std::remainder(ENTITY::GET_ENTITY_HEADING(ped) - heading, 6.2831853f)) < 0.5f && ENTITY::GET_ENTITY_SPEED(ped) < 1.5f;
}

// Makes it the mod's: the game doesn't take it away by itself, and lets the mod delete it.
// It may fail without a word, and then neither deleting nor letting go does anything: counted.
bool claim(const Entity& e) {
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    constexpr uint64_t kIsOurs = 0x341ECCCD9DD4E67Full;  // DOES_ENTITY_BELONG_TO_THIS_SCRIPT
    static const bool canTell = nativeExists(kIsOurs) != FALSE;
    if (!canTell || yes(vh::invoke<BOOL>(kIsOurs, e))) return true;
    return g_count.notOurs++, false;
}

// What was deleted, looked for a moment later without ever using its handle: only compared.
struct Deleted { Entity was; uint64_t key = 0, due = 0, until = 0; Vector3 at; bool ped = false, again = false; uint32_t slot = ~0u, state = 0; };
Deleted g_deleted[2 * kMostAtOnce + 4];  // all of them and their drivers at once

constexpr uint64_t kDeleteDeferred = 0x18DF83E9A16B15F6ull;
// Only for what is surely the mod's; never the player's car. Afterwards E is nothing.
bool remove(Entity& e, bool ped) {
    if (gone(e)) return true;
    if (playersOwn(e)) return false;
    Deleted* d = std::min_element(std::begin(g_deleted), std::end(g_deleted), [](const Deleted& a, const Deleted& b) { return a.due < b.due; });
    *d = {e, modelOf(e), VT_NOW() + 1000, VT_NOW() + 20000, ENTITY::GET_ENTITY_COORDS(e, FALSE), ped};
    if (look(ped)) {
        float nearest = 3;
        for (const sp::gamemem::Thing& c : ped ? g_people : g_cars)
            if (const float off = std::hypot(c.x - d->at.x, c.y - d->at.y); c.key == d->key && off < nearest) nearest = off, d->slot = c.slot, d->state = c.state;
    }
    claim(e);
    alignas(16) Entity copy = e;
    e = {};
    // This one doesn't mind which script owns it, and is what VISE's own menu uses: after DELETE_ENTITY a car was still there
    // (seen in the game, 2026-12-23). It takes the entity itself, not its address.
    static const bool deferred = nativeExists(kDeleteDeferred) != FALSE;
    if (deferred) vh::invoke<void>(kDeleteDeferred, copy);
    else ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
    // Reading the whole list again for that would be slow, with many to take away
    for (sp::gamemem::Thing& c : ped ? g_people : g_cars)
        if (c.slot == d->slot && c.state == d->state) c.leaving = true, c.whole = false, c.key = 0;
    return true;
}
// Claimed again first, as only the owner can let go; not in a mission, which may have made the car its own.
void letGoCar(Vehicle& car) {
    alignas(16) Entity copy = car;
    if (!gone(car) && !g_quiet) claim(car);
    if (car.valid()) ENTITY::SET_VEHICLE_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
    car = {};
}
void letGoPed(Ped& ped) {
    alignas(16) Entity copy = ped;
    if (!gone(ped) && !g_quiet) claim(ped);
    if (ped.valid()) ENTITY::SET_PED_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&copy));
    ped = {};
}
void checkDeleted() {
    for (Deleted& d : g_deleted) {
        if (!d.key || VT_NOW() < d.due) continue;
        Entity now;
        bool there = true;  // or it isn't known now
        if (look(d.ped)) {
            const Things& all = d.ped ? g_people : g_cars;
            const auto c = std::find_if(all.begin(), all.end(), [&](const sp::gamemem::Thing& x) { return x.slot == d.slot && x.state == d.state && x.key == d.key; });
            there = c != all.end();
            if (there) now = find(d.ped, {c->x, c->y, c->z}, 5, d.key);
        }
        if (there && now != d.was) {  // the game can't be asked now, or gave somebody else: again in a moment
            if (VT_NOW() < d.until) { d.due = VT_NOW() + 500; continue; }
            g_count.stayed++;
            say("whether a %s is still there after being deleted isn't known", d.ped ? "driver" : "car");
        }
        if (now.valid() && now == d.was) {  // the game itself has just given it: it is alive
            if (!d.ped && !d.again && !g_quiet && !playersOwn(now)) {  // once more, in the game's other way
                claim(now);
                alignas(16) Entity copy = now;
                VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&copy));
                lookAgain();
                d.again = true, d.due = VT_NOW() + 1000;
                continue;
            }
            g_count.stayed++;
            say("a %s is still there after being deleted: let go of", d.ped ? "driver" : "car");
            Entity e = d.was;
            d.ped ? letGoPed(e) : letGoCar(e);
        }
        d = {};
    }
}

// Models that may not be needed any more, to be let go of a little later.
constexpr uint64_t kModelAsk = 0x9DB903CF05D701C5ull, kModelThere = 0x622A2E49ED7C4747ull, kModelDone = 0xD742B065B5269106ull;  // natives.h cuts the 64-bit key
struct Loaded { uint64_t key = 0, due = 0; };
Loaded g_loaded[96];

// What is out, kept in the process: natives don't work while VISE takes a mod away, so the next copy of the mod clears up.
constexpr const char* kMemory = "TOTALTRAFFICCONTROLLER_OUT";
void remember() {
    std::string all;
    char line[160];
    const auto note = [&](const Entity& e, uint64_t key, bool ped) {
        if (e.valid()) snprintf(line, sizeof line, "E %llx %llx %llx %d\n", e.a, e.b, key, ped), all += line;
    };
    for (const Added& a : g_out)
        if (a.which >= 0) note(a.driver, a.person, true), note(a.car, kModels[a.model].key, false);
    note(g_shown, g_shownKey, false);
    for (const Watch& w : g_watch)
        if (w.key) snprintf(line, sizeof line, "W %llx %.3f %.3f %.3f %.4f %d\n", w.key, w.at.x, w.at.y, w.at.z, w.heading, w.ped), all += line;
    for (const Loaded& l : g_loaded)
        if (l.key) snprintf(line, sizeof line, "M %llx\n", l.key), all += line;
    for (int i = 0; i < kOwnCount; i++)
        if (g_kept[i]) snprintf(line, sizeof line, "K %llx\n", kOwn[i].key), all += line;
    if (g_patriotKept) snprintf(line, sizeof line, "K %llx\n", Mixer::kThePatriot), all += line;
    SetEnvironmentVariableA(kMemory, all.empty() ? nullptr : all.c_str());
}
Watch* watch(uint64_t key, const Vector3& at, float heading, bool ped, uint64_t ms = 30000) {
    Watch* w = std::min_element(std::begin(g_watch), std::end(g_watch), [](const Watch& a, const Watch& b) { return a.busy != b.busy ? b.busy : a.until < b.until; });
    *w = {key, at, heading, ped, VT_NOW() + ms};
    remember();
    return w;
}
void settle(Watch* w) { *w = {}, remember(); }
void checkWatches() {
    for (Watch& w : g_watch) {
        if (!w.key || w.busy) continue;
        if (VT_NOW() > w.until) { settle(&w); continue; }
        if (w.ped && g_quiet) continue;  // people are left alone in missions
        Entity e = find(w.ped, w.at, w.ped ? 6.0f : 12.0f, w.key);
        if (!e.valid() || !(w.ped ? newPed(e, w.key, w.at, w.heading) : newCar(e, w.key, w.at, w.heading))) continue;
        const bool ours = e == g_shown || std::any_of(std::begin(g_out), std::end(g_out), [&](const Added& a) { return a.which >= 0 && (a.car == e || a.driver == e); });
        if (ours) continue;
        if (yes(ENTITY::IS_ENTITY_ON_SCREEN(e))) { w.until = std::max(w.until, VT_NOW() + 5000); continue; }  // not before the player's eyes
        remove(e, w.ped);
        g_count.late++;
        settle(&w);
    }
}
void clearUp() {
    std::string all(32000, 0);
    all.resize(GetEnvironmentVariableA(kMemory, all.data(), static_cast<DWORD>(all.size())));
    int cleared = 0;
    for (size_t at = 0, end; at < all.size() && (end = all.find('\n', at)) != std::string::npos; at = end + 1) {
        const std::string line = all.substr(at, end - at);
        Entity e;
        unsigned long long key = 0;
        Vector3 p;
        float h = 0;
        int ped = 0;
        if (sscanf_s(line.c_str(), "E %llx %llx %llx %d", &e.a, &e.b, &key, &ped) == 4) {
            if (exists(e) && modelOf(e) == key && remove(e, ped != 0)) cleared++;
        } else if (sscanf_s(line.c_str(), "W %llx %f %f %f %f %d", &key, &p.x, &p.y, &p.z, &h, &ped) == 6) {
            watch(key, p, h, ped != 0);
        } else if (sscanf_s(line.c_str(), "M %llx", &key) == 1 && key) {
            vh::invoke<void>(kModelDone, key);
        } else if (sscanf_s(line.c_str(), "K %llx", &key) == 1) {
            g_patriotKept = g_patriotKept || key == Mixer::kThePatriot;
            for (int i = 0; i < kOwnCount; i++)
                if (kOwn[i].key == key) g_kept[i] = true;  // given back, or kept on, by keepOff
        }
    }
    if (cleared) say("took away %d left by the copy before", cleared);
    remember();
}

// The game's own of the kinds that are off are kept out of its traffic, and given back as soon as they may come or the story needs the
// roads: all at once, while they are taken a few at a time. Those already on the road stay until the player is away.
// A plain model of the mod's own list, which the game has as well.
bool addedPlain(uint64_t key) {
    return std::any_of(std::begin(kVehicles), std::end(kVehicles), [&](const vt::Pick& v) { return !v.own && !v.look && kModels[v.firstModel].key == key; });
}
// Every kind one is, a bit each
uint32_t kindsOf(uint64_t key, int row) {
    const auto* const a = std::find_if(std::begin(vt::kAlso), std::end(vt::kAlso), [&](const vt::AlsoOf& x) { return x.key == key; });
    return 1u << row | (a == std::end(vt::kAlso) ? 0 : a->kinds);
}
constexpr uint64_t kKeepOut = 0x7991D342A806DA20ull;  // SET_VEHICLE_MODEL_IS_SUPPRESSED; an unknown model changes nothing
void keepOff(bool free, bool chased, bool check) {
    static const bool can = nativeExists(kKeepOut) != FALSE;
    static bool told = false;
    if (!can) {
        if (!std::exchange(told, true)) say("the game's own vehicles can't be kept off the road: missing native");
        return;
    }
    for (int i = 0; check && i < kOwnCount; i++)  // did something in the game give one back meanwhile?
        if (g_kept[i] && sp::gamemem::keptOut(kOwn[i].key) == 0) g_kept[i] = false, g_count.lifted++;
    static uint32_t kinds[kOwnCount] = {};
    for (int i = 0; !kinds[kOwnCount - 1] && i < kOwnCount; i++) kinds[i] = kindsOf(kOwn[i].key, kOwn[i].row);
    int changes = 0, amounts[Rows];
    for (int i = 0; i < Rows; i++) amounts[i] = g_amount[i];
    for (int i = 0; i < kOwnCount; i++) {
        const Own& o = kOwn[i];
        bool in = false, resting = true;  // of several kinds: it may come as long as one of them may
        for (int r = Everyday; r < Kinds; r++)
            if (kinds[i] >> r & 1) in = in || g_addedIn[r], resting = resting && rests(amounts, g_filled, r, VT_NOW());
        const bool off = free && !g_paused && !(chased && o.police) && VT_NOW() >= g_lift[i] && (g_patriots ? !vt::bus(o.key) : VT_NOW() < g_nudge[i] || (!vt::special(o.key) && !(in && addedPlain(o.key)) && (g_only || g_tooMany[i] || resting)));
        if (off == g_kept[i] || (off && changes >= 25) || (off && sp::gamemem::keptOut(o.key) == 1)) continue;  // the story keeps that one out itself: left to it
        vh::invoke<void>(kKeepOut, o.key, static_cast<BOOL>(off));
        g_kept[i] = off, changes++;
    }
    const bool off = free && !g_paused && !g_patriots && VT_NOW() < g_patriotNudge;
    if (off != g_patriotKept && !(off && sp::gamemem::keptOut(Mixer::kThePatriot) == 1)) vh::invoke<void>(kKeepOut, Mixer::kThePatriot, static_cast<BOOL>(off)), g_patriotKept = off, changes++;
    if (changes) remember();
}

// ---------- Settings ----------
std::wstring folder() {
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(g_module, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    std::wstring all = path;
    return all.substr(0, all.find_last_of(L'\\') + 1) + L"TotalTrafficController";
}
constexpr const wchar_t* kKeys[Rows] = {L"all", L"everyday", L"pickups", L"sports", L"supercars", L"classics", L"custom", L"work", L"motorcycles", L"additional", L"parked"};
constexpr const wchar_t* kSection = L"kinds", *kAmounts = L"amounts";
void loadNow() {
    const std::wstring file = folder() + L"\\config.ini";
    for (int i = 0; i < Rows; i++) {
        const int old = static_cast<int>(GetPrivateProfileIntW(kSection, kKeys[i], Normal, file.c_str()));
        const int v = static_cast<int>(GetPrivateProfileIntW(kAmounts, kKeys[i], old >= Off && old < Levels ? kLevelPercent[old] : kUsual, file.c_str()));
        g_amount[i] = v >= 0 && v <= kMostAmount ? (v + kStep / 2) / kStep * kStep : kUsual, g_level[i] = levelFrom(g_amount[i]);
    }
    detailed = GetPrivateProfileIntW(L"log", L"detailed_log", detailed, file.c_str()) == 1;
    g_only = GetPrivateProfileIntW(kSection, L"only_added", 0, file.c_str()) == 1;
    const auto control = [&](const wchar_t* key, int usual) { return static_cast<int>(GetPrivateProfileIntW(L"controls", key, usual, file.c_str())); };
    const int vk = control(L"key", kDefaultKey), pad = control(L"pad", kDefaultPad);
    openers.key = !vk || usableKey(vk) ? vk : kDefaultKey, openers.mods = openers.key == vk ? control(L"key_with", 0) & 7 : 0;
    openers.pad = !pad || usablePad(pad) ? pad : kDefaultPad, openers.padOn = control(L"pad_on", 1) != 0;
}
// Whoever asks first: this mod's script, Kerosene or the pause menu.
void load() {
    static std::once_flag once;
    std::call_once(once, loadNow);
}
}  // namespace
void saveIfDue() {
    if (!g_dirty.exchange(false)) return;
    const std::wstring dir = folder();
    CreateDirectoryW(dir.c_str(), nullptr);
    bool good = true;
    for (int i = 0; i < Rows; i++) good &= WritePrivateProfileStringW(kAmounts, kKeys[i], std::to_wstring(g_amount[i].load()).c_str(), (dir + L"\\config.ini").c_str()) != FALSE;
    good &= WritePrivateProfileStringW(kSection, L"only_added", g_only ? L"1" : L"0", (dir + L"\\config.ini").c_str()) != FALSE;
    const auto control = [&](const wchar_t* key, int v) { good &= WritePrivateProfileStringW(L"controls", key, std::to_wstring(v).c_str(), (dir + L"\\config.ini").c_str()) != FALSE; };
    control(L"key", openers.key), control(L"key_with", openers.mods), control(L"pad", openers.pad), control(L"pad_on", openers.padOn);
    if (!good) say("the settings couldn't be saved (error %lu)", GetLastError());
}
namespace {
void set(int row, int amount) {
    if (row < 0 || row >= Rows) return;
    load();  // or what the file says would come over it later
    amount = std::clamp(amount, 0, kMostAmount);
    g_paused = false;
    g_level[row] = levelFrom(amount);
    if (g_amount[row].exchange(amount) != amount) g_edits++, g_dirty = g_syncDue = true;
}
void setOnly(bool on) {
    load();
    g_paused = false;
    if (g_only.exchange(on) != on) g_dirty = g_syncDue = true;
}
void reset() {
    for (int i = 0; i < Rows; i++) set(i, kUsual);
    setOnly(false);
    g_patriots = false;
}
}  // namespace

// ---------- What the settings panel asks ----------
int levelOf(int row) { return load(), g_level[row]; }
void setLevel(int row, int level) { set(row, kLevelPercent[std::clamp(level, static_cast<int>(Off), static_cast<int>(Extreme))]); }
int amountOf(int row) { return load(), g_amount[row]; }
void setAmount(int row, int amount) { set(row, amount); }
void resetLevels() { reset(); }
bool onlyAdded() { return load(), g_only; }
void setOnlyAdded(bool on) { setOnly(on); }
bool onlyPatriots() { return g_patriots; }
void setOnlyPatriots(bool on) { load(), g_paused = false, g_patriots = on; }
void openersChanged() { g_dirty = g_syncDue = true; }
int previewCount() { return kOurModels; }
int previewStep(int step) { return g_preview = (g_preview + step % kOurModels + kOurModels) % kOurModels; }
const char* previewName(int index, const char** model) {
    const vt::Pick* v = kVehicles;
    while (index >= v->firstModel + v->models) v++;
    *model = kModels[index].name;
    return v->name;
}
void previewShow() { g_showDue = g_preview.load(); }
static bool speedometerHere() { return GetModuleHandleW(L"vicespeedo.asi") != nullptr; }
// Not the keys that move round a menu, Ctrl, Alt or Shift alone, nor what VODKA, Kerosene, VISE and ViceHook have (F1 to F12, Insert,
// Delete, Scroll Lock), nor the speedometer's End.
bool usableKey(int vk) {
    if (vk < 8 || vk >= 255 || vk == VK_RETURN || vk == VK_ESCAPE || (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LEFT && vk <= VK_DOWN) || vk == VK_LWIN || vk == VK_RWIN || (vk >= VK_LSHIFT && vk <= VK_RMENU)) return false;
    if ((vk >= VK_F1 && vk <= VK_F12) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_SCROLL || (vk >= 0xC3 && vk <= 0xDA)) return false;
    return vk != VK_END || !speedometerHere();
}
// Two buttons. Not those that open Kerosene (R1 + left), VISE's menu (R1 + left, L1 + right) or the speedometer (R3 + left).
bool usablePad(int buttons) {
    int count = 0;
    for (unsigned b = static_cast<unsigned>(buttons); b; b &= b - 1) count++;
    return count == 2 && buttons != 0x0204 && buttons != 0x0108 && (buttons != 0x0084 || !speedometerHere());
}

namespace {

// ---------- The game ----------
constexpr uint64_t kApplyReady = 0x6641A3E95C5A9BCFull, kCutscene = 0x5729033625EDA6F2ull, kFaded = 0x20D007B80AB8D37Full;

// The story: only one that is running and answers counts as free roam. Right after loading it doesn't answer yet; and now and
// then it doesn't for a moment, which changes nothing for two seconds. A mission counts at once.
const char* story() {
    static uint64_t freeAt = 0;
    static bool ever = false;
    VhFlow flow = {};
    if (getFlowState(&flow) && flow.running) {
        if (!flow.ticking) return ever = false, "mission";
        ever = true, freeAt = VT_NOW();
    }
    return ever && VT_NOW() - freeAt < 2000 ? nullptr : "the story's state isn't known";
}

// Why nothing may be added now, or nullptr.
const char* blocked(const Ped& me) {
    if (!exists(me)) return "no player";
    if (yes(ENTITY::IS_ENTITY_DEAD(me))) return "player down";
    if (yes(DLC::GET_IS_LOADING_SCREEN_ACTIVE()) || yes(vh::invoke<BOOL>(kFaded))) return "loading";
    if (yes(vh::invoke<BOOL>(kCutscene))) return "cutscene";
    return story();
}

// Every frame, also while main waits for a vehicle. Not before main has read what the copy before noted.
bool g_noteRead = false;
uint64_t g_controlAt = 0, g_checkAt = 0;
void control() {
    const uint64_t now = VT_NOW();
    if (!g_noteRead || now < g_controlAt) return;
    g_controlAt = now + 100;
    constexpr uint64_t kWanted = 0xF6740262543ACD06ull;  // GET_PLAYER_WANTED_LEVEL
    static const bool canAsk = nativeExists(kWanted) != FALSE;
    const Ped me = PLAYER::PLAYER_PED_ID();
    const bool free = !blocked(me), check = now >= g_checkAt;
    g_free = free;
    VhFlow flow = {};
    g_mission = getFlowState(&flow) && flow.running && !flow.ticking;
    if (check) g_checkAt = now + 6000;
    keepOff(free, free && canAsk && vh::invoke<int>(kWanted, me) > 0, check);
}

struct Road { Vector3 at; float heading = 0; };

// One vehicle being made: looking for a place, or already at one. A place looked at while the game loads the ground there (far
// from the player it often isn't yet) is its hope. The last worker is for the one the settings show.
struct Worker { Job job; Road road; bool placed = false; Road hope; uint64_t since = 0; bool hoping = false; };
Worker g_workers[kJobs + 1];
Random g_random(1);
struct Pause {  // lets the rest go on: a job's WAIT
    uint64_t ms;
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> h) const { g_job->at = h, g_job->due = VT_NOW() + ms; }
    void await_resume() const noexcept {}
};

float farthestAt(float speed) { return speed > 15 ? g_busy ? kFarthestBusyFast : kFarthestFast : g_busy ? kFarthestBusy : kFarthest; }
bool inView(const Vector3& at, float away) { return (!g_busy || away < kInView) && yes(CAM::IS_SPHERE_VISIBLE(at, 5.0f)); }
// Among those last looked at: findRoad does that, once for all its places.
bool goodPlace(const Worker& w, const Road& road, const Vector3& here, float speed) {
    const float d = apart(road.at, here);
    if (!std::isfinite(d) || !std::isfinite(road.at.z) || !std::isfinite(road.heading) || d < kNearest || d > farthestAt(speed) + 20) return g_count.distance++, false;
    if (std::fabs(road.at.z - here.z) > 120) return g_count.height++, false;
    if (anyNear(g_cars, road.at, 14) || anyNear(g_people, road.at, 12) || leftNear(g_cars, road.at, 20) || leftNear(g_people, road.at, 16)) return g_count.taken++, false;
    for (const Worker& o : g_workers)
        if (&o != &w && ((o.placed && apart(o.road.at, road.at) < 25) || (o.hoping && apart(o.hope.at, road.at) < 25))) return g_count.taken++, false;
    if (inView(road.at, d)) return g_count.seen++, false;
    return true;
}
// The points of the roads round there, from the game's own map: GET_CLOSEST_VEHICLE_NODE_WITH_HEADING only finds a road within
// 25 m of where it is asked, so nearly every place picked at random had none (2026-12-23). Read anew when the player has moved.
const std::vector<sp::gamemem::RoadPoint>& roadPoints(const Vector3& here, float farthest) {
    static std::vector<sp::gamemem::RoadPoint> points;
    static Vector3 where;
    static float reach = 0;
    static uint64_t until = 0;
    if (VT_NOW() < until && apart(where, here) < 15 && reach == farthest) return points;
    if (!sp::gamemem::roads(here.x, here.y, kNearest + 5, farthest, points)) points.clear();
    where = here, reach = farthest, until = VT_NOW() + 1500;
    return points;
}
// A point on a road, out of sight, with nothing on it. When the player is on the move, ahead of them. FALSE: none yet, ask again soon.
bool findRoad(Worker& w, const Ped& me) {
    constexpr uint64_t kRandomNode = 0xBF48C5826C1F247Bull, kLoadGround = 0x9D5FCC36F5C8DF0Eull;
    static const bool anyNode = nativeExists(kRandomNode) != FALSE, canLoad = nativeExists(kLoadGround) != FALSE;
    constexpr float kPi = 3.14159265f;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const float speed = ENTITY::GET_ENTITY_SPEED(me), facing = ENTITY::GET_ENTITY_HEADING(me);
    const auto ground = [](const Vector3& at) { return yes(ENTITY::HAS_COLLISION_LOADED_AROUND_POSITION(at)); };
    if (!look(false) || !look(true)) return g_count.taken++, false;
    // The game has room for 700 vehicles and 600 people. Never near that, also if what is let go of should stay
    const auto there = [](const Things& all) { return std::count_if(all.begin(), all.end(), [](const sp::gamemem::Thing& c) { return !c.leaving; }); };
    if (there(g_cars) > kMostCars || there(g_people) > kMostPeople) return g_count.crowded++, false;
    if (w.hoping) {
        if (goodPlace(w, w.hope, here, speed)) {
            if (ground(w.hope.at)) return w.road = w.hope, w.hoping = false, w.placed = true;
            if (VT_NOW() - w.since < 3000) return STREAMING::REQUEST_COLLISION_AT_COORD(w.hope.at), false;
            g_count.noGround++;
        }
        w.hoping = false;
    }
    const float farthest = farthestAt(speed);
    const std::vector<sp::gamemem::RoadPoint>& points = roadPoints(here, farthest);
    g_count.points = static_cast<int>(points.size());
    int asked = 0;  // of the game, about places
    for (int i = 0; i < 80 && asked < 30; i++) {
        const float turn = static_cast<float>(g_random.next() * 2 - 1) * (speed > 8 ? kPi * 0.6f : kPi);
        const float away = kNearest + static_cast<float>(g_random.next()) * (farthest - kNearest), h = facing + turn;
        Vector3 wish = {here.x - std::sin(h) * away, here.y + std::cos(h) * away, here.z};
        alignas(16) Vector3 node = {};
        if (!points.empty()) {
            const sp::gamemem::RoadPoint& p = points[std::min(static_cast<size_t>(g_random.next() * static_cast<double>(points.size())), points.size() - 1)];
            if (std::fabs(p.z - here.z) > 120 || (speed > 8 && std::fabs(std::remainder(std::atan2(here.x - p.x, p.y - here.y) - facing, 2 * kPi)) > kPi * 0.6f)) continue;
            wish = {p.x, p.y, p.z};
            // First what costs little: whether it could be used at all
            if (anyNear(g_cars, wish, 10)) { g_count.taken++; continue; }
            asked++;
            if (inView(wish, apart(wish, here))) { g_count.seen++; continue; }
        } else if (asked++; anyNode && i % 2) {  // any road round there, not the nearest one to a point that may be in a field
            alignas(16) int id[4] = {};
            if (yes(vh::invoke<BOOL>(kRandomNode, wish, 90.0f, 0, TRUE, 0, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(id)))) wish = node;
        }
        alignas(16) float heading[4] = {};
        if (!yes(PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(wish, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(heading), 0, 3.0f, FALSE))) { g_count.noRoad++; continue; }
        Road road = {node, heading[0]};
        // the point is the middle of the road: to the right of it is its own lane
        road.at.x += std::cos(road.heading) * 2.5f, road.at.y += std::sin(road.heading) * 2.5f, road.at.z += 0.6f, road.at._w = 0;
        // Rather on its way towards the player, or most of them would never be seen
        if (asked < 20 && std::sin(road.heading) * (road.at.x - here.x) - std::cos(road.heading) * (road.at.y - here.y) < 0.2f * apart(road.at, here)) continue;
        if (!goodPlace(w, road, here, speed)) continue;
        if (ground(road.at)) return w.road = road, w.hoping = false, w.placed = true;
        if (!canLoad) g_count.noGround++;
        else if (!w.hoping) w.hope = road, w.since = VT_NOW(), w.hoping = true;  // unless one turns up where it is there already
    }
    if (w.hoping) STREAMING::REQUEST_COLLISION_AT_COORD(w.hope.at);
    return false;
}

void release(bool all = false) {
    bool any = false;
    for (Loaded& l : g_loaded)
        if (l.key && (all || VT_NOW() >= l.due)) vh::invoke<void>(kModelDone, l.key), l = {}, any = true;
    if (any) remember();
}
// VISE's spawnVehicle and spawnPed look for what they made with the functions that crash, up to 40 times while it is still being
// made. So under VISE the mod uses the calls they make it with, and waits until it is whole; real ViceHook hasn't those calls.
// nullptr: OUT is one of that model there. Otherwise LATE, if it isn't nullptr, watches for one that may still come.
constexpr uint64_t kCreate = 0x5649534543525631ull, kCreatePed = 0x5649534550454431ull;  // VISE::_CREATE_VEHICLE, _CREATE_PED: 1 taken, 0 busy, -1 refused
constexpr char kRefused[] = "the game refused to make it", kNotFree[] = "the place was no longer free";
Task<const char*> make(bool ped, uint64_t key, Vector3 at, float heading, Entity& out, Watch*& late) {
    out = {}, late = nullptr;
    const uint64_t create = ped ? kCreatePed : kCreate;
    if (!nativeExists(create)) {
        if (VT_VISE) co_return "this VISE can't make it safely";
        late = watch(key, at, heading, ped);
        const BOOL made = ped ? spawnPed(key, at, heading, &out) : spawnVehicle(key, at, heading, &out);
        out = sound(out), lookAgain();
        co_return made && out.valid() ? nullptr : "the game didn't make it in time";
    }
    Loaded* l = std::find_if(std::begin(g_loaded), std::end(g_loaded), [&](const Loaded& x) { return x.key == key; });
    const bool asked = l != std::end(g_loaded);  // and not let go of yet
    if (!asked) l = std::find_if(std::begin(g_loaded), std::end(g_loaded), [](const Loaded& x) { return !x.key; });
    if (l == std::end(g_loaded)) co_return "too many models are being loaded";
    const uint64_t began = VT_NOW();
    *l = {key, began + 12000};
    remember();
    if (!asked) vh::invoke<void>(kModelAsk, key, FALSE);
    while (!yes(vh::invoke<BOOL>(kModelThere, key))) {
        if (VT_NOW() - began > 5000) co_return "its model didn't load";
        co_await Pause{50};
    }
    for (;;) {
        if ((ped ? personNear(at, 10) || leftNear(g_people, at, 11) : carNear(at, 8) || leftNear(g_cars, at, 17)) || blocked(PLAYER::PLAYER_PED_ID())) co_return kNotFree;
        const int answer = vh::invoke<int>(create, key, at, heading);
        if (answer == 1) break;
        if (answer < 0) co_return kRefused;
        if (VT_NOW() - began > 6000) co_return "the game was too busy to make it";
        co_await Pause{0};
    }
    late = watch(key, at, heading, ped), late->busy = true;  // from here on it may come at any time, also after this mod is taken away
    for (const uint64_t since = VT_NOW(); VT_NOW() - since < 4000;) {
        co_await Pause{50};
        if (out = find(ped, at, ped ? 6.0f : 8.0f, key); out.valid() && modelOf(out) == key) co_return nullptr;
    }
    out = {}, late->busy = false;  // should it still come, checkWatches takes it away
    // Which of the two: it isn't there, or it is but the game can't be asked for it
    if (look(ped)) {
        const sp::gamemem::Thing* best = nullptr;
        float nearest = 30;
        for (const sp::gamemem::Thing& c : ped ? g_people : g_cars)
            if (const float d = std::hypot(c.x - at.x, c.y - at.y); c.placed && c.key == key && d < nearest) nearest = d, best = &c;
        if (best) detail("not found in time: one of that model is in the game's list %.1f m away, %s", nearest, best->skipped ? "one its search leaves out" : best->whole ? "whole" : "without all its parts");
        else detail("not found in time: none of that model is in the game's list within 30 m");
    }
    co_return "the game didn't make it in time";
}

// What the game's list says now about a vehicle that exists: the nearest of its model to where it is.
const sp::gamemem::Thing* listed(const Vehicle& car, uint64_t key) {
    if (!look(false)) return nullptr;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    const sp::gamemem::Thing* best = nullptr;
    float nearest = 3;
    for (const sp::gamemem::Thing& c : g_cars)
        if (const float d = std::hypot(c.x - at.x, c.y - at.y); !c.leaving && c.placed && c.key == key && d < nearest) nearest = d, best = &c;
    return best;
}
// Puts a special car's ready-made version on. Its code is the version itself. The game takes the part it goes on for granted, so it
// is only asked once that is there (one that goes meanwhile isn't asked about again, and CAR is nothing then); and on a car of another model it puts one of that model on, so which it has is read afterwards.
enum class Look { Good, Refused, NotReady };
// Waits up to a second for the vehicle to have that part, and with WANT that version of it. FALSE: not, or it is gone.
Task<bool> parted(Vehicle& car, uint64_t key, uint32_t want, uint32_t& has) {
    for (int i = 0; i < 11; i++) {
        if (i) co_await Pause{100};
        if (gone(car)) co_return false;
        const sp::gamemem::Thing* c = listed(car, key);
        if (!c || (!want && !(c->whole && c->dressable))) continue;
        has = c->dressable ? c->version : 0;
        if (!want || has == want) co_return true;
    }
    co_return false;
}
Task<Look> dress(Vehicle& car, const vt::Pick& what, const vt::Model& which) {
    if (!what.look) co_return Look::Good;
    static const bool can = nativeExists(kApplyReady) != FALSE;
    uint32_t before = 0, now = 0;
    if (!can || !co_await parted(car, which.key, 0, before)) {
        say("%s on %s: not ready for its look", what.name, which.name);
        co_return Look::NotReady;
    }
    vh::invoke<void>(kApplyReady, car, what.look);
    const bool good = co_await parted(car, which.key, what.look, now);
    if (!good && !car.valid()) {
        say("%s on %s: gone before its look was seen", what.name, which.name);
        co_return Look::NotReady;
    }
    say("%s on %s: look %08X %s (it came with %08X, has %08X)", what.name, which.name, what.look, good ? "put on" : "REFUSED", before, now);
    co_return good ? Look::Good : Look::Refused;
}

// Gives a place in g_out back that never got a vehicle, or takes away the one it has: not before the player's eyes, that waits;
// and if the player is in it, it is theirs.
void drop(Added& a) {
    if (a.car.valid() && playersOwn(a.car)) {
        letGoPed(a.driver), letGoCar(a.car);
    } else if (!gone(a.car) && yes(ENTITY::IS_ENTITY_ON_SCREEN(a.car))) {
        a.failed = a.ready = true;
        return remember();
    } else {
        remove(a.driver, true), remove(a.car, false);
    }
    g_state[a.which].out--;
    a = {};
    remember();
}

// Adds one of the list, from the place to the driver. SLOT is its own from the start, so that its kind isn't chosen too often.
Task<bool> add(Worker& w, Added& slot, int which) {
    const vt::Pick& what = kVehicles[which];
    const auto free = [] { return !blocked(PLAYER::PLAYER_PED_ID()); };
    for (const uint64_t until = VT_NOW() + 20000;;) {
        if (!free() || !wanted(what) || VT_NOW() > until) {
            if (VT_NOW() > until) g_count.noPlace++;
            w.hoping = false, drop(slot);
            co_return false;
        }
        if (findRoad(w, PLAYER::PLAYER_PED_ID())) break;
        co_await Pause{300};
    }
    w.job.making = true;
    const Road road = w.road;
    const vt::Model& model = kModels[slot.model];
    const auto own = std::find_if(std::begin(kOwn), std::end(kOwn), [&](const Own& o) { return o.key == model.key; }) - std::begin(kOwn);
    const auto keptNow = [&] { return own < kOwnCount && g_kept[own]; };
    const auto failed = [&](const char* why, uint64_t rest = 20000) {
        g_count.failed++;
        g_state[which].notBefore = VT_NOW() + rest;
        detail("%s: %s", what.name, why);
        w.placed = false, drop(slot);
        return false;
    };
    // The game may make none of a model that is kept off its roads. If so, it is let in for as long as one is being made
    if (g_needsLift && own < kOwnCount) {
        g_lift[own] = VT_NOW() + 8000;
        for (int i = 0; i < 20 && keptNow(); i++) co_await Pause{50};
    }
    const bool kept = keptNow();
    Vehicle car;
    Watch* late = nullptr;
    if (const char* no = co_await make(false, model.key, road.at, road.heading, car, late)) {
        if (kept && (late || !strcmp(no, kRefused))) g_needsLift = true, say("%s is kept off the road, and the game made none: next time it is let in meanwhile", model.name);
        co_return failed(no, kept ? 1000 : 20000);
    }
    if (!newCar(car, model.key, road.at, road.heading)) {
        late->busy = false;
        co_return failed("what came back wasn't a new one: left alone");
    }
    const bool ours = claim(car);
    slot.car = car, slot.since = slot.movedAt = VT_NOW();
    settle(late);
    // The game goes on during every wait: the car may be gone, taken, or a mission may have begun.
    const auto still = [&] { return !gone(slot.car) && !playersOwn(slot.car) && free(); };
    const char* why = nullptr;
    if (const Look look = co_await dress(slot.car, what, model); look == Look::NotReady) why = "it wasn't ready for its look";
    else if (!still()) why = "something happened to it before it had a driver";
    else if (look == Look::Refused) why = "its look was refused", g_state[which].broken = true;
    if (!why) {
        const Pool& pool = kPools[what.pool];
        const uint64_t person = kPeople[pool.first + std::min(static_cast<int>(g_random.next() * pool.count), pool.count - 1)];
        // Beside it, behind it or before it: wherever nobody is
        const float c = std::cos(road.heading), n = std::sin(road.heading);
        const Vector3 sides[] = {{road.at.x + c * 4, road.at.y + n * 4, road.at.z}, {road.at.x - c * 4, road.at.y - n * 4, road.at.z}, {road.at.x + n * 9, road.at.y - c * 9, road.at.z}, {road.at.x - n * 9, road.at.y + c * 9, road.at.z}};
        why = "somebody walked by";
        for (int i = 0; why && i < 24; i++) {
            if (i && i % 4 == 0) co_await Pause{500};
            if (!still()) { why = "something happened to it before it had a driver"; break; }
            const Vector3 side = sides[i % 4];
            if (personNear(side, 11) || leftNear(g_people, side, 11)) continue;
            Ped driver;
            if (const char* no = co_await make(true, person, side, road.heading, driver, late)) {
                if (!strcmp(no, kNotFree)) continue;
                why = "no driver";
                break;
            } else if (!newPed(driver, person, side, road.heading)) {
                late->busy = false, why = "the driver that came back wasn't a new one: left alone";
                break;
            } else {
                claim(driver), slot.driver = driver, slot.person = person, settle(late), why = nullptr;
                ENTITY::SET_ENTITY_VISIBLE(driver, TRUE);  // as spawnPed does
            }
        }
        for (int i = 0; !why; i++) {
            if (!still() || gone(slot.driver)) why = "something happened before its driver sat down";
            else if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(slot.car, -1) == slot.driver) break;
            else if (i == 12) why = "the driver didn't sit down";
            else {
                PED::SET_PED_INTO_VEHICLE(slot.driver, slot.car, -1);
                co_await Pause{i ? 250u : 0u};
            }
        }
    }
    if (why) co_return failed(why);
    VEHICLE::SET_VEHICLE_ENGINE_ON(slot.car, TRUE, TRUE, FALSE);
    const float speed = what.pool == 4 ? 7.0f : what.pool == 5 ? 6.0f : ENTITY::GET_ENTITY_SPEED(PLAYER::PLAYER_PED_ID()) > 25 ? 25.0f : 17.0f;  // tractors and golf carts go slowly; beside a fast road the others keep up
    TASK::TASK_VEHICLE_DRIVE_WANDER(slot.driver, slot.car, speed, kDriveStyle, FALSE);
    PED::SET_PED_KEEP_TASK(slot.driver, TRUE);
    slot.ready = true, slot.movedAt = VT_NOW(), w.placed = false;
    g_count.made++;
    detail("added %s, %.0f m away at %.0f %.0f%s", what.name, apart(road.at, ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE)), road.at.x, road.at.y, ours ? "" : "; the game says it is not the mod's");
    co_return true;
}

void forget(Added& a) {
    g_state[a.which].out--;
    g_state[a.which].left = VT_NOW();
    a = {};
    remember();
}
// The player took it, or something happened to its driver: from now on it is a car like any other of the game's.
void handOver(Added& a) {
    letGoPed(a.driver), letGoCar(a.car);
    g_count.left++;
    forget(a);
}
// TRUE: it was deleted.
bool lookAfter(Added& a, const Ped& me) {
    if (a.which < 0 || !a.ready) return false;
    if (gone(a.car)) {
        say("%s: the game itself took it away, after %.0f s", kVehicles[a.which].name, (VT_NOW() - a.since) / 1000.0);
        g_count.vanished++;
        letGoPed(a.driver);
        return forget(a), false;
    }
    if (a.failed) {
        if (playersOwn(a.car)) return handOver(a), false;
        if (yes(ENTITY::IS_ENTITY_ON_SCREEN(a.car))) return false;
        remove(a.driver, true), remove(a.car, false);
        return forget(a), true;
    }
    const Vehicle my = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if ((my.valid() && my == a.car) || gone(a.driver) || yes(ENTITY::IS_ENTITY_DEAD(a.driver)) || VEHICLE::GET_PED_IN_VEHICLE_SEAT(a.car, -1) != a.driver) return handOver(a), false;
    const float d = apart(ENTITY::GET_ENTITY_COORDS(a.car, FALSE), ENTITY::GET_ENTITY_COORDS(me, FALSE));
    const uint64_t now = VT_NOW();
    if (ENTITY::GET_ENTITY_SPEED(a.car) > 0.5f) a.movedAt = now;
    const bool unseen = !yes(ENTITY::IS_ENTITY_ON_SCREEN(a.car));
    const float leave = g_busy ? kLeaveBusy : kLeave;
    const bool stuck = now - a.movedAt > 60000 && d > 60, old = now - a.since > 600000 && d > 200;
    const bool unwanted = d > 60 && (g_quiet || !wanted(kVehicles[a.which]));
    // Far behind: it drives on as one of the game's own, which takes those away itself. Deleting wasn't sure: some were still there
    // afterwards (seen in the game, 2026-12-24), and a car without its driver would be left standing on the road.
    if (unseen && d > leave && !g_quiet) {
        letGoPed(a.driver), letGoCar(a.car);
        g_count.gone++;
        return forget(a), false;
    }
    if (unseen && (d > leave || stuck || old || unwanted)) {
        if (playersOwn(a.car)) return handOver(a), false;  // it was the player's a moment ago
        remove(a.driver, true), remove(a.car, false);
        g_count.gone++;
        return forget(a), true;
    }
    return false;
}

// The settings' last row: puts one next to the player, without a driver, to look at it.
Task<bool> show(int index) {
    if (const char* why = blocked(PLAYER::PLAYER_PED_ID())) {
        say("not shown: %s", why);
        toast::show("FLIBZY's Total Traffic Controller: not now: it only works in free roam.");
        co_return false;
    }
    const vt::Pick* what = kVehicles;
    while (index >= what->firstModel + what->models) what++;
    const uint64_t key = kModels[index].key;
    if (!remove(g_shown, false)) letGoCar(g_shown);
    remember();
    co_await Pause{500};
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    const float h = ENTITY::GET_ENTITY_HEADING(PLAYER::PLAYER_PED_ID()), across = h + 1.5708f;
    const Vector3 at = {here.x - std::sin(h) * 9, here.y + std::cos(h) * 9, here.z + 0.6f};
    char text[200];
    Vehicle car;
    if (carNear(at, 5) || std::any_of(g_cars.begin(), g_cars.end(), [&](const sp::gamemem::Thing& c) { return c.key == key && std::hypot(c.x - at.x, c.y - at.y) < 15; })) {
        snprintf(text, sizeof text, "%s: another vehicle is too close. Look at an open spot and try again.", what->name);
    } else if (leftNear(g_cars, at, 17)) {  // often of the one shown before
        snprintf(text, sizeof text, "%s: move about 20 m away and try again.", what->name);
    } else {
        Watch* late = nullptr;
        if (co_await make(false, key, at, across, car, late) || !newCar(car, key, at, across)) {
            if (late) late->busy = false;
            snprintf(text, sizeof text, "%s: the game couldn't make it here", what->name);
        } else {
            claim(car);
            g_shown = car, g_shownKey = key;
            settle(late);
            const Look look = co_await dress(g_shown, *what, kModels[index]);
            snprintf(text, sizeof text, "%d of %d: %s (%s)%s", index + 1, kOurModels, what->name, kModels[index].name, look == Look::Good ? "" : look == Look::Refused ? ", its look was refused" : ", without its look: try again");
        }
    }
    say("shown: %s", text);
    toast::show(text);
    co_return true;
}

const KeroseneApiV1* g_menu = nullptr;  // Kerosene, while it has this mod's page
KeroItem g_items[Rows + 1] = {};  // the last: only the mod's
int g_page = 0;                         // ViceHook's page, for the menus that show those
void sync() {
    if (g_menu)
        for (int i = 0; i < Rows; i++)
            if (g_items[i]) g_menu->item_set_int(g_menu->context, g_items[i], g_amount[i]);
    if (g_menu && g_items[Rows]) g_menu->item_set_list(g_menu->context, g_items[Rows], g_only);
    for (int i = 0; i < kShownRows; i++)
        if (g_page) menuItemSet(g_page, i, g_amount[kShown[i]]);
    if (g_page) menuItemSet(g_page, kShownRows, g_only);
}

// Every native it can't do without. FALSE: this isn't the game version it knows.
bool complete() {
    constexpr uint64_t ids[] = {kCutscene, kFaded, 0x34DBCCABDC3002B3ull, 0x61E3F9C208A4F29Dull, 0x62CC82FFB7FEBD6Aull, 0x42E65B68B32C7387ull, 0xBE729DC69D64058Bull, 0xC9AB631CDA6A22BDull,
                                0x05D67639D16BE4A0ull, 0xEC63BA54940423B9ull, 0x8F49AC9944BF22DDull, 0xE5D157829F6B52FEull, 0x18AFB44582A4E077ull, 0x272487E09EC3EA2Aull, 0xC9BAE7E4AD0BA2FCull, 0x58807E9B3CC54789ull, 0x6DEF2C9A2589560Cull, 0xF4F4E615D069188Dull,
                                0x6F9A64F38E2B40A7ull, 0x3D4E6E6637D30DF7ull, 0xD1F0E9882BD42914ull, 0x6C660BB25792A0F9ull, 0x5ACC207E04945AEFull, 0x91D0AAF83DCF226Aull, 0x3465D18749B305EBull, 0xF043FD1068E2C789ull, 0xF7D1A79123E63D77ull};
    bool all = true;
    for (const uint64_t id : ids)
        if (!nativeExists(id)) say("missing native %016llX", id), all = false;
    return all;
}

// How many there are, for what the game is asked to make; and which of its own models there are too many of: with few kinds on, the
// game goes on with the one or two it happens to have loaded (seen in the game, 2026-12-24). Kept off for a while, others come.
void countAll(const Ped& me) {
    if (!look(false)) return;
    static uint64_t next = 0;
    int all = 0;
    for (const sp::gamemem::Thing& c : g_cars) all += !c.leaving;
    g_vehicles = all;
    if (VT_NOW() < next) return;
    next = VT_NOW() + 3000;
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    int levels[Rows], around[kOwnCount] = {}, off[Rows] = {};
    for (int i = 0; i < Rows; i++) levels[i] = g_level[i];
    const bool some = g_makes && !g_only && !g_paused && filling(levels) && !alone(levels);
    g_count.around = g_count.parked = 0;
    for (const sp::gamemem::Thing& c : g_cars) {
        if (!c.placed || c.leaving || std::hypot(c.x - p.x, c.y - p.y) > 300) continue;
        g_count.around++, g_count.parked += c.empty;
        if (c.empty) continue;
        for (int i = 0; some && i < kOwnCount; i++)
            if (kOwn[i].key == c.key) { around[i]++; break; }
    }
    for (int i = 0; i < kOwnCount; i++) {
        const int row = kOwn[i].row;
        bool on = false;  // any of its kinds
        for (int r = Everyday; r < Kinds; r++) on = on || (kindsOf(kOwn[i].key, row) >> r & 1 && levels[r] != Off);
        // supercars and classics: the game has too few for that
        g_tooMany[i] = some && on && row != Super && row != Classics && off[row] < 5 && around[i] >= (g_tooMany[i] ? 4 : 7);
        off[row] += g_tooMany[i];
    }
}

// ---------- What the game's traffic picks from ----------
Mixer g_mixer;
Streets g_streets;  // only the script's
Plan g_plan;        // what the lists are to be now
constexpr uint64_t kPatriot = Mixer::kThePatriot;
std::mutex g_mixLock;  // the script, and leave
bool g_mixEnded = false;
const Own* ownOf(uint64_t key) {
    const Own* o = std::find_if(std::begin(kOwn), std::end(kOwn), [&](const Own& x) { return x.key == key; });
    return o == std::end(kOwn) ? nullptr : o;
}
// Its kind; two of the mod's aren't in the list of the game's own. 0: none of either.
int rowOf(uint64_t key) {
    if (const Own* o = ownOf(key)) return o->row;
    for (const vt::Pick& v : kVehicles)
        if (!v.own && !v.look && kModels[v.firstModel].key == key) return v.row;
    return 0;
}
// The shops have no engine upgrades for the '92 Patriot, unlike for other vehicles. It gets the usual stages 1 to 4 there, as strong as the game has them; tuneUp puts a bit on top.
std::vector<sp::groups::Swap> g_engines;  // under g_mixLock
uint64_t g_enginesNext = 0;
int g_enginesTold = -1;
void engines(uint64_t now) {
    static const uint64_t like[] = {0x0BC314DB3E5FF14Full, 0x1798B68C10F9C5D6ull, 0x42DC813EB4C33611ull, 0x109C27150483CB0Full};  // sandkingxt, riata, kamacho, dorado
    if (g_paused) return void((sp::groups::takeBack(kPatriot, g_engines), g_enginesNext = 0));  // "Turn everything off"
    if (now < g_enginesNext) return;
    g_enginesNext = now + 5000;  // looked at again: the game could load its lists anew
    const auto found = sp::groups::offerEngine(kPatriot, like, std::size(like), g_engines);
    if (static_cast<int>(found) == g_enginesTold) return;
    g_enginesTold = static_cast<int>(found);
    static int lines = 0;
    if (lines++ >= 20) return;
    say("engine upgrades for the Patriot in the shops: %s", found == sp::groups::Offered::There ? "there" : found == sp::groups::Offered::Refused ? "could not be put in" : "the game's list isn't known yet");
}
void mix() {
    const std::unique_lock<std::mutex> lock(g_mixLock, std::try_to_lock);
    if (!lock || g_mixEnded) return;
    static uint64_t freeSince = 0, nudged = 0;
    static const uint32_t start = static_cast<uint32_t>(g_random.next() * 1e6);  // other cars in the same streets than the last time
    const uint64_t now = VT_NOW();
    if (!g_mixer.rowOf) {
        for (const vt::Pick& v : kVehicles)
            if (!v.own && !v.look && v.row != Custom) g_mixer.added[v.row].push_back({kModels[v.firstModel].key, vt::kWeight[v.rarity], v.areas});
        for (const Own& o : kOwn)
            for (int r = Everyday; r < Kinds && !o.police && !vt::special(o.key) && !addedPlain(o.key); r++)
                if (kindsOf(o.key, o.row) >> r & 1) g_mixer.own[r].push_back(o.key);
        for (const vt::AlsoOf& a : vt::kAlso) g_mixer.also[a.key] = a.kinds;
        for (const vt::StyleOf& s : vt::kStyles) g_mixer.styles[s.key] = s.style;
        g_mixer.rowOf = [](uint64_t key) { return rowOf(key); };
        g_mixer.told = [](const sp::groups::Group& group, bool fits) {
            static int lines = 0;
            std::string some;
            if (lines++ >= 150) return;
            for (size_t i = 0; i < group.all.size() && i < 6; i++) {
                const auto m = std::find_if(std::begin(kModels), std::end(kModels), [&](const vt::Model& x) { return x.key == group.all[i].key; });
                some += std::string(" ") + (m == std::end(kModels) ? "?" : m->name);
            }
            detail("group %08x: %d models, %s:%s", group.hash, static_cast<int>(group.all.size()), fits ? "fits" : "left alone", some.c_str());
        };
        // Not a Patriot where the game has its own: those are the military's
        g_mixer.asks = [](uint64_t key) { return key == kPatriot ? !g_mixer.theirs : ownOf(key) != nullptr; };
        g_mixer.police = [](uint64_t key) { const Own* o = ownOf(key); return o && o->police; };
    }
    sp::groups::open(sp::gamemem::base());
    engines(now);
    // In missions and the like the lists are the game's own; and a few seconds longer, as it may still be putting them together
    if (!g_free) freeSince = 0;
    else if (!freeSince) freeSince = now;
    int amounts[Rows];
    for (int i = 0; i < Rows; i++) amounts[i] = g_amount[i];
    const bool on = freeSince && now - freeSince >= 3000 && !g_paused;
    double fitting[Rows];
    g_mixer.here = g_here, g_mixer.country = kCountry, g_mixer.hood = g_hood, g_mixer.fitting(fitting), g_mixer.clock = start + static_cast<uint32_t>(now / 1000 % 0x7FFFFFFF);
    Plan plan = on ? planOf(amounts, g_only, fitting, g_patriots) : Plan{};
    plan.boost = g_streets.boost, g_plan = plan;
    g_mixer.asked = kPatriot;
    g_streets.tell(g_mixer);
    g_mixer.turn(plan);
    for (int i = 0; i < Rows; i++) g_addedIn[i] = plan.on && plan.usable[i] && g_mixer.changed() > 0;
    g_filled = plan.on && plan.filled && g_mixer.seen.fit > 0;
    // The game keeps the models it has while they are used. One that is in the lists no more is kept off for a second, and the game
    // chooses again there. One at a time, as each new model has to be loaded.
    if (now < nudged + 2000) return;
    if (g_mixer.others.empty()) return;
    const uint64_t key = g_mixer.others[std::min(static_cast<size_t>(g_random.next() * static_cast<double>(g_mixer.others.size())), g_mixer.others.size() - 1)];
    nudged = now;
    if (key == kPatriot) g_patriotNudge = std::max(g_patriotNudge, now + 1000), g_nudges++;
    else if (const Own* o = ownOf(key); o && !g_kept[o - kOwn]) g_nudge[o - kOwn] = now + 1000, g_nudges++;
}
// Now and then what is on the roads is looked at (see Streets): the lists follow, and what there is enough of is kept off for a while.
uint64_t bases();
void spread(const Ped& me) {
    static uint64_t next = 0;
    const uint64_t now = VT_NOW();
    if (!g_free || g_paused) return;  // everything is the game's: goes on afterwards from where it was
    if (now < next || !look(false)) return;
    next = now + 900;
    if (!g_mixer.rowOf) return;
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::vector<Streets::Car> cars;
    // Only whole ones: of the others it isn't known whether somebody drives them. Boats, trailers and the like the settings don't know
    for (const sp::gamemem::Thing& c : g_cars)
        if (c.placed && !c.leaving && c.whole && std::hypot(c.x - p.x, c.y - p.y) <= 300) cars.push_back({c.key, !c.empty});
    g_streets.look(now, cars, g_mixer, g_plan);
    for (int i = 0; i < kOwnCount; i++)
        if (g_streets.rests(kOwn[i].key, now)) g_nudge[i] = now + 4000;
    if (g_streets.rests(kPatriot, now) && !g_mixer.theirs && !(areasAt(kPlaces, kSpots, p.x, p.y) & bases())) g_patriotNudge = now + 4000;  // not where the game has its own: those are the military's
}
double g_mixing = 0, g_mixLongest = 0;  // ms, to see whether the mod itself is ever what makes the game hitch
int g_mixes = 0;
void timedMix() {
    LARGE_INTEGER began, ended, second;
    QueryPerformanceCounter(&began);
    mix();
    QueryPerformanceCounter(&ended), QueryPerformanceFrequency(&second);
    const double took = 1000.0 * static_cast<double>(ended.QuadPart - began.QuadPart) / static_cast<double>(second.QuadPart);
    g_mixes++, g_mixing += took, g_mixLongest = std::max(g_mixLongest, took);
}
void mixReport() {
    const Mixer::Seen& s = g_mixer.seen;
    int driven[Rows] = {}, parked[Rows] = {}, ours = 0;
    std::string which, text;
    for (const sp::gamemem::Thing& c : g_cars) {
        const int row = c.leaving || !c.placed ? 0 : rowOf(c.key);
        if (!row) continue;
        (c.empty ? parked : driven)[row]++;
        if (!addedPlain(c.key)) continue;
        ours++;
        for (const vt::Model& m : kModels)
            if (m.key == c.key && which.find(std::string(" ") + m.name) == std::string::npos) which += std::string(" ") + m.name;
    }
    detail("models of which there are enough: %d kept off now, %d times since the start", g_streets.resting(VT_NOW()), g_streets.begun);
    detail("the game's lists: %d slots, %d groups, %d of them may be changed, %d models put in, %d refused; %d slots still to change; asked to choose again %d times", s.slots, s.groups, s.fit, g_mixer.changed(), g_mixer.refused, s.stale, g_nudges);
    for (int r = Everyday; r < Kinds; r++)
        if (r != Custom) text += std::string(text.empty() ? "" : ", ") + kRowNames[r] + " (" + std::to_string(g_amount[r]) + ") " + std::to_string(driven[r]) + " + " + std::to_string(parked[r]);
    detail("in the game's list of vehicles by their main kind, driven + parked: %s", text.c_str());
    const char* most = "-";
    for (const vt::Model& m : kModels)
        if (m.key == g_streets.mostOf) most = m.name;
    std::string off;
    for (const Own& o : kOwn)
        if (g_streets.rests(o.key, VT_NOW()))
            for (const vt::Model& m : kModels)
                if (m.key == o.key) { off += std::string(" ") + m.name; break; }
    detail("on the roads within 300 m: %d of %d driven are the mod's, %.0f%% over the last minute, aimed at %.0f%% (lists %+.0f%%); %d different, most of one: %s %d; %d parked%s; enough for now of:%s", g_streets.ours, g_streets.all, 100 * g_streets.share, 100 * g_streets.aim, 100 * g_streets.boost,
        g_streets.kinds, most, g_streets.most, g_streets.parked, g_patriots ? "; Nothin' but Patriots" : "", off.empty() ? " none" : off.c_str());
    detail("of the mod's: %d:%s (neighborhood: %s, Additional %d, density %d)", ours, which.c_str(), kHoodNames[g_hood.load()], g_amount[Extra].load(), g_amount[All].load());
}

// ---------- The tracker of a civilian Patriot ----------
// Every ready-made version of the '92 Patriot has a tracker, the plain ones too (Kerosene's notes on the game's files). The mod brings
// the plain ones into the traffic, so theirs comes off, wherever it is (2026-12-25: "no trackers in them unless you're on a military base").
// Only on Goose Key, and with six stars those the military comes in, keep it: the game has no others of its own (the author has never seen one).
constexpr uint32_t kPlainLooks[] = {0xA2F424DE, 0xB432C75B, 0xC679EBE9, 0xD7CB8E8C, 0x557A8A04, 0x4838EF81, 0x7236437B, 0x64E028CF, 0x638D1B31};
constexpr uint32_t kTrackers[] = {0x8BC8BE8D, 0x3A402C7E, 0xBCD8A25F, 0x6CFDDD3E, 0x2147F71C, 0x499DEBEC};  // basic, integrated, advanced, military, two without a name
constexpr uint64_t kSoldiers[] = {0xB1CC8E679726D1D5ull, 0x9185302D97117259ull, 0x641ADC6A796205D2ull, 0xA3C66D204FEB8CCEull, 0x12CD96FF8452592Aull, 0x7C1609848CA49D85ull, 0xD69B14668E2B5676ull, 0xBE4BEFBBA7BE8A4Dull, 0x7836282484C64B0Bull, 0xEE7356B24682FB94ull, 0x9840711075AE2DD8ull, 0xE4FC08F0EA154ED0ull, 0x4A7B7AF98F05BE42ull, 0x3FDCA8BFD9F800AEull, 0x6CDD53B4F85A54FCull, 0x259E5332EA9FC78Aull};  // coast guard and navy
// COLORED: its paint is seen to. TAKENOFF: how often a tracker was. CLEAN: so long there was none
struct Truck { uint64_t id = 0, due = 0, colorDue = 0, tagDue = 0; int takenOff = 0, clean = 0, waits = 0, odd = 0, tries = 0, tagged = 0, lost = 0; bool colored = false, seen = false, army = false, atDoor = false, whole = false; uint32_t paint = 0; };
std::vector<Truck> g_trucks;
int g_noHandle = 0;

// OFTEN: of 44. "Needs WAY less black, white, and silver", "yellow is the most important", more greens too (2026-12-25)
constexpr struct { const char* name; int r, g, b, often; } kColors[] = {
    {"black", 15, 15, 18, 1}, {"white", 235, 235, 230, 1}, {"silver", 165, 168, 172, 1}, {"dark gray", 75, 78, 82, 1}, {"sand", 190, 170, 130, 1}, {"brown", 95, 60, 35, 1}, {"dark green", 30, 70, 40, 2},
    {"green", 50, 130, 60, 4}, {"lime", 150, 200, 50, 3}, {"teal", 30, 130, 130, 2}, {"light blue", 120, 175, 215, 2}, {"blue", 30, 85, 175, 3}, {"dark blue", 25, 40, 85, 1}, {"purple", 95, 50, 130, 2},
    {"pink", 225, 120, 165, 1}, {"burgundy", 90, 20, 35, 1}, {"red", 185, 25, 25, 3}, {"orange", 225, 105, 25, 3}, {"yellow", 235, 190, 35, 10}, {"bronze", 150, 110, 60, 1}};
constexpr uint64_t kInSlot = 0x5F92584040AFFA8Bull, kRgb = 0xCC9674C536710C5Cull;  // the part in a slot; a paint's color
constexpr uint32_t kFirstPaint = 0xFDB508CB;
uint32_t paintOn(const Vehicle& car) { return nativeExists(kInSlot) ? vh::invoke<uint32_t>(kInSlot, car, kFirstPaint) : 0; }
bool colorOf(uint32_t paint, int (&out)[3]) {
    alignas(16) int rgb[3][4] = {};
    if (!paint || paint == ~0u || !nativeExists(kRgb) || !yes(vh::invoke<BOOL>(kRgb, paint, reinterpret_cast<Any>(rgb[0]), reinterpret_cast<Any>(rgb[1]), reinterpret_cast<Any>(rgb[2])))) return false;
    for (int i = 0; i < 3; i++) out[i] = rgb[i][0];
    return std::all_of(out, out + 3, [](int v) { return v >= 0 && v <= 255; });
}
// Of the game's paints one for each color, the nearest; none for a color that none is near to. All of them are asked for their color, some each time: until
// that is done there are none. One that doesn't go on a Patriot is taken off the list, and the next nearest is it.
struct Known { uint32_t id; int rgb[3]; bool proven; int failed = 0; };
std::vector<Known> g_known;
size_t g_askedPaints = 0;
std::vector<int> g_bag;  // the colors still to come: each as often as it is to, before any comes again
bool paintsKnown() {
    if (g_askedPaints >= std::size(kPaints)) return true;
    for (int i = 0; i < 100 && g_askedPaints < std::size(kPaints); i++, g_askedPaints++)
        if (Known k{kPaints[g_askedPaints], {}, g_askedPaints < static_cast<size_t>(kProvenPaints)}; colorOf(k.id, k.rgb)) g_known.push_back(k);
    if (g_askedPaints < std::size(kPaints)) return false;
    // The same for all of them is no answer
    if (std::all_of(g_known.begin(), g_known.end(), [&](const Known& k) { return std::equal(k.rgb, k.rgb + 3, g_known[0].rgb); })) g_known.clear();
    detail("paints for the Patriots: %d of %d with a known color", static_cast<int>(g_known.size()), static_cast<int>(std::size(kPaints)));
    return true;
}
const Known* paintFor(int color) {
    const auto& c = kColors[color];
    const Known* best = nullptr;
    double nearest = 60;
    for (const Known& k : g_known) {
        const double d = std::sqrt((k.rgb[0] - c.r) * (k.rgb[0] - c.r) + (k.rgb[1] - c.g) * (k.rgb[1] - c.g) + (k.rgb[2] - c.b) * (k.rgb[2] - c.b)) + (k.proven ? 0 : 15);
        if (d < nearest) nearest = d, best = &k;
    }
    return best;
}
// The next color, -1: there is none
int nextColor() {
    if (g_bag.empty())
        for (int i = 0; i < static_cast<int>(std::size(kColors)); i++)
            if (paintFor(i)) g_bag.insert(g_bag.end(), static_cast<size_t>(kColors[i].often), i);
    if (g_bag.empty()) return -1;
    const size_t at = std::min(static_cast<size_t>(g_random.next() * static_cast<double>(g_bag.size())), g_bag.size() - 1);
    const int color = g_bag[at];
    g_bag.erase(g_bag.begin() + static_cast<std::ptrdiff_t>(at));
    return color;
}
// The game's handle for one of its list: from memory, or else asked for. Nothing if neither can be had now.
Vehicle vehicleOf(const sp::gamemem::Thing& c) {
    const auto same = [&](const Vehicle& car) { return exists(car) && modelOf(car) == c.key && apart(ENTITY::GET_ENTITY_COORDS(car, FALSE), {c.x, c.y, c.z}) <= 0.5f; };
    uint64_t half[2] = {};
    if (c.whole && sp::gamemem::handleOf(c, half)) {
        Entity e;
        e.a = half[0], e.b = half[1];
        if (e = sound(e); same(e)) return e;
    }
    const Vehicle car = find(false, {c.x, c.y, c.z}, 3, c.key);
    return same(car) ? car : Vehicle{};
}
uint64_t bases() {
    static const uint64_t bits = [] { for (size_t i = 0; i < std::size(kAreaNames); i++) if (!strcmp(kAreaNames[i], "Goose Key")) return 1ull << i; return 0ull; }();
    return bits;
}

// What keeps the shops from taking it (see groups.h)
constexpr uint32_t kHeavyTag = 0x8000;
constexpr size_t kHeavyWord = 3;
// Off that one Patriot. The game may put it back: then again, each time a little later
void untag(const sp::gamemem::Thing& c, Truck& t, uint64_t time) {
    if (time < t.tagDue) return;
    static int lines = 0, refusals = 0;
    uint32_t now[sp::gamemem::kTags] = {};
    const uintptr_t at = sp::gamemem::tagsAt(c, now);
    // Only what a Patriot has: anything else isn't its tags
    const bool known = at && (now[0] & 0x00801000) == 0x00801000 && (now[2] & 0x40020000) == 0x40020000;
    if (known && !(now[kHeavyWord] & kHeavyTag)) return;
    const bool done = known && sp::groups::untag(at + 4 * kHeavyWord, now[kHeavyWord], kHeavyTag);
    if (done) t.tagged++;
    t.tagDue = done && t.tagged < 4 ? 0 : time + (done ? std::min(60000ull, 1000ull << std::min(t.tagged - 4, 6)) : 5000);
    if (!done ? refusals++ < 20 : t.tagged == 1 ? lines++ < 60 : t.tagged == 4 && lines++ < 90)
        detail("a civilian Patriot %s: %08X %08X %08X %08X %08X", !at ? "whose tags aren't known stays a heavy vehicle for the shops" : !known ? "with other tags stays a heavy vehicle for the shops" : !done ? "whose tag can't be changed stays a heavy vehicle for the shops" : t.tagged == 1 ? "is no heavy vehicle for the shops now" : "gets its heavy tag back again and again", now[0], now[1], now[2], now[3], now[4]);
}
// A list of parts in the log, over as many lines as it takes
void sayParts(const char* what, const std::vector<uint32_t>& parts) {
    for (size_t i = 0; i < parts.size(); i += 32) {
        std::string some;
        for (size_t j = i; j < std::min(i + 32, parts.size()); j++) {
            char one[12];
            snprintf(one, sizeof one, " %08X", parts[j]), some += one;
        }
        detail("%s%s", what, some.c_str());
    }
}
// What the player finds at a Patriot when they stand at its door, for the log: whether it is locked, its window whole, a tracker on it
constexpr uint64_t kLock = 0xB0DB962C379802EBull, kWindow = 0xC1FA4ED3F186EF59ull, kStolen = 0x14E9193CDDCCA2CFull, kAlarm = 0xBADBA0A62170658Bull;
void atTheDoor(const sp::gamemem::Thing& c, const Vehicle& car, const std::vector<uint32_t>& parts, bool army) {
    const auto ask = [&](uint64_t id, auto... more) { return nativeExists(id) ? vh::invoke<int>(id, car, more...) : -1; };
    uint32_t tracker = 0;
    for (const uint32_t p : parts)
        if (std::find(std::begin(kTrackers), std::end(kTrackers), p) != std::end(kTrackers)) tracker = p;
    // Some can't be smashed (2026-12-25) and these numbers were the same at all of them: so more of them, and all its parts
    static int lines = 0;
    if (lines++ >= 80) return;
    detail("the player stands at a Patriot%s: lock %d, window whole %d, stolen %d, tracker %08X, %d parts", army ? " of the military" : "", ask(kLock), ask(kWindow, 0), ask(kStolen), tracker, static_cast<int>(parts.size()));
    uint32_t tags[sp::gamemem::kTags] = {};
    const bool tagged = sp::gamemem::tagsAt(c, tags) != 0;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    detail("  number %u at %.0f %.0f, look %08X, empty %d, windows %d %d %d, alarm %d, stands %.1f high, tags%s %08X %08X %08X %08X %08X", c.slot, at.x, at.y, c.version, c.empty, ask(kWindow, 1), ask(kWindow, 2), ask(kWindow, 3), ask(kAlarm), at.z, tagged ? "" : " not known", tags[0], tags[1], tags[2], tags[3], tags[4]);
    if (lines <= 40) sayParts("  its parts:", parts);
}
// And whether the player then did break in
void smashed(const Vehicle& car, uint32_t number) {
    static int lines = 0;
    if (lines++ < 80) detail("the window of Patriot number %u is broken now, lock %d", number, nativeExists(kLock) ? vh::invoke<int>(kLock, car) : -1);
}
// Which vehicle the player gets into, for the log: its model and look, so that one they speak of can be found
void intoWhat(const Vehicle& car) {
    static uint64_t last = 0;
    static int lines = 0;
    const uint64_t key = car.valid() ? modelOf(car) : 0;
    if (std::exchange(last, key) == key || rowOf(key) <= 0 || lines++ >= 60) return;  // no helicopters, boats and the like: nothing is asked of those
    const char* name = "?";
    for (const vt::Model& m : kModels)
        if (m.key == key) name = m.name;
    uint32_t look = 0;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    for (const sp::gamemem::Thing& c : g_cars)
        if (c.key == key && apart({c.x, c.y, c.z}, at) < 1) look = c.version;
    uint32_t parts[256];
    std::string all;
    for (int i = 0, n = std::min(getVehicleParts(car, parts, static_cast<int>(std::size(parts))), static_cast<int>(std::size(parts))); i < n && all.size() < 700; i++) {
        char one[12];
        snprintf(one, sizeof one, " %08X", parts[i]), all += one;
    }
    detail("the player is in: %s %016llX, look %08X, parts%s", name, key, look, all.c_str());
}
constexpr int kMilitaryStars = 6;
void untrack(const Ped& me) {
    static uint64_t next = 0;
    const uint64_t now = VT_NOW();
    if (now < next) return;
    next = now + 500;
    if (blocked(me) || !look(false)) return;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const Vehicle mine = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    intoWhat(mine);
    constexpr uint64_t kWanted = 0xF6740262543ACD06ull;  // GET_PLAYER_WANTED_LEVEL
    const bool hunted = nativeExists(kWanted) && vh::invoke<int>(kWanted, me) >= kMilitaryStars;
    const auto idOf = [](const sp::gamemem::Thing& c) { return static_cast<uint64_t>(c.slot) << 32 | (c.state & 0x7FFFFFF); };
    std::erase_if(g_trucks, [&](const Truck& t) { return std::none_of(g_cars.begin(), g_cars.end(), [&](const sp::gamemem::Thing& c) { return !c.leaving && idOf(c) == t.id; }); });
    // The nearest first
    std::vector<std::pair<float, const sp::gamemem::Thing*>> all;
    for (const sp::gamemem::Thing& c : g_cars)
        if (c.key == kPatriot && c.placed && !c.leaving && c.whole && c.dressable) all.push_back({apart({c.x, c.y, c.z}, here), &c});
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const bool people = hunted && !all.empty() && look(true);
    // How much is done in one turn: it is all in one frame. The parts of one are some 130 numbers to read
    int touched = 0, painted = 0, read = 0, cleared = 0, paints = -1;  // PAINTS: asked once a turn, many at a time
    static int changes = 0;
    for (const auto& [away, thing] : all) {
        const sp::gamemem::Thing& c = *thing;
        const uint64_t id = idOf(c);
        auto t = std::find_if(g_trucks.begin(), g_trucks.end(), [&](const Truck& x) { return x.id == id; });
        if (t == g_trucks.end()) g_trucks.push_back({id}), t = g_trucks.end() - 1;
        const bool plain = !c.version || std::find(std::begin(kPlainLooks), std::end(kPlainLooks), c.version) != std::end(kPlainLooks);
        // The military's: on Goose Key, or with six stars one in its look or with its people in it or near it
        bool army = (areasAt(kPlaces, kSpots, c.x, c.y) & bases()) != 0;
        if (!army && hunted) {
            army = !plain;
            bool unsure = !people;
            for (const sp::gamemem::Thing& m : g_people) {
                if (!people || army) break;
                if (m.leaving || (m.placed && std::hypot(m.x - c.x, m.y - c.y) > 150)) continue;
                army = std::find(std::begin(kSoldiers), std::end(kSoldiers), m.key) != std::end(kSoldiers);
                unsure = unsure || !m.placed || !m.key;
            }
            if (!army && unsure && t->waits++ < 6) continue;  // somebody who can't be read yet could be one: later
            if (!unsure) t->waits = 0;
        }
        if (std::exchange(t->army, army) != army && changes++ < 60) detail("a Patriot %s", army ? "of the military keeps its tracker" : "isn't the military's any more");
        t->seen = t->seen || army;
        std::vector<uint32_t> parts;
        const bool door = !mine.valid() && away <= 4 && !t->atDoor, looks = door || (!army && now >= t->due && read < 12 && (c.version || t->odd++));  // without a look: it may still be put together
        const bool known = looks && sp::gamemem::partsOf(c, parts);
        read += looks;
        Vehicle car;
        const auto handle = [&] { return car.valid() || ((touched++ < 12) && (car = vehicleOf(c)).valid() && (t->lost = 0, true)) || (g_noHandle++, t->lost++, t->due = t->colorDue = now + 1000ull * std::min(t->lost, 8), false); };
        if (door) {
            if (handle()) t->atDoor = true, t->whole = nativeExists(kWindow) && yes(vh::invoke<BOOL>(kWindow, car, 0)), atTheDoor(c, car, parts, army);
        } else if (away > 8) t->atDoor = false;
        else if (t->atDoor && t->whole && handle() && !yes(vh::invoke<BOOL>(kWindow, car, 0))) t->whole = false, smashed(car, c.slot);
        if (army) continue;
        untag(c, *t, now);
        // The tracker, wherever it is and at once. It is looked for again and again, as the game may put it back; each time a little later
        const auto trackerIn = [&] { return std::any_of(parts.begin(), parts.end(), [](uint32_t p) { return std::find(std::begin(kTrackers), std::end(kTrackers), p) != std::end(kTrackers); }); };
        if (looks && now >= t->due && (!known || trackerIn())) {
            if (cleared >= 5 || touched >= 12 || !handle()) continue;
            cleared++;  // the others half a second later
            if (!known) {
                uint32_t some[256];
                const int n = getVehicleParts(car, some, static_cast<int>(std::size(some)));
                parts.assign(some, some + std::clamp(n, 0, static_cast<int>(std::size(some))));
            }
            int found = 0, off = 0;
            for (const uint32_t p : parts)
                if (std::find(std::begin(kTrackers), std::end(kTrackers), p) != std::end(kTrackers)) found++, off += removeVehiclePart(car, p) != FALSE;
            if (found) {
                t->takenOff++, t->clean = 0, t->due = t->takenOff < 4 ? now : now + std::min(60000ull, 1000ull << std::min(t->takenOff - 4, 6));
                if (t->takenOff <= 4) detail("a civilian Patriot %.0f m away (look %08X): %d of %d trackers taken off%s", away, c.version, off, found, t->takenOff == 4 ? "; it keeps coming back" : "");
            } else t->due = now + 2000;
        }
        if (known && !trackerIn()) t->clean++, t->due = std::max(t->due, now + (t->clean < 2 ? 0 : std::max<uint64_t>(6000, 60 * all.size())));  // then now and then
        if (known && !trackerIn() && t->clean == 2 && t->takenOff && t->takenOff < 4) detail("a civilian Patriot has no tracker now");
        // Its color, apart from that
        if (t->colored || now < t->colorDue || painted >= 6 || touched >= 12) continue;
        if (!plain) { t->colored = true; continue; }
        if (!c.version && t->odd < 2) continue;  // it may get its look a moment later
        t->colorDue = now + 1000;
        if (!handle()) continue;
        const bool taken = playersOwn(car);
        if (taken && !t->paint) { t->colored = true; continue; }  // theirs: its color stays
        if (!std::exchange(t->seen, true)) {
            int rgb[3] = {};
            const uint32_t paint = paintOn(car);
            const bool sure = colorOf(paint, rgb);
            detail("a civilian Patriot, look %08X, %d parts, paint %08X%s: %d %d %d", c.version, static_cast<int>(parts.size()), paint, sure ? "" : " (color not known)", rgb[0], rgb[1], rgb[2]);
        }
        if (t->paint) {
            painted++;
            const uint32_t put = std::exchange(t->paint, 0);
            t->colored = paintOn(car) == put;
            detail("its color %s", t->colored ? "is on" : "did NOT stay on");
            if (!t->colored) {  // it may be hanging somewhere else on it. Twice, and it isn't one for this vehicle
                if (!known) sp::gamemem::partsOf(c, parts);
                if (std::find(parts.begin(), parts.end(), put) != parts.end()) removeVehiclePart(car, put);
                std::erase_if(g_known, [&](Known& k) { return k.id == put && ++k.failed >= 2; });
                t->colored = taken || ++t->tries >= 4;
            }
        } else if ((paints < 0 ? paints = paintsKnown() : paints) && (away > 40 || !yes(ENTITY::IS_ENTITY_ON_SCREEN(car)))) {
            // Another color, unless the player would see it change: then once they look away
            painted++;
            const int color = nextColor();
            const Known* const paint = color < 0 ? nullptr : paintFor(color);
            if (!paint || paint->id == paintOn(car)) t->colored = true;
            else if (addVehiclePart(car, paint->id)) t->paint = paint->id, detail("it gets another color: %s %d/%d/%d", kColors[color].name, paint->rgb[0], paint->rgb[1], paint->rgb[2]);
            else t->colored = ++t->tries >= 4;
        } else t->colorDue = now;
    }
}

double g_untrackLongest = 0;
void timedUntrack(const Ped& me) {
    LARGE_INTEGER began, ended, second;
    QueryPerformanceCounter(&began);
    untrack(me);
    QueryPerformanceCounter(&ended), QueryPerformanceFrequency(&second);
    g_untrackLongest = std::max(g_untrackLongest, 1000.0 * static_cast<double>(ended.QuadPart - began.QuadPart) / static_cast<double>(second.QuadPart));
}

void main() {
    load();
    if (!complete()) {
        say("not the game version it knows: it adds nothing");
        toast::loaded(MOD_VERSION, "It doesn't know this game version, so it adds nothing.");
        for (;;) WAIT(1000), saveIfDue();
    }
    sp::gamemem::open();
    uint64_t openAgain = VT_NOW() + 3000;
    int opens = 1;
    g_ready = true;
    LARGE_INTEGER seed;
    QueryPerformanceCounter(&seed);
    // Stirred well: started from two clock readings close together, the first numbers would be nearly the same
    uint64_t start = static_cast<uint64_t>(seed.QuadPart) + 0x9E3779B97F4A7C15ull;
    start = (start ^ start >> 30) * 0xBF58476D1CE4E5B9ull, start = (start ^ start >> 27) * 0x94D049BB133111EBull;
    g_random = Random(start ^ start >> 31);
    lookAgain();
    say("%s started, %d vehicles", MOD_VERSION, kOurs);
    uint64_t mixAt = 0, roll = VT_NOW() + 15000, report = VT_NOW() + 120000, count = 0;
    const char* lastWhy = "-";
    bool cleared = false;
    unsigned edits = g_edits;
    uint64_t editedAt = 0, area = 0, areaSince = 0, hoodSince = 0;
    int hood = HoodAny;
    g_noteRead = false;
    bool told = false;
    for (int turn = 0;; turn++) {
        const auto making = [] { return std::any_of(std::begin(g_workers), std::end(g_workers), [](const Worker& w) { return w.job.running() && w.job.making; }); };
        WAIT(making() ? 100 : 150);
        static Meter meter;
        if (char text[140]; meter.due("a turn of the traffic", text, sizeof text)) detail("%s", text);
        const Meter::Turn timed(meter);
        lookAgain();
        if (std::exchange(edits, g_edits.load()) != edits) editedAt = VT_NOW();
        if (VT_NOW() >= editedAt + 1000) saveIfDue();
        if (g_syncDue.exchange(false)) sync();
        if (VT_NOW() >= mixAt) mixAt = VT_NOW() + 500, timedMix();  // also without a player: while a save is loaded the lists are the game's own
        const Ped me = PLAYER::PLAYER_PED_ID();
        if (!exists(me)) continue;
        if (!std::exchange(cleared, true)) clearUp(), g_noteRead = true;
        if (!sp::gamemem::ready() && opens < 10 && VT_NOW() >= openAgain) sp::gamemem::open(), opens++, openAgain = VT_NOW() + 3000;  // Windows refuses now and then
        if (!told && (sp::gamemem::ready() || opens >= 10)) told = true, toast::loaded(MOD_VERSION, sp::gamemem::ready() ? nullptr : "It couldn't read the game's traffic, so it adds nothing.");
        checkWatches();
        checkDeleted();
        release();
        timedUntrack(me);
        if (turn % 6 == 0) story();
        if (playerIn(g_shown)) letGoCar(g_shown), remember();  // theirs now
        for (int i = 0; i < 5; i++)
            if (lookAfter(g_out[(5 * turn + i) % kMostAtOnce], me)) break;  // the others next time round: deleting many at once would be felt
        if (Worker& w = g_workers[kJobs]; !w.job.running())
            if (const int due = g_showDue.exchange(-1); due >= 0 && due < kOurModels) w.job.start(show(due)), w.job.making = true;
        for (Worker& w : g_workers) {
            if (!w.job.running() || VT_NOW() < w.job.due || (VT_HOLD && !w.job.making)) continue;
            w.job.go();
            if (!w.job.running()) w.placed = w.hoping = false;
        }
        const uint64_t now = VT_NOW();
        if (now >= count) {
            count = now + 1000, countAll(me), spread(me);
            const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            if (const uint64_t areas = areasAt(kPlaces, kSpots, p.x, p.y); std::exchange(area, areas) != areas) areaSince = now;
            if (now - areaSince >= 10000) g_here = area;
            if (const int h = hoodAt(kPlaces, kSpots, p.x, p.y); std::exchange(hood, h) != h) hoodSince = now;
            if (g_hood == HoodAny || now - hoodSince >= 10000) g_hood = hood;  // the first at once
        }
        if (now >= report) {
            report = now + 120000;
            if (detailed && look(false)) mixReport();
            const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            std::string areas;
            const uint64_t mask = areasAt(kPlaces, kSpots, p.x, p.y);
            for (int i = 0; i < static_cast<int>(std::size(kAreaNames)); i++)
                if (mask >> i & 1) areas += std::string(areas.empty() ? "" : ", ") + kAreaNames[i];
            detail("rolls %d picks %d made %d taken away %d handed over %d vanished %d late %d stayed %d failed %d; places refused: no road %d, too near or far %d, too high or low %d, in view %d, occupied %d, no ground %d, too crowded %d, given up %d; points of roads last time %d; not the mod's %d times; here: %s", g_count.rolls, g_count.picks, g_count.made,
                g_count.gone, g_count.left, g_count.vanished, g_count.late, g_count.stayed, g_count.failed, g_count.noRoad, g_count.distance, g_count.height, g_count.seen, g_count.taken, g_count.noGround, g_count.crowded, g_count.noPlace, g_count.points, g_count.notOurs, areas.empty() ? "none of its areas" : areas.c_str());
            for (const bool ped : {false, true}) {
                if (!look(ped)) continue;
                int there = 0, half = 0, unplaced = 0, type = -1;
                for (const sp::gamemem::Thing& c : ped ? g_people : g_cars) there += !c.leaving, half += c.placed && !c.whole && !c.leaving, unplaced += !c.placed, type = c.placed ? type : c.type;
                detail("%s: %d in the game's list, %d of them not whole, %d without a place yet (type of one: %d)", ped ? "people" : "vehicles", there, half, unplaced, type);
            }
            int kept = 0, sure = 0;
            for (int i = 0; i < kOwnCount; i++)
                if (g_kept[i]) kept++, sure += sp::gamemem::keptOut(kOwn[i].key) == 1;
            detail("the game's own: %d of %d models kept off the road, %d of them surely, %d given back by the game; %d vehicles within 300 m, %d of them with nobody in (Parked cars at %d)%s%s", kept, kOwnCount, sure, g_count.lifted, g_count.around, g_count.parked, g_amount[Parked].load(), g_only ? "; only the mod's" : "", g_paused ? "; paused" : "");
            detail("reading the lists: %d times, %.2f ms each, %.2f ms at most", g_count.looks, g_count.looks ? g_count.looking / g_count.looks : 0, g_count.longest);
            detail("changing the lists: %d times, %.2f ms each, %.2f ms at most; seeing to the Patriots: %.2f ms at most", g_mixes, g_mixes ? g_mixing / g_mixes : 0, g_mixLongest, std::exchange(g_untrackLongest, 0.0));
            g_mixes = 0, g_mixing = g_mixLongest = 0;
            g_count.looks = 0, g_count.looking = g_count.longest = 0;
            detail("couldn't ask the game for one: %d times because of one without a place, %d because of one not whole", g_count.unplaced, g_count.half);
        }
        if (now < roll || VT_HOLD) continue;
        roll = now + kRollEvery;
        const char* why = blocked(me);
        if (strcmp(why ? why : "", lastWhy)) detail("%s", why ? why : "free roam: the traffic can be changed"), lastWhy = why ? why : "";
        g_quiet = why != nullptr;
        if (why || !g_makes) { roll = now + 1000; continue; }
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Now n;
        n.areas = areasAt(kPlaces, kSpots, p.x, p.y) | (ENTITY::GET_ENTITY_SPEED(me) > 25 ? kHighways : 0);
        n.hour = CLOCK::GET_CLOCK_HOURS();
        n.time = now;
        for (int i = 0; i < Rows; i++) n.levels[i] = i == All && g_paused ? static_cast<int>(Off) : g_level[i].load();
        n.only = g_only, n.fill = filling(n.levels, n.only);
        const int every = rollEvery(n), most = every == kExtremeEvery ? kJobs : every == kRollEvery ? 1 : kJobs / 2;
        roll = now + every, g_busy = every != kRollEvery;
        const auto worker = std::find_if(g_workers, g_workers + most, [](const Worker& w) { return !w.job.running(); });
        const auto slot = std::find_if(std::begin(g_out), std::end(g_out), [](const Added& a) { return a.which < 0; });
        if (worker == g_workers + most || slot == std::end(g_out)) continue;
        g_count.rolls++;
        const double whether = g_random.next(), which = g_random.next();
        if (const int pick = choose(kVehicles, g_state, n, whether, which); pick >= 0) {
            g_count.picks++, g_state[pick].out++;
            *slot = {}, slot->which = pick, slot->model = kVehicles[pick].firstModel;
            worker->job.start(add(*worker, *slot, pick));
        }
    }
}

// ---------- The settings panel, and the game's own amount of traffic ----------
constexpr const char* kOffOn[] = {"Off", "On"}, *kOnlyName = "Only added cars", *kOnlyAbout = "Hides the game's own traffic, so only what this mod adds is left";

// The panel is used by the script loop and, while the game holds that in its pause menu, by VISE's drawing: whoever comes second is
// turned away (FALSE), it never waits. __finally and not a destructor: after an access violation those don't run.
std::recursive_mutex g_lock;
template <typename Body>
bool enter(Body&& body) {
    if (!g_lock.try_lock()) return false;
    __try {
        body();
    } __finally {
        g_lock.unlock();
    }
    return true;
}
// As enter, but waits a little: the script loop has the lock for well under a millisecond.
template <typename Body>
bool enterSoon(Body&& body) {
    for (int i = 0; i < 20; i++) {
        if (enter(body)) return true;
        Sleep(1);  // never on the script's thread: only the pause menu's and the unload's
    }
    return false;
}
double wallClock() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t), QueryPerformanceFrequency(&f);
    return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

std::atomic<bool> g_uiOn{false}, g_uiOff{false}, g_pausePage{false}, g_cancelDue{false};
std::atomic<double> g_lastBeat{0};              // of the script loop
double g_stillAt = 0, g_pauseClosed = 0, g_goesOn = 0;  // under the lock; g_goesOn: since when the script loop runs, or the page is open

void cancelIfDue() {
    if (g_cancelDue.exchange(false)) panel::close(panel::Why::Shutdown);
}
void uiBody(double dt, bool still) {
    if (g_uiOff) return;
    if (!g_uiOn) {
        if (still) return;
        load();
        g_uiOn = true;
        panel::begin(g_module);
    }
    cancelIfDue();
    if (!still && g_pausePage && wallClock() - g_goesOn > 1) {  // the pause menu has closed by itself, under the page
        say("the game goes on: its page in the pause menu has closed");
        panel::close(panel::Why::Shutdown);
        g_pausePage = false;
    }
    if (!still && g_openDue && !keroseneMenuOpen()) g_openDue = false, panel::open(false);
    panel::beat(dt, still);
}
// FALSE: it crashed in there. That would be the game's crash.
bool uiFrame(double dt, bool still) {
    __try {
        enter([&] { uiBody(dt, still); });
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void uiEnd() {
    __try {
        enterSoon([] {
            g_uiOff = true;
            if (g_uiOn.exchange(false)) panel::end();
        });
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool pauseOpen() {
    bool can = false;
    enterSoon([&] {
        if (!g_uiOn || g_uiOff) return;
        can = true, g_cancelDue = false;
        panel::close(panel::Why::Shutdown);
        panel::settle();  // the key that chose the row is still down
        panel::open(true);
        g_stillAt = g_goesOn = wallClock(), g_pauseClosed = 0;
    });
    if (can) g_pausePage = true;
    else say("the settings can't be opened from the pause menu now");
    return can;
}
void pauseCancel() {
    if (!g_pausePage.exchange(false)) return;
    g_cancelDue = true;  // done by the next frame if the lock isn't free now
    enterSoon([] { cancelIfDue(); });
    saveIfDue();  // the script loop, which does it otherwise, stands still
}
// Every frame VISE draws while the page is open. FALSE: it has closed.
bool pauseFrame() {
    if (!g_pausePage) return false;
    const double now = wallClock();
    bool good = true, going = true;
    enter([&] {
        if (g_uiOff) return void(going = false);
        if (now - g_lastBeat > 0.3) good = uiFrame(std::clamp(now - g_stillAt, 0.0, 0.25), true);  // else the script loop is alive and does it
        g_stillAt = now;
        if (panel::isOpen()) return;
        // Closed. The pause menu gets its keys back once those that closed it are up, or it would close too.
        if (g_pauseClosed == 0) g_pauseClosed = now;
        going = now - g_pauseClosed < (panel::closersHeld() ? 1.5 : 0.15);
    });
    if (!good) say("the settings panel crashed in the pause menu: closed");
    if (going && good) return true;
    pauseCancel();
    return false;
}

// Asked for again each frame, and only when the row isn't on Normal. The driving ones go by Traffic density, the parked ones by their own
// row and nothing else: each has its own multiplier and its own cap in the game. Near the end of the game's list, which has room for 700,
// it asks for less, little by little: of the driving ones, and only when that isn't enough of the parked ones too. In missions, whose own need room, neither gets more than twice as many.
// The parked ones' is a chance, for each parking place, when the game sets that up: a place already there stays as it is.
struct Amount {
    uint64_t cap, now;         // the most the game allows (1 unless told otherwise, and it stays: VISE's notes); and this frame's
    float full, room;          // so many in the list, and no more than Normal is asked for; with ROOM less, still all of it
    float allowed = 1, times = 1;
    int before = kUsual;
    bool can = false;          // the game has NOW
};
void askFor(Amount& a, int amount, float most, float seconds) {
    const float full = static_cast<float>(amount) / 100, cap = std::max(1.0f, full);
    if (cap != a.allowed && nativeExists(a.cap)) a.allowed = cap, vh::invoke<void>(a.cap, cap);
    float aim = full;
    if (amount > kUsual) aim = 1 + (std::min(full, most) - 1) * std::clamp((a.full - static_cast<float>(g_vehicles)) / a.room, 0.0f, 1.0f);
    const float step = seconds / 2;
    a.times = std::exchange(a.before, amount) != amount || amount <= kUsual ? aim : std::clamp(aim, a.times - step, a.times + step);
    if (amount != kUsual && (a.can || (a.can = nativeExists(a.now) != FALSE))) vh::invoke<void>(a.now, a.times);
}
void ownTraffic() {
    constexpr uint64_t kOnRoads = 0x48E24B3273B0167Dull;
    static Amount driving = {0xFA3FF61B2CBDA50Cull, 0x6F1E15F3E06E2BBBull, 600, 120}, parked = {0xE0650B81A99AC517ull, 0xC729E2B501205689ull, 620, 60};
    static const bool onRoads = nativeExists(kOnRoads) != FALSE;
    static uint64_t last = 0;
    const uint64_t now = VT_NOW();
    const float seconds = static_cast<float>(std::min<uint64_t>(now - std::exchange(last, now), 1000)) / 1000;
    const int amount = g_paused ? kUsual : g_patriots ? kMostAmount : g_amount[All].load();
    const float most = g_mission ? 2.0f : 100.0f;
    askFor(driving, amount, most, seconds);
    if (amount != kUsual && onRoads) vh::invoke<void>(kOnRoads, driving.times);
    askFor(parked, g_paused ? kUsual : g_patriots ? kMostAmount : g_amount[Parked].load(), most, seconds);
}

void onPageLevel(int, int item, int value, void*) { if (item >= 0 && item < kShownRows) set(kShown[item], value); }
void onPageOnly(int, int, int value, void*) { setOnly(value != 0); }
void onPagePanel(int, int, int, void*) { g_openDue = true; }
void onPageReset(int, int, int, void*) { reset(); }
// ViceHook's own menu pages: a menu that shows those has this mod's settings too.
void addPage() {
    load();
    const int page = menuPageAdd(g_module, MOD_NAME);
    if (page <= 0) return;
    for (int i = 0; i < kShownRows; i++) {
        VhMenuItem row = {};
        row.size = sizeof row, row.kind = VH_ITEM_SLIDER, row.label = kRowNames[kShown[i]], row.value = g_amount[kShown[i]], row.min = 0, row.max = kMostAmount, row.step = kStep, row.callback = onPageLevel;
        if (menuItemAdd(page, &row) != i) return;
    }
    VhMenuItem row = {};
    row.size = sizeof row, row.kind = VH_ITEM_CHOICE, row.label = kOnlyName, row.options = "Off\nOn", row.value = g_only, row.callback = onPageOnly;
    if (menuItemAdd(page, &row) != kShownRows) return;
    row = {};
    row.size = sizeof row, row.kind = VH_ITEM_ACTION, row.label = "Reset to default", row.callback = onPageReset;
    menuItemAdd(page, &row);
    row.label = "Open the settings panel", row.callback = onPagePanel;
    menuItemAdd(page, &row);
    g_page = page;
}

// ---------- What the shops' engine stages and transmissions do for a Patriot ----------
constexpr uint32_t kEngineStages[4][11] = {
    {0x1D07C02C, 0x1E8930A1, 0x71F2D7BB, 0x77B196AF, 0xA6445F6C, 0xAD4B8624, 0xB5A62D4F, 0xC0B22743, 0xD11FCC53, 0xE138DC3E, 0x13910C13},
    {0x1046941C, 0x202B6BE6, 0x84E1FD99, 0x86EB3522, 0x8824D259, 0xA06346E5, 0xA80762F2, 0xB2780ACF, 0xDF3A6888, 0xEFEB79A3, 0x21D5A89C},
    {0x04BF7D0E, 0x11EDCF6B, 0x194A586E, 0x2711E7F7, 0x55231E1C, 0x78871B1F, 0x93CC2DB7, 0xA4136F72, 0xBA45B69A, 0xC2FB98DA, 0xEAB2BA57},
    {0x05F7B77F, 0x2894C4FC, 0x2D588206, 0x659A0D44, 0x83FD8E1A, 0x86E837E1, 0xAF0083DC, 0xB46A82A2, 0xD4AA3C37, 0xEE815092, 0x390A5705},
};
int engineStage(const std::vector<uint32_t>& parts) {
    int stage = 0;
    for (int i = 0; i < 4; i++)
        for (const uint32_t id : kEngineStages[i])
            if (std::find(parts.begin(), parts.end(), id) != parts.end()) stage = i + 1;
    return stage;
}
constexpr uint32_t kTopGears = 0x20D4DD0A;
// 2026-12-27: "the extra speed boost should only apply to engine levels 3 and 4". Settled from their timed runs with transmission level 3: stage 3 with 0.40 makes
// 16.7 s, stage 4 with 0.72 14.9; the author wants 15.1 and settled on 0.62 (reckoned, not timed). So much of its own power on top: 0.40 is 1.40 times (stage 4 without any 18.6 s)
constexpr float kPowers[5] = {0, 0, 0, 0.40f, 0.62f};
float extraPower(const std::vector<uint32_t>& parts) { return kPowers[engineStage(parts)]; }
// The game's transmission level 3 is slower on a Patriot than level 2 (groups.h says why): it gets a gearbox with four gears. A truck gets it when it is put
// together, so it stays for as long as the mod runs, and is looked at again now and then: the game may load the records anew.
std::mutex g_gearsLock;  // leave() comes on another thread
std::vector<sp::groups::Swap> g_gears;
bool g_gearsEnded = false;
void gears(bool usual) {
    static uint64_t next = 0;
    static int told = -1;
    const std::unique_lock<std::mutex> lock(g_gearsLock, std::try_to_lock);
    if (!lock || (usual && VT_NOW() < next && VT_NOW() + 10000 >= next)) return;
    if (!usual || g_gearsEnded) return void((sp::groups::ownGears(g_gears), next = 0));
    next = VT_NOW() + 1000;
    const int now = sp::groups::bestGears(g_gears);
    if (static int failed = 0; now) failed = 0;
    else if (++failed > 5) next = VT_NOW() + 10000;  // not there at all: looking costs some ms each time
    if (std::exchange(told, now) != now) say("the Patriot's transmission level 3: %s", now ? "four gears" : "its own, as it isn't as expected");
}
// Two of the three lift kits put milder tires on than the Patriot comes with, which is why the shops' off-road score goes down with them (read in the running game,
// 2026-12-25); the highest one keeps its own. So with those two it gets the grip of its own tires back, a part of the game apart from how they look.
constexpr uint32_t kOwnGrip = 0x151AA2D5;
constexpr struct { uint32_t lift, grip; const char* name; } kMildKits[] = {{0x6A52D3B9, 0xA4066EE5, "Moderate"}, {0xDF853EA8, 0xCC136E67, "All-Terrain"}};
bool regrip(const Vehicle& car, const std::vector<uint32_t>& parts) {
    const auto on = [&](uint32_t id) { return std::find(parts.begin(), parts.end(), id) != parts.end(); };
    for (const auto& kit : kMildKits) {
        if (!on(kit.lift) || !on(kit.grip)) continue;
        // First the one, and once it is seen on it, off with the other: never without any
        const bool there = on(kOwnGrip), done = there ? removeVehiclePart(car, kit.grip) != FALSE : addVehiclePart(car, kOwnGrip) != FALSE;
        detail("the player's Patriot, %s lift kit: %s%s", kit.name, there ? "its milder tires' grip off" : "the grip of its own tires on", done ? "" : ": refused");
        return true;
    }
    return false;
}
// HELD: it has the extra power now. KNOWN: whether it is a Patriot
struct { Vehicle car; bool known = false, patriot = false, held = false; uint64_t readAt = 0; float times = 0, power = 0; int grips = 0, allGrips = 0, restore = 0; std::vector<uint32_t> parts; } g_drive;
struct { Vehicle car; uint64_t until = 0, next = 0; } g_leftBehind;  // still has it, as it couldn't be found at once
// Whether the one just left is still there, from memory: a story may have taken it away under the player, and then not even that may be asked of the game.
// POWER: gets its engine's, 0 if not known.
bool stillThere(const Vehicle& car, float* power = nullptr) {
    Things all;  // its own: this isn't the loop the other list belongs to
    if (!sp::gamemem::cars(all)) return false;
    const auto it = std::find_if(all.begin(), all.end(), [&](const sp::gamemem::Thing& c) {
        uint64_t half[2] = {};
        return c.key == kPatriot && !c.leaving && c.whole && sp::gamemem::handleOf(c, half) && half[0] == car.a && half[1] == car.b;
    });
    if (it != all.end() && power) *power = sp::gamemem::powerOf(*it);
    return it != all.end();
}
// Every frame: the game's extra power may last only that long
void tuneUp() {
    constexpr uint64_t kPower = 0xAD41E5E73182066Bull;  // SET_VEHICLE_CHEAT_POWER_INCREASE: so much of its own on top, 0 is none (read in the game, 2026-12-27: the pull is multiplied by 1 + it)
    static const bool can = nativeExists(kPower) != FALSE;
    // Only a Patriot needs it every frame: in anything else, ten times a second is enough to see the player get into one
    static uint64_t next = 0;
    if (const uint64_t at = VT_NOW(); !g_drive.patriot && !g_drive.held && !g_leftBehind.car.valid() && at < next && at + 1000 >= next) return;
    else next = at + 100;
    const auto power = [&](const Vehicle& on, float times) { if (can) vh::invoke<void>(kPower, on, times); };
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me) || yes(ENTITY::IS_ENTITY_DEAD(me)) || yes(DLC::GET_IS_LOADING_SCREEN_ACTIVE()) || yes(vh::invoke<BOOL>(kFaded)) || yes(vh::invoke<BOOL>(kCutscene))) return void(g_leftBehind.until = VT_NOW() + 5000);
    gears(!g_paused);
    const uint64_t now = VT_NOW();
    const Vehicle car = sound(PED::GET_VEHICLE_PED_IS_USING(me, FALSE));
    if (!(car == g_drive.car)) {
        if (g_drive.held) g_leftBehind = {g_drive.car, now + 5000, now};
        g_drive = {};
        g_drive.car = car;
    }
    if (g_leftBehind.car.valid() && g_leftBehind.car == car) g_drive.held = true;  // got back in: it still has it
    if (g_leftBehind.car.valid() && (g_leftBehind.car == car || now > g_leftBehind.until)) g_leftBehind = {};
    if (g_leftBehind.car.valid() && now >= g_leftBehind.next) {
        g_leftBehind.next = now + 250;
        if (stillThere(g_leftBehind.car)) power(g_leftBehind.car, 0), g_leftBehind = {};  // as the game has it
    }
    if (!car.valid()) return;
    if (!g_drive.known && now >= g_drive.readAt) {
        if (g_drive.known = exists(car); g_drive.known) g_drive.patriot = modelOf(car) == kPatriot;
        else g_drive.readAt = now + 1000;
    }
    if (!g_drive.patriot) return;
    if (now >= g_drive.readAt) {
        g_drive.readAt = now + 1000;
        uint32_t some[256];
        const int n = getVehicleParts(car, some, static_cast<int>(std::size(some)));
        if (n > 0) {
            std::vector<uint32_t> parts(some, some + std::min(n, static_cast<int>(std::size(some))));
            std::sort(parts.begin(), parts.end());
            // What a shop puts on and takes off, for the log: so the lift kits can be told apart
            static int lines = 0;
            if (!g_drive.parts.empty() && parts != g_drive.parts && lines++ < 200) {
                std::vector<uint32_t> on, off;
                std::set_difference(parts.begin(), parts.end(), g_drive.parts.begin(), g_drive.parts.end(), std::back_inserter(on));
                std::set_difference(g_drive.parts.begin(), g_drive.parts.end(), parts.begin(), parts.end(), std::back_inserter(off));
                sayParts("the player's Patriot, parts off:", off), sayParts("the player's Patriot, parts on:", on);
            }
            if (parts != g_drive.parts) g_drive.grips = 0;
            // By the player, and slowly: the grip shouldn't change in a fast bend
            const auto driven = [&] { const float speed = ENTITY::GET_ENTITY_SPEED(car); if (speed <= 3 || speed >= 12) return false;
                const bool mine = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == me;
                static bool told = false;
                if (!mine && !std::exchange(told, true)) say("somebody else drives the Patriot the player is in: its tires stay");
                return mine; };
            g_drive.parts = std::move(parts);
            // Had taking the milder one off left it without any, its own goes on again; only right after that, or it would go on top of tires the player chose
            const auto on = [&](uint32_t id) { return std::find(g_drive.parts.begin(), g_drive.parts.end(), id) != g_drive.parts.end(); };
            if (on(kOwnGrip) || std::any_of(std::begin(kMildKits), std::end(kMildKits), [&](const auto& kit) { return on(kit.grip); })) g_drive.restore = 0;
            else if (g_drive.restore > 0) g_drive.restore--, say("the player's Patriot was left without tire grip: its own %s", addVehiclePart(car, kOwnGrip) ? "put on again" : "refused");
            // Once it drives: a shop shows its kits by putting them on, and is left alone at that
            if (!g_paused && g_drive.grips < 3 && g_drive.allGrips < 20 && driven() && regrip(car, g_drive.parts)) g_drive.grips++, g_drive.allGrips++, g_drive.restore = on(kOwnGrip) ? 3 : 0;  // not for ever, should the game put it back
            float engine = 0;
            stillThere(car, &engine);
            const float times = extraPower(g_drive.parts);
            static int powers = 0;
            const float before = std::exchange(g_drive.times, times), had = std::exchange(g_drive.power, engine);
            if ((before != times || std::abs(had - engine) > 0.5f) && powers++ < 200)
                detail("the player's Patriot, engine %.1f: stage %d%s, %.2f times the power", engine, engineStage(g_drive.parts), on(kTopGears) ? ", transmission level 3" : "", 1 + times);
        }
    }
    // Once back to the game's own, and then nothing more is asked: another mod may set it
    if (g_drive.times != 0 && !g_paused) power(car, g_drive.times), g_drive.held = true;
    else if (std::exchange(g_drive.held, false)) power(car, 0);
}

void frames() {
    addPage();
    double last = wallClock(), crashes[3] = {-1000, -1000, -1000};
    for (;;) {
        static Meter meter;
        if (char text[140]; meter.due("a frame", text, sizeof text)) detail("%s", text);
        const double now = wallClock(), dt = std::clamp(now - last, 0.0, 1.0);
        if (dt > 0.3) enter([now] { g_goesOn = now; });
        last = now, g_lastBeat = now;
        {
        const Meter::Turn timed(meter);
        if (!uiFrame(dt, false)) {
            say("the settings panel crashed in this frame: the game goes on");
            crashes[0] = crashes[1], crashes[1] = crashes[2], crashes[2] = now;
            if (now - crashes[0] < 30) say("three crashes in 30 seconds: no settings panel until the game restarts"), uiEnd();
        }
        if (g_ready) ownTraffic(), control(), tuneUp();
        }
        WAIT(0);
    }
}

// Before the mod is reloaded or taken away. No natives: VISE refuses them here, so the next copy clears up (remember).
// What is in the game's lists is put back here: that asks the game for nothing.
void leave() {
    uiEnd(), saveIfDue();
    for (int i = 0; i < 50; i++) {
        if (const std::unique_lock<std::mutex> lock(g_gearsLock, std::try_to_lock); lock)
            if (g_gearsEnded = true, sp::groups::ownGears(g_gears); g_gears.empty()) break;
        Sleep(1);
    }
    for (int i = 0; i < 50; i++) {
        if (const std::unique_lock<std::mutex> lock(g_mixLock, std::try_to_lock); lock) return void((g_mixEnded = true, sp::groups::takeBack(kPatriot, g_engines), g_mixer.putBack([] { Sleep(1); })));
        Sleep(1);
    }
    say("the game's lists couldn't be put back: they are its own again once it is restarted");
}

}  // namespace
// Only on the script's thread, the panel sees to that.
bool keroseneMenuOpen() { return g_menu && (g_menu->get_state(g_menu->context) & KEROSENE_STATE_MENU_OPEN); }
void keroseneCapture(uint32_t what) {
    if (g_menu) g_menu->input_capture(g_menu->context, what);  // Kerosene also strips a pad the layer reads itself
}
void notify(const char* text) { toast::show(text); }
namespace {

// ---------- Kerosene's page, if Kerosene is there ----------
void KEROSENE_CALL onLevel(void* row, int32_t v) {
    const int i = static_cast<int>(reinterpret_cast<intptr_t>(row));
    set(i, v);
}
void KEROSENE_CALL onOnly(void*, int32_t v) { setOnly(v != 0); }
void KEROSENE_CALL onReset(void*) { reset(); }
void KEROSENE_CALL onPanel(void*) { g_openDue = true, notify("Close this menu to see the settings panel."); }
void KEROSENE_CALL onAllOff(void*, const KeroEventV1*) {
    g_paused = true;  // not saved: it goes on once a setting is changed, or the next time the game starts
    notify("FLIBZY's Total Traffic Controller is paused until you change one of its settings.");
}
void KEROSENE_CALL onPreview(void*, int32_t v) { g_preview = std::clamp(static_cast<int>(v) - 1, 0, kOurModels - 1); }
void KEROSENE_CALL onShow(void*) { g_showDue = g_preview.load(); }

}  // namespace
}  // namespace vt

KEROSENE_ADDON_MANIFEST(MOD_ID, MOD_NAME, MOD_VERSION, 3);

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;
    snprintf(out->id, sizeof out->id, "%s", MOD_ID);
    snprintf(out->name, sizeof out->name, "%s", MOD_NAME);
    snprintf(out->version, sizeof out->version, "%s", MOD_VERSION);
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* k) {
    using namespace vt;
    if (k->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(k, add_hotkey_row) || !KEROSENE_API_HAS(k, block_key)) return KEROSENE_UNSUPPORTED_ABI;
    load();
    void* x = k->context;
    const KeroMenu page = k->menu_create(x, MOD_NAME);
    if (!page) return KEROSENE_UNSUPPORTED_ABI;
    for (const int i : kShown)
        g_items[i] = k->add_int(x, page, kRowNames[i], kRowAbout[i], g_amount[i], 0, kMostAmount, kStep, "%d%%", onLevel, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    g_items[Rows] = k->add_list(x, page, kOnlyName, kOnlyAbout, kOffOn, 2, g_only, onOnly, nullptr);
    k->add_action(x, page, "Open the settings panel", "The mod's own, over the game: its keys are chosen there.", onPanel, nullptr);
    k->add_action(x, page, "Reset to default", "Every row back to Normal.", onReset, nullptr);
    k->add_header(x, page, "Testing");
    k->add_int(x, page, "Vehicle to look at", "The number of a vehicle of the list. Some special ones are only here, not in traffic.", g_preview + 1, 1, kOurModels, 1, "%d", onPreview, nullptr);
    k->add_action(x, page, "Put it in front of me", "Parked, without a driver.", onShow, nullptr);
    k->subscribe(x, KEROSENE_EVENT_EFFECTS_OFF, onAllOff, nullptr);
    g_menu = k;
    return KEROSENE_OK;
}
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) { vt::g_menu = nullptr; }

// What totaltrafficcontrollermenu.asi (pause/entry.cpp) asks, on any thread.
__declspec(dllexport) int __cdecl vice_traffic_pause_open() { return vt::pauseOpen(); }
__declspec(dllexport) int __cdecl vice_traffic_pause_frame() { return vt::pauseFrame(); }
__declspec(dllexport) int __cdecl vice_traffic_pause_cancel() { return vt::pauseCancel(), 1; }
__declspec(dllexport) int __cdecl vice_traffic_pause_pad() { return sp::gamemem::ready() && !(sp::gamemem::readMenus() & ~sp::gamemem::kPadMenu) ? 0 : vt::panel::listButtons(vt::g_pausePage || vt::overlay::shown()); }
}

#ifdef VT_TESTS
void testMain() { vt::main(); }
void testFrames() { vt::frames(); }
void testControl() { vt::control(), vt::tuneUp(); }
void testPause() { vt::g_paused = true; }
void testUiFrame(double dt) { vt::uiFrame(dt, false); }
void testMakes(bool on) { vt::g_makes = on; }
int testMixed() { return vt::g_mixer.changed(); }
void testLeave() {
    vt::leave();
    vt::g_mixEnded = vt::g_filled = false, vt::g_enginesNext = 0, vt::g_enginesTold = -1, vt::g_engines.clear(), vt::g_mixer.refused = 0;
    for (std::atomic<bool>& a : vt::g_addedIn) a = false;
    for (uint64_t& n : vt::g_nudge) n = 0;
    for (vt::Added& a : vt::g_out) a = {};  // as a file loaded anew
    for (vt::State& s : vt::g_state) s = {};
    for (vt::Watch& w : vt::g_watch) w = {};
    for (vt::Deleted& d : vt::g_deleted) d = {};
    for (vt::Loaded& l : vt::g_loaded) l = {};
    for (bool& k : vt::g_kept) k = false;
    vt::g_patriotKept = false, vt::g_patriotNudge = 0, vt::g_streets.clear(), vt::g_plan = {}, vt::g_trucks.clear(), vt::g_drive = {}, vt::g_leftBehind = {}, vt::g_gearsEnded = false, vt::g_gears.clear(),
    vt::g_noteRead = false, vt::g_controlAt = vt::g_checkAt = 0;
    for (vt::Worker& w : vt::g_workers) w.job.stop(), w = {};
    for (bool& b : vt::g_tooMany) b = false;
    for (uint64_t& l : vt::g_lift) l = 0;
    vt::g_needsLift = vt::g_busy = false, vt::g_vehicles = 0, vt::lookAgain();
    vt::g_shown = {}, vt::g_paused = false, vt::g_quiet = false, vt::g_uiOff = false;
}
#else
// DllMain only registers.
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID exiting) {
    if (reason == DLL_PROCESS_ATTACH) {
        vt::g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, vt::main);
        scriptRegisterAdditionalThread(module, vt::frames);
#ifndef VT_TESTS
        updater::attach(module, {"totaltrafficcontroller", MOD_NAME, MOD_VERSION});
#endif
        unloadHandlerRegister(module, vt::leave);
    } else if (reason == DLL_PROCESS_DETACH && !exiting) {
        scriptUnregister(module);
    }
    return TRUE;
}
#endif
