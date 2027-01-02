// Reads the few things no native tells (the gear, the engine's limit, the pause menu) from the game's own memory. It only
// reads, through ReadProcessMemory: a wrong address fails instead of crashing. The one thing it writes: where the game's
// bottom right corner goes (setCorner). Only in the one build whose places are known.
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
int readPhone();       // 1: the phone is in the player's hand, 0: it isn't, -1: not known
int readNotices();     // how many of the phone's messages (texts, calls, news) are on the screen now. -1: not known

// The bottom right corner of the game's HUD (the race info, texts, calls): what shows in it, where it would be if it hadn't been moved (ModDev/libreta/hud.md).
// In the HUD's own units, 3840 x 2160 as a rule.
struct Corner {
    bool found = false;  // it is there, understood or not
    bool known = false, shown = false;  // shown: there is something in it, and x to h is its box
    float x = 0, y = 0, w = 0, h = 0;
    float hudW = 0, hudH = 0;
    float went = 0;  // how far up it really is now
};
Corner readCorner();       // from the script loop only, as the two below
// Two ways, as only the game can tell which one it takes notice of: the margin below it, or its place itself
enum class Way { Margin, Place };
bool setCorner(float up, Way way = Way::Margin);  // that many of those units up from its place; 0: back. Every frame. FALSE: not possible now
bool cornerFailed();       // one of the game's functions went wrong once: none is called again
struct CornerNumbers { float below, y, height, screenY; uint32_t flags, todo, align; float offset, slot, size, cornerY; };
bool cornerNumbers(CornerNumbers& n);  // for the log
extern bool (*tellGame)(uintptr_t game, uintptr_t part, Way way);  // that this was changed; part 0: only whether it can. Tests answer for themselves
bool cornerMoved();
int cornerUndone();        // how often the game put its own number back

extern uintptr_t (*findGame)();  // where the game is loaded, 0 if it isn't. Tests replace it

}  // namespace sp::gamemem
