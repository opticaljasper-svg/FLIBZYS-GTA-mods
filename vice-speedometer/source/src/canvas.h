// Draws what Kerosene's draw calls would, but into a picture of our own with Direct2D: at the screen's real pixels, so it
// is sharp at any size. The dial draws through the same table of functions either way.
#pragma once
#include <memory>
#include "kerosene_addon.h"
#include "paint.h"

struct HDC__;

namespace sp {

// What of one window's picture stays the same from one drawing to the next: kept as pictures, so that only what moves is drawn anew.
class Still {
public:
    Still();
    ~Still();
    Still(const Still&) = delete;
    Still& operator=(const Still&) = delete;

private:
    friend class Canvas2D;
    struct Inside;
    std::unique_ptr<Inside> in_;
};

class Canvas2D {
public:
    Canvas2D();
    ~Canvas2D();
    Canvas2D(const Canvas2D&) = delete;
    Canvas2D& operator=(const Canvas2D&) = delete;
    // `dc` holds a 32-bit picture w x h, cleared here. (x, y): the unit at its top left; zoom: pixels a unit. FALSE: it can't.
    bool begin(HDC__* dc, int w, int h, float x, float y, float zoom, Still* still = nullptr);  // still: the same one each time for the same window
    bool end();
    const KeroseneApiV1* api() const;  // only its draw functions are there, and only between begin and end

private:
    struct Inside;
    std::unique_ptr<Inside> in_;
    Fading fade_;
};

}  // namespace sp
