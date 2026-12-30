#include "canvas.h"
#include "paint.h"

#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace sp {

using Microsoft::WRL::ComPtr;

struct Canvas2D::Inside {
    KeroseneApiV1 table{};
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

}  // namespace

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
}
Canvas2D::~Canvas2D() = default;

const KeroseneApiV1* Canvas2D::api() const { return &in_->table; }

bool Canvas2D::begin(HDC__* dc, int w, int h, float x, float y, float zoom) {
    Inside& me = *in_;
    if (!me.table.draw_text_ex) return false;  // something was missing at the start
    if (!me.to) {
        // On the processor: the graphics card is the game's, and a dial takes a millisecond or two.
        const auto how = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (FAILED(me.d2d->CreateDCRenderTarget(&how, &me.to)) || FAILED(me.to->CreateSolidColorBrush(D2D1::ColorF(0), &me.brush))) return me.to.Reset(), false;
    }
    const RECT all{0, 0, w, h};
    if (FAILED(me.to->BindDC(dc, &all))) return false;
    me.base = D2D1::Matrix3x2F::Translation(-x, -y) * D2D1::Matrix3x2F::Scale(zoom, zoom);
    me.to->BeginDraw();
    me.to->SetTransform(me.base);
    me.to->Clear(D2D1::ColorF(0, 0));
    fading = fade_;
    return true;
}
bool Canvas2D::end() {
    fading = {};
    Inside& me = *in_;
    const HRESULT result = me.to->EndDraw();
    if (SUCCEEDED(result)) return true;
    me.brush.Reset(), me.to.Reset();  // made again next time
    return false;
}

}  // namespace sp
