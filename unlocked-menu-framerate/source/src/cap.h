// VODKA's frame rate cap (F10: Frame rate limit), raised while one of the game's menus is open. Nothing here knows the game: tests answer for it.
#pragma once
#include <cstdint>
#include <cstddef>

namespace mf {

struct Cap { uint32_t mine = 0, fps = 0; uint64_t s = 0; uint32_t ns = 0; uint32_t own = 0; };
// MINE: 1: the player's setting, 0: the game's own ("default" in F10). S, NS: the time for a frame in use. OWN: with MINE 0, the game's own cap; 0: none
uint32_t rateOf(uint64_t s, uint32_t ns);  // the frames a second a time stands for; 0: none

// VODKA's own two functions for it, by their bytes: each has to be there exactly once. FALSE: not this VODKA.
// FUNCTION: the player's cap, (fps). GIVEBACK: the game's own again, (there is one, fps)
struct Found { size_t function = 0, state = 0, giveBack = 0; };  // from the start of CODE; the state may lie far outside it
bool search(const uint8_t* code, size_t size, Found& out);
// In a VODKA whose bytes are others: by what the two do with their arguments, whatever registers and order the compiler took. FUNCTIONS: where each one of the
// program starts and ends, from the start of CODE, in order. The same care: exactly one pair, with the same state and the same call
struct Function { uint32_t begin, end; };
bool searchByWork(const uint8_t* code, size_t size, const Function* functions, size_t count, Found& out);
// VODKA's other renderer, Native: there the player's cap is one number, asked again for every frame. Read by a function of its own, (is there one, how many), whose
// address goes to the frame clock next to the length of a sixtieth of a second. MOST: where the number is, from the start of CODE. FALSE: not there exactly once
// Darner and the ports made from it (Victory, Suspect) have the same clock, but there that function does more: it first asks whether the game rests (then 5 a second), and takes
// the least of the player's number, the screen's and the one for another window in front. The player's is the first of its list ([rsp+3Ch])
bool searchNative(const uint8_t* code, size_t size, size_t& most, size_t* ask = nullptr);  // ASK: where that function is; 0: there are several
// Whether the numbers there are what they should be for that function. The time may be longer than the cap asks for: the game can ask for 1/30 s itself, and
// then the longer one counts (0xCC7BD0)
bool sensible(const Cap& c);

// What to go up to on a screen with so many pictures a second. Never a number F10 offers, so that a choice of the player's there is told from the mod's.
uint32_t target(uint32_t refresh);

class Raiser {
public:
    bool (*read)(Cap& out) = nullptr;
    bool (*set)(uint32_t fps) = nullptr;       // FALSE: it failed, never asked again
    bool (*giveBack)(uint32_t fps) = nullptr;  // the game's own cap again
    // Some twenty times a second. MENU: one is open. WANTED: the mod is on.
    enum Event { Nothing, Raised, PutBack, TheirsNow, Broken };  // BROKEN: what was raised was put back as well as it could be
    Event step(bool menu, bool wanted, uint32_t refresh);
    uint32_t before() const { return m_before; }  // what goes back; 0: nothing is raised
    uint32_t raisedTo() const { return m_ours; }
    bool broken() const { return m_broken; }
    bool left() const { return m_left; }  // the player chose in F10 with this menu open: nothing is lifted until it is closed
    void lastTry() { if (m_before) putBack(); }

private:
    bool putBack() { return m_own ? giveBack(m_before) : set(m_before); }
    uint32_t m_before = 0, m_ours = 0;
    bool m_own = false;     // what goes back is the game's own cap, not a choice of the player's
    int64_t m_chosen = -1;  // what F10 had when this menu was first looked at; 0: no number, -1: not looked yet
    bool m_left = false;    // the player chose another cap in this menu: theirs, until it is closed
    bool m_broken = false;
    int m_bad = 0;
};

// The least time the game's clock goes on by in a frame, in seconds: 1 / its own frame rate setting. With more frames than that in a menu, the map would move
// too fast. So it goes down and back with the cap.
class Clock {
public:
    bool (*read)(float& out) = nullptr;
    bool (*write)(float v) = nullptr;
    bool ready() const;           // it is there, and a number that can be one
    void raise(uint32_t fps);     // for so many frames a second
    void keep();                  // as long as it is raised: the game writes its own again whenever its settings change; that one goes back then
    void back(uint32_t fps = 0);  // FPS: what was chosen in F10 meanwhile, whose own number may already be there
    bool raised() const { return m_ours > 0; }

private:
    float m_theirs = 0, m_ours = 0;
};

// Native has a second limit: the time for a frame the game itself has asked for. From 1/60 s and a bit on, the longer of the two counts (0x240DB0), so with the
// game at 1/30 s the player's cap alone changes nothing. Seen 2026-12-31: cap 146, asked 33333 us, in use 33333 us. So that one goes down and back as well.
struct Pace { uint64_t askedS = 0; uint32_t askedNs = 0; uint64_t usedS = 0; uint32_t usedNs = 0; };
// Without a number in F10 (Sync, no limit) the game's time alone counts, whatever it is. So it becomes one picture of the screen's, in every case.
bool sensiblePace(const Pace& p);           // numbers that can be those times
uint32_t oursFor(uint32_t fps);             // ns for so many frames a second; never whole microseconds, which is all the game asks for, so that it is told from the game's
class Asked {
public:
    bool (*read)(Pace& out) = nullptr;
    bool (*swap)(uint32_t from, uint32_t to) = nullptr;  // the asked ns, only if it is still FROM. FALSE: it couldn't be written to
    void lift(uint32_t fps);                             // as long as a menu is open: the game may ask again meanwhile, and that one goes back then
    void back();
    bool lifted() const { return m_theirs != 0; }
    uint32_t theirs() const { return m_theirs; }

private:
    uint32_t m_theirs = 0, m_ours = 0;
};

}  // namespace mf
