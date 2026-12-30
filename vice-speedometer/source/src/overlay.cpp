#include "overlay.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "canvas.h"
#include "dial.h"
#include "gamemem.h"

namespace sp::overlay {
namespace {

constexpr wchar_t kClass[] = L"ModDevSpeedometerDial";
constexpr double kSlow = 0.1, kStopped = 0.3;  // seconds without a tick: with a menu flag up, and without one
constexpr DWORD kFrameMs = 15;

struct PanelScene {
    std::shared_ptr<const host::DrawList> list;
    float area[4] = {};
    unsigned serial = 0;
    bool arrow = false;
};
struct Shared {
    std::mutex lock;
    Scene scene;           // under the lock
    PanelScene panel;      // under the lock
    Mouse mouse;           // under the lock
    double panelPublished = 0;  // under the lock
    std::string report;    // under the lock
    double published = 0;  // under the lock
    std::thread thread;
    HANDLE stop = nullptr;
    std::atomic<bool> up{false}, panelUp{false};
    std::atomic<unsigned> drawings{0};
    std::atomic<float> width{0}, pixels{0};
};
Shared& shared() {
    static Shared* s = new Shared;  // never destroyed: the thread may still be there when the game exits
    return *s;
}
double clockNow() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t), QueryPerformanceFrequency(&f);
    return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}
void say(const std::string& text) {
    const std::lock_guard<std::mutex> hold(shared().lock);
    shared().report = text;
}

// A picture in memory that a window can be made of.
class Sheet {
public:
    ~Sheet() { drop(); }
    bool fit(int w, int h) {
        if (w == w_ && h == h_ && bitmap_) return true;
        drop();
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof info.bmiHeader, info.bmiHeader.biWidth = w, info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1, info.bmiHeader.biBitCount = 32;
        dc_ = CreateCompatibleDC(nullptr);
        bitmap_ = dc_ ? CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0) : nullptr;
        if (!bitmap_) return drop(), false;
        old_ = SelectObject(dc_, bitmap_);
        w_ = w, h_ = h;
        return true;
    }
    HDC dc() const { return dc_; }
    const uint32_t* pixels() const { return static_cast<const uint32_t*>(bits_); }

private:
    void drop() {
        if (dc_ && old_) SelectObject(dc_, old_);
        if (bitmap_) DeleteObject(bitmap_);
        if (dc_) DeleteDC(dc_);
        dc_ = nullptr, bitmap_ = nullptr, old_ = nullptr, bits_ = nullptr, w_ = h_ = 0;
    }
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_ = nullptr;
    void* bits_ = nullptr;
    int w_ = 0, h_ = 0;
};

// The part of the window the dial needs, in units: its box, and its label while it's dragged.
struct Area {
    float x, y, w, h;
};
bool labelled(const Scene& s, Part part) { return !s.label.empty() && (part == Part::Both || part == (s.labelOf == Part::Both ? Part::Speed : s.labelOf)); }
Area areaOf(const Scene& s, Part part, float width) {
    const Place p = gaugePlace(s.config, width, part);
    float x0 = static_cast<float>(p.x) - 2, y0 = static_cast<float>(p.y) - 2, x1 = x0 + p.w + 4, y1 = y0 + p.h + 4;
    if (labelled(s, part)) y0 = std::min(y0, static_cast<float>(p.y) - 40), x0 = std::min(x0, x1 - 128), x1 = std::max(x1, x0 + 128);
    x0 = std::max(0.0f, x0), y0 = std::max(0.0f, y0);
    return {x0, y0, std::min(x1, width) - x0, std::min(y1, kWindowH) - y0};
}

template <typename Draw>
bool paintWith(Canvas2D& canvas, Sheet& sheet, float x, float y, float zoom, int w, int h, Draw draw, Still* still = nullptr) {
    if (!sheet.fit(w, h) || !canvas.begin(sheet.dc(), w, h, x, y, zoom, still)) return false;
    draw(canvas.api());
    const bool ok = canvas.end();
    GdiFlush();
    return ok;
}
bool paintList(Canvas2D& canvas, Sheet& sheet, const host::DrawList& list, const float (&area)[4], float zoom, int w, int h) {
    return paintWith(canvas, sheet, area[0], area[1], zoom, w, h, [&](const KeroseneApiV1* k) {
        for (const auto& call : list) call(k);
    });
}
bool paint(Canvas2D& canvas, Sheet& sheet, const Scene& s, float width, float zoom, Area area, int w, int h, Part part, Still* still = nullptr) {
    return paintWith(canvas, sheet, area.x, area.y, zoom, w, h, [&](const KeroseneApiV1* k) {
        dial::draw(k, s.config.look(), hiddenOf(s.config), s.colors, opacityOf(s.config), gaugePlace(s.config, width, part), width, s.view, unitOf(s.config), labelled(s, part) ? s.label.c_str() : nullptr, part);
    }, still);
}

// The wheels of the gauges turn all the time; the round dial's odometer changes with every tenth.
int64_t odometerSteps(const Scene& s) {
    if (s.config.look() == Style::Fruit) return 0;  // it has none
    const int64_t steps = wheelSteps(s.view.metres, unitOf(s.config));
    return s.config.look() == Style::Classic || s.config.look() == Style::Muscle || steps < 0 ? steps : steps / 32;
}
bool sameCraft(Style style, const DialView& v, const DialView& u) {
    if (style == Style::Fruit) return true;
    const auto by = [](float a, float b, float d) { return std::fabs(a - b) < d; };
    if (onRoad(v.kind) && onRoad(u.kind) && (style < Style::Yacht || style >= Style::Rental)) return true;  // none of this is on them
    if (style == Style::Yacht || (v.kind == Kind::Boat && style < Style::Yacht))  // it shows the compass and the hull; a boat always rocks
        return v.kind == u.kind && v.poseKnown == u.poseKnown && by(v.heading, u.heading, 0.1f) && v.hullKnown == u.hullKnown && by(v.hull, u.hull, 0.5f);
    return v.kind == u.kind && v.poseKnown == u.poseKnown && by(v.heading, u.heading, 0.1f) && by(v.pitch, u.pitch, 0.05f) && by(v.roll, u.roll, 0.1f) &&
           v.altitudeKnown == u.altitudeKnown && by(v.feet, u.feet, 0.3f) && v.climbKnown == u.climbKnown && by(v.climb, u.climb, 8) &&
           v.hullKnown == u.hullKnown && by(v.hull, u.hull, 0.5f) && v.legs == u.legs;
}
bool same(const Scene& a, const Scene& b) {
    const DialView &v = a.view, &u = b.view;
    return a.config == b.config && a.colors == b.colors && a.label == b.label && a.labelOf == b.labelOf && (a.config.look() == Style::Fruit || (std::fabs(v.needle - u.needle) < 0.002f && v.axis == u.axis)) &&
           speedNumber(v.mph, unitOf(a.config)) == speedNumber(u.mph, unitOf(b.config)) && v.gear == u.gear && v.lever == u.lever && v.fuelKnown == u.fuelKnown && v.battery == u.battery && (!v.battery || std::fabs(v.power - u.power) < 0.1f) && v.ready == u.ready && v.regen == u.regen && v.parkingBrake == u.parkingBrake && v.healthKnown == u.healthKnown && std::fabs(v.health - u.health) < 0.5f && v.fuelGuess == u.fuelGuess && v.nosKnown == u.nosKnown && v.nosGuess == u.nosGuess &&
           std::fabs(v.fuel - u.fuel) < 0.2f && std::fabs(v.nos - u.nos) < 0.2f && odometerSteps(a) == odometerSteps(b) &&
           ((a.config.look() >= Style::Superbike && a.config.look() < Style::Fruit) || (a.config.look() == Style::Neon && (road(a.config) || a.config.kind == Kind::Boat)) || (std::fabs(v.mph - u.mph) < 0.05f && v.topMph == u.topMph)) &&
           sameCraft(a.config.look(), v, u) &&
           v.lowBeam == u.lowBeam && v.highBeam == u.highBeam && v.checkEngine == u.checkEngine && v.left == u.left && v.right == u.right;
}

struct Search {
    HWND found;
    LONG area;
};
BOOL CALLBACK lookAt(HWND h, LPARAM out) {
    DWORD process = 0;
    wchar_t name[64] = {};
    RECT r;
    GetWindowThreadProcessId(h, &process);
    if (process != GetCurrentProcessId() || !IsWindowVisible(h) || !GetClassNameW(h, name, 64) || lstrcmpW(name, L"sgaWindowClass") || !GetWindowRect(h, &r)) return TRUE;
    Search& s = *reinterpret_cast<Search*>(out);
    const LONG area = (r.right - r.left) * (r.bottom - r.top);
    if (area > s.area) s = {h, area};
    return TRUE;
}
bool ours(HWND h) {
    DWORD process = 0;
    return h && GetWindowThreadProcessId(h, &process) && process == GetCurrentProcessId();
}
// Where the game's picture is on the screen, in real pixels.
bool gameArea(HWND game, RECT& r) {
    if (!GetWindowRect(game, &r)) return false;
    if ((GetWindowLongPtrW(game, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
        RECT inside;
        POINT corner{0, 0};
        if (!GetClientRect(game, &inside) || !ClientToScreen(game, &corner)) return false;
        r = {corner.x, corner.y, corner.x + inside.right, corner.y + inside.bottom};
    }
    return r.right - r.left >= 320 && r.bottom - r.top >= 200;
}

// One see-through window with a picture in it.
class Layer {
public:
    bool open(HINSTANCE module) {
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"Vice Speedometer", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                  module, nullptr);
        return window_ != nullptr;
    }
    void close() {
        if (window_) DestroyWindow(window_);
        window_ = nullptr;
    }
    Sheet& sheet() { return sheet_; }
    Still& still() { return still_; }
    bool visible() const { return visible_; }
    bool at(POINT at, int w, int h) const { return at.x == at_.x && at.y == at_.y && w == w_ && h == h_; }
    // Puts the sheet's picture there.
    bool put(POINT at, int w, int h) {
        SIZE size{w, h};
        POINT zero{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(window_, nullptr, &at, &size, sheet_.dc(), &zero, 0, &blend, ULW_ALPHA)) return false;
        at_ = at, w_ = w, h_ = h;
        return true;
    }
    void show(bool raise) {
        if (visible_ && !raise) return;
        visible_ = true;
        SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    }
    void hide() {
        if (visible_) ShowWindow(window_, SW_HIDE);
        visible_ = false;
    }

private:
    HWND window_ = nullptr;
    Sheet sheet_;
    Still still_;
    POINT at_{};
    int w_ = 0, h_ = 0;
    bool visible_ = false;
};

class Show {
public:
    bool open() {
        WNDCLASSEXW c = {};
        c.cbSize = sizeof c, c.lpfnWndProc = DefWindowProcW, c.lpszClassName = kClass;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&kClass), &c.hInstance);
        module_ = c.hInstance;
        RegisterClassExW(&c);
        return dial_.open(module_) && revs_.open(module_) && info_.open(module_) && panel_.open(module_) && arrow_.open(module_);
    }
    void close() {
        dial_.close(), revs_.close(), info_.close(), panel_.close(), arrow_.close();
        UnregisterClassW(kClass, module_);
    }
    // FALSE: it can't draw any more.
    bool frame() {
        Shared& s = shared();
        Scene now;
        PanelScene panel;
        double age, panelAge;
        {
            const std::lock_guard<std::mutex> hold(s.lock);
            now = s.scene, panel = s.panel;
            age = clockNow() - s.published, panelAge = clockNow() - s.panelPublished;
        }
        if (--searchIn_ <= 0 || !IsWindow(game_)) {
            searchIn_ = 60;
            Search search{nullptr, 0};
            EnumWindows(lookAt, reinterpret_cast<LPARAM>(&search));
            game_ = search.found;
        }
        RECT r;
        const HWND pretend = static_cast<HWND>(testWindow()), front = pretend ? pretend : GetForegroundWindow();
        if (pretend) game_ = pretend;
        if (!game_ && ours(front)) game_ = front;
        if (!game_ || !gameArea(game_, r)) return hide(), true;
        const float zoom = static_cast<float>(r.bottom - r.top) / kWindowH, width = static_cast<float>(r.right - r.left) / zoom;
        s.width = width, s.pixels = static_cast<float>(r.bottom - r.top);
        POINT mouse{};
        Mouse m;
        if (GetCursorPos(&mouse)) {
            m = {true, static_cast<float>(mouse.x - r.left) / static_cast<float>(r.right - r.left), static_cast<float>(mouse.y - r.top) / static_cast<float>(r.bottom - r.top)};
        }
        {
            const std::lock_guard<std::mutex> hold(s.lock);
            s.mouse = m;
        }
        if (!ours(front) || IsIconic(game_)) return hide(), true;
        // All in the same frame and order, dial, panel, arrow: one raised alone would cover the others.
        const int up = (dial_.visible() ? 1 : 0) | (panel_.visible() ? 2 : 0) | (arrow_.visible() ? 4 : 0) | (revs_.visible() ? 8 : 0) | (info_.visible() ? 16 : 0);
        raise_ = --raiseIn_ <= 0 || up != up_;
        if (raise_) raiseIn_ = 60;
        up_ = up;
        const bool ok = dial(now, age, r, zoom, width) && settings(panel, panelAge, r, zoom) && pointer(panel, panelAge, mouse, zoom);
        failures_ = ok ? 0 : failures_ + 1;
        return failures_ < 5;
    }

private:
    // One window for the dial, or one for each gauge when they are apart.
    bool dial(const Scene& now, double age, const RECT& r, float zoom, float width) {
        if (!shown(now, age, gamemem::readMenus())) return dial_.hide(), revs_.hide(), info_.hide(), true;
        const bool two = separate(now.config), fresh = width != width_ || !same(now, drawn_);
        const bool other = two && hasPart(now.config, Part::Revs), three = two && hasPart(now.config, Part::Info);
        if (!other) revs_.hide();
        if (!three) info_.hide();
        if (!piece(revs_, now, r, zoom, width, Part::Revs, other, fresh) || !piece(info_, now, r, zoom, width, Part::Info, three, fresh) || !piece(dial_, now, r, zoom, width, two ? Part::Speed : Part::Both, true, fresh)) return false;
        if (fresh) drawn_ = now, width_ = width;  // what is on the screen, not what came last: slow changes add up
        return true;
    }
    bool piece(Layer& layer, const Scene& now, const RECT& r, float zoom, float width, Part part, bool wanted, bool fresh) {
        if (!wanted) return true;
        const Area area = areaOf(now, part, width);
        const int w = static_cast<int>(std::ceil(area.w * zoom)), h = static_cast<int>(std::ceil(area.h * zoom));
        const POINT at{r.left + static_cast<LONG>(std::lround(area.x * zoom)), r.top + static_cast<LONG>(std::lround(area.y * zoom))};
        if (w < 1 || h < 1) return layer.hide(), true;
        if (!layer.at(at, w, h) || !layer.visible() || fresh) {
            if (!paint(canvas_, layer.sheet(), now, width, zoom, area, w, h, part, &layer.still()) || !layer.put(at, w, h)) return false;
            shared().drawings++;
        }
        layer.show(raise_);
        if (!std::exchange(told_, true))
            say("the dial has its own window: the game's is " + std::to_string(r.right - r.left) + "x" + std::to_string(r.bottom - r.top) + " real pixels, the dial " +
                std::to_string(w) + "x" + std::to_string(h));
        return true;
    }
    bool settings(const PanelScene& p, double age, const RECT& r, float zoom) {
        const int w = static_cast<int>(std::ceil(p.area[2] * zoom)), h = static_cast<int>(std::ceil(p.area[3] * zoom));
        const POINT at{r.left + static_cast<LONG>(std::lround(p.area[0] * zoom)), r.top + static_cast<LONG>(std::lround(p.area[1] * zoom))};
        if (!p.list || age > kStopped || w < 1 || h < 1) return panel_.hide(), shared().panelUp = false, true;
        if (p.serial != serial_ || !panel_.at(at, w, h)) {
            if (!paintList(canvas_, panel_.sheet(), *p.list, p.area, zoom, w, h) || !panel_.put(at, w, h)) return false;
            serial_ = p.serial;
        }
        panel_.show(raise_);
        shared().panelUp = true;
        return true;
    }
    bool pointer(const PanelScene& p, double age, POINT mouse, float zoom) {
        if (!p.list || !p.arrow || age > kStopped) return arrow_.hide(), true;
        const int w = static_cast<int>(std::ceil(15 * zoom)), h = static_cast<int>(std::ceil(23 * zoom));
        if (!arrow_.at(mouse, w, h)) {
            const bool painted = paintWith(canvas_, arrow_.sheet(), -1, -1, zoom, w, h, [](const KeroseneApiV1* k) {
                constexpr float tip[] = {0, 0, 0, 18, 4.5f, 14, 8, 21, 11, 19.5f, 7.6f, 12.8f, 13, 12.6f};
                k->draw_poly(k->context, tip, 7, 0xFFFFFFFF);
                k->draw_lines(k->context, tip, 7, 1, 0x05070BFF, 1);
            });
            if (!painted || !arrow_.put(mouse, w, h)) return false;
        }
        arrow_.show(raise_);
        return true;
    }
    void hide() { dial_.hide(), revs_.hide(), info_.hide(), panel_.hide(), arrow_.hide(), shared().panelUp = false; }

    HINSTANCE module_ = nullptr;
    HWND game_ = nullptr;
    Canvas2D canvas_;
    Layer dial_, revs_, info_, panel_, arrow_;
    Scene drawn_;
    unsigned serial_ = 0;
    int searchIn_ = 0, failures_ = 0, raiseIn_ = 0, up_ = 0;
    bool raise_ = false;
    float width_ = 0;
    bool told_ = false;
};

// A crash here would be the game's: caught, and the windows go.
enum class Frame { Good, Failed, Crashed };
Frame guardedFrame(Show& show) {
    __try {
        return show.frame() ? Frame::Good : Frame::Failed;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Frame::Crashed;
    }
}

// One window's life. Good: it was asked to stop.
Frame runWindow(HANDLE stop) {
    Show* show = new Show;
    Frame how = show->open() ? Frame::Good : Frame::Failed;
    shared().up = how == Frame::Good;
    double last = 0;
    while (how == Frame::Good) {
        const DWORD why = MsgWaitForMultipleObjects(1, &stop, FALSE, kFrameMs, QS_ALLINPUT);
        if (why == WAIT_OBJECT_0 || why == WAIT_FAILED) break;
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        if (why == WAIT_TIMEOUT || clockNow() - last > 0.02) last = clockNow(), how = guardedFrame(*show);
    }
    shared().up = shared().panelUp = false;
    show->close();
    if (how != Frame::Crashed) delete show;  // after a crash its drawing objects aren't touched again
    return how;
}

void run() {
    // Real pixels, whatever the game's own thread asked Windows for.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HANDLE stop = shared().stop;
    for (int tries = 1;; tries++) {
        const Frame how = runWindow(stop);
        if (how == Frame::Good) return;
        const bool last = how == Frame::Crashed || tries >= 10;
        say(std::string(how == Frame::Crashed ? "drawing the speedometer's windows crashed" : "the speedometer's windows couldn't be made or drawn") +
            (last ? ": it stays off until the game restarts" : ": trying again in 5 seconds"));
        if (last || WaitForSingleObject(stop, 5000) != WAIT_TIMEOUT) return;
    }
}

}  // namespace

void* (*testWindow)() = []() -> void* { return nullptr; };
bool (*allowed)() = [] { return true; };

bool shown(const Scene& s, double age, uint32_t menusNow) {
    if (!s.wanted) return false;
    return age < ((menusNow & s.menus) ? kSlow : kStopped);
}

bool start() {
    Shared& s = shared();
    if (!allowed() || s.thread.joinable()) return s.up;
    if (!s.stop) s.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s.stop) return false;
    ResetEvent(s.stop);
    {
        const std::lock_guard<std::mutex> hold(s.lock);
        s.scene = Scene(), s.panel = PanelScene(), s.mouse = Mouse(), s.report.clear(), s.published = clockNow();
    }
    s.width = 0, s.pixels = 0;
    try {
        s.thread = std::thread(run);
    } catch (const std::system_error&) {
        return false;
    }
    return true;
}
void stop() {
    Shared& s = shared();
    if (!s.thread.joinable()) return;
    SetEvent(s.stop);
    // It never waits for the game's threads, so this is quick. std::thread keeps the module loaded until it ends.
    if (WaitForSingleObject(s.thread.native_handle(), 2000) == WAIT_OBJECT_0) s.thread.join();
    else s.thread.detach();
}
bool working() { return shared().up; }
unsigned drawings() { return shared().drawings; }
float windowPixels() { return shared().pixels; }
float windowWidth() { return shared().width; }
std::string report() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    return std::exchange(shared().report, {});
}
void publish(const Scene& scene) {
    const std::lock_guard<std::mutex> hold(shared().lock);
    shared().scene = scene, shared().published = clockNow();
}
void publishPanel(std::shared_ptr<const host::DrawList> list, const float (&area)[4], unsigned serial, bool arrow) {
    const std::lock_guard<std::mutex> hold(shared().lock);
    PanelScene& p = shared().panel;
    p.list = std::move(list), p.serial = serial, p.arrow = arrow;
    std::copy(std::begin(area), std::end(area), std::begin(p.area));
    shared().panelPublished = clockNow();
}
bool panelShown() { return shared().panelUp; }
Mouse mouse() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    return shared().mouse;
}

Picture picture(const Scene& s, float width, float zoom, Part part, Canvas2D* own, Still* still) {
    const Area area = areaOf(s, part, width);
    Picture p;
    p.w = static_cast<int>(std::ceil(area.w * zoom)), p.h = static_cast<int>(std::ceil(area.h * zoom));
    std::optional<Canvas2D> once;
    Canvas2D& canvas = own ? *own : once.emplace();
    Sheet sheet;
    if (!paint(canvas, sheet, s, width, zoom, area, p.w, p.h, part, still)) return {};
    p.pixels.assign(sheet.pixels(), sheet.pixels() + static_cast<size_t>(p.w) * static_cast<size_t>(p.h));
    return p;
}

Picture pictureOf(const host::DrawList& list, const float (&area)[4], float zoom) {
    Picture p;
    p.w = static_cast<int>(std::ceil(area[2] * zoom)), p.h = static_cast<int>(std::ceil(area[3] * zoom));
    Canvas2D canvas;
    Sheet sheet;
    if (!paintList(canvas, sheet, list, area, zoom, p.w, p.h)) return {};
    p.pixels.assign(sheet.pixels(), sheet.pixels() + static_cast<size_t>(p.w) * static_cast<size_t>(p.h));
    return p;
}

}  // namespace sp::overlay
