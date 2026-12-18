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

// The game's fonts from the RomFS (`regionFolder`: US, EU...) redrawn: the
// text font in `font`, the Hylian script's letters enlarged with clean edges.
// Empty Sheets and a reason in `report` when it can't be done.
FontReplacement BuildFontReplacement(RomFsPatcher& romfs, const std::string& regionFolder, TextFont font,
                                     std::string* report);

// One font from its BFFNT bytes (ttf null: every letter the game's own, enlarged).
FontReplacement BuildFontReplacementFromBffnt(const std::vector<uint8_t>& bffnt, const unsigned char* ttf,
                                              std::string* report);

}  // namespace albw
