// The controllers, read by the mod itself on a thread of its own: DualSense and DualShock 4 pads straight from Windows
// (read only, shared with the game), Xbox pads and whatever acts like one through XInput. Nothing is ever sent to a pad.
#pragma once
#include <cstddef>
#include <cstdint>

namespace sp::pads {

struct Pad {
    bool connected = false, sony = false;
    uint32_t buttons = 0;  // KEROSENE_PAD_*
    float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;  // sticks -1..1, up and right positive; triggers 0..1
};

void start();
void stop();
Pad now();  // the one touched last

// A report as Windows hands it over. FALSE: not one with buttons in it.
bool parse(const uint8_t* report, size_t size, uint16_t product, Pad& out);
void finish(Pad& pad);  // takes out the sticks' play, and turns pulled triggers into buttons
bool touched(const Pad& before, const Pad& after);

}  // namespace sp::pads
