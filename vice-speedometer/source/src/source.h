// The only file that asks the game anything. It only reads, but for holdControls, while the settings are open. Everything else works from a Reading.
#pragma once
#include <string>
#include "logic.h"
#include "shops.h"
#include "types.h"

namespace sp {

struct Point {
    float x = 0, y = 0, z = 0;
};

struct Reading {
    bool player = false;
    bool inVehicle = false, driver = false;
    uint64_t vehicle[2] = {0, 0};
    uint64_t model = 0;       // 0: not known
    bool newVehicle = false;  // got into another one since the last reading

    bool speedKnown = false, speedMeasured = false;  // measured: from the movement, not from the native
    float speed = 0;                                 // m/s, never negative
    float rawSpeed = 0, moved = 0;                   // the native's, and the measured one (for Diagnostics)
    bool jumped = false;                             // a teleport
    bool frozen = false;                             // moving without moving: the game is paused

    bool forwardKnown = false;
    float forward = 0;  // m/s along the vehicle's nose; negative is backwards

    bool engineKnown = false, engineOn = true;
    bool fuelKnown = false;
    float fuel = 0, fuelCapacity = 0, fuelLevel = 0;  // percent, and the raw pair
    bool handbrake = false;
    bool wasDriven = false, wasRunning = false;       // with newVehicle: somebody drove it, or its engine ran, before the player got in
    bool electric = false;                            // runs on a battery
    bool rpmRead = false;
    float rawRpm = 0;
    bool gearsKnown = false, topKnown = false;
    int gears = kDefaultGears;
    float topMph = kDefaultTopMph;
    bool nosKnown = false, nosFitted = false, firingKnown = false, firing = false;
    bool cinematic = false, idleCamera = false;  // the game's own cameras: stunts, the idle one
    bool cutscene = false, faded = false, fading = false, loading = false;  // raw flags, see Source::hide
    int pause = 0;                         // the pause menu's flags, as the game gives them: 0 is not paused
    bool lowBeam = false, highBeam = false, left = false, right = false;
    int headlights = -1;           // the car's light setting: 0 automatic, 1 off, 2 on, 3 full beam. -1: not known
    bool healthKnown = false;
    float health = 1;              // the engine's, 0 to 1
    const Shop* shop = nullptr;    // the nearest car shop, if there is one near
    float shopMetres = 0;
    int building = 0;              // the game's number for the building the car is in, 0 or less for none. Only asked for near a shop
    bool altitudeKnown = false, climbKnown = false, noseKnown = false;
    float altitude = 0, climb = 0;  // metres over the sea, and m/s upwards
    float nose[3] = {};             // where it points: east, north, up
    bool bodyKnown = false;
    float body = 1;                 // the hull's health, 0 to 1. Only asked for in a boat
    int control = -1, phone = -1;          // 1 yes, 0 no, -1 not asked
};

class Source {
public:
    void reset() { *this = Source(); }
    // Natives: only from the script loop or Kerosene's tick. dt: seconds since the last call.
    // extra: also the player's control and the phone.
    void sample(Reading& r, double dt, bool extra = false);
    // Between samples, every tick: the hide flags, and the revs, speed and nitrous of the vehicle of the last sample.
    void quick(Reading& r, bool extra = false);
    // Kerosene's own events, used when the game's answer about the vehicle never comes.
    void entered(const uint64_t vehicle[2], bool driver);
    void left();
    void teleported() { teleported_ = true; }
    // Should the dial hide? A flag counts only once it has read "no" while driving, so a wrong id can't hide it for ever.
    bool blank(const Reading& r) const { return (raised(r) & (Faded | Fading | Loading)) != 0; }
    bool cutscene(const Reading& r) const { return (raised(r) & Cutscene) != 0; }
    bool cinematic(const Reading& r) const { return (raised(r) & (Cinematic | Idle)) != 0; }
    // Not while the car really moves: nothing moves in a pause, so there the id must mean something else.
    bool paused(const Reading& r) const { return (raised(r) & Paused) != 0 && !(r.speed > 1 && !r.frozen); }
    uint32_t trusted() const { return trusted_; }
    // Keeps every control but driving from the game for this frame. FALSE: this game has no switch for that.
    bool holdControls();
    std::string idReport() const;  // which of the ids this game has

    // A native that crashed isn't asked again until the game restarts, whatever happens to Kerosene or this Source.
    static void forgetCrashes();  // only for the tests

private:
    enum Flag : uint32_t { Cutscene = 1, Faded = 2, Fading = 4, Loading = 8, Paused = 16, Cinematic = 32, Idle = 64 };
    static uint32_t flags(const Reading& r);
    uint32_t raised(const Reading& r) const { return flags(r) & trusted_; }
    void readFlags(Reading& r, bool extra, bool all);
    bool have(int id) const;
    void noteCrash();
    // The game's answer, or `none` when this game lacks the id or asking for it crashed before.
    template <typename T, typename Call>
    T ask(int id, T none, Call call) const;
    void findVehicle(Reading& r, Entity me, double dt);
    void readMotion(Reading& r, Entity me, double dt);
    void readVehicle(Reading& r);
    void readLights(Reading& r);

    bool idsChecked_ = false, idsTrusted_ = false;
    uint64_t missing_ = 0;  // a bit per id in kIds
    uint64_t eventVehicle_[2] = {0, 0}, last_[2] = {0, 0};
    bool eventDriver_ = false, teleported_ = false;
    double nativeSilent_ = 0;
    bool havePosition_ = false;
    Point position_;
    float smooth_ = 0;
    bool measuredOnly_ = false;
    SpeedCheck speedCheck_;
    uint64_t model_ = 0;
    int gearTries_ = 0, modelTries_ = 0;
    uint64_t approach_[2] = {0, 0};  // the vehicle the player is getting into
    bool approachDriven_ = false, approachRunning_ = false;
    int noTank_ = 0;  // readings running without a tank; -1: it has one
    bool gearsKnown_ = false, topKnown_ = false;
    int gears_ = kDefaultGears;
    float topMph_ = kDefaultTopMph;
    uint32_t trusted_ = 0;  // a bit per Flag that has read "no" while driving
};

}  // namespace sp
