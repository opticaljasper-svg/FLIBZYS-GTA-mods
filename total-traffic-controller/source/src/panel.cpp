#include "panel.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <utility>

#include "brain.h"
#include "controls.h"
#include "gamemem.h"
#include "mod.h"
#include "natives.h"
#include "overlay.h"
#include "paint.h"

namespace vt::panel {
namespace {

using sp::Paint;
using sp::white;

// As the game's own settings: tabs, one row under another, the chosen one white.
constexpr float kW = 460, kH = 672, kTop = 16, kSide = 24, kPad = 22, kInner = kW - 2 * kPad, kRight = kW - kPad - 10;
constexpr float kRowsY = 114, kRowH = 39.4f, kTabY = 54, kTabH = 26, kSlant = 6;
constexpr uint32_t kText = 0xF4EEF7FF, kSoft = 0xDCD0E4FF, kQuiet = 0xB9A9C6FF, kPink = 0xFF86B7FF, kDark = 0x2C2138FF;
constexpr float kArrowX = kRight - 38, kPickX = 176, kDefaultX = 356;
constexpr float kBarX = kRight - 156, kBarW = 100;  // the sliders
constexpr float kPauseList = 545;  // how wide VISE's list is in the pause menu

enum RowId { RowClose, RowLevel, RowReset = RowLevel + kShownRows, RowKey, RowCombo, RowPad, RowPreview, RowShow, RowOnly, RowPatriots, RowCount };
constexpr struct {
    int first;
    const char* name;
    float w;
    const char* about;
} kTabs[] = {{RowLevel, "TRAFFIC", 86, "How much of each kind of vehicle is on the road."}, {RowKey, "CONTROLS", 94, "What opens and closes this menu."}, {RowPreview, "TEST", 60, "Look at the added vehicles. Some are never in traffic."}};
constexpr int kTabCount = static_cast<int>(std::size(kTabs));
int tabOf(int row) {
    int tab = 0;
    for (int i = 0; i < kTabCount; i++)
        if (row >= kTabs[i].first) tab = i;
    return tab;
}
int rowsIn(int tab) { return (tab + 1 < kTabCount ? kTabs[tab + 1].first : static_cast<int>(RowCount)) - kTabs[tab].first; }

// The keys that move round the panel: kept from the game while it's open.
constexpr int kNavKeys[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE};
constexpr double kIdleLimit = 60;  // closed after this long without input: the arrows, Enter and Esc mustn't stay taken for ever
constexpr double kPickLimit = 8;   // waiting for a new key or buttons
constexpr uint32_t kDpad = KEROSENE_PAD_UP | KEROSENE_PAD_DOWN | KEROSENE_PAD_LEFT | KEROSENE_PAD_RIGHT;
// D-pad, A, B, LB and RB: what the panel itself is moved with.
constexpr uint32_t kPanelButtons = 0x330F;

enum Input : uint32_t { Down = 1, Pressed = 2, Repeated = 4 };
class KeyRepeat {
public:
    uint32_t update(double dt, bool down, bool tapped) {
        if (!down) {
            const bool was = std::exchange(was_, false);
            return tapped && !was ? Pressed : 0u;  // down and up again between two frames
        }
        if (!std::exchange(was_, true)) return held_ = 0, next_ = 0.45, Down | Pressed;
        held_ += dt;
        if (next_ <= 0 || held_ < next_) return Down;
        next_ = held_ + 0.05;
        return Down | Repeated;
    }
    void settle(bool down) { was_ = down, held_ = next_ = 0; }  // as it is, without a press

private:
    bool was_ = false;
    double held_ = 0, next_ = 0;
};

// The d-pad, also with the panel closed. The game waits to see whether a press is a tap: its controls get one from 0.03 to 0.18 s
// after the button is up (recorded in the game for Vice Speedometer). Taking or giving back the controls in the middle would cut it.
struct Dpad {
    bool down = false;
    double downFor = 0, tapLeft = 0;
    void update(bool now, double dt) {
        tapLeft = down && !now ? 0.25 : std::max(0.0, tapLeft - dt);
        downFor = now ? downFor + dt : 0;
        down = now;
    }
    bool busy() const { return down || tapLeft > 0; }
};

enum class Pick { None, Key, Pad };

std::atomic<bool> g_tapped[256];  // by ViceHook's keyboard handler, which may be on another thread
struct State {
    // Inputs, also with the panel closed
    bool front = false, still = false;
    uint32_t keys[256] = {};
    KeyRepeat repeat[256];
    sp::pads::Pad pad;
    bool padInUse = false;
    Dpad dpad;
    bool canHold = false, holdAsked = false;
    uint32_t openWas = ~0u;  // the pad as it was, for the combo
    // The panel
    bool open = false, inPause = false;
    int focus = RowLevel;
    double idle = 0, notShown = 0;
    int notShownTicks = 0;
    bool arrow = false, locked = false;
    float mouseX = 0, mouseY = 0;
    int confirm = -1, dragging = -1;  // dragging: the row whose slider the mouse has
    double confirmLeft = 0;
    std::string note;
    double noteLeft = 0;
    uint32_t padIgnore = ~0u, padHeld = 0, padDir = 0;  // padIgnore: held since before it opened, until let go
    double dirIn = 0;
    bool padWait = false;  // a d-pad menu of the game's was already opening when the panel did: it ends first
    double padWaited = 0;
    // Waiting for a new key or buttons. picking None: it's over, waiting for everything to be let go
    bool listening = false, armed = false;
    Pick picking = Pick::None;
    double pickLeft = 0, armLeft = 0;
    uint32_t pickIgnore = 0, pickHeld = 0, pickSeen = 0;
    // After closing: what is still held stays kept from the game until it's up
    bool after = false;
    double afterFor = 0;
    int upTicks = 0;
    bool inBeat = false;   // still set when the next one starts: the last one crashed
    double otherIn = 0;
    unsigned serial = 0;
    std::shared_ptr<const Scene> shown;
};
State g;

bool gameInFront() {
    DWORD process = 0;
    const HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &process) && process == GetCurrentProcessId();
}
bool isHeld(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool mouseAt(float& x, float& y) {
    const overlay::Mouse m = overlay::mouse();
    x = m.x, y = m.y;
    return m.known;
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
// Vice Speedometer's panel is the only window of its kind this tall: its gauges are under half the screen high.
bool speedometerPanel() {
    // This thread is the game's, which may see the screen scaled; windowPixels() is in real pixels.
    const DPI_AWARENESS_CONTEXT before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    bool found = false;
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"ModDevSpeedometerDial", nullptr)) != nullptr;) {
        RECT r;
        DWORD process = 0;
        GetWindowThreadProcessId(w, &process);
        if (process == GetCurrentProcessId() && IsWindowVisible(w) && GetWindowRect(w, &r) && static_cast<float>(r.bottom - r.top) > 0.55f * overlay::windowPixels() && overlay::windowPixels() > 0) { found = true; break; }
    }
    if (before) SetThreadDpiAwarenessContext(before);
    return found;
}

// The controller's buttons may come as keys too: they are read from the pad.
bool realKey(DWORD vk) { return vk >= 1 && vk < 255 && !(vk >= 0xC3 && vk <= 0xDA); }
void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL before, BOOL up) {
    if (realKey(vk) && !up && !before) g_tapped[vk] = true;
}

uint32_t key(int vk) { return g.keys[vk & 255]; }
bool pressed(int vk) { return (key(vk) & Pressed) != 0; }
bool typed(int vk) { return (key(vk) & (Pressed | Repeated)) != 0; }
uint32_t modifiers() {
    return ((key(VK_CONTROL) & Down) ? KEROSENE_MOD_CTRL : 0u) | ((key(VK_MENU) & Down) ? KEROSENE_MOD_ALT : 0u) | ((key(VK_SHIFT) & Down) ? KEROSENE_MOD_SHIFT : 0u);
}
std::string padName(uint32_t button) { return padNames(button, g.pad.sony || !g.pad.connected); }

void readKeys(double dt) {
    const bool was = std::exchange(g.front, windows.front());
    for (int vk = 1; vk < 255; vk++) {
        const bool tapped = g_tapped[vk].exchange(false);
        if (!realKey(static_cast<DWORD>(vk))) continue;
        const bool down = g.front && windows.held(vk);
        if (!g.front) g.keys[vk] = 0;
        else if (!was) g.repeat[vk].settle(down), g.keys[vk] = down ? Down : 0u;
        else g.keys[vk] = g.repeat[vk].update(dt, down, tapped);
        if (g.keys[vk] & Pressed) g.padInUse = false;
    }
}
void readPad() {
    sp::pads::Pad pad = windows.pad();
    if (VhPad v = {}; !pad.connected && !g.still && getPadState(&v)) {  // one only the layer can see; asked for on the game's thread only
        const auto stick = [](SHORT s) { return std::max(-1.0f, static_cast<float>(s) / 32767); };
        pad.connected = true, pad.sony = getPadKind() == VH_PAD_PLAYSTATION, pad.buttons = v.buttons & 0xF3FFu;
        pad.lx = stick(v.thumbLX), pad.ly = stick(v.thumbLY), pad.rx = stick(v.thumbRX), pad.ry = stick(v.thumbRY);
        pad.lt = static_cast<float>(v.leftTrigger) / 255, pad.rt = static_cast<float>(v.rightTrigger) / 255;
        sp::pads::finish(pad);
    }
    if (!g.front) pad = {};
    if (sp::pads::touched(g.pad, pad)) g.padInUse = true;
    if (!pad.connected) g.padInUse = false;
    g.pad = pad;
}

// ---------- Keeping things from the game ----------
// Everything but driving and walking, by the game's own switch for each control, whichever device it's on.
void holdControls() {
    if (g.still) return;  // the pause menu has the controls
    if (!std::exchange(g.holdAsked, true)) g.canHold = nativeExists(0xF863094301664992ull);
    if (!g.canHold) return;
    // FALSE: each control alone, not the ones that go with it, or driving might go too. All of them are listed.
    for (const uint32_t control : sp::kOtherControls) PAD::DISABLE_CONTROL_ACTION(0, control, FALSE);
}
void capture(bool keyboard, bool mouse, bool pad) {
    const uint32_t block = (keyboard ? VH_BLOCK_KEYBOARD : 0u) | (mouse ? VH_BLOCK_MOUSE : 0u) | (pad ? VH_BLOCK_PAD_NAV : 0u);
    if (block) blockGameInput(block);
    if (!g.still && block) keroseneCapture((keyboard ? KEROSENE_CAPTURE_KEYBOARD : 0u) | (mouse ? KEROSENE_CAPTURE_MOUSE : 0u) | (pad ? KEROSENE_CAPTURE_PAD_NAV : 0u));
}
void keepInputs() {
    for (const int vk : kNavKeys) blockGameKey(vk);
    if (!g.padWait) holdControls();
    capture(g.listening, true, g.padInUse && !g.padWait);
}
// A d-pad menu loses its picture for good if its controls go while it's opening (seen in the game with the radio). So one that has
// begun is left to end: the d-pad up, its tap over and the menu gone. Until then the pad does nothing in the panel.
void waitForPadMenu(double dt) {
    if (!g.padWait) return;
    const bool busy = g.dpad.busy();
    g.padWaited = busy ? 0 : g.padWaited + dt;
    g.padWait = busy || ((sp::gamemem::readMenus() & sp::gamemem::kPadMenu) && g.padWaited < 5);
    if (g.padWait) g.padIgnore |= g.pad.buttons;
}
// After closing: the keys and buttons that closed it, or the game would open its pause menu with them.
void letGo(double dt) {
    if (!g.after) return;
    if (!g.padWait) holdControls();
    capture(false, true, !g.padWait);
    bool down = g.dpad.busy() || (g.pad.buttons & (KEROSENE_PAD_A | KEROSENE_PAD_B | KEROSENE_PAD_R3)) || (key(VK_LBUTTON) & Down);
    for (const int vk : kNavKeys) blockGameKey(vk), down = down || (key(vk) & Down);
    g.upTicks = down ? 0 : g.upTicks + 1;
    g.afterFor += dt;
    if (g.upTicks >= 2 || g.afterFor > (g.dpad.busy() ? 10 : 1.5)) g.after = false;
}

// ---------- The rows ----------
void tell(const std::string& text) { g.note = text, g.noteLeft = 6; }
bool setKey(int vk, int mods) {
    if (vk && !usableKey(vk)) return false;
    openers.key = vk, openers.mods = vk ? mods : 0;
    openersChanged();
    return true;
}
bool setPad(int buttons) {
    if (buttons && !usablePad(buttons)) return false;
    openers.pad = buttons;
    openersChanged();
    return true;
}
std::string openKeyName() { return openers.key ? keyName(static_cast<uint32_t>(openers.key), static_cast<uint32_t>(openers.mods)) : ""; }
std::string openPadName() { return openers.pad ? padName(static_cast<uint32_t>(openers.pad)) : ""; }
void startPicking(Pick what) {
    g.confirm = -1, g.noteLeft = 0;
    g.listening = true, g.armed = false, g.picking = what;
    g.pickLeft = kPickLimit, g.armLeft = 3, g.pickHeld = g.pickSeen = 0;
}

void change(int row, int step) {
    if (row == RowPatriots) {
        setOnlyPatriots(step > 0);
    } else if (row == RowOnly) {
        setOnlyAdded(step > 0);
    } else if (row >= RowLevel && row < RowReset) {
        const int i = kShown[row - RowLevel];
        setAmount(i, amountOf(i) + step * kStep);
    } else if (row == RowPad) {
        if (openers.padOn != (step > 0)) openers.padOn = step > 0, openersChanged();
    } else if (row == RowKey || row == RowCombo) {
        if (step > 0) row == RowKey ? setKey(kDefaultKey, 0) : setPad(kDefaultPad), tell("Back to " + (row == RowKey ? openKeyName() : openPadName()));
    } else if (row == RowPreview) {
        previewStep(step);
    }
}
// Enter, Cross or a click on a row. FALSE when it closed the panel.
bool activate(int row, Why why) {
    if (row != RowReset) g.confirm = -1;
    if (row == RowClose) return close(why), false;
    if (row >= RowLevel && row < RowReset) {
        setAmount(kShown[row - RowLevel], kUsual);
    }
    switch (row) {
    case RowOnly: setOnlyAdded(!onlyAdded()); break;
    case RowPatriots: setOnlyPatriots(!onlyPatriots()); break;
    case RowReset:
        if (g.confirm != RowReset) { g.confirm = RowReset, g.confirmLeft = 4; break; }
        g.confirm = -1, resetLevels(), tell("Every row is back to Normal.");
        break;
    case RowKey: startPicking(Pick::Key); break;
    case RowCombo: startPicking(Pick::Pad); break;
    case RowPad: openers.padOn = !openers.padOn, openersChanged(); break;
    case RowPreview: previewStep(1); break;
    case RowShow:
        previewShow();
        tell(g.inPause ? "It will be in front of you when you go back to the game." : "On its way: it will be parked in front of you.");
        break;
    default: break;
    }
    return true;
}

// ---------- A new key or new buttons ----------
bool isModifier(int vk) { return (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN; }
void stopPicking(const std::string& what) {
    g.picking = Pick::None, g.armed = false, g.armLeft = 3;
    tell(what);
}
void listen(double dt) {
    g.idle = 0;
    if (!g.armed) {  // what started or ended it must be let go first
        bool down = g.pad.buttons != 0;
        for (int vk = VK_BACK; vk < 255 && !down; vk++) down = (key(vk) & Down) != 0;
        if (down && (g.armLeft -= dt) > 0) return;
        g.armed = true, g.pickIgnore = g.pad.buttons, g.pickHeld = g.pickSeen = 0;
        if (g.picking == Pick::None) g.listening = false, g.padIgnore = g.pad.buttons, g.padHeld = 0;
        return;
    }
    const bool wantsKey = g.picking == Pick::Key;
    if (pressed(VK_ESCAPE)) {
        wantsKey ? setKey(0, 0) : setPad(0);
        const bool other = openers.key || (openers.pad && openers.padOn);
        return stopPicking(other ? wantsKey ? "No key opens this panel now." : "No buttons open this panel now." : "Cleared. With nothing else set, Home opens this.");
    }
    for (int vk = VK_BACK; wantsKey && vk < 255; vk++) {
        if (isModifier(vk) || !pressed(vk)) continue;
        return stopPicking(setKey(vk, static_cast<int>(modifiers())) ? "Keyboard key: " + openKeyName() : "That key is taken or can't be used. Nothing changed.");
    }
    g.pickIgnore &= g.pad.buttons;
    const uint32_t held = g.pad.buttons & ~g.pickIgnore;
    if (held != std::exchange(g.pickHeld, held)) g.pickLeft = kPickLimit;
    if (!wantsKey && std::bitset<32>(held).count() == 2)
        return stopPicking(setPad(static_cast<int>(held)) ? "Controller combo: " + openPadName() : padName(held) + " is taken. Nothing changed.");
    if (!held && g.pickSeen == KEROSENE_PAD_B) return stopPicking("Cancelled. Nothing changed.");
    g.pickSeen = held ? g.pickSeen | held : 0;
    if ((g.pickLeft -= dt) <= 0) stopPicking("Nothing chosen in time. Nothing changed.");
}

// ---------- Keys, controller, mouse. FALSE when the panel closed ----------
bool useKeys() {
    for (const int vk : kNavKeys)
        if (typed(vk)) g.idle = g.noteLeft = 0;
    if (pressed(VK_ESCAPE)) return close(Why::Escape), false;
    if (typed(VK_UP)) g.focus = (g.focus + RowCount - 1) % RowCount, g.confirm = -1;
    if (typed(VK_DOWN)) g.focus = (g.focus + 1) % RowCount, g.confirm = -1;
    if (typed(VK_LEFT)) change(g.focus, -1);
    if (typed(VK_RIGHT)) change(g.focus, 1);
    return !pressed(VK_RETURN) || activate(g.focus, Why::Button);
}
bool usePad(double dt) {
    g.padIgnore = g.pad.connected ? g.padIgnore & g.pad.buttons : ~0u;
    uint32_t held = g.pad.buttons & ~g.padIgnore;
    if (g.pad.buttons & (KEROSENE_PAD_L3 | KEROSENE_PAD_R3)) held &= ~kDpad;  // part of a combo, this mod's or another's
    const uint32_t hit = held & ~std::exchange(g.padHeld, held);
    if (hit) g.idle = g.noteLeft = 0;
    uint32_t dir = 0;
    for (const uint32_t d : {KEROSENE_PAD_UP, KEROSENE_PAD_DOWN, KEROSENE_PAD_LEFT, KEROSENE_PAD_RIGHT})
        if (hit & d) dir = g.padDir = d, g.dirIn = 0.4;
    if (!(held & g.padDir)) g.padDir = 0;
    else if (!dir && (g.dirIn -= dt) <= 0) dir = g.padDir, g.dirIn = 0.12, g.idle = 0;

    if (hit & KEROSENE_PAD_B) {
        if (g.confirm >= 0) return g.confirm = -1, true;
        return close(Why::Pad), false;
    }
    if (dir == KEROSENE_PAD_UP) g.focus = (g.focus + RowCount - 1) % RowCount, g.confirm = -1;
    if (dir == KEROSENE_PAD_DOWN) g.focus = (g.focus + 1) % RowCount, g.confirm = -1;
    if (hit & (KEROSENE_PAD_LB | KEROSENE_PAD_RB)) g.focus = kTabs[(tabOf(g.focus) + (hit & KEROSENE_PAD_RB ? 1 : kTabCount - 1)) % kTabCount].first, g.confirm = -1;
    if (dir == KEROSENE_PAD_LEFT) change(g.focus, -1);
    if (dir == KEROSENE_PAD_RIGHT) change(g.focus, 1);
    return !(hit & KEROSENE_PAD_A) || activate(g.focus, Why::Pad);
}

float width() { return overlay::windowWidth() > 0 ? overlay::windowWidth() : 1920; }
// Bigger in a small window, or it couldn't be read; never bigger than the window.
float zoom() {
    const float pixels = overlay::windowPixels(), big = pixels > 0 ? std::clamp(1080 / pixels, 1.0f, 1.5f) : 1.0f;
    return std::max(0.5f, std::min({big, (kWindowH - 2 * kTop) / kH, (width() - 2 * kSide) / kW}));
}
float tabX(int tab, bool pad) {
    float x = kPad + (pad ? 32.0f : 0.0f);
    for (int i = 0; i < tab; i++) x += kTabs[i].w + 3;
    return x;
}
bool useMouse() {
    g.locked = windows.pointerLocked();
    float mx = 0, my = 0;
    const bool known = !g.locked && windows.mouse(mx, my), inside = known && mx >= 0 && mx < 1 && my >= 0 && my < 1;
    g.arrow = inside && windows.pointerHidden();
    if (!(key(VK_LBUTTON) & Down) || !known) g.dragging = -1;
    const auto drag = [&] {
        const int to = static_cast<int>(std::lround(std::clamp(((mx * width() - kSide) / zoom() - kBarX) / kBarW, 0.0f, 1.0f) * (kMostAmount / kStep))) * kStep;
        setAmount(kShown[g.dragging - RowLevel], to);
    };
    if (g.dragging >= 0 && !pressed(VK_LBUTTON)) return g.idle = 0, drag(), true;
    if (!inside) return true;
    if (std::fabs(mx - g.mouseX) + std::fabs(my - g.mouseY) > 0.002f) g.mouseX = mx, g.mouseY = my;
    if (!pressed(VK_LBUTTON)) return true;
    const float x = (mx * width() - kSide) / zoom(), y = (my * kWindowH - kTop) / zoom();
    if (x < 0 || x >= kW || y < 0 || y >= kH) return true;
    g.idle = 0;
    if (y >= 14 && y < 46) return x < kW - kPad - 66 || activate(RowClose, Why::Click);
    for (int i = 0; i < kTabCount; i++)
        if (y >= kTabY && y < kTabY + kTabH && x >= tabX(i, g.padInUse) && x < tabX(i, g.padInUse) + kTabs[i].w) return g.focus = kTabs[i].first, g.confirm = -1, true;
    const int tab = tabOf(g.focus), at = static_cast<int>(std::floor((y - kRowsY) / kRowH));
    if (at < 0 || at >= rowsIn(tab)) return true;
    const int row = g.focus = kTabs[tab].first + at;
    if (row < RowReset) {
        g.confirm = -1;
        if (x >= kBarX - 8 && x < kBarX + kBarW + 8) g.dragging = row, drag();
        return true;
    }
    if (row == RowPreview && x >= kArrowX) return change(row, x < kArrowX + 22 ? -1 : 1), true;
    if ((row == RowKey || row == RowCombo) && x >= kDefaultX) return change(row, 1), true;
    return activate(row, Why::Click);
}

// Opens and closes it with the player's key or buttons.
void watchOpeners(bool menuOpen) {
    int vk = openers.key, mods = openers.mods;
    const uint32_t two = openers.padOn ? static_cast<uint32_t>(openers.pad) : 0;
    if (!vk && !two) vk = kDefaultKey, mods = 0;  // or nothing would ever open it again
    const uint32_t now = g.pad.connected ? g.pad.buttons : 0, was = std::exchange(g.openWas, now);
    bool hit = two && (now & two) == two && (was & two) != two;
    // Both are buttons the panel is moved with: in there they do that, and Circle or CLOSE closes it.
    if (g.open && !(two & ~kPanelButtons)) hit = false;
    if (vk && !menuOpen) {
        blockGameKey(vk);
        const uint32_t held = modifiers(), want = static_cast<uint32_t>(mods);
        // Shift may be down as well, for who sprints
        if (pressed(vk) && (held & want) == want && !(held & ~(want | KEROSENE_MOD_SHIFT))) hit = true;
    }
    if (!hit || menuOpen || g.listening) return;
    if (g.open) close(Why::Key);
    else if (!g.still) open(false);
}

// One frame of an open panel.
void run(double dt) {
    g.idle += dt;
    if (!g.front) {
        g.listening = false, g.picking = Pick::None, g.notShown = 0, g.notShownTicks = 0;
        if (g.idle > kIdleLimit) close(Why::Idle);
        return;
    }
    waitForPadMenu(dt);
    keepInputs();
    if (windows.shown()) g.notShown = 0, g.notShownTicks = 0;
    else g.notShown += dt, g.notShownTicks++;
    if (g.notShown > 1.5 && g.notShownTicks > 5) {  // never hold the keys for a panel nobody can see
        close(Why::NotShown);
        if (!g.still) notify("FLIBZY's Total Traffic Controller: its settings couldn't be shown.");
        return;
    }
    if ((g.otherIn -= dt) <= 0) {
        g.otherIn = 0.2;
        if (windows.otherPanel()) return close(Why::OtherPanel);  // both would move with the same buttons
    }
    if (g.noteLeft > 0) g.noteLeft -= dt;
    if (g.confirm >= 0 && (g.confirmLeft -= dt) <= 0) g.confirm = -1;
    if (g.listening) return listen(dt);
    if (!useKeys() || !useMouse() || !usePad(dt)) return;
    if (g.idle > kIdleLimit) close(Why::Idle);
}

bool same(const Scene& a, const Scene& b) {
    if (a.x != b.x || a.zoom != b.zoom || a.overPause != b.overPause || a.pad != b.pad || a.note != b.note || a.tab != b.tab || a.focus != b.focus || a.left != b.left || a.right != b.right || a.lines.size() != b.lines.size()) return false;
    for (int i = 0; i < 3; i++)
        if (a.help[i] != b.help[i]) return false;
    for (size_t i = 0; i < a.lines.size(); i++) {
        const Line &l = a.lines[i], &m = b.lines[i];
        if (l.kind != m.kind || l.name != m.name || l.about != m.about || l.value != m.value || l.at != m.at || l.of != m.of || l.on != m.on || l.asking != m.asking) return false;
    }
    return true;
}
void publish() {
    float box[4] = {};
    if (!g.open) {
        if (std::exchange(g.shown, nullptr)) overlay::publish(nullptr, box, ++g.serial, false);
        return;
    }
    Scene now = scene();
    if (!g.shown || !same(now, *g.shown)) g.shown = std::make_shared<const Scene>(std::move(now)), g.serial++;
    area(box);
    overlay::publish(g.shown, box, g.serial, g.arrow);
}

// ---------- Drawing ----------
constexpr uint32_t kLeftMid = KEROSENE_TEXT_LEFT | KEROSENE_TEXT_MIDDLE, kRightMid = KEROSENE_TEXT_RIGHT | KEROSENE_TEXT_MIDDLE, kCentre = KEROSENE_TEXT_CENTER | KEROSENE_TEXT_MIDDLE;

void chevron(const Paint& p, float x, float y, float side, uint32_t color) {
    const float xy[] = {x - 3 * side, y - 5.5f, x + 3 * side, y, x - 3 * side, y + 5.5f};
    p.lines(xy, 3, 1.8f, color);
}
void button(const Paint& p, float x, float y, float w, float h, const char* text, uint32_t color) {
    p.box(x, y, w, h, 3, 0x2C213866, (color & 0xFFFFFF00) | 0x66);
    p.text(x + w / 2, y + h / 2, text, 13, color, kCentre);
}
void drawLine(const Paint& p, const Line& l, float y, uint32_t ink) {
    p.text(kPad + 10, y - 9, l.name.c_str(), 15, ink, kLeftMid);
    p.text(kPad + 10, y + 11, l.about.c_str(), 11.5f, ink == kDark ? kDark : kSoft, kLeftMid);
    switch (l.kind) {
    case Line::Choice:
        p.text(kArrowX - 58, y, l.value.c_str(), 15, ink, kRightMid);
        p.text(kArrowX - 6, y, (std::to_string(l.at) + " / " + std::to_string(l.of)).c_str(), l.of > 9 ? 12.0f : 15.0f, ink, kRightMid);
        chevron(p, kArrowX + 8, y, -1, ink), chevron(p, kArrowX + 30, y, 1, ink);
        break;
    case Line::Slider: {
        const float part = l.of ? static_cast<float>(l.at) / static_cast<float>(l.of) : 0, to = kBarX + kBarW * part, middle = kBarX + kBarW / 2;
        p.text(kRight, y, l.value.c_str(), 14, ink, kRightMid);
        p.box(middle - 1, y - 9, 2, 18, 0, ink);  // the game's usual
        p.box(kBarX - 1.5f, y - 5.5f, kBarW + 3, 11, 0, kDark);
        p.box(kBarX, y - 4, kBarW, 8, 0, 0x9C82AAFF);
        if (part > 0) p.box(kBarX, y - 4, kBarW * part, 8, 0, kPink);
        p.box(to - 4, y - 9.5f, 8, 19, 0, kDark);
        p.box(to - 2.5f, y - 8, 5, 16, 0, 0xFFFFFFFF);
        break;
    }
    case Line::Toggle:
        p.text(kRight - 52, y, l.on ? "On" : "Off", 15, ink, kRightMid);
        p.box(kRight - 42, y - 11, 42, 22, 11, l.on ? kPink : 0x8D7899FF, kDark, 1.2f);
        p.circle(kRight - (l.on ? 11.5f : 30.5f), y, 8.5f, 0, 0xFFFFFFFF);
        break;
    case Line::Action: chevron(p, kRight - 6, y, 1, ink); break;
    case Line::Picker:
        if (l.asking) {
            p.box(kPickX, y - 13, kRight - kPickX, 26, 3, kDark, kPink, 2);
            p.text((kPickX + kRight) / 2, y, l.value.c_str(), 13, kText, kCentre);
        } else {
            button(p, kPickX, y - 13, kDefaultX - kPickX - 6, 26, l.value.c_str(), ink);
            button(p, kDefaultX, y - 13, kRight - kDefaultX, 26, "Default", ink);
        }
        break;
    }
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

}  // namespace

Windows windows = {gameInFront, isHeld, sp::pads::now, mouseAt, overlay::shown, pointerLocked, pointerHidden, speedometerPanel};

void draw(const KeroseneApiV1* api, const Scene& s) {
    if (s.overPause) Paint{api}.box(0, 0, kPauseList, kWindowH, 0, 0x20202CFF);  // covers the pause menu's list
    const Paint p{api, s.x, kTop, s.zoom};
    Paint big = p;  // narrow capitals, as in the game's headings
    big.font = KEROSENE_FONT_CONDENSED;
    KeroBoxStyleV1 back = {};
    back.fill = 0x6A4275FA, back.fill_to = 0x40305AFA, back.radius = 6;
    back.shadow = 0x00000080, back.shadow_size = 40, back.shadow_y = 14;
    p.box(0, 0, kW, kH, back);
    KeroBoxStyleV1 light = {};  // brighter at the right, as there
    light.fill = 0xB4609A02, light.fill_to = 0xB4609A60, light.horizontal = 1, light.radius = 6;
    p.box(0, 0, kW, kH, light);
    palm(p, 374, kH, 150, 0x4B3463FF), palm(p, 296, kH, 96, 0x4B3463FF);

    big.text(kPad, 32, "FLIBZY'S TOTAL TRAFFIC CONTROLLER", 21, 0xFFFFFFFF, kLeftMid);
    const bool closing = s.focus < 0;
    p.box(kW - kPad - 66, 17, 66, 28, 3, closing ? 0xFAF8FBFF : 0x2C213866, closing ? kDark : white(0.35f), closing ? 2.0f : 1.0f);
    big.text(kW - kPad - 33, 31, "CLOSE", 15, closing ? kDark : kText, kCentre);
    for (int i = 0; i < kTabCount; i++) {
        const float x = tabX(i, s.pad), w = kTabs[i].w, shape[] = {x + kSlant, kTabY, x + w, kTabY, x + w - kSlant, kTabY + kTabH, x, kTabY + kTabH};
        p.poly(shape, 4, i == s.tab ? 0xFAF8FBFF : white(0.13f));
        big.text(x + w / 2, kTabY + kTabH / 2, kTabs[i].name, 16, i == s.tab ? kDark : kText, kCentre);
    }
    if (s.pad) {
        const float ends[] = {kPad, tabX(kTabCount - 1, true) + kTabs[kTabCount - 1].w + 5};
        for (int i = 0; i < 2; i++) {
            p.box(ends[i], kTabY + 3, 27, 20, 5, 0xFAF8FBFF, kDark, 1.2f);
            big.text(ends[i] + 13.5f, kTabY + 13, (i ? s.right : s.left).c_str(), 14, kDark, kCentre);
        }
    }
    p.text(kPad, 97, kTabs[s.tab].about, 13, kSoft, kLeftMid);
    // The lines between the rows, and the chosen one: white, fading to the right
    const int count = static_cast<int>(s.lines.size());
    for (int i = 0; i < count; i++) p.box(kPad, kRowsY + kRowH * static_cast<float>(i + 1) - 0.5f, kInner, 1, 0, white(0.16f));
    if (!closing) {
        const float y = kRowsY + kRowH * static_cast<float>(s.focus);
        p.box(kPad, y, kInner * 0.5f, kRowH, 0, 0xFAF8FBFF);
        KeroBoxStyleV1 fade = {};
        fade.fill = 0xFAF8FBFF, fade.fill_to = 0xFAF8FB8C, fade.horizontal = 1;
        p.box(kPad + kInner * 0.5f, y, kInner * 0.5f, kRowH, fade);
        const std::string at = std::to_string(s.focus + 1);
        p.text(kPad, 604, at.c_str(), 15, kText, kLeftMid);
        p.text(kPad + 6 + 9 * static_cast<float>(at.size()), 604, ("/  " + std::to_string(count)).c_str(), 15, kQuiet, kLeftMid);
    }
    for (int i = 0; i < count; i++) drawLine(p, s.lines[static_cast<size_t>(i)], kRowsY + kRowH * (static_cast<float>(i) + 0.5f), i == s.focus ? kDark : kText);
    for (int i = 0; i < 3; i++) p.text(kPad, 625 + 16 * static_cast<float>(i), s.help[i].c_str(), 12, i == 0 && s.note ? 0xFFFFFFFF : kSoft, kLeftMid);
}

bool allOff() {
    for (int i = Everyday; i < Kinds; i++)
        if (i != Custom && levelOf(i) != Off) return false;  // that one does nothing yet
    return true;
}
const char* kindHelp(int kind) {
    const int level = levelOf(kind);
    if (onlyPatriots()) return "Nothin' but Patriots is on in TEST: this waits until it's off.";
    if (kind == All) return level == Off ? "Off: no traffic at all." : level == Normal ? "Normal: as busy as the game makes it." : level < Normal ? "Quieter roads than the game's own." : "Busier roads, up to twice the game's own.";
    if (kind == Parked) return level == Off ? "Off: none. Shows on streets you haven't reached yet." : "Shows on streets you haven't reached yet.";
    if (onlyAdded() && levelOf(Extra) == Off) return kind == Extra ? "No cars now: this is off, and Only added cars in TEST is on." : "No cars now: Additional Traffic Spawns is off.";
    if (kind == Extra) return level == Off ? "Off: only cars the game spawns by default." : allOff() || onlyAdded() ? "Only our extra cars come now. How many: Traffic density." : level == Normal ? "Normal: about one car in four is one of ours." : level < Normal ? "Fewer of our extra cars." : "At Max about half the traffic, more if the others are lower.";
    if (level == Off) return "Off: none of the game's own. Ours go by Additional Traffic Spawns.";
    if (level < Normal) return "A smaller share of the traffic. Fewer cars: Traffic density.";
    if (level == Normal) return "Normal: as the game has them. For only these, turn all others off.";
    return amountOf(kind) == kMostAmount ? "Max: nearly every car. Give it a minute or two of driving." : "More of these, in place of others. Takes a minute or two.";
}

Scene scene() {
    Scene s;
    s.zoom = zoom(), s.x = kSide, s.overPause = g.inPause, s.pad = g.padInUse, s.tab = tabOf(g.focus), s.focus = g.focus - kTabs[s.tab].first;
    if (g.focus == RowClose) s.focus = -1;
    const std::string a = padName(KEROSENE_PAD_A), b = padName(KEROSENE_PAD_B);
    if (s.pad) s.left = padName(KEROSENE_PAD_LB), s.right = padName(KEROSENE_PAD_RB);
    const char* model = "";
    if (s.tab == 0) {
        for (const int i : kShown) {
            Line l;
            l.name = kRowNames[i], l.about = kRowAbout[i], l.kind = Line::Slider, l.at = amountOf(i), l.of = kMostAmount;
            l.value = l.at == 0 ? "Off" : l.at == kUsual ? "Normal" : l.at == kMostAmount && !hasPercent(i) ? "Max" : std::to_string(l.at) + "%";
            s.lines.push_back(l);
        }
        Line l;
        l.kind = Line::Action, l.name = g.confirm == RowReset ? (s.pad ? "Press " + a : std::string("Press Enter")) + " again to reset" : "Reset to default";
        l.about = "Puts every row back to Normal";
        s.lines.push_back(l);
    } else if (s.tab == 1) {
        for (const Pick kind : {Pick::Key, Pick::Pad}) {
            Line l;
            l.kind = Line::Picker, l.name = kind == Pick::Key ? "Keyboard key" : "Controller combo", l.value = kind == Pick::Key ? openKeyName() : openPadName();
            l.about = kind == Pick::Key ? "Opens this menu" : "Hold one, press other";
            if (l.value.empty()) l.value = "None";
            if (g.listening && g.picking == kind) {
                l.asking = true;
                l.value = kind == Pick::Key ? "Press a key..." : g.pickHeld ? padName(g.pickHeld) + " + ..." : "Hold one button, press another...";
            }
            s.lines.push_back(l);
        }
        Line l;
        l.kind = Line::Toggle, l.name = "Controller shortcut", l.about = "Off: only the keyboard key opens this menu", l.on = openers.padOn;
        s.lines.push_back(l);
    } else {
        Line l;
        const int at = previewStep(0);
        l.name = "Vehicle", l.about = "Pick one to see", l.value = previewName(at, &model), l.at = at + 1, l.of = previewCount();
        s.lines.push_back(l);
        l = {};
        l.kind = Line::Action, l.name = "Park it in front of me", l.about = "Without a driver, so you can walk around it";
        s.lines.push_back(l);
        l = {};
        l.kind = Line::Toggle, l.name = "Only added cars", l.about = "Hides the game's own traffic", l.on = onlyAdded();
        s.lines.push_back(l);
        l = {};
        l.kind = Line::Toggle, l.name = "Nothin' but Patriots", l.about = "All the Patriots. All the time.", l.on = onlyPatriots();
        s.lines.push_back(l);
    }

    // What the row does, how to use it, and how to leave
    const int row = g.focus;
    s.help[0] = row == RowClose ? "Close the settings."
              : onlyPatriots() && row == RowLevel + int{All} ? "Nothin' but Patriots is on in TEST: this waits until it's off."
              : row == RowLevel + int{All} ? levelOf(All) == Off ? "Off: nobody drives. Cars already here go as you drive away." : "Everything that drives. Off: no traffic. Normal: as the game has it."
              : row < RowReset ? kindHelp(kShown[row - RowLevel])
              : row == RowOnly ? onlyAdded() && levelOf(Extra) == Off ? "No cars now: Additional Traffic Spawns is off." : "On: only what this mod adds. Traffic density still counts."
              : row == RowPatriots ? onlyPatriots() ? "All other traffic goes as you drive on. Buses stay." : "On: every car is a Patriot. Off again after a restart."
              : row == RowReset ? "Every row back to Normal."
              : row == RowKey ? "The key that opens and closes this."
              : row == RowCombo ? "The two buttons that open this."
              : row == RowPad ? "Off: only the keyboard key opens this."
              : row == RowPreview ? std::string("The game calls it ") + model + "."
                                  : "Parked, without a driver, to have a look at it.";
    const bool pick = row == RowKey || row == RowCombo;
    std::string key = openKeyName();
    if (s.pad) {
        s.help[1] = (pick ? "D-pad right: default   " + a + ": change   " : "D-pad: choose and change   " + a + (g.focus >= RowLevel && g.focus < RowReset ? ": Normal   " : ": select   ")) + b + (g.confirm >= 0 ? ": cancel" : ": close");
        s.help[2] = s.left + " / " + s.right + ": next section";
    } else {
        s.help[1] = pick ? "Enter: change   Right: default   Up/Down: choose" : g.focus >= RowLevel && g.focus < RowReset ? "Up/Down: choose   Left/Right: change   Enter: Normal" : "Up/Down: choose   Left/Right: change   Enter: select";
        s.help[2] = (key.empty() || g.inPause ? "Esc" : key + " or Esc") + ": close" + (g.locked ? "   Press F6 to use the mouse" : "");
    }
    if (g.listening && g.picking != Pick::None) {
        const std::string waits = std::to_string(static_cast<int>(std::ceil(g.pickLeft))) + " s: cancel";
        s.help[0] = g.picking == Pick::Key ? "Ctrl, Alt and Shift can be held with it. Esc: no key" : "Any two buttons. Esc: no buttons";
        s.help[1] = (g.pad.connected ? b + " alone, or " : "") + waits, s.help[2].clear();
    } else if (g.noteLeft > 0) {
        s.help[0] = g.note, s.note = true;
    }
    return s;
}

void area(float (&out)[4]) {
    if (g.inPause) out[0] = out[1] = 0, out[2] = kPauseList, out[3] = kWindowH;
    else out[0] = 0, out[1] = 0, out[2] = kW * zoom() + kSide + 24, out[3] = std::min(kWindowH, kTop + kH * zoom() + 44);
}

bool isOpen() { return g.open; }
void settle() { g.front = false; }
bool closersHeld() {
    bool held = (g.pad.buttons & (KEROSENE_PAD_A | KEROSENE_PAD_B)) != 0;
    for (const int vk : {VK_ESCAPE, VK_RETURN, VK_LBUTTON}) held = held || (key(vk) & Down);
    return held;
}

void open(bool inPause) {
    if (g.open) return;
    if (!inPause && windows.otherPanel()) return say("the settings weren't opened: Vice Speedometer's are open");
    const bool holding = g.after;  // closed a moment ago and still holding: it just goes on
    g.open = true, g.inPause = inPause, g.after = false, g.focus = RowLevel;
    g.idle = g.notShown = g.noteLeft = g.confirmLeft = 0, g.notShownTicks = 0, g.confirm = g.dragging = -1, g.otherIn = 0.2;
    g.listening = g.armed = g.arrow = false, g.picking = Pick::None;
    g.padIgnore = ~0u, g.padHeld = g.padDir = 0;
    // The game takes 0.2 s to see a d-pad button as held
    g.padWait = !inPause && !holding && ((sp::gamemem::readMenus() & sp::gamemem::kPadMenu) || g.dpad.downFor > 0.15 || g.dpad.tapLeft > 0), g.padWaited = 0;
    say(inPause ? "settings opened from the pause menu" : "settings opened");
}

void close(Why why) {
    if (!g.open) return;
    g.open = g.arrow = g.listening = false, g.picking = Pick::None, g.confirm = g.dragging = -1;
    g.after = why == Why::Key || why == Why::Escape || why == Why::Button || why == Why::Click || why == Why::Pad;
    g.afterFor = 0, g.upTicks = 0;
    constexpr const char* names[] = {"its key or combo", "Esc", "CLOSE", "a click", "the controller", "Kerosene's menu", "the speedometer's settings", "the mod or the pause menu went away", "not on the screen", "a fault", "a minute without input"};
    say("settings closed: %s", names[static_cast<int>(why)]);
    publish();
}

void begin(HINSTANCE__*) {
    keyboardHandlerUnregister(onKey);  // a start that crashed may have left it
    keyboardHandlerRegister(onKey);
    sp::pads::start();
    say(sp::gamemem::open() ? "the game's menus: build known" : "the game's menus: not the build it knows");
    overlay::start();
}
void end() {
    keyboardHandlerUnregister(onKey);
    g.after = false;
    close(Why::Shutdown);
    overlay::stop();
    sp::pads::stop();
    g = State();  // the game's memory stays known: adding vehicles needs it too
}

void beat(double dt, bool still) {
    if (std::exchange(g.inBeat, true) && g.open) close(Why::Fault);
    g.still = still;
    readKeys(dt);
    readPad();
    g.dpad.update((g.pad.buttons & kDpad) != 0, dt);
    const bool menuOpen = !still && keroseneMenuOpen();
    if (menuOpen) close(Why::KeroseneMenu);
    watchOpeners(menuOpen);
    if (g.open) run(dt);
    else letGo(dt);
    publish();
    if (const std::string said = overlay::report(); !said.empty()) say("%s", said.c_str());
    g.inBeat = false;
}

// XInput's bits, the left stick as the d-pad, and one bit above them while the pad is there: VISE leaves a controller that isn't there alone for
// two seconds, and would miss what is pressed meanwhile (seen with 1.1.0).
int listButtons(bool taken) {
    constexpr int kThere = 0x10000;
    const sp::pads::Pad pad = windows.pad();
    if (!pad.connected || !pad.sony) return 0;
    if (taken) return kThere;
    uint32_t buttons = pad.buttons & (KEROSENE_PAD_UP | KEROSENE_PAD_DOWN | KEROSENE_PAD_A | KEROSENE_PAD_B);
    if (pad.ly > 0.43f) buttons |= KEROSENE_PAD_UP;
    if (pad.ly < -0.43f) buttons |= KEROSENE_PAD_DOWN;
    return kThere | static_cast<int>(buttons);
}

std::string keyName(uint32_t vk, uint32_t mods) {
    std::string name;
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) name = static_cast<char>(vk);
    else if (vk >= VK_F1 && vk <= VK_F24) name = "F" + std::to_string(vk - VK_F1 + 1);
    else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) name = "Num " + std::to_string(vk - VK_NUMPAD0);
    constexpr struct { uint32_t vk; const char* name; } named[] = {
        {VK_END, "End"}, {VK_HOME, "Home"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_SPACE, "Space"}, {VK_TAB, "Tab"},
        {VK_BACK, "Backspace"}, {VK_PAUSE, "Pause"}, {VK_SCROLL, "Scroll Lock"}, {VK_CAPITAL, "Caps Lock"}, {VK_NUMLOCK, "Num Lock"}, {VK_SNAPSHOT, "Print Screen"}, {VK_APPS, "Menu"},
        {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"}, {VK_SUBTRACT, "Num -"}, {VK_DECIMAL, "Num ."}, {VK_DIVIDE, "Num /"}};
    for (const auto& n : named)
        if (n.vk == vk) name = n.name;
    if (name.empty()) {  // the punctuation keys: what the player's keyboard writes with them
        const UINT c = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
        name = c > 32 && c < 127 ? std::string(1, static_cast<char>(c)) : "Key " + std::to_string(vk);
    }
    return std::string(mods & KEROSENE_MOD_CTRL ? "Ctrl+" : "") + (mods & KEROSENE_MOD_ALT ? "Alt+" : "") + (mods & KEROSENE_MOD_SHIFT ? "Shift+" : "") + name;
}

std::string padNames(uint32_t buttons, bool sony) {
    constexpr struct { uint32_t bit; const char* xbox; const char* sony; } all[] = {
        {KEROSENE_PAD_L3, "LS", "L3"}, {KEROSENE_PAD_R3, "RS", "R3"}, {KEROSENE_PAD_LT, "LT", "L2"}, {KEROSENE_PAD_RT, "RT", "R2"}, {KEROSENE_PAD_LB, "LB", "L1"}, {KEROSENE_PAD_RB, "RB", "R1"},
        {KEROSENE_PAD_BACK, "View", "Create"}, {KEROSENE_PAD_START, "Menu", "Options"}, {KEROSENE_PAD_A, "A", "Cross"}, {KEROSENE_PAD_B, "B", "Circle"}, {KEROSENE_PAD_X, "X", "Square"},
        {KEROSENE_PAD_Y, "Y", "Triangle"}, {KEROSENE_PAD_UP, "Up", "Up"}, {KEROSENE_PAD_DOWN, "Down", "Down"}, {KEROSENE_PAD_LEFT, "Left", "Left"}, {KEROSENE_PAD_RIGHT, "Right", "Right"}};
    std::string s;
    for (const auto& b : all)
        if (buttons & b.bit) s += (s.empty() ? "" : " + ") + std::string(sony ? b.sony : b.xbox);
    return s;
}

}  // namespace vt::panel
