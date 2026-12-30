// The mod's page in F4 > Addons. It shows and changes the same settings as the panel.
#pragma once
#include "app.h"

namespace sp::page {

bool create();  // needs the settings loaded and the hotkey registered
void sync();    // puts the settings on the rows that show something else

}  // namespace sp::page
