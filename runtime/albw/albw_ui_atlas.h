// The port's own UI art, from the game: textures from the game's layout
// archives (the HUD's sockets, item icons, digits, frames), decoded from
// the player's dump and packed into one image for the compositor
// (albw_gpu::kUiAtlas quads), and the layouts that place them
// (albw_bflyt.h).  Nothing of the game's is shipped.
#pragma once

#include "albw_bflim.h"
#include "albw_bflyt.h"
#include "albw_font.h"

#include <array>
#include <bitset>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

class RomFsPatcher;

// Where a texture landed in the atlas.
struct UiSprite {
    float U0 = 0, V0 = 0, U1 = 0, V1 = 0;  // atlas coordinates, 0..1
    int Width = 0, Height = 0;             // its size, pixels
    // The part that isn't transparent, in its own pixels.
    int OpaqueX0 = 0, OpaqueY0 = 0, OpaqueX1 = 0, OpaqueY1 = 0;
};

// What to load.  A texture (Archive "Archive/Lyt_Game.arc", Texture
// "II_Rupy16x32_00"), or a part of one (W > 0: the rectangle X, Y, W, H),
// known by Key (the texture's name if empty).
struct UiArtRequest {
    std::string Archive, Texture, Key;
    int X = 0, Y = 0, W = 0, H = 0;
    // >= 0: Archive is a BCH file in the RomFS (e.g. the maps'
    // "World/Layout/MapTexture/Lyt_FieldLight.bch") and this its texture's
    // number; Texture is then only the name (the key when Key is empty).
    int Bch = -1;
    // Coloured as a layout material colours it (LayoutPane::Black/White):
    // each channel mixed from Black to White by the texel's value.
    uint32_t Black = 0, White = 0xFFFFFFFF;
};
struct UiLayoutRequest {
    std::string Archive, Layout;  // "Archive/Lyt_Game.arc", "Gm_RupeeT"
};
// The port's own lettering, known by Key ("text", "title"...).
struct UiFontRequest {
    std::string Key;
    TextFont Font = TextFont::RocknRollOne;
    float PixelHeight = 48, Outline = 0;
};
struct UiArtList {
    std::vector<UiArtRequest> Art;
    std::vector<UiLayoutRequest> Layouts;
    std::vector<UiFontRequest> Fonts;
    // Letters the fonts need besides Latin (the game text's, GameText::Characters).
    std::u32string Characters;
    // The game's region folder ("JP", "KR"...): its own font draws the
    // letters the built-in typefaces haven't got.
    std::string GameFontFolder;
    // Pictures the port draws itself (the PlayStation buttons' marks), by key.
    std::vector<std::pair<std::string, Image>> Drawn;
};

// A font in the atlas: each letter's picture (the sprite "Key:<code>") and
// its metrics, in the pixels it was drawn at.
struct UiFontGlyph {
    const UiSprite* Sprite = nullptr;  // null for a space
    float Left = 0, Top = 0, Advance = 0;
};
struct UiFont {
    float PixelHeight = 0, Ascent = 0, LineHeight = 0;
    std::map<char32_t, UiFontGlyph> Glyphs;
    // Latin letters looked up directly (most of every line).
    static constexpr char32_t kDirect = 0x180;
    std::array<UiFontGlyph, kDirect> Direct{};
    std::bitset<kDirect> HasDirect;
    const UiFontGlyph* Find(char32_t c) const {
        if (c < kDirect) return HasDirect[c] ? &Direct[c] : nullptr;
        const auto it = Glyphs.find(c);
        return it == Glyphs.end() ? nullptr : &it->second;
    }
    void Add(char32_t c, const UiFontGlyph& g) {
        if (c < kDirect) Direct[c] = g, HasDirect.set(c);
        else Glyphs[c] = g;
    }
};

class UiAtlas {
public:
    // Missing ones are skipped and listed in the returned report (a line for
    // the log).
    std::string Build(RomFsPatcher& romfs, const UiArtList& list);

    // nullptr if it wasn't loaded.
    const UiSprite* Find(std::string_view key) const;
    const Layout* FindLayout(std::string_view name) const;
    const UiFont* FindFont(std::string_view key) const;
    const Image& Pixels() const { return mPixels; }
    // After the GPU has it (the sprites and layouts stay).
    void ReleasePixels() { mPixels.Rgba = {}; }
    bool Empty() const { return mSprites.empty(); }
    void Clear() { *this = {}; }

private:
    Image mPixels;
    std::map<std::string, UiSprite, std::less<>> mSprites;
    std::map<std::string, Layout, std::less<>> mLayouts;
    std::map<std::string, UiFont, std::less<>> mFonts;
};

// Packs images into one (shelves, tallest first), each with a 2-pixel
// border of its own edge pixels so filtering never picks up a neighbour.
// Returns the rectangles in the same order (pixels, without the border).
struct PackedRect {
    int X = 0, Y = 0, W = 0, H = 0;
};
Image PackImages(const std::vector<const Image*>& images, std::vector<PackedRect>* rects, int width = 1024);

}  // namespace albw
