#include "overlay.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <utility>

#include "canvas.h"

namespace vt::overlay {
using sp::Canvas2D;
using panel::kWindowH;
namespace {

constexpr wchar_t kClass[] = L"FlibzyTotalTraffic";
constexpr double kStopped = 0.3;  // seconds without a frame of the mod: it hides
constexpr DWORD kFrameMs = 15;

struct PanelScene {
    std::shared_ptr<const panel::Scene> scene;
    float area[4] = {};
    unsigned serial = 0;
    bool arrow = false;
};
struct Shared {
    std::mutex lock;
    PanelScene panel;      // under the lock
    Mouse mouse;           // under the lock
    double panelPublished = 0;  // under the lock
    std::string report;    // under the lock
    std::thread thread;
    HANDLE stop = nullptr;
    std::atomic<bool> up{false}, panelUp{false};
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

template <typename Draw>
bool paintWith(Canvas2D& canvas, Sheet& sheet, float x, float y, float zoom, int w, int h, Draw draw) {
    if (!sheet.fit(w, h) || !canvas.begin(sheet.dc(), w, h, x, y, zoom)) return false;
    draw(canvas.api());
    const bool ok = canvas.end();
    GdiFlush();
    return ok;
}
bool paintScene(Canvas2D& canvas, Sheet& sheet, const panel::Scene& scene, const float (&area)[4], float zoom, int w, int h) {
    return paintWith(canvas, sheet, area[0], area[1], zoom, w, h, [&](const KeroseneApiV1* k) { panel::draw(k, scene); });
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
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"FLIBZY's Total Traffic Controller", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                  module, nullptr);
        return window_ != nullptr;
    }
    void close() {
        if (window_) DestroyWindow(window_);
        window_ = nullptr;
    }
    Sheet& sheet() { return sheet_; }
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
        return panel_.open(module_) && arrow_.open(module_);
    }
    void close() {
        panel_.close(), arrow_.close();
        UnregisterClassW(kClass, module_);
    }
    // FALSE: it can't draw any more.
    bool frame() {
        Shared& s = shared();
        PanelScene panel;
        double age;
        {
            const std::lock_guard<std::mutex> hold(s.lock);
            panel = s.panel;
            age = clockNow() - s.panelPublished;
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
        // Both in the same frame and order: the panel raised alone would cover the arrow.
        const int up = (panel_.visible() ? 1 : 0) | (arrow_.visible() ? 2 : 0);
        raise_ = --raiseIn_ <= 0 || up != up_;
        if (raise_) raiseIn_ = 60;
        up_ = up;
        const bool ok = settings(panel, age, r, zoom) && pointer(panel, age, mouse, zoom);
        failures_ = ok ? 0 : failures_ + 1;
        return failures_ < 5;
    }

private:
    bool settings(const PanelScene& p, double age, const RECT& r, float zoom) {
        const int w = static_cast<int>(std::ceil(p.area[2] * zoom)), h = static_cast<int>(std::ceil(p.area[3] * zoom));
        const POINT at{r.left + static_cast<LONG>(std::lround(p.area[0] * zoom)), r.top + static_cast<LONG>(std::lround(p.area[1] * zoom))};
        if (!p.scene || age > kStopped || w < 1 || h < 1) return panel_.hide(), shared().panelUp = false, true;
        if (p.serial != serial_ || !panel_.at(at, w, h)) {
            if (!paintScene(canvas_, panel_.sheet(), *p.scene, p.area, zoom, w, h) || !panel_.put(at, w, h)) return false;
            serial_ = p.serial;
        }
        panel_.show(raise_);
        shared().panelUp = true;
        return true;
    }
    bool pointer(const PanelScene& p, double age, POINT mouse, float zoom) {
        if (!p.scene || !p.arrow || age > kStopped) return arrow_.hide(), true;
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
    void hide() { panel_.hide(), arrow_.hide(), shared().panelUp = false; }

    HINSTANCE module_ = nullptr;
    HWND game_ = nullptr;
    Canvas2D canvas_;
    Layer panel_, arrow_;
    unsigned serial_ = 0;
    int searchIn_ = 0, failures_ = 0, raiseIn_ = 0, up_ = 0;
    bool raise_ = false;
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
        say(std::string(how == Frame::Crashed ? "drawing the settings panel crashed" : "the settings panel's window couldn't be made or drawn") +
            (last ? ": it stays off until the game restarts" : ": trying again in 5 seconds"));
        if (last || WaitForSingleObject(stop, 5000) != WAIT_TIMEOUT) return;
    }
}

}  // namespace

void* (*testWindow)() = []() -> void* { return nullptr; };
bool (*allowed)() = [] { return true; };

bool start() {
    Shared& s = shared();
    if (!allowed() || s.thread.joinable()) return s.up;
    if (!s.stop) s.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s.stop) return false;
    ResetEvent(s.stop);
    {
        const std::lock_guard<std::mutex> hold(s.lock);
        s.panel = PanelScene(), s.mouse = Mouse(), s.report.clear();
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
float windowPixels() { return shared().pixels; }
float windowWidth() { return shared().width; }
std::string report() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    return std::exchange(shared().report, {});
}
void publish(std::shared_ptr<const panel::Scene> scene, const float (&area)[4], unsigned serial, bool arrow) {
    const std::lock_guard<std::mutex> hold(shared().lock);
    PanelScene& p = shared().panel;
    p.scene = std::move(scene), p.serial = serial, p.arrow = arrow;
    std::copy(std::begin(area), std::end(area), std::begin(p.area));
    shared().panelPublished = clockNow();
}
bool shown() { return shared().panelUp; }
Mouse mouse() {
    const std::lock_guard<std::mutex> hold(shared().lock);
    return shared().mouse;
}

Picture pictureOf(const panel::Scene& scene, const float (&area)[4], float zoom) {
    Picture p;
    p.w = static_cast<int>(std::ceil(area[2] * zoom)), p.h = static_cast<int>(std::ceil(area[3] * zoom));
    Canvas2D canvas;
    Sheet sheet;
    if (!paintScene(canvas, sheet, scene, area, zoom, p.w, p.h)) return {};
    p.pixels.assign(sheet.pixels(), sheet.pixels() + static_cast<size_t>(p.w) * static_cast<size_t>(p.h));
    return p;
}

}  // namespace vt::overlay
