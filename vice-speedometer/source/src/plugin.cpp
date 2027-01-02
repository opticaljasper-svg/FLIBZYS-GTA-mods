// Speedometer: a dial over the game with speed, revs, gear, fuel, nitrous and distance.
//
//   - It runs by itself (host.h) in ViceHook's script loop: scriptMain. End opens the settings panel; the player can pick
//     another key. While the panel is open every control but driving is kept from the game. Otherwise it only reads.
//   - Kerosene isn't needed. If it's there, its addon entries (kerosene_addon_*) add a page with the same settings.
//   - ViceHook's own menu has a page that logs the readings.
//
// Natives are called only from the game's script thread.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <utility>

#include "app.h"
#ifndef VICEHOOK_BUILDING  // not in the tests
#include "updater.h"
#endif
#include "dial.h"
#include "gamemem.h"
#include "gearlink.h"
#include "mileage.h"
#include "cost.h"
#include "host.h"
#include "main.h"
#include "toast.h"
#include "overlay.h"
#include "pads.h"
#include "page.h"
#include "panel.h"

namespace sp {

App app;
Cost cost;
bool (*heldInWindows)(uint32_t) = [](uint32_t vk) { 
    DWORD process = 0;  // only with the game in front
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() && (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
};
std::recursive_mutex entryLock;
double (*wallClock)() = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };

const KeroseneApiV1* (*ownHost)() = host::table;

namespace {

HMODULE g_module;
bool g_gaveUp = false;                  // it crashed too often: off until the game restarts
std::atomic<bool> g_readSensors{false}; // the reserve page was used: the script loop does the reading
std::atomic<bool> g_togglePressed{false};
int g_ignoredKeys = 0;
KeyWatch g_openKey;
bool g_unheardSaid = false;
bool g_openDue = false;  // asked for on the page
Pick g_openPick = Pick::None;
bool g_padThere = false;
uint32_t g_padWas = 0;  // the buttons at the last tick

GearBox g_gears;
gearlink::Link g_link{false};
RevEstimate g_revs;
RevCheck g_revCheck;
Garage g_garage;  // what is known about this car, and the ones before
CarBook g_book;   // ... and about each model, kept in cars.txt
gamemem::Pose g_pose;
Mileage g_mileage;  // each car's distance, kept in mileage.txt
uint64_t g_yearOf = 0;
int g_year = 0;
double g_mileageIn = 0;
AxisSlide g_axis;
HideGate g_hide;
ShopWatch g_shops;
bool g_inShop = false, g_visits = false;  // at one; using it
ShopVisit g_visit;
std::string g_shopLogged;
int g_shopNotes = 0;
bool g_starting = false;  // a crash in the start leaves half a mod
double g_lastTick = 0;       // by wallClock
unsigned g_drawsAlone = 0;   // draws since then
std::string g_flags;         // as last logged
int g_flagLines = 0;
double g_flagLinesIn = 0;
LetGo g_letGo;
gamemem::Engine g_engine;    // from the game's memory
MemoryTrust g_trust;
Blinker g_left, g_right;
uint32_t g_menus = 0, g_menusTrusted = 0;  // the memory's menu flags now, and those that have read "no" while driving
bool g_cinema = false, g_cinemaTrusted = false, g_phoneTrusted = false, g_noticesTrusted = false, g_widgetOn = true;
int g_notices = -1;  // gamemem::readNotices
double g_widgetIn = 0;
std::string g_lights;         // as last logged
const char* g_whyLogged = nullptr;
int g_gearLogged = 99, g_typeLogged = -1, g_notes = 0;  // short notes in the log, to check 1.2 against the game
uint64_t g_modelAsked = 0, g_model = 0;
float g_fastest = 0;     // m/s, when the nitrous last fired
Battery g_battery;
Motor g_motor;
ParkingBrake g_brake;
float g_topMph = 0;      // the fastest this car should go, or has gone
bool g_newCar = false;  // the scale goes straight to this car's
bool g_dialShown = false, g_wasInVehicle = false, g_keyNoticeDue = false, g_gearsWereKnown = false;
constexpr float kWornEngine = 0.75f;  // of its health: below, the check engine lamp is lit. The game's own indicator turns orange about there
double g_time = 0, g_sampleIn = 0, g_sinceSample = 0, g_keyNameIn = 0, g_diagnosticsIn = 0;
unsigned g_synced = 0;

// most: metres that can wait for the next time
void saveMileage(double most) {
    g_mileageIn = 30;
    if (!g_mileage.needsSaving(most)) return;
    app.store.writeMileage(g_mileage.text());
    g_mileage.saved();
}

// Undoes everything the mod may be holding. Safe to call twice, from shutdown, "Turn Everything Off" and an unload.
void cleanUp(panel::Why why) {
    panel::close(why);
    app.diagnostics = false;
    g_togglePressed = g_openDue = false;
    app.store.saveSettings();
    app.store.saveOdometer();
    saveMileage(0);
}

void handleEvent(const KeroEventV1* e) {
    if (!app.api || !e) return;
    switch (e->type) {
    case KEROSENE_EVENT_MENU_OPENED: panel::close(panel::Why::MenuOpened); break;
    case KEROSENE_EVENT_PLAYER_DIED: panel::close(panel::Why::Died); break;
    case KEROSENE_EVENT_EFFECTS_OFF:
        cleanUp(panel::Why::EffectsOff);
        page::sync();
        break;
    case KEROSENE_EVENT_CLEAN_MODE_CHANGED:
        if (e->data && static_cast<const KeroCleanModeV1*>(e->data)->on) panel::close(panel::Why::CleanMode);
        break;
    case KEROSENE_EVENT_TELEPORTED: app.source.teleported(); break;
    case KEROSENE_EVENT_VEHICLE_ENTERED:
        if (e->data) {
            const auto* v = static_cast<const KeroVehicleEventV1*>(e->data);
            app.source.entered(v->vehicle, v->driver != 0);
        }
        break;
    case KEROSENE_EVENT_VEHICLE_EXITED: app.source.left(); break;
    default: break;
    }
}
void KEROSENE_CALL onEvent(void*, const KeroEventV1* e) {
    enter([e] { handleEvent(e); });
}

// A key only leaves a note: the tick does the work.
void KEROSENE_CALL onHotkey(void*, KeroHotkey hotkey, uint32_t event) {
    if (event != KEROSENE_HOTKEY_DOWN) return;
    if (hotkey == app.toggleKey) g_togglePressed = true;
}

KeroHotkey makeHotkey(const char* id, const char* name, const char* description, uint32_t key, uint32_t mods, uint32_t pad) {
    KeroHotkeyDescV1 d = {};
    d.size = sizeof d;
    d.id = id, d.name = name, d.description = description;
    d.key = key, d.mods = mods, d.pad = pad;
    d.callback = onHotkey;
    return app.menu ? app.menu->register_hotkey(app.menu->context, &d) : 0;
}
KeroHotkeyInfoV1 hotkeyInfo(KeroHotkey hotkey) {
    KeroHotkeyInfoV1 info = {};
    info.size = sizeof info;
    if (!hotkey || !app.menu || app.menu->hotkey_get_info(app.menu->context, hotkey, &info) != KEROSENE_OK) return {};
    return info;
}

// The player put a hotkey on a key that writes in the colour being typed: there it types and does nothing else.
bool isTyping(KeroHotkey hotkey) {
    const uint32_t key = hotkeyInfo(hotkey).key;
    return key && panel::typesWith(key);
}

// Whether Kerosene would give this key or these buttons to a hotkey: one is made with them and taken away again. It
// knows its own keys, the emulator's, Key Bindings and other addons' hotkeys. Without Kerosene nobody can say.
bool inputFree(uint32_t key, uint32_t mods, uint32_t pad) {
    const KeroHotkey h = makeHotkey("check", "Checking a Key", "Gone in a moment.", key, mods, pad);
    if (!h) return true;  // no room for one more: it can't say
    const KeroHotkeyInfoV1 got = hotkeyInfo(h);
    app.menu->hotkey_remove(app.menu->context, h);
    return got.key == key && got.pad == pad && (!key || got.mods == mods);
}

// The first run of 1.1: 1.0's key was a hotkey of Kerosene's, with the player's choice if they made one.
void takeOverKey() {
    const KeroHotkey old = makeHotkey("settings", "Open Vice Speedometer Settings", "Opens and closes the settings panel over the game.", kDefaultKey, 0, kDefaultPad);
    KeroHotkeyInfoV1 had = {};
    had.key = kDefaultKey, had.pad = kDefaultPad;
    if (old) had = hotkeyInfo(old), app.menu->hotkey_remove(app.menu->context, old);
    if (!twoButtons(static_cast<int>(had.pad))) had.pad = inputFree(0, 0, kDefaultPad) ? kDefaultPad : 0;
    app.store.setOpenKey(had.key, had.mods);
    app.store.setOpenPad(had.pad);
    app.store.setBound();
    g_keyNoticeDue = !had.key && !app.store.config().keyNotice && !inputFree(kDefaultKey, 0, 0);
}

// Opens and closes the panel with the player's key or buttons.
// Ctrl, Alt and Shift as Kerosene has them, but only those that are really down: leaving the game with Alt+Tab may leave one
// "held" there, and the panel's key would do nothing from then on.
uint32_t modifiersHeld() {
    uint32_t held = app.api->key_modifiers(app.api->context);
    if (held & KEROSENE_MOD_CTRL && !heldInWindows(VK_CONTROL)) held &= ~static_cast<uint32_t>(KEROSENE_MOD_CTRL);
    if (held & KEROSENE_MOD_ALT && !heldInWindows(VK_MENU)) held &= ~static_cast<uint32_t>(KEROSENE_MOD_ALT);
    if (held & KEROSENE_MOD_SHIFT && !heldInWindows(VK_SHIFT)) held &= ~static_cast<uint32_t>(KEROSENE_MOD_SHIFT);
    return held;
}
// The key was pressed and nothing opened: the log says why, a few times a session.
void sayIgnored(const char* why) {
    if (g_ignoredKeys >= 20) return;
    g_ignoredKeys++;
    char line[120];
    snprintf(line, sizeof line, "the settings key was pressed, but nothing opened: %s", why);
    logText(line);
}

void watchOpeners(bool menuOpen, bool clean) {
    const KeroseneApiV1* k = app.api;
    Config c = app.store.config();
    // Neither a key nor buttons, and no Kerosene page either: End, or nothing would ever open it again.
    if (!app.menu && !c.openKey && !(c.openPad && c.padShortcut)) c.openKey = kDefaultKey, c.openMods = 0;
    KeroPadStateV1 pad = {};
    pad.size = sizeof pad;
    const bool there = k->pad_state(k->context, &pad) == KEROSENE_OK && pad.connected;
    const uint32_t now = there ? pad.buttons : 0, was = g_padThere ? g_padWas : now, two = c.padShortcut ? static_cast<uint32_t>(c.openPad) : 0;
    g_padThere = there, g_padWas = now;
    const uint32_t told = c.openKey ? k->key_state(k->context, static_cast<uint32_t>(c.openKey)) : 0;
    // The mod's own reading asks Windows already.
    const bool hit = app.api != app.menu ? (told & KEROSENE_INPUT_PRESSED) != 0
                                         : g_openKey.update(told & KEROSENE_INPUT_DOWN, told & KEROSENE_INPUT_PRESSED, c.openKey && heldInWindows(static_cast<uint32_t>(c.openKey)));
    if (g_openKey.unheard() && !std::exchange(g_unheardSaid, true)) logText("the settings key: only Windows sees it. It works all the same");
    if (menuOpen) {
        if (hit) sayIgnored("Kerosene's menu is open");
        return;
    }
    bool pressed = pressedTogether(two, now, was);
    // Both are buttons the panel is moved with: in there they do that, and B or Close closes it.
    if (panel::isOpen() && !(two & ~static_cast<uint32_t>(kPanelButtons))) pressed = false;
    const uint32_t key = static_cast<uint32_t>(c.openKey), mods = static_cast<uint32_t>(c.openMods), held = modifiersHeld();
    bool byKey = false;
    // As Kerosene's hotkeys: Shift may be down as well, for who sprints
    if (key && (held & mods) == mods && !(held & ~(mods | KEROSENE_MOD_SHIFT))) {
        if (hit && !panel::typesWith(key)) pressed = byKey = true;
        k->block_key(k->context, key);
    } else if (hit) {
        sayIgnored("other keys (Ctrl, Alt or Shift) are held, or missing");
    }
    if (g_openDue && !clean) {
        g_openDue = false;
        panel::open();
        if (g_openPick != Pick::None) panel::pick(g_openPick);
    } else if (pressed && panel::busy()) {
        if (byKey) sayIgnored("the panel is waiting for a button or key");
    } else if (pressed) {
        logText(byKey ? "the settings key" : "the controller combo");
        if (panel::isOpen()) panel::close(panel::Why::Key);
        else if (!clean) panel::open();
        else sayIgnored("Kerosene's clean recording is on (F3)");
    }
}

// Which keys and pad buttons are down, and whether the player has the accelerator to the floor (W or the right trigger,
// the game's defaults: with others, a rev limit is only learnt from its flat top).
struct Controls {
    LetGo::Down down{};
    bool fullThrottle = false;
    float gas = 0, brake = 0;  // 0 to 1
};
Controls readControls(bool all) {
    const KeroseneApiV1* k = app.api;
    Controls c;
    KeroPadStateV1 pad = {};
    pad.size = sizeof pad;
    if (k->pad_state(k->context, &pad) == KEROSENE_OK && pad.connected) {
        c.down[8] = pad.buttons;
        c.fullThrottle = pad.right_trigger >= 0.9f;
        c.gas = inRange(pad.right_trigger, 0, 1) ? pad.right_trigger : 0, c.brake = inRange(pad.left_trigger, 0, 1) ? pad.left_trigger : 0;
    }
    if (k->key_state(k->context, 'W') & KEROSENE_INPUT_DOWN) c.gas = 1;
    if (k->key_state(k->context, 'S') & KEROSENE_INPUT_DOWN) c.brake = 1;
    c.fullThrottle = c.fullThrottle || (k->key_state(k->context, 'W') & KEROSENE_INPUT_DOWN);
    for (uint32_t vk = 1; all && vk < 255; vk++)
        if (k->key_state(k->context, vk) & KEROSENE_INPUT_DOWN) c.down[vk / 32] |= 1u << (vk % 32);
    return c;
}

void remember() {
    const Car& car = g_garage.now();
    if (!car.model) return;  // no sure id: kept for this session only
    g_book.put(car.model, {car.limit.limit(), car.nitrous.burnSeconds()});
    app.store.writeCars(g_book.text());
}

// The real revs teach the limit and the gears; the nitrous, how long it lasts.
void learn(double dt, bool panelOpen) {
    const Reading& r = app.reading;
    Car& car = g_garage.now();
    const bool fitted = r.nosKnown && r.nosFitted, firing = r.firingKnown && r.firing;
    // Which key is let go tells whether the player stopped the nitrous: from before it fires. Not with a controller in the hands
    if (KeroPadStateV1 pad = {}; fitted && r.driver) {
        pad.size = sizeof pad;
        if (app.api->pad_state(app.api->context, &pad) != KEROSENE_OK || !pad.connected || !pad.in_use) host::watchKeys();
    }
    const Controls controls = readControls(fitted && r.driver && !panelOpen);
    bool learnt = false;
    if (g_revCheck.accepted() && !r.frozen && !r.jumped) {
        learnt = r.engineOn && car.limit.feed(dt, r.rawRpm, r.speed, firing, controls.fullThrottle && r.driver && !panelOpen);
        if (learnt) {
            char line[96];
            snprintf(line, sizeof line, "learnt this car's rev limit: %.0f, the dial goes to %.0f", car.limit.limit(), axisFor(car.limit.limit()).top);
            logText(line);
        }
        car.ratios.specs(r.gears, r.topMph, car.limit.limit());
        if (r.speed < 0.5f) car.ratios.stopped();
        else car.ratios.update(dt, r.rawRpm, r.speed, r.forwardKnown && r.forward > 0.97f * r.speed);
    } else {
        car.ratios.jumped();
    }
    bool taught = car.nitrous.update(dt, fitted, firing);
    g_fastest = firing ? r.speed : g_fastest;
    const bool calm = r.driver && r.engineOn && !panelOpen && !r.jumped && r.speed > 5 && r.speed > 0.9f * g_fastest;
    if (g_letGo.update(dt, firing, controls.down, calm)) {
        logText("nitrous ran out by itself");
        taught = car.nitrous.ranOut() || taught;
    }
    if (taught) {
        char line[80];
        snprintf(line, sizeof line, "learnt how long this car's nitrous lasts: %.1f s", car.nitrous.burnSeconds());
        logText(line);
        learnt = true;
    }
    if (learnt) remember();
}

// Another vehicle, or the same one once its model is known.
void useCar(const Reading& r) {
    g_garage.enter(r.vehicle[0], r.vehicle[1], r.model, g_book.find(r.model));
    g_garage.now().ratios.specs(r.gears, r.topMph, g_garage.now().limit.limit());
}

// From the readings to what the dial shows.
void updateView(double dt) {
    const Reading& r = app.reading;
    DialView v;
    v.kind = road(app.store.config()) ? Kind::Car : app.store.config().kind;
    const bool hours = isCraft(app.store.config().in());
    if (!gamemem::ready() || g_mileage.lost()) v.metres = hours ? -1 : app.store.metres();
    else v.metres = g_mileage.has() && g_mileage.hours() == hours ? g_mileage.metres() : -1;
    float rpm = 0, limit = 0;
    double lag = 0.055, slide = 0.8;
    Axis axis;
    app.rpmReal = app.gearReal = false;
    if (r.inVehicle) {
        v.mph = r.speed * kMpsToMph;
        g_topMph = std::max({g_newCar ? 0 : g_topMph, r.topKnown ? r.topMph * 1.03f : 0, std::min(v.mph, 2000.0f)});
        v.topMph = r.topKnown || g_topMph > 150 ? g_topMph : 150;
        v.gear = g_gears.gear();
        rpm = g_revs.update(dt, g_time, g_gears, v.mph, r.engineOn);
        app.rpmReal = g_revCheck.accepted();
        Car& car = g_garage.now();
        limit = limitFrom(car.limit.limit(), g_engine.maxRpm, g_engine.revsKnown && g_trust.revsAgree());
        if (app.rpmReal) rpm = r.rawRpm, lag = 0.012;
        else if (limit > 0) rpm *= std::min(1.0f, limit / 8400);  // the estimate is made for the 0 to 9 dial
        if (app.rpmReal && car.reach.feed(dt, r.rawRpm, limit)) {
            char line[96];
            snprintf(line, sizeof line, "revs past the end of the dial: it goes to %.0f until this car's limit is known", car.reach.axis().top);
            logText(line);
        }
        axis = limit > 0 ? axisFor(limit) : car.reach.axis();
        if (limit <= 0 && car.reach.wide()) slide = 0.4;  // the needle is waiting
        app.gearReal = g_engine.gearKnown && g_trust.gearGood();
        if (app.gearReal) v.gear = g_engine.gear;  // the gearbox's own
        else if (app.rpmReal && v.gear > 0 && car.ratios.gear() > 0) v.gear = car.ratios.gear();
        v.lever = r.driver && onRoad(v.kind) ? g_link.lever() : '\0';
        if (v.lever == 'N') v.gear = kNeutral;  // the gearbox itself stays in first there
        v.lowBeam = r.lowBeam, v.highBeam = r.highBeam;
        v.left = g_left.update(dt, r.left), v.right = g_right.update(dt, r.right);
        v.parkingBrake = g_brake.update(dt, r.handbrake, r.speed);
        v.checkEngine = r.healthKnown && r.health < kWornEngine;
        v.healthKnown = r.healthKnown, v.health = 100 * r.health;
        v.battery = r.electric, v.fuelKnown = r.fuelKnown, v.fuel = r.fuel;
        if (v.battery && !v.fuelKnown) v.fuelKnown = v.fuelGuess = v.metres >= 0, v.fuel = g_battery.level(v.metres);
        if (v.battery) {
            const Controls c = readControls(false);
            g_motor.update(dt, r.engineOn, r.driver, c.gas, c.brake, r.forwardKnown && r.forward < 0 ? -r.speed : r.speed, v.topMph / kMpsToMph, r.jumped || r.frozen);
            v.power = g_motor.power(), v.ready = r.engineOn, v.regen = g_motor.charging();
        }
        if (g_pose.known) v.poseKnown = true, v.heading = g_pose.heading, v.pitch = g_pose.pitch, v.roll = g_pose.roll, v.legs = g_pose.legs;
        else if (r.noseKnown) v.poseKnown = true, v.heading = compass(r.nose[0], r.nose[1]), v.pitch = std::asin(std::clamp(r.nose[2], -1.0f, 1.0f)) * kDegrees;
        // Read 20 times a second: they glide in between, but not from one vehicle to another
        const bool from = !g_newCar && !r.jumped;
        v.altitudeKnown = r.altitudeKnown, v.feet = follow(from && app.view.altitudeKnown ? app.view.feet : r.altitude * kMetresToFeet, r.altitude * kMetresToFeet, dt, 0.06);
        v.climbKnown = r.climbKnown, v.climb = follow(from && app.view.climbKnown ? app.view.climb : 0, r.climb * kMetresToFeet * 60, dt, 0.35);
        v.hullKnown = r.bodyKnown, v.hull = 100 * r.body;
        v.nosKnown = r.nosKnown && r.nosFitted, v.nosGuess = !g_engine.nosKnown;
        if (g_engine.nosKnown) car.nitrous.hear(g_engine.nos);
        v.nos = car.nitrous.level();
    }
    if (std::exchange(g_newCar, false)) g_axis.snap(axis);
    v.axis = g_axis.update(dt, axis, slide);
    v.needle = glide(app.view.needle, rpm / 1000, dt, lag);
    app.view = v;
}

// The game's memory: the gearbox and the engine of this car, and whether a menu of the game's is open.
void readMemory(double dt) {
    const Reading& r = app.reading;
    g_engine = r.inVehicle ? gamemem::readEngine() : gamemem::Engine();
    g_pose = r.inVehicle && isCraft(app.store.config().in()) ? gamemem::readPose() : gamemem::Pose();
    // Its own style comes up, with the panel open too
    static double onFoot = 0;  // one reading that misses isn't getting out; with the panel closed, not before the dial is gone
    onFoot = r.inVehicle ? 0 : onFoot + dt;
    if (onFoot > (panel::isOpen() ? 0.5 : 2) && app.store.leave()) panel::rideChanged();
    const bool typeKnown = app.scooter || g_engine.type >= 0 || r.newVehicle, late = r.model && r.model != app.store.rideModel();  // the model may be told a moment after
    if (r.inVehicle && (typeKnown || late) && app.store.setRide(app.scooter ? Kind::Scooter : typeKnown ? kindOf(g_engine.type) : app.store.config().kind, r.model, r.newVehicle)) panel::rideChanged();  // not known: as a car
    if (g_engine.type >= 0 && g_engine.type != std::exchange(g_typeLogged, g_engine.type)) logText(("this vehicle's type in the game's memory: " + std::to_string(g_engine.type) + ", " + kKindNames[static_cast<int>(kindOf(g_engine.type))]).c_str());
    if (g_engine.gearKnown && r.forwardKnown && !r.jumped) g_trust.gear(dt, g_engine.gear, r.forward);
    if (g_engine.revsKnown && g_revCheck.accepted() && !r.frozen) g_trust.revs(dt, g_engine.rpm, r.rawRpm);
    g_menus = gamemem::readMenus(), g_cinema = gamemem::readCinema();
    if (r.inVehicle && r.speed > 1 && !r.frozen) g_menusTrusted |= ~g_menus, g_cinemaTrusted = g_cinemaTrusted || !g_cinema;
}
// Nothing moves in a menu, and the phone isn't one.
bool gameMenu() {
    const Reading& r = app.reading;
    return (g_menus & g_menusTrusted & ~gamemem::kPadMenu) != 0 && !(r.speed > 1 && !r.frozen) && r.phone != 1;
}
// The d-pad's menus open while driving on.
bool padMenu() { return (g_menus & g_menusTrusted & gamemem::kPadMenu) != 0; }
// The player's phone is out: the dial always goes. For a text, a call or news only if it is in the way: moved elsewhere, it
// stays. Each is believed once it has said "no".
bool phoneOut() { return app.reading.phone == 1 && g_phoneTrusted; }
bool noticeUp() { return g_notices > 0 && g_noticesTrusted && covers(app.store.config(), app.store.windowWidth()); }
// Another camera than the player's, moving or not: stunts, the idle camera, the cinematic one.
bool cinema() { return (g_cinema && g_cinemaTrusted) || app.source.cinematic(app.reading); }
// A car shop hides it for the visit, not beside it: there the player still drives, and needs P, R, N and D. Where the camera can't be told, by the place.
bool shopHides() { return g_visits || (g_inShop && !(gamemem::ready() && g_cinemaTrusted)); }
// The race info sits where the dial does at the bottom right: it goes just above the dial while that is on the screen, and back after.
void moveRaceInfo(double dt, bool seen) {
    static double next = 0;
    static float up = 0;
    static bool off = false;
    static int told = 0, undone = 0;
    static double lazy = 0;
    if (app.still || !gamemem::ready()) return;  // not from another thread than the game's own
    if (off) return void(gamemem::cornerMoved() && gamemem::setCorner(0));
    static double rests = 0;
    static gamemem::Way way = gamemem::Way::Margin;
    static int fails = 0;  // since it last worked
    rests = std::max(rests - dt, 0.0);
    if (!seen || rests > 0) up = 0, next = 0;
    else if ((next -= dt) <= 0 || (up > 0 && !gamemem::cornerMoved())) {  // one that isn't moved yet, or is another than before, is looked at first
        next = 0.1;
        const float width = app.store.windowWidth();
        const gamemem::Corner g = gamemem::readCorner();
        const float unit = g.hudH > 0 ? kWindowH / g.hudH : 0;
        static int blind = 0;
        blind = g.known ? 0 : blind + 1;
        const bool lost = g.found && !g.known && up > 0 && gamemem::cornerMoved();  // our number is in, and the screen doesn't follow
        if (!g.known && !lost && (blind > 5 || !gamemem::cornerMoved())) up = 0;  // for a moment it may just be on its way
        if (g.known) up = g.shown && std::fabs(g.hudW * unit - width) < 0.03f * width ? raceLift(app.store.config(), width, {g.x * unit, g.y * unit, g.w * unit, g.h * unit}) / unit : 0;
        lazy = lost || (g.known && g.shown && up > 0 && gamemem::cornerMoved() && g.went < up / 2) ? lazy + 0.1 : 0;  // the game takes no notice
        if (g.known && g.shown && up > 0 && g.went > up / 2) fails = 0;
        static float logged = 0, went = 0;
        if (g.known && std::fabs(g.went - went) > 1 && told++ < 60) {
            char text[80];
            snprintf(text, sizeof text, "the bottom right corner is %.0f up now", g.went);
            logText(text), went = g.went;
        }
        if (std::fabs(up - logged) > 1 && told++ < 60) {
            char text[200];
            snprintf(text, sizeof text, "the bottom right corner: %.0f up; in it %.0f,%.0f %.0f x %.0f, the HUD %.0f x %.0f, put back by the game %d times", up, g.x, g.y, g.w, g.h, g.hudW, g.hudH, gamemem::cornerUndone());
            logText(text), logged = up;
        }
    }
    const bool good = gamemem::setCorner(up, way);
    static double since = 0;
    since += dt;
    if (since > 10) since = 0, undone = gamemem::cornerUndone();
    static double bad = 0;
    bad = good || !(up > 0) ? 0 : bad + dt;
    const bool tug = gamemem::cornerUndone() - undone > 40, failed = gamemem::cornerFailed();
    if (lazy <= 1.5 && bad <= 1 && !tug && !failed) return;
    // This way doesn't work, or not now: the other one, and after both a rest
    static int said = 0;
    if (said++ < 12) {
        gamemem::CornerNumbers n{};
        gamemem::cornerNumbers(n);
        char text[340];
        snprintf(text, sizeof text, "the bottom right corner: %s by its %s; margin %.0f, place %.0f, height %.0f, on the screen %.0f, flags %X, to do %X; the corner: stands %u, offset %.0f, slot %.0f, size %.0f, at %.0f", failed ? "the game's own function FAILED" : tug ? "the game keeps putting it back" : bad > 1 ? "it can't be moved" : "the game takes no notice",
                 way == gamemem::Way::Margin ? "margin" : "place", n.below, n.y, n.height, n.screenY, n.flags, n.todo, n.align, n.offset, n.slot, n.size, n.cornerY);
        logText(text);
    }
    gamemem::setCorner(0);
    way = way == gamemem::Way::Margin ? gamemem::Way::Place : gamemem::Way::Margin;
    off = failed || ++fails >= 20;  // no tug of war without end
    lazy = bad = 0, up = 0, undone = gamemem::cornerUndone(), rests = fails % 2 ? 0.3 : 10;
    if (off) logText("the bottom right corner: left alone now");
}
// For the log: which of its reasons hides the dial.
const char* whyHidden() {
    const Reading& r = app.reading;
    if (app.source.blank(r)) return "a black or loading screen";
    if (app.source.cutscene(r)) return "a cutscene";
    if (app.source.paused(r) || gameMenu()) return "a menu";
    if (padMenu()) return "a d-pad menu";
    if (phoneOut()) return "the phone";
    if (noticeUp()) return "a text or a call";
    if (app.source.cinematic(r)) return r.idleCamera ? "the idle camera" : "a cinematic camera";
    return shopHides() ? "a car shop" : cinema() ? "another camera" : nullptr;
}
// Near a shop, what the game says about the building: the positions and that answer haven't been checked in the game.
void writeShop() {
    const Reading& r = app.reading;
    if (!r.shop || r.shopMetres > 60) return g_shopLogged.clear();
    const std::string now = std::string(r.shop->name) + ", building " + std::to_string(r.building) + (g_inShop ? ", counts as inside" : "");
    if (now == g_shopLogged || g_shopNotes >= 60) return;
    g_shopLogged = now, g_shopNotes++;
    char metres[60];
    snprintf(metres, sizeof metres, " (%.0f m away, %.0f mph)", r.shopMetres, r.speed * kMpsToMph);
    logText(("near " + now + metres).c_str());
}

// A few lines a session, always: what the game says at each gear change, and each change of the lights.
void writeNotes() {
    const Reading& r = app.reading;
    writeShop();
    if (!r.inVehicle || g_notes >= 150) return;
    char line[240];
    if (g_engine.gearKnown && g_engine.gear != g_gearLogged) {
        g_gearLogged = g_engine.gear, g_notes++;
        snprintf(line, sizeof line, "gear %s at %.1f mph: engine %.0f of %.0f rpm in memory, %.0f from the function, revs give gear %s", gearName(g_engine.gear), r.speed * kMpsToMph, g_engine.rpm,
                 g_engine.maxRpm, r.rawRpm, g_garage.now().ratios.gear() ? gearName(g_garage.now().ratios.gear()) : "?");
        logText(line);
    }
    if (const char* why = whyHidden(); why != g_whyLogged) {
        g_whyLogged = why, g_notes++;
        logText(why ? (std::string("the dial hides: ") + why).c_str() : "the dial is back");
    }
    static double craftDue = 0;
    if (isCraft(app.store.config().in()) && g_time >= craftDue) {
        craftDue = g_time + 10, g_notes++;
        const DialView& v = app.view;
        snprintf(line, sizeof line, "%s: heading %.0f, nose %+.0f, right side down %+.0f, %.0f ft, %+.0f ft/min, landing gear %d, hull %.0f%%%s, engine %.0f of %.0f rpm%s", kKindNames[static_cast<int>(app.store.config().kind)], v.heading, v.pitch, v.roll,
                 v.feet, v.climb, v.legs, v.hull, v.hullKnown ? "" : " (not known)", g_engine.rpm, g_engine.maxRpm, g_pose.known ? "" : ", tilt not from the memory");
        logText(line);
    }
    snprintf(line, sizeof line, "lights: low %d high %d left %d right %d, setting %d, engine %s", r.lowBeam, r.highBeam, r.left, r.right, r.headlights,
             !r.healthKnown ? "not known" : r.health < kWornEngine ? "worn" : "fine");
    if (g_lights == line) return;
    g_lights = line, g_notes++;
    logText(line);
}

// Which car this is, and how far it has gone. Without the game's memory: one distance for all, as until 1.5.
void readMileage(double dt) {
    const gamemem::CarFile file = gamemem::readCar();
    CarNow car;
    car.known = file.known, car.id = file.id, car.model = app.reading.model, car.plate = file.plate, car.owned = file.owned, car.stolen = file.stolen, car.army = file.army;
    if (car.model != g_yearOf) g_yearOf = car.model, g_year = gamemem::readYear(car.model);
    car.year = g_year;
    static uint32_t of = 0;
    static int type = 0;  // of that one: a reading may miss
    if (const int now = file.known ? gamemem::readEngine().type : -1; now >= 0) of = file.id, type = now;
    car.type = of == file.id ? type : -1;
    const Mileage::Did did = g_mileage.update(dt, car);
    if (did == Mileage::Did::Nothing) return;
    constexpr const char* what[] = {"", "a car not seen before", "a car seen before", "registered as the player's, from nothing", "the same car with another plate"};
    char line[160];
    const bool hours = g_mileage.hours();
    snprintf(line, sizeof line, "%s: %s, %s, year %d: %.0f %s", hours ? "use" : "distance", what[static_cast<int>(did)], g_mileage.name().c_str(), car.year, g_mileage.metres() / oneOf(hours ? Unit::Knots : Unit::Mph), hours ? "hours" : "miles");
    logText(line);
    if (did == Mileage::Did::Registered || did == Mileage::Did::NewPlate) saveMileage(0);
}

// The city's rental scooter has displays of its own, whatever the game counts it as. Once seen to be one it stays one, should a reading miss.
void knowScooter(const Reading& r) {
    static uint64_t rented[2] = {};
    if (!r.inVehicle) rented[0] = rented[1] = 0;  // the game gives the numbers out again
    if (r.inVehicle && r.model) {
        const bool it = r.model == kCityScooter;
        rented[0] = it ? r.vehicle[0] : 0, rented[1] = it ? r.vehicle[1] : 0;
    }
    app.scooter = r.inVehicle && (rented[0] || rented[1]) && r.vehicle[0] == rented[0] && r.vehicle[1] == rented[1];
}

void sampleGame(double dt) {
    Reading fresh;  // apart: if a native crashes half way, the last whole reading stays
    app.source.sample(fresh, dt, true);  // the phone too: it has to be known the moment a menu flag rises
    if (fresh.model != g_modelAsked) {  // Kerosene says whether the key is a vehicle's: if not, it isn't used
        g_modelAsked = fresh.model;
        g_model = fresh.model && app.api->model_kind(app.api->context, fresh.model) == KEROSENE_ENTITY_VEHICLE ? fresh.model : 0;
    }
    fresh.model = g_model;
    knowScooter(fresh);
    app.reading = fresh;
    g_inShop = g_shops.update(fresh.shop, fresh.shopMetres, fresh.speed, fresh.building);
    g_visits = g_visit.update(dt, g_inShop, g_cinema && g_cinemaTrusted && !app.source.cinematic(fresh), fresh.speed, fresh.frozen);
    const Reading& r = app.reading;
    if (r.newVehicle) {
        g_gears.enter(r.gears, r.topMph);
        g_gearsWereKnown = false;
        g_revs = RevEstimate();
        g_revCheck.nextCar();
        g_letGo = LetGo();
        g_newCar = true;
        g_trust = MemoryTrust(), g_left = g_right = Blinker(), g_gearLogged = 99;
        g_motor.newCar();
        g_brake.enter(r.vehicle[0], r.vehicle[1], r.wasDriven, r.wasRunning);
        useCar(r);
        logText(r.driver ? "got into a vehicle, driving" : "got into a vehicle, passenger");
    }
    if (r.inVehicle) {
        if (!g_gearsWereKnown && (r.gearsKnown || r.topKnown)) {
            g_gearsWereKnown = r.gearsKnown && r.topKnown;
            if (r.gears != g_gears.gears() || r.topMph != g_gears.topMph()) g_gears.specs(r.gears, r.topMph);
        }
        if (r.model != g_garage.now().model && r.model) useCar(r), g_newCar = true;
    } else if (g_wasInVehicle) {
        logText("left the vehicle");
        g_brake.leave();
        panel::leftVehicle();
        app.store.saveOdometer();
        saveMileage(0);
    }
    g_wasInVehicle = r.inVehicle;
    if (r.inVehicle) readMileage(dt);
}

std::string flagText(bool menuOpen) {
    const Reading& r = app.reading;
    char text[200];
    snprintf(text, sizeof text, "kerosene menu %d, pause 0x%08X, cutscene %d, faded %d, fading %d, loading %d, control %d, phone %d, dial hidden %d", menuOpen,
             static_cast<unsigned>(r.pause), r.cutscene, r.faded, r.fading, r.loading, r.control, r.phone, app.hidden);
    return text;
}
// With Diagnostics on: a line when any flag changes, also with the dial hidden or on foot, 20 at most every 10 seconds.
void watchFlags(double dt, bool menuOpen) {
    if ((g_flagLinesIn -= dt) <= 0) g_flagLinesIn = 10, g_flagLines = 0;
    if (!app.diagnostics) return g_flags.clear();
    const std::string now = flagText(menuOpen);
    if (now == g_flags || g_flagLines >= 20) return;
    g_flagLines++;
    logText(((g_flags.empty() ? "flags: " : "flags changed: ") + now).c_str());
    g_flags = now;
}
// The game may hold every script in its pause menu, this tick too. Then only this says so, afterwards.
void watchClock() {
    const double now = wallClock(), gap = now - std::exchange(g_lastTick, now);
    const unsigned draws = std::exchange(g_drawsAlone, 0u);
    if (!app.diagnostics || gap < 1 || gap > 1e6) return;
    char line[120];
    snprintf(line, sizeof line, "the game didn't run this mod for %.1f s; the dial was asked to draw %u times meanwhile", gap, draws);
    logText(line);
}

void writeDiagnostics() {
    const Reading& r = app.reading;
    if (!r.inVehicle) return;
    char line[800];
    const Car& car = g_garage.now();
    char limit[32] = "not known";
    if (car.limit.limit() > 0) snprintf(limit, sizeof limit, "%.0f", car.limit.limit());
    snprintf(line, sizeof line,
             "speed %.2f m/s (%s), moved %.2f, along %.2f%s, engine %s, fuel %.2f/%.2f %s%s, rpm raw %.2f %s, gears %d %s, top %.0f mph %s, "
             "nos fitted %s, firing %s, cutscene %d fade %d %d loading %d pause 0x%X control %d phone %d trusted 0x%X hide %d, full throttle %d, shows gear %s (%s) rpm %.0f, driver %d, "
             "limit %s, scale 0-%.0f red %.1f, ratio gear %s (%d groups), nos %.0f%% %s, model 0x%016llX",
             r.rawSpeed, r.speedMeasured ? "using measured" : "game", r.moved, r.forward, r.forwardKnown ? "" : " (none)",
             r.engineKnown ? (r.engineOn ? "on" : "off") : "assumed on", r.fuelLevel, r.fuelCapacity, r.fuelKnown ? "game" : "not available", r.electric ? " (electric)" : "",
             r.rawRpm, app.rpmReal ? "accepted" : "not accepted", r.gears, r.gearsKnown ? "game" : "assumed", r.topMph,
             r.topKnown ? "game" : "assumed", r.nosKnown ? (r.nosFitted ? "yes" : "no") : "?", r.firingKnown ? (r.firing ? "yes" : "no") : "?",
             r.cutscene, r.faded, r.fading, r.loading, static_cast<unsigned>(r.pause), r.control, r.phone, app.source.trusted(), app.hidden, readControls(false).fullThrottle, gearName(app.view.gear), app.gearReal ? "game" : "estimated", app.view.needle * 1000, r.driver,
             limit, app.view.axis.top, app.view.axis.red, car.ratios.gear() ? gearName(car.ratios.gear()) : "?", static_cast<int>(car.ratios.groups()),
             car.nitrous.level(), g_engine.nosKnown ? "game" : "estimated", static_cast<unsigned long long>(r.model));
    app.api->log(app.api->context, KEROSENE_LOG_INFO, line);
    snprintf(line, sizeof line,
             "memory: gear %s%s, engine %.0f of %.0f rpm%s, menus 0x%X trusted 0x%X, cinema %d trusted %d; lights low %d high %d left %d right %d setting %d, engine health %.2f%s, own window %d",
             g_engine.gearKnown ? gearName(g_engine.gear) : "?", g_trust.gearGood() ? "" : " (not believed)", g_engine.rpm, g_engine.maxRpm, g_trust.revsAgree() ? " (agrees)" : "", g_menus,
             g_menusTrusted & 0x1F, g_cinema, g_cinemaTrusted, r.lowBeam, r.highBeam, r.left, r.right, r.headlights, r.health, r.healthKnown ? "" : " (not known)", overlay::working());
    app.api->log(app.api->context, KEROSENE_LOG_INFO, line);
}

// To the dial's own window; in the tests, a widget.
void showDial(double dt, bool clean, bool panelOpen) {
    const KeroseneApiV1* k = app.api;
    const std::string news = overlay::report();
    if (!news.empty()) logText(news.c_str());
    const bool own = overlay::working();
    if (const float width = overlay::windowWidth(); own && width > 0) app.store.setWindowWidth(width), app.store.setWindowPixels(overlay::windowPixels());
    if ((g_widgetIn -= dt) <= 0) {  // the player's switch for it in Kerosene's HUD Widgets counts for the window too
        g_widgetIn = 0.5;
        KeroHudInfoV1 info = {};
        info.size = sizeof info;
        g_widgetOn = k->hud_get_info(k->context, app.dialHud, &info) != KEROSENE_OK || info.enabled;
    }
    if (own) {
        overlay::Scene s;
        s.wanted = app.dialWanted && !clean && g_widgetOn;
        s.menus = panelOpen ? 0 : g_menusTrusted;
        s.config = app.store.config(), s.colors = panel::shownColors(), s.view = app.view;
        if (const char* label = panel::dragLabel()) s.label = label, s.labelOf = panel::dragged();
        overlay::publish(s);
    }
    // On for its first frame too, empty: only a draw or the window tells the width, and the dial's place depends on it.
    const bool visible = (app.dialWanted && !own) || !app.store.widthKnown();
    if (visible != g_dialShown) k->hud_set_visible(k->context, app.dialHud, visible), g_dialShown = visible;
}

// In the pause menu, with the scripts held: only the panel and the dial, and nothing of the game's.
void runStill(double dt) {
    watchOpeners(false, false);
    readKeyNames();
    panel::tick(dt);
    app.dialWanted = app.store.config().show && panel::isOpen();
    showDial(dt, false, panel::isOpen());
    app.store.tick(dt);
}

static std::atomic<bool> g_cancelDue{false};  // the pause menu's page is over, and the lock wasn't free just then
static void cancelIfDue() {
    if (!g_cancelDue.exchange(false)) return;
    g_openDue = app.inPause = false;
    panel::close(panel::Why::Shutdown);
}

void runTick(double dt) {
    if (!app.api) return;
    if (!inRange(dt, 0, 60)) dt = 0;
    cancelIfDue();
    if (app.still) return runStill(dt);
    watchClock();
    g_time += dt;
    const KeroseneApiV1* k = app.api;
    if (app.dialFaulted) {
        app.dialFaulted = false;
        logText("the dial's drawing crashed");
        panel::close(panel::Why::Fault);
    }

    // Kerosene's menu has the keys while it's open.
    const uint32_t state = k->get_state(k->context);
    const bool menuOpen = (state & KEROSENE_STATE_MENU_OPEN) != 0;
    if (menuOpen) panel::close(panel::Why::MenuOpened);
    if (!app.menu && app.source.blank(app.reading)) panel::close(panel::Why::Died);  // Kerosene says so itself
    watchOpeners(menuOpen, (state & KEROSENE_STATE_CLEAN_MODE) != 0);
    if (g_togglePressed.exchange(false) && !panel::busy() && !isTyping(app.toggleKey)) app.store.setShow(!app.store.config().show);

    // The game: everything 20 times a second, the revs, the speed and what hides the dial at once every time
    cost.end(Cost::Rest);
    g_sinceSample += dt;
    const bool whole = (g_sampleIn -= dt) <= 0;
    if (whole) {
        g_sampleIn = 0.05;
        sampleGame(g_sinceSample);
        g_sinceSample = 0;
    } else {
        app.source.quick(app.reading, true);
    }
    cost.end(Cost::Game);
    readMemory(std::min(dt, 0.25));
    if (whole) g_notices = gamemem::readNotices(), g_noticesTrusted = g_noticesTrusted || g_notices == 0;
    cost.end(Cost::Memory);
    app.padMenu = padMenu();
    const Reading& r = app.reading;
    if (r.inVehicle) {
        g_gears.update(dt, r.speed, r.forward, r.forwardKnown, r.jumped);
        const bool was = g_revCheck.accepted(), is = g_revCheck.feed(r.rpmRead, r.rawRpm, r.engineOn);
        if (was != is) logText(is ? "revs: the game's reading looks real, using it" : "revs: the game's reading went bad, estimating");
        if (!byHand(app.store.config().kind)) learn(app.source.paused(r) || gameMenu() ? 0 : std::min(dt, 0.25), panel::isOpen());  // the tank doesn't fill in the pause menu
        app.reading.jumped = false;  // once is enough
        const double step = odometerStep(r.speed, dt, r.driver, r.frozen);
        const bool still = app.source.paused(r) || gameMenu();
        if (!byHand(app.store.config().kind)) app.store.addMetres(step), g_mileage.add(g_mileage.hours() ? hourStep(app.store.config().kind, r.speed, dt, r.engineOn, r.frozen || still) : step);
    }
    updateView(dt);
    writeNotes();

    if ((g_keyNameIn -= dt) <= 0 || panel::isOpen()) g_keyNameIn = 0.5, readKeyNames();
    if (!menuOpen) panel::tick(dt);

    // Kerosene's menu doesn't hide it: only the game's own menus, its phone and cutscenes do.
    g_phoneTrusted = g_phoneTrusted || r.phone == 0;
    const Config& c = app.store.config();
    const bool open = panel::isOpen(), clean = (state & KEROSENE_STATE_CLEAN_MODE) != 0;
    app.hidden = g_hide.update(dt, app.source.blank(r) || app.source.paused(r) || gameMenu() || app.source.cutscene(r) || padMenu() || phoneOut() || noticeUp() || cinema() || shopHides());
    app.dialWanted = c.show && (open || (r.inVehicle && !app.hidden));  // with our panel open it stays, to be placed
    showDial(dt, clean, open);
    moveRaceInfo(dt, app.dialWanted && !clean && g_widgetOn);
    watchFlags(dt, menuOpen);
    if (g_keyNoticeDue && r.player) {
        g_keyNoticeDue = false;
        notify("Vice Speedometer: the End key is already in use. Choose another in F4 > Addons > Vice Speedometer > Change Keyboard Key.");
        app.store.setKeyNotice();
    }
    if (g_synced != app.store.changes()) g_synced = app.store.changes(), page::sync();
    app.store.tick(dt);
    if ((g_mileageIn -= dt) <= 0) saveMileage(100);
    if (app.diagnostics && (g_diagnosticsIn -= dt) <= 0) g_diagnosticsIn = 1, writeDiagnostics();
}
void KEROSENE_CALL onTick(void*, double dt) {
    enter([dt] { runTick(dt); });
}

void drawDialNow(const KeroHudFrameV1* f) {
    if (!app.api || !f) return;
    app.store.setWindowWidth(f->width);
    g_drawsAlone++;
    if (overlay::working()) return;  // it's there already, sharper
    if (!(f->flags & KEROSENE_FRAME_EDITING)) {
        if (!app.dialWanted) return;
        // Asked to draw, but no tick for a while: the game is paused and holds the scripts.
        if (!panel::isOpen() && wallClock() - g_lastTick > 0.3) return;
    }
    app.dialFaulted = true;
    const Config& c = app.store.config();
    const auto draw = [&](Part part, bool label) { dial::draw(app.api, c.look(), hiddenOf(c), panel::shownColors(), opacityOf(c), gaugePlace(c, f->width, part), f->width, app.view, unitOf(c), label ? panel::dragLabel() : nullptr, part); };
    const Part dragged = panel::dragged();
    if (separate(c)) {
        if (hasPart(c, Part::Revs)) draw(Part::Revs, dragged == Part::Revs);
        if (hasPart(c, Part::Info)) draw(Part::Info, dragged == Part::Info);
        draw(Part::Speed, dragged == Part::Speed || dragged == Part::Both);
    }
    else draw(Part::Both, true);
    app.dialFaulted = false;
}
void KEROSENE_CALL drawDial(void*, const KeroHudFrameV1* f) {
    enter([f] { drawDialNow(f); });
}

void KEROSENE_CALL drawPanel(void* user, const KeroHudFrameV1* f) {
    enter([user, f] {
        if (!app.api || !f) return;
        app.store.setWindowWidth(f->width);
        panel::draw(user, f);
    });
}

KeroHud makeHud(const char* id, const char* name, const char* description, float hz, uint32_t flags, KeroHudDrawFn draw) {
    KeroHudDescV1 d = {};
    d.size = sizeof d;
    d.id = id, d.name = name, d.description = description;
    d.width = 1920, d.height = 1080;  // ignored: the whole window
    d.anchor = KEROSENE_ANCHOR_TOP_LEFT;
    d.scale = 1;
    d.redraw_hz = hz;
    d.flags = KEROSENE_HUD_FULLSCREEN | flags;
    d.draw = draw;
    return app.api->hud_create(app.api->context, &d);
}

}  // namespace

void logText(const char* text) { logLine((std::string("[Speedometer] ") + text).c_str()); }
static std::string inputName(uint32_t key, uint32_t mods, uint32_t pad) {
    char name[80] = {};
    if (key || pad) app.api->input_name(app.api->context, key, mods, pad, name, sizeof name);
    name[sizeof name - 1] = 0;
    return name;
}
void readKeyNames() {
    const Config& c = app.store.config();
    app.settingsKeyName = inputName(static_cast<uint32_t>(c.openKey), static_cast<uint32_t>(c.openMods), 0);
    app.settingsPadName = inputName(0, 0, static_cast<uint32_t>(c.openPad));
}
std::string openedWith() {
    const std::string &key = app.settingsKeyName, pad = app.store.config().padShortcut ? app.settingsPadName : "";
    return key + (key.empty() || pad.empty() ? "" : " or ") + pad;
}
bool setOpenKey(uint32_t key, uint32_t mods) {
    const Config& c = app.store.config();
    if (key == static_cast<uint32_t>(c.openKey) && mods == static_cast<uint32_t>(c.openMods)) return true;
    if (key && (!usableKey(static_cast<int>(key)) || !inputFree(key, mods, 0))) return false;
    app.store.setOpenKey(key, key ? mods : 0), app.store.setBound();  // chosen: Kerosene's old hotkey has no say any more
    readKeyNames();
    logText(("settings key: " + (key ? app.settingsKeyName : "none")).c_str());
    return true;
}
bool setOpenPad(uint32_t pad) {
    if (pad == static_cast<uint32_t>(app.store.config().openPad)) return true;
    if (pad && (!twoButtons(static_cast<int>(pad)) || !inputFree(0, 0, pad))) return false;
    app.store.setOpenPad(pad), app.store.setBound();
    readKeyNames();
    logText(("controller buttons: " + (pad ? app.settingsPadName : "none")).c_str());
    return true;
}
void openFromPage(Pick pick) {
    g_openDue = true, g_openPick = pick;
    notify(pick == Pick::None ? "Close this menu to see the settings panel." : pick == Pick::Key ? "Close this menu, then press the new key." : "Close this menu, then hold one button and press another.");
}
void notify(const char* text) {
    toast::show(text);  // also with Kerosene, whose own look different
    logText(text);
}
void forgetCars() {
    g_book.clear();
    g_garage.forget();
    app.store.writeCars(g_book.text(), true);
    notify("Vice Speedometer: forgot what it learned about every car.");
}

static bool known(const KeroseneApiV1* menu) {
    if (!menu || menu->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(menu, block_key)) {
        logText("this Kerosene is too old for the speedometer's page: it needs 0.13.5 or newer (addon API 1.3)");
        return false;
    }
    return true;
}

// The page in F4 > Addons, the hotkey there, and Kerosene's news.
static bool connect(const KeroseneApiV1* menu) {
    app.menu = menu;
    app.toggleKey = makeHotkey("toggle", "Show or Hide Vice Speedometer", "Switches the dial on and off.", 0, 0, 0);
    if (!app.store.config().bound) takeOverKey();
    readKeyNames();
    if (!page::create()) {
        logText("Kerosene couldn't make the page");
        app.menu = nullptr, app.toggleKey = 0;
        return false;
    }
    constexpr uint32_t events[] = {KEROSENE_EVENT_MENU_OPENED, KEROSENE_EVENT_EFFECTS_OFF, KEROSENE_EVENT_CLEAN_MODE_CHANGED, KEROSENE_EVENT_PLAYER_DIED,
                                   KEROSENE_EVENT_TELEPORTED, KEROSENE_EVENT_VEHICLE_ENTERED, KEROSENE_EVENT_VEHICLE_EXITED};
    for (const uint32_t e : events)
        if (menu->subscribe(menu->context, e, onEvent, nullptr) <= 0) logText(("couldn't subscribe to event " + std::to_string(e)).c_str());
    return true;
}

// api: what runs the mod. menu: Kerosene, or null.
static int32_t start(const KeroseneApiV1* api, const KeroseneApiV1* menu) {
    // Started again in the same module, everything starts afresh.
    app = App();
    app.api = api;
    panel::reset();
    dial::reset();
    g_gears = GearBox(), g_revs = RevEstimate(), g_revCheck = RevCheck(), g_garage = Garage(), g_axis = AxisSlide(), g_hide = HideGate(), g_shops = ShopWatch(), g_visit = ShopVisit(), g_inShop = g_visits = false, g_shopLogged.clear(), g_shopNotes = 0, g_letGo = LetGo();
    g_engine = {}, g_trust = MemoryTrust(), g_left = g_right = Blinker(), g_menus = g_menusTrusted = 0, g_cinema = g_cinemaTrusted = g_phoneTrusted = g_noticesTrusted = false, g_notices = -1;
    g_widgetOn = true, g_widgetIn = 0, g_lights.clear(), g_whyLogged = nullptr, g_gearLogged = 99, g_typeLogged = -1, g_notes = g_ignoredKeys = 0;
    g_openKey = KeyWatch(), g_unheardSaid = false;
    g_newCar = g_dialShown = g_wasInVehicle = g_keyNoticeDue = g_gearsWereKnown = false;
    g_modelAsked = g_model = 0;
    g_fastest = g_topMph = 0, g_battery.newCar(), g_motor.newCar(), g_brake = ParkingBrake();
    g_time = g_sampleIn = g_sinceSample = g_keyNameIn = g_diagnosticsIn = 0;
    g_synced = 0;
    g_lastTick = wallClock(), g_drawsAlone = 0, g_flags.clear(), g_flagLines = 0, g_flagLinesIn = 0;
    g_togglePressed = g_openDue = g_padThere = false;

    void* c = api->context;
    char folder[1024] = {};
    if (api->get_data_dir(c, folder, sizeof folder) != KEROSENE_OK) {
        folder[0] = 0;
        logText("no data folder: the settings won't be kept");
    }
    app.store.open(folder);
    g_book.parse(app.store.readCars());
    g_mileage.parse(app.store.readMileage(false));
    if (g_mileage.empty()) g_mileage.parse(app.store.readMileage(true));
    g_yearOf = 0, g_year = 0, g_mileageIn = 30;

    readKeyNames();

    app.dialHud = makeHud("speedo", "Vice Speedometer", "The dial. Move and resize it in its own settings panel.", 60, 0, drawDial);
    app.panelHud = makeHud("panel", "Vice Speedometer Settings", "The settings panel its key opens.", 0, KEROSENE_HUD_ON_DEMAND, drawPanel);
    if ((menu && !connect(menu)) || !app.dialHud) {
        logText("the dial couldn't be made: not started");
        app.api = app.menu = nullptr;
        return KEROSENE_ERROR;
    }
    api->hud_set_visible(c, app.dialHud, 0);
    if (app.panelHud) api->hud_set_visible(c, app.panelHud, 0);

    if (api->register_tick(c, onTick, nullptr) != KEROSENE_OK) {
        logText("the tick was refused: not started");
        app.api = app.menu = nullptr;
        return KEROSENE_ERROR;
    }
    logText(gamemem::open() ? "the game's memory: build known, reading the gear, the engine's limit and the pause menu from it"
                            : "the game's memory: not the build this mod knows, estimating the gear and the limit as in 1.1");
    overlay::start();
    logText(("started, settings key: " + (app.settingsKeyName.empty() ? "none" : app.settingsKeyName) + ", controller: " + (app.settingsPadName.empty() ? "none" : app.settingsPadName)).c_str());
    return KEROSENE_OK;
}

static void stop() {
    app.menu = app.menu == app.api ? app.menu : nullptr;  // Kerosene may be unloaded already: don't call it
    cleanUp(panel::Why::Shutdown);
    overlay::stop();
    gamemem::close();
    g_link.close();
    host::end();
    app.api = app.menu = nullptr;
}

// Once, after the start: that it's ready. Windows refuses the game's memory now and then, so it is asked for ten seconds.
static void tellLoaded() {
    static bool told = false;
    static int tries = 0;
    static double next = 0;
    if (told || !app.api) return;
    if (!gamemem::ready() && tries < 10) {
        if (const double now = wallClock(); now >= next) {
            next = now + 1, tries++;
            if (gamemem::open()) logText("the game's memory: it can be read now");
        }
        if (!gamemem::ready()) return;
    }
    told = true;
    toast::loaded(MOD_VERSION, gamemem::ready() ? nullptr : "It loaded, but it can't read everything in this game.\nSome readings are estimated.");
}
static bool startAlone();
// A crash in here would be the game's.
bool aloneFrame(double dt) {
    __try {
        if (std::exchange(g_starting, false)) app.api = app.menu = nullptr;  // Kerosene's call started it, and it crashed there
        if (!g_gaveUp && !app.api) enter(startAlone);
        enter([dt] { if (app.api) host::beat(dt), tellLoaded(); });
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (std::exchange(g_starting, false)) app.api = app.menu = nullptr;  // the next frame starts it from nothing
        return false;
    }
}
// The same on another thread, while the script loop is held. Kerosene isn't called from there.
static bool stillFrame(double dt) {
    __try {
        enter([dt] {
            if (!app.api) return;
            const KeroseneApiV1* menu = std::exchange(app.menu, nullptr);
            app.still = true;
            __try {
                host::beat(dt);
            } __finally {
                app.still = false, app.menu = menu;
            }
        });
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
static std::atomic<bool> g_pausePage{false};
static double g_stillAt = 0, g_pauseClosed = 0;  // by wallClock; g_pauseClosed 0: the panel is still open
static int g_pauseWaits = 0;
// As enter, but waits a little: the script loop, if it's running, has the lock for well under a millisecond.
template <typename Body>
static bool enterSoon(Body&& body) {
    for (int i = 0; i < 20; i++) {
        if (enter(body)) return true;
        Sleep(1);
    }
    return false;
}
bool pauseOpen() {
    bool can = false;
    enterSoon([&can] {
        if (!app.api || g_gaveUp) return;
        can = true, g_cancelDue = false;
        if (panel::isOpen()) panel::close(panel::Why::Shutdown);
        app.inPause = true, g_openDue = true, g_openPick = Pick::None;
        g_stillAt = wallClock(), g_pauseClosed = 0, g_pauseWaits = 0;
        host::settle();  // the key that chose the row is still down
        logText("opened from the pause menu");
    });
    if (can) g_pausePage = true;
    return can;
}
void pauseCancel() {
    if (!g_pausePage.exchange(false)) return;
    g_cancelDue = true;  // done by the next tick if the lock isn't free now
    enterSoon([] {
        if (app.api) cancelIfDue();
        else app.inPause = g_cancelDue = false;
    });
}
bool pauseFrame() {
    if (!g_pausePage) return false;
    const double now = wallClock();
    bool crashed = false, going = true;
    enter([&] {
        if (!app.api) return void(going = false);
        if (now - g_lastTick > 0.3) crashed = !stillFrame(std::clamp(now - g_stillAt, 0.0, 0.25));  // else the script loop is alive and does it
        g_stillAt = now;
        if (g_openDue || panel::isOpen()) {
            if (++g_pauseWaits > 600 && g_openDue) going = false;  // nobody opened it
            return;
        }
        // Closed. The pause menu gets its keys back once those that closed it are up, or it would close too.
        if (!g_pauseClosed) g_pauseClosed = now;
        KeroPadStateV1 pad = {};
        pad.size = sizeof pad;
        const bool padHeld = app.api->pad_state(app.api->context, &pad) == KEROSENE_OK && (pad.buttons & (KEROSENE_PAD_A | KEROSENE_PAD_B));
        bool held = padHeld;
        for (const uint32_t vk : {VK_ESCAPE, VK_RETURN, VK_LBUTTON}) held = held || (app.api->key_state(app.api->context, vk) & KEROSENE_INPUT_DOWN);
        going = now - g_pauseClosed < (held ? 1.5 : 0.15);
    });
    if (crashed) logText("the settings panel crashed in the pause menu: closed");
    if (going && !crashed) return true;
    pauseCancel();
    return false;
}

static void stopAfterCrashes() {
    __try {
        enter([] {
            if (app.api) stop();
            else host::end();
        });
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        app.api = app.menu = nullptr;  // nothing of it runs any more
    }
}
// The file was called Speedometer.asi until 1.0. Both at once would show two dials and write over each other's miles: this one
// waits, and says why.
static bool oldOneLoaded() {
    static double next = 0;
    static int said = 0;
    const HMODULE old = GetModuleHandleW(L"Speedometer.asi");
    if (!old || old == g_module) return said = 0, next = 0, false;
    if (const double now = wallClock(); said < 3 && now >= next) {
        if (!said) logText("the old Speedometer.asi is loaded too: this one doesn't start. Close the game and delete the old file");
        toast::show("Vice Speedometer: delete the old Speedometer.asi from your plugins folder, then restart the game.");
        said++, next = now + 60;
    }
    return true;
}
static bool startAlone() {
    if (oldOneLoaded()) return false;
    g_starting = true;
    host::begin(g_module);
    const bool started = start(ownHost(), nullptr) == KEROSENE_OK;
    if (!started) host::end();
    g_starting = false;
    if (started) return true;
    toast::loaded(MOD_VERSION, "It couldn't start. The log says why.");
    g_gaveUp = true;
    return false;
}

// ---------- ViceHook's side ----------

static void onReadSensors(int, int, int, void*) { g_readSensors = true; }

static void readSensors() {
    Source source;
    Reading r;
    source.sample(r, 0);
    char line[256];
    if (!r.player || !r.inVehicle) {
        logText(r.player ? "no vehicle" : "no player yet");
        return;
    }
    snprintf(line, sizeof line, "speed %.1f mph, %s, engine %s", r.speed * kMpsToMph, r.driver ? "driving" : "passenger", r.engineOn ? "on" : "off");
    logText(line);
    if (r.fuelKnown) snprintf(line, sizeof line, "fuel %.0f%%", r.fuel);
    else snprintf(line, sizeof line, "fuel unavailable");
    logText(line);
    snprintf(line, sizeof line, "nos fitted %s, rpm raw %.2f, gears %d, top speed %.0f mph", r.nosFitted ? "yes" : "no", r.rawRpm, r.gears, r.topMph);
    logText(line);
}

void unloadNow();
static void scriptMain() {
    VhMenuItem row = {};
    row.size = sizeof row;
    row.kind = VH_ITEM_ACTION;
    row.label = "Read sensors";
    row.callback = onReadSensors;
    menuItemAdd(menuPageAdd(g_module, MOD_NAME), &row);
    logText("loaded");

    std::string spent;
    double last = wallClock(), crashes[3] = {-1000, -1000, -1000};
    for (;;) {
        if (g_readSensors.exchange(false) && !enter(readSensors)) g_readSensors = true;  // busy: the next frame
        const double now = wallClock(), dt = std::clamp(now - last, 0.0, 60.0);
        last = now;
        cost.begin();
        const bool fine = aloneFrame(dt);
        if (cost.frame(dt, fine && app.reading.inVehicle && !app.inPause, spent)) logText(spent.c_str());
        if (!fine) {
            logText("the mod crashed in this frame: the game goes on");
            crashes[0] = crashes[1], crashes[1] = crashes[2], crashes[2] = now;
            if (now - crashes[0] < 30) {
                logText("three crashes in 30 seconds: the speedometer is off until the game restarts");
                toast::show("Vice Speedometer: it had a problem and is off until you restart the game.");
                g_gaveUp = true;
                stopAfterCrashes();
            }
        }
        WAIT(0);
    }
}

// A plugin reload is about to unload the mod.
void unloadNow() {
    enter([] {
        g_gaveUp = true;  // the script loop mustn't start it again
        if (app.api) stop(), waitForSaves(150);
    });
}

}  // namespace sp

KEROSENE_ADDON_MANIFEST(MOD_ID, MOD_NAME, MOD_VERSION, 3);

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;  // hotkeys: Kerosene 0.13.5 or newer
    snprintf(out->id, sizeof out->id, "%s", MOD_ID);
    snprintf(out->name, sizeof out->name, "%s", MOD_NAME);
    snprintf(out->version, sizeof out->version, "%s", MOD_VERSION);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    int32_t result = KEROSENE_ERROR;
    sp::enter([&result, api] {
        if (!sp::known(api)) result = KEROSENE_UNSUPPORTED_ABI;
        else if (!sp::ownHost) result = sp::start(api, api);  // the tests' pretend Kerosene runs all of it
        else if (!sp::g_gaveUp && (sp::app.api || sp::startAlone())) result = sp::connect(api) ? KEROSENE_OK : KEROSENE_ERROR;
    });
    return result;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    sp::enter([] {
        if (!sp::app.api) return;
        if (!sp::ownHost) sp::stop(), sp::waitForSaves(150);
        else sp::app.menu = nullptr, sp::app.toggleKey = 0;  // only the page goes
        sp::app.store.saveSettings(), sp::app.store.saveOdometer(), sp::saveMileage(0);
    });
}
}

// A PlayStation pad's buttons for VISE's own list in the pause menu, which can't see one (pause/entry.cpp): XInput's bits, the
// left stick as the d-pad. 0: there is none, or the game isn't paused. With one there and nothing pressed, only the bit above XInput's sixteen:
// VISE leaves a controller that isn't there alone for two seconds, and would miss what is pressed meanwhile (seen with 1.1.0).
namespace sp {
static int pausePad() {
    constexpr int kThere = 0x10000;
    if (gamemem::ready() && !(gamemem::readMenus() & ~gamemem::kPadMenu)) return 0;
    const pads::Pad pad = pads::now();
    if (!pad.connected || !pad.sony) return 0;
    if (g_pausePage || overlay::panelShown()) return kThere;  // the panel has the buttons
    uint32_t buttons = pad.buttons & (KEROSENE_PAD_UP | KEROSENE_PAD_DOWN | KEROSENE_PAD_A | KEROSENE_PAD_B);
    if (pad.ly > 0.43f) buttons |= KEROSENE_PAD_UP;
    if (pad.ly < -0.43f) buttons |= KEROSENE_PAD_DOWN;
    return kThere | static_cast<int>(buttons);
}
}  // namespace sp

// What vicespeedomenu.asi (pause/entry.cpp) calls.
extern "C" {
__declspec(dllexport) int __cdecl vice_speedometer_pause_open() { return sp::pauseOpen(); }
__declspec(dllexport) int __cdecl vice_speedometer_pause_frame() { return sp::pauseFrame(); }
__declspec(dllexport) int __cdecl vice_speedometer_pause_cancel() { return sp::pauseCancel(), 1; }
__declspec(dllexport) int __cdecl vice_speedometer_pause_pad() { return sp::pausePad(); }
}

// DllMain only registers.
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        sp::g_module = module;
        unloadHandlerRegister(module, sp::unloadNow);
        scriptRegister(module, sp::scriptMain);
#ifndef VICEHOOK_BUILDING
        updater::attach(module, {"vicespeedo", MOD_NAME, MOD_VERSION});
#endif
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);
    }
    return TRUE;
}
