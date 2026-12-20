// See albw_ui_draw.h.
#include "albw_ui_draw.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace albw {

using albw_gpu::ScreenQuad;

std::u16string Utf16FromUtf8(std::string_view s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        char32_t cp = c;
        int n = 0;
        if (c >= 0xF0) cp = c & 0x07, n = 3;
        else if (c >= 0xE0) cp = c & 0x0F, n = 2;
        else if (c >= 0xC0) cp = c & 0x1F, n = 1;
        ++i;
        for (int k = 0; k < n && i < s.size(); ++k, ++i) cp = cp << 6 | (s[i] & 0x3F);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out += char16_t(0xD800 + (cp >> 10));
            out += char16_t(0xDC00 + (cp & 0x3FF));
        } else {
            out += char16_t(cp);
        }
    }
    return out;
}

void UiPainter::Sprite(std::string_view key, float x, float y, float w, float h, uint32_t tint, float opacity,
                       bool mirrored, float shadow) {
    const UiSprite* sp = mArt.Find(key);
    const float o = opacity * mOpacity;
    if (!sp || o <= 0.01f || w <= 0 || h <= 0) return;
    const float x0 = std::round(x), y0 = std::round(y), x1 = std::round(x + w), y1 = std::round(y + h);
    auto quad = [&](float qx, float qw, bool flip, uint32_t color, float dy, float qo) {
        ScreenQuad q;
        q.Screen = albw_gpu::kUiAtlas;
        q.Color = color;
        q.Rect.X = qx, q.Rect.Y = y0 + dy, q.Rect.W = qw, q.Rect.H = y1 - y0;
        q.Rect.Opacity = qo;
        q.Rect.SrcX0 = flip ? sp->U1 : sp->U0, q.Rect.SrcX1 = flip ? sp->U0 : sp->U1;
        q.Rect.SrcY0 = sp->V0, q.Rect.SrcY1 = sp->V1;
        mLayout.Extra.push_back(q);
    };
    auto both = [&](uint32_t color, float dy, float qo) {
        if (!mirrored) {
            quad(x0, x1 - x0, false, color, dy, qo);
        } else {
            const float mid = std::round((x0 + x1) / 2);
            quad(x0, mid - x0, false, color, dy, qo);
            quad(mid, x1 - mid, true, color, dy, qo);
        }
    };
    if (shadow > 0) both(0xFF000000, std::round(shadow), 0.4f * o);
    both(tint, 0, o);
}

void UiPainter::SpriteFlipped(std::string_view key, float x, float y, float w, float h, bool flipX, bool flipY,
                              uint32_t tint, float opacity) {
    const UiSprite* sp = mArt.Find(key);
    const float o = opacity * mOpacity;
    if (!sp || o <= 0.01f) return;
    ScreenQuad q;
    q.Screen = albw_gpu::kUiAtlas;
    q.Color = tint;
    q.Rect.X = std::round(x), q.Rect.Y = std::round(y);
    q.Rect.W = std::round(x + w) - q.Rect.X, q.Rect.H = std::round(y + h) - q.Rect.Y;
    q.Rect.Opacity = o;
    q.Rect.SrcX0 = flipX ? sp->U1 : sp->U0, q.Rect.SrcX1 = flipX ? sp->U0 : sp->U1;
    q.Rect.SrcY0 = flipY ? sp->V1 : sp->V0, q.Rect.SrcY1 = flipY ? sp->V0 : sp->V1;
    mLayout.Extra.push_back(q);
}

void UiPainter::SpritePart(std::string_view key, float u0, float v0, float u1, float v1, float x, float y, float w,
                           float h, uint32_t tint, float opacity) {
    const UiSprite* sp = mArt.Find(key);
    const float o = opacity * mOpacity;
    if (!sp || o <= 0.01f || w <= 0 || h <= 0) return;
    ScreenQuad q;
    q.Screen = albw_gpu::kUiAtlas;
    q.Color = tint;
    q.Rect.X = x, q.Rect.Y = y, q.Rect.W = w, q.Rect.H = h;
    q.Rect.Opacity = o;
    q.Rect.SrcX0 = sp->U0 + (sp->U1 - sp->U0) * u0, q.Rect.SrcX1 = sp->U0 + (sp->U1 - sp->U0) * u1;
    q.Rect.SrcY0 = sp->V0 + (sp->V1 - sp->V0) * v0, q.Rect.SrcY1 = sp->V0 + (sp->V1 - sp->V0) * v1;
    mLayout.Extra.push_back(q);
}

void UiPainter::SpriteFit(std::string_view key, float x, float y, float w, float h, float opacity, float shadow) {
    const UiSprite* sp = mArt.Find(key);
    if (!sp || sp->Width <= 0 || sp->Height <= 0) return;
    const float k = std::min(w / sp->Width, h / sp->Height);
    const float sw = sp->Width * k, sh = sp->Height * k;
    Sprite(key, x + (w - sw) / 2, y + (h - sh) / 2, sw, sh, 0xFFFFFFFF, opacity, false, shadow);
}

void UiPainter::Rect(float x, float y, float w, float h, uint32_t color, float radius) {
    const float o = mOpacity;
    if (o <= 0.01f || w <= 0 || h <= 0) return;
    ScreenQuad q;
    q.Screen = -1;
    q.Color = color;
    q.Rect.X = x, q.Rect.Y = y, q.Rect.W = w, q.Rect.H = h;
    q.Rect.Opacity = o;
    if (radius > 0) q.Rect.Shape = albw_gpu::Mask::RoundRect, q.Rect.Radius = radius;
    mLayout.Extra.push_back(q);
}

void UiPainter::NineSlice(std::string_view corner, std::string_view edgeH, std::string_view edgeV,
                          std::string_view fill, float x, float y, float w, float h, float c, uint32_t tint,
                          float opacity) {
    c = std::min({c, w / 2, h / 2});
    // Whole pixels, so the pieces meet without seams.
    const float x0 = std::round(x), y0 = std::round(y), x3 = std::round(x + w), y3 = std::round(y + h);
    const float x1 = std::round(x0 + c), y1 = std::round(y0 + c), x2 = x3 - (x1 - x0), y2 = y3 - (y1 - y0);
    if (!fill.empty() && x2 > x1 && y2 > y1) Sprite(fill, x1, y1, x2 - x1, y2 - y1, tint, opacity);
    if (!edgeH.empty() && x2 > x1) {
        SpriteFlipped(edgeH, x1, y0, x2 - x1, y1 - y0, false, false, tint, opacity);
        SpriteFlipped(edgeH, x1, y2, x2 - x1, y3 - y2, false, true, tint, opacity);
    }
    if (!edgeV.empty() && y2 > y1) {
        SpriteFlipped(edgeV, x0, y1, x1 - x0, y2 - y1, false, false, tint, opacity);
        SpriteFlipped(edgeV, x2, y1, x3 - x2, y2 - y1, true, false, tint, opacity);
    }
    SpriteFlipped(corner, x0, y0, x1 - x0, y1 - y0, false, false, tint, opacity);
    SpriteFlipped(corner, x2, y0, x3 - x2, y1 - y0, true, false, tint, opacity);
    SpriteFlipped(corner, x0, y2, x1 - x0, y3 - y2, false, true, tint, opacity);
    SpriteFlipped(corner, x2, y2, x3 - x2, y3 - y2, true, true, tint, opacity);
}

float UiPainter::GlyphWidth(const ButtonGlyph& glyph, float size) const {
    if (glyph.Kind == ButtonGlyph::Shape::Round) return size;
    return std::max(size, TextWidth("text", glyph.Label, size * 0.5f) + size * 0.55f);
}

float UiPainter::Glyph(const ButtonGlyph& glyph, float x, float y, float size, float opacity) {
    // The game's colours: a gold rim, a dark middle, cream letters.
    constexpr uint32_t kRim = 0xFF5CC4EC, kFace = 0xFF101C2A, kLetter = 0xFFE0F4FA;
    const float w = GlyphWidth(glyph, size);
    const float saved = mOpacity;
    mOpacity *= opacity;
    const bool round = glyph.Kind == ButtonGlyph::Shape::Round;
    const float r = round ? size / 2 : glyph.Kind == ButtonGlyph::Shape::Pill ? size / 2 : size * 0.2f;
    const float rim = std::max(1.5f, size * 0.07f);
    Rect(x, y, w, size, kRim, r);
    Rect(x + rim, y + rim, w - 2 * rim, size - 2 * rim, kFace, std::max(0.0f, r - rim));
    if (!glyph.Mark.empty() && mArt.Find(glyph.Mark)) {
        const float m = size * 0.62f;
        Sprite(glyph.Mark, x + (w - m) / 2, y + (size - m) / 2, m, m, kLetter);
    } else {
        const bool big = round || glyph.Label.size() == 1;
        const float textSize = size * (big ? 0.62f : 0.48f);
        Text(big ? "title" : "text", glyph.Label, x + w / 2,
             y + (size - LineHeight(big ? "title" : "text", textSize)) / 2, textSize, kLetter, Align::Center);
    }
    mOpacity = saved;
    return w;
}

namespace {

// UTF-16 to code points (surrogate pairs joined; a lone half dropped).
std::u32string CodePoints(std::u16string_view s) {
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00) {
            if (i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
                c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
            else
                continue;
        } else if (c >= 0xDC00 && c < 0xE000) {
            continue;
        }
        out += c;
    }
    return out;
}

bool IsButtonIcon(char32_t c) { return c >= 0xE000 && c <= 0xE005; }

// Scripts written without spaces: a line may break after any of these.
bool BreaksAnywhere(char32_t c) {
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFF00 && c <= 0xFFEF);
}

struct TextLine {
    std::u32string Text;
    float Width = 0;
};

}  // namespace

ButtonGlyph UiPainter::InlineGlyph(char32_t c) const {
    if (mGlyphs) return mGlyphs(int(c - 0xE000));
    static const char* kLetters[] = {"A", "B", "X", "Y", "L", "R"};
    const bool face = c < 0xE004;
    return {face ? ButtonGlyph::Shape::Round : ButtonGlyph::Shape::Pill, kLetters[c - 0xE000]};
}

float UiPainter::Advance(const UiFont& font, char32_t c, float k, float size) const {
    if (IsButtonIcon(c)) return GlyphWidth(InlineGlyph(c), size * 0.95f) + size * 0.18f;
    const UiFontGlyph* g = font.Find(c);
    return g ? g->Advance * k : 0.0f;
}

namespace {

// Lines of the text after breaking at '\n' and (wrap > 0) to fit `wrap`.
template <typename AdvanceFn>
std::vector<TextLine> Lines(const std::u32string& text, float wrap, AdvanceFn&& advance) {
    std::vector<TextLine> lines;
    TextLine line;
    size_t breakAt = std::u32string::npos;  // where the line may break (the space's index, or after a CJK letter)
    bool breakIsSpace = false;
    auto measure = [&](const std::u32string& s) {
        float w = 0;
        for (char32_t d : s) w += advance(d);
        return w;
    };
    for (const char32_t c : text) {
        if (c == U'\n') {
            lines.push_back(std::move(line));
            line = {};
            breakAt = std::u32string::npos;
            continue;
        }
        line.Text += c;
        line.Width += advance(c);
        if (c == U' ') breakAt = line.Text.size() - 1, breakIsSpace = true;
        else if (BreaksAnywhere(c)) breakAt = line.Text.size(), breakIsSpace = false;
        if (wrap <= 0 || line.Width <= wrap || line.Text.size() < 2) continue;
        TextLine rest;
        if (breakAt != std::u32string::npos && breakAt > 0 && breakAt < line.Text.size()) {
            rest.Text = line.Text.substr(breakAt + (breakIsSpace ? 1 : 0));
            line.Text.resize(breakAt);
        } else {
            // One word wider than the line: split it before this letter.
            rest.Text = line.Text.substr(line.Text.size() - 1);
            line.Text.pop_back();
        }
        line.Width = measure(line.Text);
        rest.Width = measure(rest.Text);
        lines.push_back(std::move(line));
        line = std::move(rest);
        breakAt = std::u32string::npos;
    }
    lines.push_back(std::move(line));
    return lines;
}

}  // namespace

float UiPainter::LineHeight(std::string_view fontKey, float size) const {
    const UiFont* font = mArt.FindFont(fontKey);
    return font ? font->LineHeight * size / font->PixelHeight : size;
}

float UiPainter::TextWidth(std::string_view fontKey, std::u16string_view text, float size) const {
    const UiFont* font = mArt.FindFont(fontKey);
    if (!font) return 0;
    const float k = size / font->PixelHeight;
    float width = 0, best = 0;
    for (const char32_t c : CodePoints(text)) {
        if (c == U'\n') {
            best = std::max(best, width), width = 0;
            continue;
        }
        width += Advance(*font, c, k, size);
    }
    return std::max(best, width);
}

bool UiPainter::CanDraw(std::string_view fontKey, std::u16string_view text) const {
    const UiFont* font = mArt.FindFont(fontKey);
    if (!font) return false;
    for (const char32_t c : CodePoints(text))
        if (c != U'\n' && c != U' ' && !IsButtonIcon(c) && !font->Find(c)) return false;
    return true;
}

float UiPainter::TextWidth(std::string_view fontKey, std::string_view utf8, float size) const {
    return TextWidth(fontKey, Utf16FromUtf8(utf8), size);
}

float UiPainter::TextHeight(std::string_view fontKey, std::u16string_view text, float size, float wrap) const {
    const UiFont* font = mArt.FindFont(fontKey);
    if (!font) return 0;
    const float k = size / font->PixelHeight;
    const auto lines = Lines(CodePoints(text), wrap, [&](char32_t c) { return Advance(*font, c, k, size); });
    return float(lines.size()) * font->LineHeight * k;
}

float UiPainter::Text(std::string_view fontKey, std::u16string_view text, float x, float y, float size,
                      uint32_t color, Align align, float wrap) {
    const UiFont* font = mArt.FindFont(fontKey);
    if (!font || mOpacity <= 0.01f) return 0;
    const float k = size / font->PixelHeight;
    const float lineHeight = font->LineHeight * k;
    const auto lines = Lines(CodePoints(text), wrap, [&](char32_t c) { return Advance(*font, c, k, size); });
    float top = y;
    for (const auto& line : lines) {
        float pen = align == Align::Left ? x : align == Align::Center ? x - line.Width / 2 : x - line.Width;
        const float baseline = top + font->Ascent * k;
        for (const char32_t c : line.Text) {
            if (IsButtonIcon(c)) {
                const float box = size * 0.95f;
                pen += Glyph(InlineGlyph(c), pen + size * 0.06f, top + (lineHeight - box) / 2, box) + size * 0.12f;
                continue;
            }
            const UiFontGlyph* g = font->Find(c);
            if (!g) continue;
            if (g->Sprite) {
                // Letters aren't snapped one by one (their spacing would
                // jitter); the pen is.
                ScreenQuad q;
                q.Screen = albw_gpu::kUiAtlas;
                q.Color = color;
                q.Rect.X = std::round(pen) + g->Left * k, q.Rect.Y = std::round(baseline) + g->Top * k;
                q.Rect.W = g->Sprite->Width * k, q.Rect.H = g->Sprite->Height * k;
                q.Rect.Opacity = mOpacity;
                q.Rect.SrcX0 = g->Sprite->U0, q.Rect.SrcX1 = g->Sprite->U1;
                q.Rect.SrcY0 = g->Sprite->V0, q.Rect.SrcY1 = g->Sprite->V1;
                mLayout.Extra.push_back(q);
            }
            pen += g->Advance * k;
        }
        top += lineHeight;
    }
    return top - y;
}

float UiPainter::Text(std::string_view fontKey, std::string_view utf8, float x, float y, float size, uint32_t color,
                      Align align, float wrap) {
    return Text(fontKey, Utf16FromUtf8(utf8), x, y, size, color, align, wrap);
}

}  // namespace albw
