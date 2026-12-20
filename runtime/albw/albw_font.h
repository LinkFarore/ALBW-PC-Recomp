// The text font option: the game's letters redrawn in RocknRoll One, sharp at
// any resolution.
//
// ALBW keeps its text font in the RomFS (<region>/RegionBoot.szs, a BFFNT:
// one 512x1024 A4 sheet of 18x24 cells, a white letter inside a dark outline,
// the outline at alpha 8/15 and the letter above it).  The game draws text
// from that sheet, so at 6x internal resolution the letters are enlarged
// 3DS pixels.  This builds the same sheet four times larger: every letter
// RocknRoll One has is drawn in the cell where the game's letter is (same
// baseline, centred on it, outline the same weight), and the few it lacks
// (button icons, Greek, kana...) are the game's own letters enlarged with
// clean edges.  The game's spacing, sizes and layouts don't change; the
// renderer swaps the sheet when the game uploads it (Gpu::AddReplacementTexture).
// RocknRoll One and Reggae One (Fontworks): SIL Open Font License 1.1
// (licenses/LICENSE-RocknRollOne.txt, LICENSE-ReggaeOne.txt).
#pragma once

#include "albw_bflim.h"

#include <cstdint>
#include <string>
#include <vector>

namespace albw {

class RomFsPatcher;

struct FontSheetReplacement {
    std::vector<uint8_t> GuestBytes;  // the sheet as the game uploads it (A4, tiled)
    uint32_t GuestWidth = 0, GuestHeight = 0;
    uint32_t Width = 0, Height = 0;   // the replacement, RGBA8, bottom row first (as the renderer keeps textures)
    std::vector<uint8_t> Rgba;
};

struct FontReplacement {
    std::vector<FontSheetReplacement> Sheets;
    int Drawn = 0, Kept = 0;  // letters drawn in RocknRoll One / the game's own, enlarged
};

enum class TextFont { Game = 0, RocknRollOne = 1, ReggaeOne = 2 };

// The game's button icons in its text (U+E000..E005: A B X Y as discs, L R
// as rounded squares) redrawn as the player's own buttons, in the same
// style (a ring and its symbol in the text's colour, the middle in the
// outline's).  Kind Round or Rect; the symbol is Label's letters or a
// PlayStation mark.
struct ButtonIcon {
    enum class Shape { Round, Rect } Kind = Shape::Round;
    enum class Mark { None, Cross, Circle, Triangle, Square } Symbol = Mark::None;
    std::string Label;  // when Symbol is None: "A", "LB", "K", "Spc" ...
};
struct ButtonIcons {
    bool Use = false;  // false: the game's own icons
    ButtonIcon Icons[6];
};

// The game's fonts from the RomFS (`regionFolder`: US, EU...) redrawn: the
// text font in `font`, the Hylian script's letters enlarged with clean edges.
// Empty Sheets and a reason in `report` when it can't be done.
// `font` Game keeps the game's letters (enlarged with clean edges, so the
// redrawn icons match them); the icons are redrawn when `icons.Use`.
FontReplacement BuildFontReplacement(RomFsPatcher& romfs, const std::string& regionFolder, TextFont font,
                                     std::string* report, const ButtonIcons& icons = {});

// One font from its BFFNT bytes (ttf null: every letter the game's own, enlarged).
// `keepPixels` (no ttf): the game's letters as they are, only larger.
FontReplacement BuildFontReplacementFromBffnt(const std::vector<uint8_t>& bffnt, const unsigned char* ttf,
                                              std::string* report, const ButtonIcons& icons = {},
                                              bool keepPixels = false);

// The port's own lettering (pause menu, HUD labels): letters of RocknRoll
// One (TextFont::RocknRollOne) or Reggae One drawn white inside a dark
// outline, `pixelHeight` from the top of the tallest letter to the bottom
// of the lowest, for the UI atlas.  Positions in those pixels from the pen
// position on the baseline.
struct UiGlyph {
    char32_t Code = 0;
    Image Picture;           // empty for a space
    float Left = 0, Top = 0;  // the picture's top-left from the pen (y down)
    float Advance = 0;
};
struct UiGlyphSet {
    float Ascent = 0, LineHeight = 0;  // pixels
    std::vector<UiGlyph> Glyphs;
};
UiGlyphSet RasterizeUiGlyphs(TextFont font, float pixelHeight, float outline, const std::u32string& codes);

// The same from the game's own text font (the largest BFFNT in
// <regionFolder>/RegionBoot.szs): for the letters the built-in typefaces
// haven't got (kana, kanji, hangul).  `pixelHeight` is the font's cell
// height drawn at that size.
std::vector<uint8_t> GameTextFont(RomFsPatcher& romfs, const std::string& regionFolder);
UiGlyphSet RasterizeGameGlyphs(const std::vector<uint8_t>& bffnt, float pixelHeight, float outline,
                               const std::u32string& codes);

}  // namespace albw
