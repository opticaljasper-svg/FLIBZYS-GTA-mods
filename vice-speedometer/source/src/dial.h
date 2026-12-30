// Draws the speedometer from values worked out in the tick. No natives, no settings changed here.
#pragma once
#include "app.h"
#include "paint.h"

namespace sp::dial {

void reset();
// hidden: the gauges the player took off (Gauges). `label`: a line above the dial while it is being dragged, or null.
void draw(const KeroseneApiV1* api, Style style, int hidden, const Colors& colors, int opacity, const Place& place, float windowWidth,
          const DialView& view, Unit unit, const char* label, Part part = Part::Both);

}  // namespace sp::dial
