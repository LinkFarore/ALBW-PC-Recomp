// HUD profiles: where each piece of the single-screen HUD sits.
//
// A profile puts each piece (hearts, energy gauge, rupees, item buttons,
// minimap) at one of eight spots: the four corners and the four edge
// middles of the top screen.  Pieces that share a spot stack: in a corner
// either along the top or bottom edge or away from it (the profile says
// which), around the middle on the left and right edges, and side by side
// on the top and bottom edges.
//
// Nothing can overlap: each piece takes a fixed box, the size it has at its
// largest (twenty hearts in two rows with the keys, the whole button diamond
// with the A prompt, the rupees with Irene's bell, the dungeon minimap with
// its floor list), so it never grows into its neighbour when the game adds
// to it.  PlaceHud() reports a profile whose stacks would leave the screen
// or meet each other, and the menu offers only the spots that fit.
//
// Coordinates are the top screen's 400x240 pixels, from its top-left corner
// (stretched sideways with the picture in widescreen, like the rest of the
// HUD).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace albw {

enum class HudPiece : uint8_t { Hearts, Energy, Rupees, Buttons, Minimap };
constexpr int kHudPieceCount = 5;
enum class HudSpot : uint8_t { TopLeft, TopCenter, TopRight, MiddleLeft, MiddleRight, BottomLeft, BottomCenter, BottomRight };
constexpr int kHudSpotCount = 8;

const char* HudPieceName(HudPiece piece);   // "Hearts", for the menu
const char* HudSpotName(HudSpot spot);      // "Top left"
const char* HudSpotId(HudSpot spot);        // "top-left", for the settings file
bool HudSpotFromId(const std::string& id, HudSpot* spot);
const char* HudPieceId(HudPiece piece);     // "hearts", for the settings file
bool IsCorner(HudSpot spot);
bool IsBottom(HudSpot spot);
bool IsRight(HudSpot spot);

struct HudProfile {
    std::string Name;
    std::array<HudSpot, kHudPieceCount> Spot{};
    // Within a spot, lower first (nearest the corner or edge).
    std::array<uint8_t, kHudPieceCount> Order{};
    // Shown only for a few seconds when it changes (the Minimal preset's
    // rupees, energy gauge and minimap).
    std::array<bool, kHudPieceCount> Brief{};
    // A corner's pieces one under the other (true) or side by side.
    std::array<bool, kHudSpotCount> StackDown{};
    bool Preset = false;  // one of the built-in ones (not saved, not editable)

    HudSpot& At(HudPiece p) { return Spot[size_t(p)]; }
    HudSpot At(HudPiece p) const { return Spot[size_t(p)]; }
};

// Each spot's pieces numbered 0, 1, 2... in their order (ties kept as they
// are), as the menu's order arrows expect.
void NormalizeHudOrder(HudProfile& profile);

// Where the pieces' parts sit in their boxes (top-screen pixels from the
// box's corner), shared by the HUD, the game's own panes and the preview.
struct HudPartPlaces {
    // Item buttons: X, Y, B socket centres and the A prompt's.
    static constexpr float kX[2] = {47, 17}, kY[2] = {15, 49}, kB[2] = {79, 49}, kA[2] = {47, 83};
    // Hearts: the first heart's centre, the spacing; rows and the keys' row
    // with the keys under the hearts, and over them (hearts at the bottom).
    static constexpr float kHeartX = 9, kHeartStep = 14, kKeyStep = 16;
    static constexpr float kRows[2] = {5, 19}, kKeys = 39, kRowsLow[2] = {25, 39}, kKeysLow = 5;
    // Energy gauge: its centre (the long one 6 higher) and its arrow.
    static constexpr float kGaugeX = 15, kGaugeY = 54, kGaugeLY = 48, kArrowY = 21;
};

// The built-in profiles: Port default (the layout of earlier versions),
// Classic Zelda, Minimal and 3DS-like.
const std::vector<HudProfile>& HudPresets();

// The boxes each piece takes at its largest, in top-screen pixels.  The
// minimap's depends on its size setting.
struct HudSizes {
    std::array<float, kHudPieceCount> W{}, H{};
};
HudSizes DefaultHudSizes(float minimapScale);

struct HudBox {
    float X = 0, Y = 0, W = 0, H = 0;
    bool Overlaps(const HudBox& o, float gap = 0) const {
        return X < o.X + o.W + gap && o.X < X + W + gap && Y < o.Y + o.H + gap && o.Y < Y + H + gap;
    }
};

struct HudPlacement {
    std::array<HudBox, kHudPieceCount> Box{};
    bool Fits = true;
    std::string Problem;  // when it doesn't: what's wrong, for the menu
    const HudBox& Of(HudPiece p) const { return Box[size_t(p)]; }
};

constexpr float kHudScreenW = 400, kHudScreenH = 240;
constexpr float kHudMargin = 5, kHudGap = 4;

// Places the pieces of a profile.  (The game's own top-screen things that
// come and go are left to HudKeepOut below: a piece fades while they're up.)
HudPlacement PlaceHud(const HudProfile& profile, const HudSizes& sizes);

// The largest minimap size (0.6..1.6) the profile has room for.
float MaxMinimapScale(const HudProfile& profile);
// The size the minimap is drawn at: the player's, or less if the profile
// hasn't room for it.
inline float FittedMinimapScale(const HudProfile& profile, float wanted) {
    const float m = MaxMinimapScale(profile);
    return wanted < m ? wanted : m;
}

// The spots a piece could move to and still leave the profile fitting.
std::array<bool, kHudSpotCount> HudSpotsThatFit(const HudProfile& profile, HudPiece piece, const HudSizes& sizes);

// The game's own things that come and go on the top screen over play.  A HUD
// piece whose box meets one fades while it's up (as the rupees and minimap
// always did for message windows).
enum class HudKeepOut : uint8_t { MessageWindow };
HudBox HudKeepOutBox(HudKeepOut what);

}  // namespace albw
