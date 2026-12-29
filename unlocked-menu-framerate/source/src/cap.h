// VODKA's frame rate cap (F10: Frame rate limit), raised while one of the game's menus is open. Nothing here knows the game: tests answer for it.
#pragma once
#include <cstdint>
#include <cstddef>

namespace mf {

struct Cap { uint32_t mine = 0, fps = 0; uint64_t s = 0; uint32_t ns = 0; };  // MINE: 1: the player's setting, 0: the game's own. S, NS: the time for a frame in use

// VODKA's own function for it, by its bytes: it has to be there exactly once. FALSE: not this VODKA.
struct Found { size_t function = 0, state = 0; };  // from the start of CODE; the state may lie far outside it
bool search(const uint8_t* code, size_t size, Found& out);
// Whether the numbers there are what they should be for that function. The time may be longer than the cap asks for: the game can ask for 1/30 s itself, and
// then the longer one counts (0xCC7BD0)
bool sensible(const Cap& c);

// What to go up to on a screen with so many pictures a second. Never a number F10 offers, so that a choice of the player's there is told from the mod's.
uint32_t target(uint32_t refresh);

class Raiser {
public:
    bool (*read)(Cap& out) = nullptr;
    bool (*set)(uint32_t fps) = nullptr;  // FALSE: it failed, never asked again
    // Some twenty times a second. MENU: one is open. WANTED: the mod is on.
    enum Event { Nothing, Raised, PutBack, TheirsNow, Broken };  // BROKEN: what was raised was put back as well as it could be
    Event step(bool menu, bool wanted, uint32_t refresh);
    uint32_t before() const { return m_before; }  // what goes back; 0: nothing is raised
    uint32_t raisedTo() const { return m_ours; }
    bool broken() const { return m_broken; }

private:
    uint32_t m_before = 0, m_ours = 0;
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

}  // namespace mf
