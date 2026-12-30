// Draws what Kerosene's draw calls would, but into a picture of our own with Direct2D: at the screen's real pixels, so it
// is sharp at any size. The dial draws through the same table of functions either way.
#pragma once
#include <memory>
#include "kerosene_addon.h"
#include "paint.h"

struct HDC__;

namespace sp {

class Canvas2D {
public:
    Canvas2D();
    ~Canvas2D();
    Canvas2D(const Canvas2D&) = delete;
    Canvas2D& operator=(const Canvas2D&) = delete;
    // `dc` holds a 32-bit picture w x h, cleared here. (x, y): the unit at its top left; zoom: pixels a unit. FALSE: it can't.
    bool begin(HDC__* dc, int w, int h, float x, float y, float zoom);
    bool end();
    const KeroseneApiV1* api() const;  // only its draw functions are there, and only between begin and end

private:
    struct Inside;
    std::unique_ptr<Inside> in_;
    Fading fade_;
};

}  // namespace sp
