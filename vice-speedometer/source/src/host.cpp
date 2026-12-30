#include "host.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include "app.h"
#include "cost.h"
#include "main.h"
#include "toast.h"
#include "overlay.h"
#include "pads.h"
#include "panel.h"

namespace sp::host {
namespace {

constexpr KeroHud kDial = 1, kPanel = 2;
struct Host {
    HMODULE module = nullptr;
    KeroseneApiV1 api{};
    KeroTickFn tick = nullptr;
    void* tickUser = nullptr;
    KeroHudDescV1 panel{};
    bool panelVisible = false, panelRedraw = false;
    DrawList* drawing = nullptr;  // where draw calls go; null outside a draw
    std::shared_ptr<const DrawList> list;
    float list0[4] = {};          // the part of the window it covers
    unsigned serial = 0;
    double time = 0;
    // Keys
    bool front = false;
    uint32_t keys[256] = {};
    KeyRepeat repeat[256];
    bool async[256] = {}, told[256] = {}, tapped[256] = {};  // told, tapped: by ViceHook's keyboard handler
    bool asked[256] = {};         // Windows was asked in the last frame
    double everyKeyFor = 0;       // seconds
    uint32_t mouse = 0, mousePressed = 0;
    pads::Pad pad;
    bool padInUse = false;
};
Host g;

bool gameInFront() {
    DWORD process = 0;
    const HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &process) && process == GetCurrentProcessId();
}
bool isHeld(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool pointerAt(float& x, float& y) {
    const overlay::Mouse m = overlay::mouse();
    x = m.x, y = m.y;
    return m.known;
}
// The controller's buttons come as keys too: they are read from the pad.
bool realKey(DWORD vk) { return vk >= 1 && vk < 255 && !(vk >= 0xC3 && vk <= 0xDA); }

void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL before, BOOL up) {
    if (!realKey(vk) || (!up && before && !g.told[vk])) return;  // a late repeat of a key already let go isn't a press
    if (!up && !g.told[vk]) g.tapped[vk] = true;
    g.told[vk] = !up;
}

// Asking Windows about one key is quick, about all of them 0.1 to 0.2 ms, more than everything else here together. Every one only
// while the panel is open. Else what the mod uses while driving, and what ViceHook has told of, for its release might never come.
bool wanted(int vk) {
    const auto k = static_cast<uint32_t>(vk);
    return vk <= VK_XBUTTON2 || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == 'W' || vk == 'S' || vk == static_cast<int>(kDefaultKey) || vk == app.store.config().openKey ||
           g.told[k] || g.tapped[k] || g.async[k] || g.keys[k];
}

void readKeys(double dt) {
    const bool every = panel::isOpen() || app.inPause || app.still || g.everyKeyFor > 0;
    g.everyKeyFor = std::max(0.0, g.everyKeyFor - dt);
    const bool was = std::exchange(g.front, windows.front());
    if (!g.front) {
        std::fill(std::begin(g.keys), std::end(g.keys), 0u);
        std::fill(std::begin(g.told), std::end(g.told), false);
        std::fill(std::begin(g.tapped), std::end(g.tapped), false);
        std::fill(std::begin(g.asked), std::end(g.asked), false);
        g.mouse = g.mousePressed = 0;
        return;
    }
    VhMouse m = {};
    m.size = sizeof m;
    const uint32_t clicks = getMouseState(&m) ? m.buttons : 0;
    bool anyKey = false;
    for (int vk = 1; vk < 255; vk++) {
        if (!realKey(static_cast<DWORD>(vk))) continue;
        if (!every && !wanted(vk)) {
            g.asked[vk] = false;
            continue;
        }
        const bool before = std::exchange(g.asked[vk], true) || g.told[vk] || g.tapped[vk], held = windows.held(vk);
        if (g.async[vk] && !held) g.told[vk] = false;  // its release never came
        g.async[vk] = held;
        const uint32_t click = vk == VK_LBUTTON ? 1u : vk == VK_RBUTTON ? 2u : vk == VK_MBUTTON ? 4u : 0u;
        const bool down = held || g.told[vk] || (clicks & click);
        if (!was || !before) g.repeat[vk].settle(down), g.keys[vk] = down ? static_cast<uint32_t>(KEROSENE_INPUT_DOWN) : 0u;
        else g.keys[vk] = g.repeat[vk].update(dt, down, g.tapped[vk]);
        g.tapped[vk] = false;
        anyKey = anyKey || (g.keys[vk] & KEROSENE_INPUT_PRESSED);
    }
    const auto bits = [](uint32_t what) {
        return ((g.keys[VK_LBUTTON] & what) ? 1u : 0u) | ((g.keys[VK_RBUTTON] & what) ? 2u : 0u) | ((g.keys[VK_MBUTTON] & what) ? 4u : 0u);
    };
    g.mouse = bits(KEROSENE_INPUT_DOWN), g.mousePressed = bits(KEROSENE_INPUT_PRESSED);
    if (anyKey) g.padInUse = false;
}

void readPad() {
    pads::Pad pad = windows.pad();
    if (VhPad v = {}; !pad.connected && !app.still && getPadState(&v)) {  // one only the layer can see; asked for on the game's thread only
        const auto stick = [](SHORT s) { return std::max(-1.0f, static_cast<float>(s) / 32767); };
        pad.connected = true, pad.sony = getPadKind() == VH_PAD_PLAYSTATION, pad.buttons = v.buttons & 0xF3FFu;
        pad.lx = stick(v.thumbLX), pad.ly = stick(v.thumbLY), pad.rx = stick(v.thumbRX), pad.ry = stick(v.thumbRY);
        pad.lt = static_cast<float>(v.leftTrigger) / 255, pad.rt = static_cast<float>(v.rightTrigger) / 255;
        pads::finish(pad);
    }
    if (!g.front) pad = {};
    if (pads::touched(g.pad, pad) || pad.lt > 0.3f || pad.rt > 0.3f) g.padInUse = true;
    if (!pad.connected) g.padInUse = false;
    g.pad = pad;
}

void drawPanel() {
    if (!g.panelVisible) return;
    if (g.panelRedraw || !g.list) {
        g.panelRedraw = false;
        auto list = std::make_shared<DrawList>();
        KeroHudFrameV1 f = {};
        f.size = sizeof f, f.hud = kPanel, f.width = app.store.windowWidth(), f.height = kWindowH, f.scale = 1, f.window_width = f.width, f.window_height = f.height, f.time = g.time;
        const panel::Area a = panel::area();
        record(*list, [&f] { g.panel.draw(g.panel.user, &f); });
        g.list = std::move(list), g.serial++;
        g.list0[0] = a.x, g.list0[1] = a.y, g.list0[2] = a.w, g.list0[3] = a.h;
    }
    overlay::publishPanel(g.list, g.list0, g.serial, panel::arrow());
}

template <typename Call>
void draw(Call call) {
    if (g.drawing) g.drawing->emplace_back(std::move(call));
}

void fill(KeroseneApiV1& t) {
    t.size = sizeof t, t.abi_major = KEROSENE_ADDON_ABI_MAJOR, t.abi_minor = 3, t.context = &g;
    t.log = [](void*, int32_t, const char* text) { logText(text); };
    t.notify = [](void*, const char* text) {
        toast::show(text);
    };
    t.get_state = [](void*) -> uint32_t { return app.menu ? app.menu->get_state(app.menu->context) : 0; };
    t.get_data_dir = [](void*, char* out, uint32_t n) -> int32_t {
        wchar_t path[1024] = {};
        const DWORD length = GetModuleFileNameW(g.module, path, 1024);
        const std::wstring full(path, length < 1024 ? length : 0);
        const size_t slash = full.find_last_of(L'\\');
        const std::string folder = slash == std::wstring::npos ? "" : settingsFolder(full.substr(0, slash + 1));
        if (folder.empty() || folder.size() >= n) return KEROSENE_ERROR;
        memcpy(out, folder.c_str(), folder.size() + 1);
        return KEROSENE_OK;
    };
    t.register_tick = [](void*, KeroTickFn fn, void* user) -> int32_t { g.tick = fn, g.tickUser = user; return KEROSENE_OK; };
    t.model_kind = [](void*, uint64_t key) -> int32_t { return key > 0xFFFF ? KEROSENE_ENTITY_VEHICLE : -1; };  // asked only about the vehicle the player is in

    // The dial has its window already (overlay.h); the panel's is drawn there from a list.
    t.hud_create = [](void*, const KeroHudDescV1* d) -> KeroHud {
        if (strcmp(d->id, "panel")) return kDial;
        g.panel = *d;
        return kPanel;
    };
    t.hud_set_visible = [](void*, KeroHud h, int32_t on) -> int32_t {
        if (h != kPanel) return KEROSENE_OK;
        g.panelVisible = on != 0, g.panelRedraw = true;
        if (!on) g.list.reset(), overlay::publishPanel(nullptr, g.list0, ++g.serial, false);
        return KEROSENE_OK;
    };
    t.hud_redraw = [](void*, KeroHud h) -> int32_t { if (h == kPanel) g.panelRedraw = true; return KEROSENE_OK; };
    t.hud_get_info = [](void*, KeroHud h, KeroHudInfoV1* out) -> int32_t {
        out->enabled = 1, out->on_screen = h != kPanel || !g.front || windows.panelShown();  // away from the game it waits
        out->scale = out->opacity = 1;
        return KEROSENE_OK;
    };

    t.key_state = [](void*, uint32_t vk) -> uint32_t { return vk < 256 ? g.keys[vk] : 0; };
    t.key_modifiers = [](void*) -> uint32_t {
        const auto down = [](int vk) { return (g.keys[vk] & KEROSENE_INPUT_DOWN) != 0; };
        return (down(VK_CONTROL) ? KEROSENE_MOD_CTRL : 0u) | (down(VK_MENU) ? KEROSENE_MOD_ALT : 0u) | (down(VK_SHIFT) ? KEROSENE_MOD_SHIFT : 0u);
    };
    t.block_key = [](void*, uint32_t vk) -> int32_t { return blockGameKey(static_cast<int>(vk)), KEROSENE_OK; };
    t.input_capture = [](void*, uint32_t what) -> uint32_t {
        // Of the pad only the d-pad, A and B can be kept here; the rest is Source::holdControls's.
        if (what & KEROSENE_CAPTURE_PAD) what = (what & ~static_cast<uint32_t>(KEROSENE_CAPTURE_PAD)) | KEROSENE_CAPTURE_PAD_NAV;
        const uint32_t block = ((what & KEROSENE_CAPTURE_KEYBOARD) ? VH_BLOCK_KEYBOARD : 0u) | ((what & KEROSENE_CAPTURE_PAD_NAV) ? VH_BLOCK_PAD_NAV : 0u) |
                               ((what & KEROSENE_CAPTURE_MOUSE) ? VH_BLOCK_MOUSE : 0u);
        if (block) blockGameInput(block);
        if (app.menu && what) app.menu->input_capture(app.menu->context, what);  // Kerosene also strips a pad the layer reads itself
        return what;
    };
    t.pad_state = [](void*, KeroPadStateV1* out) -> int32_t {
        const uint32_t size = out->size;
        *out = {};
        out->size = size;
        if (!g.pad.connected) return KEROSENE_ERROR;
        out->connected = 1, out->in_use = g.padInUse, out->kind = g.pad.sony ? KEROSENE_PAD_KIND_PLAYSTATION : KEROSENE_PAD_KIND_XBOX;
        out->buttons = g.pad.buttons, out->left_x = g.pad.lx, out->left_y = g.pad.ly, out->right_x = g.pad.rx, out->right_y = g.pad.ry;
        out->left_trigger = g.pad.lt, out->right_trigger = g.pad.rt;
        return KEROSENE_OK;
    };
    t.mouse_state = [](void*, KeroMouseStateV1* out) -> int32_t {
        const uint32_t size = out->size;
        *out = {};
        out->size = size;
        if (!g.front) return KEROSENE_ERROR;
        const bool known = windows.pointer(out->x, out->y);
        out->inside = known && out->x >= 0 && out->x < 1 && out->y >= 0 && out->y < 1;
        out->buttons = g.mouse, out->pressed = g.mousePressed;
        return KEROSENE_OK;
    };
    t.input_name = [](void*, uint32_t vk, uint32_t mods, uint32_t pad, char* out, uint32_t n) -> uint32_t {
        const std::string name = vk ? keyName(vk, mods) : padNames(pad, g.pad.sony || !g.pad.connected);
        if (n) out[name.copy(out, n - 1)] = 0;
        return static_cast<uint32_t>(name.size());
    };

    t.draw_box = [](void*, float x, float y, float w, float h, const KeroBoxStyleV1* s) {
        draw([=, style = *s](const KeroseneApiV1* k) { k->draw_box(k->context, x, y, w, h, &style); });
    };
    t.draw_line = [](void*, float x0, float y0, float x1, float y1, float w, uint32_t c) {
        draw([=](const KeroseneApiV1* k) { k->draw_line(k->context, x0, y0, x1, y1, w, c); });
    };
    t.draw_lines = [](void*, const float* xy, uint32_t n, float w, uint32_t c, int32_t closed) {
        draw([=, at = std::vector<float>(xy, xy + 2 * static_cast<size_t>(n))](const KeroseneApiV1* k) { k->draw_lines(k->context, at.data(), n, w, c, closed); });
    };
    t.draw_poly = [](void*, const float* xy, uint32_t n, uint32_t c) {
        draw([=, at = std::vector<float>(xy, xy + 2 * static_cast<size_t>(n))](const KeroseneApiV1* k) { k->draw_poly(k->context, at.data(), n, c); });
    };
    t.draw_circle = [](void*, float x, float y, float r, float w, uint32_t c) {
        draw([=](const KeroseneApiV1* k) { k->draw_circle(k->context, x, y, r, w, c); });
    };
    t.draw_arc = [](void*, float x, float y, float r, float w, float from, float to, uint32_t c) {
        draw([=](const KeroseneApiV1* k) { k->draw_arc(k->context, x, y, r, w, from, to, c); });
    };
    t.draw_text_ex = [](void*, float x, float y, const char* text, const KeroTextStyleV1* s) {
        draw([=, words = std::string(text), style = *s](const KeroseneApiV1* k) { k->draw_text_ex(k->context, x, y, words.c_str(), &style); });
    };
}

std::string narrow(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(std::max(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

}  // namespace

Windows windows = {gameInFront, isHeld, pads::now, pointerAt, overlay::panelShown};

uint32_t KeyRepeat::update(double dt, bool down, bool tapped) {
    if (!down) {
        const bool was = std::exchange(was_, false);
        return tapped && !was ? static_cast<uint32_t>(KEROSENE_INPUT_PRESSED) : 0u;  // down and up again between two frames
    }
    if (!std::exchange(was_, true)) return held_ = 0, next_ = 0.45, static_cast<uint32_t>(KEROSENE_INPUT_DOWN | KEROSENE_INPUT_PRESSED);
    held_ += dt;
    if (next_ <= 0 || held_ < next_) return KEROSENE_INPUT_DOWN;
    next_ = held_ + 0.05;
    return KEROSENE_INPUT_DOWN | KEROSENE_INPUT_REPEATED;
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

std::string settingsFolder(const std::wstring& beside) {
    const std::wstring mine = beside + L"Speedometer\\", old = beside + L"Kerosene\\addons\\moddev.speedometer\\";
    const auto there = [](const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; };
    if (!CreateDirectoryW(mine.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return {};
    if (!there(mine + L"config.ini") && there(old + L"config.ini")) {
        // Copies: the old ones stay for whoever goes back to 1.2. config.ini last: it says the rest is done.
        // Something 1.3 already has is kept.
        bool all = true;
        for (const wchar_t* name : {L"odometer.txt", L"cars.txt", L"config.ini"})
            all = all && (there(mine + name) || !there(old + name) || CopyFileW((old + name).c_str(), (mine + name).c_str(), TRUE));
        logText(all ? "the settings, the distance and the cars learnt were brought over from Kerosene's folder"
                    : "couldn't bring over everything from Kerosene's folder: trying again the next time");
        if (!all) return {};  // nothing is saved in this session, or it would be taken for the player's
    }
    return narrow(mine);
}

const KeroseneApiV1* table() {
    if (!g.api.size) fill(g.api);
    return &g.api;
}
void begin(HINSTANCE__* module) {
    g = Host();
    g.module = module;
    fill(g.api);
    keyboardHandlerUnregister(onKey);  // a start that crashed may have left it
    keyboardHandlerRegister(onKey);
    pads::start();
}
void end() {
    keyboardHandlerUnregister(onKey);
    pads::stop();
    g.tick = nullptr, g.panelVisible = false, g.list.reset();
}
void record(DrawList& list, const std::function<void()>& drawing) {
    g.drawing = &list;
    drawing();
    g.drawing = nullptr;
}
void settle() { g.front = false; }
void watchKeys() { g.everyKeyFor = 2; }
void beat(double dt) {
    g.drawing = nullptr;  // the last draw may have crashed half way
    g.time += dt;
    readKeys(dt);
    readPad();
    if (!app.still) cost.end(Cost::Keys);  // the script loop's own only
    if (g.tick) g.tick(g.tickUser, dt);
    drawPanel();
}

}  // namespace sp::host
