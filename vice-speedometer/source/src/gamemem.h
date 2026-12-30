// Reads the few things no native tells (the gear, the engine's limit, the pause menu) from the game's own memory. It only
// reads, through ReadProcessMemory: a wrong address fails instead of crashing. Only in the one build whose places are known.
// Where they are was learnt from 1World-SpeedHUD, whose author lets other projects use its code.
#pragma once
#include <cstdint>

namespace sp::gamemem {

struct Engine {
    bool gearKnown = false, revsKnown = false, nosKnown = false;
    int gear = 0;               // -1 reverse, 0 neutral
    int gears = 0;              // how many it has, as the game counts them; 0: not known, or it has no gearbox
    float rpm = 0, maxRpm = 0;  // the engine's own speed, and the highest it is made for
    float nos = 0;              // percent left in the tank. Known: the vehicle has one
    int type = -1;              // what kind of vehicle it is (kindOf). -1: not known
};

bool open();   // finds the game. FALSE: another build, or not there; everything below then says "not known"
void close();
bool ready();  // open, and the build known
Engine readEngine();   // of the vehicle the player is in
extern int (*gearCount)();  // the same one's gears; tests answer for themselves
struct CarFile {
    bool known = false;
    uint32_t id = 0;       // this very vehicle
    char plate[9] = {};    // "": not there yet, or it has none
    bool owned = false, stolen = false;
    bool army = false;     // the game counts its model as military: tanks, the APC, the '92 Patriot, the Lazer...
};
// How it lies: the compass (0 north, 90 east), the nose up and the right side down, in degrees; and its landing gear.
struct Pose {
    bool known = false;
    float heading = 0, pitch = 0, roll = 0;
    int legs = -1;  // 0 down, 1 going up, 2 coming down, 3 up, 4 broken. -1: it has none that move, or not known
};
Pose readPose();               // of the vehicle the player is in
CarFile readCar();             // of the vehicle the player is in
int readYear(uint64_t model);  // the model's year, 0: not known. It looks through a list of some hundreds: once a car
// From any thread.
constexpr uint32_t kPadMenu = 16;
uint32_t readMenus();  // a bit for each flag that says the pause menu or the map is open, and kPadMenu; 0: none, or not known
bool readCinema();     // a camera that isn't the player's
int readNotices();     // how many of the phone's messages (texts, calls, news) are on the screen now. -1: not known

extern uintptr_t (*findGame)();  // where the game is loaded, 0 if it isn't. Tests replace it

}  // namespace sp::gamemem
