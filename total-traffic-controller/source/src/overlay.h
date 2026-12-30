// The settings panel's own see-through windows over the game (the panel and its mouse pointer), on a thread of their own: drawn at
// the screen's real pixels, with either script loader, and also while the game holds every script in its pause menu. They never
// take a click or the focus. The same way Vice Speedometer does it.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "panel.h"

namespace vt::overlay {

extern void* (*testWindow)();  // null, or a window the tests use as the game's
extern bool (*allowed)();      // tests say no: no windows there
bool start();
void stop();           // the windows are gone when it returns
bool working();
float windowPixels();  // the game's real height; 0: not known yet
float windowWidth();   // in units (it's 1080 high); 0: not known yet
std::string report();  // for the log, once, when it gives up; else ""
// What to draw, the part of the window it covers (x, y, w, h in units) and a number that changes with it. null: no panel.
// arrow: the mouse pointer is hidden, so one is drawn where it is.
void publish(std::shared_ptr<const panel::Scene> scene, const float (&area)[4], unsigned serial, bool arrow);
bool shown();
struct Mouse {
    bool known = false;
    float x = 0, y = 0;  // 0 to 1 of the game's window
};
Mouse mouse();
struct Picture {  // premultiplied 0xAARRGGBB, w x h. Empty when it can't be drawn
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;
};
Picture pictureOf(const panel::Scene& scene, const float (&area)[4], float zoom);

}  // namespace vt::overlay
