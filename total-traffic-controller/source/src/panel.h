// The mod's settings panel over the game: its look, its keys, its mouse and controller, and keeping those from the game. It needs
// neither Kerosene nor VISE's pause menu, and looks like the one of Vice Speedometer. Everything but draw runs under one lock.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "kerosene_addon.h"
#include "pads.h"

struct HINSTANCE__;

namespace vt::panel {

constexpr float kWindowH = 1080;  // units: the game's window is always this high

// One picture of the panel: everything it takes to draw it, so another thread can.
struct Line {
    enum Kind { Choice, Toggle, Action, Picker, Slider } kind = Choice;
    std::string name, value, about;  // about: small, under the name
    int at = 0, of = 0;      // "2 / 5"; of 0: nothing to choose. Slider: where it is, from 0 to of
    bool on = false;
    bool asking = false;     // Picker: waiting for a key or buttons
};
struct Scene {
    float x = 0, zoom = 1;
    bool overPause = false, pad = false, note = false;
    int tab = 0, focus = -1;  // the row of the tab, -1: CLOSE
    std::string left, right;  // the pad's buttons for the tabs
    std::vector<Line> lines;
    std::string help[3];
};
void draw(const KeroseneApiV1* api, const Scene& scene);  // any thread

enum class Why { Key, Escape, Button, Click, Pad, KeroseneMenu, OtherPanel, Shutdown, NotShown, Fault, Idle };

void begin(HINSTANCE__* module);
void end();
void beat(double dt, bool still);  // a frame. still: the game holds the scripts (its pause menu), so none of its functions may be called
void open(bool inPause);
void close(Why why);
bool isOpen();
void settle();                     // what is held now isn't a press
bool closersHeld();                // a key or button that closes it is still down
int listButtons(bool taken);       // taken: a panel has the buttons, only say the pad is there. The PlayStation pad's buttons for VISE's own list: up, down, Cross and Circle as XInput has them
Scene scene();
void area(float (&out)[4]);        // what it covers with its shadow, in units

std::string keyName(uint32_t vk, uint32_t mods);
std::string padNames(uint32_t buttons, bool sony);

// What it asks Windows. Tests answer for themselves.
struct Windows {
    bool (*front)();                      // the game's window is in front
    bool (*held)(int vk);
    sp::pads::Pad (*pad)();
    bool (*mouse)(float& x, float& y);    // 0 to 1 of the game's window
    bool (*shown)();                      // the panel is on the screen
    bool (*pointerLocked)();              // held still in the middle of the screen (VODKA's cursor lock, F6)
    bool (*pointerHidden)();
    bool (*otherPanel)();                 // Vice Speedometer's settings are open
};
extern Windows windows;

}  // namespace vt::panel
