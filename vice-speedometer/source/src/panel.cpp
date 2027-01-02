#include "panel.h"

#include <windows.h>

#include "paint.h"

namespace sp::panel {
namespace {

// As the game's own settings: tabs, one row under another, the chosen one white.
constexpr float kW = 460, kH = 600, kTop = 16, kSide = 24, kPad = 22, kInner = kW - 2 * kPad, kRight = kW - kPad - 10;
constexpr float kRowsY = 106, kRowH = 40, kTabY = 54, kTabH = 26, kSlant = 6;
constexpr uint32_t kText = 0xF4EEF7FF, kSoft = 0xDCD0E4FF, kQuiet = 0xB9A9C6FF, kPink = 0xFF86B7FF, kDark = 0x2C2138FF;

// The rows for each kind of vehicle go in the order of Kind, and the ones for the gauges in the order of Gauges.
enum Row { RowClose, RowUnit, RowShow, RowReset, RowForget, RowStyle, RowKind, RowMine, RowGauge, RowPreset = RowGauge + kGaugeKinds, RowPart, RowX, RowY, RowScale, RowOpacity, RowColor, RowKey = RowColor + ColorCount, RowCombo, RowPad, RowCount };
bool isSet(int row) { return row == RowKind || row == RowMine; }  // the style for the whole kind of vehicle, and for this model
bool isGauge(int row) { return row >= RowGauge && row < RowPreset; }
bool isColor(int row) { return row >= RowColor && row < RowKey; }
constexpr struct {
    int first;
    const char* name;
    float w;
} kTabs[] = {{RowUnit, "GENERAL", 71}, {RowStyle, "STYLES", 60}, {RowPreset, "POSITION", 70}, {RowColor, "COLORS", 62}, {RowKey, "CONTROLS", 77}};
constexpr int kTabCount = static_cast<int>(std::size(kTabs));
int tabOf(int row) {
    int tab = 0;
    for (int i = 0; i < kTabCount; i++)
        if (row >= kTabs[i].first) tab = i;
    return tab;
}
int endOf(int tab) { return tab + 1 < kTabCount ? kTabs[tab + 1].first : static_cast<int>(RowCount); }
// On the two with needles the nitrous is on the tachometer, and goes with it.
bool onTach(int row) {
    const Config& c = app.store.config();
    return row - RowGauge == 2 && road(c) && !c.has(Tach) && (c.look() == Style::Classic || c.look() == Style::Muscle);
}
bool onThis(int row) { return (app.store.config().gauges() >> (row - RowGauge) & 1) != 0 && !onTach(row); }
// Every row is always in its place; one that does nothing now is grey, and is passed over (the player's rule).
bool usable(int row) {
    const Config& c = app.store.config();
    if (row == RowUnit) return road(c);
    if (row == RowKind) return !c.afoot && !ownOnly(c.kind);  // those are all alike
    if (row == RowMine) return app.store.canSetRide() && !ownOnly(c.kind);
    if (row == RowPart) return partsOf(c) > 1;
    if (isGauge(row)) return onThis(row);
    if (isColor(row)) return (colorsOf(c.look(), road(c)) >> (row - RowColor) & 1) != 0;
    return true;
}
int order(int row) { return row - kTabs[tabOf(row)].first; }  // from 0
int rowsIn(int tab) { return endOf(tab) - kTabs[tab].first; }
int firstOf(int tab) {
    int row = kTabs[tab].first;
    while (row < endOf(tab) - 1 && !usable(row)) row++;
    return row;
}
int above(int tab) { return tab == tabOf(RowStyle); }  // lines over the first row: which vehicle the player is in
int next(int row, int by) {
    do row = (row + by + RowCount) % RowCount;
    while (!usable(row));
    return row;
}
constexpr const char* kColorNames[ColorCount] = {"Housing background", "Speed text", "RPM arc, low", "RPM arc, mid", "RPM arc, redline",
                                                 "Gear box background", "Gear number", "Fuel gauge", "NOS gauge", "Odometer"};
constexpr float kArrowX = kRight - 38, kBarX = 236, kBarW = 134, kSwatchX = 256, kHexX = 304, kHexW = kRight - kHexX, kPickX = 176, kDefaultX = 356;

// The keys that move round the panel: kept from the game while it's open.
constexpr uint32_t kNavKeys[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE};
constexpr uint32_t kMouseBit = 1u << 31;

// Closed after this long without input. If something hides the whole overlay (VISE does, with Insert), nobody sees the
// panel and Kerosene may still call it on screen: the arrows, Enter and Esc mustn't stay taken for ever.
constexpr double kIdleLimit = 60;
constexpr double kPickLimit = 8;  // waiting for a new key or buttons

enum Drag { NoDrag, DragX, DragY, DragScale, DragOpacity, DragDial };  // the first four in the order of their rows: clickRow reckons with it
static_assert(RowY - RowX == DragY - DragX && RowScale - RowX == DragScale - DragX && RowOpacity - RowX == DragOpacity - DragX);

struct State {
    bool open = false, right = false;
    int focus = RowUnit, preset = 2;
    int typing = -1;  // the colour being typed, or -1
    std::string digits;
    bool bad = false;
    Drag drag = NoDrag;
    Part moving = Part::Both, dragged = Part::Both;  // what the X and Y rows move, and the pointer
    float grabX = 0, grabY = 0, mouseX = -1, mouseY = -1;
    bool locked = false, arrow = false, escCloses = false;
    std::string label;
    double redrawIn = 0, sinceDraw = 0, notShown = 0, idle = 0;
    int notShownTicks = 0;
    float width = 1920;
    // After closing: keys (bits of kNavKeys, and the mouse) still held, blocked until let go.
    uint32_t holding = 0;
    int upTicks = 0;
    double holdLeft = 0, padHoldLeft = 0;
    int padUpTicks = 0;
    // The pad. ignore: held since before the panel opened or the pad came, until let go.
    bool padOn = false, padPrompts = false, padFull = false, padNav = false, stick = false;
    uint32_t padKind = 0, padRaw = 0, padIgnore = ~0u, padHeld = 0, padDir = 0, padHolding = 0;
    float stickX = 0, stickY = 0, moveX = 0, moveY = 0;
    double dirFor = 0, dirIn = 0;
    int confirm = -1;  // the button a second press would do, or -1
    double confirmLeft = 0;
    int editing = -1, part = 0;  // the colour being mixed, or -1; hue, saturation or brightness
    Hsv mix;
    bool mixed = false;
    // Waiting for a new key or buttons. picking None: it's over, waiting for everything to be let go.
    bool listening = false, armed = false;
    Pick picking = Pick::None;
    double pickLeft = 0, armLeft = 0;
    uint32_t pickIgnore = 0, pickHeld = 0, pickSeen = 0;
    std::string note;  // what came of it
    double noteLeft = 0;
    bool padWait = false;  // a d-pad menu was already opening when the panel did: it ends first
    double padWaited = 0;
    bool dpadHolding = false;  // closed, with the d-pad down or its tap on the way: the controls stay taken
    double dpadHeld = 0;
    bool inTick = false, inDraw = false;  // still set when the next one starts: the last one crashed
};
State g;

struct Span {
    float y, h;
};
// Only the rows of the tab on show are anywhere.
Span span(int row) {
    if (row == RowClose) return {14, 32};
    const int tab = tabOf(row);
    if (tab != tabOf(g.focus)) return {-1000, 0};
    return {kRowsY + kRowH * static_cast<float>(order(row) + above(tab)), kRowH};
}
float tabX(int tab) {
    float x = kPad + (g.padPrompts ? 32.0f : 0.0f);
    for (int i = 0; i < tab; i++) x += kTabs[i].w + 3;
    return x;
}
// The d-pad, also with the panel closed. The game waits to see whether a press is a tap: its controls get one from 0.03 to 0.18 s
// after the button is up (recorded in the game). Taking or giving back the controls in the middle would cut it.
constexpr double kTapLasts = 0.25;
struct Dpad {
    bool down = false;
    double downFor = 0, tapLeft = 0;
    void update(bool now, double dt) {
        tapLeft = down && !now ? kTapLasts : std::max(0.0, tapLeft - dt);
        downFor = now ? downFor + dt : 0;
        down = now;
    }
    bool busy() const { return down || tapLeft > 0; }
};
Dpad g_dpad;

uint32_t key(uint32_t vk) { return app.api->key_state(app.api->context, vk); }
bool pressed(uint32_t vk) { return (key(vk) & KEROSENE_INPUT_PRESSED) != 0; }
bool typedKey(uint32_t vk) { return (key(vk) & (KEROSENE_INPUT_PRESSED | KEROSENE_INPUT_REPEATED)) != 0; }
bool block(uint32_t vk) { return app.api->block_key(app.api->context, vk) == KEROSENE_OK; }
uint32_t capture(uint32_t what) { return app.api->input_capture(app.api->context, what); }

// Bigger in a small window, or it couldn't be read; never bigger than the window.
float zoom() {
    const float pixels = app.store.windowPixels(), big = pixels > 0 ? std::clamp(1080 / pixels, 1.0f, 1.5f) : 1.0f;
    return std::max(0.5f, std::min({big, (kWindowH - 2 * kTop) / kH, (app.store.windowWidth() - 2 * kSide) / kW}));
}
constexpr float kPauseList = 545;  // how wide VISE's list is there
bool overPause() { return app.inPause && !g.right; }
float panelX() { return g.right ? app.store.windowWidth() - kW * zoom() - kSide : kSide; }

// Keeps the panel off the speedometer.
// What the X and Y rows and the stick move.
Part moving() { return partsOf(app.store.config()) > 1 && hasPart(app.store.config(), g.moving) ? g.moving : Part::Both; }
// All of them, and then each one that is there. by: -1 or 1; round: from the last to the first.
Part nextPart(int by, bool round) {
    const Config& c = app.store.config();
    if (partsOf(c) < 2) return Part::Both;
    for (int at = static_cast<int>(moving()) + by; at < 4 || round; at += by) {
        if (at < 0) return Part::Both;
        if (const Part part = static_cast<Part>(at % 4); part == Part::Both || hasPart(c, part)) return part;
    }
    return moving();
}
void showPlace(Part part) {
    const Place p = app.store.place(part);
    g.label = "X " + std::to_string(p.x) + "  Y " + std::to_string(p.y), g.dragged = part;
}
void chooseSide() {
    const Place p = app.store.place();
    g.right = static_cast<float>(p.x) + p.w / 2 < app.store.windowWidth() / 2;
}

bool typedColor(uint32_t& rgb) { return g.typing >= 0 && parseHex(g.digits, rgb); }
constexpr uint32_t kPadNav = KEROSENE_PAD_UP | KEROSENE_PAD_DOWN | KEROSENE_PAD_LEFT | KEROSENE_PAD_RIGHT | KEROSENE_PAD_A | KEROSENE_PAD_B;
constexpr uint32_t kDpad = KEROSENE_PAD_UP | KEROSENE_PAD_DOWN | KEROSENE_PAD_LEFT | KEROSENE_PAD_RIGHT;
KeroPadStateV1 padState() {
    KeroPadStateV1 pad = {};
    pad.size = sizeof pad;
    if (app.api->pad_state(app.api->context, &pad) != KEROSENE_OK || !pad.connected) pad = {};
    return pad;
}
// What a button is called on the pad in use: "Cross", "A".
std::string padName(uint32_t button) {
    char name[48] = {};
    app.api->input_name(app.api->context, 0, 0, button, name, sizeof name);
    name[sizeof name - 1] = 0;
    return name;
}

void say(const std::string& text) { g.note = text, g.noteLeft = 6, g.redrawIn = 0; }
void restoreDefault(int row) {
    const bool key = row == RowKey, done = key ? setOpenKey(kDefaultKey, 0) : setOpenPad(kDefaultPad);
    say(done ? "Back to " + (key ? app.settingsKeyName : app.settingsPadName) : "The default is taken by something else. Nothing changed.");
}

void startMixing(int color) {
    g.editing = color, g.part = 0, g.mixed = false;
    g.mix = toHsv(app.store.config().colors[static_cast<size_t>(color)]);
}
void saveMixing() {
    if (g.editing >= 0 && g.mixed) app.store.setColor(g.editing, toRgb(g.mix));
    g.editing = -1;
}
void mixBy(int steps) {
    g.mixed = true;
    const float d = static_cast<float>(steps);
    if (g.part == 0) g.mix.h = std::fmod(g.mix.h + 2 * d + 3600, 360.0f);
    else if (g.part == 1) g.mix.s = std::clamp(g.mix.s + 0.01f * d, 0.0f, 1.0f);
    else g.mix.v = std::clamp(g.mix.v + 0.01f * d, 0.0f, 1.0f);
}

void stopTyping() { g.typing = -1, g.digits.clear(), g.bad = false; }
void startTyping(int color) { g.typing = color, g.digits.clear(), g.bad = false; }
bool saveTyping() {
    uint32_t rgb = 0;
    if (!typedColor(rgb)) return false;
    app.store.setColor(g.typing, rgb);
    stopTyping();
    return true;
}
void endDrag() {
    if (g.drag == NoDrag) return;
    g.drag = NoDrag;
    g.label.clear();
    app.store.saveSettings();
}

void applyPreset() {
    app.store.setAnchor(static_cast<Anchor>(g.preset));
    chooseSide();
}

void setStyle(int style) {
    if (static_cast<int>(app.store.config().look()) == style) return;
    app.store.setShown(style);
    chooseSide();
}
// The next one this vehicle can have; the same one at the end, or round again.
int nextStyle(int by, bool round) {
    const int now = static_cast<int>(app.store.config().look());
    for (int i = 1; i < kStyles; i++) {
        const int at = now + by * i;
        if (!round && (at < 0 || at >= kStyles)) return now;
        if (app.store.canShow((at + kStyles) % kStyles)) return (at + kStyles) % kStyles;
    }
    return now;
}
constexpr const char* kAll[] = {"cars", "motorcycles", "boats", "planes", "helicopters", "scooters", "bicycles", "canoes and kayaks"};
static_assert(std::size(kAll) == kKinds);
// What changing the style changes now. Where the normal one can't be shown, choosing one makes it this type's.
bool normalHere() { return app.store.config().afoot || app.store.canShow(static_cast<int>(app.store.config().style)); }
std::string styleRow() {
    const Config& c = app.store.config();
    if (!c.afoot && app.store.hasRide()) return "Style for this vehicle";
    if (!c.afoot && (app.store.hasKind() || !normalHere())) return std::string("Style for ") + kAll[static_cast<int>(c.kind)];
    return "Default style";
}
// "Set for all cars" and "Set for this vehicle only": the style on the screen for these, whichever it was before for the rest.
void setKind(bool on) {
    const std::string all = kAll[static_cast<int>(app.store.config().kind)];
    if (!app.store.setForKind(on)) return say("Get in a vehicle first.");
    chooseSide();
    const std::string normal = kStyleNames[static_cast<int>(on ? app.store.config().style : app.store.config().styleOf(app.store.config().kind))];
    say(on ? "Set for all " + all + ". Your default style is " + normal + "." : "All " + all + " are back to " + normal + ".");
}
void setMine(bool on) {
    if (!app.store.canSetRide()) return say("Get in a vehicle first.");
    if (!app.store.setForRide(on)) return say("No room for more vehicles of their own.");
    chooseSide();
    const std::string usual = kStyleNames[static_cast<int>(app.store.usualStyle())];
    say(on ? "Set for this vehicle. The others keep " + usual + "." : "This vehicle is back to " + usual + ".");
}
// The chosen row may turn grey: another style, or into and out of a vehicle. Then the nearest one over it, in the same tab.
void settle() {
    if (g.typing >= 0 && !usable(RowColor + g.typing)) stopTyping();
    if (g.editing >= 0 && !usable(RowColor + g.editing)) g.editing = -1;
    if (usable(g.focus)) return;
    const int tab = tabOf(g.focus);
    int row = g.focus;
    while (row > kTabs[tab].first && !usable(row)) row--;
    g.focus = usable(row) ? row : firstOf(tab);
}

bool isOn(int row);
bool activate(int row, Why why);

void change(int row, int steps) {
    if (!usable(row)) return;
    if (row == RowShow || row == RowPad || isSet(row) || isGauge(row)) {
        if (isOn(row) != (steps > 0)) activate(row, Why::Button);
        return;
    }
    const Place p = app.store.place(moving());
    const Config& c = app.store.config();
    if (row == RowStyle) return setStyle(nextStyle(steps < 0 ? -1 : 1, false));
    switch (row) {
    case RowUnit: app.store.setUnit(steps < 0 ? Unit::Mph : Unit::Kph); break;
    case RowPreset:
        // From a place of the player's own, the first press takes the nearest end.
        g.preset = c.anchor == Anchor::Custom ? (steps < 0 ? 0 : 2) : std::clamp(static_cast<int>(c.anchor) + (steps < 0 ? -1 : 1), 0, 2);
        applyPreset();
        break;
    case RowPart: g.moving = nextPart(steps < 0 ? -1 : 1, false); break;
    case RowX: app.store.setGauge(moving(), p.x + steps, p.y); break;
    case RowY: app.store.setGauge(moving(), p.x, p.y + steps); break;
    case RowScale: app.store.setScale(c.scale + steps); break;
    case RowOpacity: app.store.setOpacity(opacityOf(c) + steps); break;
    case RowKey: case RowCombo:
        if (steps > 0) restoreDefault(row);
        break;
    default: break;
    }
}

// Enter or a click on a row. FALSE when it closed the panel.
bool activate(int row, Why why) {
    if (!usable(row)) return true;
    if (isColor(row)) {
        startTyping(row - RowColor);
        return true;
    }
    if (row == RowKind) {
        setKind(!app.store.hasKind());
        return true;
    }
    if (row == RowStyle) {
        setStyle(nextStyle(1, true));
        return true;
    }
    if (row == RowMine) {
        setMine(!app.store.hasRide());
        return true;
    }
    if (isGauge(row)) {
        const int gauge = 1 << (row - RowGauge);
        app.store.setGaugeShown(gauge, !app.store.config().has(gauge));
        chooseSide();
        return true;
    }
    switch (row) {
    case RowClose: close(why); return false;
    case RowUnit: app.store.setUnit(app.store.config().unit == Unit::Mph ? Unit::Kph : Unit::Mph); break;
    case RowPart: g.moving = nextPart(1, true); break;
    case RowPreset:  // the next one; from a place of the player's own, the nearest
        if (app.store.config().anchor != Anchor::Custom) g.preset = (g.preset + 1) % 3;
        applyPreset();
        break;
    case RowReset: app.store.reset(), g.preset = 2, chooseSide(); break;
    case RowForget: forgetCars(); break;
    case RowShow: app.store.setShow(!app.store.config().show); break;
    case RowKey: pick(Pick::Key); break;
    case RowCombo: pick(Pick::Pad); break;
    case RowPad: app.store.setPadShortcut(!app.store.config().padShortcut); break;
    default: break;
    }
    return true;
}

// Everything but driving and walking is kept from the game by the game's own switch for each control, whichever device it's on. Without
// that switch: the whole pad if it can be taken, or only the d-pad, A and B.
uint32_t captureAll(uint32_t what, bool pad) {
    if (g.padWait) {
        g.padFull = false, g.padNav = pad;
        return capture(what);
    }
    const bool rest = app.source.holdControls();
    uint32_t took = capture(what | (!pad ? 0u : rest ? KEROSENE_CAPTURE_PAD_NAV : KEROSENE_CAPTURE_PAD));
    if (pad && !rest && !(took & (KEROSENE_CAPTURE_PAD | KEROSENE_CAPTURE_PAD_NAV))) took = capture(what | KEROSENE_CAPTURE_PAD_NAV);
    g.padFull = pad && (rest || (took & KEROSENE_CAPTURE_PAD)), g.padNav = g.padFull || (pad && (took & KEROSENE_CAPTURE_PAD_NAV));
    return took;
}

// A d-pad menu loses its picture for good if its controls go while it's opening (seen in the game with the radio, 1.4).
// So one that has begun is left to end: the d-pad up, its tap over and the menu gone. Until then the pad does nothing in the panel.
void waitForPadMenu(double dt) {
    if (!g.padWait) return;
    const bool busy = g_dpad.busy();
    g.padWaited = busy ? 0 : g.padWaited + dt;
    g.padWait = busy || (app.padMenu && g.padWaited < 5);
    if (g.padWait) g.padIgnore |= g.padRaw;
}

// Keeps this tick's inputs from the game. The pad only while it is the one in use: W, A, S and D may drive through it.
void keepInputs() {
    if (g.typing >= 0 || g.listening) {
        g.escCloses = (captureAll(KEROSENE_CAPTURE_KEYBOARD | KEROSENE_CAPTURE_MOUSE, g.padPrompts) & KEROSENE_CAPTURE_KEYBOARD) != 0;
        return;
    }
    bool each = true, arrow = false;
    for (const uint32_t vk : kNavKeys) {
        each = block(vk) && each;
        if (vk != VK_RETURN && vk != VK_ESCAPE) arrow = arrow || (key(vk) & KEROSENE_INPUT_DOWN);
    }
    if (arrow) block(VK_SHIFT);
    // This setup can't keep single keys back: take the whole keyboard instead.
    const uint32_t took = captureAll(each ? KEROSENE_CAPTURE_MOUSE : KEROSENE_CAPTURE_KEYBOARD | KEROSENE_CAPTURE_MOUSE, g.padPrompts);
    g.escCloses = each || (took & KEROSENE_CAPTURE_KEYBOARD) != 0;
}

// After closing: the buttons that closed it, for half a second at most, and the d-pad until it's up and its tap is over, or its menu would open. Driving goes on.
void letGoPad(double dt) {
    // Pressed while the rest is still held back: held back too, until it's up
    if (!g.dpadHolding && !g.padWait && (g.padHolding || g.holding) && g_dpad.busy()) g.dpadHolding = true, g.dpadHeld = 0;
    if (g.dpadHolding) g.dpadHolding = g_dpad.busy() && (g.dpadHeld += dt) < 10;
    if (!g.padHolding && !g.dpadHolding) return;
    captureAll(0, true);
    if (!g.padHolding) return;
    g.padUpTicks = g.padHolding & padState().buttons ? 0 : g.padUpTicks + 1;
    if (g.padUpTicks >= 2 || (g.padHoldLeft -= dt) <= 0) g.padHolding = 0;
}
// ... and the key, until it's up, or the game would open its pause menu with it.
void letGo(double dt) {
    letGoPad(dt);
    if (!g.holding) return;
    if (!g.padWait) app.source.holdControls();  // a d-pad menu may still be there
    bool down = false, each = true;
    uint32_t what = 0;
    for (size_t i = 0; i < std::size(kNavKeys); i++)
        if (g.holding >> i & 1) {
            each = block(kNavKeys[i]) && each;
            down = down || (key(kNavKeys[i]) & KEROSENE_INPUT_DOWN);
        }
    if (g.holding & kMouseBit) what |= KEROSENE_CAPTURE_MOUSE, down = down || (key(VK_LBUTTON) & KEROSENE_INPUT_DOWN);
    if (!each) what |= KEROSENE_CAPTURE_KEYBOARD;
    if (what) capture(what);
    g.upTicks = down ? 0 : g.upTicks + 1;
    if (g.upTicks >= 2 || (g.holdLeft -= dt) <= 0) g.holding = 0;
}

// FALSE when the panel closed.
bool readKeys() {
    if (g.typing >= 0) {
        if (pressed(VK_ESCAPE) || pressed(VK_RETURN) || typedKey(VK_BACK)) g.idle = 0;
        if (pressed(VK_ESCAPE)) {
            stopTyping();
        } else if (pressed(VK_RETURN)) {
            g.bad = !saveTyping();
        } else if (typedKey(VK_BACK)) {
            if (!g.digits.empty()) g.digits.pop_back();
            g.bad = false;
        } else {
            for (uint32_t d = 0; d < 16 && g.digits.size() < 6; d++) {
                const uint32_t vk = d < 10 ? '0' + d : 'A' + d - 10;
                if (pressed(vk) || (d < 10 && pressed(VK_NUMPAD0 + d))) g.digits += static_cast<char>(vk), g.bad = false, g.idle = 0;
            }
        }
        return true;
    }
    for (const uint32_t vk : kNavKeys)
        if (typedKey(vk)) g.idle = g.noteLeft = 0, g.confirm = -1;
    if (g.editing >= 0) {
        const int by = app.api->key_modifiers(app.api->context) & KEROSENE_MOD_SHIFT ? 10 : 1;
        if (pressed(VK_ESCAPE)) g.editing = -1;
        else if (pressed(VK_RETURN)) saveMixing();
        if (typedKey(VK_UP)) g.part = (g.part + 2) % 3;
        if (typedKey(VK_DOWN)) g.part = (g.part + 1) % 3;
        if (typedKey(VK_LEFT)) mixBy(-by);
        if (typedKey(VK_RIGHT)) mixBy(by);
        return true;
    }
    if (pressed(VK_ESCAPE) && g.escCloses) {
        close(Why::Escape);
        return false;
    }
    if (typedKey(VK_UP)) g.focus = next(g.focus, -1);
    if (typedKey(VK_DOWN)) g.focus = next(g.focus, 1);
    const int step = app.api->key_modifiers(app.api->context) & KEROSENE_MOD_SHIFT ? 10 : 1;
    if (typedKey(VK_LEFT)) change(g.focus, -step);
    if (typedKey(VK_RIGHT)) change(g.focus, step);
    return !pressed(VK_RETURN) || activate(g.focus, Why::Button);
}

// ---------- A new key or new buttons ----------
bool anythingDown() {
    bool down = g.padRaw != 0;
    for (uint32_t vk = VK_BACK; vk < 255 && !down; vk++) down = (key(vk) & KEROSENE_INPUT_DOWN) != 0;
    return down;
}
bool isModifier(uint32_t vk) { return (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN; }
void stopPicking(const std::string& what) {
    g.picking = Pick::None, g.armed = false, g.armLeft = 3;
    say(what);
}
void listen(double dt) {
    g.idle = 0, g.redrawIn = 0;
    if (!g.armed) {  // what started or ended it must be let go first
        if (anythingDown() && (g.armLeft -= dt) > 0) return;
        g.armed = true, g.pickIgnore = g.padRaw, g.pickHeld = g.pickSeen = 0;
        if (g.picking == Pick::None) g.listening = false, g.padIgnore = g.padRaw, g.padHeld = 0;
        return;
    }
    const bool wantsKey = g.picking == Pick::Key;
    if (pressed(VK_ESCAPE)) {
        const bool done = wantsKey ? setOpenKey(0, 0) : setOpenPad(0);
        return stopPicking(!done ? "" : openedWith().empty() ? app.menu ? "Cleared. F4 > Addons > Vice Speedometer still opens this." : "Cleared. With nothing else set, End opens this." : wantsKey ? "No key opens this panel now." : "No buttons open this panel now.");
    }
    for (uint32_t vk = VK_BACK; wantsKey && vk < 255; vk++) {
        if (isModifier(vk) || !pressed(vk)) continue;
        const uint32_t mods = app.api->key_modifiers(app.api->context);
        return stopPicking(setOpenKey(vk, mods) ? "Keyboard key: " + app.settingsKeyName : "That key is taken or can't be used. Nothing changed.");
    }
    g.pickIgnore &= g.padRaw;
    const uint32_t held = g.padRaw & ~g.pickIgnore;
    if (held != std::exchange(g.pickHeld, held)) g.pickLeft = kPickLimit;
    if (!wantsKey && twoButtons(static_cast<int>(held)))
        return stopPicking(setOpenPad(held) ? "Controller combo: " + app.settingsPadName + (held & ~static_cast<uint32_t>(kPanelButtons) ? "" : " (only opens it)") : padName(held) + " is taken or can't be used. Nothing changed.");
    if (!held && g.pickSeen == KEROSENE_PAD_B) return stopPicking("Cancelled. Nothing changed.");  // pressed alone, as in Kerosene
    g.pickSeen = held ? g.pickSeen | held : 0;
    if ((g.pickLeft -= dt) <= 0) stopPicking("Nothing chosen in time. Nothing changed.");
}

// ---------- The pad ----------
void readPad() {
    const KeroPadStateV1 pad = padState();
    const bool prompts = pad.connected && pad.in_use;
    if (prompts != g.padPrompts || pad.kind != g.padKind) g.redrawIn = 0;  // other prompts at once
    g.padOn = pad.connected != 0, g.padPrompts = prompts, g.padKind = pad.kind, g.padRaw = pad.buttons;
    g.padIgnore = g.padOn ? g.padIgnore & pad.buttons : ~0u;
    g.stickX = pad.right_x, g.stickY = pad.right_y;
}

void endStick() {
    if (!g.stick) return;
    g.stick = false, g.moveX = g.moveY = 0;
    g.label.clear();
    app.store.saveSettings();
}
// The right stick (the left one steers) moves the dial while one of the position rows is chosen.
void moveByStick(double dt) {
    const float push = std::hypot(g.stickX, g.stickY);
    if (!g.padFull || (g.focus != RowX && g.focus != RowY) || g.editing >= 0 || g.typing >= 0 || g.drag != NoDrag || !(push > 0.05f)) return endStick();
    const float by = 700 * std::min(push, 1.0f) * static_cast<float>(std::min(dt, 0.1));
    g.stick = true, g.idle = 0;
    g.moveX += g.stickX * by, g.moveY -= g.stickY * by;
    const int x = static_cast<int>(g.moveX), y = static_cast<int>(g.moveY);
    g.moveX -= static_cast<float>(x), g.moveY -= static_cast<float>(y);
    const Place p = app.store.place(moving());
    if (x || y) app.store.setGauge(moving(), p.x + x, p.y + y);
    showPlace(moving());
}

bool isOn(int row) {
    const Config& c = app.store.config();
    return row == RowShow ? c.show : row == RowKind ? app.store.hasKind() : row == RowMine ? app.store.hasRide() : isGauge(row) ? c.has(1 << (row - RowGauge)) : c.padShortcut;
}

// FALSE when the panel closed.
bool usePad(double dt) {
    if (!g.padNav) g.padIgnore |= g.padHeld;  // the keyboard took over: one already used mustn't count again
    const uint32_t held = g.padNav ? g.padRaw & ~g.padIgnore & (g.padFull ? ~0u : kPadNav) : 0;  // not kept from the game: not ours
    const uint32_t hit = held & ~std::exchange(g.padHeld, held);
    if (hit) g.idle = g.noteLeft = 0;
    if (g.confirm >= 0 && ((g.confirmLeft -= dt) <= 0 || (hit & ~static_cast<uint32_t>(KEROSENE_PAD_A)))) {
        g.confirm = -1, g.redrawIn = 0;
        if (hit & KEROSENE_PAD_B) return true;
    }
    // A direction held: again after 0.4 s, and in bigger steps the longer it lasts
    uint32_t dir = 0;
    for (const uint32_t d : {KEROSENE_PAD_UP, KEROSENE_PAD_DOWN, KEROSENE_PAD_LEFT, KEROSENE_PAD_RIGHT})
        if (hit & d) dir = g.padDir = d, g.dirFor = 0, g.dirIn = 0.4;
    if (!(held & g.padDir)) {
        g.padDir = 0;
    } else if (!dir) {
        g.dirFor += dt, g.idle = 0;
        if ((g.dirIn -= dt) <= 0) dir = g.padDir, g.dirIn = g.dirFor > 1.2 ? 0.05 : 0.1;
    }
    if (dir || hit) g.redrawIn = 0;
    const int up = dir == KEROSENE_PAD_UP ? -1 : dir == KEROSENE_PAD_DOWN ? 1 : 0, side = dir == KEROSENE_PAD_LEFT ? -1 : dir == KEROSENE_PAD_RIGHT ? 1 : 0;
    const int faster = g.dirFor > 2.5 ? 2 : g.dirFor > 1.2 ? 1 : 0;

    if (g.typing >= 0) {
        if (hit & KEROSENE_PAD_B) stopTyping();
        else if (hit & KEROSENE_PAD_A) g.bad = !saveTyping();
        return true;
    }
    if (g.editing >= 0) {
        g.part = (g.part + up + 3) % 3;
        if (side) mixBy(side * (1 + faster));
        if (hit & KEROSENE_PAD_B) g.editing = -1;
        else if (hit & KEROSENE_PAD_A) saveMixing();
        return true;
    }
    if (hit & KEROSENE_PAD_B) {
        close(Why::Pad);
        return false;
    }
    if (up) g.focus = next(g.focus, up);
        if (hit & (KEROSENE_PAD_LB | KEROSENE_PAD_RB)) {
        g.focus = firstOf((tabOf(g.focus) + (hit & KEROSENE_PAD_RB ? 1 : kTabCount - 1)) % kTabCount);
    }
    if (side) {
        constexpr int move[] = {1, 5, 10}, turn[] = {1, 2, 2};
        if (g.focus == RowShow || isSet(g.focus) || g.focus == RowPad || isGauge(g.focus)) {
            if (isOn(g.focus) != (side > 0)) activate(g.focus, Why::Pad);
        } else {
            change(g.focus, side * (g.focus == RowX || g.focus == RowY ? move : turn)[faster]);
        }
    }
    if (!(hit & KEROSENE_PAD_A)) return true;
    if (isColor(g.focus)) {
        startMixing(g.focus - RowColor);
        return true;
    }
    if ((g.focus == RowReset || g.focus == RowForget) && g.confirm != g.focus) {
        g.confirm = g.focus, g.confirmLeft = 4;
        return true;
    }
    g.confirm = -1;
    return activate(g.focus, Why::Pad);
}

void slide(Drag what, float x) {
    const float t = std::clamp((x - kBarX) / kBarW, 0.0f, 1.0f);
    const Place p = app.store.place(moving());
    const auto to = [t](int lo, int hi) { return lo + static_cast<int>(std::lround(t * static_cast<float>(hi - lo))); };
    if (what == DragX) app.store.setGauge(moving(), to(0, p.maxX), p.y);
    else if (what == DragY) app.store.setGauge(moving(), p.x, to(0, p.maxY));
    else if (what == DragScale) app.store.setScale(to(kScaleMin, kScaleMax));
    else app.store.setOpacity(to(0, 100));
}

// A click in the panel, at its own coordinates. FALSE when the panel closed.
bool clickRow(float x, float y) {
    int row = -1;
    for (int i = 0; i < RowCount; i++)
        if (y >= span(i).y && y < span(i).y + span(i).h) row = i;
    if (row == RowClose && x < kW - kPad - 66) row = -1;
    for (int i = 0; i < kTabCount; i++)
        if (y >= kTabY && y < kTabY + kTabH && x >= tabX(i) && x < tabX(i) + kTabs[i].w) row = firstOf(i);
    const bool toTab = y < kRowsY && row != RowClose;
    saveMixing();
    g.confirm = -1;
    if (g.typing >= 0) {
        if (row == RowColor + g.typing) return true;
        if (!saveTyping()) stopTyping();
    }
    if (row < 0 || !usable(row)) return true;
    g.focus = row;
    if (toTab) return true;
    if ((row == RowUnit || row == RowStyle || row == RowPreset || row == RowPart) && x >= kArrowX) {
        change(row, x < kArrowX + 22 ? -1 : 1);
        return true;
    }
    if (row >= RowX && row <= RowOpacity) {
        if (x < kBarX - 10) return true;
        g.drag = static_cast<Drag>(DragX + row - RowX);
        slide(g.drag, x);
        return true;
    }
    if ((row == RowKey || row == RowCombo) && x >= kDefaultX) {
        restoreDefault(row);
        return true;
    }
    return activate(row, Why::Click);
}

bool readMouse(const KeroMouseStateV1& m) {
    if (g.locked) {  // the pointer isn't where the player thinks: a click means nothing
        endDrag();
        return true;
    }
    g.mouseX = m.x * app.store.windowWidth(), g.mouseY = m.y * kWindowH;
    const float x = (g.mouseX - panelX()) / zoom(), y = (g.mouseY - kTop) / zoom();
    if (g.drag != NoDrag) {
        g.idle = 0;
        if (!(m.buttons & KEROSENE_MOUSE_LEFT)) {
            endDrag();
        } else if (g.drag == DragDial) {
            app.store.setGauge(g.dragged, static_cast<int>(std::lround(g.mouseX - g.grabX)), static_cast<int>(std::lround(g.mouseY - g.grabY)));
            showPlace(g.dragged);
        } else {
            slide(g.drag, x);
        }
        return true;
    }
    if (!m.inside || !(m.pressed & KEROSENE_MOUSE_LEFT)) return true;
    // Only a click on the panel or the dial counts as input: with the panel out of sight, the others are shots.
    if (x >= 0 && x < kW && y >= 0 && y < kH) {
        g.idle = 0;
        return clickRow(x, y);
    }
    if (!app.store.config().show) return true;
    // Of two gauges, the one under the pointer; the speedometer is drawn over the other. With Shift, both.
    const bool two = partsOf(app.store.config()) > 1, both = !two || (app.api->key_modifiers(app.api->context) & KEROSENE_MOD_SHIFT);
    for (const Part part : {Part::Speed, Part::Revs, Part::Info}) {
        if (two && !hasPart(app.store.config(), part)) continue;
        const Place p = app.store.place(two ? part : Part::Both);
        const float dx = g.mouseX - static_cast<float>(p.x), dy = g.mouseY - static_cast<float>(p.y);
        if (two ? std::hypot(dx - p.w / 2, dy - p.w / 2) > p.w / 2 || dy >= p.h : dx < 0 || dx >= p.w || dy < 0 || dy >= p.h) continue;
        if (g.typing >= 0 && !saveTyping()) stopTyping();
        const Part what = both ? Part::Both : part;
        const Place from = app.store.place(what);
        g.drag = DragDial, g.idle = 0;
        g.grabX = g.mouseX - static_cast<float>(from.x), g.grabY = g.mouseY - static_cast<float>(from.y);
        if (two) g.moving = what;
        showPlace(what);
        break;
    }
    return true;
}

bool pointerLocked() {
    RECT r;
    return GetClipCursor(&r) && r.right - r.left <= 8 && r.bottom - r.top <= 8;
}
bool pointerHidden() {
    CURSORINFO info = {};
    info.cbSize = sizeof info;
    return GetCursorInfo(&info) && !(info.flags & CURSOR_SHOWING);
}

// ---------- Drawing ----------
constexpr uint32_t kLeftMid = KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE, kRightMid = KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE, kCentre = KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE;

// Narrow capitals, as in the game's headings.
Paint headline(Paint p) {
    p.font = KEROSENE_FONT_CONDENSED;
    return p;
}
constexpr uint32_t kGrey = 0xCDBFD86E;
uint32_t ink(int row) { return g.focus == row ? kDark : usable(row) ? kText : kGrey; }
float middle(int row) { return span(row).y + kRowH / 2; }

void line(const Paint& p, int row, const char* name) { p.text(kPad + 10, middle(row), name, 15, ink(row), kLeftMid); }
void chevron(const Paint& p, float x, float y, float side, uint32_t color) {
    const float xy[] = {x - 3 * side, y - 5.5f, x + 3 * side, y, x - 3 * side, y + 5.5f};
    p.lines(xy, 3, 1.8f, color);
}
// One that does nothing now, and why
void grey(const Paint& p, int row, const char* name, const char* why) { line(p, row, name), p.text(kRight, middle(row), why, 15, kGrey, kRightMid); }
// "MPH  1 / 2  < >"
void choice(const Paint& p, int row, const char* name, const char* value, int at, int of) {
    const float y = middle(row);
    line(p, row, name);
    p.text(kArrowX - 58, y, value, 15, ink(row), kRightMid);
    if (of < 2) return;  // nothing to choose
    if (at) p.text(kArrowX - 12, y, (std::to_string(at) + " / " + std::to_string(of)).c_str(), 15, ink(row), kRightMid);
    chevron(p, kArrowX + 8, y, -1, ink(row)), chevron(p, kArrowX + 30, y, 1, ink(row));
}
void slider(const Paint& p, int row, const char* name, const std::string& value, float part) {
    const float y = middle(row), at = kBarW * std::clamp(part, 0.0f, 1.0f);
    line(p, row, name);
    p.text(kRight, y, value.c_str(), 15, ink(row), kRightMid);
    p.box(kBarX - 1.5f, y - 5.5f, kBarW + 3, 11, 0, kDark);
    p.box(kBarX, y - 4, kBarW, 8, 0, 0x9C82AAFF);
    if (at > 0) p.box(kBarX, y - 4, at, 8, 0, kPink);
    p.box(kBarX + at - 3.5f, y - 9, 7, 18, 0, kDark);
    p.box(kBarX + at - 2, y - 7.5f, 4, 15, 0, kPink);
}
void toggle(const Paint& p, int row, const char* name, bool on) {
    const float y = middle(row);
    line(p, row, name);
    p.text(kRight - 52, y, on ? "On" : "Off", 15, ink(row), kRightMid);
    p.box(kRight - 42, y - 11, 42, 22, 11, on ? kPink : 0x8D7899FF, kDark, 1.2f);
    p.circle(kRight - (on ? 11.5f : 30.5f), y, 8.5f, 0, 0xFFFFFFFF);
}
void button(const Paint& p, float x, float y, float w, float h, const char* text, uint32_t color) {
    p.box(x, y, w, h, 3, 0x2C213866, color & 0xFFFFFF00 | 0x66);
    p.text(x + w / 2, y + h / 2, text, 13, color, kCentre);
}
void action(const Paint& p, int row, const char* name, const std::string& sure) {
    const bool asked = g.confirm == row;
    line(p, row, asked ? sure.c_str() : name);
    chevron(p, kRight - 6, middle(row), 1, ink(row));
}
void picker(const Paint& p, int row, const char* name, const std::string& value, Pick kind) {
    const float y = middle(row), top = y - 13;
    line(p, row, name);
    if (!g.listening || g.picking != kind) {
        button(p, kPickX, top, kDefaultX - kPickX - 6, 26, value.empty() ? "None" : value.c_str(), ink(row));
        button(p, kDefaultX, top, kRight - kDefaultX, 26, "Default", ink(row));
        return;
    }
    std::string held;
    if (kind == Pick::Pad) {
        held = g.pickHeld ? padName(g.pickHeld) : "";
    } else if (g.armed) {
        const uint32_t mods = app.api->key_modifiers(app.api->context);
        held = std::string(mods & KEROSENE_MOD_CTRL ? "Ctrl" : "") + (mods & KEROSENE_MOD_ALT ? "Alt" : "") + (mods & KEROSENE_MOD_SHIFT ? "Shift" : "");
        held = held == "CtrlAlt" ? "Ctrl + Alt" : held == "CtrlShift" ? "Ctrl + Shift" : held == "AltShift" ? "Alt + Shift" : held == "CtrlAltShift" ? "Ctrl + Alt + Shift" : held;
    }
    p.box(kPickX, top, kRight - kPickX, 26, 3, kDark, kPink, 2);
    const std::string prompt = !held.empty() ? held + " + ..." : kind == Pick::Key ? "Press a key..." : "Hold one button, press another...";
    p.text((kPickX + kRight) / 2, y, prompt.c_str(), 13, kText, kCentre);
}

// The palms at the bottom of the game's settings.
void palm(const Paint& p, float x, float foot, float size, uint32_t color) {
    const float top = foot - size;
    const float trunk[] = {x - 0.030f * size, foot, x + 0.005f * size, top, x + 0.030f * size, top, x + 0.030f * size, foot};
    p.poly(trunk, 4, color);
    constexpr float fronds[][2] = {{-0.46f, 0.20f}, {-0.50f, -0.04f}, {-0.30f, -0.25f}, {0.02f, -0.32f}, {0.32f, -0.22f}, {0.50f, 0.00f}, {0.42f, 0.23f}};
    for (const auto& to : fronds) {
        constexpr int n = 6;  // a leaf that hangs: out along a curve, and back
        float xy[4 * n];
        const float ex = to[0] * size, ey = to[1] * size, bx = 0.55f * ex, by = 0.45f * ey - 0.16f * size;
        for (int i = 0; i < n; i++) {
            const float t = static_cast<float>(i) / (n - 1), u = 1 - t, half = 0.045f * size * std::sin(3.14159f * (0.12f + 0.88f * t));
            const float cx = x + 0.017f * size + 2 * u * t * bx + t * t * ex, cy = top + 2 * u * t * by + t * t * ey;
            const float dx = 2 * u * bx + 2 * t * (ex - bx), dy = 2 * u * by + 2 * t * (ey - by), len = std::max(0.01f, std::hypot(dx, dy));
            const float nx = half * dy / len, ny = -half * dx / len;  // across the leaf
            xy[2 * i] = cx + nx, xy[2 * i + 1] = cy + ny;
            xy[4 * n - 2 - 2 * i] = cx - nx, xy[4 * n - 1 - 2 * i] = cy - ny;
        }
        p.poly(xy, 2 * n, color);
    }
}

void drawPanel(const KeroHudFrameV1& f) {
    const Config& c = app.store.config();
    const Place place = gaugePlace(c, f.width, moving());
    const Paint p{app.api, panelX(), kTop, zoom()}, big = headline(p);
    if (overPause()) Paint{app.api}.box(0, 0, kPauseList, kWindowH, 0, 0x20202CFF);  // covers the pause menu's list
    KeroBoxStyleV1 back = {};
    back.fill = 0x6A4275FA, back.fill_to = 0x40305AFA, back.radius = 6;
    back.shadow = 0x00000080, back.shadow_size = 40, back.shadow_y = 14;
    p.box(0, 0, kW, kH, back);
    KeroBoxStyleV1 light = {};  // brighter at the right, as there
    light.fill = 0xB4609A02, light.fill_to = 0xB4609A60, light.horizontal = 1, light.radius = 6;
    p.box(0, 0, kW, kH, light);
    palm(p, 374, kH, 150, 0x4B3463FF), palm(p, 296, kH, 96, 0x4B3463FF);

    const int tab = tabOf(g.focus);
    big.text(kPad, 32, "VICE SPEEDOMETER", 25, 0xFFFFFFFF, kLeftMid);
    const bool closing = g.focus == RowClose;
    p.box(kW - kPad - 66, 17, 66, 28, 3, closing ? 0xFAF8FBFF : 0x2C213866, closing ? kDark : white(0.35f), closing ? 2.0f : 1.0f);
    big.text(kW - kPad - 33, 31, "CLOSE", 15, closing ? kDark : kText, kCentre);
    for (int i = 0; i < kTabCount; i++) {
        const float x = tabX(i), w = kTabs[i].w, shape[] = {x + kSlant, kTabY, x + w, kTabY, x + w - kSlant, kTabY + kTabH, x, kTabY + kTabH};
        p.poly(shape, 4, i == tab ? 0xFAF8FBFF : white(0.13f));
        big.text(x + w / 2, kTabY + kTabH / 2, kTabs[i].name, 16, i == tab ? kDark : kText, kCentre);
    }
    if (g.padPrompts) {
        const float ends[] = {kPad, tabX(kTabCount - 1) + kTabs[kTabCount - 1].w + 5};
        for (int i = 0; i < 2; i++) {
            p.box(ends[i], kTabY + 3, 27, 20, 5, 0xFAF8FBFF, kDark, 1.2f);
            big.text(ends[i] + 13.5f, kTabY + 13, padName(i ? KEROSENE_PAD_RB : KEROSENE_PAD_LB).c_str(), 14, kDark, kCentre);
        }
    }

    // The lines between the rows, and the chosen one: white, fading to the right
    for (int i = 0; i < rowsIn(tab); i++) p.box(kPad, kRowsY + kRowH * static_cast<float>(i + 1 + above(tab)) - 0.5f, kInner, 1, 0, white(0.16f));
    if (!closing) {
        const Span at = span(g.focus);
        p.box(kPad, at.y, kInner * 0.5f, at.h, 0, 0xFAF8FBFF);
        KeroBoxStyleV1 fade = {};
        fade.fill = 0xFAF8FBFF, fade.fill_to = 0xFAF8FB8C, fade.horizontal = 1;
        p.box(kPad + kInner * 0.5f, at.y, kInner * 0.5f, at.h, fade);
    }

    const std::string again = "Press " + padName(KEROSENE_PAD_A) + " again to ";
    const auto part = [](int v, int max) { return max > 0 ? static_cast<float>(v) / static_cast<float>(max) : 0.0f; };
    if (tab == 0) {
        if (!usable(RowUnit)) grey(p, RowUnit, "Units", "Always knots here");
        else choice(p, RowUnit, "Units", c.unit == Unit::Kph ? "KPH" : "MPH", c.unit == Unit::Kph ? 2 : 1, 2);
        toggle(p, RowShow, "Show speedometer", c.show);
        action(p, RowReset, "Reset to GTA 6 Default", again + "reset");
        action(p, RowForget, "Forget learned cars", again + "forget every car");
    } else if (tab == 1) {
        const int style = static_cast<int>(c.look()), kind = static_cast<int>(c.kind);
        p.box(kPad, kRowsY + 4, kInner, kRowH - 8, 4, 0x2C213888);
        p.text(kPad + 10, kRowsY + kRowH / 2, "You're in", 15, kSoft, kLeftMid);
        p.text(kRight, kRowsY + kRowH / 2, (c.afoot ? "Nothing right now" : rideText(kOne[kind])).c_str(), 15, kText, kRightMid);
        int at = 0, count = 0;
        for (int i = 0; i < kStyles; i++) at += i <= style && app.store.canShow(i), count += app.store.canShow(i);
        choice(p, RowStyle, styleRow().c_str(), kStyleNames[style], at, count);
        if (usable(RowKind)) toggle(p, RowKind, (std::string("Set for all ") + kAll[kind]).c_str(), app.store.hasKind());
        else grey(p, RowKind, "Set for this vehicle type", !c.afoot ? "Has its own" : "Get in a vehicle");
        if (usable(RowMine)) toggle(p, RowMine, "Set for this vehicle only", app.store.hasRide());
        else grey(p, RowMine, "Set for this vehicle only", !c.afoot && ownOnly(c.kind) ? "Has its own" : c.afoot ? "Get in a vehicle" : "Not known yet");
        for (int i = 0; i < kGaugeKinds; i++) {
            const int row = RowGauge + i;
            const bool column = c.look() == Style::Watch && i == 1;  // that one has more on it
            if (onThis(row)) toggle(p, row, column ? "Fuel and distance gauge" : kGaugeNames[i], c.has(1 << i));
            else grey(p, row, kGaugeNames[i], onTach(row) ? "On the tachometer" : "Not on this style");
        }
    } else if (tab == 2) {
        constexpr const char* presets[] = {"Bottom left", "Bottom center", "Bottom right", "Custom"};
        choice(p, RowPreset, "Position", presets[static_cast<int>(c.anchor)], c.anchor == Anchor::Custom ? 0 : static_cast<int>(c.anchor) + 1, 3);
        const bool flying = c.in() == Kind::Heli;
        const char* parts[] = {"All", flying ? "Altimeter" : "Speedometer", flying ? "Airspeed" : "Tachometer", "Fuel gauge"};
        const int count = partsOf(c);
        int at = 1;  // which one of those that are there
        for (int i = 1; i <= static_cast<int>(moving()); i++) at += hasPart(c, static_cast<Part>(i));
        if (count > 1) choice(p, RowPart, "Move", parts[static_cast<int>(moving())], at, count + 1);
        else grey(p, RowPart, "Move", "It's all one piece");
        slider(p, RowX, "X position", std::to_string(place.x), part(place.x, place.maxX));
        slider(p, RowY, "Y position", std::to_string(place.y), part(place.y, place.maxY));
        slider(p, RowScale, "HUD scale", std::to_string(c.scale) + "%", part(c.scale - kScaleMin, kScaleMax - kScaleMin));
        slider(p, RowOpacity, "Background opacity", std::to_string(opacityOf(c)) + "%", part(opacityOf(c), 100));
    } else if (tab == 3) {
        const Colors colors = shownColors();
        for (int i = 0; i < ColorCount; i++) {
            const int row = RowColor + i;
            if (!usable(row)) {
                grey(p, row, kColorNames[i], "Not on this style");
                continue;
            }
            const float y = middle(row);
            const uint32_t set = colors[static_cast<size_t>(i)], rgb = i == GearText ? gearColor(c.look(), set) : set;
            const bool typing = g.typing == i;
            line(p, row, i == OdoText && app.store.config().look() == Style::Fruit ? "Small text" : kColorNames[i]);
            p.box(kSwatchX, y - 12, 38, 24, 2, rgba(rgb, 1), kDark, 1.5f);
            p.box(kHexX, y - 13, kHexW, 26, 3, 0x2C2138D8, typing ? (g.bad ? 0xFF5252FF : kPink) : white(0.25f), typing ? 2.0f : 1.0f);
            const std::string text = typing ? "#" + g.digits + (g.digits.size() < 6 ? "_" : "") : hexText(rgb);
            p.text(kHexX + 14, y, text.c_str(), 14, kText, kLeftMid);
        }
    } else {
        picker(p, RowKey, "Keyboard key", app.settingsKeyName, Pick::Key);
        picker(p, RowCombo, "Controller combo", app.settingsPadName, Pick::Pad);
        toggle(p, RowPad, "Controller shortcut", c.padShortcut);
    }

    std::string how = "Up/Down: choose   Left/Right: change   Shift: x10   Enter: select";
    if (g.typing >= 0) how = g.bad ? "A colour needs 3 or 6 digits (0-9, A-F)" : "Type 3 or 6 digits (0-9, A-F)   Enter: save   Esc: cancel";
    const bool toPick = g.focus == RowKey || g.focus == RowCombo;
    const std::string all = kAll[static_cast<int>(c.kind)];
    if (g.focus == RowStyle && g.typing < 0) how = (!c.afoot && c.kind == Kind::Scooter ? "Only these two are for it." : app.store.hasRide() ? "Only this vehicle has this one." : app.store.hasKind() ? "All " + all + " have this one." : !normalHere() ? "Your default style is only for the road." : "Your default, for vehicles without their own.") + std::string("   Left/Right: change");
    if (g.focus == RowStyle && g.typing < 0 && !c.afoot && byHand(c.kind)) how = "The only one for " + all + ".";
    if (g.focus == RowKind && g.typing < 0) how = "The style above comes up in all " + all + ".   Left/Right: on or off";
    if (g.focus == RowMine && g.typing < 0) how = "The style above comes up in every one like it.   Left/Right: on or off";
    if (isGauge(g.focus) && g.typing < 0) how = "For " + std::string(kStyleNames[static_cast<int>(c.look())]) + " wherever it's used.   Left/Right: on or off";
    if (toPick) how = "Enter: change   Right: default   Up/Down: choose";
    std::string leave = app.settingsKeyName;
    if (g.escCloses) leave += leave.empty() ? "Esc" : " or Esc";
    leave = leave.empty() ? "" : leave + ": close   ";
    leave += g.locked ? "Press F6 to use the mouse" : partsOf(c) > 1 ? "Drag a gauge to move it, Shift: all" : "Drag the speedometer to move it";
    if (g.editing >= 0) how = "Up/Down: choose   Left/Right: change   Shift: x10", leave = "Enter: save   Esc: cancel";
    if (g.padPrompts) {
        const std::string a = padName(KEROSENE_PAD_A), b = padName(KEROSENE_PAD_B);
        const bool toMove = g.focus == RowX || g.focus == RowY;
        if (!g.padNav) {
            how = "This setup can't keep the controller from the game.", leave = "Use the keyboard here.";
        } else if (g.editing >= 0 || g.typing >= 0) {
            how = g.typing >= 0 ? how : "D-pad up/down: choose   Left/right: change", leave = a + ": save   " + b + ": cancel";
        } else {
            how = g.focus == RowStyle || isSet(g.focus) || isGauge(g.focus) ? how.substr(0, how.find("Left/Right")) + padName(KEROSENE_PAD_A) + ": change   " + b + ": close" : (toPick ? "D-pad right: default   " + a + ": change   " : "D-pad: choose and change   " + a + ": select   ") + b + (g.confirm >= 0 ? ": cancel" : ": close");
            leave = !g.padFull ? "" : toMove ? "Right stick: move the speedometer" : padName(KEROSENE_PAD_LB) + " / " + padName(KEROSENE_PAD_RB) + ": next section";
        }
    }
    if (g.listening && g.picking != Pick::None) {
        const std::string waits = std::to_string(static_cast<int>(std::ceil(g.pickLeft))) + " s: cancel";
        how = g.picking == Pick::Key ? "Ctrl, Alt and Shift can be held with it. Esc: no key" : "Any two buttons. Esc: no buttons";
        leave = (g.padPrompts ? padName(KEROSENE_PAD_B) + " alone, or " : "") + waits;
    } else if (g.noteLeft > 0) {
        how = g.note;
    }
    if (!closing) {
        const std::string at = std::to_string(order(g.focus) + 1);
        p.text(kPad, 528, at.c_str(), 15, kText, kLeftMid);
        p.text(kPad + 6 + 9 * static_cast<float>(at.size()), 528, ("/  " + std::to_string(rowsIn(tab))).c_str(), 15, kQuiet, kLeftMid);
    }
    const bool nos = !app.view.nosKnown || !app.view.nosGuess;  // as the game has it, or there is none
    const std::string lines[] = {how, leave, app.gearReal ? (nos ? "" : "NOS level: estimated") : nos ? "Gear: estimated" : "NOS level and gear: estimated"};
    for (int i = 0; i < 3; i++)
        p.text(kPad, 551 + 16 * static_cast<float>(i), lines[i].c_str(), 12, i == 0 && g.noteLeft > 0 && !g.listening ? 0xFFFFFFFF : kSoft, kLeftMid);

    if (g.editing >= 0) {  // over the rows next to its colour
        const Span row = span(RowColor + g.editing);
        const float x = kPad, y = g.editing < 5 ? row.y + row.h + 4 : row.y - 116, w = kInner;
        p.box(x, y, w, 112, 4, 0x33264AFF, kPink, 1.5f);
        constexpr const char* names[] = {"Hue", "Saturation", "Brightness"};
        const float at[] = {g.mix.h / 360, g.mix.s, g.mix.v};
        const int shown[] = {static_cast<int>(std::lround(g.mix.h)) % 360, static_cast<int>(std::lround(100 * g.mix.s)), static_cast<int>(std::lround(100 * g.mix.v))};
        for (int i = 0; i < 3; i++) {
            const float top = y + 6 + 34 * static_cast<float>(i), bar = x + 92, wide = w - 92 - 58;
            if (i == g.part) p.box(x + 5, top, w - 10, 32, 3, white(0.14f), kPink, 2);
            p.text(x + 14, top + 16, names[i], 12, kText, KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE);
            p.text(x + w - 12, top + 16, (std::to_string(shown[i]) + (i ? "%" : "")).c_str(), 12, kText, KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE);
            const int pieces = i ? 1 : 6;
            for (int k = 0; k < pieces; k++) {
                Hsv from = g.mix, to = g.mix;
                if (i == 0) from = {60.0f * static_cast<float>(k), 1, 1}, to = {60.0f * static_cast<float>(k + 1), 1, 1};
                else if (i == 1) from.s = 0, to.s = 1;
                else from.v = 0, to.v = 1;
                KeroBoxStyleV1 ramp = {};
                ramp.fill = rgba(toRgb(from), 1), ramp.fill_to = rgba(toRgb(to), 1), ramp.horizontal = 1;
                p.box(bar + wide * static_cast<float>(k) / static_cast<float>(pieces), top + 11, wide / static_cast<float>(pieces), 10, ramp);
            }
            p.circle(bar + wide * at[i], top + 16, 8, 0, 0x05070BFF);
            p.circle(bar + wide * at[i], top + 16, 6.5f, 0, 0xFFFFFFFF);
        }
    }

    if (g.arrow && app.api == app.menu) {  // Windows' own pointer is hidden: draw one
        const Paint flat{app.api, g.mouseX, g.mouseY};
        const float tip[] = {0, 0, 0, 18, 4.5f, 14, 8, 21, 11, 19.5f, 7.6f, 12.8f, 13, 12.6f};
        flat.poly(tip, 7, 0xFFFFFFFF);
    }
}

bool idledOut() {
    if (g.idle < kIdleLimit) return false;
    close(Why::Idle);
    return true;
}

// One tick of an open panel.
void run(double dt) {
    g.idle += dt;
    KeroMouseStateV1 m = {};
    m.size = sizeof m;
    bool inFront = app.api->mouse_state(app.api->context, &m) == KEROSENE_OK;
    // Nothing reads as held while the window isn't in front, so a held key says it is.
    for (const uint32_t vk : kNavKeys) inFront = inFront || (key(vk) & KEROSENE_INPUT_DOWN);
    readPad();
    waitForPadMenu(dt);
    inFront = inFront || g.padOn;
    if (!inFront) {
        stopTyping();
        endDrag();
        endStick();
        g.listening = false, g.picking = Pick::None;
        g.notShown = 0, g.notShownTicks = 0;
        idledOut();
        return;
    }
    keepInputs();

    // Never hold the keys for a panel nobody can see.
    KeroHudInfoV1 info = {};
    info.size = sizeof info;
    const bool shown = app.api->hud_get_info(app.api->context, app.panelHud, &info) == KEROSENE_OK && info.on_screen;
    g.sinceDraw += dt;
    // With Kerosene, being drawn is being seen. The mod's own window says so itself, and needs a moment to come up.
    const bool own = app.api != app.menu;
    if (shown || (!own && g.sinceDraw < 0.3)) g.notShown = 0, g.notShownTicks = 0;
    else g.notShown += dt, g.notShownTicks++;
    if (g.notShown > (own ? 1.0 : 0.2) && g.notShownTicks > 5) {
        close(Why::NotShown);
        notify(app.api == app.menu ? "Turn on HUD Widgets in F4 > Settings to see the Vice Speedometer settings." : "The Vice Speedometer settings couldn't be shown.");
        return;
    }

    if (g.width != app.store.windowWidth() && g.drag == NoDrag) g.width = app.store.windowWidth(), chooseSide();
    const unsigned before = app.store.changes();
    g.locked = pointer.locked();
    g.arrow = !g.locked && m.inside && pointer.hidden();
    const float oldX = g.mouseX, oldY = g.mouseY;
    if (g.noteLeft > 0) g.noteLeft -= dt;
    if (g.listening) {
        endDrag();
        endStick();
        listen(dt);
        app.api->hud_redraw(app.api->context, app.panelHud);
        return;
    }
    settle();
    if (!readKeys()) return;
    settle();
    if (!readMouse(m) || !usePad(dt)) return;
    settle();
    moveByStick(dt);
    if (idledOut()) return;

    const bool moved = g.arrow && (oldX != g.mouseX || oldY != g.mouseY);
    bool touched = moved || before != app.store.changes() || m.pressed != 0;
    for (const uint32_t vk : kNavKeys) touched = touched || typedKey(vk);
    if ((g.redrawIn -= dt) <= 0 || touched || g.typing >= 0) {
        g.redrawIn = 0.1;
        app.api->hud_redraw(app.api->context, app.panelHud);
    }
}

}  // namespace

Pointer pointer = {pointerLocked, pointerHidden};

void reset() { g = State(), g_dpad = Dpad(); }
void leftVehicle() {
    if (g.open && g.padPrompts) close(Why::LeftCar);
}
bool isOpen() { return g.open; }
bool selectable(int row) { return usable(row); }
Area area() {
    if (overPause()) return {0, 0, kPauseList, kWindowH};
    return {panelX() - 24, 0, kW * zoom() + 48, std::min(kWindowH, kTop + kH * zoom() + 44)};
}
bool arrow() { return g.arrow; }
void pick(Pick what) {
    if (!g.open) return;
    stopTyping();
    g.focus = what == Pick::Key ? RowKey : RowCombo;
    g.confirm = -1, g.noteLeft = 0;
    g.listening = true, g.armed = false, g.picking = what;
    g.pickLeft = kPickLimit, g.armLeft = 3, g.pickHeld = g.pickSeen = 0;
}
bool busy() { return g.listening || g.padHolding; }
bool typesWith(uint32_t vk) {
    if (g.typing < 0) return false;
    return (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'F') || (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) || vk == VK_BACK ||
           vk == VK_RETURN || vk == VK_ESCAPE;
}
Part dragged() { return g.dragged; }
const char* dragLabel() { return g.label.empty() ? nullptr : g.label.c_str(); }

Colors shownColors() {
    Colors c = app.store.config().colors;
    uint32_t rgb = 0;
    if (typedColor(rgb)) c[static_cast<size_t>(g.typing)] = rgb;
    if (g.editing >= 0 && g.mixed) c[static_cast<size_t>(g.editing)] = toRgb(g.mix);
    return c;
}

void open() {
    if (g.open || !app.api) return;
    if (!app.panelHud) {
        notify("Vice Speedometer: the settings panel couldn't be made. Use F4 > Addons > Vice Speedometer.");
        return;
    }
    const bool held = g.dpadHolding;  // closed a moment ago and still holding: it just goes on
    g = State();
    g.open = true;
    g.padWait = !held && (app.padMenu || g_dpad.downFor > 0.15 || g_dpad.tapLeft > 0);  // the game takes 0.2 s to see a d-pad button as held
    g.width = app.store.windowWidth();
    if (!app.reading.inVehicle) app.store.leave();
    g.preset = std::min(2, static_cast<int>(app.store.config().anchor));
    settle();
    chooseSide();
    app.api->hud_set_visible(app.api->context, app.panelHud, 1);
    app.api->hud_redraw(app.api->context, app.panelHud);
    logText("panel opened");
}

void close(Why why) {
    if (why == Why::Shutdown || why == Why::EffectsOff || why == Why::MenuOpened) g.holding = g.padHolding = 0, g.dpadHolding = false;  // let go at once
    if (!g.open) return;
    stopTyping();
    endDrag();
    endStick();
    g.editing = g.confirm = -1;
    g.listening = false, g.picking = Pick::None;
    g.open = g.arrow = g.locked = false;
    if (app.api && (why == Why::Key || why == Why::Escape || why == Why::Button || why == Why::Click || why == Why::Pad)) {
        const uint32_t buttons = padState().buttons, two = static_cast<uint32_t>(app.store.config().openPad);
        const uint32_t closers = why == Why::Pad ? KEROSENE_PAD_A | KEROSENE_PAD_B : why == Why::Key && two && (buttons & two) == two ? two : 0u;
        g.padHolding = buttons & closers & ~static_cast<uint32_t>(KEROSENE_PAD_LT | KEROSENE_PAD_RT);
        g.padUpTicks = 0, g.padHoldLeft = 0.5;
        g.dpadHolding = !g.padWait && ((buttons & kDpad) || g_dpad.busy()), g.dpadHeld = 0;
        for (size_t i = 0; i < std::size(kNavKeys); i++)
            if (key(kNavKeys[i]) & KEROSENE_INPUT_DOWN) g.holding |= 1u << i;
        if (why == Why::Escape) g.holding |= 1u << 5;
        if (why == Why::Button) g.holding |= 1u << 4;
        if (why == Why::Click) g.holding |= kMouseBit;
        g.upTicks = 0, g.holdLeft = 1;
    }
    if (app.api) app.api->hud_set_visible(app.api->context, app.panelHud, 0);
    app.store.saveSettings();
    constexpr const char* names[] = {"its key", "Esc", "Close", "a click", "Kerosene's menu", "effects off", "clean mode", "death", "shutdown", "not on screen", "a fault", "a minute without input", "the controller", "leaving the vehicle"};
    logText((std::string("panel closed: ") + names[static_cast<int>(why)]).c_str());
}

void rideChanged() {
    if (!g.open) return;
    endDrag();
    settle();
    chooseSide();
}

void tick(double dt) {
    if (!app.api) return;
    const bool crashed = g.inTick || g.inDraw;
    g.inTick = g.inDraw = false;
    if (crashed && g.open) {
        close(Why::Fault);
        notify("Vice Speedometer: the settings panel had a problem and closed.");
        return;
    }
    g.inTick = true;
    g_dpad.update((padState().buttons & kDpad) != 0, dt);
    if (!g.open) {
        letGo(dt);
        g.inTick = false;
        return;
    }
    run(dt);
    g.inTick = false;
}

void KEROSENE_CALL draw(void*, const KeroHudFrameV1* frame) {
    if (!app.api || !frame) return;
    g.inDraw = true;
    g.sinceDraw = 0;
    if (g.open || (frame->flags & KEROSENE_FRAME_EDITING)) drawPanel(*frame);
    g.inDraw = false;
}

}  // namespace sp::panel
