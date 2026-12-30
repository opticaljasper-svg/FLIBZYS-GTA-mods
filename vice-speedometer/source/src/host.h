// What the mod needs around it, done by itself: keys, mouse, controllers, keeping inputs from the game, the panel's window,
// messages and the settings' folder. It answers through the same table of functions Kerosene gives its addons, so the rest
// of the mod is the same with either. Kerosene, if it's there, only adds the page in F4 > Addons.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "kerosene_addon.h"
#include "pads.h"

struct HINSTANCE__;

namespace sp::host {

// Draw calls kept to be drawn later, by another thread.
using DrawList = std::vector<std::function<void(const KeroseneApiV1*)>>;

const KeroseneApiV1* table();
void begin(HINSTANCE__* module);  // before the mod starts
void end();
void record(DrawList& list, const std::function<void()>& drawing);  // the draw calls made inside go to the list
void settle();                    // what is held now isn't a press
void watchKeys();                 // every key for a while, not only those the mod uses
void beat(double dt);             // a frame: reads the inputs, runs the mod's tick and draws the panel

// What it asks Windows. Tests answer for themselves.
struct Windows {
    bool (*front)();          // the game's window is in front
    bool (*held)(int vk);
    pads::Pad (*pad)();
    bool (*pointer)(float& x, float& y);  // the mouse, 0 to 1 of the game's window
    bool (*panelShown)();
};
extern Windows windows;

// Apart, to be tested.
class KeyRepeat {  // KEROSENE_INPUT_* of one key from whether it's down
public:
    uint32_t update(double dt, bool down, bool tapped);
    void settle(bool down) { was_ = down, held_ = next_ = 0; }  // as it is, without a press
private:
    bool was_ = false;
    double held_ = 0, next_ = 0;
};
std::string keyName(uint32_t vk, uint32_t mods);
std::string padNames(uint32_t buttons, bool sony);
std::string settingsFolder(const std::wstring& beside);  // the .asi's folder with a closing backslash. Brings the settings over from Kerosene's

}  // namespace sp::host
