#include "dial.h"

#include "craft.h"

#include <utility>
#include <vector>

namespace sp::dial {
namespace {

constexpr float kC = 170;           // the dial's centre, both ways
constexpr float kRing = 132;        // the middle of the rev arc, 10 wide
constexpr float kArc = 210;         // degrees, whatever the scale
constexpr float kGap = 1.63f;       // degrees left undrawn each side of the inner ticks: the glass is see-through
constexpr float kPi = 3.14159265f;
constexpr float kDisc = 154;         // the black background: just outside the arc, and nothing beyond it

// The dial is drawn on its own window's thread, or on Kerosene's: each has its own of these.
thread_local Axis g_axis;  // the scale being drawn
// Kerosene's degrees (clockwise from 12 o'clock) for thousands of rpm.
float at(float rev) { return -120 + rev * kArc / g_axis.top; }
// The numbers from 0 to this one are on the dial. While the scale slides its end may lie between two.
int lastNumber() { return static_cast<int>(std::floor(g_axis.top + 0.001f)); }
bool isRed(float rev) { return rev >= g_axis.red - 0.001f; }
float px(float r, float deg) { return kC + r * std::sin(deg * kPi / 180); }
float py(float r, float deg) { return kC - r * std::cos(deg * kPi / 180); }

struct Piece {
    float from, to;
    uint32_t color;
    bool red;
};

thread_local Colors g_builtFor{};
thread_local Axis g_builtAxis;
thread_local bool g_built = false;
thread_local ColorStops g_stops;
thread_local std::vector<Piece> g_pieces;

// The arc's gradient as solid pieces, 12 a rev, none across a gap or the start of the red.
// Once per change of colour or scale.
void build(const Colors& colors) {
    if (g_built && colors == g_builtFor && g_axis == g_builtAxis) return;
    g_built = true;
    g_builtFor = colors;
    g_builtAxis = g_axis;
    g_stops = buildStops(colors[ArcLow], colors[ArcMid], colors[ArcHigh], g_axis.red, g_axis.top);
    g_pieces.clear();
    const float last = at(g_axis.top);
    for (int rev = 0; static_cast<float>(rev) < g_axis.top - 0.001f; rev++) {
        const float start = at(static_cast<float>(rev)) + (rev > 0 ? kGap : 0);
        const float next = at(static_cast<float>(rev + 1)), end = next < last - 0.01f ? next - kGap : last;
        const auto add = [&](float a, float b, bool red) {
            const float from = std::max(start, at(a)), to = std::min(end, at(b) + (red ? 0.4f : std::min(0.4f, std::max(0.0f, at(g_axis.red) - at(b)))));
            if (to - from < 0.05f || from >= at(b)) return;
            const uint32_t color = colorAt(g_stops, (a + b) / 2);
            if (!g_pieces.empty() && g_pieces.back().color == color && g_pieces.back().red == red && g_pieces.back().from >= start) g_pieces.back().to = to;
            else g_pieces.push_back({from, to, color, red});
        };
        for (int i = 0; i < 12; i++) {
            const float a = static_cast<float>(rev) + static_cast<float>(i) / 12, b = a + 1 / 12.0f;
            if (a < g_axis.red - 0.001f && b > g_axis.red + 0.001f) add(a, g_axis.red, false), add(g_axis.red, b, true);
            else add(a, b, isRed(a));
        }
    }
}

// The rounded end of an arc: half a disc, on the side away from it.
void cap(const Paint& p, float deg, float side, uint32_t color, float half = 5) {
    constexpr int n = 12;
    float xy[2 * n];
    const float a = deg * kPi / 180, cx = px(kRing, deg), cy = py(kRing, deg);
    for (int i = 0; i < n; i++) {
        const float t = kPi * static_cast<float>(i) / (n - 1), out = half * std::cos(t), along = half * std::sin(t) * side;
        xy[2 * i] = cx + out * std::sin(a) + along * std::cos(a);
        xy[2 * i + 1] = cy - out * std::cos(a) + along * std::sin(a);
    }
    p.poly(xy, n, color);
}

void tick(const Paint& p, float r0, float r1, float deg, float width, uint32_t color) {
    p.line(px(r0, deg), py(r0, deg), px(r1, deg), py(r1, deg), width, color);
}

void tickEdge(const Paint& p, float r0, float r1, float deg, float width, float alpha) {
    tick(p, r0 - kEdge, r1 + kEdge, deg, width + 2 * kEdge, dark(alpha));
}

// The lamps and the arrows: outlines round (x, y), from the preview's drawing.
struct Outline {
    float xy[128];
    uint32_t n = 0;
    float ox, oy;
    Outline(float x, float y) : ox(x), oy(y) {}
    Outline& to(float x, float y) {
        xy[2 * n] = ox + x, xy[2 * n + 1] = oy + y, n++;
        return *this;
    }
    Outline& curve(float x1, float y1, float x2, float y2, float x3, float y3) {
        const float x0 = xy[2 * n - 2] - ox, y0 = xy[2 * n - 1] - oy;
        constexpr int points = 8;
        for (int i = 1; i <= points; i++) {
            const float t = static_cast<float>(i) / points, u = 1 - t;
            to(u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3, u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3);
        }
        return *this;
    }
};
constexpr uint32_t kUnlit = 0xAEB4C04A;
// On Watch's green screen the lamps are as its digits: dark ink, a faint shape when off, and no edge.
thread_local bool g_onScreen = false;
uint32_t lamp(bool on, uint32_t color) {
    if (g_onScreen) return rgba(kScreenInk, on ? 1.0f : 0.11f);
    return on ? color : kUnlit;
}
void stroke(const Paint& p, const Outline& o, uint32_t color) {
    if (!g_onScreen) p.edge(o.xy, o.n, 1.9f, false, color);
    p.lines(o.xy, o.n, 1.9f, color);
}
// high: straight rays; otherwise they point down.
void beam(const Paint& p, float x, float y, bool high, bool on) {
    const uint32_t color = high ? lamp(on, 0x4AA3FFFF) : lamp(on, 0x4BE37AFF);
    stroke(p, Outline(x, y).to(1, -7).curve(9, -7, 11, -3, 11, 0).curve(11, 3, 9, 7, 1, 7).curve(-1, 3, -1, -3, 1, -7), color);
    constexpr float ray[4][3] = {{-3, -6, -11}, {-4, -2, -12}, {-4, 2, -12}, {-3, 6, -11}};
    for (const auto& r : ray) stroke(p, Outline(x, y).to(r[0], r[1]).to(r[2], r[1] + (high ? 0 : 2.5f)), color);
}
void engine(const Paint& p, float x, float y, bool on) {
    const uint32_t color = lamp(on, 0xFFB020FF);
    stroke(p, Outline(x, y).to(-6, -4).to(-3, -4).to(-1, -6).to(5, -6).to(7, -3).to(9, -3).to(9, 0).to(11, 0).to(11, -2.5f).to(12.5f, -2.5f).to(12.5f, 6)
                  .to(11, 6).to(11, 4).to(9, 4).to(7, 7).to(-2, 7).to(-5, 4).to(-7, 4).to(-7, -4).to(-6, -4), color);
    stroke(p, Outline(x, y).to(-10, -3).to(-10, 4), color);
    stroke(p, Outline(x, y).to(-10, 0.5f).to(-7, 0.5f), color);
    stroke(p, Outline(x, y).to(-2, -9).to(5, -9), color);
    stroke(p, Outline(x, y).to(1.5f, -9).to(1.5f, -6), color);
}
// The parking brake: a P in a circle, between two brackets.
void brake(const Paint& p, float x, float y, bool on) {
    const uint32_t color = lamp(on, 0xFF3B30FF), edge = g_onScreen ? 0 : dark(0.6f * static_cast<float>(color & 0xFF) / 255);
    p.circle(x, y, 7.2f + kEdge, 1.9f + 2 * kEdge, edge);
    for (const float from : {55.0f, 235.0f}) {
        p.band(x, y, 9.8f - kEdge, 11.6f + kEdge, from - 4, from + 74, edge);
        p.band(x, y, 9.8f, 11.6f, from, from + 70, color);
    }
    p.circle(x, y, 7.2f, 1.9f, color);
    if (g_onScreen) p.text(x, y, "P", 10, color, KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE);
    else p.edged(x, y, "P", 10, color, KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE);
}
// side: -1 points left, 1 right.
void arrow(const Paint& p, float x, float y, float side, bool on) {
    const uint32_t color = on ? 0x3EE06FFF : kUnlit;
    Outline o(x, y);
    o.to(11 * side, 0).to(0, -9).to(0, -4).to(-10 * side, -4).to(-10 * side, 4).to(0, 4).to(0, 9);
    p.edge(o.xy, o.n, 0, true, color);
    p.poly(o.xy, o.n, color);
}

// A row round the height y: the label, a bar with an outline, and the percentage. about: it's a guess, "~62%".
void gauge(const Paint& p, const char* label, float y, float percent, bool known, bool about, uint32_t rgb) {
    constexpr float kX = 109, kWide = 64, kHigh = 10, kPercentRight = 216;
    constexpr uint32_t kBright = 0xF2F5FAFF, kNone = 0xF2F5FA80;
    p.edged(73, y, label, 12, known ? rgba(rgb, 1) : kNone, KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE, 0.4f);
    p.box(kX - kEdge, y - kHigh / 2 - kEdge, kWide + 2 * kEdge, kHigh + 2 * kEdge, 5 + kEdge, dark(known ? 0.6f : 0.3f));
    p.box(kX, y - kHigh / 2, kWide, kHigh, 5, 0x05070BD0, white(known ? 0.45f : 0.30f), 1);
    const float full = inRange(percent, 0, 100) ? percent / 100 : 0;
    if (known && full > 0) p.box(kX + 1.5f, y - kHigh / 2 + 1.5f, std::max(3.0f, (kWide - 3) * full), kHigh - 3, std::min(3.5f, std::max(3.0f, (kWide - 3) * full) / 2), rgba(rgb, 1));
    char number[16] = "--";
    if (known) snprintf(number, sizeof number, "%s%.0f%%", about ? "~" : "", std::round(full * 100));
    p.edged(kPercentRight, y, number, 12, known ? kBright : kNone, KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE, 0.4f);
}

// A number on a wheel, seen through a window (x, y, w, h): the ones before and after it go round the back, smaller.
// turn: how far the next one has come up from below. digit -1: not known.
// Without clip_begin nothing can be cut at the window's edge: the nearest one stands still.
void wheel(const Paint& p, float x, float y, float w, float h, int digit, float turn, float size, uint32_t ink, uint32_t back) {
    static constexpr const char* digits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    constexpr uint32_t kMiddle = KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE;
    const float middle = x + w / 2, centre = y + h / 2;
    const auto name = [digit](int more) { return digit < 0 ? "-" : digits[(digit + more + 10) % 10]; };
    p.box(x, y, w, h, 0, back);
    if (p.api->clip_begin && p.api->clip_end) {
        p.api->clip_begin(p.api->context, p.x(x), p.y(y), w * p.s, h * p.s, 0);
        for (int i = -1; i <= 2; i++) {
            const float a = (static_cast<float>(i) - turn) * 36 * kPi / 180;
            if (std::fabs(a) < 1.1f) p.text(middle, centre + std::sin(a) * h * 0.98f, name(i), size * (0.35f + 0.65f * std::cos(a)), ink, kMiddle);
        }
        p.api->clip_end(p.api->context);
    } else {
        p.text(middle, centre, name(turn < 0.5f ? 0 : 1), size, ink, kMiddle);
    }
    // Round: dark at the top and the bottom, with some light across the middle
    const auto shade = [&](float from, float to, uint32_t a, uint32_t b) {
        KeroBoxStyleV1 style = {};
        style.fill = a, style.fill_to = b;
        p.box(x, y + h * from, w, h * (to - from), style);
    };
    shade(0, 0.30f, 0x000000E0, 0x00000020), shade(0.30f, 0.45f, 0x00000020, 0xFFFFFF1E);
    shade(0.45f, 0.70f, 0xFFFFFF1E, 0x00000020), shade(0.70f, 1, 0x00000020, 0x000000E6);
}

// The gauges' odometer, its middle at x, y: wheels in a deep frame, the white one for the tenths.
constexpr float kWheelW = 17, kWheelH = 25, kWheelGap = 1.4f;
void odometer(const Paint& p, float x, float y, double metres, Unit unit, uint32_t ink) {
    const Wheels o = wheels(metres, unit);
    const float wide = kWheels * kWheelW + (kWheels - 1) * kWheelGap, left = x - wide / 2, top = y - kWheelH / 2;
    KeroBoxStyleV1 frame = {};
    frame.fill = 0x101011FF, frame.fill_to = 0x5A5D62FF, frame.radius = 3, frame.border = 0x000000FF, frame.border_width = 0.7f;
    p.box(left - 4, top - 4, wide + 8, kWheelH + 8, frame);
    p.box(left - 1.4f, top - 1.4f, wide + 2.8f, kWheelH + 2.8f, 0, 0x000000FF);
    for (size_t i = 0; i < kWheels; i++) {
        const bool tenths = i + 1 == kWheels;
        wheel(p, left + static_cast<float>(i) * (kWheelW + kWheelGap), top, kWheelW, kWheelH, o.known ? static_cast<int>(o.digit[i]) : -1, o.turn[i], 21, tenths ? 0x17171AFF : rgba(ink, 1), tenths ? 0xECE6D6FF : 0x151516FF);
    }
}

// The round dial's: "4,821.0 mi" in thin air, under a fine line in the arc's colours. The digits keep their places as they change.
void trip(const Paint& p, float x, float y, double metres, Unit unit, const Colors& colors) {
    constexpr const char* digits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    constexpr float kDigit = 11.6f, kMark = 5, kUnit = 19, kSize = 21;
    const uint32_t ink = colors[OdoText];
    Paint q = p;
    q.font = KEROSENE_FONT_SEMICONDENSED;
    const Wheels o = wheels(metres, unit);
    size_t first = 0;
    while (first + 2 < kWheels && !o.digit[first]) first++;
    if (!o.known) first = kWheels - 4;
    const size_t whole = kWheels - 1 - first;
    const bool comma = whole > 3;
    float at = x - (static_cast<float>(whole + 1) * kDigit + kMark * (comma ? 2 : 1) + kUnit) / 2;
    const auto put = [&](const char* text, float w, float size, float seen) { q.edged(at + w / 2, y, text, size, rgba(ink, seen), KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE, 0.5f), at += w; };
    for (size_t i = first; i < kWheels; i++) {
        const size_t after = kWheels - 1 - i;  // whole digits from here on
        if (after == 0) put(".", kMark, kSize, 0.7f);
        if (after == 3 && i > first) put(",", kMark, kSize, 0.7f);
        put(o.known ? digits[o.digit[i]] : "-", kDigit, kSize, after ? 1.0f : 0.7f);
    }
    q.edged(at + 4, y + 2, unit == Unit::Kph ? "km" : unit == Unit::Knots ? "hr" : "mi", 13, rgba(ink, 0.7f), KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE);
    const auto half = [&](float from, uint32_t a, uint32_t b) {
        KeroBoxStyleV1 style = {};
        style.fill = a, style.fill_to = b, style.horizontal = 1;
        p.box(from, y - 15.5f, 62, 1.5f, style);
    };
    half(x - 62, rgba(colors[ArcLow], 0) | 1, rgba(mixRgb(colors[ArcLow], colors[ArcMid], 0.5f), 0.9f));
    half(x, rgba(mixRgb(colors[ArcLow], colors[ArcMid], 0.5f), 0.9f), rgba(colors[ArcMid], 0) | 1);
}

// ---------- Classic: two gauges with needles ----------
constexpr uint32_t kInk = 0xEFE9D8, kNeedle = 0xE8402C;
constexpr uint32_t kCentred = KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE;
constexpr uint32_t kCompassPink = 0xFF5EC4;

struct Gauge {
    const Paint& p;
    float cx, cy;
    float x(float r, float deg) const { return cx + r * std::sin(deg * kPi / 180); }
    float y(float r, float deg) const { return cy - r * std::cos(deg * kPi / 180); }
    void mark(float r0, float r1, float deg, float width, uint32_t color) const {
        if (p.outline > 0) p.line(x(r0, deg), y(r0, deg), x(r1, deg), y(r1, deg), width + 2 * kEdge, dark(0.6f * p.outline));
        p.line(x(r0, deg), y(r0, deg), x(r1, deg), y(r1, deg), width, color);
    }
    void number(float r, float deg, int n, float size, uint32_t color) const { p.text(x(r, deg), y(r, deg), std::to_string(n).c_str(), size, color, kCentred); }

    // Brushed metal: light from above, so each piece of the ring has the brightness of its height.
    void rim(float r0, float r1, bool turned) const {
        constexpr int kPieces = 120;
        p.band(cx, cy, r0, r1, 0, 360, 0x8A8A8FFF);  // under them all, so the seams' edges don't show as beads
        for (int i = 0; i < kPieces; i++) {
            const float from = 360.0f * static_cast<float>(i) / kPieces, up = std::cos((from + 180.0f / kPieces) * kPi / 180) * (turned ? -1.0f : 1.0f);
            const float light = up > 0.45f ? 0.55f + 0.8f * (up - 0.45f) : up > -0.1f ? 0.24f + 0.56f * (up + 0.1f) : up > -0.35f ? 0.24f + 2.2f * (-0.1f - up) : 0.79f - 0.6f * (-0.35f - up);
            const uint32_t v = static_cast<uint32_t>(std::clamp(light, 0.0f, 1.0f) * 250);
            p.band(cx, cy, r0, r1, from - 0.4f, from + 360.0f / kPieces + 0.4f, v << 24 | v << 16 | std::min(255u, v + 5) << 8 | 0xFF);
        }
    }
    void face(float r, float alpha) const {
        faded(p, alpha, [&](const Paint& q) { Gauge{q, cx, cy}.disc(r); });
        rim(r - 5, r, false), rim(r - 8, r - 4.5f, true);
    }
    void disc(float r) const {
        KeroBoxStyleV1 shadow = {};
        shadow.radius = r, shadow.shadow = 0x00000090, shadow.shadow_size = 12, shadow.shadow_y = 3;
        p.box(cx - r, cy - r, 2 * r, 2 * r, shadow);
        p.circle(cx, cy, r - 1, 0, 0x070708FF);
        constexpr int kSteps = 8;  // a little lighter towards the middle
        for (int i = 0; i < kSteps; i++) {
            const uint32_t v = 0x0D + static_cast<uint32_t>(i) * 3;
            p.circle(cx, cy - 0.03f * r * static_cast<float>(i), (r - 11) * (1 - 0.11f * static_cast<float>(i)), 0, v << 24 | v << 16 | (v + 1) << 8 | 0xFF);
        }
    }
    void glass(float r) const {
        p.circle(cx, cy, r - 8, 4, 0x00000070);
        constexpr int n = 24;
        float xy[2 * n];
        for (int i = 0; i < n; i++) {
            const float deg = -72 + 124 * static_cast<float>(i) / (n - 1);
            xy[2 * i] = x(r - 13, deg), xy[2 * i + 1] = y(r - 13, deg);
        }
        p.poly(xy, n, white(0.06f));
    }
    void needle(float length, float deg, float half, float hub) const {
        const auto shape = [&](float dx, float dy, float from, float to, uint32_t color) {
            const float a = deg * kPi / 180, s = std::sin(a), c = std::cos(a);
            const auto at = [&](float along, float out, float* xy) { xy[0] = cx + dx + along * s + out * c, xy[1] = cy + dy - along * c + out * s; };
            float xy[8];
            at(-hub * 1.45f, from, xy), at(length, from * 0.25f, xy + 2), at(length, to * 0.25f, xy + 4), at(-hub * 1.45f, to, xy + 6);
            p.poly(xy, 4, color);
        };
        shape(1.5f, 3.5f, -half - 0.6f, half + 0.6f, 0x00000060);
        shape(0, 0, -half, half, rgba(kNeedle, 1));
        shape(0, 0, -half, 0, 0xFF8A6CB0);
        p.circle(cx, cy + 2, hub + 1.5f, 0, 0x00000080);
        p.circle(cx, cy, hub, 0, 0x0B0B0CFF);
        for (int i = 0; i < 5; i++) {
            const uint32_t v = 0x1C + static_cast<uint32_t>(i) * 9;
            p.circle(cx - 0.05f * hub * static_cast<float>(i), cy - 0.07f * hub * static_cast<float>(i), hub * (0.93f - 0.15f * static_cast<float>(i)), 0, v << 24 | v << 16 | v << 8 | 0xFF);
        }
        p.circle(cx, cy, hub * 0.4f, 0, 0x0C0C0DFF);
    }
};

// ---------- Electric vehicles: how hard the motor pulls instead of revs ----------
// Along the same scale the revs have, 0 to 1: charging, then gentle, then all it has.
constexpr float kReady = 0.25f, kEcoEnd = 0.60f;
constexpr uint32_t kCharge = 0x3E9BFF, kEco = 0x5FD838;
float along(float power) {
    const float p = std::isfinite(power) ? std::clamp(power, -100.0f, 100.0f) / 100 : 0;
    return p < 0 ? kReady * (1 + p) : kReady + (1 - kReady) * p;
}
// Letters along a circle, each one upright to it. deg: the middle.
void curved(const Paint& p, float cx, float cy, float r, float deg, const char* text, float size, uint32_t color, bool edged = false) {
    const auto width = [size](char c) { return size * (c == 'W' ? 0.98f : c == 'O' || c == 'G' ? 0.80f : c == 'E' ? 0.66f : c == 'M' ? 0.92f : c == 'I' ? 0.36f : c == ' ' ? 0.45f : 0.74f); };
    float whole = 0;
    for (const char* c = text; *c; c++) whole += width(*c);
    float at = -whole / 2;
    const Gauge g{p, cx, cy};
    for (const char* c = text; *c; c++) {
        const float half = width(*c) / 2, d = deg + (at + half) / r * 180 / kPi;
        const char one[] = {*c, 0};
        textTurn = {d, 0};
        if (edged) p.edged(g.x(r, d), g.y(r, d), one, size, color, kCentred, 0.3f);
        else p.text(g.x(r, d), g.y(r, d), one, size, color, kCentred);
        at += 2 * half;
    }
    textTurn = {};
}
// The scale of a gauge with a needle: fine lines in the colour of their zone, a strong one where they meet, and their names.
template <typename Turn>
void zones(const Gauge& t, Turn turn, float out, float in, float letters, float size, uint32_t ink, uint32_t red) {
    constexpr int kLines = 60;
    t.p.band(t.cx, t.cy, out - 1.6f, out, turn(0.0f), turn(kReady), rgba(kCharge, 1));
    t.p.band(t.cx, t.cy, out - 1.6f, out, turn(kReady), turn(kEcoEnd), rgba(kEco, 1));
    t.p.band(t.cx, t.cy, out - 1.6f, out, turn(kEcoEnd), turn(1.0f), rgba(ink, 1));
    for (int i = 0; i <= kLines; i++) {
        const float u = static_cast<float>(i) / kLines;
        const bool strong = i == 0 || i == kLines || i == 15 || i == 36;
        t.mark(out, strong ? in - 3 : in, turn(u), strong ? 2.8f : 1.4f, rgba(strong ? ink : u < kReady ? kCharge : u < kEcoEnd ? kEco : u > 0.9f ? red : ink, 1));
    }
    curved(t.p, t.cx, t.cy, letters, turn(kReady / 2), "CHG", size, rgba(ink, 1));
    curved(t.p, t.cx, t.cy, letters, turn((kReady + kEcoEnd) / 2), "ECO", size, rgba(ink, 1));
    curved(t.p, t.cx, t.cy, letters, turn((kEcoEnd + 1) / 2), "POWER", size, rgba(ink, 1));
}
// A small light that says the brakes are charging the battery; a faint shape when they aren't.
void regenLight(const Paint& p, float x, float y, float size, bool on) {
    const float w = size * 4.6f, h = size * 1.45f;
    p.box(x - w / 2, y - h / 2, w, h, h / 2, rgba(kEco, on ? 0.95f : 0.06f), rgba(on ? kEco : kInk, on ? 1 : 0.16f), 1);
    p.text(x, y, "REGEN", size, on ? 0x0B1A06FF : rgba(kInk, 0.22f), kCentred);
}
const char* hoursName(Kind kind) { return kind == Kind::Boat ? "ENGINE HOURS" : "FLIGHT HOURS"; }
std::string gearShown(const DialView& view) { return gearText(view.gear, view.lever, view.battery); }
// D1 has to fit where a 1 did
float gearSize(const DialView& view, float size) { return view.lever == 'D' && !view.battery ? size * (view.gear > 9 ? 0.52f : 0.72f) : size; }

// Empty to full, under the big needles.
void small(const Paint& p, float cx, float cy, const char* name, float percent, bool known, uint32_t color) {
    const Gauge g{p, cx, cy};
    p.band(cx, cy, 26.5f, 27.5f, -58, 58, rgba(kInk, 1));
    for (int i = 0; i < 5; i++) g.mark(27.5f, i % 2 ? 23.5f : 21, -58 + 29 * static_cast<float>(i), i % 2 ? 0.9f : 1.5f, rgba(i ? kInk : kNeedle, 1));
    p.text(cx - 32, cy - 10, "E", 10, rgba(kNeedle, 1), kCentred);
    p.text(cx + 32, cy - 10, "F", 10, rgba(kInk, 1), kCentred);
    p.text(cx, cy + 10, name, 9, rgba(color, known ? 1 : 0.4f), kCentred);
    if (known) g.mark(0, 23.5f, -58 + 1.16f * (inRange(percent, 0, 100) ? percent : 0), 1.6f, rgba(kNeedle, 1));
    p.circle(cx, cy, 3.6f, 0, 0x48494CFF);
}

// ---------- The Digital Vice and The Mechanical Vice off the road ----------
// From designs/draw-designs-2.py. A helicopter's rotor speed isn't known, so what the drawings have for it shows the airspeed.
constexpr uint32_t kHull = 0x3FE070, kSky = 0x2F8FD8, kGround = 0x7A4A22, kPlaneMark = 0xFFB01F, kSoft = 0xB9BCC6;
float sane(float v) { return std::isfinite(v) ? v : 0; }
float hundred(float v) { return std::clamp(sane(v), 0.0f, 100.0f); }
float knotsOf(const DialView& view) { return std::fabs(sane(view.mph)) * inUnit(Unit::Knots); }
std::string heading3(const DialView& view) {
    char out[16];
    snprintf(out, sizeof out, "%03ld\xC2\xB0", std::lround(sane(view.heading)) % 360);
    return view.poseKnown ? out : "--";
}
uint32_t hullColor(float percent) { return percent > 60 ? kHull : percent > 30 ? 0xE5A43A : 0xFF4D4D; }
const char* legsName(int legs) { return legs == 0 ? "GEAR DOWN" : legs == 1 || legs == 2 ? "GEAR MOVING" : legs == 3 ? "GEAR UP" : legs == 4 ? "GEAR BROKEN" : nullptr; }

// Sky and ground in a round window, tilted as the aircraft is. unit: how far a degree of its nose is.
void horizon(const Paint& p, float cx, float cy, float r, const DialView& view, float unit, uint32_t sky, uint32_t ground, float alpha) {
    const float roll = view.poseKnown ? sane(view.roll) : 0, pitch = view.poseKnown ? sane(view.pitch) : 0;
    const float level = std::clamp(-pitch * unit, -r * 0.93f, r * 0.93f), half = std::acos(level / r) * 180 / kPi;  // some of both can always be seen
    const Gauge g{p, cx, cy};
    faded(p, alpha, [&](const Paint& q) {
        q.circle(cx, cy, r, 0, rgba(sky, 1));
        constexpr int n = 60;
        float xy[2 * n];
        for (int i = 0; i < n; i++) {
            const float deg = -roll + half + (360 - 2 * half) * static_cast<float>(i) / (n - 1);
            xy[2 * i] = g.x(r, deg), xy[2 * i + 1] = g.y(r, deg);
        }
        q.poly(xy, n, rgba(ground, 1));
    });
    if (view.poseKnown) {
        p.line(g.x(r, -roll - half), g.y(r, -roll - half), g.x(r, -roll + half), g.y(r, -roll + half), 2.5f, white(1));
        const float a = -roll * kPi / 180, ux = std::sin(a), uy = -std::cos(a);
        for (int i = -18; i <= 18; i++) {  // every ten degrees, and a short one between
            const float up = (static_cast<float>(5 * i) - pitch) * unit, wide = r * (i % 2 ? 0.15f : 0.28f);
            if (!i || std::fabs(up) > r * 0.62f) continue;
            p.line(cx + up * ux + wide * uy, cy + up * uy - wide * ux, cx + up * ux - wide * uy, cy + up * uy + wide * ux, 2, white(0.95f));
        }
    }
    for (const float s : {-1.0f, 1.0f}) {
        const float wing[] = {cx + s * r * 0.58f, cy, cx + s * r * 0.2f, cy};
        p.edge(wing, 2, 5, false, rgba(kPlaneMark, 1)), p.lines(wing, 2, 5, rgba(kPlaneMark, 1));
    }
    p.circle(cx, cy, 4.5f, 0, rgba(kPlaneMark, 1));
}

// A part of the round dial's ring, lit from its beginning to u (0 to 1) in colours that go from one to the next. It may run either way.
void sweep(const Paint& p, float r0, float r1, float from, float to, float u, uint32_t first, uint32_t second, uint32_t third) {
    constexpr int kSteps = 36;
    const auto band = [&](float a, float b, float in, float out, uint32_t color) { p.band(0, 0, in, out, std::min(a, b), std::max(a, b), color); };
    const auto at = [&](float v) { return from + (to - from) * v; };
    const float over = to > from ? 0.35f : -0.35f;
    band(from - over, to + over, r0 - 1.4f, r1 + 1.4f, dark(0.45f)), band(from, to, r0, r1, white(0.18f));
    for (int i = 0; i < kSteps; i++) {
        const float a = static_cast<float>(i) / kSteps, b = std::min(u, static_cast<float>(i + 1) / kSteps), mix = 2 * a;
        if (b - a > 0.001f) band(at(a), at(b) + (b < u ? over : 0), r0, r1, rgba(mix < 1 ? mixRgb(first, second, mix) : mixRgb(second, third, mix - 1), 1));
    }
    const Gauge g{p, 0, 0};
    g.mark(r0 - 10, r1 + 5, at(u), 4.5f, 0xFFFFFFFF);
}
// The numbers inside it: `steps` of them after the first, which is 0.
void ringNumbers(const Paint& p, float from, float to, int steps, int step, float r, float size, bool zero = true) {
    const Gauge g{p, 0, 0};
    for (int i = 0; i <= steps; i++) {
        const float deg = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
        g.mark(213, 203, deg, 3.4f, white(0.95f));
        if ((i || zero) && (steps <= 8 || i % 2 == 0)) g.number(r, deg, i * step, size, 0xE6EAF0FF);
    }
}
void climbArrow(const Paint& p, float x, float y, float size, float climb) {
    const float s = climb < 0 ? -1.0f : 1.0f, xy[] = {x - size, y + size * 0.7f * s, x + size, y + size * 0.7f * s, x, y - size * 0.8f * s};
    p.edge(xy, 3, 0, true, rgba(kHull, 1)), p.poly(xy, 3, rgba(climb < 0 ? 0xE5A43A : kHull, 1));
}

// In the drawings' own units, (0, 0) the middle; `whole` is in the dial's, for what it shares with the cars'.
void digitalPlane(const Paint& p, const Paint& whole, const Colors& colors, const DialView& view, int hidden, float alpha) {
    const SpeedScale scale = speedScale(view.topMph, Unit::Knots);
    const float knots = knotsOf(view);
    horizon(p, 0, -10, 128, view, 3.4f, 0x2A6FC0, 0x5A2A6E, std::max(alpha, 0.0f));
    p.circle(0, -10, 129, 2, rgba(0x6A6D78, 1));
    sweep(p, 218, 238, -140, -20, std::min(1.0f, knots / static_cast<float>(scale.end)), colors[ArcLow], mixRgb(colors[ArcLow], colors[ArcMid], 0.35f), colors[ArcMid]);
    ringNumbers(p, -140, -20, scale.end / scale.step, scale.step, 180, 20);
    constexpr float kTopFeet = 10000;
    sweep(p, 218, 238, 140, 20, view.altitudeKnown ? std::clamp(sane(view.feet) / kTopFeet, 0.0f, 1.0f) : 0, 0x8F7BFF, mixRgb(0x8F7BFF, colors[ArcMid], 0.5f), colors[ArcMid]);
    ringNumbers(p, 140, 20, 5, 2, 184, 20);
    p.text(123, 70, "x1000", 13, rgba(kSoft, 1), kCentred);
    const auto window = [&](float x, const std::string& number, const char* unit) {
        p.box(x - 58, -16, 116, 64, 10, 0x0B0D14FF, 0x6A6D78FF, 2);
        p.text(x, 9, number.c_str(), number.size() > 5 ? 30.0f : 36.0f, rgba(colors[SpeedText], 1), kCentred);
        p.text(x, 36, unit, 15, rgba(kSoft, 1), kCentred);
    };
    window(-146, std::to_string(speedNumber(sane(view.mph), Unit::Knots)), "KNOTS");
    window(146, view.altitudeKnown ? withCommas(std::lround(sane(view.feet))) : "--", "FEET");
    p.text(0, -206, ("HDG " + heading3(view)).c_str(), 26, rgba(colors[ArcLow], 1), kCentred);
    if (view.climbKnown) {
        const float climb = std::round(sane(view.climb) / 50) * 50;
        const std::string text = withCommas(std::lround(std::fabs(climb))) + " FT/MIN";
        if (climb != 0) climbArrow(p, -8 - 6.2f * static_cast<float>(text.size()), 145, 9, climb);
        p.text(climb != 0 ? 10.0f : 0.0f, 145, text.c_str(), 21, rgba(climb < 0 ? 0xE5A43A : kHull, 1), kCentred);
    }
    if (!(hidden & FuelGauge)) {
        Paint q = whole;
        q.ox += 25.5f * q.s;
        gauge(q, "FUEL", 274, view.fuel, view.fuelKnown, view.fuelGuess, colors[FuelBar]);
    }
    trip(whole, 170, 301, view.metres, Unit::Knots, colors);
    if (const char* legs = legsName(view.legs)) p.text(0, 97, legs, 14, rgba(view.legs == 4 ? 0xFF4D4D : view.legs == 0 ? kHull : kSoft, 1), kCentred);
}
void digitalHeli(const Paint& p, const Paint& whole, const Colors& colors, const DialView& view, int hidden) {
    const SpeedScale scale = speedScale(view.topMph, Unit::Knots);
    sweep(p, 218, 238, -125, 40, std::min(1.0f, knotsOf(view) / static_cast<float>(scale.end)), colors[ArcLow], mixRgb(colors[ArcLow], colors[ArcMid], 0.35f), colors[ArcMid]);
    ringNumbers(p, -125, 40, scale.end / scale.step, scale.step, 180, 22, false);  // the fuel's name is where the 0 would be
    p.text(-24, -138, "AIRSPEED", 17, rgba(0xD5D7DE, 1), kCentred);
    const std::string feet = view.altitudeKnown ? withCommas(std::lround(sane(view.feet))) : "--";
    p.text(-12, -62, feet.c_str(), feet.size() > 5 ? 74.0f : feet.size() > 3 ? 98.0f : 112.0f, rgba(colors[SpeedText], 1), kCentred, 1.5f);
    p.text(-12, 2, "FEET", 22, rgba(0xD5D7DE, 1), kCentred);
    p.text(2, 46, std::to_string(speedNumber(sane(view.mph), Unit::Knots)).c_str(), 48, rgba(colors[ArcLow], 1), KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE, 0.8f);
    p.text(12, 52, "KNOTS", 19, rgba(0xD5D7DE, 1), KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE);
    // 2,000 feet a minute up or down
    p.band(0, 0, 219.6f, 236.4f, 60, 120, dark(0.45f)), p.band(0, 0, 221, 235, 60, 120, white(0.18f));
    const Gauge g{p, 0, 0};
    if (view.climbKnown) {
        const float deg = 90 - 30 * std::clamp(sane(view.climb) / 2000, -1.0f, 1.0f);
        if (std::fabs(deg - 90) > 0.2f) p.band(0, 0, 221, 235, std::min(90.0f, deg), std::max(90.0f, deg), rgba(deg < 90 ? kHull : 0xE5A43A, 1));
        g.mark(215, 240, deg, 4, 0xFFFFFFFF);
    }
    constexpr const char* names[] = {"+2", "+1", "0", "-1", "-2"};
    for (int i = 0; i < 5; i++) {
        const float deg = 60 + 15 * static_cast<float>(i);
        g.mark(214, 204, deg, 3, white(0.95f)), p.text(g.x(184, deg), g.y(184, deg), names[i], 19, 0xE6EAF0FF, kCentred);
    }
    p.text(150, 126, "CLIMB", 15, rgba(kSoft, 1), kCentred);
    if (!(hidden & FuelGauge)) gauge(whole, "FUEL", 230, view.fuel, view.fuelKnown, view.fuelGuess, colors[FuelBar]);
    if (!(hidden & EngineGauge)) gauge(whole, "ENG", 250, view.health, view.healthKnown, false, hullColor(hundred(view.health)));
    p.text(0, 180, ("HDG " + heading3(view) + (view.poseKnown ? std::string("  ") + cardinal(sane(view.heading)) : "")).c_str(), 23, rgba(kCompassPink, 1), kCentred);
    trip(whole, 170, 301, view.metres, Unit::Knots, colors);
}

// A hand of an altimeter
void hand(const Gauge& g, float length, float deg, float width, uint32_t color) {
    const float back = length * 0.14f;
    const auto line = [&](float dx, float dy, uint32_t c) {
        const float xy[] = {g.x(-back, deg) + dx, g.y(-back, deg) + dy, g.x(length, deg) + dx, g.y(length, deg) + dy};
        g.p.lines(xy, 2, width, c);
    };
    line(1.5f, 3, 0x00000070), line(0, 0, color);
}
void hub(const Gauge& g, float r) { g.p.circle(g.cx, g.cy, r, 0, 0x1A1B1EFF), g.p.circle(g.cx, g.cy, r, 1.6f, 0x3A3B40FF), g.p.circle(g.cx, g.cy, r * 0.45f, 0, 0x08090AFF); }
// Feet on wheels, k as big as the odometer's; the last one is white and turns all the time.
void drum(const Paint& p, float x, float y, float feet, bool known, float k, uint32_t ink) {
    constexpr int kNumbers = 5;
    const float wide = kNumbers * kWheelW + (kNumbers - 1) * kWheelGap;
    const Paint q{p.api, p.x(x), p.y(y), p.s * k, p.dim, p.font, p.outline};
    q.box(-wide / 2 - 4, -kWheelH / 2 - 4, wide + 8, kWheelH + 8, 3, 0x060606FF, 0x55565AFF, 1.6f);
    const float v = std::clamp(sane(feet), 0.0f, 99999.0f);
    int left = static_cast<int>(v);
    float turn = v - static_cast<float>(left);
    for (int i = kNumbers; i-- > 0; left /= 10) {
        const bool last = i == kNumbers - 1;
        wheel(q, -wide / 2 + static_cast<float>(i) * (kWheelW + kWheelGap), -kWheelH / 2, kWheelW, kWheelH, known ? left % 10 : -1, known ? turn : 0, 21, last ? 0x17171AFF : rgba(ink, 1), last ? 0xECE6D6FF : 0x151516FF);
        if (left % 10 != 9) turn = 0;
    }
}
// The hours it has run, in a small window
void hours(const Paint& p, float x, float y, const DialView& view, float k, uint32_t ink) {
    const Paint q{p.api, p.x(x), p.y(y), p.s * k, p.dim, p.font, p.outline};
    q.box(-34, -10, 68, 20, 3, 0x060606FF, 0x55565AFF, 1.4f);
    q.text(0, 0.5f, hoursText(view.metres).c_str(), 15, rgba(ink, 1), kCentred);
    q.text(0, 17, "HOURS", 8.5f, rgba(ink, 0.8f), kCentred);
}
void altitudeHands(const Gauge& g, const DialView& view, float shorter, float longer, uint32_t color) {
    if (view.altitudeKnown) {
        const float feet = std::max(0.0f, sane(view.feet));
        hand(g, shorter, std::fmod(feet, 10000.0f) * 0.036f, shorter * 0.16f, 0xF1F1ECFF);
        if (color) g.needle(longer, std::fmod(feet, 1000.0f) * 0.36f, 2.6f, 13);
        else hand(g, longer, std::fmod(feet, 1000.0f) * 0.36f, 4, 0xF1F1ECFF);
    }
    if (!color || !view.altitudeKnown) hub(g, color ? 13.0f : 11.0f);
}
// The small round one with a needle over `parts` parts, from -120 to 120 degrees. at below 0: no needle.
void tiny(const Paint& p, float cx, float cy, float r, const char* name, uint32_t color, const char* const (&labels)[5], float at, uint32_t ink, float alpha) {
    const float k = r / 60;
    const Gauge g{{p.api, p.x(cx), p.y(cy), p.s * k, p.dim, p.font, p.outline}, 0, 0};
    g.face(60, alpha);
    for (int i = 0; i <= 8; i++) {
        const float deg = -120 + 30 * static_cast<float>(i);
        g.mark(48, i % 2 ? 43.0f : 39, deg, i % 2 ? 1.2f : 2.6f, rgba(ink, 1));
        if (i % 2 == 0) g.p.text(g.x(29, deg), g.y(29, deg), labels[i / 2], 13, rgba(ink, 1), kCentred);
    }
    g.p.text(0, 34, name, 11, rgba(color, 1), kCentred);
    if (at >= 0) g.needle(38, -120 + 240 * std::min(at, 1.0f), 1.6f, 6.5f);
    else hub(g, 6.5f);
}
void fuelDial(const Paint& p, float cx, float cy, float r, const Colors& colors, const DialView& view, uint32_t ink, float alpha) {
    constexpr const char* labels[] = {"E", "", "\xC2\xBD", "", "F"};
    tiny(p, cx, cy, r, "FUEL", colors[FuelBar], labels, view.fuelKnown ? hundred(view.fuel) / 100 : -1, ink, alpha);
}
// The compass of a boat: a strip that runs past a window
void compassStrip(const Paint& p, float x, float y, const DialView& view, uint32_t ink) {
    constexpr float kWide = 116, kHigh = 32, kDegree = 1.05f;
    p.box(x - kWide / 2, y - kHigh / 2, kWide, kHigh, 5, 0x060606FF, 0x77787CFF, 1.7f);
    if (view.poseKnown) {
        const bool cuts = p.api->clip_begin && p.api->clip_end;
        if (cuts) p.api->clip_begin(p.api->context, p.x(x - kWide / 2 + 2), p.y(y - kHigh / 2), (kWide - 4) * p.s, kHigh * p.s, 0);
        const float heading = sane(view.heading);
        const int near = static_cast<int>(std::lround(heading / 15));
        for (int i = near - 5; i <= near + 5; i++) {
            const float at = (static_cast<float>(15 * i) - heading) * kDegree;
            if (std::fabs(at) > (cuts ? 70.0f : 46.0f)) continue;
            const int eighth = ((i % 24) + 24) % 24;
            p.line(x + at, y - 14, x + at, y - (eighth % 3 ? 9.5f : 7.0f), 1.4f, rgba(ink, 1));
            if (eighth % 3 == 0) p.text(x + at, y + 4, cardinal(static_cast<float>(15 * eighth)), 14, rgba(eighth ? ink : kNeedle, 1), kCentred);
        }
        if (cuts) p.api->clip_end(p.api->context);
    }
    p.line(x, y - 17, x, y - 7, 2.6f, rgba(kPlaneMark, 1));
}

// A helicopter's: airspeed, altitude and fuel, where a car has its revs and its speed.
void rotorcraft(const Paint& p, const Colors& colors, const DialView& view, Part part, int hidden, float alpha, uint32_t ink) {
    if (part == Part::Both || part == Part::Revs) {
        const Gauge t{p, 117, 226};
        t.face(115, alpha);
        const SpeedScale scale = speedScale(view.topMph, Unit::Knots);
        const auto to = [&scale](float n) { return -135 + 270 * n / static_cast<float>(scale.end); };
        const int steps = scale.end / scale.step;
        for (int i = 0; i <= steps * 4; i++) t.mark(99, i % 4 ? 93.0f : 86.0f, to(static_cast<float>(i * scale.step) / 4), i % 4 ? 0.9f : 2.6f, rgba(ink, 1));
        for (int i = 0; i <= steps; i++) t.number(71, to(static_cast<float>(i * scale.step)), i * scale.step, scale.end > 99 ? 15.0f : 17.0f, rgba(ink, 1));
        p.text(t.cx, t.cy - 42, "AIRSPEED", 11, rgba(ink, 1), kCentred), p.text(t.cx, t.cy - 30, "KNOTS", 9, rgba(ink, 0.75f), kCentred);
        if (!(hidden & EngineGauge)) {
            p.text(t.cx, t.cy + 29, "ENGINE", 9, rgba(ink, 0.8f), kCentred);
            p.text(t.cx, t.cy + 44, view.healthKnown ? (std::to_string(std::lround(hundred(view.health))) + "%").c_str() : "--", 16, rgba(view.healthKnown ? hullColor(hundred(view.health)) : ink, 1), kCentred);
        }
        hours(p, t.cx, t.cy + 76, view, 1, colors[OdoText] == kDefaultColors[OdoText] ? kInk : colors[OdoText]);
        t.needle(90, to(std::min(knotsOf(view), static_cast<float>(scale.end))), 2.6f, 11);
        faded(p, alpha, [&](const Paint& q) { Gauge{q, t.cx, t.cy}.glass(115); });
    }
    if ((part == Part::Both || part == Part::Info) && !(hidden & FuelGauge)) fuelDial(p, 117, 56, 52, colors, view, ink, alpha);
    if (part != Part::Both && part != Part::Speed) return;
    const Gauge v{p, 384, 176};
    v.face(165, alpha);
    for (int i = 0; i < 50; i++) v.mark(149, i % 5 ? 143.0f : 134, 7.2f * static_cast<float>(i), i % 5 ? 1.0f : 3, rgba(ink, 1));
    for (int i = 0; i < 10; i++) v.number(115, 36 * static_cast<float>(i), i, 25, rgba(ink, 1));
    p.text(v.cx, v.cy - 80, "ALTITUDE", 14, rgba(ink, 1), kCentred), p.text(v.cx, v.cy - 65, "100 FEET", 9.5f, rgba(ink, 0.8f), kCentred);
    p.text(v.cx, v.cy - 42, (heading3(view) + (view.poseKnown ? std::string("  ") + cardinal(sane(view.heading)) : "")).c_str(), 14, rgba(ink, 1), kCentred);
    drum(p, v.cx, v.cy + 38, view.feet, view.altitudeKnown, 0.95f, ink);
    p.text(v.cx, v.cy + 64, "CLIMB", 9.5f, rgba(ink, 0.8f), kCentred);
    for (int i = -4; i <= 4; i++) p.line(v.cx + 13 * static_cast<float>(i), v.cy + 72, v.cx + 13 * static_cast<float>(i), v.cy + (i % 2 ? 77.0f : 81.0f), 1.6f, rgba(ink, 1));
    if (view.climbKnown) {
        const float x = v.cx + 52 * std::clamp(sane(view.climb) / 2000, -1.0f, 1.0f), xy[] = {x, v.cy + 79, x - 6.5f, v.cy + 91, x + 6.5f, v.cy + 91};
        p.poly(xy, 3, rgba(sane(view.climb) > -50 ? kHull : 0xE5A43A, 1));
    }
    altitudeHands(v, view, 55, 128, 1);
    faded(p, alpha, [&](const Paint& q) { Gauge{q, v.cx, v.cy}.glass(165); });
}
// A plane's six, as in a small one's cockpit. (0, 0) is their middle.
void cockpit(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha, uint32_t ink) {
    constexpr float kTop = -103, kLow = 33;
    if (!(hidden & FuelGauge)) fuelDial(p, -207, -135, 56, colors, view, ink, alpha);
    constexpr const char* climbs[] = {"-2", "-1", "0", "1", "2"};
    tiny(p, 207, -135, 56, "CLIMB", ink, climbs, view.climbKnown ? 0.5f + 0.5f * std::clamp(sane(view.climb) / 2000, -1.0f, 1.0f) : -1, ink, alpha);

    // The horizon
    const Gauge h{p, 0, kTop};
    h.face(128, alpha);
    horizon(p, h.cx, h.cy, 101, view, 2.7f, kSky, kGround, 1);
    for (const float t : {-60.0f, -45.0f, -30.0f, -20.0f, -10.0f, 0.0f, 10.0f, 20.0f, 30.0f, 45.0f, 60.0f}) h.mark(117, 104, t, 2.7f, rgba(ink, 1));
    if (view.poseKnown) {
        const float bank = std::clamp(-sane(view.roll), -60.0f, 60.0f), xy[] = {h.x(100, bank), h.y(100, bank), h.x(87, bank - 5), h.y(87, bank - 5), h.x(87, bank + 5), h.y(87, bank + 5)};
        p.poly(xy, 3, rgba(kPlaneMark, 1));
    }
    if (const char* legs = legsName(view.legs)) p.text(0, kTop + 111, legs, 10, rgba(view.legs == 4 ? 0xFF4D4D : view.legs == 0 ? kHull : ink, 1), kCentred);

    // Airspeed, with the hours it has flown
    const Gauge a{p, -195, kLow};
    a.face(104, alpha);
    const SpeedScale scale = speedScale(view.topMph, Unit::Knots);
    const int steps = scale.end / scale.step;
    const auto to = [&scale](float n) { return 320 * n / static_cast<float>(scale.end); };
    p.band(a.cx, a.cy, 90, 94, 50, 225, 0x3FE070FF), p.band(a.cx, a.cy, 90, 94, 225, 290, 0xFFD23AFF);
    for (int i = 0; i <= steps * 2; i++) a.mark(90, i % 2 ? 84.0f : 78.0f, to(static_cast<float>(i * scale.step) / 2), i % 2 ? 1.3f : 2.8f, rgba(ink, 1));
    a.mark(94, 77, 290, 4, rgba(kNeedle, 1));
    for (int i = 0; i <= steps; i++) a.number(63, to(static_cast<float>(i * scale.step)), i * scale.step, 15, rgba(ink, 1));
    p.text(a.cx, a.cy - 36, "AIRSPEED", 10.5f, rgba(ink, 1), kCentred), p.text(a.cx, a.cy - 24, "KNOTS", 8.5f, rgba(ink, 0.8f), kCentred);
    hours(p, a.cx, a.cy + 27, view, 0.8f, colors[OdoText] == kDefaultColors[OdoText] ? kInk : colors[OdoText]);
    hand(a, 78, to(std::min(knotsOf(view), static_cast<float>(scale.end))), 4.2f, 0xF1F1ECFF), hub(a, 9.5f);

    // Altitude: the short hand for thousands of feet, the long one for hundreds
    const Gauge f{p, 195, kLow};
    f.face(104, alpha);
    for (int i = 0; i < 50; i++) f.mark(90, i % 5 ? 84.0f : 78.0f, 7.2f * static_cast<float>(i), i % 5 ? 1.1f : 2.8f, rgba(ink, 1));
    for (int i = 0; i < 10; i++) f.number(64, 36 * static_cast<float>(i), i, 17, rgba(ink, 1));
    p.text(f.cx, f.cy - 30, "ALTITUDE", 9.5f, rgba(ink, 1), kCentred);
    drum(p, f.cx, f.cy + 32, view.feet, view.altitudeKnown, 0.72f, ink);
    altitudeHands(f, view, 42, 74, 0);

    // The compass: the card turns, the plane doesn't
    const Gauge c{p, 0, kLow + 102};
    c.face(96, alpha);
    if (view.poseKnown) {
        constexpr const char* names[] = {"N", "E", "S", "W"};
        for (int i = 0; i < 36; i++) {
            const float t = static_cast<float>(10 * i) - sane(view.heading);
            c.mark(80, i % 3 ? 74.0f : 69.0f, t, i % 3 ? 1.3f : 2.4f, rgba(ink, 1));
            if (i % 3) continue;
            textTurn = {t, 0};
            if (i % 9 == 0) p.text(c.x(56, t), c.y(56, t), names[i / 9], 18, rgba(i ? ink : kNeedle, 1), kCentred);
            else p.text(c.x(58, t), c.y(58, t), std::to_string(i).c_str(), 11.5f, rgba(ink, 1), kCentred);
            textTurn = {};
        }
    }
    const float mark[] = {-7, c.cy - 85, 7, c.cy - 85, 0, c.cy - 73};
    p.poly(mark, 3, rgba(kPlaneMark, 1));
    const float y = c.cy, body[] = {0, y - 33, 4, y - 14, 28, y, 28, y + 6, 4, y, 2.5f, y + 18, 11, y + 25, 11, y + 29, 0, y + 25.5f, -11, y + 29, -11, y + 25, -2.5f, y + 18, -4, y, -28, y + 6, -28, y, -4, y - 14};
    p.poly(body, 16, rgba(kPlaneMark, 1));
}

void gauges(const Paint& p, const Colors& colors, const DialView& view, Unit unit, Part part, int hidden, float alpha) {
    const uint32_t ink = colors[SpeedText] == kDefaultColors[SpeedText] ? kInk : colors[SpeedText], red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? kNeedle : redMark(colors[ArcHigh]);
    static constexpr float kFrom = -135, kSweep = 270;

    if (view.kind == Kind::Heli) return rotorcraft(p, colors, view, part, hidden, alpha, ink);
    const bool boat = view.kind == Kind::Boat;

    // Revs, gear and nitrous
    if ((part == Part::Both || part == Part::Revs) && !(hidden & Tach)) {
    const Gauge t{p, 117, 226};
    t.face(115, alpha);
    const auto turn = [](float rev) { return kFrom + kSweep * rev / g_axis.top; };
    if (view.battery) zones(t, [](float u) { return kFrom + kSweep * u; }, 103, 92, 77, 15, ink, red);
    else {
    if (g_axis.red < g_axis.top - 0.001f) p.band(t.cx, t.cy, 100.3f, 103.7f, turn(g_axis.red), turn(g_axis.top), rgba(red, 1));
    const int numbers = lastNumber(), parts = g_axis.top > 13 ? 2 : 5;
    for (int i = 0; i <= numbers * parts; i++) {
        const float rev = static_cast<float>(i) / static_cast<float>(parts);
        t.mark(99, i % parts ? 93.0f : 86.0f, turn(rev), i % parts ? 0.9f : 2.6f, rgba(isRed(rev) ? red : ink, 1));
    }
    for (int i = 0; i <= numbers; i++) {
        const float v = static_cast<float>(i);
        if (g_axis.top <= 9.5f || i % 2 == 0) t.number(73, turn(v), i, g_axis.top > 13 ? 14.0f : 17.0f, rgba(isRed(v) ? red : ink, 1));
    }
    p.text(t.cx, t.cy - 42, "RPM", 11, rgba(ink, 1), kCentred);
    p.text(t.cx, t.cy - 30, "x1000", 9, rgba(ink, 0.75f), kCentred);
    }
    if (view.battery) p.text(t.cx, t.cy - 43, "READY", 11, rgba(kEco, view.ready ? 1 : 0.15f), kCentred), regenLight(p, t.cx, t.cy - 25, 9.5f, view.regen);
    if (onRoad(view.kind)) {
        const uint32_t gear = gearColor(Style::Classic, colors[GearText]);
        p.box(t.cx - 16, t.cy + 17, 32, 38, 4, rgba(mixRgb(colors[GearBack], 0x000000, 0.55f), 1), white(0.45f), 1);
        p.text(t.cx, t.cy + 36, gearShown(view).c_str(), gearSize(view, 29), rgba(gear, 1), kCentred);
    }
    if (boat) p.text(t.cx, t.cy + 58, "ENGINE", 11, rgba(ink, 0.8f), kCentred);
    else if (view.nosKnown && !(hidden & NosGauge)) small(p, t.cx, t.cy + 89, "NOS", view.nos, true, colors[NosBar]);
    t.needle(90, view.battery ? kFrom + kSweep * along(view.power) : turn(std::clamp(view.needle, 0.0f, g_axis.top)), 2.6f, 11);
    faded(p, alpha, [&](const Paint& q) { Gauge{q, t.cx, t.cy}.glass(115); });
    }
    if (boat && (part == Part::Both || part == Part::Info) && !(hidden & FuelGauge)) fuelDial(p, 117, 56, 52, colors, view, ink, alpha);
    if (part != Part::Both && part != Part::Speed) return;

    // Speed, distance, fuel and lamps
    const Gauge v{p, 384, 176};
    v.face(165, alpha);
    const SpeedScale scale = speedScale(view.topMph, unit);
    const auto to = [&scale](float n) { return kFrom + kSweep * n / static_cast<float>(scale.end); };
    const int steps = scale.end / scale.step, minor = scale.step == 10 ? 5 : 10;
    for (int i = 0; i <= steps * minor; i++) {
        const bool big = i % minor == 0, half = i % minor == minor / 2 && minor == 10;
        v.mark(149, big ? 133.0f : half ? 138.0f : 143.5f, to(static_cast<float>(i * scale.step) / static_cast<float>(minor)), big ? 3 : half ? 1.7f : 0.8f, rgba(ink, 1));
    }
    for (int i = 0; i <= steps; i++) v.number(116, to(static_cast<float>(i * scale.step)), i * scale.step, 20, rgba(ink, 1));
    p.text(v.cx, v.cy - 77, unit == Unit::Kph ? "KM/H" : unit == Unit::Knots ? "KNOTS" : "MPH", 14, rgba(ink, 1), kCentred);
    if (boat) {
        compassStrip(p, v.cx, v.cy + 46, view, ink);
        odometer(p, v.cx, v.cy + 92, view.metres, unit, colors[OdoText] == kDefaultColors[OdoText] ? kInk : colors[OdoText]);
        p.text(v.cx, v.cy + 118, hoursName(view.kind), 10, rgba(ink, 0.8f), kCentred);
        p.text(v.cx, v.cy - 52, view.hullKnown ? ("HULL " + std::to_string(std::lround(hundred(view.hull))) + "%").c_str() : "HULL --", 13, rgba(view.hullKnown ? hullColor(hundred(view.hull)) : ink, 1), kCentred);
    } else {
    arrow(p, v.cx - 72, v.cy - 50, -1, view.left);
    beam(p, v.cx - 43, v.cy - 50, false, view.lowBeam);
    engine(p, v.cx - 15, v.cy - 50, view.checkEngine);
    brake(p, v.cx + 16, v.cy - 50, view.parkingBrake);
    beam(p, v.cx + 45, v.cy - 50, true, view.highBeam);
    arrow(p, v.cx + 72, v.cy - 50, 1, view.right);
    odometer(p, v.cx, v.cy + 54.5f, view.metres, unit, colors[OdoText] == kDefaultColors[OdoText] ? kInk : colors[OdoText]);
    p.text(v.cx, v.cy + 81, unit == Unit::Kph ? "KILOMETERS" : "MILES", 9, rgba(ink, 0.8f), kCentred);
    if (!(hidden & FuelGauge)) small(p, v.cx, v.cy + 132, view.battery ? "BATTERY" : "FUEL", view.fuel, view.fuelKnown, fuelColor(view.battery, colors[FuelBar]));
    }
    const float shown = std::fabs(view.mph) * inUnit(unit);
    v.needle(134, to(std::isfinite(shown) ? std::min(shown, static_cast<float>(scale.end)) : 0), 3.2f, 15);
    faded(p, alpha, [&](const Paint& q) { Gauge{q, v.cx, v.cy}.glass(165); });
}

// ---------- Watch ----------
// A sports watch: a wide ring with the numbers, a knurled metal one, a silver face with three small dials, and behind it
// the rev counter and a dial with two small screens. In the preview's coordinates: (0, 0) is the middle of the watch.
constexpr float kLowFuel = 25;  // percent
constexpr uint32_t kWatchInk = 0xF1F1EC, kAmber = 0xE2A43B, kLcd = 0xC3CD9A;

void turned(const Paint& p, float x, float y, const char* text, float size, uint32_t color, float degrees, float lean = 0) {
    textTurn = {degrees, lean};
    p.text(x, y, text, size, color, kCentred);
    textTurn = {};
}
// A red needle with a white core and a white end at the hub.
void redNeedle(const Paint& p, float cx, float cy, float length, float deg, float half, float hub) {
    const float a = deg * kPi / 180, s = std::sin(a), c = std::cos(a);
    const auto blade = [&](float dx, float dy, float from, float to, float wide, float narrow, uint32_t color) {
        const auto at = [&](float along, float out, float* xy) { xy[0] = cx + dx + along * s + out * c, xy[1] = cy + dy - along * c + out * s; };
        float xy[8];
        at(from, -wide, xy), at(to, -narrow, xy + 2), at(to, narrow, xy + 4), at(from, wide, xy + 6);
        p.poly(xy, 4, color);
    };
    blade(2.5f, 4, 0, length, half + 0.8f, half * 0.5f + 0.8f, 0x00000048);
    p.circle(cx, cy + 1.5f, hub + 1.5f, 0, 0x00000090);
    for (int i = 0; i < 4; i++) {
        const uint32_t v = 0x10 + static_cast<uint32_t>(i) * 9;
        p.circle(cx - 0.05f * hub * static_cast<float>(i), cy - 0.07f * hub * static_cast<float>(i), hub * (1 - 0.13f * static_cast<float>(i)), 0, v << 24 | v << 16 | (v + 2) << 8 | 0xFF);
    }
    p.circle(cx, cy, hub * 0.6f, 0, 0x121214FF);
    blade(0, 0, 0, length, half, half * 0.5f, 0xE0302AFF);
    blade(0, 0, hub * 0.9f, length - 4, half * 0.3f, half * 0.14f, 0xFFFFFFD0);
    p.line(cx, cy, cx + hub * 0.95f * s, cy - hub * 0.95f * c, 2 * half, 0xF3F3F0FF);
    p.circle(cx, cy, half, 0, 0xF3F3F0FF);
}
// The dark dial at each side.
void side(const Paint& p, float cx, float cy, float r, float alpha) {
    faded(p, alpha, [&](const Paint& q) {
        q.circle(cx, cy, r + 1, 0, 0x0A0A0CFF);
        KeroBoxStyleV1 style = {};
        style.fill = 0x34343AFF, style.fill_to = 0x121215FF, style.radius = r;
        q.box(cx - r, cy - r, 2 * r, 2 * r, style);
    });
    p.circle(cx, cy, r, 2.2f, 0x5D5C63FF), p.circle(cx, cy, r - 3, 1.8f, 0x00000099);
}
// A small dial on the silver face: from 0 at the bottom, round the left, to 100 at the top. First what is behind it.
void smallFace(const Paint& p, float cx, float cy) {
    p.circle(cx, cy + 1, 44.6f, 0, 0xFFFFFF90), p.circle(cx, cy, 43.6f, 0, 0x1A191BFF);
    KeroBoxStyleV1 style = {};
    style.fill = 0x3A3735FF, style.fill_to = 0x575250FF, style.radius = 43;
    p.box(cx - 43, cy - 43, 86, 86, style);
}
void smallDial(const Paint& p, float cx, float cy, float percent, bool known, bool redEnd) {
    const Gauge g{p, cx, cy};
    for (int i = 0; i <= 10; i++) g.mark(38, i % 5 ? 33.0f : 29.0f, -155 + 15 * static_cast<float>(i), i % 5 ? 1.3f : 2.6f, i || !redEnd ? rgba(kWatchInk, 1) : 0xE0302AFF);
    if (known) {
        const float deg = -155 + 1.5f * (inRange(percent, 0, 100) ? percent : 0);
        g.mark(-9, 29, deg, 2.4f, rgba(kWatchInk, 1));
    }
    p.circle(cx, cy, 6, 0, 0x000000FF), p.circle(cx, cy, 5.3f, 0, 0x2A2A2DFF);
}
void pump(const Paint& p, float x, float y, uint32_t color) {
    p.box(x, y, 13, 19, 1.5f, color), p.box(x + 2.5f, y + 3, 8, 5, 0, 0x45413FFF);
    const float hose[] = {x + 14, y + 5, x + 18, y + 9, x + 18, y + 16, x + 16.5f, y + 17.3f, x + 15, y + 16, x + 15, y + 12, x + 13, y + 12};
    p.lines(hose, 7, 1.6f, color);
}
void screen(const Paint& p, float x, float y, float w, float h, uint32_t back) {
    p.box(x - 4, y - 4, w + 8, h + 8, 6, 0x08080AFF, 0x6A6D72FF, 1.2f);
    KeroBoxStyleV1 style = {};
    style.fill = rgba(mixRgb(back, 0x000000, 0.06f), 1), style.fill_to = rgba(back, 1), style.radius = 3;
    p.box(x, y, w, h, style);
    p.box(x, y, w, 5, 2.5f, 0x00000038);
}
// A digit of seven bars; the ones that are off show faintly, as on a real screen. What: a digit, 'R', 'N', '-' or ' '.
void segments(const Paint& p, float x, float y, float w, float h, float thick, char what, uint32_t ink) {
    constexpr uint8_t digits[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};  // bit 0: a, the top; round to f; g, the middle
    const uint8_t on = what >= '0' && what <= '9' ? digits[what - '0'] : what == 'R' || what == 'P' ? 0x73 : what == 'N' ? 0x36 : what == '-' ? 0x40 : 0;
    const float k = thick / 2, gap = thick * 0.19f;
    const auto bar = [&](float bx, float by, float length, bool upright, uint32_t color) {
        const float a = gap, b = length - gap;
        float xy[12];
        if (upright) {
            const float in[] = {bx, by + a, bx + k, by + a + k, bx + k, by + b - k, bx, by + b, bx - k, by + b - k, bx - k, by + a + k};
            std::copy(std::begin(in), std::end(in), xy);
        } else {
            const float in[] = {bx + a, by, bx + a + k, by - k, bx + b - k, by - k, bx + b, by, bx + b - k, by + k, bx + a + k, by + k};
            std::copy(std::begin(in), std::end(in), xy);
        }
        for (int i = 0; i < 6; i++) xy[2 * i] += (y + h - xy[2 * i + 1]) * 0.105f;  // leaning a little
        p.poly(xy, 6, color);
    };
    const float half = h / 2;
    for (int i = 0; i < 7 && what != 'D'; i++) {
        const uint32_t color = rgba(ink, on >> i & 1 ? 1.0f : 0.09f);
        switch (i) {
        case 0: bar(x, y, w, false, color); break;
        case 1: bar(x + w, y, half, true, color); break;
        case 2: bar(x + w, y + half, half, true, color); break;
        case 3: bar(x, y + h, w, false, color); break;
        case 4: bar(x, y + half, half, true, color); break;
        case 5: bar(x, y, half, true, color); break;
        default: bar(x, y + half, w, false, color); break;
        }
    }
    if (what == 'D') {  // a straight back with square corners and a cut off front, or it would be a 0
        const auto piece = [&](std::initializer_list<float> of) {
            float xy[16];
            int n = 0;
            for (const float v : of) xy[n++] = v;
            for (int i = 0; i < n; i += 2) xy[i] += (y + h - xy[i + 1]) * 0.105f;
            p.poly(xy, n / 2, rgba(ink, 1));
        };
        const float l = x - k, r = x + w + k, t = y - k, b = y + h + k, cut = w * 0.55f, in = thick * 0.42f;
        piece({l, t, l + thick, t, l + thick, b, l, b});
        piece({l + thick + gap, t, r - cut, t, r - cut - in, t + thick, l + thick + gap, t + thick});
        piece({l + thick + gap, b, r - cut, b, r - cut - in, b - thick, l + thick + gap, b - thick});
        piece({r - cut + gap, t, r, t + cut, r - thick, t + cut + in, r - cut - in + gap, t + thick});
        piece({r - cut + gap, b, r, b - cut, r - thick, b - cut - in, r - cut - in + gap, b - thick});
        piece({r, t + cut + gap, r, b - cut - gap, r - thick, b - cut - in - gap, r - thick, t + cut + in + gap});
        return;
    }
    if (what != 'R' && what != 'N') return;
    // Seven bars can't make these two: a slanted one more, the leg of the R or the middle of the N
    const float fromX = what == 'R' ? x + w * 0.35f : x + k, fromY = what == 'R' ? y + half + k : y + k, toX = what == 'R' ? x + w : x + w - k, toY = y + h - k * 0.4f;
    float leg[] = {fromX - k * 0.9f, fromY, fromX + k * 0.9f, fromY, toX + k * 0.9f, toY, toX - k * 0.9f, toY};
    for (int i = 0; i < 4; i++) leg[2 * i] += (y + h - leg[2 * i + 1]) * 0.105f;
    p.poly(leg, 4, rgba(ink, 1));
}

void watch(const Paint& p, const Colors& colors, const DialView& view, Unit unit, Part part, int hidden, float alpha) {
    const bool nos = view.nosKnown && !(hidden & NosGauge), health = !(hidden & EngineGauge);
    const auto chosen = [&colors](ColorId id, uint32_t usual) { return colors[id] == kDefaultColors[id] ? usual : colors[id]; };
    const uint32_t ink = chosen(SpeedText, kWatchInk), red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? 0xE0302A : redMark(colors[ArcHigh]);
    const bool all = part == Part::Both;
    constexpr float kR = 192, kCut = 170, kOpen = 27.7f;  // the ring, and degrees from straight down to where its cut begins
    Paint plain = p;  // for what is on a background of its own
    plain.outline = 0;
    // The dials at the sides go on behind the watch: they mustn't show through it
    const float disc[] = {p.x(0), p.y(0), (kR + 2.5f) * p.s};
    const bool holed = all && alpha < 1 && fading.begin && fading.begin(fading.on, 1, disc);

    if ((all || part == Part::Revs) && !(hidden & Tach)) {
        const Gauge t{p, -222, 8};
        side(p, t.cx, t.cy, 142, alpha);
        const auto turn = [](float rev) { return -142 + 156 * rev / g_axis.top; };
        if (view.battery) zones(t, [](float u) { return -142 + 156 * u; }, 126, 113, 95, 19, ink, red);
        else {
        if (g_axis.red < g_axis.top - 0.001f) p.band(t.cx, t.cy, 116.5f, 125.5f, turn(g_axis.red), turn(g_axis.top), rgba(red, 1));
        const int numbers = lastNumber(), parts = g_axis.top > 13 ? 2 : 5;
        for (int i = 0; i <= numbers * parts; i++) t.mark(126, i % parts ? 117.0f : 111.0f, turn(static_cast<float>(i) / static_cast<float>(parts)), i % parts ? 2.0f : 4.0f, rgba(ink, 1));
        for (int i = 0; i <= numbers; i++)
            if (g_axis.top <= 9.5f || i % 2 == 0) t.number(93, turn(static_cast<float>(i)), i, g_axis.top > 13 ? 19.0f : 24.0f, rgba(isRed(static_cast<float>(i)) ? red : ink, 1));
        }
        p.text(t.cx - 10, t.cy + 88, view.battery ? "READY" : "x1000 RPM", 12.5f, view.battery ? rgba(kEco, view.ready ? 1 : 0.15f) : rgba(ink, 1), kCentred);
        if (view.battery) regenLight(p, t.cx - 10, t.cy + 68, 11.5f, view.regen);
        redNeedle(p, t.cx, t.cy, 112, view.battery ? -142 + 156 * along(view.power) : turn(std::clamp(view.needle, 0.0f, g_axis.top)), 3.6f, 15);
    }

    if ((all || part == Part::Info) && !(hidden & FuelGauge)) {
        constexpr float x = 222, y = 8;
        side(p, x, y, 142, alpha);
        const uint32_t odoInk = readable(chosen(OdoText, kScreenInk), kLcd);
        // Fuel, or the battery: full at the top, empty at the right
        const Gauge g{p, x, y};
        const auto turn = [](float percent) { return 94 - 0.84f * percent; };
        for (int i = 0; i <= 8; i++) g.mark(126, i % 4 ? 117.0f : 109.0f, turn(12.5f * static_cast<float>(i)), i % 4 ? 2.0f : 4.0f, i ? rgba(ink, 1) : rgba(red, 1));
        p.text(g.x(92, turn(100)), g.y(92, turn(100)), view.battery ? "100" : "F", view.battery ? 17.0f : 22.0f, rgba(ink, 1), kCentred);
        p.text(g.x(92, turn(50)), g.y(92, turn(50)), view.battery ? "50" : "1/2", 15, rgba(ink, 1), kCentred);
        p.text(g.x(94, turn(0)), g.y(94, turn(0)) - 3, view.battery ? "0" : "E", 22, rgba(red, 1), kCentred);
        // A warning light: dim until a quarter is left
        const bool low = view.fuelKnown && view.fuel <= kLowFuel;
        const uint32_t fuel = lamp(low, rgba(fuelColor(view.battery, colors[FuelBar]), 1));
        if (view.battery) p.text(x - 4, y - 52, "BATT", 13, fuel, kCentred);
        else pump(p, x - 12, y - 64, fuel);
        const float full = inRange(view.fuel, 0, 100) ? view.fuel : 0;
        if (view.fuelKnown) redNeedle(p, x, y, 108, turn(full), 3.6f, 15);
        screen(p, x - 26, y + 28, 138, 33, kLcd);
        const Wheels o = wheels(view.metres, unit);
        size_t first = 0;
        while (first + 2 < kWheels && !o.digit[first]) first++;
        for (size_t i = 0; i < kWheels; i++)
            segments(p, x - 17 + 15.3f * static_cast<float>(i) + (i + 1 == kWheels ? 3.7f : 0), y + 35, 10.5f, 20, 2.6f, !o.known ? '-' : i < first ? ' ' : static_cast<char>('0' + o.digit[i]), odoInk);
        p.circle(x + 74.3f, y + 55.3f, 1.5f, 0, rgba(odoInk, 1));
        plain.text(x + 103, y + 53, unit == Unit::Kph ? "km" : "mi", 10, rgba(odoInk, 1), kCentred);
        // Below, the screen with the lamps: flat above, round below as the dial itself
        const auto half = [&](float radius, float top, uint32_t color) {
            constexpr int n = 48;
            float xy[2 * n];
            const float open = std::acos(top / radius);  // from straight down to the corner
            for (int i = 0; i < n; i++) {
                const float a = open - 2 * open * static_cast<float>(i) / (n - 1);
                xy[2 * i] = x + radius * std::sin(a), xy[2 * i + 1] = y + radius * std::cos(a);
            }
            p.poly(xy, n, color);
        };
        half(132.2f, 67.8f, 0x6A6D72FF), half(131, 69, 0x08080AFF), half(127, 73, rgba(kLcd, 1));
        p.box(x - 103, y + 73, 206, 4, 0, 0x00000030);
        const auto at = [&](float along) { return Paint{p.api, p.x(x + along), p.y(y + 95), p.s * 1.1f, p.dim, p.font}; };
        g_onScreen = true;
        brake(at(-37), 0, 0, view.parkingBrake);
        beam(at(-4), 0, 0, false, view.lowBeam);
        beam(at(28), 0, 0, true, view.highBeam);
        engine(at(59), 0, 0, view.checkEngine);
        g_onScreen = false;
    }
    if (holed) fading.end(fading.on);
    if (!all && part != Part::Speed) return;

    // The ring, cut flat at the bottom
    const bool canCut = p.api->clip_begin && p.api->clip_end;
    const Gauge v{p, 0, 0};
    faded(p, alpha, [&](const Paint& q) {
    if (canCut) p.api->clip_begin(p.api->context, p.x(-kR - 4), p.y(-kR - 4), (2 * kR + 8) * p.s, (kR + 4 + kCut + 2) * p.s, 0);
    q.circle(0, 0, kR + 2.5f, 0, 0x0C0C0EFF);
    if (canCut) p.api->clip_end(p.api->context), p.api->clip_begin(p.api->context, p.x(-kR - 4), p.y(-kR - 4), (2 * kR + 8) * p.s, (kR + 4 + kCut) * p.s, 0);
    KeroBoxStyleV1 ring = {};
    ring.radius = kR, ring.fill = 0x6A645FFF, ring.fill_to = 0x4F4B48FF;
    q.box(-kR, -kR, 2 * kR, 2 * kR, ring);
    if (canCut) p.api->clip_end(p.api->context);
    // The silver face, and what the small dials have behind them
    q.circle(0, 0, 133.5f, 0, 0x0A0A0CFF), q.circle(0, 0, 118.5f, 0, 0x28272AFF);
    KeroBoxStyleV1 silver = {};
    silver.radius = 117.5f, silver.fill = 0xD9D3CCFF, silver.fill_to = 0xBDB5ADFF;
    q.box(-117.5f, -117.5f, 235, 235, silver);
    silver.fill = 0xFFFFFF00 | 1, silver.fill_to = 0xFFFFFF50, silver.horizontal = 1;  // some light at the right
    q.box(-117.5f, -117.5f, 235, 235, silver);
    q.circle(0, 71, 44.6f, 0, 0xFFFFFF90);
    if (nos) smallFace(q, 70, 0);
    if (health) smallFace(q, 0, -70);
    });
    p.band(0, 0, kR - 1.3f, kR, canCut ? kOpen - 180 : 0, canCut ? 180 - kOpen : 360, 0x8E8B88FF);
    if (canCut) p.line(-kR * std::sin(kOpen * kPi / 180), kCut - 0.6f, kR * std::sin(kOpen * kPi / 180), kCut - 0.6f, 1.3f, 0x8E8B88FF);

    // Only one unit is ever in the big numbers; the small amber ones are km/h, and only beside MPH
    const SpeedScale scale = speedScale(view.topMph, unit);
    const auto to = [&scale](float n) { return -128 + 246 * n / static_cast<float>(scale.end); };
    const int steps = scale.end / scale.step;
    for (int i = 0; i <= steps; i++) {
        const float deg = to(static_cast<float>(i * scale.step));
        turned(p, v.x(168, deg), v.y(168, deg), std::to_string(i * scale.step).c_str(), steps > 10 ? 22.0f : 26.0f, rgba(ink, 1), deg);
        const float next = to((static_cast<float>(i) + 0.5f) * static_cast<float>(scale.step));
        if (i < steps) p.circle(v.x(168, next), v.y(168, next), 4.8f, 0, rgba(ink, 1));
    }
    if (unit == Unit::Mph) {
        const int last = static_cast<int>(static_cast<float>(scale.end) * kMphToKph), step = last <= 280 ? 20 : last <= 560 ? 40 : 100;
        for (int k = step; k <= last; k += step) {
            const float deg = to(static_cast<float>(k) / kMphToKph), dot = to(static_cast<float>(k - step / 2) / kMphToKph);
            turned(p, v.x(145, deg), v.y(145, deg), std::to_string(k).c_str(), 13.5f, rgba(kAmber, 1), deg);
            p.circle(v.x(145, dot), v.y(145, dot), 1.7f, 0, rgba(kAmber, 1));
        }
        turned(p, v.x(146, 140), v.y(146, 140), "km/h", 12, rgba(kAmber, 1), -40);
    } else {
        for (int i = 0; i <= steps * 10; i++) v.mark(149, i % 5 ? 144.0f : 140.5f, to(static_cast<float>(i * scale.step) / 10), i % 5 ? 1.1f : 2.0f, rgba(ink, 0.9f));
    }
    turned(p, v.x(172, 139), v.y(172, 139), unit == Unit::Kph ? "KM/H" : "MPH", 16.5f, rgba(ink, 1), -41);
    arrow(p, -47, 151, -1, view.left), arrow(p, 47, 151, 1, view.right);

    // Knurled metal
    const Gauge metal{plain, 0, 0};
    metal.rim(121, 132, false);
    for (int i = 0; i < 120; i++) metal.mark(122.5f, 131, 3 * static_cast<float>(i), 2.4f, 0x0F0F14C8);
    metal.rim(118, 121.5f, true);
    const bool bare = alpha < 0.5f;  // little silver left behind the name: light letters instead of dark ones
    turned(bare ? p : plain, -68, 0, "VICE", 26, bare ? rgba(kWatchInk, 1) : 0x1B1A1CFF, 0, 12);

    // Inside: the gear on its little screen, below, where the needle never covers it, and small dials for the engine and nitrous
    const uint32_t bright = rgba(kWatchInk, 1);
    const uint32_t lcd = chosen(GearBack, kLcd), gearInk = readable(chosen(GearText, kScreenInk), lcd);
    p.circle(0, 70, 43.6f, 0, 0x08080AFF), p.circle(0, 70, 43.6f, 1.2f, 0x6A6D72FF);
    KeroBoxStyleV1 glass = {};
    glass.fill = rgba(mixRgb(lcd, 0x000000, 0.06f), 1), glass.fill_to = rgba(lcd, 1), glass.radius = 39.5f;
    p.box(-39.5f, 30.5f, 79, 79, glass);
    p.band(0, 70, 37, 39.5f, -90, 90, 0x00000030);  // the rim's shadow on it
    if (const std::string name = gearShown(view); name.size() > 2)
        for (size_t i = 0; i < 3; i++) segments(p, -27 + 19 * static_cast<float>(i), 48, 12, 26, 3.4f, name[i], gearInk);
    else if (name.size() > 1) segments(p, -23, 44, 16, 34, 4.4f, name[0], gearInk), segments(p, 2, 44, 16, 34, 4.4f, name[1], gearInk);
    else segments(p, -11, 42, 20, 38, 5.2f, name[0], gearInk);
    plain.text(0, 95, "GEAR", 9, rgba(gearInk, 1), kCentred);
    if (nos) {  // no nitrous, no dial
        smallDial(p, 70, 0, view.nos, true, true);
        p.text(94, 1, "NOS", 12, rgba(colors[NosBar], 1), kCentred), p.text(81, -29, "100", 10, bright, kCentred), p.text(67, 32, "0", 11, bright, kCentred);
    }
    if (health) {
        smallDial(p, 0, -70, view.health, view.healthKnown, true);
        engine(p, 23, -70, view.checkEngine);
        p.text(11, -99, "100", 10, bright, kCentred), p.text(-3, -38, "0", 11, bright, kCentred);
    }

    const float shown = std::fabs(view.mph) * inUnit(unit);
    redNeedle(p, 0, 0, 150, to(std::isfinite(shown) ? std::min(shown, static_cast<float>(scale.end)) : 0), 4.6f, 21);
}

// ---------- Muscle ----------
// Deep round gauges with a chrome ring and a walnut one, as in the big coupes of 1965 to 1971: a tachometer and a bigger
// speedometer. White block marks, thin orange needles with a tail, "MILES PER HOUR" written round the dial, and the nitrous
// and the fuel on meters in small windows, whose needles slide from left to right. The gear is on the tachometer, or on the
// speedometer when that one is off.
constexpr uint32_t kChalk = 0xF1EDE0, kOrange = 0xFF5B1C;

// Bent walnut: the grain goes round, darker and lighter in slow waves. dark at both edges, as it is rounded.
void walnut(const Paint& p, float cx, float cy, float r0, float r1) {
    constexpr int kRings = 5, kPieces = 45;
    p.band(cx, cy, r0, r1, 0, 360, 0x4A2A16FF);
    for (int k = 0; k < kRings; k++) {
        const float wide = (r1 - r0) / kRings, from = r0 + wide * static_cast<float>(k), out = std::fabs(static_cast<float>(k) - 1.8f) / 3;
        for (int i = 0; i < kPieces; i++) {
            const float a = static_cast<float>(i) * 360 / kPieces, t = a * kPi / 180;
            const float wave = std::sin(3 * t + 1.7f * static_cast<float>(k)) * 0.5f + std::sin(7 * t - 2.3f * static_cast<float>(k)) * 0.3f + 0.2f * std::sin(17 * t + static_cast<float>(k * k));
            const float light = std::clamp(0.52f + 0.22f * wave + 0.20f * std::cos(t) - 0.42f * out, 0.0f, 1.0f);
            p.band(cx, cy, from, from + wide + 0.3f, a - 0.3f, a + 360.0f / kPieces + 0.3f, rgba(mixRgb(0x24120A, 0xA5683A, light), 1));
        }
    }
}
// face: where the black begins. wood: how far out the walnut goes; the same as face: none.
void pod(const Paint& p, float cx, float cy, float r, float face, bool wood, float alpha) {
    faded(p, alpha, [&](const Paint& q) {
        KeroBoxStyleV1 shadow = {};
        shadow.radius = r, shadow.shadow = 0x000000A0, shadow.shadow_size = 10, shadow.shadow_y = 3;
        q.box(cx - r, cy - r, 2 * r, 2 * r, shadow);
        q.circle(cx, cy, r - 1, 0, 0x050506FF);
        if (wood) walnut(q, cx, cy, face + 3, r - 7);
        q.circle(cx, cy, face, 0, 0x0A0A0BFF);
        for (int i = 0; i < 6; i++) {  // satin black, a little lighter in the middle
            const uint32_t v = 0x0C + static_cast<uint32_t>(i) * 3;
            q.circle(cx, cy, (face - 3) * (1 - 0.15f * static_cast<float>(i)), 0, v << 24 | v << 16 | (v + 1) << 8 | 0xFF);
        }
    });
    const Gauge g{p, cx, cy};
    g.rim(r - 5.5f, r, false), g.rim(r - 7.5f, r - 5, true);
    if (wood) g.rim(face, face + 3.5f, true);
}
// Thin, with a tail as wide as a paddle, and a domed chrome cap.
void blade(const Paint& p, float cx, float cy, float length, float deg, float half, float hub) {
    const float a = deg * kPi / 180, s = std::sin(a), c = std::cos(a);
    const auto shape = [&](float dx, float dy, float from, float to, float wide, float narrow, uint32_t color) {
        const auto at = [&](float along, float out, float* xy) { xy[0] = cx + dx + along * s + out * c, xy[1] = cy + dy - along * c + out * s; };
        float xy[8];
        at(from, -wide, xy), at(to, -narrow, xy + 2), at(to, narrow, xy + 4), at(from, wide, xy + 6);
        p.poly(xy, 4, color);
    };
    const float tail = -hub * 2.1f;
    shape(2, 4, tail, length, half + 0.6f, half * 0.4f + 0.4f, 0x00000058);
    shape(0, 0, tail, 0, half * 2.1f, half * 1.1f, rgba(kOrange, 1));
    shape(0, 0, 0, length, half, half * 0.35f, rgba(kOrange, 1));
    shape(0, 0, 0, length - 3, half * 0.35f, half * 0.12f, 0xFFC09AC0);
    p.circle(cx, cy + 1.5f, hub + 1.5f, 0, 0x00000090);
    p.circle(cx, cy, hub, 0, 0x55575BFF);
    for (int i = 1; i < 6; i++) {
        const uint32_t v = 0x55 + static_cast<uint32_t>(i) * 0x20;
        p.circle(cx - 0.06f * hub * static_cast<float>(i), cy - 0.09f * hub * static_cast<float>(i), hub * (1 - 0.17f * static_cast<float>(i)), 0, v << 24 | v << 16 | std::min(255u, v + 3) << 8 | 0xFF);
    }
}
// A meter in a window: its needle stands up and slides from left to right.
void slidingMeter(const Paint& p, float x, float y, float wide, const char* name, const char* low, const char* high, float percent, bool known, uint32_t color, uint32_t ink, uint32_t red, bool lowRed) {
    constexpr float kHigh = 25;
    const float left = x - wide / 2, top = y - kHigh / 2, from = left + 9, run = wide - 18;
    KeroBoxStyleV1 frame = {};
    frame.fill = 0x101011FF, frame.fill_to = 0x7A7D82FF, frame.radius = 5, frame.border = 0x000000FF, frame.border_width = 0.7f;
    p.box(left - 3, top - 3, wide + 6, kHigh + 6, frame);
    KeroBoxStyleV1 back = {};
    back.fill = 0x09090AFF, back.fill_to = 0x1D1D20FF, back.radius = 3;
    p.box(left, top, wide, kHigh, back);
    for (int i = 0; i <= 8; i++) {
        const float at = from + run * static_cast<float>(i) / 8;
        p.line(at, top + 2, at, top + (i % 4 ? 6.5f : 10), i % 4 ? 1.0f : 2.2f, rgba(lowRed && i < 2 ? red : ink, 1));
    }
    p.text(from, y + 6, low, 11, rgba(lowRed ? red : ink, 1), kCentred), p.text(from + run - (high[1] ? 4 : 0), y + 6, high, 11, rgba(ink, 1), kCentred);
    if (known) {
        const float at = from + run * (inRange(percent, 0, 100) ? percent : 0) / 100;
        p.line(at + 1.4f, top + 2.5f, at + 1.4f, top + kHigh - 1, 2.6f, 0x00000070);
        p.line(at, top + 1.5f, at, top + kHigh - 1.5f, 2.6f, rgba(kOrange, 1));
        p.line(at - 0.4f, top + 1.5f, at - 0.4f, top + kHigh - 1.5f, 0.8f, 0xFFC09AC0);
    }
    p.box(left, top, wide, 5, 2.5f, 0x00000040);
    p.text(x, y + kHigh / 2 + 10, name, 11, rgba(color, known ? 1 : 0.4f), kCentred);
}

// The gear on a strip that slides past a red mark, with the ones next to it, as on a console shifter.
void shifter(const Paint& p, const DialView& view, uint32_t ink, uint32_t back) {
    constexpr float kWide = 78, kHigh = 25, kApart = 26;
    KeroBoxStyleV1 frame = {};
    frame.fill = 0x101011FF, frame.fill_to = 0x7A7D82FF, frame.radius = 5, frame.border = 0x000000FF, frame.border_width = 0.7f;
    p.box(-kWide / 2 - 3, -kHigh / 2 - 3, kWide + 6, kHigh + 6, frame);
    p.box(-kWide / 2, -kHigh / 2, kWide, kHigh, 3, rgba(back, 1));
    p.box(-13, -kHigh / 2, 26, kHigh, 0, rgba(mixRgb(back, 0xFFFFFF, 0.13f), 1));
    constexpr const char* electric[] = {"R", "N", "D"};
    const int in = view.battery ? std::clamp(view.gear, -1, 1) : view.gear;
    const int now = view.lever == 'P' ? -2 : view.lever == 'R' ? -1 : view.lever == 'N' ? 0 : view.lever ? std::max(in, 1) : in;  // with a lever P comes before R
    for (int i = -1; i <= 1; i++) {
        const int gear = now + i;
        if (gear < (view.lever ? -2 : -1) || gear > (view.battery ? 1 : 10)) continue;
        const std::string name = view.lever ? gearText(gear, gear < -1 ? 'P' : gear < 0 ? 'R' : gear == 0 ? 'N' : 'D', view.battery) : view.battery ? electric[gear + 1] : gearName(gear);
        p.text(kApart * static_cast<float>(i), 0, name.c_str(), (i ? 14.0f : 23.0f) * (name.size() > 2 ? 0.6f : name.size() > 1 && view.lever ? 0.8f : 1), rgba(ink, i ? 0.42f : 1), kCentred);
    }
    const float up[] = {-4, -kHigh / 2, 4, -kHigh / 2, 0, -kHigh / 2 + 4}, down[] = {-4, kHigh / 2, 0, kHigh / 2 - 4, 4, kHigh / 2};
    p.poly(up, 3, rgba(kOrange, 1)), p.poly(down, 3, rgba(kOrange, 1));
}

void muscle(const Paint& p, const Colors& colors, const DialView& view, Unit unit, Part part, int hidden, float alpha) {
    const auto chosen = [&colors](ColorId id, uint32_t usual) { return colors[id] == kDefaultColors[id] ? usual : colors[id]; };
    const uint32_t ink = chosen(SpeedText, kChalk), red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? 0xE8301F : redMark(colors[ArcHigh]);
    static constexpr float kFrom = -126, kSweep = 252;
    const auto gear = [&](float x, float y, float size) {
        shifter(Paint{p.api, p.x(x), p.y(y), p.s * size, p.dim, p.font, p.outline}, view, chosen(GearText, kChalk), mixRgb(colors[GearBack], 0x000000, 0.55f));
    };

    if ((part == Part::Both || part == Part::Revs) && !(hidden & Tach)) {
        const Gauge t{p, 122, 188};
        pod(p, t.cx, t.cy, 118, 98, true, alpha);
        const auto turn = [](float rev) { return kFrom + kSweep * rev / g_axis.top; };
        if (view.battery) {
            zones(t, [](float u) { return kFrom + kSweep * u; }, 92, 81, 66, 13, ink, red);
            p.text(t.cx, t.cy - 42, "READY", 11, rgba(kEco, view.ready ? 1 : 0.15f), kCentred), regenLight(p, t.cx, t.cy - 25, 9.5f, view.regen);
        } else {
            if (g_axis.red < g_axis.top - 0.001f) p.band(t.cx, t.cy, 84, 93, turn(g_axis.red), turn(g_axis.top), rgba(red, 1));
            const int numbers = lastNumber(), parts = g_axis.top > 13 ? 2 : 4;
            for (int i = 0; i <= numbers * parts; i++) t.mark(93, i % parts ? 86.0f : 79.0f, turn(static_cast<float>(i) / static_cast<float>(parts)), i % parts ? 1.1f : 4.2f, rgba(ink, 1));
            // In hundreds, as they were written then
            for (int i = 0; i <= numbers; i++)
                if (g_axis.top <= 9.5f || i % 2 == 0) t.number(64, turn(static_cast<float>(i)), i * 10, g_axis.top > 13 ? 16.0f : 20.0f, rgba(isRed(static_cast<float>(i)) ? red : ink, 1));
            p.text(t.cx, t.cy - 37, "RPM", 14, rgba(ink, 1), kCentred), p.text(t.cx, t.cy - 24, "x100", 10, rgba(ink, 0.75f), kCentred);
        }
        if (view.nosKnown && !(hidden & NosGauge)) slidingMeter(p, t.cx, t.cy + 61, 78, "NOS", "E", "F", view.nos, true, colors[NosBar], ink, red, true);
        blade(p, t.cx, t.cy, 84, view.battery ? kFrom + kSweep * along(view.power) : turn(std::clamp(view.needle, 0.0f, g_axis.top)), 2.5f, 11);
        gear(t.cx, t.cy + 28.5f, 0.76f);  // over the needle's tail, or it couldn't be read
        faded(p, alpha, [&](const Paint& q) { Gauge{q, t.cx, t.cy}.glass(107); });
    }

    if (part != Part::Both && part != Part::Speed) return;

    const Gauge v{p, 394, 156};
    pod(p, v.cx, v.cy, 150, 126, true, alpha);
    const SpeedScale scale = speedScale(view.topMph, unit);
    const auto to = [&scale](float n) { return kFrom + kSweep * n / static_cast<float>(scale.end); };
    const int steps = scale.end / scale.step, minor = scale.step == 10 ? 2 : 4;
    for (int i = 0; i <= steps * minor; i++) {
        const bool big = i % minor == 0, half = !big && i % minor == minor / 2;
        v.mark(121, big ? 103.0f : half ? 109.0f : 113.0f, to(static_cast<float>(i * scale.step) / static_cast<float>(minor)), big ? 5.2f : half ? 2.4f : 1.2f, rgba(ink, 1));
    }
    for (int i = 0; i <= steps; i++) v.number(86, to(static_cast<float>(i * scale.step)), i * scale.step, steps > 10 ? 20.0f : 24.0f, rgba(ink, 1));
    curved(p, v.cx, v.cy, 58, 0, unit == Unit::Kph ? "KM PER HOUR" : "MILES PER HOUR", 10.5f, rgba(ink, 0.85f));
    const auto lampAt = [&](float x, float y) { return Paint{p.api, p.x(v.cx + x), p.y(v.cy + y), p.s * 0.82f, p.dim, p.font, p.outline}; };
    arrow(lampAt(-46, -14), 0, 0, -1, view.left), arrow(lampAt(46, -14), 0, 0, 1, view.right);
    beam(lampAt(-22, -34), 0, 0, false, view.lowBeam), beam(lampAt(26, -34), 0, 0, true, view.highBeam);
    engine(lampAt(-46, 12), 0, 0, view.checkEngine), brake(lampAt(46, 12), 0, 0, view.parkingBrake);
    const Paint counter{p.api, p.x(v.cx), p.y(v.cy + 47), p.s * 0.76f, p.dim, p.font, p.outline};
    odometer(counter, 0, 0, view.metres, unit, chosen(OdoText, kChalk));
    if (!(hidden & FuelGauge)) slidingMeter(p, v.cx, v.cy + 86, 96, view.battery ? "BATTERY" : "FUEL", "E", "F", view.fuel, view.fuelKnown, fuelColor(view.battery, colors[FuelBar]), ink, red, true);
    const float shown = std::fabs(view.mph) * inUnit(unit);
    blade(p, v.cx, v.cy, 111, to(std::isfinite(shown) ? std::min(shown, static_cast<float>(scale.end)) : 0), 3, 14);
    if (hidden & Tach) gear(v.cx, v.cy + 25.5f, 0.66f);
    faded(p, alpha, [&](const Paint& q) { Gauge{q, v.cx, v.cy}.glass(136); });
}

// Where the dial is, over it, while it's dragged.
void caption(const KeroseneApiV1* api, const Place& place, float windowWidth, const char* label) {
    if (!label) return;
    Paint flat{api};
    const float w = 120, h = 26, x = static_cast<float>(place.x), y = static_cast<float>(place.y);
    const float lx = std::clamp(x + place.w / 2 - w / 2, 4.0f, std::max(4.0f, windowWidth - w - 4)), ly = y > 40 ? y - 36 : y + 12;
    flat.box(lx, ly, w, h, 8, 0x0C0E13E0, 0x35F2FF80);
    flat.text(lx + w / 2, ly + h / 2, label, 12, 0xEEF1F6FF, KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE);
}

}  // namespace

void reset() { g_built = false; }

void draw(const KeroseneApiV1* api, Style style, int hidden, const Colors& colors, int opacity, const Place& place, float windowWidth, const DialView& view, Unit unit, const char* label, Part part) {
    g_axis = view.axis;
    const float alpha = static_cast<float>(std::clamp(opacity, 0, 100)) / 100, outline = 1 - alpha;
    if (style == Style::Classic) {
        constexpr float kFit = 0.95f;  // drawn 549 x 346, in a box of 522 x 330
        if (view.kind == Kind::Plane) {
            const Box box = boxOf(style, Part::Both, Kind::Plane);
            cockpit({api, static_cast<float>(place.x) + box.w / 2 * place.scale, static_cast<float>(place.y) + box.h / 2 * place.scale, place.scale * 0.74f, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, hidden, alpha,
                    colors[SpeedText] == kDefaultColors[SpeedText] ? kInk : colors[SpeedText]);
            return caption(api, place, windowWidth, label);
        }
        const Box box = partBox(style, hidden, part, view.kind);
        gauges({api, static_cast<float>(place.x) - box.x * place.scale, static_cast<float>(place.y) + (3 - box.y) * place.scale, place.scale * kFit, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, unit, part, hidden, alpha);
        return caption(api, place, windowWidth, label);
    }
    if (style == Style::Muscle) {
        const Box box = partBox(style, hidden, part);
        muscle({api, static_cast<float>(place.x) - box.x * place.scale, static_cast<float>(place.y) - box.y * place.scale, place.scale, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, unit, part, hidden, alpha);
        return caption(api, place, windowWidth, label);
    }
    if (style == Style::Watch) {
        const Box box = partBox(style, hidden, part);
        watch({api, static_cast<float>(place.x) + (295 - box.x) * place.scale, static_cast<float>(place.y) + (158 - box.y) * place.scale, place.scale * 0.8f, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, unit, part, hidden, alpha);
        return caption(api, place, windowWidth, label);
    }
    if (style == Style::Rental || style == Style::RentalWide) {
        const Box box = boxOf(style, Part::Both);
        rental({api, static_cast<float>(place.x) + box.w / 2 * place.scale, static_cast<float>(place.y) + box.h / 2 * place.scale, place.scale, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, unit, style == Style::RentalWide, alpha);
        return caption(api, place, windowWidth, label);
    }
    if (style == Style::Fruit) {
        const Box box = boxOf(style, Part::Both);
        ifruit({api, static_cast<float>(place.x) + (box.w / 2 - 5) * place.scale, static_cast<float>(place.y) + box.h / 2 * place.scale, place.scale * 0.72f, 1, KEROSENE_FONT_SEMICONDENSED, outline}, colors, view, unit, alpha);  // the crown sticks out on the right
        return caption(api, place, windowWidth, label);
    }
    if (style >= Style::Superbike) {
        const Box box = boxOf(style, Part::Both);
        const Paint p{api, static_cast<float>(place.x) + box.w / 2 * place.scale, static_cast<float>(place.y) + (box.h / 2 + (style == Style::Streetbike ? 3.0f : 0)) * place.scale, place.scale * 0.72f, 1, KEROSENE_FONT_SEMICONDENSED, outline};  // drawn 563 wide
        (style == Style::Superbike ? superbike : style == Style::Streetbike ? streetbike : trackbike)(p, colors, view, unit, hidden, alpha);
        return caption(api, place, windowWidth, label);
    }
    if (style >= Style::Yacht) {
        const Box box = boxOf(style, Part::Both);
        const float fit = style == Style::Yacht ? 0.8f : style == Style::Pilot ? 0.68f : 0.72f;  // they are drawn 624, 592 and 560 wide
        const Paint p{api, static_cast<float>(place.x) + box.w / 2 * place.scale, static_cast<float>(place.y) + box.h / 2 * place.scale, place.scale * fit, 1, KEROSENE_FONT_SEMICONDENSED, outline};
        (style == Style::Yacht ? yacht : style == Style::Pilot ? pilot : heli)(p, colors, view, hidden, alpha);
        return caption(api, place, windowWidth, label);
    }
    build(colors);
    const Paint p{api, static_cast<float>(place.x), static_cast<float>(place.y), place.scale};
    const float end = g_axis.top, rev = std::clamp(view.needle, 0.0f, end), needle = at(rev), edge = kEdge / kRing * 180 / kPi;
    const uint32_t red = redMark(colors[ArcHigh]);

    // The background is this disc and nothing else: at 0% it's gone.
    if (opacity > 0) p.circle(kC, kC, kDisc, 0, rgba(mixRgb(colors[Housing], 0x000000, 0.4f), static_cast<float>(std::min(opacity, 100)) / 100));
    const Gauge ring{p, kC, kC};  // a thin one of metal, as on the other style
    ring.rim(kDisc + 1, kDisc + 3.5f, false), ring.rim(kDisc - 0.5f, kDisc + 1.3f, true);

    if (view.kind == Kind::Plane || view.kind == Kind::Heli) {
        const Paint own{api, p.x(kC), p.y(kC), p.s * 0.583f, 1, KEROSENE_FONT_DEFAULT, 1};
        view.kind == Kind::Plane ? digitalPlane(own, p, colors, view, hidden, alpha) : digitalHeli(own, p, colors, view, hidden);
        return caption(api, place, windowWidth, label);
    }
    const bool boat = view.kind == Kind::Boat;

    if (hidden & Tach) {  // the ring alone
    } else if (view.battery) {
        const auto to = [end](float u) { return at(end * u); };
        struct Zone { float from, to; uint32_t color; const char* name; };
        const Zone zone[] = {{0, kReady, kEco, "CHG"}, {kReady, kEcoEnd, colors[ArcLow], "ECO"}, {kEcoEnd, 1, colors[ArcMid], "POWER"}};
        const float here = along(view.power);
        for (const Zone& z : zone) {
            const float from = to(z.from) + (z.from > 0 ? kGap * 1.6f : 0), until = to(z.to) - (z.to < 1 ? kGap * 1.6f : 0);
            const bool first = z.from <= 0, last = z.to >= 1;
            p.band(kC, kC, 127 - kEdge, 137 + kEdge, first ? from : from - edge, last ? until : until + edge, dark(0.45f));
            if (first) cap(p, from, -1, dark(0.45f), 5 + kEdge), cap(p, from, -1, rgba(z.color, 0.30f));
            if (last) cap(p, until, 1, dark(0.45f), 5 + kEdge), cap(p, until, 1, rgba(colors[ArcHigh], 0.30f));
            constexpr int kSteps = 12;
            for (int i = 0; i < kSteps; i++) {  // POWER goes on to the last colour of the revs
                const float a = from + (until - from) * static_cast<float>(i) / kSteps, b = from + (until - from) * static_cast<float>(i + 1) / kSteps;
                const uint32_t color = last ? mixRgb(z.color, colors[ArcHigh], static_cast<float>(i) / (kSteps - 1)) : z.color;
                p.band(kC, kC, 127, 137, a, b, rgba(color, 0.30f));
                const float litFrom = std::max(a, to(std::min(here, kReady))), litTo = std::min(b, to(std::max(here, kReady)));
                if (litTo - litFrom > 0.05f) p.band(kC, kC, 127, 137, litFrom, litTo + (litTo == b && i + 1 < kSteps ? 0.3f : 0), rgba(color, 1));
            }
            curved(p, kC, kC, 105, to((z.from + z.to) / 2) + (last ? 9 : z.from > 0 ? 5 : 0), z.name, 13, rgba(mixRgb(z.color, 0xFFFFFF, 0.25f), 1), true);
        }
        if (here <= 0.005f) cap(p, to(0), -1, rgba(kEco, 1));
        if (here >= 0.995f) cap(p, to(1), 1, rgba(colors[ArcHigh], 1));
        tickEdge(p, 113, 142, to(here), 2.6f, 0.6f), tick(p, 113, 142, to(here), 2.6f, 0xFFFFFFFF);
    } else {
    // Rev arc: the track, then the lit pieces. The red zone is always lit.
    const int numbers = lastNumber();
    for (int i = 0; i <= numbers; i++) tickEdge(p, 116, 138, at(static_cast<float>(i)), 2.6f, 0.45f);
    for (int i = 0; static_cast<float>(i) < end - 0.001f; i++) {
        const float from = at(static_cast<float>(i)) + (i > 0 ? kGap : 0), next = static_cast<float>(i + 1);
        const float to = next < end - 0.001f ? at(next) - kGap : at(end);
        if (to - from < 0.05f) continue;
        p.band(kC, kC, 127 - kEdge, 137 + kEdge, i > 0 ? from - edge : from, next < end - 0.001f ? to + edge : to, dark(0.45f));
        p.band(kC, kC, 127, 137, from, to, white(0.18f));
    }
    cap(p, at(0), -1, dark(0.45f), 5 + kEdge);
    cap(p, at(end), 1, dark(0.45f), 5 + kEdge);
    cap(p, at(0), -1, white(0.18f));
    cap(p, at(end), 1, white(0.18f));
    for (const Piece& s : g_pieces)
        if (s.red || needle - s.from > 0.05f) p.band(kC, kC, 127, 137, s.from, s.red ? s.to : std::min(s.to, needle), rgba(s.color, 1));
    if (g_axis.red < end - 0.001f || rev >= end - 0.02f) cap(p, at(end), 1, rgba(colorAt(g_stops, end), 1));
    if (rev > 0.02f) cap(p, at(0), -1, rgba(colorAt(g_stops, 0), 1));

    // Ticks, needle, numbers
    for (int i = 0; i <= numbers; i++) {
        const float v = static_cast<float>(i);
        tick(p, 116, 138, at(v), 2.6f, isRed(v) ? rgba(red, 1) : v <= rev + 0.02f ? rgba(colorAt(g_stops, v), 1) : 0x8A8F99FF);
    }
    tickEdge(p, 113, 142, needle, 2.6f, 0.6f);
    tick(p, 113, 142, needle, 2.6f, 0xFFFFFFFF);
    for (int i = 0; i <= numbers; i++) {
        // From 0 to 13 on there is room for the even ones only, and for the first red one and the last. Sliding there, the others fade.
        const float v = static_cast<float>(i), deg = at(v);
        const bool always = i % 2 == 0 || (isRed(v) && !isRed(v - 1)) || v == g_axis.top;
        const float seen = always ? 1 : std::clamp(13 - g_axis.top, 0.0f, 1.0f);
        if (seen < 0.02f) continue;
        p.edged(px(103, deg), py(103, deg), std::to_string(i).c_str(), 14, rgba(isRed(v) ? red : 0xE6EAF0, seen), KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE, 0.3f);
    }
    p.edged(302, 193, "x1000", 10, 0xD3D8E0FF, KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_BASELINE);
    }

    // Lamps
    if (!boat) {
    beam(p, 121, 103, false, view.lowBeam);
    engine(p, 153, 103, view.checkEngine);
    brake(p, 187, 103, view.parkingBrake);
    beam(p, 220, 103, true, view.highBeam);
    arrow(p, 125, 200, -1, view.left);
    arrow(p, 215, 200, 1, view.right);
    }

    // Speed
    p.edged(170, 181, std::to_string(speedNumber(view.mph, unit)).c_str(), 66, rgba(colors[SpeedText], 1), KEROSENE_TEXT_CENTER | KEROSENE_TEXT_BASELINE, 1.2f);
    p.edged(170, 205, unit == Unit::Kph ? "KPH" : unit == Unit::Knots ? "KNOTS" : "MPH", 14, 0xC9CFD9FF, KEROSENE_TEXT_CENTER | KEROSENE_TEXT_BASELINE);

    if (view.battery) regenLight(p, 170, 224, 10, view.regen);

    // Fuel, nitrous (only when it's fitted), distance
    if (!(hidden & FuelGauge)) gauge(p, view.battery ? "BATT" : "FUEL", 248, view.fuel, view.fuelKnown, view.fuelGuess, fuelColor(view.battery, colors[FuelBar]));
    if (boat) gauge(p, "HULL", 270, view.hull, view.hullKnown, false, hullColor(hundred(view.hull)));
    else if (view.nosKnown && !(hidden & NosGauge)) gauge(p, "NOS", 270, view.nos, true, view.nosGuess, colors[NosBar]);
    trip(p, 170, 301, view.metres, unit, colors);

    if (boat) {  // the compass, where a car has its gear
        p.box(226 - kEdge, 211 - kEdge, 54 + 2 * kEdge, 54 + 2 * kEdge, 12 + kEdge, dark(0.45f));
        p.box(226, 211, 54, 54, 12, rgba(kDefaultColors[GearBack], opacity > 0 ? 0.95f : 0.6f), white(0.40f), 1.5f);
        p.edged(253, 232, view.poseKnown ? cardinal(sane(view.heading)) : "--", 25, rgba(kCompassPink, 1), KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE, 0.7f);
        p.edged(253, 253, heading3(view).c_str(), 12, 0xC9CFD9FF, KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE);
    }
    // Gear: only on the road
    if (onRoad(view.kind)) {
        const uint32_t gear = gearColor(Style::Neon, colors[GearText]);
        p.box(226 - kEdge, 211 - kEdge, 54 + 2 * kEdge, 54 + 2 * kEdge, 12 + kEdge, dark(0.45f));
        p.box(226, 211, 54, 54, 12, rgba(colors[GearBack], opacity > 0 ? 0.95f : 0.6f), white(0.40f), 1.5f);
        p.edged(253, 238, gearShown(view).c_str(), gearSize(view, 36), rgba(gear, 1), KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE, 0.7f);
    }

    caption(api, place, windowWidth, label);
}

}  // namespace sp::dial
