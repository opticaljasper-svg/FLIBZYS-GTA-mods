// The Yacht Vice, The Pilot Vice, The Heli Vice the rental scooter's two, the motorcycles' three and the small one of bicycles, canoes and kayaks. (0, 0) is their middle. alpha: of the background.
#pragma once
#include "app.h"
#include "paint.h"

namespace sp::dial {

void yacht(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha);
void pilot(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha);
void heli(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha);
void rental(const Paint& p, const Colors& colors, const DialView& view, Unit unit, bool wide, float alpha);
void superbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha);
void streetbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha);
void trackbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha);
void ifruit(const Paint& p, const Colors& colors, const DialView& view, Unit unit, float alpha);

}  // namespace sp::dial
