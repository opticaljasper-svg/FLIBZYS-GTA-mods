// The cards. The mods share one list, in memory with a name of this process, and one of them draws it.
#include "toast.h"

#include <d2d1.h>
#include <dwrite.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#if !defined(TOAST_LOOK) && !defined(TOAST_NO_NATIVES)
#include "natives.h"
#endif

#pragma comment(lib, "d2d1")
#pragma comment(lib, "dwrite")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "user32")

namespace toast {
namespace {
constexpr int kMost = 12;  // also those that wait for room
constexpr ULONGLONG kFades = 400, kGone = 500, kStill = 250;  // ms; after GONE without drawing, another mod takes over; after STILL the time stood still
struct Card {
    ULONGLONG stays, until;  // ms on the screen, 0: free; when it goes, 0: not drawn yet. The time begins with the first drawing
    int counts;  // whether it says when it goes
    char title[64], text[600];
};
struct Board {
    ULONGLONG drawn;  // when the mod that draws did it last
    uint64_t drawer;
    int asks, playing;  // a mod is here that asks the game whether the player is in it, and: they are
    Card cards[kMost];  // the oldest first
};
Board* g_board = nullptr;
HANDLE g_lock = nullptr;
HMODULE g_module = nullptr;
char g_name[64] = "FLIBZY's Mods";

struct Lock {
    bool held = false;
    explicit Lock(DWORD ms) {
        const DWORD r = g_lock ? WaitForSingleObject(g_lock, ms) : WAIT_FAILED;
        held = r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
    }
    ~Lock() { if (held) ReleaseMutex(g_lock); }
};
bool open() {
    static const bool ready = [] {
        wchar_t name[64];
        swprintf_s(name, L"Local\\FlibzyCards3_%lu", GetCurrentProcessId());
        const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Board), name);  // new memory is all zero
        if (map) g_board = static_cast<Board*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Board)));
        swprintf_s(name, L"Local\\FlibzyCardsLock3_%lu", GetCurrentProcessId());
        g_lock = CreateMutexW(nullptr, FALSE, name);
        return g_board && g_lock;
    }();
    return ready;
}
bool put(const char* title, const char* text, ULONGLONG ms, bool counts) {
    const Lock lock(50);
    if (!lock.held) return false;
    const ULONGLONG now = GetTickCount64();
    Card* const all = g_board->cards;
    int n = static_cast<int>(std::remove_if(all, all + kMost, [&](const Card& c) {
        const bool over = c.until && c.until <= now && now - g_board->drawn < kStill;
        return !c.stays || over || (!strcmp(c.title, title) && (!c.counts || !strcmp(c.text, text)));  // a brief one gives way to the next of its mod, one that matters doesn't
    }) - all);
    if (n == kMost) {  // full: a brief one goes first, else the oldest
        Card* const brief = std::find_if(all, all + n, [](const Card& c) { return !c.counts; });
        Card* const goes = brief == all + n ? all : brief;
        std::copy(goes + 1, all + n, goes), n--;
    }
    all[n].stays = ms, all[n].until = 0, all[n].counts = counts;
    strncpy_s(all[n].title, title, _TRUNCATE), strncpy_s(all[n].text, text, _TRUNCATE);
    for (int i = n + 1; i < kMost; i++) all[i].stays = 0;
    return true;
}

// ---------- Drawing ----------
// Measures are parts of the window's height; across they are made narrower by its shape
constexpr float kLeft = .0257f, kTop = .535f, kEnd = .80f, kGap = .012f, kStrip = .0035f, kPad = .0165f, kRound = .0070f;
constexpr float kTitle = .0172f, kText = .0115f, kSmall = .0104f, kRow = .0178f;
struct Fonts {
    int title = 2, plain = 0;  // 2: ViceHook's Bahnschrift, bold and narrow, as in the mods' menus
    float (*width)(const char*, float, int) = nullptr;
};
#ifndef TOAST_LOOK
const Fonts& fonts() {
    static const Fonts f = [] {
        Fonts x;
        const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");  // these two aren't in every ViceHook
        const auto make = hook ? reinterpret_cast<int (*)(const char*, int, BOOL)>(GetProcAddress(hook, "createFont")) : nullptr;
        if (hook) x.width = reinterpret_cast<float (*)(const char*, float, int)>(GetProcAddress(hook, "getTextWidthFont"));
        if (make && x.width) x.plain = std::max(0, make("Segoe UI", 400, FALSE));
        return x;
    }();
    return f;
}
#else
}  // namespace
float lookWidth(const char*, float, int);
namespace {
const Fonts& fonts() {
    static const Fonts f{2, 65, lookWidth};
    return f;
}
#endif
float shape() {  // height by width
    static float last = 9.0f / 16;
    RECT r;
    DWORD process = 0;
    const HWND front = GetForegroundWindow();
    if (front && GetWindowThreadProcessId(front, &process) && process == GetCurrentProcessId() && GetClientRect(front, &r) && r.right > 320 && r.bottom > 200) last = static_cast<float>(r.bottom) / static_cast<float>(r.right);
    return last;
}
// What draws a card. Places and sizes are parts of the window, text sizes of its height
struct Pen {
    struct Measured {
        std::string key;
        float inside = 0, left = 0;  // the card's widest line, and of that the countdown's part
    };
    float across = 9.0f / 16;  // the window's height by its width
    virtual ~Pen() = default;
    virtual void poly(const float* xy, int n, uint32_t rgba) = 0;
    virtual void rect(float x, float y, float w, float h, uint32_t rgba) = 0;
    virtual void text(const std::string& t, float x, float y, float size, uint32_t rgba, bool title) = 0;
    virtual float width(const std::string& t, float size, bool title) = 0;  // 0: it can't be told yet
    const Measured& measure(const Card& c, const std::vector<std::string>& lines);  // once for each card and window

private:
    float wide(const std::string& t, float size, bool title) {
        const float w = width(t, size, title);
        return w > 0 ? w : static_cast<float>(t.size()) * size * .53f * across;
    }
    Measured m_known[kMost];
    int m_next = 0;
};
std::string titleOf(const Card& c) {
    std::string title = c.title;
    for (char& l : title) if (l >= 'a' && l <= 'z') l -= 'a' - 'A';
    return title;
}
const Pen::Measured& Pen::measure(const Card& c, const std::vector<std::string>& lines) {
    const std::string title = titleOf(c), key = title + '\n' + c.text + '\n' + std::to_string(across) + (c.counts ? "+" : "");
    for (const Measured& m : m_known) if (m.key == key) return m;
    Measured& x = m_known[m_next = (m_next + 1) % kMost];
    x.left = c.counts ? wide("(hiding in 00s)", kSmall, false) + .025f * across : 0;
    x.inside = wide(title, kTitle, true) + x.left;
    for (const std::string& l : lines) x.inside = std::max(x.inside, wide(l, kText, false));
    x.key = width("A", kText, false) > 0 ? key : "";  // it can't measure yet: again in the next frame
    return x;
}
struct HookPen : Pen {  // through ViceHook
    void poly(const float* xy, int n, uint32_t rgba) override { drawPoly(xy, n, rgba); }
    void rect(float x, float y, float w, float h, uint32_t rgba) override { drawRect(x, y, w, h, rgba); }
    void text(const std::string& t, float x, float y, float size, uint32_t rgba, bool title) override {
        if (const int font = title ? fonts().title : fonts().plain) drawTextFont(t.c_str(), x, y, size, rgba, 0, font);
        else drawText(t.c_str(), x, y, size, rgba, 0);
    }
    float width(const std::string& t, float size, bool title) override { return fonts().width ? fonts().width(t.c_str(), size, title ? fonts().title : fonts().plain) : 0; }
};
void palm(Pen& pen, float x, float bottom, float size, uint32_t rgba) {  // the one of the menus
    static constexpr float kLeaves[][2] = {{-.46f, .20f}, {-.50f, -.04f}, {-.30f, -.25f}, {.02f, -.32f}, {.32f, -.22f}, {.50f, 0}, {.42f, .23f}};
    const float top = bottom - size, across = pen.across;
    const float trunk[] = {x - .030f * size * across, bottom, x + .005f * size * across, top, x + .030f * size * across, top, x + .030f * size * across, bottom};
    pen.poly(trunk, 4, rgba);
    for (const auto& to : kLeaves) {
        constexpr int n = 6;
        float xy[4 * n];
        const float ex = to[0] * size, ey = to[1] * size, bx = .55f * ex, by = .45f * ey - .16f * size;
        for (int i = 0; i < n; i++) {
            const float t = static_cast<float>(i) / (n - 1), u = 1 - t, half = .045f * size * std::sin(3.14159f * (.12f + .88f * t));
            const float cx = .017f * size + 2 * u * t * bx + t * t * ex, cy = top + 2 * u * t * by + t * t * ey;
            const float dx = 2 * u * bx + 2 * t * (ex - bx), dy = 2 * u * by + 2 * t * (ey - by), len = std::max(.00001f, std::hypot(dx, dy));
            const float nx = half * dy / len, ny = -half * dx / len;
            xy[2 * i] = x + (cx + nx) * across, xy[2 * i + 1] = cy + ny;
            xy[4 * n - 2 - 2 * i] = x + (cx - nx) * across, xy[4 * n - 1 - 2 * i] = cy - ny;
        }
        pen.poly(xy, 2 * n, rgba);
    }
}
float tall(size_t lines) { return .0385f + kRow * static_cast<float>(lines); }
void card(Pen& pen, const Card& c, float y, ULONGLONG now) {
    const float across = pen.across;
    const std::vector<std::string> lines = wrap(c.text);
    const float fade = std::min(1.0f, static_cast<float>(c.until - now) / kFades);
    const auto faded = [fade](uint32_t rgba) { return (rgba & 0xFFFFFF00u) | static_cast<uint32_t>(static_cast<float>(rgba & 0xFFu) * fade); };
    const std::string title = titleOf(c), left = c.counts ? "(hiding in " + std::to_string((c.until - now + 999) / 1000) + "s)" : "";
    const Pen::Measured& m = pen.measure(c, lines);
    const float inside = m.inside, leftWide = m.left;
    const float x = kLeft * across, w = inside + 2 * kPad * across, h = tall(lines.size());
    const float r = kRound, rx = r * across, right = x + w;
    // Round at the right only, at the left is the strip
    const auto box = [&](float from, float grow, uint32_t rgba) {
        const float gx = grow * across;
        float xy[2 * 18];
        int n = 0;
        const auto at = [&](float px, float py) { xy[2 * n] = px, xy[2 * n + 1] = py, n++; };
        at(from, y - grow);
        for (int i = 0; i < 8; i++) {
            const float a = static_cast<float>(i) * 1.5707963f / 7;
            at(right - rx + (rx + gx) * std::sin(a), y + r - (r + grow) * std::cos(a));
        }
        for (int i = 0; i < 8; i++) {
            const float a = static_cast<float>(i) * 1.5707963f / 7;
            at(right - rx + (rx + gx) * std::cos(a), y + h - r + (r + grow) * std::sin(a));
        }
        at(from, y + h + grow);
        pen.poly(xy, n, faded(rgba));
    };
    box(x, .0008f, 0x2C2138FFu);
    box(x, 0, 0x4A3564FFu);
    for (int i = 0; i < 16; i++) box(x + (w - rx) * static_cast<float>(i) / 16, 0, 0xA8588E0Cu);  // brighter towards the right, as the menus
    palm(pen, right - .034f * across, y + h, std::min(h * .50f, .055f), faded(0x4B3463FFu));
    if (w > .2f * across) palm(pen, right - .067f * across, y + h, std::min(h * .34f, .037f), faded(0x4B3463FFu));
    pen.rect(x, y - .0008f, kStrip * across, h + .0016f, faded(0xFF86B7FFu));
    const float tx = x + kPad * across;
    float ty = y + .0098f;
    pen.text(title, tx, ty, kTitle, faded(0xFFFFFFFFu), true);
    if (c.counts) pen.text(left, right - leftWide + .025f * across - kPad * across, ty + .0044f, kSmall, faded(0xDCD0E4FFu), false);
    ty += .0227f;
    for (size_t i = 0; i < lines.size(); i++, ty += kRow) pen.text(lines[i], tx, ty, kText, faded(i ? 0xDCD0E4FFu : 0xF4EEF7FFu), false);
}
// ---------- Sharp: a see-through window of our own over the game, in the screen's real pixels ----------
// What is drawn through ViceHook has the size of the game's picture, and is stretched with it on a bigger screen. A thread of its own draws, only when something
// changes; it never waits for the game's threads. Without the window the cards are drawn through ViceHook.
template <typename T>
void drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}
class SharpPen : public Pen {
public:
    ~SharpPen() override {
        end();
        for (auto& f : m_format) drop(f);
        drop(m_brush), drop(m_to), drop(m_d2d), drop(m_write);
    }
    bool open() {
        return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2d)) &&
               SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_write)));
    }
    void window(int w, int h) {  // the game's, in pixels
        if (h != m_h) for (auto& f : m_format) drop(f);
        m_w = w, m_h = h, across = static_cast<float>(h) / static_cast<float>(w);
    }
    // The part of it from (x, y) on, w x h, all see-through
    bool begin(int x, int y, int w, int h) {
        end();
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof info.bmiHeader, info.bmiHeader.biWidth = w, info.bmiHeader.biHeight = -h, info.bmiHeader.biPlanes = 1, info.bmiHeader.biBitCount = 32;
        m_dc = CreateCompatibleDC(nullptr);
        m_bitmap = m_dc ? CreateDIBSection(m_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!m_bitmap) return false;
        m_old = SelectObject(m_dc, m_bitmap), m_x = static_cast<float>(x), m_y = static_cast<float>(y);
        if (!m_to) {
            const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(m_d2d->CreateDCRenderTarget(&how, &m_to)) || FAILED(m_to->CreateSolidColorBrush(D2D1::ColorF(0), &m_brush))) return drop(m_to), false;
            m_to->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
        const RECT all{0, 0, w, h};
        if (FAILED(m_to->BindDC(m_dc, &all))) return false;
        m_to->BeginDraw(), m_to->Clear(D2D1::ColorF(0, 0));
        return true;
    }
    bool done() {
        if (SUCCEEDED(m_to->EndDraw())) return GdiFlush(), true;
        return drop(m_brush), drop(m_to), false;  // made anew the next time
    }
    HDC dc() const { return m_dc; }
    void* bits = nullptr;

    void poly(const float* xy, int n, uint32_t rgba) override {
        ID2D1PathGeometry* shape = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(m_d2d->CreatePathGeometry(&shape)) && SUCCEEDED(shape->Open(&sink))) {
            sink->BeginFigure(at(xy[0], xy[1]), D2D1_FIGURE_BEGIN_FILLED);
            for (int i = 1; i < n; i++) sink->AddLine(at(xy[2 * i], xy[2 * i + 1]));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) m_to->FillGeometry(shape, color(rgba));
        }
        drop(sink), drop(shape);
    }
    void rect(float x, float y, float w, float h, uint32_t rgba) override {
        const D2D1_POINT_2F a = at(x, y), b = at(x + w, y + h);
        m_to->FillRectangle(D2D1::RectF(std::round(a.x), a.y, std::round(b.x), b.y), color(rgba));
    }
    void text(const std::string& t, float x, float y, float size, uint32_t rgba, bool title) override {
        const std::wstring s = wideOf(t);
        const D2D1_POINT_2F a = at(x, y);
        if (IDWriteTextFormat* const f = format(size, title)) m_to->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, D2D1::RectF(std::round(a.x), std::round(a.y), a.x + 9999, a.y + 999), color(rgba));
    }
    float width(const std::string& t, float size, bool title) override {
        const std::wstring s = wideOf(t);
        IDWriteTextLayout* all = nullptr;
        DWRITE_TEXT_METRICS m = {};
        IDWriteTextFormat* const f = format(size, title);
        if (f && SUCCEEDED(m_write->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), f, 9999, 999, &all))) all->GetMetrics(&m);
        drop(all);
        return m.widthIncludingTrailingWhitespace / static_cast<float>(m_w);
    }

private:
    static std::wstring wideOf(const std::string& t) {
        std::wstring s(t.size() + 1, L'\0');
        s.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, t.data(), static_cast<int>(t.size()), s.data(), static_cast<int>(s.size()))));
        return s;
    }
    D2D1_POINT_2F at(float x, float y) const { return D2D1::Point2F(x * static_cast<float>(m_w) - m_x, y * static_cast<float>(m_h) - m_y); }
    ID2D1Brush* color(uint32_t rgba) {
        m_brush->SetColor(D2D1::ColorF(rgba >> 8, static_cast<float>(rgba & 0xFF) / 255));
        return m_brush;
    }
    IDWriteTextFormat* format(float size, bool title) {
        IDWriteTextFormat*& f = m_format[title ? 0 : size == kText ? 1 : 2];
        if (!f && SUCCEEDED(m_write->CreateTextFormat(title ? L"Bahnschrift" : L"Segoe UI", nullptr, title ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                      title ? DWRITE_FONT_STRETCH_CONDENSED : DWRITE_FONT_STRETCH_NORMAL, size * static_cast<float>(m_h), L"en-us", &f))) f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return f;
    }
    void end() {
        if (m_dc && m_old) SelectObject(m_dc, m_old);
        if (m_bitmap) DeleteObject(m_bitmap);
        if (m_dc) DeleteDC(m_dc);
        m_dc = nullptr, m_bitmap = nullptr, m_old = nullptr, bits = nullptr;
    }
    ID2D1Factory* m_d2d = nullptr;
    IDWriteFactory* m_write = nullptr;
    ID2D1DCRenderTarget* m_to = nullptr;
    ID2D1SolidColorBrush* m_brush = nullptr;
    IDWriteTextFormat* m_format[3] = {};
    HDC m_dc = nullptr;
    HBITMAP m_bitmap = nullptr;
    HGDIOBJ m_old = nullptr;
    int m_w = 1, m_h = 1;
    float m_x = 0, m_y = 0;
};
struct Picture {
    int n = 0;
    Card cards[kMost];
    float at[kMost] = {};
};
// Draws them all. AREA: where that goes in the game's window, in pixels
bool paint(SharpPen& pen, const Picture& p, ULONGLONG now, int w, int h, RECT& area) {
    pen.window(w, h);
    float right = 0, bottom = 0;
    for (int i = 0; i < p.n; i++) {
        const std::vector<std::string> lines = wrap(p.cards[i].text);
        right = std::max(right, (kLeft + 2 * kPad) * pen.across + pen.measure(p.cards[i], lines).inside), bottom = std::max(bottom, p.at[i] + tall(lines.size()));
    }
    const float W = static_cast<float>(w), H = static_cast<float>(h);
    area = {static_cast<LONG>(kLeft * pen.across * W) - 4, static_cast<LONG>(kTop * H) - 4, std::min<LONG>(w, static_cast<LONG>(right * W) + 6), std::min<LONG>(h, static_cast<LONG>(bottom * H) + 6)};
    if (area.right <= area.left || area.bottom <= area.top || !pen.begin(area.left, area.top, area.right - area.left, area.bottom - area.top)) return false;
    for (int i = 0; i < p.n; i++) card(pen, p.cards[i], p.at[i], now);
    return pen.done();
}
#ifdef TOAST_LOOK
HWND g_pretend = nullptr;
#endif
HWND frontOurs() {  // the game's window, if it is in front
#ifdef TOAST_LOOK
    if (g_pretend) return g_pretend;
#endif
    DWORD process = 0;
    const HWND front = GetForegroundWindow();
    return front && GetWindowThreadProcessId(front, &process) && process == GetCurrentProcessId() ? front : nullptr;
}
bool inside(HWND game, RECT& r) {  // where the game's picture is on the screen
    if (!GetWindowRect(game, &r)) return false;
    if ((GetWindowLongPtrW(game, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
        RECT c;
        POINT corner{0, 0};
        if (!GetClientRect(game, &c) || !ClientToScreen(game, &corner)) return false;
        r = {corner.x, corner.y, corner.x + c.right, corner.y + c.bottom};
    }
    return r.right - r.left >= 320 && r.bottom - r.top >= 200;
}

SRWLOCK g_pictureLock = SRWLOCK_INIT;
Picture g_picture;             // what the script wants to be seen, and since when
ULONGLONG g_pictureAt = 0;
HANDLE g_wake = nullptr, g_quit = nullptr, g_gone = nullptr;
std::atomic<int> g_window{0};  // 0: not asked for, 1: being made, 2: there, 3: it can't be

class Window {
public:
    ~Window() { if (m_window) DestroyWindow(m_window); }
    bool open() {
        WNDCLASSEXW c = {};
        c.cbSize = sizeof c, c.lpfnWndProc = DefWindowProcW, c.hInstance = g_module;
        wchar_t name[64];
        swprintf_s(name, L"FlibzyCards%p", static_cast<void*>(g_module));
        c.lpszClassName = name;
        UnregisterClassW(name, g_module);  // of a copy that was here before
        if (!RegisterClassExW(&c) || !m_pen.open()) return false;
        m_window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, name, L"FLIBZY's cards", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, g_module, nullptr);
        return m_window != nullptr;
    }
    bool frame(bool& busy) {
        AcquireSRWLockShared(&g_pictureLock);
        m_now = g_picture;
        const ULONGLONG now = GetTickCount64(), at = g_pictureAt;
        ReleaseSRWLockShared(&g_pictureLock);
        busy = m_now.n > 0 && now - at < kGone;
        RECT r, area;
        const HWND game = busy ? frontOurs() : nullptr;
        if (!game || !inside(game, r)) return hide(), true;
        std::string key = std::to_string(r.left) + ' ' + std::to_string(r.top) + ' ' + std::to_string(r.right) + ' ' + std::to_string(r.bottom);
        for (int i = 0; i < m_now.n; i++) {
            const Card& c = m_now.cards[i];
            if (c.until <= at) return true;  // on its way out: the script says so in its next frame
            const ULONGLONG left = c.until - at;
            key += '\n' + std::string(c.title) + '\n' + c.text + '\n' + std::to_string(m_now.at[i]) + ' ' + std::to_string(c.counts ? (left + 999) / 1000 : 0) + ' ' + std::to_string(std::min<ULONGLONG>(left, kFades));
        }
        if (!m_shown || --m_raise <= 0) m_raise = 30, SetWindowPos(m_window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        if (key != m_key) {
            if (!paint(m_pen, m_now, at, r.right - r.left, r.bottom - r.top, area)) return hide(), false;
            POINT to{r.left + area.left, r.top + area.top}, from{0, 0};
            SIZE size{area.right - area.left, area.bottom - area.top};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            if (!UpdateLayeredWindow(m_window, nullptr, &to, &size, m_pen.dc(), &from, 0, &blend, ULW_ALPHA)) return hide(), false;
            m_key = key;
        }
        if (!m_shown) m_shown = true, ShowWindow(m_window, SW_SHOWNOACTIVATE);
        return true;
    }

private:
    void hide() {
        if (m_shown) ShowWindow(m_window, SW_HIDE);
        m_shown = false, m_key.clear();
    }
    HWND m_window = nullptr;
    SharpPen m_pen;
    Picture m_now;
    std::string m_key;
    bool m_shown = false;
    int m_raise = 0;
};
int guarded(Window& w, bool& busy) {  // a crash here would be the game's. 0: it couldn't draw, -1: it crashed
    __try {
        return w.frame(busy) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void live() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Window* const w = new Window;
    int how = w->open() ? 1 : 0, bad = 0;
    g_window = how ? 2 : 3;
    const HANDLE both[] = {g_quit, g_wake};
    for (bool busy = false; how >= 0 && g_window == 2;) {
        const DWORD why = MsgWaitForMultipleObjects(2, both, FALSE, busy ? 33 : INFINITE, QS_ALLINPUT);
        if (why == WAIT_OBJECT_0 || why == WAIT_FAILED) break;
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        how = guarded(*w, busy), bad = how == 1 ? 0 : bad + 1;
        if (bad >= 5) break;
    }
    g_window = 3;  // from now on through ViceHook
    if (how >= 0) delete w;  // after a crash its drawing objects aren't touched again
}
DWORD WINAPI windowThread(LPVOID self) {
    try { live(); } catch (...) { g_window = 3; }  // no memory: the game goes on
    SetEvent(g_gone);
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}
// TRUE: the window shows them. The first time it is asked for, it takes a few frames to be there
bool windowShows(const Picture& p) {
#ifdef TOAST_LOOK
    if (g_window == 3) g_picture = p, g_pictureAt = GetTickCount64();  // for lookSharp
#endif
    if (p.n && !frontOurs()) return false;  // no window of the game's to put it over, though it is in view: through ViceHook
    if (g_window == 0) {
        HMODULE self = nullptr;  // stays loaded until the thread is done
        g_window = 3;
        g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr), g_quit = CreateEventW(nullptr, TRUE, FALSE, nullptr), g_gone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (g_wake && g_quit && g_gone && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&windowThread), &self)) {
            g_window = 1;
            const HANDLE t = CreateThread(nullptr, 0, windowThread, self, 0, nullptr);
            if (t) CloseHandle(t);
            else g_window = 3, FreeLibrary(self);
        }
    }
    if (g_window == 3) return false;
    if (!p.n && !g_picture.n) return true;  // only this thread writes it
    AcquireSRWLockExclusive(&g_pictureLock);
    g_picture = p, g_pictureAt = GetTickCount64();
    ReleaseSRWLockExclusive(&g_pictureLock);
    SetEvent(g_wake);
    return true;
}
// Before a reload: it never waits for the game's threads, so this is quick
void closeWindow() {
    if (!g_quit) return;
    SetEvent(g_quit);
    if (g_window == 1 || g_window == 2) WaitForSingleObject(g_gone, 1000);
}

void draw() {
    static Picture p;
    static HookPen pen;
    int& n = p.n;
    n = 0;
    const ULONGLONG now = GetTickCount64();
    {
        const Lock lock(0);  // busy: they miss a frame
        if (!lock.held) return;
        Board& b = *g_board;
        const uint64_t me = reinterpret_cast<uint64_t>(g_module);
        const ULONGLONG since = now - b.drawn;
        if (b.drawer != me && since < kGone) return;
        if (std::any_of(b.cards, b.cards + kMost, [](const Card& c) { return c.stays != 0; }) && !gameInView()) return;  // nobody sees them: they wait
        b.drawer = me, b.drawn = now;
        float y = kTop;
        bool room = true;
        for (Card& c : b.cards) {
            if (!c.stays) continue;
            if (c.until && since > kStill) c.until += since;  // the scripts stood still, in the pause menu for one
            if (c.until && c.until <= now) {
                c.stays = 0;
                continue;
            }
            const float h = tall(wrap(c.text).size());
            room = room && (n == 0 || y + h <= kEnd);
            if (!room) {  // it waits for the ones above to go; a brief one would come too late
                if (!c.counts) c.stays = 0;
                continue;
            }
            if (!c.until) c.until = now + c.stays;
            p.at[n] = y, p.cards[n++] = c, y += h + kGap;
        }
    }
    if (g_window == 0 && !n) return;  // no window before the first card
    if (windowShows(p)) return;
    if (n) pen.across = shape();
    for (int i = 0; i < n; i++) card(pen, p.cards[i], p.at[i], now);
}
#ifdef TOAST_LOOK
bool playing(int) { return true; }
#elif defined(TOAST_NO_NATIVES)  // for a mod that calls none of the game's functions: another one tells it, or alone it waits 25 seconds
bool playing(int waited) { return g_board->playing || (!g_board->asks && waited >= 100); }
#else
bool playing(int) {  // the player is there, and no loading screen
    g_board->asks = 1;
    return PLAYER::PLAYER_PED_ID().valid() && !(DLC::GET_IS_LOADING_SCREEN_ACTIVE() & 0xFF);
}
#endif
void script() {
    while (!open()) scriptWait(5000);
    // A game version whose functions aren't known never says so: after two minutes they come all the same
    for (int i = 0, there = 0; i < 480 && there < 8; i++) there = playing(i) ? there + 1 : 0, scriptWait(250);
    g_board->playing = 1;
    for (;;) draw(), scriptWait(0);
}
}  // namespace

#ifdef TOAST_LOOK
void lookWindow(HWND game) { g_pretend = game, g_window = game ? 0 : 3; }  // null: through ViceHook
int lookState() { return g_window; }
// The cards of the last frame as the window would show them on a screen of that size
bool lookSharp(int w, int h, std::vector<uint32_t>& out, RECT& area) {
    static SharpPen pen;
    static const bool ready = pen.open();
    if (!ready || !g_picture.n || !paint(pen, g_picture, g_pictureAt, w, h, area)) return false;
    const uint32_t* const all = static_cast<const uint32_t*>(pen.bits);
    out.assign(all, all + static_cast<size_t>(area.right - area.left) * static_cast<size_t>(area.bottom - area.top));
    return true;
}
#endif

void show(const char* text, const char* title, int seconds) {
    if (!text || !*text) return;
    std::string body = text;
    if (!title) {
        const std::string mine = std::string(g_name) + ": ", full = "FLIBZY's " + mine;
        for (const std::string& start : {mine, full}) if (body.size() > start.size() && !body.compare(0, start.size(), start)) {
            body.erase(0, start.size());
            if (body[0] >= 'a' && body[0] <= 'z') body[0] -= 'a' - 'A';
        }
    }
    const bool brief = body.size() <= 12;  // "Drive", "Neutral"
    const ULONGLONG ms = seconds > 0 ? seconds * 1000ull : brief ? 2500 : 6000 + (body.size() > 60 ? (body.size() - 60) * 40 : 0);
    if (!g_module || !open() || !put(title ? title : g_name, body.c_str(), ms, !brief)) showNotification(text);
}
void loaded(const char* version, const char* problem) {
    show(problem ? problem : (std::string("v") + version + " loaded successfully.").c_str(), nullptr, problem ? 12 : 6);
}
void attach(HMODULE module, const char* mod) {
    const char* const own = "FLIBZY's ";
    strncpy_s(g_name, strncmp(mod, own, strlen(own)) ? mod : mod + strlen(own), _TRUNCATE);
    g_module = module, scriptRegisterAdditionalThread(module, script);
    unloadHandlerRegister(module, closeWindow);
}
}  // namespace toast
