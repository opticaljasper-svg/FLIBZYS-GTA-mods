// The lists the game's own traffic picks from (its "cargrp.dat", in memory; build 1.0.2.1 only). This is the only file of the mod that
// writes in the game's memory: 8 bytes at a time (4 for a vehicle's tags), and only what was read there a moment before.
//
// From the game's own functions, only read, never called:
//   base+0xA1EFCC8 -> the traffic's slots, 0x100 bytes each; base+0xA1EFCC4 u32, how many (0x145351A80). Each asks for one model at a time.
//     +0x10 u32: 1, its group is number +0x18; 2, +0x18 is the number of an area's list. +0x64 u32 the model it has now, 22 bits.
//   Its model is chosen anew when that is kept off the road or 30 s without use (0x14063AF60).
//   base+0xA1E89D8 -> {pointer to blocks of 0x18 bytes, u16 at +8 how many}. List n is number n%64 of block n/64 (0x14522EEE0):
//     A block is an area with some 13 lists, one per sort of vehicle. The slots point at some of those now and at others later (seen 2026-12-25).
//     block +0x0C u32 count, +0x10 -> lists of 0x58 bytes: +0x0C u32 count, +0x10 -> 0x38 bytes per group: u32 hash, u8 how often.
//   base+0xA9EC8E0 -> the groups (../TrafficReader/src/reader.h). Entry of 0x48 bytes: +0 u64 model key, looked up each time it is
//     used (0x1400BF7D0); +8 -> a fixed look of that model, or 0: any (0x14506CE90).
#pragma once
#include <cstdint>
#include <vector>

namespace sp::groups {

struct Entry { uint64_t key = 0, look = 0; };
struct Group {
    uint32_t index = 0, hash = 0;
    uintptr_t at = 0, entries = 0;
    std::vector<Entry> all;
};
constexpr uint32_t kOfTheArea = 3;  // the kind of what isn't a slot now: another list of an area that a slot is for
struct Slot { uint32_t kind = 0; uint64_t key = 0; std::vector<uint32_t> groups; uint32_t index = 0; };  // key: of the model it has now, 0: none

void open(uintptr_t base);  // 0: not the build it knows
extern bool (*slots)(std::vector<Slot>& out);             // FALSE: not known now
extern bool (*read)(uint32_t index, Group& out);          // one group, as it is now
// Entry number I of the group, if the group is still where it was and has BEFORE there. LOOK: its second half instead of the key.
extern bool (*write)(const Group& g, uint32_t i, bool look, uint64_t before, uint64_t value);
// One of a vehicle's tags, a bit each (AT: the 32 that MARK is one of; BEFORE: how they were read a moment before). A shop takes no vehicle with the tag
// 0xD21F1E31, which the '92 Patriot shares with dump trucks, semis and buses (0x142B23260, reason 2; found on 2026-12-25). Only takes it off that one vehicle.
extern bool (*untag)(uintptr_t at, uint32_t before, uint32_t mark);

// ---------- What the shops have for a vehicle ----------
// Read in the running game on 2026-12-25; that the shops go by this list is inferred.
//   base+0xAB83EC0 -> where the 32-bit places below count from. base+0xA922F30 -> the vehicles: +0x14 u32 how many, +0x18 -> their places, by key.
//   Vehicle: +0x20 u64 its key, +0x40 u32 how many kits, +0x48 -> pointers to them (the '92 Patriot has 2).
//   Kit:     +0x58 u32 how many sets, +0x60 -> pointers to them, in the order of the slots they are for. The sets are shared by all kits.
//   Set:     +0x10 -> what it is made from, +0x20 u32 its key. That: +8 u32 key, +0x0C u32 marks (0x10000: no shop shows it), +0x10 u32 how many slots,
//            +0x18 -> those, +0x20 u32 how many parts, +0x28 -> those, +0x40 u32 which shops.
// The Patriot's kits have no engine set at all, so no shop offers it one. They do have 610A6658, a single part that none of 18 Patriots had on, and that
// comes right before where other vehicles have their engine set: the pointer to it is swapped for the one to 0B96D453, the stages 1 to 4 of 28 other vehicles.
struct Swap { uintptr_t at = 0; uint64_t before = 0, value = 0; };
enum class Offered { NotKnown, Refused, There };  // NotKnown: not loaded, or not as described above. Refused: at least one kit still has none
// Offers those engine stages for the vehicle CAR, with the set taken from the first of LIKE that has it. DONE: gets what was swapped, for takeBack.
extern Offered (*offerEngine)(uint64_t car, const uint64_t* like, size_t likes, std::vector<Swap>& done);
extern void (*takeBack)(uint64_t car, std::vector<Swap>& done);  // only in the vehicle's kits as they are now, and where it is still as offerEngine left it


// ---------- The Patriot's transmission level 3 ----------
// Read in the running game on 2026-12-26. base+0x8FE66B8 -> pointers to records, u16 at +0x8FE66C0 how many. The game puts a vehicle's handling together anew
// from these whenever a part goes on or off (0x3D3B740).
//   Record: +8 u32 key, +0x10 u32 twice how many groups, +0x18 -> pointers to them. Group (0x18 bytes): +8 u32 twice 2, +0x10 -> two of 0x28 bytes: u32 what for,
//           +0x18 u32 twice how many, +0x20 -> items of 0x50 bytes: u32 what, u32 how (1 adds, 2 so much of it more), float.
// Level 3 is FBEF2E18, faster shifting, but on a Patriot 622F3218: the same shifting, other revs to shift at, and a second group no other record has: a gearbox with six
// gears (3.7 2.32 1.65 1.27 1 0.82, +0x10 -> them, +0x18 u16 7 with reverse) for its three (2.78 1.52 1), with a final drive of 2.42 instead of 4.77. A third
// less pull in first, so it is slower than level 2.
// How the final drive comes about (read 2026-12-27, two Patriots, to the last digit): 188.9 / top speed / last gear. The top speed is the box's +8 float where that is
// above 0: 100 here, m/s, and 38.8 to 44.2 on a Patriot otherwise. The game copies the box into the truck's handling (0x3D3BAD0), only as many gears as +0x18 says;
// u16 +0x1A is how many there is room for, and what it frees goes by.
// The box comes first and the parts' percentages on top of it, added up (0x3D3B740 goes through the parts twice): level 2 2, level 3 4, stage 4 10. The revs end at some
// 372 mph / last gear / final drive (3450; the author's recording: 87.2 mph with 4.271, 85.6 with 4.35).
// So the box gets four gears ("the best patriot gearbox should have 4 MAYBE 5 gears"), 3.5 2.25 1.5 1, and a top speed of 47. With stage 4 that is a final
// drive of 3.53 and the end of the revs at 106 mph, where the wind takes nearly all it has from 95 on ("it should top out around 100", "RPM's should have a
// hard time topping it out"). In first it is 14.1 all in all without a stage, level 2 13.5 at the most. Only numbers are changed, and in the game's own memory. TRUE: it is so, now or already. DONE: what was changed.
extern bool (*bestGears)(std::vector<Swap>& done);
// Only what is still as bestGears left it. DONE is empty afterwards, unless the records can't be read now: then try again.
extern void (*ownGears)(std::vector<Swap>& done);

}  // namespace sp::groups
