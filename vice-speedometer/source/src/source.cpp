#include "source.h"
#include "electric.h"

#include "app.h"
#include "controls.h"
#include "gamemem.h"
#include "natives.h"

namespace sp {
namespace {

// "VISE-name" ids: unnamed in natives.h, named only by VODKA's own table. Unproven, so each has a fallback.
constexpr uint64_t kEngineRunning = 0xD33613CFE552CF8Aull;
constexpr uint64_t kPetrolCapacityAndLevel = 0x9D3825FF88C2ACF0ull;
constexpr uint64_t kHasNitrous = 0xCAC43A3DF62352DDull;
constexpr uint64_t kNitrousActive = 0x6A3A984C13B3B0E7ull;
constexpr uint64_t kCutscenePlaying = 0x5729033625EDA6F2ull;
constexpr uint64_t kPauseFlags = 0x720E1FEEB8C2F549ull;    // the tables call it a yes/no; its name says flags
constexpr uint64_t kControlOn = 0xBF3072E0CFFAE89Eull;
constexpr uint64_t kPhoneActive = 0x7030AF245D52AA90ull;
constexpr uint64_t kModel = 0x6DEF2C9A2589560Cull;     // GET_ENTITY_MODEL: natives.h cuts its 64-bit key to 32
constexpr uint64_t kVelocity = 0x95BE623A0D24F67Eull;  // natives.h types its first argument wrongly

// VISE's own menu names these and calls the groups verified; it only sets them. The reader takes the same group numbers.
constexpr uint64_t kLightsState = 0x67AB7A0838693A63ull;
constexpr uint64_t kHandbrakeOn = 0x2BDACD959D4223F0ull;
constexpr uint64_t kHeadlightState = 0x869C1F4818C690F1ull;
constexpr uint32_t kLowGroup = 0xC6A2C4F2u, kHighGroup = 0xE3A0BAC9u, kLeftGroup = 0xE91D4563u, kRightGroup = 0xF9C8D7FCu;

enum Id { IdUsing, IdExists, IdSitting, IdSeat, IdSpeed, IdVelocity, IdForward, IdCoords, IdHeading, IdEngine, IdFuel,
          IdHasNos, IdNosActive, IdRpm, IdTop, IdCutscene, IdFaded, IdFading, IdLoading, IdModel, IdPause, IdControl, IdPhone, IdLights, IdHeadlights, IdHealth, IdHold, IdCinematic, IdIdle, IdInterior, IdBuilding, IdHandbrake, IdBody, IdCount };
constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;
constexpr struct { uint64_t id; const char* name; } kIds[IdCount] = {
    {0xE5D157829F6B52FEull, "vehicle"}, {0xD1F0E9882BD42914ull, "exists"}, {0x86DCF03D57F755E2ull, "sitting"},
    {0x8F49AC9944BF22DDull, "seat"}, {0x5ACC207E04945AEFull, "speed"}, {kVelocity, "velocity"},
    {0xA44F6468DBED263Full, "forward"}, {0x6C660BB25792A0F9ull, "coords"}, {0x91D0AAF83DCF226Aull, "heading"},
    {kEngineRunning, "engine"}, {kPetrolCapacityAndLevel, "fuel"}, {kHasNitrous, "nos fitted"},
    {kNitrousActive, "nos firing"}, {0xC69FD0AC27EBDCDCull, "rpm"},
    {0x6EAD60F401AD0CBBull, "top speed"}, {kCutscenePlaying, "cutscene"}, {0x20D007B80AB8D37Full, "faded"},
    {0x184772FFFD0C6410ull, "fading"}, {0x6F9A64F38E2B40A7ull, "loading"},
    {kModel, "model"}, {kPauseFlags, "pause"}, {kControlOn, "control"}, {kPhoneActive, "phone"},
    {kLightsState, "lights"}, {kHeadlightState, "headlights"}, {0xBC4DDF7E6F240053ull, "engine health"},
    {0xF863094301664992ull, "hold controls"}, {0xCE552407408387F8ull, "cinematic camera"}, {0xE140157F368C1995ull, "idle camera"},
    {0x7A1B32DF74B52D9Aull, "inside camera"}, {0xA89B909E4BE89767ull, "building"},
    {kHandbrakeOn, "handbrake"}, {0x81CC3E91BDEEC47Aull, "body health"}};
static_assert(IdCount <= 64, "a bit per id");

// The id being asked for right now, or -1. Still set when the next sample starts: the game crashed answering, Kerosene
// caught it, and the rest of that tick was lost. One crash an id is all it gets: three in 30 s switch the addon off.
volatile int g_asking = -1;
uint64_t g_crashed = 0;  // a bit per id in kIds

// Only the low byte of a yes/no answer is sure to be set.
bool yes(BOOL answer) { return (answer & 0xFF) != 0; }

bool finite(const Vector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
float length(float x, float y, float z) { return std::sqrt(x * x + y * y + z * z); }

}  // namespace

void Source::forgetCrashes() { g_asking = -1, g_crashed = 0; }
bool Source::have(int id) const { return !((missing_ | g_crashed) >> id & 1); }

template <typename T, typename Call>
T Source::ask(int id, T none, Call call) const {
    if (!have(id)) return none;
    g_asking = id;
    const T answer = call();
    g_asking = -1;
    return answer;
}

void Source::entered(const uint64_t vehicle[2], bool driver) {
    eventVehicle_[0] = vehicle[0], eventVehicle_[1] = vehicle[1];
    eventDriver_ = driver;
}
void Source::left() { eventVehicle_[0] = eventVehicle_[1] = 0, eventDriver_ = false; }

std::string Source::idReport() const {
    if (!idsTrusted_) return "ids: nativeExists doesn't work here, not checked";
    std::string s = "ids:";
    for (int i = 0; i < IdCount; i++) s += std::string(" ") + kIds[i].name + ((g_crashed >> i & 1) ? "=crashed" : (missing_ >> i & 1) ? "=no" : "=yes");
    return s;
}

uint32_t Source::flags(const Reading& r) {
    return (r.cutscene ? Cutscene : 0u) | (r.faded ? Faded : 0u) | (r.fading ? Fading : 0u) | (r.loading ? Loading : 0u) | (r.pause ? Paused : 0u) | (r.cinematic ? Cinematic : 0u) | (r.idleCamera ? Idle : 0u);
}
// Asked on foot too: a cutscene can take the player out of the car. Not all: in the frames between two samples only what mustn't come
// late, the rest stays as the last sample had it, 50 ms ago at most.
void Source::readFlags(Reading& r, bool extra, bool all) {
    const auto phone = [&] {
        const Ped me = extra && have(IdPhone) ? PLAYER::PLAYER_PED_ID() : Ped{};
        r.phone = me.valid() ? yes(ask<BOOL>(IdPhone, FALSE, [&] { return vh::invoke<BOOL>(kPhoneActive, me); })) : -1;
        if (const int hand = extra ? gamemem::readPhone() : -1; r.phone != 1 && hand >= 0) r.phone = hand;  // the function stops saying so after a moment
    };
    r.cutscene = yes(ask<BOOL>(IdCutscene, FALSE, [] { return vh::invoke<BOOL>(kCutscenePlaying); }));
    r.pause = ask(IdPause, 0, [] { return vh::invoke<int>(kPauseFlags); });
    phone();
    if (!all) return;
    r.faded = yes(ask<BOOL>(IdFaded, FALSE, [] { return CAM::IS_SCREEN_FADED_OUT(); }));
    r.fading = yes(ask<BOOL>(IdFading, FALSE, [] { return CAM::IS_SCREEN_FADING_OUT(); }));
    r.loading = yes(ask<BOOL>(IdLoading, FALSE, [] { return DLC::GET_IS_LOADING_SCREEN_ACTIVE(); }));
    // The view from the driver's seat counts as a cinematic camera too: that one isn't a reason to hide.
    r.cinematic = yes(ask<BOOL>(IdCinematic, FALSE, [] { return CAM::IS_CINEMATIC_CAM_RENDERING(); })) &&
                  !yes(ask<BOOL>(IdInterior, FALSE, [] { return CAM::IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING(); }));
    r.idleCamera = yes(ask<BOOL>(IdIdle, FALSE, [] { return CAM::IS_CINEMATIC_IDLE_CAM_RENDERING(); }));
    r.control = -1;
    if (extra && have(IdControl)) r.control = yes(ask<BOOL>(IdControl, FALSE, [] { return vh::invoke<BOOL>(kControlOn, 0); }));  // 0: the player, in story mode
}

void Source::noteCrash() {
    if (g_asking < 0) return;
    g_crashed |= 1ull << g_asking;
    logText((std::string("the game crashed when asked for \"") + kIds[g_asking].name + "\": not asked again until the game restarts").c_str());
    g_asking = -1;
}

bool Source::holdControls() {
    if (app.still) return true;  // the pause menu has the controls
    if (!have(IdHold)) return false;
    return ask(IdHold, false, [] {
        // FALSE: each control alone, not the ones that go with it, or driving might go too. All of them are listed.
        for (const uint32_t control : kOtherControls) PAD::DISABLE_CONTROL_ACTION(0, control, FALSE);
        return true;
    });
}

void Source::quick(Reading& r, bool extra) {
    noteCrash();
    readFlags(r, extra, false);
    if (!r.inVehicle) return;
    Vehicle car;
    car.a = r.vehicle[0], car.b = r.vehicle[1];
    if (!yes(ask<BOOL>(IdExists, TRUE, [&] { return ENTITY::DOES_ENTITY_EXIST(car); }))) return;
    if (!r.speedMeasured) {
        const float speed = ask<float>(IdSpeed, NAN, [&] { return ENTITY::GET_ENTITY_SPEED(car); });
        if (inRange(speed, 0, 300)) r.speed = r.rawSpeed = speed;
    }
    r.rpmRead = have(IdRpm);
    r.rawRpm = ask(IdRpm, 0.0f, [&] { return VEHICLE::GET_VEHICLE_ENVEFF_SCALE(car); });
    if (r.nosFitted) r.firing = yes(ask<BOOL>(IdNosActive, FALSE, [&] { return vh::invoke<BOOL>(kNitrousActive, car); }));
}

void Source::sample(Reading& r, double dt, bool extra) {
    r = Reading();
    noteCrash();
    if (!idsChecked_) {
        idsChecked_ = true;
        // If it doesn't even know PLAYER_PED_ID, the check itself doesn't work here (the simulator's always says no).
        idsTrusted_ = nativeExists(kPlayerPedId) != FALSE;
        for (int i = 0; idsTrusted_ && i < IdCount; i++)
            if (!nativeExists(kIds[i].id)) missing_ |= 1ull << i;
        logText(idReport().c_str());
    }
    readFlags(r, extra, true);
    const Ped me = PLAYER::PLAYER_PED_ID();
    r.player = me.valid();
    if (!r.player) {
        havePosition_ = false;
        return;
    }
    findVehicle(r, me, dt);
    r.newVehicle = r.inVehicle && (r.vehicle[0] != last_[0] || r.vehicle[1] != last_[1]);
    if (r.newVehicle) {
        gearTries_ = modelTries_ = noTank_ = 0, model_ = 0, gearsKnown_ = topKnown_ = false;
        gears_ = kDefaultGears, topMph_ = kDefaultTopMph;
        speedCheck_.restart();
        measuredOnly_ = false;
    }
    readMotion(r, me, dt);
    if (r.inVehicle) readVehicle(r);
    if (r.newVehicle) {
        const bool seen = approach_[0] == r.vehicle[0] && approach_[1] == r.vehicle[1];
        r.wasDriven = seen ? approachDriven_ : r.speed > 1 || !r.driver;
        r.wasRunning = seen ? approachRunning_ : r.engineKnown && r.engineOn;
    }
    if (r.inVehicle) approach_[0] = approach_[1] = 0;
    // Only now: after a crash above, the next sample still says it's a new vehicle.
    last_[0] = r.vehicle[0], last_[1] = r.vehicle[1];
    if (!r.inVehicle) return;
    if (r.speed > 1 && !r.frozen)
        trusted_ |= ~flags(r) & (Cutscene | Faded | Fading | Loading | Paused | Cinematic | Idle);
}

void Source::findVehicle(Reading& r, Entity me, double dt) {
    Vehicle car = ask(IdUsing, Vehicle{}, [&] { return PED::GET_VEHICLE_PED_IS_USING(me, FALSE); });
    const auto exists = [&] { return yes(ask<BOOL>(IdExists, TRUE, [&] { return ENTITY::DOES_ENTITY_EXIST(car); })); };
    bool seated = car.valid() && exists() && yes(ask<BOOL>(IdSitting, TRUE, [&] { return PED::IS_PED_SITTING_IN_VEHICLE(me, car); }));
    nativeSilent_ = seated ? 0 : nativeSilent_ + dt;
    bool byEvent = false;
    if (!seated && (eventVehicle_[0] || eventVehicle_[1]) && nativeSilent_ >= 1) {
        // Kerosene saw the player get in and the game's own answer never came.
        car.a = eventVehicle_[0], car.b = eventVehicle_[1];
        seated = byEvent = exists();
    }
    if (!seated) {
        // Getting in, or taking it from somebody: how it was before the player sat in it
        if (!car.valid() || !exists()) return;
        if (approach_[0] != car.a || approach_[1] != car.b) approach_[0] = car.a, approach_[1] = car.b, approachDriven_ = approachRunning_ = false;
        const Ped other = ask(IdSeat, Ped{}, [&] { return VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1); });
        const float speed = ask<float>(IdSpeed, 0, [&] { return ENTITY::GET_ENTITY_SPEED(car); });
        approachDriven_ = approachDriven_ || (other.valid() && !(other == me)) || inRange(speed, 1, 300);
        approachRunning_ = approachRunning_ || yes(ask<BOOL>(IdEngine, FALSE, [&] { return vh::invoke<BOOL>(kEngineRunning, car); }));
        return;
    }
    r.inVehicle = true;
    r.vehicle[0] = car.a, r.vehicle[1] = car.b;
    const bool eventSays = eventDriver_ && eventVehicle_[0] == car.a && eventVehicle_[1] == car.b;
    const Ped atWheel = ask(IdSeat, Ped{}, [&] { return VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1); });
    r.driver = atWheel.valid() ? atWheel == me : (byEvent || !atWheel.valid()) && eventSays;
}

void Source::readMotion(Reading& r, Entity me, double dt) {
    const Vector3 at = ask(IdCoords, Vector3{}, [&] { return ENTITY::GET_ENTITY_COORDS(me, FALSE); });
    const bool good = have(IdCoords) && finite(at);
    float dx = 0, dy = 0;
    bool still = false;
    r.jumped = teleported_;
    teleported_ = false;
    if (good && havePosition_ && dt > 1e-4) {
        dx = at.x - position_.x, dy = at.y - position_.y;
        const float step = length(dx, dy, at.z - position_.z), mps = step / static_cast<float>(dt);
        still = step == 0;
        if (mps > 150) r.jumped = true;
        if (r.jumped) smooth_ = 0, dx = dy = 0, speedCheck_.restart();
        else smooth_ += (mps - smooth_) * static_cast<float>(1 - std::exp(-dt / 0.2));
    }
    havePosition_ = good;
    if (good) position_ = {at.x, at.y, at.z};
    r.moved = smooth_;
    if (!r.inVehicle) return;

    Vehicle car;
    car.a = r.vehicle[0], car.b = r.vehicle[1];
    if (good) r.shop = ShopWatch::nearest(at.x, at.y, at.z, r.shopMetres);
    if (r.shop && r.shopMetres > ShopWatch::kAsk) r.shop = nullptr;
    if (r.shop) r.building = ask(IdBuilding, 0, [&] { return INTERIOR::GET_INTERIOR_FROM_ENTITY(car); });
    const float native = ask<float>(IdSpeed, NAN, [&] { return ENTITY::GET_ENTITY_SPEED(car); });
    const bool nativeGood = inRange(native, 0, 300);
    r.rawSpeed = native;
    r.frozen = nativeGood && native > 1 && still;
    if (nativeGood && good && !r.frozen && !r.jumped && !measuredOnly_ && speedCheck_.feed(dt, native, smooth_) == SpeedCheck::Wrong) {
        measuredOnly_ = true;
        logText("the game's speed doesn't match the movement: using the measured speed in this vehicle");
    }
    r.speedMeasured = !nativeGood || measuredOnly_;
    r.speedKnown = nativeGood || good;
    r.speed = r.speedMeasured ? smooth_ : native;

    // Along the nose: velocity and forward vector, or the movement and the heading.
    const Vector3 nose = ask(IdForward, Vector3{}, [&] { return ENTITY::GET_ENTITY_FORWARD_VECTOR(car); });
    const Vector3 velocity = ask(IdVelocity, Vector3{}, [&] { return vh::invoke<Vector3>(kVelocity, car, static_cast<BOOL>(FALSE)); });
    const bool noseGood = finite(nose) && std::fabs(length(nose.x, nose.y, nose.z) - 1) < 0.1f;
    const bool velocityGood = finite(velocity) &&
        std::fabs(length(velocity.x, velocity.y, velocity.z) - r.speed) < 0.25f * r.speed + 1;
    r.altitudeKnown = good && std::fabs(at.z) < 20000, r.altitude = r.altitudeKnown ? at.z : 0;
    r.climbKnown = velocityGood, r.climb = velocityGood ? velocity.z : 0;
    r.noseKnown = noseGood, r.nose[0] = nose.x, r.nose[1] = nose.y, r.nose[2] = nose.z;
    float nx = nose.x, ny = nose.y, nz = nose.z;
    if (!noseGood) {
        const float h = ask<float>(IdHeading, NAN, [&] { return ENTITY::GET_ENTITY_HEADING(car); });
        if (!std::isfinite(h)) return;
        nx = -std::sin(h), ny = std::cos(h), nz = 0;
    }
    if (velocityGood && r.speed > 0) {
        r.forward = velocity.x * nx + velocity.y * ny + velocity.z * nz;
        r.forwardKnown = true;
    } else if (good && dt > 1e-4 && !r.jumped) {
        r.forward = (dx * nx + dy * ny) / static_cast<float>(dt);
        r.forwardKnown = true;
    }
}

void Source::readVehicle(Reading& r) {
    Vehicle car;
    car.a = r.vehicle[0], car.b = r.vehicle[1];

    r.engineKnown = have(IdEngine);
    r.engineOn = yes(ask<BOOL>(IdEngine, TRUE, [&] { return vh::invoke<BOOL>(kEngineRunning, car); }));
    // "Off" at 18 mph or more is more likely a wrong id than a car rolling with a dead engine.
    if (r.engineKnown && !r.engineOn && r.speed > 8) r.engineOn = true;

    alignas(16) float capacity[16] = {}, level[16] = {};  // 64 bytes each: nobody knows how much the game writes
    if (ask(IdFuel, false, [&] {
            vh::invoke<void>(kPetrolCapacityAndLevel, car, reinterpret_cast<Any>(capacity), reinterpret_cast<Any>(level));
            return true;
        })) {
        r.fuelCapacity = capacity[0], r.fuelLevel = level[0];
        r.fuelKnown = fuelPercent(capacity[0], level[0], r.fuel);
    }
    r.nosKnown = have(IdHasNos), r.firingKnown = have(IdNosActive), r.rpmRead = have(IdRpm);
    r.nosFitted = yes(ask<BOOL>(IdHasNos, FALSE, [&] { return vh::invoke<BOOL>(kHasNitrous, car); }));
    r.firing = yes(ask<BOOL>(IdNosActive, FALSE, [&] { return vh::invoke<BOOL>(kNitrousActive, car); }));
    r.rawRpm = ask(IdRpm, 0.0f, [&] { return VEHICLE::GET_VEHICLE_ENVEFF_SCALE(car); });

    // Only a boat is asked, by what this very vehicle is: the settings' kind may still be the last one's, and a helicopter
    // was brought down before by a question about a part it hasn't
    if (kindOf(gamemem::readEngine().type) == Kind::Boat) {
        const float body = ask<float>(IdBody, NAN, [&] { return VEHICLE::GET_VEHICLE_BODY_HEALTH(car); });
        r.bodyKnown = inRange(body, -10000, 10000);
        if (r.bodyKnown) r.body = std::clamp(body > 1 ? body / 1000 : body, 0.0f, 1.0f);
    }
    readLights(r);
    r.handbrake = yes(ask<BOOL>(IdHandbrake, FALSE, [&] { return vh::invoke<BOOL>(kHandbrakeOn, car); }));

    if (!model_ && modelTries_ < 20) modelTries_++, model_ = ask<uint64_t>(IdModel, 0, [&] { return vh::invoke<uint64_t>(kModel, car); });
    r.model = model_;
    // A car whose tanks add up to nothing, ten readings running, has none. One reading with a tank settles it.
    if (have(IdFuel) && noTank_ >= 0) noTank_ = capacity[0] > 0 ? -1 : capacity[0] == 0 && level[0] == 0 && r.engineOn ? std::min(noTank_ + 1, 10) : noTank_ >= 10 ? 10 : 0;  // once sure, also with the engine off
    r.electric = knownElectric(model_) || (noTank_ >= 10 && electricWithoutTank(model_));

    // These don't change while driving: asked for up to a second after getting in, then kept.
    if (gearTries_ < 20 && !(gearsKnown_ && topKnown_)) {
        gearTries_++;
        // Never the game's own function for it (0x5480F51BCA4DD119): it reads the gearbox without looking whether there is one, and a
        // helicopter has none. That crashed the game twice on 2026-12-23 (larp-image+0x4AAEC44).
        const int n = gamemem::gearCount();
        if (!gearsKnown_ && n >= 1 && n <= kMaxGears) gearsKnown_ = true, gears_ = n;
        const float top = ask(IdTop, 0.0f, [&] { return VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED(car); });
        if (!topKnown_ && inRange(top, 5, 200)) topKnown_ = true, topMph_ = top * kMpsToMph;
    }
    r.gearsKnown = gearsKnown_, r.gears = gears_;
    r.topKnown = topKnown_, r.topMph = topMph_;
}

void Source::readLights(Reading& r) {
    Vehicle car;
    car.a = r.vehicle[0], car.b = r.vehicle[1];
    const auto lit = [&](uint32_t group) { return yes(ask<BOOL>(IdLights, FALSE, [&] { return vh::invoke<BOOL>(kLightsState, car, group); })); };
    r.headlights = ask(IdHeadlights, -1, [&] { return vh::invoke<int>(kHeadlightState, car); });
    if (r.headlights < 0 || r.headlights > 7) r.headlights = -1;
    r.highBeam = lit(kHighGroup) || r.headlights == 3;
    r.lowBeam = !r.highBeam && (lit(kLowGroup) || r.headlights == 2);
    r.left = lit(kLeftGroup), r.right = lit(kRightGroup);
    const float health = ask<float>(IdHealth, NAN, [&] { return VEHICLE::GET_VEHICLE_ENGINE_HEALTH(car); });
    r.healthKnown = inRange(health, -10000, 10000);
    if (r.healthKnown) r.health = std::clamp(health > 1 ? health / 1000 : health, 0.0f, 1.0f);
}

}  // namespace sp
