// The mod's own see-through windows over the game (the dial, the settings panel and its pointer), on a thread of their own: drawn at the screen's real pixels (Kerosene's
// layer is made smaller and stretched on a scaled 4K screen), and still able to hide while the game stops every mod in its
// pause menu. They never take a click or the focus.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "app.h"
#include "host.h"

namespace sp {
class Canvas2D;
class Still;
}
namespace sp::overlay {

// Everything a picture depends on. The tick makes it; the thread only reads its copy.
struct Scene {
    bool wanted = false;      // the dial should be there
    uint32_t menus = 0;       // the menu flags that can be believed (gamemem::readMenus)
    Config config;
    Colors colors = kDefaultColors;  // the settings' ones, with the one being typed
    DialView view;
    std::string label;
    Part labelOf = Part::Both;  // the gauge it goes with, if they are apart
};

extern void* (*testWindow)();  // null, or a window the tests use as the game's
extern bool (*allowed)();  // tests say no: no windows there
bool start();
void stop();               // the window is gone when it returns
bool working();            // its window is up
unsigned drawings();       // how often a gauge has been drawn: it's only done when something can be seen to change
float windowPixels();      // its real height; 0: not known yet
float windowWidth();       // of the game's window, in units (it's 1080 high); 0: not known yet
std::string report();      // for the log, once, when it starts or gives up; else ""
void publish(const Scene& scene);
// The panel: a list of draw calls, the part of the window it covers (x, y, w, h in units) and a number that changes with
// it. null: no panel. arrow: the mouse pointer is hidden, so one is drawn where it is.
void publishPanel(std::shared_ptr<const host::DrawList> list, const float (&area)[4], unsigned serial, bool arrow);
bool panelShown();
struct Mouse {
    bool known = false;
    float x = 0, y = 0;  // 0 to 1 of the game's window
};
Mouse mouse();

// The hiding rule, apart so it can be tested. age: seconds since the last tick.
bool shown(const Scene& scene, double age, uint32_t menusNow);
// The dial of a scene, `zoom` pixels a unit: premultiplied 0xAARRGGBB, w x h. Empty when it can't be drawn.
struct Picture {
    int w = 0, h = 0;
    std::vector<uint32_t> pixels;
};
Picture picture(const Scene& scene, float width, float zoom, Part part = Part::Both, Canvas2D* canvas = nullptr, Still* still = nullptr);  // canvas and still: for one drawing after another

Picture pictureOf(const host::DrawList& list, const float (&area)[4], float zoom);

}  // namespace sp::overlay
