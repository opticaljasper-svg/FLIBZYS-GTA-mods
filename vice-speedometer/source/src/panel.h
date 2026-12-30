// Our own settings panel over the game: drawing, keys, mouse, typing a colour, and keeping those inputs from the game.
#pragma once
#include "app.h"

namespace sp::panel {

enum class Why { Key, Escape, Button, Click, MenuOpened, EffectsOff, CleanMode, Died, Shutdown, NotShown, Fault, Idle, Pad, LeftCar };

void reset();
void open();
// The only way it closes: cancels typing, ends a drag, lets go of the game's inputs, hides the panel and saves.
void close(Why why);
void leftVehicle();  // closes it for a player on the pad
void rideChanged();  // the player got into another vehicle, or out
bool isOpen();
void pick(Pick what);  // waits for a new key or buttons; the panel is open
bool busy();          // waiting for one, or for buttons to be let go: they open and close nothing
bool typesWith(uint32_t vk);  // a colour is being typed and this key writes, saves or cancels it
void tick(double dt);
void KEROSENE_CALL draw(void* user, const KeroHudFrameV1* frame);

bool selectable(int row);         // not grey: it can be chosen now (for the tests)
Colors shownColors();            // the settings' colours, with the one being typed
struct Area {
    float x, y, w, h;
};
Area area();   // what it covers with its shadow, in units
bool arrow();  // Windows' own pointer is hidden: one has to be drawn
const char* dragLabel();         // "X 1548  Y 718" while the dial is dragged, else null
Part dragged();                  // which gauge that is

// Windows' pointer, read only. Tests replace them.
struct Pointer {
    bool (*locked)();   // held still in the middle of the screen (VODKA's cursor lock, F6)
    bool (*hidden)();
};
extern Pointer pointer;

}  // namespace sp::panel
