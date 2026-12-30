// Kerosene's draw calls with an origin, a scale and a dimmer, for the dial and the panel. Colours are 0xRRGGBBAA.
#pragma once
#include "kerosene_addon.h"
#include "logic.h"

namespace sp {

// draw_arc doesn't say where its width goes; draw_circle's goes inside the radius, so this expects the same.
// If the first test in the game shows the radius is the middle of the band, change this one line.
constexpr bool kArcRadiusIsOuterEdge = true;

// A thin dark edge round what is drawn, so it reads over bright ground too. Contrast, not a glow.
constexpr float kEdge = 0.8f;  // units
constexpr uint32_t dark(float alpha) { return 0x05070B00u | static_cast<uint32_t>(alpha * 255 + 0.5f); }

constexpr uint32_t white(float alpha) { return 0xFFFFFF00u | static_cast<uint32_t>(alpha * 255 + 0.5f); }

// How far the next texts are turned round their own place, in degrees, and how much they lean. Only the mod's own windows do it:
// Kerosene's drawing has nothing for it, and there they stay upright.
struct TextTurn {
    float degrees = 0, lean = 0;
};
inline thread_local TextTurn textTurn;

// Draws a group of shapes as one see-through picture, or everything but a disc. Only the mod's own windows can: set while one is painted.
struct Fading {
    void* on = nullptr;
    bool (*begin)(void* on, float alpha, const float* disc) = nullptr;  // disc: x, y and radius of what is left out, or nullptr
    void (*end)(void* on) = nullptr;
};
inline thread_local Fading fading;

struct Paint {
    const KeroseneApiV1* api;
    float ox = 0, oy = 0, s = 1, dim = 1;
    KeroFont font = KEROSENE_FONT_DEFAULT;
    float outline = 0;  // 0..1: how dark an edge plain texts and marks get, for when their background is see-through

    float x(float v) const { return ox + s * v; }
    float y(float v) const { return oy + s * v; }
    uint32_t c(uint32_t color) const {
        return dim >= 1 ? color : (color & 0xFFFFFF00u) | static_cast<uint32_t>(std::lround(static_cast<float>(color & 0xFF) * dim));
    }

    void box(float bx, float by, float w, float h, KeroBoxStyleV1 style) const {
        style.size = sizeof style;
        style.fill = c(style.fill), style.fill_to = c(style.fill_to), style.border = c(style.border), style.shadow = c(style.shadow);
        style.radius *= s, style.border_width *= s, style.shadow_size *= s, style.shadow_x *= s, style.shadow_y *= s;
        api->draw_box(api->context, x(bx), y(by), w * s, h * s, &style);
    }
    void box(float bx, float by, float w, float h, float radius, uint32_t fill, uint32_t border = 0, float borderWidth = 1) const {
        KeroBoxStyleV1 style = {};
        style.fill = fill, style.radius = radius, style.border = border, style.border_width = border ? borderWidth : 0;
        box(bx, by, w, h, style);
    }
    void line(float x0, float y0, float x1, float y1, float width, uint32_t color) const {
        api->draw_line(api->context, x(x0), y(y0), x(x1), y(y1), width * s, c(color));
    }
    template <size_t N>
    void moved(const float (&in)[N], float (&out)[N], uint32_t points) const {
        for (uint32_t i = 0; i < points; i++) out[2 * i] = x(in[2 * i]), out[2 * i + 1] = y(in[2 * i + 1]);
    }
    template <size_t N>
    void poly(const float (&xy)[N], uint32_t points, uint32_t color) const {
        static_assert(N <= 128, "Kerosene takes at most 64 points");
        float at[N];
        moved(xy, at, points);
        api->draw_poly(api->context, at, points, c(color));
    }
    template <size_t N>
    void lines(const float (&xy)[N], uint32_t points, float width, uint32_t color) const {
        float at[N];
        moved(xy, at, points);
        api->draw_lines(api->context, at, points, width * s, c(color), 0);
    }
    // The dark edge of a shape or a line: drawn first, under it.
    template <size_t N>
    void edge(const float (&xy)[N], uint32_t points, float width, bool closed, uint32_t color) const {
        float at[N];
        moved(xy, at, points);
        api->draw_lines(api->context, at, points, (width + 2 * kEdge) * s, c(dark(0.6f * static_cast<float>(color & 0xFF) / 255)), closed);
    }
    void circle(float cx, float cy, float radius, float width, uint32_t color) const {
        api->draw_circle(api->context, x(cx), y(cy), radius * s, width * s, c(color));
    }
    // The part of a ring between radius r0 and r1, degrees clockwise from 12 o'clock.
    void band(float cx, float cy, float r0, float r1, float from, float to, uint32_t color) const {
        const float radius = kArcRadiusIsOuterEdge ? r1 : (r0 + r1) / 2;
        api->draw_arc(api->context, x(cx), y(cy), radius * s, (r1 - r0) * s, from, to, c(color));
    }
    void pie(float cx, float cy, float radius, float from, float to, uint32_t color) const {
        api->draw_arc(api->context, x(cx), y(cy), radius * s, 0, from, to, c(color));
    }
    // With the dark edge, as see-through as the text.
    void edged(float tx, float ty, const char* utf8, float size, uint32_t color, uint32_t flags, float heavier = 0) const {
        KeroTextStyleV1 style = KEROSENE_TEXT_STYLE(size * s, c(color));
        style.font = font, style.flags = flags | KEROSENE_TEXT_OUTLINE;
        style.effect_color = c(dark(0.6f * static_cast<float>(color & 0xFF) / 255)), style.effect_size = (heavier + kEdge) * s;
        api->draw_text_ex(api->context, x(tx), y(ty), utf8, &style);
        if (heavier > 0) text(tx, ty, utf8, size, color, flags, heavier);
    }
    // heavier: thickens the letters with an outline of their own colour, this many units wide.
    void text(float tx, float ty, const char* utf8, float size, uint32_t color, uint32_t flags, float heavier = 0) const {
        KeroTextStyleV1 style = KEROSENE_TEXT_STYLE(size * s, c(color));
        style.font = font, style.flags = flags;
        if (heavier > 0) style.flags |= KEROSENE_TEXT_OUTLINE, style.effect_color = style.color, style.effect_size = heavier * s;
        else if (outline > 0) style.flags |= KEROSENE_TEXT_OUTLINE, style.effect_color = c(dark(0.6f * outline * static_cast<float>(color & 0xFF) / 255)), style.effect_size = kEdge * s;
        api->draw_text_ex(api->context, x(tx), y(ty), utf8, &style);
    }
    void image(KeroTexture texture, float ix, float iy, float w, float h, float opacity) const {
        if (texture) api->draw_image(api->context, texture, x(ix), y(iy), w * s, h * s, std::clamp(opacity, 0.0f, 1.0f) * dim);
    }
    void glow(KeroTexture texture, float cx, float cy, float size, uint32_t color) const {
        if (texture) api->draw_image_glow(api->context, texture, x(cx - size / 2), y(cy - size / 2), size * s, size * s, c(color));
    }
};

// The background of the gauges, as see-through as the player wants: its pieces lie over each other, so they fade as one.
template <typename Draw>
void faded(const Paint& p, float alpha, Draw draw) {
    if (alpha <= 0) return;
    if (alpha >= 1) return draw(p);
    if (fading.begin && fading.begin(fading.on, alpha, nullptr)) {
        draw(p);
        return fading.end(fading.on);
    }
    Paint q = p;
    q.dim *= alpha;
    draw(q);
}

}  // namespace sp
