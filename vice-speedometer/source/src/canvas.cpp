#include "canvas.h"
#include "paint.h"

#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace sp {

using Microsoft::WRL::ComPtr;

// A draw call, kept
struct Call {
    enum What : uint32_t { Box, Line, Lines, Poly, Circle, Arc, Clip, ClipEnd, Fade, FadeEnd, Text };
    What what = Box;
    float at[8] = {};
    uint32_t color = 0;
    int32_t more = 0;
    KeroBoxStyleV1 box = {};
    KeroTextStyleV1 text = {};
    TextTurn turn;
    std::vector<float> points;
    std::string words;

    uint64_t name(uint64_t h) const {
        const auto add = [&h](const void* from, size_t size) {
            for (size_t i = 0; i < size; i++) h = (h ^ static_cast<const uint8_t*>(from)[i]) * 0x100000001B3ull;
        };
        add(&what, sizeof what), add(at, sizeof at), add(&color, sizeof color), add(&more, sizeof more);
        if (what == Box) add(&box, sizeof box);
        if (what == Text) add(&text, sizeof text), add(&turn, sizeof turn), add(words.data(), words.size());
        add(points.data(), points.size() * sizeof(float));
        return h;
    }
    int weight() const { return what == Text ? 3 : what == Box && box.shadow & 0xFF ? 12 : 1; }
};
struct Still::Inside {
    struct Unit { size_t from, to; uint64_t name; int weight; };  // one call, or all between a clip's or a fading's begin and end
    struct Kept {
        std::vector<uint64_t> names;
        ComPtr<ID2D1Bitmap> picture;  // null: there is nothing to be seen of it
        D2D1_RECT_F at{};
        uint64_t used = 0;
    };
    struct Age { uint64_t seen = 0; int times = 0; };
    std::vector<Kept> kept;
    std::map<uint64_t, Age> ages;
    uint64_t turn = 0, madeAt = 0;
    bool failed = false;  // the last one couldn't be made: not tried again at once
    size_t least = 0;  // so many pictures when all were made at once
    float place[5] = {};
    unsigned life = 0;  // of the render target the pictures belong to
};
Still::Still() : in_(std::make_unique<Inside>()) {}
Still::~Still() = default;

struct Canvas2D::Inside {
    KeroseneApiV1 table{};
    KeroseneApiV1 notes{};  // only writes the calls down
    std::vector<Call> calls;
    Fading noteFade;
    Still::Inside* still = nullptr;  // between begin and end, when there is one
    float place[5] = {};             // w, h, x, y, zoom
    unsigned life = 1;

    Call& note(Call::What what, std::initializer_list<float> at, uint32_t color = 0, int32_t more = 0) {
        Call& c = calls.emplace_back();
        c.what = what, c.color = color, c.more = more;
        std::copy(at.begin(), at.end(), c.at);
        return c;
    }
    void play(const Call& c, const Fading& fade, std::vector<bool>& faded) {
        const float* a = c.at;
        const uint32_t points = static_cast<uint32_t>(c.points.size() / 2);
        switch (c.what) {
            case Call::Box: return table.draw_box(this, a[0], a[1], a[2], a[3], &c.box);
            case Call::Line: return table.draw_line(this, a[0], a[1], a[2], a[3], a[4], c.color);
            case Call::Lines: return table.draw_lines(this, c.points.data(), points, a[0], c.color, c.more);
            case Call::Poly: return table.draw_poly(this, c.points.data(), points, c.color);
            case Call::Circle: return table.draw_circle(this, a[0], a[1], a[2], a[3], c.color);
            case Call::Arc: return table.draw_arc(this, a[0], a[1], a[2], a[3], a[4], a[5], c.color);
            case Call::Clip: return table.clip_begin(this, a[0], a[1], a[2], a[3], a[4]);
            case Call::ClipEnd: return table.clip_end(this);
            case Call::Fade: return faded.push_back(fade.begin(fade.on, a[0], c.more ? a + 1 : nullptr));
            case Call::FadeEnd:
                if (faded.back()) fade.end(fade.on);
                return faded.pop_back();
            case Call::Text:
                textTurn = c.turn, table.draw_text_ex(this, a[0], a[1], c.words.c_str(), &c.text), textTurn = {};
        }
    }
    bool target(ComPtr<ID2D1DCRenderTarget>& out, ComPtr<ID2D1SolidColorBrush>& ink) {
        // On the processor: the graphics card is the game's
        const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        return SUCCEEDED(d2d->CreateDCRenderTarget(&how, &out)) && SUCCEEDED(out->CreateSolidColorBrush(D2D1::ColorF(0), &ink));
    }
    bool open(HDC on, int w, int h) {
        const RECT all{0, 0, w, h};
        if (FAILED(to->BindDC(on, &all))) return false;
        to->BeginDraw();
        to->SetTransform(base);
        to->Clear(D2D1::ColorF(0, 0));
        return true;
    }
    bool keep(Still::Inside::Kept& out, size_t from, size_t until, const Fading& fade);
    bool playAll(HDC dc, const Fading& fade);
    HDC dc = nullptr;
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> write;
    struct Font {
        ComPtr<IDWriteFontFace> face;
        float capital = 0.7f, ascent = 1.08f, descent = 0.25f;  // of an em
    };
    Font fonts[4];  // the plain one, KEROSENE_FONT_SEMICONDENSED and _CONDENSED, _SERIF: the plain one again where Windows hasn't got them
    static size_t which(KeroFont font) { return font == KEROSENE_FONT_SEMICONDENSED ? 1u : font == KEROSENE_FONT_CONDENSED ? 2u : font == KEROSENE_FONT_SERIF ? 3u : 0u; }
    ComPtr<ID2D1DCRenderTarget> to;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1StrokeStyle> round;
    D2D1_MATRIX_3X2_F base{};
    struct Word {
        ComPtr<ID2D1PathGeometry> shape;  // at 100 units an em, from the baseline's left end
        float width = 0;
    };
    std::map<std::string, Word> words;

    ID2D1Brush* paint(uint32_t c) {
        brush->SetColor(D2D1::ColorF(c >> 8, static_cast<float>(c & 0xFF) / 255));
        return brush.Get();
    }
    // A path through the points; `body` may add more to it.
    template <typename Body>
    ComPtr<ID2D1PathGeometry> path(D2D1_POINT_2F from, bool filled, bool closed, Body body) {
        ComPtr<ID2D1PathGeometry> g;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(d2d->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return nullptr;
        sink->BeginFigure(from, filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        body(sink.Get());
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        return SUCCEEDED(sink->Close()) ? g : nullptr;
    }
    ComPtr<ID2D1PathGeometry> through(const float* xy, uint32_t n, bool filled, bool closed) {
        return path({xy[0], xy[1]}, filled, closed, [&](ID2D1GeometrySink* s) {
            for (uint32_t i = 1; i < n; i++) s->AddLine({xy[2 * i], xy[2 * i + 1]});
        });
    }

    const Word* word(const char* utf8, size_t which) {
        const ComPtr<IDWriteFontFace>& face = fonts[which].face;
        const std::string name = std::to_string(which) + utf8;
        const auto had = words.find(name);
        if (had != words.end()) return &had->second;
        if (words.size() > 400) words.clear();  // speeds, distances and places: they come back quickly
        std::vector<UINT32> letters;
        for (const char* c = utf8; *c; c++) {  // ASCII, and what takes two bytes: the degree sign and the half
            const auto first = static_cast<unsigned char>(*c);
            const bool two = first >= 0xC2 && first < 0xE0 && (static_cast<unsigned char>(c[1]) & 0xC0) == 0x80;
            letters.push_back(two ? (first & 0x1Fu) << 6 | (static_cast<unsigned char>(*++c) & 0x3Fu) : first);
        }
        if (letters.empty()) return nullptr;
        std::vector<UINT16> glyphs(letters.size());
        std::vector<DWRITE_GLYPH_METRICS> sizes(letters.size());
        const UINT32 n = static_cast<UINT32>(letters.size());
        DWRITE_FONT_METRICS font;
        face->GetMetrics(&font);
        if (FAILED(face->GetGlyphIndices(letters.data(), n, glyphs.data())) || FAILED(face->GetDesignGlyphMetrics(glyphs.data(), n, sizes.data()))) return nullptr;
        Word made;
        std::vector<float> steps;
        for (const auto& s : sizes) steps.push_back(100.0f * static_cast<float>(s.advanceWidth) / static_cast<float>(font.designUnitsPerEm)), made.width += steps.back();
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(d2d->CreatePathGeometry(&made.shape)) || FAILED(made.shape->Open(&sink))) return nullptr;
        if (FAILED(face->GetGlyphRunOutline(100, glyphs.data(), steps.data(), nullptr, n, FALSE, FALSE, sink.Get())) || FAILED(sink->Close())) return nullptr;
        return &(words[name] = made);
    }
};

namespace {

D2D1_POINT_2F onCircle(float cx, float cy, float r, float deg) {
    const float a = deg * 3.14159265f / 180;
    return {cx + r * std::sin(a), cy - r * std::cos(a)};
}

struct Paper {  // a picture in memory to draw on
    Paper(int w, int h) {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof info.bmiHeader, info.bmiHeader.biWidth = w, info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1, info.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (bitmap) before = SelectObject(dc, bitmap);
    }
    ~Paper() {
        if (bitmap) SelectObject(dc, before), DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
    Paper(const Paper&) = delete;
    Paper& operator=(const Paper&) = delete;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ before = nullptr;
    void* bits = nullptr;
};

}  // namespace

// These calls as a picture of their own, no bigger than what can be seen of them
bool Canvas2D::Inside::keep(Still::Inside::Kept& out, size_t from, size_t until, const Fading& fade) {
    const int w = static_cast<int>(place[0]), h = static_cast<int>(place[1]);
    const Paper paper(w, h);
    ComPtr<ID2D1DCRenderTarget> aside;
    ComPtr<ID2D1SolidColorBrush> ink;
    if (!paper.bitmap || !target(aside, ink)) return false;
    std::swap(to, aside), std::swap(brush, ink);
    bool good = open(paper.dc, w, h);
    if (good) {
        std::vector<bool> faded;
        for (size_t i = from; i < until; i++) play(calls[i], fade, faded);
        good = SUCCEEDED(to->EndDraw());
    }
    std::swap(to, aside), std::swap(brush, ink);
    GdiFlush();
    if (!good) return false;
    const auto* pixels = static_cast<const uint32_t*>(paper.bits);
    int left = w, right = -1, top = h, bottom = -1;
    for (int y = 0; y < h; y++) {
        const uint32_t *row = pixels + static_cast<size_t>(y) * static_cast<size_t>(w), *end = row + w;
        const uint32_t* first = std::find_if(row, end, [](uint32_t p) { return p != 0; });
        if (first == end) continue;
        const uint32_t* last = end - 1;
        while (!*last) last--;
        left = std::min(left, static_cast<int>(first - row)), right = std::max(right, static_cast<int>(last - row));
        top = std::min(top, y), bottom = y;
    }
    if (right < 0) return true;
    out.at = D2D1::RectF(static_cast<float>(left), static_cast<float>(top), static_cast<float>(right + 1), static_cast<float>(bottom + 1));
    const auto how = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    return SUCCEEDED(to->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(right + 1 - left), static_cast<UINT32>(bottom + 1 - top)), pixels + static_cast<size_t>(top) * static_cast<size_t>(w) + left, static_cast<UINT32>(w) * 4, how, &out.picture));
}

// The calls written down since begin: those that haven't changed for a while as pictures, the others drawn, in the same order
bool Canvas2D::Inside::playAll(HDC on, const Fading& fade) {
    using Kept = Still::Inside::Kept;
    constexpr int kOld = 15, kWorth = 12;  // drawings without a change; calls, or a picture would cost more than it saves
    Still::Inside& s = *still;
    if (s.life != life || !std::equal(place, place + 5, s.place)) s.kept.clear(), s.ages.clear(), s.least = 0, s.life = life, std::copy(place, place + 5, s.place);
    s.turn++;
    std::vector<Still::Inside::Unit> units;
    for (size_t i = 0; i < calls.size();) {
        Still::Inside::Unit u{i, i, 0xCBF29CE484222325ull, 0};
        int deep = 0;
        do {
            const Call& c = calls[u.to++];
            deep += c.what == Call::Clip || c.what == Call::Fade ? 1 : c.what == Call::ClipEnd || c.what == Call::FadeEnd ? -1 : 0;
            u.name = c.name(u.name), u.weight += c.weight();
        } while (deep > 0 && u.to < calls.size());
        if (deep != 0) return false;  // one without its other half
        i = u.to, units.push_back(u);
    }
    std::vector<int> times;
    for (const auto& u : units) {
        auto& a = s.ages[u.name];
        if (a.seen != s.turn) a.times = a.seen + 1 == s.turn ? std::min(a.times + 1, kOld) : 1, a.seen = s.turn;
        times.push_back(a.times);
    }
    if (s.ages.size() > 4000)
        for (auto a = s.ages.begin(); a != s.ages.end();) a = a->second.seen == s.turn ? std::next(a) : s.ages.erase(a);
    // Which pictures go where; the longest that fits
    struct Step { size_t from, to; size_t kept; };  // of units; kept: which picture, or none
    static constexpr size_t kNone = ~size_t{0};
    std::vector<Step> steps;
    const auto plan = [&] {
        steps.clear();
        for (size_t i = 0; i < units.size();) {
            size_t best = kNone;
            for (size_t k = 0; k < s.kept.size(); k++) {
                const auto& names = s.kept[k].names;
                if (names.size() > units.size() - i || (best != kNone && names.size() <= s.kept[best].names.size())) continue;
                if (std::equal(names.begin(), names.end(), units.begin() + static_cast<ptrdiff_t>(i), [](uint64_t n, const auto& u) { return n == u.name; })) best = k;
            }
            const size_t next = best == kNone ? i + 1 : i + s.kept[best].names.size();
            if (best == kNone && !steps.empty() && steps.back().kept == kNone) steps.back().to = next;
            else steps.push_back({i, next, best});
            i = next;
        }
        return static_cast<size_t>(std::count_if(steps.begin(), steps.end(), [](const Step& p) { return p.kept != kNone; }));
    };
    // Cut into many small ones little by little, as lamps go on and off: made anew
    if (plan() > s.least + 4) s.kept.clear(), s.least = 0, plan();
    const bool none = s.kept.empty();
    const bool waits = s.failed && s.turn < s.madeAt + 40;
    const int worth = none || s.turn >= s.madeAt + 40 ? kWorth : 100;  // making one costs too: small ones only now and then, or what changes by turns would have them made all the time
    bool made = false;
    for (const Step& p : std::vector<Step>(steps)) {
        if (p.kept != kNone || waits) continue;
        for (size_t i = p.from; i < p.to;) {
            size_t until = i;
            int weight = 0;
            while (until < p.to && times[until] >= kOld) weight += units[until++].weight;
            if (weight >= worth) {
                Kept k;
                for (size_t n = i; n < until; n++) k.names.push_back(units[n].name);
                s.madeAt = s.turn, s.failed = !keep(k, units[i].from, units[until - 1].to, fade);
                if (s.failed) break;
                s.kept.push_back(std::move(k)), made = true;
            }
            i = std::max(until, i + 1);
        }
    }
    if (made) {
        const size_t now = plan();
        if (none) s.least = now;
    }
    if (!open(on, static_cast<int>(place[0]), static_cast<int>(place[1]))) return false;
    std::vector<bool> faded;
    for (const Step& p : steps) {
        if (p.kept == kNone) {
            for (size_t i = units[p.from].from; i < units[p.to - 1].to; i++) play(calls[i], fade, faded);
            continue;
        }
        Kept& k = s.kept[p.kept];
        k.used = s.turn;
        if (!k.picture) continue;
        to->SetTransform(D2D1::IdentityMatrix());
        to->DrawBitmap(k.picture.Get(), k.at, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        to->SetTransform(base);
    }
    const uint64_t turn = s.turn;
    s.kept.erase(std::remove_if(s.kept.begin(), s.kept.end(), [turn](const Kept& k) { return k.used + 120 < turn; }), s.kept.end());
    return SUCCEEDED(to->EndDraw());
}

Canvas2D::Canvas2D() : in_(std::make_unique<Inside>()) {
    Inside& me = *in_;
    ComPtr<IDWriteFontCollection> fonts;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, me.d2d.GetAddressOf()))) return;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(me.write.GetAddressOf())))) return;
    if (FAILED(me.write->GetSystemFontCollection(&fonts))) return;
    const auto load = [&fonts](const wchar_t* name, bool any, DWRITE_FONT_STRETCH stretch, DWRITE_FONT_WEIGHT weight, Inside::Font& out) {
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteFont> font;
        UINT32 at = 0;
        BOOL there = FALSE;
        if (FAILED(fonts->FindFamilyName(name, &at, &there)) || !there) at = 0;
        if (!there && !any) return false;
        if (FAILED(fonts->GetFontFamily(at, &family)) || FAILED(family->GetFirstMatchingFont(weight, stretch, DWRITE_FONT_STYLE_NORMAL, &font))) return false;
        if (FAILED(font->CreateFontFace(&out.face))) return false;
        DWRITE_FONT_METRICS m;
        out.face->GetMetrics(&m);
        const float em = static_cast<float>(m.designUnitsPerEm);
        out.capital = static_cast<float>(m.capHeight) / em, out.ascent = static_cast<float>(m.ascent) / em, out.descent = static_cast<float>(m.descent) / em;
        return true;
    };
    if (!load(L"Segoe UI", true, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_WEIGHT_SEMI_BOLD, me.fonts[0])) return;
    if (!load(L"Bahnschrift", false, DWRITE_FONT_STRETCH_SEMI_CONDENSED, DWRITE_FONT_WEIGHT_SEMI_BOLD, me.fonts[1])) me.fonts[1] = me.fonts[0];
    if (!load(L"Bahnschrift", false, DWRITE_FONT_STRETCH_CONDENSED, DWRITE_FONT_WEIGHT_BOLD, me.fonts[2])) me.fonts[2] = me.fonts[0];
    if (!load(L"Georgia", false, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_WEIGHT_BOLD, me.fonts[3])) me.fonts[3] = me.fonts[0];
    const auto style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    if (FAILED(me.d2d->CreateStrokeStyle(style, nullptr, 0, &me.round))) return;

    KeroseneApiV1& t = me.table;
    t.size = sizeof t, t.context = &me;
    t.draw_box = [](void* c, float x, float y, float w, float h, const KeroBoxStyleV1* s) {
        Inside& in = *static_cast<Inside*>(c);
        const D2D1_ROUNDED_RECT whole{{x, y, x + w, y + h}, s->radius, s->radius};
        if ((s->shadow & 0xFF) && s->shadow_size > 0) {  // rings, each a little fainter than the one inside it
            constexpr int kRings = 12;
            for (int i = 1; i <= kRings; i++) {
                const float by = s->shadow_size / 2 * static_cast<float>(i) / kRings, l = x + s->shadow_x, t = y + s->shadow_y;
                const uint32_t faint = (s->shadow & 0xFFFFFF00u) | std::max(1u, (s->shadow & 0xFF) / kRings);
                in.to->FillRoundedRectangle({{l - by, t - by, l + w + by, t + h + by}, s->radius + by, s->radius + by}, in.paint(faint));
            }
        }
        if (s->fill_to) {
            const auto color = [](uint32_t c) { return D2D1::ColorF(c >> 8, static_cast<float>(c & 0xFF) / 255); };
            const D2D1_GRADIENT_STOP ends[] = {{0, color(s->fill)}, {1, color(s->fill_to)}};
            ComPtr<ID2D1GradientStopCollection> stops;
            ComPtr<ID2D1LinearGradientBrush> ramp;
            const D2D1_POINT_2F to = s->horizontal ? D2D1_POINT_2F{x + w, y} : D2D1_POINT_2F{x, y + h};
            if (SUCCEEDED(in.to->CreateGradientStopCollection(ends, 2, &stops)) && SUCCEEDED(in.to->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({x, y}, to), stops.Get(), &ramp)))
                in.to->FillRoundedRectangle(whole, ramp.Get());
        } else if (s->fill & 0xFF) {
            in.to->FillRoundedRectangle(whole, in.paint(s->fill));
        }
        if (const float b = s->border_width > 0 ? s->border_width : 1; s->border & 0xFF) {
            const float half = b / 2, r = std::max(0.0f, s->radius - half);
            in.to->DrawRoundedRectangle({{x + half, y + half, x + w - half, y + h - half}, r, r}, in.paint(s->border), b);
        }
    };
    t.draw_line = [](void* c, float x0, float y0, float x1, float y1, float w, uint32_t col) {
        Inside& in = *static_cast<Inside*>(c);
        in.to->DrawLine({x0, y0}, {x1, y1}, in.paint(col), w);
    };
    t.draw_lines = [](void* c, const float* xy, uint32_t n, float w, uint32_t col, int32_t closed) {
        Inside& in = *static_cast<Inside*>(c);
        if (const auto g = in.through(xy, n, false, closed != 0)) in.to->DrawGeometry(g.Get(), in.paint(col), w, in.round.Get());
    };
    t.draw_poly = [](void* c, const float* xy, uint32_t n, uint32_t col) {
        Inside& in = *static_cast<Inside*>(c);
        if (const auto g = in.through(xy, n, true, true)) in.to->FillGeometry(g.Get(), in.paint(col));
    };
    t.draw_circle = [](void* c, float x, float y, float r, float w, uint32_t col) {
        Inside& in = *static_cast<Inside*>(c);
        if (w > 0) in.to->DrawEllipse({{x, y}, r - w / 2, r - w / 2}, in.paint(col), w);
        else in.to->FillEllipse({{x, y}, r, r}, in.paint(col));
    };
    // The radius is the outer edge, as paint.h has it. The dial has no filled slices.
    t.draw_arc = [](void* c, float x, float y, float r, float w, float from, float to, uint32_t col) {
        Inside& in = *static_cast<Inside*>(c);
        const float middle = r - w / 2;
        // An arc that ends where it starts may be drawn as its mirror image, by rounding: the half ring over the dial until 1.8
        if (to - from >= 359.9f) return in.to->DrawEllipse({{x, y}, middle, middle}, in.paint(col), w);
        const auto g = in.path(onCircle(x, y, middle, from), false, false, [&](ID2D1GeometrySink* s) {
            s->AddArc({onCircle(x, y, middle, to), {middle, middle}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, to - from > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
        });
        if (g) in.to->DrawGeometry(g.Get(), in.paint(col), w);
    };
    fade_ = {&me,
             [](void* c, float alpha, const float* disc) {
                 Inside& in = *static_cast<Inside*>(c);
                 ComPtr<ID2D1RectangleGeometry> all;
                 ComPtr<ID2D1EllipseGeometry> hole;
                 ComPtr<ID2D1GeometryGroup> rest;
                 if (disc) {
                     if (FAILED(in.d2d->CreateRectangleGeometry(D2D1::RectF(-30000, -30000, 30000, 30000), &all)) || FAILED(in.d2d->CreateEllipseGeometry({{disc[0], disc[1]}, disc[2], disc[2]}, &hole))) return false;
                     ID2D1Geometry* both[] = {all.Get(), hole.Get()};
                     if (FAILED(in.d2d->CreateGeometryGroup(D2D1_FILL_MODE_ALTERNATE, both, 2, &rest))) return false;
                 }
                 in.to->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), rest.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), alpha), nullptr);
                 return true;
             },
             [](void* c) { static_cast<Inside*>(c)->to->PopLayer(); }};
    t.clip_begin = [](void* c, float x, float y, float w, float h, float) {  // square corners
        static_cast<Inside*>(c)->to->PushAxisAlignedClip({x, y, x + w, y + h}, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    };
    t.clip_end = [](void* c) { static_cast<Inside*>(c)->to->PopAxisAlignedClip(); };
    t.draw_text_ex = [](void* c, float x, float y, const char* utf8, const KeroTextStyleV1* s) {
        Inside& in = *static_cast<Inside*>(c);
        const size_t which = Inside::which(s->font);
        const Inside::Font& font = in.fonts[which];
        const Inside::Word* word = in.word(utf8, which);
        const float zoom = s->font_size / 100, atX = x, atY = y;
        if (!word || !(zoom > 0)) return;
        const uint32_t across = s->flags & 3, down = s->flags & 12;
        if (across == KEROSENE_TEXT_CENTER) x -= word->width * zoom / 2;
        if (across == KEROSENE_TEXT_RIGHT) x -= word->width * zoom;
        if (down == KEROSENE_TEXT_TOP) y += font.ascent * s->font_size;
        if (down == KEROSENE_TEXT_MIDDLE) y += font.capital * s->font_size / 2;
        if (down == KEROSENE_TEXT_BOTTOM) y -= font.descent * s->font_size;
        const TextTurn turn = textTurn;
        in.to->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(x, y) * D2D1::Matrix3x2F::Skew(-turn.lean, 0, {atX, atY}) * D2D1::Matrix3x2F::Rotation(turn.degrees, {atX, atY}) * *D2D1::Matrix3x2F::ReinterpretBaseType(&in.base));
        if ((s->flags & KEROSENE_TEXT_OUTLINE) && s->effect_size > 0) in.to->DrawGeometry(word->shape.Get(), in.paint(s->effect_color), 2 * s->effect_size / zoom, in.round.Get());
        in.to->FillGeometry(word->shape.Get(), in.paint(s->color));
        in.to->SetTransform(in.base);
    };
    KeroseneApiV1& n = me.notes;
    n = t;
    n.draw_box = [](void* c, float x, float y, float w, float h, const KeroBoxStyleV1* s) { static_cast<Inside*>(c)->note(Call::Box, {x, y, w, h}).box = *s; };
    n.draw_line = [](void* c, float x0, float y0, float x1, float y1, float w, uint32_t col) { static_cast<Inside*>(c)->note(Call::Line, {x0, y0, x1, y1, w}, col); };
    n.draw_lines = [](void* c, const float* xy, uint32_t count, float w, uint32_t col, int32_t closed) { static_cast<Inside*>(c)->note(Call::Lines, {w}, col, closed).points.assign(xy, xy + 2 * static_cast<size_t>(count)); };
    n.draw_poly = [](void* c, const float* xy, uint32_t count, uint32_t col) { static_cast<Inside*>(c)->note(Call::Poly, {}, col).points.assign(xy, xy + 2 * static_cast<size_t>(count)); };
    n.draw_circle = [](void* c, float x, float y, float r, float w, uint32_t col) { static_cast<Inside*>(c)->note(Call::Circle, {x, y, r, w}, col); };
    n.draw_arc = [](void* c, float x, float y, float r, float w, float from, float to, uint32_t col) { static_cast<Inside*>(c)->note(Call::Arc, {x, y, r, w, from, to}, col); };
    n.clip_begin = [](void* c, float x, float y, float w, float h, float r) { static_cast<Inside*>(c)->note(Call::Clip, {x, y, w, h, r}); };
    n.clip_end = [](void* c) { static_cast<Inside*>(c)->note(Call::ClipEnd, {}); };
    n.draw_text_ex = [](void* c, float x, float y, const char* utf8, const KeroTextStyleV1* s) {
        Call& call = static_cast<Inside*>(c)->note(Call::Text, {x, y});
        call.text = *s, call.turn = textTurn, call.words = utf8;
    };
    me.noteFade = {&me,
                   [](void* c, float alpha, const float* disc) {
                       static_cast<Inside*>(c)->note(Call::Fade, {alpha, disc ? disc[0] : 0, disc ? disc[1] : 0, disc ? disc[2] : 0}, 0, disc != nullptr);
                       return true;
                   },
                   [](void* c) { static_cast<Inside*>(c)->note(Call::FadeEnd, {}); }};
}
Canvas2D::~Canvas2D() = default;

const KeroseneApiV1* Canvas2D::api() const { return in_->still ? &in_->notes : &in_->table; }

bool Canvas2D::begin(HDC__* dc, int w, int h, float x, float y, float zoom, Still* still) {
    Inside& me = *in_;
    if (!me.table.draw_text_ex) return false;  // something was missing at the start
    if (!me.to && !me.target(me.to, me.brush)) return me.to.Reset(), false;
    me.base = D2D1::Matrix3x2F::Translation(-x, -y) * D2D1::Matrix3x2F::Scale(zoom, zoom);
    me.still = still ? still->in_.get() : nullptr;
    if (me.still) {
        const float place[] = {static_cast<float>(w), static_cast<float>(h), x, y, zoom};
        std::copy(place, place + 5, me.place);
        me.calls.clear(), me.dc = dc, fading = me.noteFade;
        return true;
    }
    if (!me.open(dc, w, h)) return false;
    fading = fade_;
    return true;
}
bool Canvas2D::end() {
    fading = {};
    Inside& me = *in_;
    const bool good = me.still ? me.playAll(me.dc, fade_) : SUCCEEDED(me.to->EndDraw());
    me.still = nullptr;
    if (good) return true;
    me.brush.Reset(), me.to.Reset(), me.life++;  // made again next time
    return false;
}

}  // namespace sp
