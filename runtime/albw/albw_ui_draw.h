// Drawing the port's own UI into a window layout: pieces of the UI atlas
// (the game's art), lettering and plain shapes, as compositor quads.  Used
// by the field HUD and the pause menu.
#pragma once

#include "albw_gpu.h"
#include "albw_ui_atlas.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

// How a button is shown in prompts and inside text: a controller's face
// button (a round badge with its letter), a shoulder or other button (a
// pill), or a key's name on a key cap.
struct ButtonGlyph {
    enum class Shape { Round, Pill, Key };
    Shape Kind = Shape::Key;
    std::string Label;  // "A", "LB", "Q", "Space" ...
    std::string Mark;   // instead of a label: a picture in the atlas ("ps-cross" ...)
};

class UiPainter {
public:
    UiPainter(albw_gpu::ScreenLayout& layout, const UiAtlas& art) : mLayout(layout), mArt(art) {}

    // Everything drawn after this is multiplied by `opacity` (fades).
    void SetOpacity(float opacity) { mOpacity = opacity; }
    float Opacity() const { return mOpacity; }

    // The game's button icons inside text (U+E000..U+E005: A B X Y L R) are
    // drawn as these; without it, as the 3DS letters.
    void SetButtonGlyphs(std::function<ButtonGlyph(int button)> glyphs) { mGlyphs = std::move(glyphs); }

    // A picture over the window rectangle, snapped to whole pixels.
    // `mirrored`: the texture is the left half of a symmetric picture.
    // `shadow`: a soft drop shadow that many pixels below it.
    void Sprite(std::string_view key, float x, float y, float w, float h, uint32_t tint = 0xFFFFFFFF,
                float opacity = 1.0f, bool mirrored = false, float shadow = 0);
    // A picture turned over: flipX mirrors left and right, flipY top and bottom.
    void SpriteFlipped(std::string_view key, float x, float y, float w, float h, bool flipX, bool flipY,
                       uint32_t tint = 0xFFFFFFFF, float opacity = 1.0f);
    // Part of a picture: (u0, v0)..(u1, v1) are fractions of the sprite.
    void SpritePart(std::string_view key, float u0, float v0, float u1, float v1, float x, float y, float w, float h,
                    uint32_t tint = 0xFFFFFFFF, float opacity = 1.0f);
    // A sprite fitted inside a box keeping its proportions, centred.
    void SpriteFit(std::string_view key, float x, float y, float w, float h, float opacity = 1.0f, float shadow = 0);
    void Rect(float x, float y, float w, float h, uint32_t color, float radius = 0);
    // A box from a top-left corner picture (`corner`), turned for the other
    // corners, with the strips `edgeH` (its top edge, stretched across) and
    // `edgeV` (its left edge, stretched down) and `fill` for the middle (any
    // may be empty).  `cornerSize`: the corner's size in the window.
    void NineSlice(std::string_view corner, std::string_view edgeH, std::string_view edgeV, std::string_view fill,
                   float x, float y, float w, float h, float cornerSize, uint32_t tint = 0xFFFFFFFF,
                   float opacity = 1.0f);
    // A button glyph `size` high at (x, y).  Returns its width (a long
    // name makes a wider pill or cap).
    float Glyph(const ButtonGlyph& glyph, float x, float y, float size, float opacity = 1.0f);
    float GlyphWidth(const ButtonGlyph& glyph, float size) const;

    // Lettering.  `text` is UTF-16 (the game's messages) or UTF-8; `size`
    // is the font's pixel height in the window; lines break at '\n' and,
    // with `wrap` > 0, between words (and between CJK characters) to fit
    // that width, a word too long for a line split where it must.  Returns
    // the height used.
    enum class Align { Left, Center, Right };
    float Text(std::string_view font, std::u16string_view text, float x, float y, float size, uint32_t color,
               Align align = Align::Left, float wrap = 0);
    float Text(std::string_view font, std::string_view utf8, float x, float y, float size, uint32_t color,
               Align align = Align::Left, float wrap = 0);
    float TextWidth(std::string_view font, std::u16string_view text, float size) const;
    // Every letter of `text` is in the font (spaces and button icons aside).
    bool CanDraw(std::string_view font, std::u16string_view text) const;
    float TextWidth(std::string_view font, std::string_view utf8, float size) const;
    // The height Text would use, without drawing.
    float TextHeight(std::string_view font, std::u16string_view text, float size, float wrap) const;
    float LineHeight(std::string_view font, float size) const;

    // The quads drawn so far (to keep a frame's drawing and repeat it).
    size_t QuadCount() const { return mLayout.Extra.size(); }
    std::vector<albw_gpu::ScreenQuad> QuadsSince(size_t start) const {
        return {mLayout.Extra.begin() + std::ptrdiff_t(start), mLayout.Extra.end()};
    }
    void AddQuads(const std::vector<albw_gpu::ScreenQuad>& quads) {
        mLayout.Extra.insert(mLayout.Extra.end(), quads.begin(), quads.end());
    }

private:
    // A letter's advance; the button icons' is their box.
    float Advance(const UiFont& font, char32_t c, float k, float size) const;
    ButtonGlyph InlineGlyph(char32_t c) const;
    albw_gpu::ScreenLayout& mLayout;
    const UiAtlas& mArt;
    float mOpacity = 1;
    std::function<ButtonGlyph(int)> mGlyphs;
};

std::u16string Utf16FromUtf8(std::string_view utf8);

}  // namespace albw
