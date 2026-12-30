// What the mod reads in the game's memory (read only; build 1.0.2.1 only, elsewhere nothing is known): which menus are open,
// the vehicles and people there are and the points of the roads. Nothing of the game is called, and a bad address only answers FALSE.
#pragma once
#include <cstdint>
#include <vector>

namespace sp::gamemem {

extern uintptr_t (*findGame)();  // tests answer for themselves
bool open();                     // FALSE: not the build it knows
void close();
bool ready();
uintptr_t base();                // where the game is, 0: not known
constexpr uint32_t kPadMenu = 16;  // one of those the d-pad opens
uint32_t readMenus();

// GET_CLOSEST_VEHICLE crashes the game on a vehicle that is still being made or already being taken apart (crash of 2026-12-23,
// larp-image+0x4AAD563: it uses a part of it without looking whether it is there). So vehicles are looked for here.
// GET_CLOSEST_PED does the same with people (0x4BEBB60).
struct Thing {
    float x = 0, y = 0, z = 0;
    uint64_t key = 0;          // the model; 0: it couldn't be read
    bool whole = false;        // it has the parts those functions need, and so have those sitting in it
    uint32_t slot = 0, state = 0;  // its place in the game's list: another state there is another one, or none
    bool placed = true;        // FALSE: there is something, but not yet what or where
    uint8_t type = 0;          // as the game has it: 2 a vehicle, 3 a person
    bool skipped = false;      // a person the game's search leaves out: for the log only
    bool dressable = false;    // a vehicle with the part that a ready-made version is put on (the game doesn't look whether it is there)
    uint32_t version = 0;      // and the one it has now
    bool empty = false;        // a vehicle nobody sits in: mostly parked ones
    uint32_t id = 0;           // the game's number for it, for its parts and tags
    bool leaving = false;      // what is left of one that is no longer there: never whole, without a model
};
// The handle that the game's functions know a vehicle by, as 0x141FBBAC0 makes it, without asking the game: GET_CLOSEST_VEHICLE can't be asked while another
// that isn't whole stands close. FALSE: C is no longer that one, or the game hasn't given it a handle yet. Nothing found here may be used after a WAIT.
extern bool (*handleOf)(const Thing& c, uint64_t (&out)[2]);
// The parts that hang on a vehicle, by the numbers getVehicleParts gives; without asking the game. FALSE: not known now.
extern bool (*partsOf)(const Thing& c, std::vector<uint32_t>& out);
// Where the game has the tags of this one vehicle, a bit each in five numbers of 32; 0: not known.
constexpr size_t kTags = 5;
extern uintptr_t (*tagsAt)(const Thing& c, uint32_t (&now)[kTags]);
// How strong its engine is as its handling was last put together: 361.8 for a stock Patriot, 522.6 with stage 4 (read 2026-12-26; what SET_VEHICLE_CHEAT_POWER_INCREASE
// gives isn't in it). 0: not known.
extern float (*powerOf)(const Thing& c);
extern uintptr_t (*modelAt)(uint64_t key);           // what the game knows of a model, 0: it hasn't that one
extern bool (*cars)(std::vector<Thing>& out);        // all there are. FALSE: not known now
extern bool (*people)(std::vector<Thing>& out);      // the player too

// Whether the game's traffic leaves a model out (what SET_VEHICLE_MODEL_IS_SUPPRESSED sets): 1 yes, 0 no, -1 not known.
extern int (*keptOut)(uint64_t key);

struct RoadPoint { float x, y, z; };
// The points of roads (not water, not crossings) between two distances of a place, up to some thousands. FALSE: not known now.
extern bool (*roads)(float x, float y, float nearest, float farthest, std::vector<RoadPoint>& out);

}  // namespace sp::gamemem
