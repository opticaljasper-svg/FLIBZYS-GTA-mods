// Pure logic of the speedometer: units, colours, settings text, placement and the estimates.
// No Windows, no Kerosene, no natives: tests/tests.cpp runs all of it without the game.
#pragma once
#include <algorithm>
#include <array>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace sp {

// ---------- Units ----------
constexpr float kMpsToMph = 2.23694f;
constexpr float kMphToKph = 1.60934f;
constexpr double kMetresPerMile = 1609.344;

// Knots: boats and aircraft, whatever the player chose for the road. Their use is counted in hours: what is a distance in
// metres for a car is a time in seconds for them.
enum class Unit { Mph = 0, Kph = 1, Knots = 2 };
constexpr float inUnit(Unit unit) { return unit == Unit::Kph ? kMphToKph : unit == Unit::Knots ? 0.868976f : 1.0f; }  // times mph
constexpr double oneOf(Unit unit) { return unit == Unit::Kph ? 1000.0 : unit == Unit::Knots ? 3600.0 : kMetresPerMile; }  // metres, or seconds

// NaN and infinities fail every comparison here, so a bad reading never gets through.
inline bool inRange(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

inline int speedNumber(float mph, Unit unit) {
    if (!std::isfinite(mph)) return 0;
    const float v = std::fabs(mph) * inUnit(unit);
    return static_cast<int>(std::floor(std::clamp(v, 0.0f, 999.0f) + 0.5f));
}

inline std::string odometerText(double metres, Unit unit) {
    if (metres < 0) return unit == Unit::Kph ? "------ KM" : "------ MI";
    if (!std::isfinite(metres)) metres = 0;
    const double shown = metres / (unit == Unit::Kph ? 1000.0 : kMetresPerMile);
    const long long whole = static_cast<long long>(std::floor(std::fmod(shown + 1e-6, 1000000.0)));
    char out[24];
    snprintf(out, sizeof out, "%06lld %s", whole, unit == Unit::Kph ? "KM" : "MI");
    return out;
}

// ---------- Colours (0xRRGGBB) ----------
inline std::string_view trim(std::string_view s) {
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && blank(s.front())) s.remove_prefix(1);
    while (!s.empty() && blank(s.back())) s.remove_suffix(1);
    return s;
}

inline int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "#" optional, 3 or 6 digits, any case.
inline bool parseHex(std::string_view text, uint32_t& rgb) {
    text = trim(text);
    if (!text.empty() && text.front() == '#') text.remove_prefix(1);
    if (text.size() != 3 && text.size() != 6) return false;
    uint32_t v = 0;
    for (const char c : text) {
        const int d = hexDigit(c);
        if (d < 0) return false;
        v = v << 4 | static_cast<uint32_t>(d);
        if (text.size() == 3) v = v << 4 | static_cast<uint32_t>(d);
    }
    rgb = v;
    return true;
}

inline std::string hexText(uint32_t rgb) {
    char out[8];
    snprintf(out, sizeof out, "#%06x", rgb & 0xFFFFFFu);
    return out;
}

// Hue 0 to 360, the others 0 to 1.
struct Hsv {
    float h = 0, s = 0, v = 0;
};
inline uint32_t toRgb(const Hsv& c) {
    uint32_t out = 0;
    for (const float turn : {5.0f, 3.0f, 1.0f}) {  // red, green, blue
        const float k = std::fmod(turn + c.h / 60, 6.0f);
        out = out << 8 | static_cast<uint32_t>(std::lround(255 * c.v * (1 - c.s * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f))));
    }
    return out;
}
inline Hsv toHsv(uint32_t rgb) {
    const float r = static_cast<float>(rgb >> 16 & 0xFF) / 255, g = static_cast<float>(rgb >> 8 & 0xFF) / 255, b = static_cast<float>(rgb & 0xFF) / 255;
    const float top = std::max({r, g, b}), d = top - std::min({r, g, b});
    Hsv c{0, top > 0 ? d / top : 0, top};
    if (d > 0) c.h = 60 * (top == r ? std::fmod((g - b) / d + 6, 6.0f) : top == g ? (b - r) / d + 2 : (r - g) / d + 4);
    return c;
}

inline uint32_t mixRgb(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    uint32_t out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        const float x = static_cast<float>(a >> shift & 0xFF), y = static_cast<float>(b >> shift & 0xFF);
        out |= static_cast<uint32_t>(std::lround(x + (y - x) * t)) << shift;
    }
    return out;
}

// 0xRRGGBB and an opacity 0..1 to Kerosene's 0xRRGGBBAA.
inline uint32_t rgba(uint32_t rgb, float alpha) {
    return (rgb & 0xFFFFFFu) << 8 | static_cast<uint32_t>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
}

struct ColorStops {
    std::array<float, 6> at{};
    std::array<uint32_t, 6> color{};
};

// red and top: where the red zone starts and the dial ends, in thousands of rpm. The gradient follows them.
inline ColorStops buildStops(uint32_t low, uint32_t mid, uint32_t high, float red = 7, float top = 9) {
    const uint32_t teal = low == 0x35F2FFu ? 0x5CE1E6u : mixRgb(low, mid, 0.12f);
    const float k = red / 7, full = 7.1f * k;
    return {{0.0f, 2.6f * k, 6.0f * k, 6.8f * k, full, std::max(top, full + 0.01f)}, {low, teal, mid, mid, high, high}};
}

inline uint32_t colorAt(const ColorStops& s, float rev) {
    if (rev <= s.at[0]) return s.color[0];
    for (size_t i = 1; i < s.at.size(); i++)
        if (rev <= s.at[i]) return mixRgb(s.color[i - 1], s.color[i], (rev - s.at[i - 1]) / (s.at[i] - s.at[i - 1]));
    return s.color.back();
}

inline uint32_t redMark(uint32_t high) { return high == 0xFF4D4Du ? 0xFF5252u : high; }

// ---------- Settings ----------
enum class Anchor { BottomLeft = 0, BottomCenter = 1, BottomRight = 2, Custom = 3 };
constexpr const char* kAnchorKeys[] = {"bl", "bc", "br", "custom"};

enum ColorId { Housing, SpeedText, ArcLow, ArcMid, ArcHigh, GearBack, GearText, FuelBar, NosBar, OdoText, ColorCount };
constexpr const char* kColorKeys[ColorCount] = {"housing", "speed", "low", "mid", "high", "gearBg", "gearText", "fuel", "nos", "odometer"};
using Colors = std::array<uint32_t, ColorCount>;
constexpr Colors kDefaultColors = {0x12151C, 0xFFFFFF, 0x35F2FF, 0xFF5EC4, 0xFF4D4D, 0x1C212B, 0xFF5EC4, 0xFFAE19, 0x19E6FF, 0xE8ECF2};

// Hides at once, and comes back once nothing has asked for it for a moment: a flag that blinks doesn't make it blink.
class HideGate {
public:
    static constexpr double kBack = 0.2;
    bool update(double dt, bool hide) {
        if (hide) left_ = kBack;
        else if (left_ > 0) left_ -= dt;
        return left_ > 1e-6;
    }

private:
    double left_ = 0;
};

// A turn signal's lamp. A flag that blinks is shown as it is; one that only says "on" is made to blink here.
class Blinker {
public:
    bool update(double dt, bool on) {
        if (on != on_) on_ = on, since_ = 0;
        else since_ += dt;
        return on_ && (since_ < kSteady || std::fmod(since_ - kSteady, 2 * kHalf) >= kHalf);
    }

private:
    static constexpr double kSteady = 0.7, kHalf = 0.36;  // seconds
    bool on_ = false;
    double since_ = 0;
};

// The parking brake's lamp: on while the handbrake is held, and in a car that was found parked until it drives off or the
// handbrake is pulled and let go. A car the player left keeps what the lamp showed.
class ParkingBrake {
public:
    void enter(uint64_t a, uint64_t b, bool driven, bool running) {
        leave();
        a_ = a, b_ = b, held_ = false;
        const auto left = std::find_if(left_.begin(), left_.end(), [&](const Left& l) { return l.a == a && l.b == b; });
        set_ = !driven && (left != left_.end() ? left->on : !running);
        moving_ = 0, sinceHeld_ = 1;
    }
    bool update(double dt, bool held, float speed) {
        if (held_ && !held) set_ = false;
        held_ = held;
        sinceHeld_ = held ? 0 : sinceHeld_ + dt;
        moving_ = speed > 1 ? moving_ + dt : 0;
        if (moving_ > 0.3) set_ = false;
        return held_ || set_;
    }
    // Getting out lets go of the button a moment before: that still counts.
    void leave() {
        if (!a_ && !b_) return;
        left_.erase(std::remove_if(left_.begin(), left_.end(), [&](const Left& l) { return l.a == a_ && l.b == b_; }), left_.end());
        if (left_.size() >= 32) left_.erase(left_.begin());
        left_.push_back({a_, b_, set_ || sinceHeld_ < 0.5});
        a_ = b_ = 0;
    }

private:
    struct Left {
        uint64_t a, b;
        bool on;
    };
    std::vector<Left> left_;
    uint64_t a_ = 0, b_ = 0;
    bool set_ = false, held_ = false;
    double moving_ = 0, sinceHeld_ = 1;
};

// What opens the settings panel: Windows key codes, and Kerosene's KEROSENE_MOD_* and KEROSENE_PAD_* bits.
constexpr int kDefaultKey = 0x23, kDefaultPad = 0x0084;  // End; right stick click + d-pad left

// Whether the two buttons were pressed just now. With one of the d-pad and one that isn't, the d-pad one comes last (or both at once):
// the other way round belongs to the game, as Left and then the right stick click, which turns the page of the car's info in slow motion.
constexpr bool pressedTogether(uint32_t two, uint32_t now, uint32_t was) {
    const uint32_t dpad = two & 0xF, other = two & ~0xFu;
    return two && (now & two) == two && (was & two) != two && !(dpad && other && (was & dpad));
}
// The right stick click is the one button that only looks behind. RB covers and fires from the car, LB is the weapon wheel,
// the left stick click the horn and nitrous, and the others drive, fight or open something (VODKA's own descriptions).
// Not Esc, Enter or the arrows, which the panel uses, nor the mouse's buttons or Shift, Ctrl, Alt and Windows alone.
inline bool usableKey(int vk) {
    return vk >= 8 && vk < 255 && vk != 13 && vk != 27 && !(vk >= 16 && vk <= 18) && !(vk >= 37 && vk <= 40) && vk != 91 && vk != 92 && !(vk >= 160 && vk <= 165);
}
// D-pad, A, B, LB and RB: what the panel itself is moved with.
constexpr int kPanelButtons = 0x330F;
inline bool twoButtons(int pad) { return std::bitset<32>(static_cast<unsigned>(pad)).count() == 2; }

constexpr int kScaleMin = 50, kScaleMax = 150, kPosMax = 20000;

enum class Style { Neon, Classic, Watch, Muscle, Yacht, Pilot, Heli, Rental, RentalWide, Superbike, Streetbike, Trackbike, Fruit };
constexpr int kStyles = 13;
inline constexpr const char* kStyleNames[kStyles] = {"The Digital Vice", "The Mechanical Vice", "The Watch Vice", "The Classic Vice", "The Yacht Vice", "The Pilot Vice", "The Heli Vice", "The Rental Vice", "The Wide Rental Vice", "The Superbike Vice", "The Street Vice", "The Track Vice", "The iFruit Vice"};  // as the player sees them
inline constexpr const char* kStyleKeys[kStyles] = {"neon", "classic", "watch", "muscle", "yacht", "pilot", "heli", "rental", "rentalwide", "superbike", "streetbike", "trackbike", "ifruit"};  // in config.ini. "classic" was taken by The Mechanical Vice before The Classic Vice came

// Each kind of vehicle can have a style of its own. A new one: its name here, its line in kindOf and, if the player is to choose for it, nothing more.
enum class Kind { Car, Bike, Boat, Plane, Heli, Scooter, Bicycle, Canoe };  // Scooter: the electric one for rent all over the city, known by its model
constexpr int kKinds = 8;
inline constexpr const char* kKindNames[kKinds] = {"Cars", "Motorcycles", "Boats", "Planes", "Helicopters", "Rental scooters", "Bicycles", "Canoes and kayaks"};
inline constexpr const char* kOne[kKinds] = {"Car", "Motorcycle", "Boat", "Plane", "Helicopter", "Rental scooter", "Bicycle", "Canoe or kayak"};
inline constexpr const char* kKindKeys[kKinds] = {"styleCar", "styleMotorcycle", "styleBoat", "stylePlane", "styleHelicopter", "styleScooter", "styleBicycle", "styleCanoe"};
constexpr bool onRoad(Kind k) { return k == Kind::Car || k == Kind::Bike || k == Kind::Scooter || k == Kind::Bicycle; }
constexpr bool isCraft(Kind k) { return k == Kind::Boat || k == Kind::Plane || k == Kind::Heli; }  // their use is counted in hours, and where they point matters
constexpr bool byHand(Kind k) { return k == Kind::Bicycle || k == Kind::Canoe; }  // no engine: one small gauge for both, and nothing else (the player's rule)
constexpr bool ownOnly(Kind k) { return k == Kind::Scooter || byHand(k); }  // no style but its own
// The Watch Vice and The Classic Vice are made after cars': not for boats, planes and helicopters (the player's rule). Those have
// one each of their own. The Digital Vice and The Mechanical Vice are for all but the rental scooter, which has two displays that are
// only its own, and nothing else (the player's rule too).
constexpr bool fits(Style s, Kind k) {
    if (s == Style::Fruit || byHand(k)) return s == Style::Fruit && byHand(k);
    if (s == Style::Rental || s == Style::RentalWide || k == Kind::Scooter) return k == Kind::Scooter && (s == Style::Rental || s == Style::RentalWide);
    switch (s) {
    case Style::Watch: case Style::Muscle: return onRoad(k);
    case Style::Yacht: return k == Kind::Boat;
    case Style::Pilot: return k == Kind::Plane;
    case Style::Heli: return k == Kind::Heli;
    case Style::Superbike: case Style::Streetbike: case Style::Trackbike: return k == Kind::Bike;
    default: return true;
    }
}
constexpr bool everyday(Style s) { return fits(s, Kind::Car); }  // it can be the normal one
constexpr Style fitting(Style s, Kind k) { return fits(s, k) ? s : k == Kind::Scooter ? Style::Rental : byHand(k) ? Style::Fruit : Style::Neon; }
constexpr int kNoneOwn = -1;  // the normal style
constexpr uint64_t kCityScooter = 0x8EA8FC103C513F9Aull;  // eboost, the Shift-E Fan-E
// From the game's own number for it: 0 car, 1 plane, 2 quad bike, 5 helicopter, 6 airship, 7 motorcycle, 8 bicycle, 9 boat, 10 canoe, 12 train.
constexpr Kind kindOf(int type) {
    return type == 7 ? Kind::Bike : type == 8 ? Kind::Bicycle : type == 9 ? Kind::Boat : type == 10 ? Kind::Canoe : type == 1 || type == 6 ? Kind::Plane : type == 5 ? Kind::Heli : Kind::Car;
}

// What can be taken off a dial. The speedometer itself stays: to hide everything there is `show`.
enum Gauges { Tach = 1, FuelGauge = 2, NosGauge = 4, EngineGauge = 8 };
constexpr int kGaugeKinds = 4;
inline constexpr const char* kGaugeNames[kGaugeKinds] = {"Tachometer", "Fuel gauge", "Nitrous gauge", "Engine gauge"};
inline constexpr const char* kHiddenKeys[kStyles] = {"hiddenNeon", "hiddenClassic", "hiddenWatch", "hiddenMuscle", "hiddenYacht", "hiddenPilot", "hiddenHeli", "hiddenRental", "hiddenRentalWide", "hiddenSuperbike", "hiddenStreetbike", "hiddenTrackbike", "hiddenFruit"};
constexpr int gaugesOf(Style s, Kind k = Kind::Car) {
    // Off the road these two show other things: no nitrous, revs only in a boat, and the engine's health in a helicopter
    if ((s == Style::Neon || s == Style::Classic) && !onRoad(k)) return FuelGauge | (k == Kind::Boat ? Tach : k == Kind::Heli ? EngineGauge : 0);
    return s == Style::Fruit ? 0 : s >= Style::Superbike ? Tach | FuelGauge : s >= Style::Rental ? 0 : s == Style::Yacht ? Tach | FuelGauge : s == Style::Pilot ? FuelGauge : s == Style::Heli ? FuelGauge | EngineGauge : Tach | FuelGauge | NosGauge | (s == Style::Watch ? EngineGauge : 0);
}
// The colours that show on a style, a bit each. The gear is only on the road.
constexpr int colorsOf(Style s, bool road) {
    const auto bits = [](std::initializer_list<ColorId> ids) { int all = 0; for (const ColorId id : ids) all |= 1 << id; return all; };
    const int gear = road ? bits({GearBack, GearText, NosBar}) : 0;
    switch (s) {
    case Style::Neon: return bits({Housing, SpeedText, ArcLow, ArcMid, ArcHigh, FuelBar, OdoText}) | gear;
    case Style::Yacht: return bits({SpeedText, ArcHigh, OdoText});
    case Style::Pilot: return bits({SpeedText, FuelBar, OdoText});
    case Style::Heli: case Style::Rental: case Style::RentalWide: return bits({SpeedText});
    case Style::Superbike: case Style::Streetbike: case Style::Trackbike: return bits({Housing, SpeedText, ArcLow, ArcMid, ArcHigh, GearBack, GearText, FuelBar, OdoText});
    case Style::Fruit: return bits({Housing, SpeedText, ArcLow, OdoText});
    default: return bits({SpeedText, ArcHigh, FuelBar, OdoText}) | gear;
    }
}

// The Mechanical Vice has other dials in a boat, a plane and a helicopter: each of those has a place of its own, after the styles'.
constexpr int kSlots = kStyles + 3;
constexpr size_t slotOf(Style s, Kind k) { return s == Style::Classic && isCraft(k) ? static_cast<size_t>(kStyles) + static_cast<size_t>(k) - static_cast<size_t>(Kind::Boat) : static_cast<size_t>(s); }

// Where a style's gauges are and how big. Each style has its own.
struct Layout {
    bool set = false;  // FALSE: that style hasn't been on the screen yet. It starts where the one before it was
    Anchor anchor = Anchor::BottomRight;
    int x = 0, y = 0;
    bool apart = false;
    int revsX = 0, revsY = 0, infoX = -1, infoY = -1, scale = 100;
    bool operator==(const Layout& o) const {
        return set == o.set && anchor == o.anchor && x == o.x && y == o.y && apart == o.apart && revsX == o.revsX && revsY == o.revsY && infoX == o.infoX && infoY == o.infoY && scale == o.scale;
    }
};

struct Config {
    Unit unit = Unit::Mph;
    Style style = Style::Neon;  // the normal one: everywhere without one of its own
    std::array<int, kKinds> own = {kNoneOwn, kNoneOwn, kNoneOwn, kNoneOwn, kNoneOwn, kNoneOwn, kNoneOwn, kNoneOwn};  // of a whole kind
    Kind kind = Kind::Car;  // what the player is in now. Not saved
    bool afoot = false;  // in nothing: the normal style. Not saved
    int ride = kNoneOwn;  // the style the player set for this very model, or none. Not saved here (see RideStyles)
    std::array<Layout, kSlots> layouts{};  // of the styles that aren't on the screen; the fields below are of the one that is
    std::array<int, kStyles> hidden{};  // of each style: the gauges taken off
    bool show = true;
    int opacity = 50, opacityClassic = 100, opacityWatch = 100, opacityMuscle = 100;
    std::array<int, 9> opacityCraft = {100, 100, 62, 100, 100, 100, 100, 100, 100};  // from The Yacht Vice on
    // All of the background, a style each (opacityOf)
    Anchor anchor = Anchor::BottomRight;
    int x = 0, y = 0;  // used while anchor is Custom; clamped to the window when read (see place)
    bool apart = false;  // Classic: each gauge at its own place, the speedometer at x, y and the rev counter at revsX, revsY
    int revsX = 0, revsY = 0;
    int infoX = -1, infoY = -1;  // Watch: its third gauge; -1: beside the speedometer
    int scale = 100;
    Colors colors = kDefaultColors;
    int openKey = kDefaultKey, openMods = 0, openPad = kDefaultPad;  // 0: none
    bool padShortcut = true;  // FALSE: openPad does nothing
    bool bound = false;       // the three above are this mod's own: 1.0 left the key to Kerosene
    bool keyNotice = false;

    Style styleOf(Kind k) const {
        const int s = own[static_cast<size_t>(k)];
        return fitting(s >= 0 && s < kStyles ? static_cast<Style>(s) : style, k);
    }
    Style look() const { return ride >= 0 && ride < kStyles ? fitting(static_cast<Style>(ride), kind) : afoot ? style : styleOf(kind); }  // the one on the screen
    Kind in() const { return afoot ? Kind::Car : kind; }  // on foot: as in a car
    size_t slot() const { return slotOf(look(), in()); }
    int gauges() const { return gaugesOf(look(), in()); }
    bool has(int gauge) const { return (gauges() & ~hidden[static_cast<size_t>(look())] & gauge) != 0; }
};

inline bool operator==(const Config& a, const Config& b) {
    return a.unit == b.unit && a.style == b.style && a.own == b.own && a.kind == b.kind && a.afoot == b.afoot && a.ride == b.ride && a.layouts == b.layouts && a.hidden == b.hidden && a.opacityMuscle == b.opacityMuscle && a.opacityCraft == b.opacityCraft && a.show == b.show && a.opacity == b.opacity && a.opacityClassic == b.opacityClassic && a.opacityWatch == b.opacityWatch && a.anchor == b.anchor && a.x == b.x && a.y == b.y && a.apart == b.apart && a.revsX == b.revsX && a.infoX == b.infoX && a.infoY == b.infoY && a.revsY == b.revsY &&
           a.scale == b.scale && a.colors == b.colors && a.openKey == b.openKey && a.openMods == b.openMods && a.openPad == b.openPad &&
           a.padShortcut == b.padShortcut && a.bound == b.bound && a.keyNotice == b.keyNotice;
}

inline int& opacityOf(Config& c) {
    const Style s = c.look();
    if (s >= Style::Yacht) return c.opacityCraft[static_cast<size_t>(s) - static_cast<size_t>(Style::Yacht)];
    return s == Style::Classic ? c.opacityClassic : s == Style::Watch ? c.opacityWatch : s == Style::Muscle ? c.opacityMuscle : c.opacity;
}
inline bool road(const Config& c) { return c.afoot || onRoad(c.kind); }  // on foot: as in a car
inline Unit unitOf(const Config& c) { return road(c) ? c.unit : Unit::Knots; }  // the one on the screen
inline int opacityOf(const Config& c) { return opacityOf(const_cast<Config&>(c)); }

inline Layout layoutOf(const Config& c) { return {true, c.anchor, c.x, c.y, c.apart, c.revsX, c.revsY, c.infoX, c.infoY, c.scale}; }
inline void useLayout(Config& c, const Layout& l) {
    c.anchor = l.anchor, c.x = l.x, c.y = l.y, c.apart = l.apart, c.revsX = l.revsX, c.revsY = l.revsY, c.infoX = l.infoX, c.infoY = l.infoY, c.scale = l.scale;
}

// Colours, opacity, size, place and every gauge back, of every style; the unit, the styles and the show switch stay.
inline void resetLook(Config& c) {
    const Config fresh;
    c.colors = fresh.colors;
    c.opacity = fresh.opacity, c.opacityClassic = fresh.opacityClassic, c.opacityWatch = fresh.opacityWatch, c.opacityMuscle = fresh.opacityMuscle, c.opacityCraft = fresh.opacityCraft;
    c.hidden = fresh.hidden;
    c.layouts = fresh.layouts;
    c.scale = fresh.scale;
    c.anchor = fresh.anchor, c.apart = false;
}

// The whole text must be one number ("50", "50.5"). Out of range is clamped by the caller.
inline bool parseNumber(std::string_view text, double& out) {
    text = trim(text);
    double v = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
    if (text.empty() || r.ec != std::errc{} || r.ptr != text.data() + text.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

// Calls fn(key, value) for each "key = value" line. Comments, sections and broken lines are skipped.
template <typename Fn>
inline void eachSetting(std::string_view text, Fn fn) {
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string_view line = trim(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const size_t eq = line.find('=');
        if (line.empty() || line.front() == ';' || line.front() == '[' || eq == std::string_view::npos) continue;
        fn(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
}

// "br, 1549, 718, 0, 0, 0, -1, -1, 100": anchor, x, y, apart, revs x y, info x y, scale.
inline constexpr const char* kLayoutKeys[kSlots] = {"placeNeon", "placeClassic", "placeWatch", "placeMuscle", "placeYacht", "placePilot", "placeHeli", "placeRental", "placeRentalWide", "placeSuperbike", "placeStreetbike", "placeTrackbike", "placeFruit", "placeClassicBoat", "placeClassicPlane", "placeClassicHeli"};
inline constexpr const char* kCraftKeys[9] = {"opacityYacht", "opacityPilot", "opacityHeli", "opacityRental", "opacityRentalWide", "opacitySuperbike", "opacityStreetbike", "opacityTrackbike", "opacityFruit"};
inline bool parseLayout(std::string_view text, Layout& out) {
    Layout l;
    size_t comma = text.find(',');
    const std::string_view name = trim(text.substr(0, comma));
    for (int i = 0; i < 4; i++)
        if (name == kAnchorKeys[i]) l.anchor = static_cast<Anchor>(i), l.set = true;
    int n[8] = {}, count = 0;
    while (l.set && comma != std::string_view::npos && count < 8) {
        text.remove_prefix(comma + 1), comma = text.find(',');
        double v = 0;
        if (!parseNumber(text.substr(0, comma), v)) return false;
        n[count++] = static_cast<int>(std::lround(std::clamp(v, -1.0, static_cast<double>(kPosMax))));
    }
    if (count != 8 || comma != std::string_view::npos) return false;
    l.x = std::max(0, n[0]), l.y = std::max(0, n[1]), l.apart = n[2] == 1 && l.anchor == Anchor::Custom, l.revsX = std::max(0, n[3]), l.revsY = std::max(0, n[4]);
    l.infoX = n[5], l.infoY = n[6], l.scale = std::clamp(n[7], kScaleMin, kScaleMax);
    out = l;
    return true;
}

// The styles chosen for one model only: "ride0x0123456789ABCDEF=watch", in config.ini too.
class RideStyles {
public:
    int find(uint64_t model) const {
        const auto at = styles_.find(model);
        return !model || at == styles_.end() ? kNoneOwn : at->second;
    }
    bool put(uint64_t model, int style) {  // kNoneOwn: none. FALSE: no room
        if (!model) return false;
        if (style < 0 || style >= kStyles) return styles_.erase(model), true;
        if (styles_.size() >= kMost && !styles_.count(model)) return false;
        return styles_[model] = style, true;
    }
    void parse(std::string_view text) {
        styles_.clear();
        eachSetting(text, [&](std::string_view key, std::string_view value) {
            uint64_t model = 0;
            if (key.size() != 22 || key.substr(0, 6) != "ride0x") return;
            const auto r = std::from_chars(key.data() + 6, key.data() + 22, model, 16);
            if (r.ec != std::errc{} || r.ptr != key.data() + 22) return;
            for (int i = 0; i < kStyles; i++)
                if (value == kStyleKeys[i]) put(model, i);
        });
    }
    std::string text() const {
        std::string s;
        for (const auto& [model, style] : styles_) {
            char line[64];
            snprintf(line, sizeof line, "ride0x%016llX=%s\r\n", static_cast<unsigned long long>(model), kStyleKeys[style]);
            s += line;
        }
        return s;
    }

private:
    static constexpr size_t kMost = 1000;  // 32 KB: with the rest, well under what is read back
    std::map<uint64_t, int> styles_;
};

// Copies only known, valid values into a default Config: a damaged file can't break the dial.
// Returns how many settings it understood; 0 means this isn't a settings file (use the backup).
inline int parseConfig(std::string_view text, Config& out) {
    Config c;
    int good = 0;
    bool hasStyle = false;
    eachSetting(text, [&](std::string_view key, std::string_view value) {
        const auto whole = [&](int& field, int lo, int hi) {
            double v = 0;
            if (!parseNumber(value, v)) return;
            field = static_cast<int>(std::lround(std::clamp(v, static_cast<double>(lo), static_cast<double>(hi))));
            good++;
        };
        const auto flag = [&](bool& field) {
            if (value != "0" && value != "1") return;
            field = value == "1";
            good++;
        };
        if (key == "unit") {
            if (value == "mph" || value == "kph") c.unit = value == "kph" ? Unit::Kph : Unit::Mph, good++;
        } else if (key == "style") {
            hasStyle = true;
            for (int i = 0; i < kStyles; i++)
                if (value == kStyleKeys[i] && everyday(static_cast<Style>(i))) c.style = static_cast<Style>(i), good++;
        } else if (key == "show") flag(c.show);
        else if (key == "openKey") whole(c.openKey, 0, 254);
        else if (key == "openMods") whole(c.openMods, 0, 7);
        else if (key == "openPad") whole(c.openPad, 0, 0xFFFF);
        else if (key == "controllerShortcut") flag(c.padShortcut);
        else if (key == "bound") flag(c.bound);
        else if (key == "keyNotice") flag(c.keyNotice);
        else if (key == "opacity") whole(c.opacity, 0, 100);
        else if (key == "opacityClassic") whole(c.opacityClassic, 0, 100);
        else if (key == "opacityWatch") whole(c.opacityWatch, 0, 100);
        else if (key == "opacityMuscle") whole(c.opacityMuscle, 0, 100);
        else if (key == "scale") whole(c.scale, kScaleMin, kScaleMax);
        else if (key == "x") whole(c.x, 0, kPosMax);
        else if (key == "y") whole(c.y, 0, kPosMax);
        else if (key == "apart") flag(c.apart);
        else if (key == "revsX") whole(c.revsX, 0, kPosMax);
        else if (key == "infoX") whole(c.infoX, -1, kPosMax);
        else if (key == "infoY") whole(c.infoY, -1, kPosMax);
        else if (key == "revsY") whole(c.revsY, 0, kPosMax);
        else if (key == "anchor") {
            for (int i = 0; i < 4; i++)
                if (value == kAnchorKeys[i]) c.anchor = static_cast<Anchor>(i), good++;
        } else {
            for (int i = 0; i < ColorCount; i++)
                if (key == kColorKeys[i] && parseHex(value, c.colors[static_cast<size_t>(i)])) good++;
            for (size_t i = 0; i < kStyles; i++)
                if (key == kHiddenKeys[i]) whole(c.hidden[i], 0, 15);
            for (size_t i = 0; i < kSlots; i++)
                if (key == kLayoutKeys[i] && parseLayout(value, c.layouts[i])) good++;
            for (size_t i = 0; i < std::size(kCraftKeys); i++)
                if (key == kCraftKeys[i]) whole(c.opacityCraft[i], 0, 100);
            for (size_t k = 0; k < kKinds; k++) {
                if (key != kKindKeys[k]) continue;
                if (value == "normal" || value == "cars") good++;  // "cars": from older versions
                for (int i = 0; i < kStyles; i++)
                    if (value == kStyleKeys[i] && fits(static_cast<Style>(i), static_cast<Kind>(k))) c.own[k] = i, good++;
            }
        }
    });
    // Until 1.6 the gear was white unless chosen: that white wasn't a choice
    if (!hasStyle && c.colors[GearText] == 0xFFFFFF) c.colors[GearText] = kDefaultColors[GearText];
    if (c.anchor != Anchor::Custom) c.apart = false;
    if (c.openKey && !usableKey(c.openKey)) c.openKey = kDefaultKey, c.openMods = 0;
    if (c.openPad && !twoButtons(c.openPad)) c.openPad = kDefaultPad;
    out = c;
    return good;
}

inline std::string writeConfig(const Config& c) {
    std::string s = "; Vice Speedometer settings. Change them in the game: End, or F4 > Addons > Vice Speedometer.\r\n";
    const auto line = [&s](const char* key, const std::string& value) { s += std::string(key) + "=" + value + "\r\n"; };
    line("unit", c.unit == Unit::Kph ? "kph" : "mph");
    line("style", kStyleKeys[static_cast<size_t>(c.style)]);
    for (size_t k = 0; k < kKinds; k++) line(kKindKeys[k], c.own[k] < 0 || c.own[k] >= kStyles ? "normal" : kStyleKeys[c.own[k]]);
    for (size_t i = 0; i < kStyles; i++) line(kHiddenKeys[i], std::to_string(c.hidden[i]));
    line("show", c.show ? "1" : "0");
    line("opacity", std::to_string(c.opacity));
    line("opacityClassic", std::to_string(c.opacityClassic));
    line("opacityWatch", std::to_string(c.opacityWatch));
    line("opacityMuscle", std::to_string(c.opacityMuscle));
    for (size_t i = 0; i < std::size(kCraftKeys); i++) line(kCraftKeys[i], std::to_string(c.opacityCraft[i]));
    line("anchor", kAnchorKeys[static_cast<int>(c.anchor)]);
    line("x", std::to_string(c.x));
    line("y", std::to_string(c.y));
    line("apart", c.apart ? "1" : "0");
    line("revsX", std::to_string(c.revsX));
    line("infoX", std::to_string(c.infoX));
    line("infoY", std::to_string(c.infoY));
    line("revsY", std::to_string(c.revsY));
    line("scale", std::to_string(c.scale));
    // The place above is of the cars' style, as it always was; here are the others'
    for (size_t i = 0; i < kSlots; i++) {
        const Layout& l = c.layouts[i];
        if (!l.set || i == static_cast<size_t>(c.style)) continue;
        std::string s2 = kAnchorKeys[static_cast<int>(l.anchor)];
        for (const int n : {l.x, l.y, static_cast<int>(l.apart), l.revsX, l.revsY, l.infoX, l.infoY, l.scale}) s2 += ", " + std::to_string(n);
        line(kLayoutKeys[i], s2);
    }
    for (int i = 0; i < ColorCount; i++) line(kColorKeys[i], hexText(c.colors[static_cast<size_t>(i)]));
    line("openKey", std::to_string(c.openKey));
    line("openMods", std::to_string(c.openMods));
    line("openPad", std::to_string(c.openPad));
    line("controllerShortcut", c.padShortcut ? "1" : "0");
    line("bound", c.bound ? "1" : "0");
    line("keyNotice", c.keyNotice ? "1" : "0");
    return s;
}

inline bool parseOdometer(std::string_view text, double& metres) {
    bool good = false;
    eachSetting(text, [&](std::string_view key, std::string_view value) {
        double v = 0;
        if (key == "metres" && parseNumber(value, v) && inRange(v, 0, 1e12)) metres = v, good = true;
    });
    return good;
}

inline std::string writeOdometer(double metres) {
    char out[64];
    snprintf(out, sizeof out, "metres=%.2f\r\n", metres);
    return out;
}

// ---------- Placement ----------
constexpr float kDialW = 340, kDialH = 330, kGaugesW = 522, kMargin = 32, kWindowH = 1080;

struct Place {
    int x = 0, y = 0, maxX = 0, maxY = 0;
    float scale = 1, w = kDialW, h = kDialH;  // w, h: as big as it is shown
};

// The looks with needles are made of round gauges that can go apart. Each one's box in the whole's.
enum class Part { Both, Speed, Revs, Info };  // Both: all of them. Info: fuel, distance and lamps, Watch only
struct Box {
    float x, y, w, h;
};
constexpr float kSpeedX = 208, kSpeedW = 314, kRevsX = 2, kRevsW = 219;
constexpr Box boxOf(Style style, Part part, Kind kind = Kind::Car) {
    if (style == Style::Classic && kind == Kind::Plane) return {0, 0, 446, 346};  // six dials, all one piece
    if (style == Style::Classic && part == Part::Info) return {61.5f, 6.5f, 99.5f, 99.5f};  // the fuel dial of boats and helicopters
    if (style == Style::Muscle) return part == Part::Speed ? Box{242, 4, 304, 304} : part == Part::Revs ? Box{2, 68, 240, 240} : Box{0, 0, 548, 312};
    if (style == Style::Watch) return part == Part::Speed ? Box{139, 2, 312, 294} : part == Part::Revs ? Box{2, 49, 231, 231} : part == Part::Info ? Box{357, 49, 231, 231} : Box{0, 0, 590, 300};
    if (style == Style::Classic) return part == Part::Speed ? Box{kSpeedX, 13.5f, kSpeedW, kSpeedW} : part == Part::Revs ? Box{kRevsX, 108.5f, kRevsW, kRevsW} : Box{0, 0, kGaugesW, kDialH};
    if (style == Style::Yacht) return {0, 0, 500, 278};
    if (style == Style::Pilot) return {0, 0, 404, 302};
    if (style == Style::Heli) return {0, 0, 404, 310};
    if (style == Style::Rental) return {0, 0, 264, 264};
    if (style == Style::RentalWide) return {0, 0, 300, 172};
    if (style == Style::Fruit) return {0, 0, 178, 186};
    if (style >= Style::Superbike) return {0, 0, 408, 292};
    return {0, 0, kDialW, kDialH};
}
constexpr int partsOf(Style style, Kind kind = Kind::Car) { return style == Style::Classic && !onRoad(kind) ? kind == Kind::Plane ? 1 : 3 : style == Style::Watch ? 3 : style == Style::Classic || style == Style::Muscle ? 2 : 1; }
// Is this gauge on the screen? A gauge goes when nothing that is on it is left.
constexpr bool hasPart(Style style, int hidden, Part part, Kind kind = Kind::Car) {
    const int left = gaugesOf(style, kind) & ~hidden;
    if (static_cast<int>(part) > partsOf(style, kind) || partsOf(style, kind) == 1) return part == Part::Both;
    return part == Part::Revs ? (left & Tach) != 0 || kind == Kind::Heli : part == Part::Info ? (left & FuelGauge) != 0 : true;
}
inline int hiddenOf(const Config& c) { return c.hidden[static_cast<size_t>(c.look())]; }
inline bool hasPart(const Config& c, Part part) { return hasPart(c.look(), hiddenOf(c), part, c.in()); }
inline int partsOf(const Config& c) { return 1 + hasPart(c, Part::Revs) + hasPart(c, Part::Info); }
// Apart, and more than one left to be apart
inline bool separate(const Config& c) { return c.apart && partsOf(c) > 1; }
// Round the gauges that are left.
constexpr Box wholeOf(Style style, int hidden, Kind kind = Kind::Car) {
    const Box all = boxOf(style, Part::Both, kind);
    const int parts = partsOf(style, kind);
    if (parts == 1 || (hasPart(style, hidden, Part::Revs, kind) && (parts < 3 || hasPart(style, hidden, Part::Info, kind)))) return all;
    Box b = boxOf(style, Part::Speed, kind);
    for (const Part part : {Part::Revs, Part::Info}) {
        if (!hasPart(style, hidden, part, kind)) continue;
        const Box o = boxOf(style, part, kind);
        const float x = std::min(b.x, o.x), y = std::min(b.y, o.y), r = std::max(b.x + b.w, o.x + o.w), d = std::max(b.y + b.h, o.y + o.h);
        b = {x, y, r - x, d - y};
    }
    return b;
}
inline Box partBox(Style style, int hidden, Part part, Kind kind = Kind::Car) { return part == Part::Both ? wholeOf(style, hidden, kind) : boxOf(style, part, kind); }
// Puts p, of that size, as near to x, y as the window allows.
inline void putAt(Place& p, float width, float w, float h, float x, float y) {
    p.w = w, p.h = h;
    p.maxX = static_cast<int>(std::floor(std::max(0.0f, width - w)));
    p.maxY = static_cast<int>(std::floor(std::max(0.0f, kWindowH - h)));
    p.x = std::clamp(static_cast<int>(std::lround(x)), 0, p.maxX);
    p.y = std::clamp(static_cast<int>(std::lround(y)), 0, p.maxY);
}

// Where the dial goes in a window `width` x 1080 units. Always inside it. With the gauges apart, the speedometer's place.
inline Place place(const Config& c, float width) {
    if (!std::isfinite(width) || width < 1) width = 1920;
    Place p;
    // In a narrow window it shrinks to fit
    const Box all = wholeOf(c.look(), hiddenOf(c), c.in()), one = boxOf(c.look(), Part::Speed, c.in());
    p.scale = std::min(static_cast<float>(std::clamp(c.scale, kScaleMin, kScaleMax)) / 100.0f, std::max(0.2f, width / all.w));
    p.w = all.w * p.scale, p.h = all.h * p.scale;
    if (separate(c)) return putAt(p, width, one.w * p.scale, one.h * p.scale, static_cast<float>(c.x), static_cast<float>(c.y)), p;
    const float roomX = std::max(0.0f, width - p.w), roomY = std::max(0.0f, kWindowH - p.h);
    float x = static_cast<float>(c.x), y = static_cast<float>(c.y);
    if (c.anchor != Anchor::Custom) {
        x = c.anchor == Anchor::BottomLeft ? kMargin : c.anchor == Anchor::BottomCenter ? roomX / 2 : roomX - kMargin;
        y = roomY - kMargin;
    }
    putAt(p, width, p.w, p.h, x, y);
    return p;
}
// A moved dial that grows, shrinks or changes its look does it round its middle.
inline void keepMiddle(Config& c, const Place& was, float width) {
    if (c.anchor != Anchor::Custom) return;
    const Place now = place(c, width);
    c.x = std::max(0, static_cast<int>(std::lround(static_cast<float>(was.x) + (was.w - now.w) / 2)));
    c.y = std::max(0, static_cast<int>(std::lround(static_cast<float>(was.y) + (was.h - now.h) / 2)));
    const Place in = place(c, width);
    c.x = in.x, c.y = in.y;
}
// One of the gauges, together or apart.
inline Place gaugePlace(const Config& c, float width, Part part) {
    if (!std::isfinite(width) || width < 1) width = 1920;
    Place p = place(c, width);
    if (part == Part::Both || (separate(c) && part == Part::Speed)) return p;
    const Box box = boxOf(c.look(), part, c.in()), from = separate(c) ? boxOf(c.look(), Part::Speed, c.in()) : wholeOf(c.look(), hiddenOf(c), c.in());
    float x = static_cast<float>(p.x) + (box.x - from.x) * p.scale, y = static_cast<float>(p.y) + (box.y - from.y) * p.scale;
    if (separate(c) && part == Part::Revs) x = static_cast<float>(c.revsX), y = static_cast<float>(c.revsY);
    if (separate(c) && part == Part::Info && c.infoX >= 0 && c.infoY >= 0) x = static_cast<float>(c.infoX), y = static_cast<float>(c.infoY);
    putAt(p, width, box.w * p.scale, box.h * p.scale, x, y);
    return p;
}

// ---------- What a text or a call covers ----------
// Seen in the game on 2026-12-28 at 1920 x 1080: what the phone shows while it's away (texts, calls, news), at the bottom
// right with its button beside it. A long text grows upwards.
inline Box noticeBox(float width) {
    if (!std::isfinite(width) || width < 1) width = 1920;
    return {std::max(0.0f, width - 500), 800, 470, 260};
}
// Is any gauge on the screen in the way of it? The boxes are a little larger than what is drawn: touching isn't covering.
inline bool covers(const Config& c, float width) {
    const Box s = noticeBox(width);
    const auto in = [&](Part part) {
        const Place p = gaugePlace(c, width, part);
        const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
        return x + p.w > s.x && x < s.x + s.w && y + p.h > s.y && y < s.y + s.h;
    };
    if (!separate(c)) return in(Part::Both);
    return in(Part::Speed) || (hasPart(c, Part::Revs) && in(Part::Revs)) || (hasPart(c, Part::Info) && in(Part::Info));
}

// How far up the race info has to go to stay clear of the gauges, in units of a window 1080 high. S: its box in its own place. 0: it stays there, because nothing is in its
// way or because there isn't room above: the wanted stars and the money at the top right stay free.
constexpr float kRaceGap = 12, kRaceTop = 150;
inline float raceLift(const Config& c, float width, const Box& s) {
    if (!std::isfinite(s.x) || !std::isfinite(s.y) || !(s.w > 0) || !(s.h > 0)) return 0;
    float up = 0;
    const Part all[] = {separate(c) ? Part::Speed : Part::Both, Part::Revs, Part::Info};
    for (int turn = 0; turn < 3; turn++)  // above one gauge there may be another
        for (const Part part : all) {
            if (part != all[0] && (!separate(c) || !hasPart(c, part == Part::Revs ? Part::Revs : Part::Info))) continue;
            const Place p = gaugePlace(c, width, part);
            const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
            if (x + p.w > s.x && x < s.x + s.w && y + p.h > s.y - up && y < s.y - up + s.h) up = s.y + s.h - y + kRaceGap;
        }
    return s.y - up < kRaceTop ? 0 : up;
}

// ---------- The odometer's wheels ----------
// Six numbers and the tenths. The tenths turn all the time; each of the others turns only while the one after it goes from 9 to 0.
constexpr int kWheels = 7;
struct Wheels {
    bool known = false;
    std::array<int, kWheels> digit{};
    std::array<float, kWheels> turn{};  // 0 to 1: how far to the next number
};
// How far they have turned, in 32nds of a tenth: the dial is drawn again when it changes. -1: not known.
inline int64_t wheelSteps(double metres, Unit unit) {
    if (metres < 0) return -1;
    if (!std::isfinite(metres)) return 0;
    return static_cast<int64_t>(std::floor(std::fmod(metres / oneOf(unit) + 1e-6, 1000000.0) * 320));
}
inline Wheels wheels(double metres, Unit unit) {
    Wheels w;
    const int64_t steps = wheelSteps(metres, unit);
    if (steps < 0) return w;
    w.known = true;
    int64_t left = steps / 32;
    float turn = static_cast<float>(steps % 32) / 32;
    for (size_t i = kWheels; i-- > 0; left /= 10) {
        w.digit[i] = static_cast<int>(left % 10), w.turn[i] = turn;
        if (w.digit[i] != 9) turn = 0;
    }
    return w;
}

// ---------- The gauges ----------
// The end of the speed gauge and its big steps, for a car that goes this fast.
struct SpeedScale {
    int end, step;
};
inline SpeedScale speedScale(float topMph, Unit unit) {
    constexpr SpeedScale mph[] = {{80, 10}, {120, 20}, {160, 20}, {200, 20}, {240, 20}, {320, 40}, {400, 40}, {800, 100}};
    constexpr SpeedScale kph[] = {{120, 20}, {180, 20}, {240, 20}, {320, 40}, {400, 40}, {480, 40}, {640, 80}, {1200, 200}};
    const float top = (inRange(topMph, 1, 1e5) ? topMph : 150) * inUnit(unit);
    for (const SpeedScale& s : unit == Unit::Kph ? kph : mph)
        if (top <= static_cast<float>(s.end)) return s;
    return unit == Unit::Kph ? kph[7] : mph[7];
}

// The number's colour: pink on the round dial and white on the gauges, unless the player has chosen one.
inline uint32_t gearColor(Style style, uint32_t chosen) { return style == Style::Classic && chosen == kDefaultColors[GearText] ? 0xFFFFFF : chosen; }

// Digits on a small screen: the chosen colour, unless it can hardly be read on that background.
constexpr uint32_t kScreenInk = 0x1D2417;
inline uint32_t readable(uint32_t ink, uint32_t back) {
    const auto light = [](uint32_t c) { return 0.299f * static_cast<float>(c >> 16 & 0xFF) + 0.587f * static_cast<float>(c >> 8 & 0xFF) + 0.114f * static_cast<float>(c & 0xFF); };
    if (std::fabs(light(ink) - light(back)) >= 80) return ink;
    return light(back) > 110 ? kScreenInk : 0xF1F1EC;
}

// ---------- Gears ----------
constexpr int kReverse = -1, kNeutral = 0, kDefaultGears = 6, kMaxGears = 8;
constexpr float kDefaultTopMph = 172;

// The speed (mph) at which gear g of n gives way to the next, for a vehicle that reaches topMph.
inline float shiftSpeed(int g, int n, float topMph) {
    constexpr float at[] = {0, 1 / 6.0f, 2 / 6.0f, 3 / 6.0f, 4 / 6.0f, 5 / 6.0f, 1};
    constexpr float share[] = {0.08f, 0.221f, 0.360f, 0.523f, 0.686f, 0.849f, 1};
    const float x = std::clamp(static_cast<float>(g) / static_cast<float>(std::max(1, n)), 0.0f, 1.0f);
    for (int i = 1; i < 7; i++)
        if (x <= at[i] + 1e-5f) return topMph * (share[i - 1] + (share[i] - share[i - 1]) * (x - at[i - 1]) / (at[i] - at[i - 1]));
    return topMph;
}

// The game doesn't say the gear: this guesses it from the speed, with room between up and down shifts.
class GearBox {
public:
    void enter(int gears, float topMph) {
        *this = GearBox();
        specs(gears, topMph);
    }
    void specs(int gears, float topMph) {
        n_ = std::clamp(gears, 1, kMaxGears);
        top_ = inRange(topMph, 5, 1000) ? topMph : kDefaultTopMph;
        gear_ = std::min(gear_, n_);
    }
    int gear() const { return gear_; }
    int gears() const { return n_; }
    float topMph() const { return top_; }
    float shiftAt(int g) const { return shiftSpeed(g, n_, top_); }
    bool shifting() const { return shiftLeft_ > 0; }

    // jump: a teleport or a new vehicle, where counting up through the gears would look wrong.
    void update(double dt, float mps, float forward, bool forwardKnown, bool jump) {
        const float mph = mps * kMpsToMph;
        const bool backing = forwardKnown && forward < -0.5f && mps < 15;
        shiftLeft_ = std::max(0.0, shiftLeft_ - dt);
        if (fresh_ || jump || std::fabs(mph - lastMph_) > 30) {
            fresh_ = false;
            lastMph_ = mph;
            stillFor_ = backFor_ = shiftLeft_ = 0;
            sinceShift_ = 1;
            gear_ = mps < 0.5f ? kNeutral : backing ? kReverse : pick(mph);
            return;
        }
        lastMph_ = mph;
        sinceShift_ += dt;
        stillFor_ = mps < 0.5f ? stillFor_ + dt : 0;
        backFor_ = backing ? backFor_ + dt : 0;

        if (stillFor_ >= 0.6) {
            gear_ = kNeutral;
        } else if (gear_ == kReverse) {
            if (!forwardKnown || forward > 0.3f) gear_ = pick(mph);
        } else if (backFor_ >= 0.3) {
            gear_ = kReverse;
        } else if (gear_ == kNeutral) {
            if (mps > 1 && !backing) gear_ = pick(mph);  // backing out: stay in N until it's surely reverse
        } else if (sinceShift_ >= 0.25) {
            if (gear_ < n_ && mph >= shiftAt(gear_)) gear_++, sinceShift_ = 0, shiftLeft_ = 0.16;
            else if (gear_ > 1 && mph < 0.72f * shiftAt(gear_ - 1)) gear_--, sinceShift_ = 0;
        }
    }

private:
    int pick(float mph) const {
        int g = 1;
        while (g < n_ && mph >= shiftAt(g)) g++;
        return g;
    }
    int n_ = kDefaultGears, gear_ = kNeutral;
    float top_ = kDefaultTopMph, lastMph_ = 0;
    double stillFor_ = 0, backFor_ = 0, sinceShift_ = 1, shiftLeft_ = 0;
    bool fresh_ = true;
};

inline const char* gearName(int g) {
    constexpr const char* names[] = {"R", "N", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};  // the memory reads up to 10
    return names[std::clamp(g, -1, 10) + 1];
}

// With Midnight Flub's own automatic the lever comes first (gearlink.h): P, R, N, D1, D2... LEVER 0: no such automatic
inline std::string gearText(int gear, char lever, bool battery) {
    if (lever == 'D') return battery ? "D" : std::string("D") + gearName(std::max(gear, 1));
    if (lever) return std::string(1, lever);
    return battery && gear > 0 ? "D" : gearName(gear);
}

// The panel's key, from Kerosene and from Windows: Kerosene may never hear of it, or hear of it a moment later. One press
// counts once.
class KeyWatch {
public:
    // TRUE the moment it goes down.
    bool update(bool toldDown, bool toldPressed, bool windows) {
        const bool told = toldDown || toldPressed, now = toldDown || windows;
        bool hit = !down_ && (now || toldPressed);
        if (hit && !windows && !told_ && up_ <= 3) hit = false;  // Kerosene's late word of the press just counted
        if (hit) told_ = false;
        told_ = told_ || told;
        up_ = now ? 0 : std::min(up_ + 1, 100);
        down_ = now;
        return hit;
    }
    // TRUE once after a press only Windows told of.
    bool unheard() { return up_ > 3 && !std::exchange(told_, true); }

private:
    bool down_ = true, told_ = true;  // held since before the start: not a press
    int up_ = 0;
};

// ---------- Revs ----------
class RevEstimate {
public:
    float update(double dt, double time, const GearBox& box, float mph, bool engineOn) {
        if (!engineOn) rpm_ = 0;
        else if (box.gear() == kNeutral) rpm_ = 950 + 60 * static_cast<float>(std::sin(time / 0.16));
        else if (box.gear() == kReverse) rpm_ = 1100 + 7300 * std::min(1.0f, mph / 38);
        else if (box.shifting()) rpm_ = std::max(3500.0f, rpm_ - 14000 * static_cast<float>(dt));
        else rpm_ = std::min(8800.0f, 1100 + 7300 * mph / box.shiftAt(box.gear()));
        return rpm_;
    }

private:
    float rpm_ = 0;
};

// The native that may give real revs has a doubtful name: believe it only once it has behaved like revs in this vehicle.
class RevCheck {
public:
    void reset() { *this = RevCheck(); }
    // Proved once, the native is real for every car: another one needs only a running engine, not the swing again.
    void nextCar() {
        const bool proven = proven_;
        reset();
        proven_ = proven;
    }
    bool feed(bool available, float raw, bool engineOn) {
        if (!available || !inRange(raw, 0, 20000)) {
            reset();
            return false;
        }
        if (engineOn && raw > 300) seenRunning_ = true;
        low_ = std::min(low_, raw);
        high_ = std::max(high_, raw);
        if (accepted()) proven_ = true;
        return accepted();
    }
    bool accepted() const { return seenRunning_ && (proven_ || high_ - low_ >= 500); }

private:
    bool seenRunning_ = false, proven_ = false;
    float low_ = 1e9f, high_ = -1e9f;
};

constexpr float kTopMin = 6, kTopMax = 19;  // the last number of the dial, thousands of rpm

// The needle glides between readings, `lag` seconds behind. Both values are thousands of rpm.
inline float glide(float shown, float target, double dt, double lag = 0.055) {
    if (!std::isfinite(target)) target = 0;
    target = std::clamp(target, 0.0f, kTopMax);
    if (!std::isfinite(shown) || shown < 0) return target;
    const float next = shown + (target - shown) * static_cast<float>(1 - std::exp(-std::clamp(dt, 0.0, 0.1) / lag));
    return std::fabs(target - next) < 0.004f ? target : next;
}

// The same for anything else, of any size and sign.
inline float follow(float shown, float target, double dt, double lag) {
    if (!std::isfinite(target)) return 0;
    if (!std::isfinite(shown)) return target;
    return shown + (target - shown) * static_cast<float>(1 - std::exp(-std::clamp(dt, 0.0, 0.1) / lag));
}

// ---------- Fuel ----------
// Percent from the two raw readings, or false when they can't be a tank.
inline bool fuelPercent(float capacity, float level, float& percent) {
    if (!inRange(capacity, 1e-3, 1e5) || !inRange(level, 0, capacity)) return false;
    percent = 100 * level / capacity;
    return true;
}

// How hard an electric car's motor pulls, percent; below 0 it brakes the car and charges the battery. The game has no such
// number: it is worked out from the pedals and the speed, and from how the car speeds up when somebody else drives.
class Motor {
public:
    void newCar() { *this = Motor(); }
    // gas, brake: 0 to 1. forward: m/s along the nose, below 0 backwards. top: the car's highest speed, m/s.
    void update(double dt, bool on, bool driver, float gas, float brake, float forward, float top, bool jump) {
        dt = std::clamp(dt, 0.0, 0.1);
        if (!std::isfinite(forward)) forward = 0;
        const float speed = std::fabs(forward), before = std::exchange(last_, speed);
        if (dt > 0 && !jump) gain_ += ((speed - before) / static_cast<float>(dt) - gain_) * static_cast<float>(1 - std::exp(-dt / 0.25));
        else if (jump) gain_ = 0;
        if (forward < -0.5f) std::swap(gas, brake);  // backwards the pedals change places
        const float roll = std::min(1.0f, speed / 8);  // nothing to win back from a car that hardly moves
        float want = 0;
        charging_ = false;
        if (!on) want = 0;
        else if (!driver) want = gain_ > 0.3f ? 14 * gain_ : gain_ < -0.3f ? 12 * gain_ : speed > 1 ? 12.0f : 0.0f, charging_ = gain_ < -2 && speed > 1;
        else if (brake > 0.05f && (forward > 0.5f || forward < -0.5f)) want = -(30 + 70 * brake) * roll, charging_ = speed > 1;
        else if (gas > 0.05f) want = 100 * gas * std::min(1.0f, 0.5f + 0.5f * speed / std::max(5.0f, 0.3f * top));
        else want = -18 * roll;  // off the pedals
        want = std::clamp(want, -100.0f, 100.0f);
        shown_ += (want - shown_) * static_cast<float>(1 - std::exp(-dt / 0.13));
        if (std::fabs(want - shown_) < 0.1f) shown_ = want;
    }
    float power() const { return shown_; }
    bool charging() const { return charging_; }  // by the brakes

private:
    float shown_ = 0, last_ = 0, gain_ = 0;
    bool charging_ = false;
};

// The charge of an electric car, for when the game doesn't tell. It follows from the car's distance: the same car has the same
// charge later. It only falls while driving, by a full battery in kRange; the next one is there after getting in again.
class Battery {
public:
    void newCar() { from_ = -1; }
    float level(double metres) {
        if (!inRange(metres, 0, 1e12)) return 0;
        if (from_ < 0 || metres < from_ || metres > last_ + 1000) from_ = metres, at_ = 100 - 90 * std::fmod(metres, kRange) / kRange;
        last_ = metres;
        return static_cast<float>(std::max(5.0, at_ - 90 * (metres - from_) / kRange));
    }

private:
    static constexpr double kRange = 60 * kMetresPerMile;
    double from_ = -1, last_ = 0, at_ = 0;
};
// Green, unless the player has chosen a colour for the fuel.
inline uint32_t fuelColor(bool battery, uint32_t chosen) { return battery && chosen == kDefaultColors[FuelBar] ? 0x4BE36A : chosen; }

// ---------- Distance ----------
// What one tick adds, in metres. Speed, not positions, so a teleport adds nothing.
inline double odometerStep(double mps, double dt, bool driving, bool frozen) {
    if (!driving || frozen || !inRange(mps, 0, 300) || !(dt > 0)) return 0;
    return mps * std::min(dt, 0.25);
}

// Boats and aircraft: the time their engine runs. A plane's counts in the air, or near it: as with a switch that the wind closes.
inline double hourStep(Kind kind, double mps, double dt, bool engineOn, bool frozen) {
    if (!engineOn || frozen || !(dt > 0) || (kind == Kind::Plane && !(mps > 15))) return 0;
    return std::min(dt, 0.25);
}

// ---------- Where the nose points ----------
constexpr float kDegrees = 57.29578f, kMetresToFeet = 3.28084f;
// 0 is north, 90 east: the map's y and x.
inline float compass(float x, float y) {
    const float d = std::atan2(x, y) * kDegrees;
    return d < 0 ? d + 360 : d;
}
inline const char* cardinal(float degrees) {
    constexpr const char* names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return names[static_cast<size_t>(std::lround(std::fmod(std::isfinite(degrees) ? degrees + 720 : 0, 360.0f) / 45)) % 8];
}
// 12345 is "12,345"
inline std::string withCommas(long long n) {
    std::string s = std::to_string(n < 0 ? -n : n);
    for (int at = static_cast<int>(s.size()) - 3; at > 0; at -= 3) s.insert(static_cast<size_t>(at), ",");
    return n < 0 ? "-" + s : s;
}
// The hour meter: "1,204.6"
inline std::string hoursText(double seconds) {
    if (!(seconds >= 0) || !std::isfinite(seconds)) return "--.-";
    const long long tenths = static_cast<long long>(std::fmod(seconds / 3600 + 1e-6, 1000000.0) * 10);
    return withCommas(tenths / 10) + "." + std::to_string(tenths % 10);
}

// ---------- Speed: is the native right? ----------
// Compares it with how far the player really moved, over 5 s of steady driving.
class SpeedCheck {
public:
    enum Result { Unsure, Right, Wrong };
    void restart() { time_ = native_ = moved_ = 0, low_ = 1e9, high_ = 0; }
    Result feed(double dt, float native, float measured) {
        if (!inRange(native, 0, 300) || !inRange(measured, 5, 150)) {
            restart();
            return Unsure;
        }
        time_ += dt, native_ += native * dt, moved_ += measured * dt;
        low_ = std::min(low_, static_cast<double>(measured));
        high_ = std::max(high_, static_cast<double>(measured));
        if (high_ > 1.5 * low_) restart();  // not steady
        if (time_ < 5) return Unsure;
        const Result r = std::fabs(native_ - moved_) > 0.25 * moved_ ? Wrong : Right;
        restart();
        return r;
    }

private:
    double time_ = 0, native_ = 0, moved_ = 0, low_ = 1e9, high_ = 0;
};

}  // namespace sp
