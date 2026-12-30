// The styles that boats, planes and helicopters have of their own: The Yacht Vice, The Pilot Vice and The Heli Vice;
// and those of the rental scooters, the motorcycles, and bicycles with canoes and kayaks. From designs/draw-designs-2.py, in its coordinates: (0, 0) is the middle of each.
#include "craft.h"

#include <iterator>

namespace sp::dial {
namespace {

constexpr float kPi = 3.14159265f;
constexpr uint32_t kMid = KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE, kLeft = KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE, kRight = KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE;
constexpr uint32_t kWhite = 0xF1F1EC, kAmber = 0xE5A43A, kGreen = 0x3FE070, kRed = 0xFF4D4D, kCyan = 0x19E6FF, kPink = 0xFF5EC4, kNight = 0x0A0D16;
constexpr float kLow = 15;  // percent of fuel

struct Point {
    float x, y;
};
Point polar(float cx, float cy, float r, float deg) { return {cx + r * std::sin(deg * kPi / 180), cy - r * std::cos(deg * kPi / 180)}; }
void line(const Paint& p, Point a, Point b, float width, uint32_t color) {
    if (p.outline > 0) p.line(a.x, a.y, b.x, b.y, width + 2 * kEdge, dark(0.6f * p.outline * static_cast<float>(color & 0xFF) / 255));
    p.line(a.x, a.y, b.x, b.y, width, color);
}
void words(const Paint& p, Point at, const char* text, float size, uint32_t color, uint32_t flags = kMid, float degrees = 0) {
    textTurn = {degrees, 0};
    p.text(at.x, at.y, text, size, color, flags);
    textTurn = {};
}
void words(const Paint& p, Point at, const std::string& text, float size, uint32_t color, uint32_t flags = kMid, float degrees = 0) { words(p, at, text.c_str(), size, color, flags, degrees); }
void shaded(const Paint& p, float x, float y, float w, float h, float radius, uint32_t top, uint32_t bottom) {
    KeroBoxStyleV1 style = {};
    style.fill = top, style.fill_to = bottom, style.radius = radius;
    p.box(x, y, w, h, style);
}
// Only inside that box. Where nothing can cut, all of it is drawn: whole TRUE says so, for what would stick out.
template <typename Draw>
void inside(const Paint& p, float x, float y, float w, float h, Draw draw) {
    const bool cuts = p.api->clip_begin && p.api->clip_end;
    if (cuts) p.api->clip_begin(p.api->context, p.x(x), p.y(y), w * p.s, h * p.s, 0);
    draw(!cuts);
    if (cuts) p.api->clip_end(p.api->context);
}
float percent(float v) { return inRange(v, 0, 100) ? v : v > 100 ? 100.0f : 0.0f; }
std::string rounded(float v) { return std::to_string(std::lround(std::isfinite(v) ? v : 0)); }
std::string degreesText(float heading) {
    char out[16];
    snprintf(out, sizeof out, "%03ld\xC2\xB0", std::lround(std::isfinite(heading) ? heading : 0) % 360);
    return out;
}
// Along a scale that goes round: the short way from a to b
float turnTo(float a, float b) {
    const float d = std::fmod(b - a + 540, 360.0f);
    return (d < 0 ? d + 360 : d) - 180;
}

// ---------- The Yacht Vice ----------
constexpr uint32_t kNavy = 0x16294A, kGold = 0xC79A45;

void face(const Paint& p, float x, float y, float r) {
    p.circle(x + 3, y + 6, r + 2, 0, 0x1A0A02FF);
    shaded(p, x - r, y - r, 2 * r, 2 * r, r, 0xF3D991FF, 0x7E5A1EFF);
    p.circle(x, y, r - 8.5f, 0, 0x3B2C12FF);
    p.circle(x, y, r - 11, 0, 0xE2D6B8FF);
    for (int i = 0; i < 6; i++) p.circle(x, y, (r - 11) * (0.96f - 0.13f * static_cast<float>(i)), 0, 0xFDF6E338);
}
void hand(const Paint& p, float x, float y, float length, float deg, float width) {
    const auto shape = [&](float dx, float dy, uint32_t color) {
        const Point a = polar(x + dx, y + dy, -length * 0.2f, deg), b = polar(x + dx, y + dy, length, deg);
        const float xy[] = {a.x, a.y, b.x, b.y};
        p.lines(xy, 2, width, color);
    };
    shape(2, 3, 0x00000030), shape(0, 0, 0xC3272BFF);
    const float hub = width * 1.9f;
    shaded(p, x - hub, y - hub, 2 * hub, 2 * hub, hub, 0xF0D48CFF, 0x8A6424FF);
}
void marks(const Paint& p, float x, float y, float r, float from, float to, int big, int small, float length, uint32_t ink, uint32_t red, float redFrom, float width) {
    for (int i = 0; i <= big * small; i++) {
        const float u = static_cast<float>(i) / static_cast<float>(small), deg = from + (to - from) * static_cast<float>(i) / static_cast<float>(big * small);
        const bool main = i % small == 0;
        const Point a = polar(x, y, r, deg), b = polar(x, y, r - (main ? length : length * 0.55f), deg);
        p.line(a.x, a.y, b.x, b.y, main ? width : width * 0.47f, rgba(u >= redFrom - 0.001f ? red : ink, 1));
    }
}
}  // namespace

void yacht(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha) {
    const auto chosen = [&colors](ColorId id, uint32_t usual) { return colors[id] == kDefaultColors[id] ? usual : colors[id]; };
    const uint32_t ink = chosen(SpeedText, kNavy), red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? 0xC3272B : redMark(colors[ArcHigh]);
    constexpr float kW = 608, kH = 330, kRound = 58;
    faded(p, alpha, [&](const Paint& q) {
        shaded(q, -kW / 2 - 8, -kH / 2 - 8, kW + 16, kH + 16, kRound + 8, 0xF6F6FAFF, 0x74757BFF);
        q.box(-kW / 2 - 1.5f, -kH / 2 - 1.5f, kW + 3, kH + 3, kRound + 1.5f, 0x2A1408FF);
        shaded(q, -kW / 2, -kH / 2, kW, kH, kRound, 0x96542BFF, 0x54290FFF);
        // How far in from the side the wood begins at that height: its corners are round
        const auto in = [=](float y) { const float over = std::fabs(y) - (kH / 2 - kRound); return over <= 0 ? 2.0f : kRound - std::sqrt(std::max(0.0f, kRound * kRound - over * over)) + 2; };
        for (int i = 0; i < 30; i++) {  // the grain
            constexpr int n = 13;
            float xy[2 * n];
            const float y = -kH / 2 + 7 + 11 * static_cast<float>(i), wave = 3 * std::sin(1.7f * static_cast<float>(i)), side = kW / 2 - std::max(in(y - 4), in(y + 4));
            for (int k = 0; k < n; k++) {
                const float u = static_cast<float>(k) / (n - 1);
                xy[2 * k] = -side + 2 * side * u, xy[2 * k + 1] = y + wave * std::sin(2 * kPi * u);
            }
            q.lines(xy, n, 1 + static_cast<float>(i % 2), 0x3A160600u | static_cast<uint32_t>(40 + 36 * (i % 3)));
        }
        for (const float y : {-55.0f, 55.0f}) q.line(-kW / 2 + 1, y, kW / 2 - 1, y, 2.5f, 0xE8D2A2FF);
        shaded(q, -kW / 2, -kH / 2, kW, kH / 2, kRound, 0xFFFFFF26, 0xFFFFFF00);
        for (const float x : {-258.0f, 258.0f})
            for (const float y : {-130.0f, 130.0f}) shaded(q, x - 7, y - 7, 14, 14, 7, 0xF0F0F4FF, 0x707178FF), q.line(x - 4, y - 4, x + 4, y + 4, 1.6f, 0x444444FF);
        face(q, 0, 0, 150);
        if (!(hidden & Tach)) face(q, -215, -10, 76);
        if (!(hidden & FuelGauge)) face(q, 215, -10, 76);
    });

    const SpeedScale scale = speedScale(view.topMph, Unit::Knots);
    const int steps = scale.end / scale.step;
    const auto to = [&scale](float v) { return -135 + 270 * v / static_cast<float>(scale.end); };
    marks(p, 0, 0, 128, -135, 135, steps, 5, 14, ink, red, 1e9f, 3.4f);
    for (int i = 0; i <= steps; i++) words(p, polar(0, 0, 94, to(static_cast<float>(i * scale.step))), std::to_string(i * scale.step), scale.end > 99 ? 21.0f : 24.0f, rgba(ink, 1));
    Paint serif = p;
    serif.font = KEROSENE_FONT_SERIF;
    words(serif, {0, -52}, "VICE", 24, rgba(ink, 1)), words(p, {0, -33}, "MARINE", 10, rgba(kGold, 1)), words(p, {0, 38}, "KNOTS", 15, rgba(ink, 1));
    p.box(-50, 54, 100, 26, 4, 0xFBF7EAFF, rgba(kGold, 1), 2);
    words(p, {0, 67.5f}, hoursText(view.metres), 18, rgba(readable(chosen(OdoText, ink), 0xFBF7EA), 1));
    words(p, {0, 91}, "ENGINE HOURS", 9.5f, rgba(ink, 1));
    const float knots = std::fabs(view.mph) * inUnit(Unit::Knots);
    hand(p, 0, 0, 112, to(std::isfinite(knots) ? std::min(knots, static_cast<float>(scale.end)) : 0), 6);

    if (!(hidden & Tach)) {
        const float top = view.axis.top;
        const int whole = static_cast<int>(std::floor(top + 0.001f)), every = top > 9.5f ? 2 : 1;
        const auto turn = [top](float rev) { return -130 + 260 * rev / top; };
        for (int i = 0; i <= 2 * whole; i++) {
            const float rev = static_cast<float>(i) / 2;
            const Point a = polar(-215, -10, 60, turn(rev)), b = polar(-215, -10, i % 2 ? 55.0f : 51.0f, turn(rev));
            p.line(a.x, a.y, b.x, b.y, i % 2 ? 1.5f : 3, rgba(rev >= view.axis.red - 0.001f ? red : ink, 1));
        }
        for (int i = 0; i <= whole; i += every) words(p, polar(-215, -10, 39.5f, turn(static_cast<float>(i))), std::to_string(i), top > 9.5f ? 12.0f : 14.0f, rgba(static_cast<float>(i) >= view.axis.red - 0.001f ? red : ink, 1));
        words(p, {-215, 32}, "RPM x1000", 11, rgba(ink, 1));
        hand(p, -215, -10, 46, turn(std::clamp(view.needle, 0.0f, top)), 4);
    }
    if (!(hidden & FuelGauge)) {
        marks(p, 215, -10, 60, -130, 130, 4, 2, 9, ink, red, 1e9f, 3);
        words(p, polar(215, -10, 38, -130), "E", 14, rgba(red, 1)), words(p, polar(215, -10, 39, 0), "\xC2\xBD", 14, rgba(ink, 1)), words(p, polar(215, -10, 38, 130), "F", 14, rgba(ink, 1));
        words(p, {215, 32}, "FUEL", 11, rgba(ink, 1));
        if (view.fuelKnown) hand(p, 215, -10, 46, -130 + 2.6f * percent(view.fuel), 4);
    }
    const auto plate = [&](float x, const std::string& text, uint32_t color) {
        p.box(x - 56, 82, 112, 36, 8, 0x0B1526FF, rgba(kGold, 1), 2);
        words(p, {x, 100}, text, 19, rgba(color, 1));
    };
    plate(-214, view.poseKnown ? std::string(cardinal(view.heading)) + "  " + degreesText(view.heading) : "--", 0xF3EAD2);
    plate(214, view.hullKnown ? "HULL " + rounded(percent(view.hull)) + "%" : "HULL --", !view.hullKnown ? 0xF3EAD2 : view.hull > 60 ? 0x7FE3A0 : view.hull > 30 ? kAmber : kRed);
}

// ---------- The Pilot Vice ----------
namespace {
// The part of the screen (four corners) on one side of a line: more than `over` from (0, cy), measured along (ux, uy).
void half(const Paint& p, float cy, float ux, float uy, float over, uint32_t color) {
    constexpr Point corner[] = {{-280, -205}, {280, -205}, {280, 205}, {-280, 205}};
    const auto far = [&](Point a) { return a.x * ux + (a.y - cy) * uy - over; };
    float xy[16];
    uint32_t n = 0;
    const auto put = [&](Point a) { xy[2 * n] = a.x, xy[2 * n + 1] = a.y, n++; };
    for (int i = 0; i < 4; i++) {
        const Point a = corner[i], b = corner[(i + 1) % 4];
        const float da = far(a), db = far(b);
        if (da >= 0) put(a);
        if ((da >= 0) != (db >= 0)) put({a.x + (b.x - a.x) * da / (da - db), a.y + (b.y - a.y) * da / (da - db)});
    }
    if (n >= 3) p.poly(xy, n, color);
}
// A tape that runs past a window with the number in it.
void tape(const Paint& p, float x, float width, float value, float step, int side, const char* unit, uint32_t ink, bool known, float least) {
    constexpr float kTop = -150, kHigh = 240, kApart = 42, kMiddle = kTop + kHigh / 2;
    if (known)
        inside(p, x, kTop, width, kHigh, [&](bool whole) {
            const float first = std::floor(value / step);
            for (int n = -4; n <= 4; n++) {
                const float v = (first + static_cast<float>(n)) * step, y = kMiddle - (v - value) / step * kApart;
                if (v < least || (whole && std::fabs(y - kMiddle) > kHigh / 2 - 9)) continue;
                const float edge = side < 0 ? x + width : x;
                p.line(edge, y, edge + 12 * static_cast<float>(side), y, 2, rgba(kWhite, 1));
                p.text(x + width / 2 + 6 * static_cast<float>(side), y, withCommas(std::lround(v)).c_str(), 17, rgba(kWhite, 1), kMid);
            }
        });
    p.box(x - 4, kMiddle - 21, width + 8, 42, 6, 0x05070CFF, rgba(kCyan, 1), 2.5f);
    p.text(x + width / 2, kMiddle, known ? withCommas(std::lround(value)).c_str() : "--", std::fabs(value) >= 9999.5f ? 21.0f : 25.0f, rgba(ink, 1), kMid);
    p.text(x + width / 2, kTop + kHigh + 14, unit, 13, rgba(kCyan, 1), kMid);
}
}  // namespace

void pilot(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha) {
    const auto chosen = [&colors](ColorId id, uint32_t usual) { return colors[id] == kDefaultColors[id] ? usual : colors[id]; };
    const uint32_t ink = chosen(SpeedText, kWhite), fuel = chosen(FuelBar, kAmber);
    constexpr float kEye = -30, kPitch = 5;  // where the plane is on the screen, and units to a degree
    const float roll = view.poseKnown && std::isfinite(view.roll) ? view.roll : 0, pitch = view.poseKnown && std::isfinite(view.pitch) ? view.pitch : 0;
    const float a = -roll * kPi / 180, ux = std::sin(a), uy = -std::cos(a);  // up, where the sky is
    const auto spot = [&](float along, float up) { return Point{along * -uy + up * ux, kEye + along * ux + up * uy}; };
    faded(p, alpha, [&](const Paint& q) {
        shaded(q, -296, -221, 592, 442, 30, 0x34353BFF, 0x121316FF);
        q.box(-280, -205, 560, 410, 14, 0x2F8FD8FF);
        const float line0 = -pitch * kPitch;
        constexpr uint32_t sky[] = {0x55B4F4, 0x43A5EC, 0x3595E2, 0x2A84D4, 0x2174C4, 0x1A64B2}, ground[] = {0xA0632E, 0x8D5526, 0x7A481F, 0x693D1A, 0x5A3416};
        for (int i = 0; i < 6; i++) half(q, kEye, ux, uy, line0 + 42 * static_cast<float>(i), rgba(sky[i], 1));
        for (int i = 0; i < 5; i++) half(q, kEye, -ux, -uy, -line0 + 42 * static_cast<float>(i), rgba(ground[i], 1));
        KeroBoxStyleV1 frame = {};  // over the picture's square corners
        frame.border = 0x232429FF, frame.border_width = 16, frame.radius = 30;
        q.box(-296, -221, 592, 442, frame);
        q.box(-296, -221, 592, 442, 30, 0, 0x6D6E78FF, 2.5f);
        for (int i = 0; i < 8; i++) q.box(-235 + 62 * static_cast<float>(i), 209, 36, 7, 3.5f, 0x50525CFF);
        q.box(-266, -150, 82, 240, 0, rgba(kNight, 0.62f)), q.box(158, -150, 88, 240, 0, rgba(kNight, 0.62f)), q.box(252, -110, 12, 160, 0, rgba(kNight, 0.7f));
        inside(q, -280, 60, 560, 145, [&](bool whole) { if (!whole) q.circle(0, 232, 138, 0, rgba(kNight, 0.8f)); });
        q.box(-280, 128, 150, 77, 0, rgba(kNight, 0.8f)), q.box(130, 128, 150, 77, 0, rgba(kNight, 0.8f));
    });
    if (view.poseKnown) {
        // The horizon, and a line every five degrees near it
        const float level = -pitch * kPitch;
        if (std::fabs(level) < 115) {
            // Across the whole screen, cut at its sides
            float from = -700, to = 700;
            const Point o = spot(0, level), d = {-uy, ux};
            const auto cut = [&](float at, float by, float low, float high) {
                if (std::fabs(by) < 1e-5f) return;
                const float t0 = (low - at) / by, t1 = (high - at) / by;
                from = std::max(from, std::min(t0, t1)), to = std::min(to, std::max(t0, t1));
            };
            cut(o.x, d.x, -280, 280), cut(o.y, d.y, -205, 205);
            if (from < to) p.line(o.x + d.x * from, o.y + d.y * from, o.x + d.x * to, o.y + d.y * to, 3, rgba(kWhite, 1));
        }
        for (int i = -18; i <= 18; i++) {
            const float up = (static_cast<float>(5 * i) - pitch) * kPitch;
            if (!i || up < -88 || up > 112) continue;
            const float side = i % 2 ? 20.0f : 44.0f;
            line(p, spot(-side, up), spot(side, up), i % 2 ? 1.8f : 2.2f, rgba(kWhite, 1));
            if (i % 2 == 0)
                for (const float x : {-62.0f, 62.0f}) words(p, spot(x, up), std::to_string(std::abs(5 * i)), 14, rgba(kWhite, 1), kMid, -roll);
        }
        // The bank
        p.band(0, kEye, 148.8f, 151.2f, -45, 45, rgba(kWhite, 1));
        for (const float t : {-45.0f, -30.0f, -20.0f, -10.0f, 0.0f, 10.0f, 20.0f, 30.0f, 45.0f}) line(p, polar(0, kEye, 150, t), polar(0, kEye, 162, t), 2.5f, rgba(kWhite, 1));
        const float bank = std::clamp(-roll, -45.0f, 45.0f);
        const Point tip = polar(0, kEye, 147, bank), left = polar(0, kEye, 133, bank - 3.4f), right = polar(0, kEye, 133, bank + 3.4f);
        const float arrow[] = {tip.x, tip.y, right.x, right.y, left.x, left.y};
        p.poly(arrow, 3, 0xFFB01FFF);
    }
    // The plane itself
    for (const float s : {-1.0f, 1.0f}) {
        const float wing[] = {92 * s, kEye, 38 * s, kEye, 38 * s, kEye + 12};
        p.edge(wing, 3, 6.5f, false, 0xFFB01FFF), p.lines(wing, 3, 6.5f, 0xFFB01FFF);
    }
    p.circle(0, kEye, 5, 0, 0xFFB01FFF);

    tape(p, -266, 82, std::fabs(view.mph) * inUnit(Unit::Knots), 20, -1, "KNOTS", ink, true, 0);
    tape(p, 158, 88, view.feet, 200, 1, "FEET", ink, view.altitudeKnown, -1e9f);
    // Climbing or sinking: the whole bar is 2,000 feet a minute each way
    if (view.climbKnown) {
        const float up = std::clamp(view.climb / 2000, -1.0f, 1.0f) * 80;
        if (std::fabs(up) > 0.5f) p.box(252, up > 0 ? kEye - up : kEye, 12, std::fabs(up), 0, rgba(up > 0 ? kGreen : kAmber, 1));
        char text[16];
        snprintf(text, sizeof text, "%+.1f", std::clamp(view.climb / 1000, -99.0f, 99.0f));
        words(p, {259, -124}, std::fabs(view.climb) < 50 ? "0.0" : text, 13, rgba(view.climb > -50 ? kGreen : kAmber, 1));
    }
    p.line(248, kEye, 268, kEye, 2.5f, rgba(kWhite, 1));

    // The compass
    if (view.poseKnown) {
        inside(p, -145, 90, 290, 115, [&](bool whole) {
            for (int i = 0; i < 36; i++) {
                const float t = turnTo(view.heading, static_cast<float>(10 * i));
                if (std::fabs(t) > (whole ? 66 : 84)) continue;
                const Point from = polar(0, 232, 134, t), to = polar(0, 232, i % 3 ? 128.0f : 122.0f, t);
                p.line(from.x, from.y, to.x, to.y, i % 3 ? 1.4f : 2.6f, rgba(kWhite, 1));
                constexpr const char* names[] = {"N", "E", "S", "W"};
                if (i % 9 == 0) words(p, polar(0, 232, 106.5f, t), names[i / 9], 20, rgba(i ? kWhite : kRed, 1), kMid, t);
                else if (i % 3 == 0) words(p, polar(0, 232, 108.5f, t), std::to_string(i), 13, rgba(kWhite, 1), kMid, t);
            }
        });
        const float mark[] = {-8, 98, 8, 98, 0, 111};
        p.poly(mark, 3, 0xFFB01FFF);
        p.box(-36, 71, 72, 26, 5, 0x05070CFF, rgba(kPink, 1), 2);
        words(p, {0, 84}, degreesText(view.heading), 18, rgba(kPink, 1));
    }

    if (!(hidden & FuelGauge)) {
        const bool low = view.fuelKnown && view.fuel < kLow;
        words(p, {-264, 149}, low ? "LOW FUEL" : "FUEL", 15, rgba(low ? kRed : fuel, 1), kLeft);
        words(p, {-146, 149}, view.fuelKnown ? rounded(percent(view.fuel)) + "%" : "--", 15, rgba(kWhite, 1), kRight);
        p.box(-264, 166, 118, 12, 6, 0x2A2D37FF);
        if (view.fuelKnown && view.fuel > 1) p.box(-264, 166, std::max(6.0f, 1.18f * percent(view.fuel)), 12, std::min(6.0f, std::max(3.0f, 0.59f * percent(view.fuel))), rgba(low ? kRed : fuel, 1));
    }
    constexpr struct { const char* text; uint32_t color; } legs[] = {{"GEAR DOWN", kGreen}, {"GEAR MOVING", kAmber}, {"GEAR MOVING", kAmber}, {"GEAR UP", kWhite}, {"GEAR BROKEN", kRed}};
    const bool gear = view.legs >= 0 && view.legs < static_cast<int>(std::size(legs));
    if (gear) words(p, {205, 146}, legs[view.legs].text, 15, rgba(legs[view.legs].color, 1));
    words(p, {205, gear ? 169.0f : 157.0f}, hoursText(view.metres), 18, rgba(chosen(OdoText, kWhite), 1));
    words(p, {205, gear ? 187.0f : 177.0f}, "FLIGHT HOURS", 10, 0xB9BCC6FF);
}

// ---------- The Heli Vice ----------
void heli(const Paint& p, const Colors& colors, const DialView& view, int hidden, float alpha) {
    const uint32_t color = colors[SpeedText] == kDefaultColors[SpeedText] ? 0x5DFF9B : colors[SpeedText], g = rgba(color, 1), faint = rgba(color, 0.18f);
    faded(p, alpha, [&](const Paint& q) { q.box(-280, -215, 560, 430, 34, 0x04140CFF); });
    p.box(-280, -215, 560, 430, 34, 0, rgba(color, 0.35f), 1.5f);

    if (view.poseKnown) {
        inside(p, -172, -202, 344, 52, [&](bool whole) {
            const int near = static_cast<int>(std::lround(view.heading / 5));
            for (int i = near - 8; i <= near + 8; i++) {
                const float x = (static_cast<float>(5 * i) - view.heading) * 4.6f;
                if (std::fabs(x) > (whole ? 150.0f : 171.0f)) continue;
                const int deg = (5 * i + 720) % 360;
                line(p, {x, -172}, {x, deg % 10 ? -164.0f : -158.0f}, 2, g);
                if (deg % 10 || std::fabs(x) > 155) continue;  // not cut in two
                char text[8];
                snprintf(text, sizeof text, "%03d", deg);
                words(p, {x, -187}, deg == 0 ? "N" : deg == 90 ? "E" : deg == 180 ? "S" : deg == 270 ? "W" : text, 15, g);
            }
        });
        const float mark[] = {0, -153, -8, -140, 8, -140};
        p.poly(mark, 3, g);
        words(p, {0, -126}, degreesText(view.heading) + "  " + cardinal(view.heading), 20, g);

        // The horizon, and ten degrees up and down
        constexpr float kEye = -10, kPitch = 6.6f;
        const float a = -view.roll * kPi / 180, ux = std::sin(a), uy = -std::cos(a);
        const auto spot = [&](float along, float up) { return Point{along * -uy + up * ux, kEye + along * ux + up * uy}; };
        for (int i = -9; i <= 9; i++) {
            const float up = (static_cast<float>(10 * i) - view.pitch) * kPitch;
            if (std::fabs(up) > 88) continue;
            const float wide = i ? 58.0f : 100.0f;
            line(p, spot(-wide, up), spot(-26, up), 2.5f, g), line(p, spot(26, up), spot(wide, up), 2.5f, g);
            if (i)
                for (const float x : {-73.0f, 73.0f}) words(p, spot(x, up), std::to_string(std::abs(10 * i)), 14, g, kMid, -view.roll);
        }
    }
    p.circle(0, -10, 10.2f, 2.5f, g);
    line(p, {-26, -10}, {-9, -10}, 2.5f, g), line(p, {9, -10}, {26, -10}, 2.5f, g), line(p, {0, -30}, {0, -19}, 2.5f, g);

    const auto number = [&](float x, const std::string& text, const char* unit) {
        p.box(x - 48, -42, 96, 54, 6, 0, g, 2.5f);
        words(p, {x, -15}, text, text.size() > 5 ? 26.0f : text.size() > 4 ? 32.0f : 40.0f, g);
        words(p, {x, 28}, unit, 15, g);
    };
    number(-206, std::to_string(speedNumber(view.mph, Unit::Knots)), "KNOTS");
    number(190, view.altitudeKnown ? withCommas(std::lround(view.feet)) : "--", "FEET");
    line(p, {258, -100}, {258, 80}, 2, g);
    for (int i = -4; i <= 4; i++) line(p, {i % 2 ? 250.0f : 246.0f, -10 + 22.5f * static_cast<float>(i)}, {258, -10 + 22.5f * static_cast<float>(i)}, 2, g);
    if (view.climbKnown) {  // 2,000 feet a minute each way
        const float y = -10 - 90 * std::clamp(view.climb / 2000, -1.0f, 1.0f), arrow[] = {257, y, 242, y - 8, 242, y + 8};
        p.poly(arrow, 3, g);
    }
    words(p, {229, -106}, "+2000", 14, g), words(p, {230, 81}, "CLIMB", 12, g);

    const auto bar = [&](float x, const char* name, float value, bool known) {
        words(p, {x, 112}, name, 16, g, kLeft), words(p, {x + 212, 112}, known ? rounded(percent(value)) + "%" : "--", 16, g, kRight);
        for (int i = 0; i < 20; i++) p.box(x + 10.7f * static_cast<float>(i), 126, 8, 14, 0, known && static_cast<float>(i) < percent(value) / 5 - 0.01f ? g : faint);
    };
    if (!(hidden & EngineGauge)) bar(-238, "ENGINE", view.health, view.healthKnown);
    if (!(hidden & FuelGauge)) {
        bar(26, "FUEL", view.fuel, view.fuelKnown);
        const bool low = view.fuelKnown && view.fuel < kLow;
        words(p, {238, 172}, "LOW FUEL", 16, low ? rgba(kRed, 1) : faint, kRight);
    }
    words(p, {-238, 172}, "FLIGHT HOURS  " + hoursText(view.metres), 16, g, kLeft);
}

// ---------- The Rental Vice, round and wide ----------
// As on the electric scooters for rent: a dark glass on the handlebar with white LED figures, five bars of battery and a lamp.
namespace {

constexpr uint32_t kLed = 0xF4F7F8, kUnlit = 0x1B1E22, kShell = 0x2A2D31, kGlass = 0x08090B, kRimGrey = 0x4A4E54;

void pieceEdge(const Paint& p, float x, float y, float w, float h) {
    if (p.outline > 0) p.box(x - kEdge, y - kEdge, w + 2 * kEdge, h + 2 * kEdge, std::min(w, h) / 2 + kEdge, dark(0.6f * p.outline));
}
void piece(const Paint& p, float x, float y, float w, float h, uint32_t color) { p.box(x, y, w, h, std::min(w, h) / 2, color); }
// Seven pieces a figure, 42 wide and 80 high; those that are off can just be seen on the glass
void figures(const Paint& p, float cx, float cy, float size, int number, uint32_t color, float alpha) {
    constexpr uint8_t kOn[] = {0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F};  // top, two upper, middle, two lower, bottom
    constexpr float kThick = 9, kStep = 56;
    constexpr struct { float x, y, w, h; } kPieces[] = {{5, 0, 32, kThick}, {0, 5, kThick, 32}, {33, 5, kThick, 32}, {5, 35.5f, 32, kThick}, {0, 43, kThick, 32}, {33, 43, kThick, 32}, {5, 71, 32, kThick}};
    const std::string text = std::to_string(std::clamp(number, 0, 999));
    if (text.size() > 2) size *= 0.72f;
    const float left = cx - (kStep * static_cast<float>(text.size()) - (kStep - 42)) / 2 * size, top = cy - 40 * size;
    for (size_t i = 0; i < text.size(); i++) {
        const int on = kOn[text[i] - '0'];
        for (int pass = 0; pass < 3; pass++)  // the unlit ones, the edges of the lit ones, and these
            for (int k = 0; k < 7; k++) {
                if ((on >> k & 1) != (pass > 0)) continue;
                const auto& at = kPieces[k];
                const float x = left + (kStep * static_cast<float>(i) + at.x) * size, y = top + at.y * size;
                if (pass == 1) pieceEdge(p, x, y, at.w * size, at.h * size);
                else if (pass == 2) piece(p, x, y, at.w * size, at.h * size, rgba(color, 1));
                else if (alpha > 0) p.box(x, y, at.w * size, at.h * size, kThick / 2 * size, rgba(kUnlit, alpha));
            }
    }
}
void headlight(const Paint& p, float x, float y, bool on, bool high, float alpha) {
    const uint32_t color = on ? rgba(high ? 0x4DA3FF : kLed, 1) : rgba(0x3A3F45, alpha);
    if (!on && alpha <= 0) return;
    const float lens[] = {x + 1, y - 9, x + 6, y - 7.5f, x + 9.5f, y - 3, x + 9.5f, y + 3, x + 6, y + 7.5f, x + 1, y + 9};
    p.poly(lens, 6, color);
    for (int i = -1; i <= 1; i++) line(p, {x - 3, y + 6 * static_cast<float>(i)}, {x - 12, y + 6 * static_cast<float>(i) + (high ? 0.0f : 2.0f)}, 2.2f, color);
}

}  // namespace

void rental(const Paint& p, const Colors& colors, const DialView& view, Unit unit, bool wide, float alpha) {
    const float charge = percent(view.fuel);
    const int lit = view.fuelKnown ? static_cast<int>(std::ceil(charge / 20 - 0.01f)) : 0;
    const uint32_t bar = charge <= 20 ? kRed : kGreen;
    const char* name = unit == Unit::Kph ? "KPH" : "MPH";
    const int number = static_cast<int>(speedNumber(view.mph, unit));
    const bool lamp = view.lowBeam || view.highBeam;
    if (wide) {
        if (alpha > 0) {
            p.box(-150, -13, 300, 26, 13, rgba(0x1F2226, alpha));  // the handlebar
            p.box(-118, -86, 236, 172, 36, rgba(kShell, alpha));
            p.box(-109, -77, 218, 154, 29, rgba(kGlass, alpha), rgba(kRimGrey, alpha), 1.8f);
        }
        figures(p, -28, -9, 1.12f, number, colors[SpeedText], alpha);
        headlight(p, 69, -36, lamp, view.highBeam, alpha);
        words(p, {68, 22}, name, 19, rgba(kLed, 1));
        for (int i = 0; i < 5; i++) {
            const float x = -82 + 34 * static_cast<float>(i);
            if (i < lit) pieceEdge(p, x, 51, 28, 9), piece(p, x, 51, 28, 9, rgba(bar, 1));
            else if (alpha > 0) p.box(x, 51, 28, 9, 4.5f, rgba(kUnlit, alpha));
        }
        return;
    }
    if (alpha > 0) {
        p.circle(0, 0, 131, 0, rgba(kShell, alpha));
        p.circle(0, 0, 122, 0, rgba(kGlass, alpha));
        p.circle(0, 0, 122, 1.8f, rgba(kRimGrey, alpha));
    }
    headlight(p, 0, -76, lamp, view.highBeam, alpha);
    figures(p, 0, -12, 1.12f, number, colors[SpeedText], alpha);
    words(p, {0, 50}, name, 18, rgba(kLed, 1));
    words(p, {0, 74}, view.fuelKnown ? (view.fuelGuess ? "~" : "") + rounded(charge) + "%" : "--", 15, rgba(0x9BA3A8, 1));
    for (int i = 0; i < 5; i++) {  // from the left, along the bottom
        const float to = 235 - 23 * static_cast<float>(i), from = to - 18;
        const bool on = i < lit;
        if (!on && alpha <= 0) continue;
        const uint32_t color = on ? rgba(bar, 1) : rgba(kUnlit, alpha);
        if (on && p.outline > 0) p.band(0, 0, 98 - kEdge, 107 + kEdge, from - 0.5f, to + 0.5f, dark(0.6f * p.outline));
        p.band(0, 0, 98, 107, from, to, color);
    }
}

// ---------- The Superbike Vice, The Street Vice and The Track Vice ----------
// From designs/draw-motorcycles.py, in its coordinates. Motorcycles only: one pale screen, a molded pod with lamps for the revs, and a needle with an amber screen.
namespace {

constexpr uint32_t kSignal = 0x3FE070, kBeamBlue = 0x4AA3FF, kCheck = 0xFFB01F, kGrey = 0x1D2417;

// The player's colour, as much darker or lighter as it takes to be read there: it stays that colour, as far as it can
uint32_t legible(uint32_t color, uint32_t back) {
    const uint32_t end = readable(back, back) == kScreenInk ? 0x000000 : 0xFFFFFF;
    for (int i = 0; i < 10; i++)
        if (const uint32_t c = mixRgb(color, end, 0.1f * static_cast<float>(i)); readable(c, back) == c) return c;
    return readable(color, back);
}
// What the three have in common: how see-through it is, and the colours, those the player chose or its own
struct Bike {
    const Paint& p;
    const Colors& colors;
    const DialView& view;
    Unit unit;
    int hidden;
    float alpha;
    bool clear() const { return alpha < 0.5f; }  // dark figures on nothing couldn't be read: light ones then
    uint32_t pick(ColorId id, uint32_t usual) const { return colors[id] == kDefaultColors[id] ? usual : colors[id]; }
    uint32_t ink(ColorId id, uint32_t dark, uint32_t light, uint32_t back) const {
        const uint32_t c = pick(id, clear() ? light : dark);
        return clear() ? c : legible(c, back);
    }
    float revs() const { return view.battery ? std::clamp(std::isfinite(view.power) ? view.power / 100 : 0, 0.0f, 1.0f) : std::clamp(std::isfinite(view.needle) ? view.needle / view.axis.top : 0, 0.0f, 1.0f); }  // 0 to 1; of an electric one, its power
    float red() const { return view.battery ? 2.0f : view.axis.red / view.axis.top; }
    // The numbers of the scale: fn(where from 0 to 1, text, red)
    template <typename Fn>
    void numbers(int most, Fn fn) const {
        const int last = view.battery ? 100 : static_cast<int>(std::floor(view.axis.top + 0.001f));
        const int step = view.battery ? 20 : last > most ? 2 : 1;
        for (int i = 0; i <= last; i += step) {
            const float at = static_cast<float>(i) / (view.battery ? 100 : view.axis.top);
            fn(at, std::to_string(i), at >= red() - 0.001f);
        }
    }
    std::string gear() const {
        std::string text = gearText(view.gear, view.lever, view.battery);
        for (char& c : text) c = c == 'D' ? 'd' : c == 'R' ? 'r' : c == 'N' ? 'n' : c;
        return text;
    }
};

// Leaning figures of seven bars, as wide as places says; the last ends at right. Those that are off can just be seen.
void digits(const Paint& p, float right, float y, float h, const std::string& text, size_t places, uint32_t color, float ghost) {
    // a, b, c, d, e, f, g from the first bit
    const auto barsOf = [](char c) -> int {
        constexpr int kFigure[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
        return c >= '0' && c <= '9' ? kFigure[c - '0'] : c == 'r' ? 0x50 : c == 'n' ? 0x54 : c == 'd' ? 0x5E : c == 'P' ? 0x73 : c == '-' ? 0x40 : 0;
    };
    const float w = h * 0.52f, t = h * 0.11f, step = w * 1.42f, half = h / 2, in = t * 0.6f;
    const float bars[7][4] = {{t, 0, w - t, 0}, {w, t, w, half - in}, {w, half + in, w, h - t}, {t, h, w - t, h}, {0, half + in, 0, h - t}, {0, t, 0, half - in}, {t, half, w - t, half}};
    places = std::max(places, text.size());
    const float left = right - step * static_cast<float>(places) + step - w;
    for (int pass = 0; pass < 3; pass++) {  // those that are off, the dark edges of the others, and these
        if (pass == 0 ? ghost <= 0 : pass == 1 && p.outline <= 0) continue;
        for (size_t i = 0; i < places; i++) {
            const int on = i + text.size() < places ? 0 : barsOf(text[i + text.size() - places]);
            for (int k = 0; k < 7; k++) {
                if ((on >> k & 1) != (pass > 0)) continue;
                const auto lean = [&](float x, float down) { return left + step * static_cast<float>(i) + x - down * 0.1051f; };
                const float xy[] = {lean(bars[k][0], bars[k][1]), y + bars[k][1], lean(bars[k][2], bars[k][3]), y + bars[k][3]};
                p.lines(xy, 2, pass == 1 ? t + 2 * kEdge : t, pass == 0 ? rgba(color, 0.09f * ghost) : pass == 1 ? dark(0.6f * p.outline) : rgba(color, 1));
            }
        }
    }
}
// The gear where there is room for one figure: d1 is smaller, in the middle of the same height
void gearDigits(const Bike& b, const Paint& p, float right, float y, float h, uint32_t color) {
    const std::string text = b.gear();
    const float size = b.view.lever != 'D' || text.size() < 2 ? h : text.size() < 3 ? h * 0.62f : h * 0.44f;
    digits(p, right, y + (h - size) / 2, size, text, 1, color, b.alpha);
}
// The mileage's figures, and its unit apart
void mileage(const Bike& b, float right, float y, float h, uint32_t ink) {
    digits(b.p, right, y, h, odometerText(b.view.metres, b.unit).substr(0, 6), 6, ink, b.alpha);
}
const char* distanceUnit(Unit unit) { return unit == Unit::Kph ? "KM" : "MI"; }
const char* speedUnit(Unit unit) { return unit == Unit::Kph ? "KPH" : "MPH"; }

template <size_t N>
void drawn(const Paint& p, const float (&xy)[N], float width, uint32_t color, float edge) {
    if (edge > 0) p.lines(xy, N / 2, width + 2 * kEdge, dark(0.6f * edge));
    p.lines(xy, N / 2, width, color);
}
enum class Lamp { Left, Right, Neutral, Beam, Engine };
void lamp(const Bike& b, float x, float y, Lamp what) {
    const DialView& v = b.view;
    const bool on = what == Lamp::Left ? v.left : what == Lamp::Right ? v.right : what == Lamp::Neutral ? v.gear == kNeutral : what == Lamp::Beam ? v.highBeam : v.checkEngine;
    if (!on && b.alpha <= 0) return;
    const float strong = on ? 1 : 0.2f * b.alpha, edge = on ? b.p.outline : 0;
    const uint32_t color = rgba(what == Lamp::Beam ? kBeamBlue : what == Lamp::Engine ? kCheck : kSignal, strong);
    if (what == Lamp::Left || what == Lamp::Right) {
        const float s = what == Lamp::Left ? 1.0f : -1.0f;
        const float xy[] = {x - 15 * s, y, x, y - 12, x, y - 5, x + 13 * s, y - 5, x + 13 * s, y + 5, x, y + 5, x, y + 12};
        if (edge > 0) b.p.edge(xy, 7, 0, true, rgba(kSignal, edge));
        b.p.poly(xy, 7, color);
    } else if (what == Lamp::Neutral) {
        words(b.p, {x, y}, "N", 27, color);
    } else if (what == Lamp::Beam) {
        const float lens[] = {x + 1, y - 10, x + 6, y - 8.7f, x + 9.7f, y - 5, x + 11, y, x + 9.7f, y + 5, x + 6, y + 8.7f, x + 1, y + 10, x - 1, y + 5, x - 1.6f, y, x - 1, y - 5, x + 1, y - 10};
        drawn(b.p, lens, 2.6f, color, edge);
        for (const float k : {-7.5f, -2.5f, 2.5f, 7.5f}) line(b.p, {x - 14, y + k}, {x - 5, y + k}, 2.4f, color);
    } else {
        const float block[] = {x - 13, y - 5, x - 8, y - 5, x - 8, y - 9, x + 4, y - 9, x + 9, y - 4, x + 9, y - 7, x + 13, y - 7, x + 13, y + 6, x + 9, y + 6, x + 9, y + 3, x + 5, y + 8, x - 6, y + 8, x - 9, y + 4, x - 13, y + 4, x - 13, y - 5};
        drawn(b.p, block, 2.4f, color, edge);
    }
}
// A fuel pump, or a battery, and seven blocks
void fuelBlocks(const Bike& b, float x, float y, float from, float wide, float step, float ink0, uint32_t ink) {
    if (b.hidden & FuelGauge) return;
    const uint32_t line2 = rgba(ink, 1);
    const float edge = b.p.outline;
    if (b.view.battery) {
        const float cell[] = {x - 9, y - 6, x + 6, y - 6, x + 6, y + 6, x - 9, y + 6, x - 9, y - 6}, end[] = {x + 9, y - 2, x + 9, y + 2};
        drawn(b.p, cell, 2.4f, line2, edge), drawn(b.p, end, 2.4f, line2, edge);
    } else {
        const float tank[] = {x - 8, y - 10, x + 4, y - 10, x + 4, y + 10, x - 8, y + 10, x - 8, y - 10}, glass[] = {x - 5, y - 5, x + 1, y - 5}, hose[] = {x + 4, y - 4, x + 9, y, x + 9, y + 7, x + 7, y + 8.2f, x + 5, y + 7};
        drawn(b.p, tank, 2.4f, line2, edge), drawn(b.p, glass, 2.4f, line2, edge), drawn(b.p, hose, 2.4f, line2, edge);
    }
    const int lit = b.view.fuelKnown ? static_cast<int>(std::ceil(percent(b.view.fuel) * 0.07f - 0.01f)) : 0;
    for (int i = 0; i < 7; i++) {
        const float at = from + step * static_cast<float>(i);
        if (i >= lit && b.alpha <= 0) continue;
        if (i < lit && edge > 0) b.p.box(at - kEdge, y - 8 - kEdge, wide + 2 * kEdge, 17 + 2 * kEdge, 0, dark(0.6f * edge));
        b.p.box(at, y - 8, wide, 17, 0, rgba(ink, i < lit ? 1 : ink0 * b.alpha));
    }
}
void plastic(const Paint& q, float round, uint32_t tint) {
    const uint32_t edge = mixRgb(tint, 0xFFFFFF, 0.22f);
    if (tint == kDefaultColors[Housing]) shaded(q, -280, -200, 560, 400, round, 0x303238FF, 0x0E0F11FF);
    else shaded(q, -280, -200, 560, 400, round, rgba(mixRgb(tint, 0xFFFFFF, 0.14f), 1), rgba(mixRgb(tint, 0x000000, 0.35f), 1));
    q.box(-280, -200, 560, 400, round, 0, rgba(edge, 1), 3);
}
// A run of points along a curve with one handle, as the drawing has them
template <size_t N>
void bend(float (&xy)[N], size_t& n, Point a, Point h, Point b, int steps) {
    for (int i = 0; i <= steps && 2 * n + 1 < N; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(steps), u = 1 - t;
        xy[2 * n] = u * u * a.x + 2 * u * t * h.x + t * t * b.x, xy[2 * n + 1] = u * u * a.y + 2 * u * t * h.y + t * t * b.y, n++;
    }
}

}  // namespace

void superbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha) {
    constexpr uint32_t kInk = 0x16222B, kLight = 0xDCEFF8, kScreen = 0xB9D2DE;
    const Bike b{p, colors, view, unit, hidden, alpha};
    const uint32_t ink = b.clear() ? kLight : kInk, speed = b.ink(SpeedText, kInk, kLight, kScreen), gearBack = b.pick(GearBack, kScreen);
    const uint32_t gear = b.ink(GearText, kInk, kLight, gearBack), red = b.ink(ArcHigh, 0xA01818, 0xFF6A60, kScreen);
    faded(p, alpha, [&](const Paint& q) {
        plastic(q, 60, colors[Housing]);
        q.box(-252, -172, 504, 292, 34, 0x07080AFF);
        shaded(q, -246, -166, 492, 280, 29, 0xA9C6D6FF, 0xC9DDE6FF);
        if (colors[GearBack] != kDefaultColors[GearBack]) q.box(162, -8, 70, 86, 10, rgba(colors[GearBack], 1));
    });
    if (!(hidden & Tach)) {
        constexpr int kBlocks = 42;
        const auto x = [](float u) { return -222 + 444 * u; };
        const auto top = [](float u) { return -52 - 82 * std::sin(std::min(1.0f, u * 1.35f) * kPi / 2); };
        const float now = b.revs(), redAt = b.red();
        const bool zoned = colors[ArcHigh] != kDefaultColors[ArcHigh];
        for (int i = 0; i < kBlocks; i++) {
            const float u = static_cast<float>(i) / kBlocks, next = static_cast<float>(i + 1) / kBlocks;
            const bool on = u < now - 0.002f;
            if (!on && alpha <= 0) continue;
            const float deep = 18 + 24 * u;
            const float xy[] = {x(u) + 1, top(u), x(next) - 1.6f, top(next), x(next) - 1.6f, top(next) + deep, x(u) + 1, top(u) + deep};
            const uint32_t color = u >= redAt - 0.001f ? zoned ? red : ink : u >= redAt * 0.75f ? b.ink(ArcMid, kInk, kLight, kScreen) : b.ink(ArcLow, kInk, kLight, kScreen);
            if (on && p.outline > 0) p.edge(xy, 4, 0, true, rgba(kInk, p.outline));
            p.poly(xy, 4, rgba(color, on ? 1 : 0.10f * alpha));
        }
        b.numbers(9, [&](float u, const std::string& text, bool isRed) { words(p, {x(u) + (u <= 0 ? 6.0f : u > 0.97f ? -8.0f : 0.0f), top(u) + 32 + 24 * u}, text, 18, rgba(isRed ? red : ink, 1)); });
        words(p, {-222, 4}, view.battery ? "POWER %" : "x1000 r/min", 13, rgba(ink, 1), kLeft);
    }
    digits(p, 92, -6, 82, std::to_string(speedNumber(view.mph, unit)), 3, speed, alpha);
    words(p, {106, 68}, speedUnit(unit), 20, rgba(speed, 1), kLeft);
    if (p.outline > 0) p.box(161, -9, 72, 88, 11, 0, dark(0.6f * p.outline), 5);
    p.box(162, -8, 70, 86, 10, 0, rgba(gear, 1), 3);
    gearDigits(b, p, b.view.lever == 'D' && !view.battery ? 222.0f : 212.0f, 7, 56, gear);
    fuelBlocks(b, -218, 94, -200, 13, 17, 0.1f, b.ink(FuelBar, kInk, kLight, kScreen));
    const uint32_t odo = b.ink(OdoText, kInk, kLight, kScreen);
    words(p, {-24, 95}, "ODO", 14, rgba(odo, 1), kLeft), mileage(b, 130, 84, 22, odo), words(p, {142, 99}, distanceUnit(unit), 14, rgba(odo, 1), kLeft);
    int at = 0;
    for (const Lamp l : {Lamp::Left, Lamp::Neutral, Lamp::Beam, Lamp::Engine, Lamp::Right}) lamp(b, -160 + 80 * static_cast<float>(at++), 157, l);
}

void streetbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha) {
    constexpr uint32_t kLight = 0xDDE8C4, kScreen = 0xBAC690;
    static constexpr float kOy = 592, kFrom = -17, kTo = 17;
    const Bike b{p, colors, view, unit, hidden, alpha};
    const uint32_t ink = b.clear() ? kLight : kGrey, speed = b.ink(SpeedText, kGrey, kLight, kScreen), gearBack = b.pick(GearBack, kScreen), gear = b.ink(GearText, kGrey, kLight, gearBack);
    const auto deg = [](float u) { return kFrom + (kTo - kFrom) * u; };
    faded(p, alpha, [&](const Paint& q) {
        const uint32_t tint = b.pick(Housing, 0x2A2B2E);
        float xy[120];
        size_t n = 0;
        bend(xy, n, {-206, -178}, {0, -222}, {206, -178}, 9), bend(xy, n, {206, -178}, {246, -168}, {256, -128}, 6), bend(xy, n, {280, 44}, {284, 84}, {248, 104}, 6), bend(xy, n, {150, 176}, {126, 192}, {96, 192}, 6);
        bend(xy, n, {-96, 192}, {-126, 192}, {-150, 176}, 6), bend(xy, n, {-248, 104}, {-284, 84}, {-280, 44}, 6), bend(xy, n, {-256, -128}, {-246, -168}, {-206, -178}, 6);
        xy[2 * n] = xy[0], xy[2 * n + 1] = xy[1], n++;
        const auto points = static_cast<uint32_t>(n);
        q.poly(xy, points, rgba(tint, 1)), q.lines(xy, points, 3, rgba(mixRgb(tint, 0xFFFFFF, 0.23f), 1));
        for (size_t i = 0; i < 2 * n; i++) xy[i] *= 0.955f;
        q.lines(xy, points, 2.5f, rgba(mixRgb(tint, 0x000000, 0.52f), 1));
        const float from = deg(0) - 0.9f, to = deg(1) + 0.9f;
        const Point a = polar(0, kOy, 735, from), z = polar(0, kOy, 735, to);
        if (!(hidden & Tach)) q.band(0, kOy, 714, 756, from, to, 0x0D0E0FFF), q.circle(a.x, a.y, 21, 0, 0x0D0E0FFF), q.circle(z.x, z.y, 21, 0, 0x0D0E0FFF);
        const auto window = [&](float x, float y, float w, float h, bool own) {
            q.box(x, y, w, h, 9, 0x0B0C0DFF, 0x6B6C71FF, 2);
            if (own) q.box(x + 7, y + 7, w - 14, h - 14, 4, rgba(gearBack, 1));
            else shaded(q, x + 7, y + 7, w - 14, h - 14, 4, 0xB3BF86FF, 0xC6D19DFF);
        };
        window(-214, -66, 264, 124, false), window(66, -66, 148, 124, colors[GearBack] != kDefaultColors[GearBack]), window(-150, 72, 300, 42, false);
        for (const float d : {-1.0f, 1.0f}) {
            q.box(d * 206 - 27, 76, 54, 24, 12, 0x17181AFF, 0x4D4E53FF, 2), words(q, {d * 206, 88}, d < 0 ? "MODE" : "TRIP", 12, 0xB9BAC0FF);
            const float x = d * 243, y = -128;
            q.circle(x, y, 9, 0, 0x1A1B1DFF), q.circle(x, y, 7, 0, 0x77787DFF), q.line(x - 5, y - 3, x + 5, y + 3, 2.2f, 0x2A2B2EFF);
        }
    });
    if (!(hidden & Tach)) {
        constexpr int kLamps = 15;
        const uint32_t red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? 0xFF3B34 : redMark(colors[ArcHigh]);
        const float now = b.revs(), redAt = b.red();
        for (int i = 0; i < kLamps; i++) {
            const float u = static_cast<float>(i) / (kLamps - 1);
            const bool on = i ? u <= now + 0.001f : now > 0.004f;
            const uint32_t color = u >= redAt - 0.001f ? red : u >= (view.battery ? 0.8f : redAt * 0.75f) - 0.001f ? b.pick(ArcMid, 0xFFC21F) : b.pick(ArcLow, kSignal);
            const Point at = polar(0, kOy, 735, deg(u));
            p.circle(at.x, at.y, 13.7f, 0, 0x55565BFF), p.circle(at.x, at.y, 12.3f, 0, 0x26272AFF);
            p.circle(at.x, at.y, 9.5f, 0, rgba(on ? color : mixRgb(color, 0x0A0A0A, 0.76f), 1));
            if (on) p.circle(at.x - 3, at.y - 3, 2.6f, 0, 0xFFFFFFFF);
        }
        b.numbers(9, [&](float u, const std::string& text, bool isRed) { words(p, polar(0, kOy, 697, deg(u)), text, 18, rgba(isRed ? mixRgb(red, 0xFFFFFF, 0.15f) : 0xDCDCD6, 1)); });
    }
    digits(p, 30, -48, 88, std::to_string(speedNumber(view.mph, unit)), 3, speed, alpha), words(p, {-196, 38}, speedUnit(unit), 18, rgba(speed, 1), kLeft);
    gearDigits(b, p, 186, -48, 88, gear), words(p, {82, 38}, "GEAR", 15, rgba(gear, 1), kLeft);
    fuelBlocks(b, -128, 93, -112, 9, 13, 0.1f, b.ink(FuelBar, kGrey, kLight, kScreen));
    const uint32_t odo = b.ink(OdoText, ink, kLight, kScreen);
    mileage(b, 104, 83, 20, odo), words(p, {120, 96}, distanceUnit(unit), 13, rgba(odo, 1));
    int at = 0;
    for (const Lamp l : {Lamp::Left, Lamp::Neutral, Lamp::Beam, Lamp::Engine, Lamp::Right}) lamp(b, -136 + 68 * static_cast<float>(at++), 150, l);
}

void trackbike(const Paint& p, const Colors& colors, const DialView& view, Unit unit, int hidden, float alpha) {
    constexpr uint32_t kInk = 0x2A1604, kLight = 0xFFC070, kScreen = 0xE99A3B, kFace = 0xF3F3EE;
    static constexpr float kX = -92, kY = -8, kR = 168, kFrom = -125, kSweep = 245;
    const Bike b{p, colors, view, unit, hidden, alpha};
    const uint32_t speed = b.ink(SpeedText, kInk, kLight, kScreen), red = colors[ArcHigh] == kDefaultColors[ArcHigh] ? 0xE0302A : redMark(colors[ArcHigh]);
    const uint32_t scale = b.ink(ArcLow, 0x17181B, 0xF3F3EE, kFace), gearBack = b.pick(GearBack, 0x17181B), gear = b.clear() ? b.pick(GearText, 0xFFB347) : legible(b.pick(GearText, 0xFFB347), gearBack);
    const Point light = polar(kX, kY, kR + 27, kFrom + kSweep * 0.75f);
    const bool tach = !(hidden & Tach);
    faded(p, alpha, [&](const Paint& q) {
        plastic(q, 60, colors[Housing]);
        q.circle(kX, kY, kR + 9, 0, 0x6D7078FF), q.circle(kX, kY, kR + 5, 0, 0x0A0B0CFF), q.circle(kX, kY, kR, 0, rgba(kFace, 1));
        q.box(96, -128, 166, 206, 18, 0x07080AFF, 0x565963FF, 2.5f);
        shaded(q, 102, -122, 154, 194, 13, 0xE08A2CFF, 0xF2A94AFF);
    });
    const auto turn = [](float u) { return kFrom + kSweep * u; };
    if (tach) {
        if (b.red() < 0.999f) p.band(kX, kY, kR - 15.5f, kR - 2.5f, turn(b.red()), turn(1), rgba(red, 1));
        const float end = view.battery ? 10.0f : view.axis.top;
        const int halves = static_cast<int>(std::floor(2 * end + 0.001f));
        for (int i = 0; i <= halves; i++) {
            const float u = static_cast<float>(i) / 2 / end;
            line(p, polar(kX, kY, kR - 4, turn(u)), polar(kX, kY, kR - (i % 2 ? 15.0f : 24.0f), turn(u)), i % 2 ? 1.6f : 3.4f, rgba(u >= b.red() - 0.001f ? red : scale, 1));
        }
        b.numbers(14, [&](float u, const std::string& text, bool isRed) { words(p, polar(kX, kY, kR - 43, turn(u)), text, 27, rgba(isRed ? red : scale, 1)); });
        words(p, {kX - 62, kY + 34}, view.battery ? "POWER" : "x1000", 14, rgba(scale, 1)), words(p, {kX - 62, kY + 49}, view.battery ? "%" : "r/min", 14, rgba(scale, 1));
    }
    // The gear in its box; in the middle of the dial when the revs are off
    const float size = tach ? 1 : 1.6f, down = tach ? 85.0f : 0.0f;
    const Paint g{p.api, p.x(kX), p.y(kY + down), p.s * size, p.dim, p.font, p.outline};
    if (alpha > 0) g.box(-52, -33, 104, 66, 12, rgba(gearBack, alpha));
    gearDigits(b, g, 44 - (b.view.lever == 'D' && !view.battery ? 0.0f : 6.0f), -22, 44, gear), words(g, {-42, 1}, "GEAR", 14, rgba(gear, 1), kLeft);
    if (tach) {
        // The shift light: a little before this motorcycle's own red zone, 10,300 of 12,000
        const bool on = !view.battery && view.needle >= view.axis.red * 0.86f;
        const uint32_t color = b.pick(ArcMid, 0xFF2A1F);
        p.circle(light.x, light.y, 16.3f, 0, 0x8A8C92FF), p.circle(light.x, light.y, 13.8f, 0, 0x0A0B0CFF), p.circle(light.x, light.y, 11.5f, 0, rgba(on ? color : mixRgb(color, 0x0A0A0A, 0.76f), 1));
        if (on) p.circle(light.x - 3.5f, light.y - 3.5f, 3.4f, 0, rgba(mixRgb(color, 0xFFFFFF, 0.8f), 1));
        const float a = turn(b.revs());
        const Point tail = polar(kX, kY, -30, a), tip = polar(kX, kY, kR - 26, a), from = polar(kX, kY, 20, a), to = polar(kX, kY, kR - 30, a);
        const float body[] = {tail.x, tail.y, tip.x, tip.y}, shine[] = {from.x, from.y, to.x, to.y};
        drawn(p, body, 8, rgba(red, 1), p.outline), p.lines(shine, 2, 2.4f, rgba(mixRgb(red, 0xFFFFFF, 0.8f), 1));
        p.circle(kX, kY, 21, 0, 0x3A3B40FF), p.circle(kX, kY, 19, 0, 0x1A1B1EFF), p.circle(kX, kY, 10, 0, 0x08090AFF);
    }
    digits(p, 246, -108, 64, std::to_string(speedNumber(view.mph, unit)), 3, speed, alpha), words(p, {246, -28}, speedUnit(unit), 18, rgba(speed, 1), kRight);
    fuelBlocks(b, 121, 3, 138, 11, 15, 0.12f, b.ink(FuelBar, kInk, kLight, kScreen));
    const uint32_t odo = b.ink(OdoText, kInk, kLight, kScreen);
    words(p, {114, 34}, "ODO", 13, rgba(odo, 1), kLeft), words(p, {246, 34}, distanceUnit(unit), 13, rgba(odo, 1), kRight), mileage(b, 244, 44, 20, odo);
    lamp(b, 124, 108, Lamp::Left), lamp(b, 178, 108, Lamp::Right), lamp(b, 232, 108, Lamp::Beam), lamp(b, 150, 150, Lamp::Neutral), lamp(b, 206, 150, Lamp::Engine);
}

// ---------- The iFruit Vice ----------
namespace {

// The mark: a bowl, two fruits over it and a banana. Drawn 332 wide round the middle of the bowl's edge
void fruitMark(const Paint& p, float cx, float cy, float size, uint32_t color) {
    float bowl[34], left[34];
    for (int i = 0; i < 17; i++) {
        const float a = kPi * static_cast<float>(i) / 16, c = std::cos(a), s = std::sin(a);
        bowl[2 * i] = 166 * c, bowl[2 * i + 1] = 163 * s;
        left[2 * i] = -65 + 73 * c, left[2 * i + 1] = -14 - 70 * s;
    }
    const float right[] = {135, -14, 132, -34, 122, -54, 106, -71, 85, -81, 62, -84, 38, -80, 10, -62, 19, -45, 24, -30, 26, -14};
    const float banana[] = {-63, -99, -43, -117, -22, -131, 0, -141, 25, -149, 55, -154, 85, -156, 115, -155, 118, -141, 90, -136, 62, -126, 36, -111, 14, -93, -1, -76, -14, -87, -30, -94, -46, -98};
    const auto shape = [&](const float* xy, int points) {
        float at[34];
        for (int i = 0; i < points; i++) at[2 * i] = cx + xy[2 * i] * size / 332, at[2 * i + 1] = cy + xy[2 * i + 1] * size / 332;
        p.poly(at, points, color);
    };
    shape(bowl, 17), shape(left, 17), shape(right, 11), shape(banana, 17);
}

}  // namespace

// Bicycles, canoes and kayaks: the player's pick, C of designs/bicycles.png, "slightly more like a watch" but no straps. A metal case with a crown,
// a ring that fills with the speed. The brand is the game's own, its mark drawn by hand.
void ifruit(const Paint& p, const Colors& colors, const DialView& view, Unit unit, float alpha) {
    const bool water = unit == Unit::Knots;
    const Bike b{p, colors, view, unit, 0, alpha};
    const uint32_t glass = b.pick(Housing, 0x08090D), own = water ? 0x35C8FF : kSignal;
    if (alpha > 0) {
        const auto metal = [&](float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom) { shaded(p, x, y, w, h, r, rgba(top, alpha), rgba(bottom, alpha)); };
        metal(104, -52, 18, 38, 6, 0xC9CCD3, 0x6A6D75);  // the crown and its grooves, and the button under it
        for (int i = 0; i < 5; i++) p.box(113, -45 + 6 * static_cast<float>(i), 8, 2, 1, rgba(0x3A3C42, alpha));
        metal(106, 12, 9, 48, 4, 0xA6A9B1, 0x5C5F67);
        metal(-112, -124, 224, 248, 60, 0xE2E4E9, 0x63666E);  // the case, its polished edge and the glass
        metal(-108, -120, 216, 240, 56, 0x74777F, 0xA9ACB4);
        p.box(-103, -115, 206, 230, 51, rgba(0x000000, alpha));
        p.box(-99, -111, 198, 222, 47, rgba(glass, alpha));
    }
    constexpr float kY = 4, kIn = 74, kOut = 87, kFrom = -135, kSweep = 270, kMiddle = (kIn + kOut) / 2, kHalf = (kOut - kIn) / 2;
    const uint32_t ring = b.ink(ArcLow, own, own, glass);
    const float full = water ? 15 * 1.150779f : 40;  // mph with the ring full: 15 knots, or 40 mph
    const float part = std::clamp(std::isfinite(view.mph) ? std::fabs(view.mph) / full : 0, 0.0f, 1.0f);
    const auto arc = [&](float to, float more, uint32_t color) {
        const Point a = polar(0, kY, kMiddle, kFrom), z = polar(0, kY, kMiddle, to);
        p.circle(a.x, a.y, kHalf + more, 0, color), p.circle(z.x, z.y, kHalf + more, 0, color);
        p.band(0, kY, kIn - more, kOut + more, kFrom, to, color);
    };
    if (alpha > 0) arc(kFrom + kSweep, 0, mixRgb(glass, 0xFFFFFF, 0.14f) << 8 | static_cast<uint32_t>(std::lround(255 * std::min(1.0f, alpha))));
    if (part > 0.004f) {
        if (p.outline > 0) arc(kFrom + kSweep * part, kEdge, dark(0.6f * p.outline));
        arc(kFrom + kSweep * part, 0, rgba(ring, 1));
    }
    // The brand: its mark and its name
    const uint32_t quiet = b.ink(OdoText, 0xAEB6C2, 0xE8ECF2, glass);
    fruitMark(p, -21, -44, 18, rgba(quiet, 1));
    words(p, {-8, -43}, "iFruit", 15, rgba(quiet, 1), kLeft);
    const int number = speedNumber(view.mph, unit);
    words(p, {0, 0}, std::to_string(number), number > 99 ? 52.0f : 68.0f, rgba(b.ink(SpeedText, 0xFFFFFF, 0xFFFFFF, glass), 1));
    words(p, {0, 45}, water ? "KNOTS" : speedUnit(unit), 17, rgba(quiet, 1));
}

}  // namespace sp::dial
