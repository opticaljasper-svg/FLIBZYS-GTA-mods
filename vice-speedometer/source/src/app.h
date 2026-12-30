// What the parts of the mod share. Everything runs on the game's script thread.
#pragma once
#include <mutex>
#include <string>
#include "cars.h"
#include "config.h"
#include "kerosene_addon.h"
#include "logic.h"
#include "names.h"
#include "source.h"

#define MOD_ID "moddev.speedometer"  // never changes: Kerosene keeps the mod's data and keys under it
#define MOD_NAME "Vice Speedometer"
#define MOD_VERSION "2.6.1"

namespace sp {

// What the dial shows now. Worked out in the tick; the draw functions only read it.
struct DialView {
    float needle = 0;  // thousands of rpm
    Axis axis;         // the numbers it is read against
    float mph = 0, topMph = 0;  // topMph: the fastest this car is expected to go, for the end of the gauge
    int gear = kNeutral;
    char lever = 0;  // P, R, N or D of Midnight Flub's automatic; 0: it has none
    bool fuelKnown = false, nosKnown = false;
    bool parkingBrake = false;
    bool healthKnown = false;
    float health = 100;  // the engine's, 0 to 100
    bool battery = false, fuelGuess = false;  // the fuel is a battery's charge; it's estimated
    float power = 0;  // an electric one's, percent: below 0 it charges the battery
    bool ready = false, regen = false;  // an electric one's: switched on; charging by the brakes
    bool nosGuess = true;  // the nitrous is estimated
    float fuel = 0, nos = 0;  // percent
    double metres = 0;  // below 0: not known yet. Of boats and aircraft: seconds
    Kind kind = Kind::Car;
    // Boats and aircraft
    bool poseKnown = false, altitudeKnown = false, climbKnown = false, hullKnown = false;
    float heading = 0, pitch = 0, roll = 0;  // degrees: from the north, the nose up, the right side down
    float feet = 0, climb = 0, hull = 100;   // over the sea; feet a minute; percent
    int legs = -1;                           // the landing gear (gamemem::Pose)
    bool lowBeam = false, highBeam = false, checkEngine = false, left = false, right = false;
};

struct App {
    const KeroseneApiV1* api = nullptr;   // what runs the mod: its own (host.h). null: it isn't running
    const KeroseneApiV1* menu = nullptr;  // Kerosene, if it's there: only for the page in F4 > Addons and the keys it has taken
    Store store;
    Source source;
    Reading reading;
    DialView view;
    bool diagnostics = false;
    bool rpmReal = false, gearReal = false;
    KeroHud dialHud = 0, panelHud = 0;
    KeroHotkey toggleKey = 0;
    std::string settingsKeyName;  // "End", or "" with no key
    std::string settingsPadName;  // "RS + Left", as the pad in use calls it, or ""
    bool dialWanted = false;      // FALSE: the dial's widget draws nothing (it may be on only to learn the window's width)
    bool hidden = false;          // a menu, a cutscene or a black screen: no dial
    bool padMenu = false;         // one of the menus the d-pad opens is on screen
    bool still = false;           // the game is paused and holds the scripts: none of its functions may be called now
    bool scooter = false;         // on one of the city's rental scooters, which has displays of its own
    bool inPause = false;         // the panel was opened from the pause menu
    bool dialFaulted = false;     // set while a draw runs: still set at the next tick means it crashed
};
extern App app;
// In a vehicle whose model is known, and the same one the settings go by
// "Car: '95 Cheetah", or the type alone for one that isn't the game's own
inline std::string rideText(const char* type) {
    const char* name = vehicleName(app.reading.model);
    return name ? std::string(type) + ": " + name : type;
}
inline bool rideReady() { return app.reading.inVehicle && app.reading.model && app.reading.model == app.store.rideModel(); }
void unloadNow();            // a plugin reload is about to unload the mod
bool pauseOpen();            // from the pause menu's row: opens the panel over it. FALSE: the mod isn't running
bool pauseFrame();           // every frame from then on, on any thread. FALSE: it has closed
void pauseCancel();          // the pause menu or its row went away: closes it
bool aloneFrame(double dt);  // one turn of the script loop. FALSE: it crashed in there
extern const KeroseneApiV1* (*ownHost)();  // what runs the mod. null, in the tests: the Kerosene that starts it
extern bool (*heldInWindows)(uint32_t vk);  // is this key really down now? The tests answer for themselves

// Every way into the mod goes through here, so two threads could never be in it at once: whoever comes second is turned
// away (FALSE), it never waits. That covers Kerosene's calls, the unload and the reserve page's reading; only the hotkey
// callback stays out, which just sets atomics. __finally and not a destructor: after an access violation that Kerosene
// catches, destructors don't run (/EHsc) and the lock would stay taken for ever.
extern std::recursive_mutex entryLock;
template <typename Body>
bool enter(Body&& body) {
    if (!entryLock.try_lock()) return false;
    __try {
        body();
    } __finally {
        entryLock.unlock();
    }
    return true;
}

extern double (*wallClock)();    // seconds, going on while the game is paused. Tests replace it
void logText(const char* text);  // "[Speedometer] ..." in the log
void notify(const char* text);   // a corner message
// What opens the panel. The mod keeps it itself (config.ini): Kerosene has no call to change a hotkey's key, and doesn't
// say what a new default does once the player has chosen. FALSE: taken, or it can't be used; nothing changed. 0: none.
bool setOpenKey(uint32_t key, uint32_t mods);
bool setOpenPad(uint32_t pad);
void readKeyNames();
std::string openedWith();  // "End or R3 + Left", or ""
enum class Pick { None, Key, Pad };
void openFromPage(Pick pick);  // the panel opens once Kerosene's menu is closed, waiting for a new key or buttons
void forgetCars();  // every limit, ratio and burn time learnt, in memory and in cars.txt

}  // namespace sp
