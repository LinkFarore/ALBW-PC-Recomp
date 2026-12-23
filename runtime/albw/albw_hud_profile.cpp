#include "albw_hud_profile.h"

#include <algorithm>
#include <cmath>

namespace albw {

namespace {

constexpr const char* kPieceNames[kHudPieceCount] = {"Hearts", "Energy gauge", "Rupees", "Item buttons", "Minimap"};
constexpr const char* kPieceIds[kHudPieceCount] = {"hearts", "energy", "rupees", "buttons", "minimap"};
constexpr const char* kSpotNames[kHudSpotCount] = {"Top left",    "Top middle",    "Top right",
                                                   "Left middle", "Right middle",  "Bottom left",
                                                   "Bottom middle", "Bottom right"};
constexpr const char* kSpotIds[kHudSpotCount] = {"top-left",    "top-middle",    "top-right",
                                                 "left-middle", "right-middle",  "bottom-left",
                                                 "bottom-middle", "bottom-right"};

HudProfile Make(const char* name, std::initializer_list<std::pair<HudPiece, HudSpot>> spots,
                std::initializer_list<HudSpot> down = {}, std::initializer_list<HudPiece> brief = {}) {
    HudProfile p;
    p.Name = name;
    p.Preset = true;
    uint8_t order = 0;
    for (const auto& [piece, spot] : spots) {
        p.At(piece) = spot;
        p.Order[size_t(piece)] = order++;
    }
    for (HudSpot s : down) p.StackDown[size_t(s)] = true;
    for (HudPiece b : brief) p.Brief[size_t(b)] = true;
    NormalizeHudOrder(p);
    return p;
}

}  // namespace

void NormalizeHudOrder(HudProfile& profile) {
    for (int s = 0; s < kHudSpotCount; ++s) {
        std::vector<int> in;
        for (int q = 0; q < kHudPieceCount; ++q)
            if (profile.Spot[q] == HudSpot(s)) in.push_back(q);
        std::stable_sort(in.begin(), in.end(), [&](int a, int b) { return profile.Order[a] < profile.Order[b]; });
        for (size_t k = 0; k < in.size(); ++k) profile.Order[in[k]] = uint8_t(k);
    }
}

const char* HudPieceName(HudPiece piece) { return kPieceNames[size_t(piece)]; }
const char* HudPieceId(HudPiece piece) { return kPieceIds[size_t(piece)]; }
const char* HudSpotName(HudSpot spot) { return kSpotNames[size_t(spot)]; }
const char* HudSpotId(HudSpot spot) { return kSpotIds[size_t(spot)]; }

bool HudSpotFromId(const std::string& id, HudSpot* spot) {
    for (int i = 0; i < kHudSpotCount; ++i)
        if (id == kSpotIds[i]) {
            *spot = HudSpot(i);
            return true;
        }
    return false;
}

bool IsCorner(HudSpot s) {
    return s == HudSpot::TopLeft || s == HudSpot::TopRight || s == HudSpot::BottomLeft || s == HudSpot::BottomRight;
}
bool IsBottom(HudSpot s) { return s == HudSpot::BottomLeft || s == HudSpot::BottomCenter || s == HudSpot::BottomRight; }
bool IsRight(HudSpot s) { return s == HudSpot::TopRight || s == HudSpot::MiddleRight || s == HudSpot::BottomRight; }

const std::vector<HudProfile>& HudPresets() {
    using P = HudPiece;
    using S = HudSpot;
    static const std::vector<HudProfile> presets = {
        // As earlier versions: hearts top-left, the buttons top-right, the
        // energy gauge and rupees side by side bottom-left, the map
        // bottom-right.
        Make("Port default", {{P::Hearts, S::TopLeft}, {P::Buttons, S::TopRight}, {P::Energy, S::BottomLeft},
                              {P::Rupees, S::BottomLeft}, {P::Minimap, S::BottomRight}}),
        // A Link to the Past's top row: the magic (energy) gauge and the
        // rupees on the left, the hearts on the right with the buttons under
        // them; the map bottom-left.
        Make("Classic Zelda", {{P::Energy, S::TopLeft}, {P::Rupees, S::TopLeft}, {P::Hearts, S::TopRight},
                               {P::Buttons, S::TopRight}, {P::Minimap, S::BottomLeft}},
             {S::TopRight}),
        // Only the hearts and buttons stay; the rest shows for a moment when
        // it changes.
        Make("Minimal", {{P::Hearts, S::TopLeft}, {P::Buttons, S::TopRight}, {P::Energy, S::BottomLeft},
                         {P::Rupees, S::BottomLeft}, {P::Minimap, S::BottomRight}},
             {}, {P::Energy, P::Rupees, P::Minimap}),
        // Where the 3DS's top screen has them: the energy gauge and hearts
        // bottom-left, the A prompt (with the buttons) bottom-right; the
        // touch screen's rupees and map top-right.
        Make("3DS-like", {{P::Energy, S::BottomLeft}, {P::Hearts, S::BottomLeft}, {P::Buttons, S::BottomRight},
                          {P::Rupees, S::TopRight}, {P::Minimap, S::TopRight}},
             {S::TopRight}),
    };
    return presets;
}

HudSizes DefaultHudSizes(float minimapScale) {
    HudSizes z;
    auto set = [&](HudPiece p, float w, float h) {
        z.W[size_t(p)] = w;
        z.H[size_t(p)] = h;
    };
    // Measured on the game's art (see albw_layout.cpp's HudPieceLayout):
    set(HudPiece::Hearts, 142, 47);   // two rows of ten (16 across, 14 apart), the keys' row
    set(HudPiece::Energy, 37, 96);    // the gauge (80 high as drawn) and its long form (88, 6 higher)
    set(HudPiece::Rupees, 84, 21);    // the counter's plate and Irene's bell
    set(HudPiece::Buttons, 96, 108);  // X, Y and B, and the A prompt under them
    // The overworld map (88 x 75 at size 1) or a dungeon floor, in its frame,
    // with the floor's tab over the top edge.
    const float k = std::clamp(minimapScale, 0.5f, 2.0f);
    set(HudPiece::Minimap, std::round(88 * k) + 4, std::round(75 * k) + 4 + std::round(8 * std::sqrt(k)));
    return z;
}

HudPlacement PlaceHud(const HudProfile& profile, const HudSizes& sizes) {
    HudPlacement out;
    for (int s = 0; s < kHudSpotCount; ++s) {
        const HudSpot spot = HudSpot(s);
        std::vector<int> pieces;
        for (int p = 0; p < kHudPieceCount; ++p)
            if (profile.Spot[p] == spot) pieces.push_back(p);
        if (pieces.empty()) continue;
        std::stable_sort(pieces.begin(), pieces.end(),
                         [&](int a, int b) { return profile.Order[a] < profile.Order[b]; });
        // Down (true) or across, and the extent of the whole stack.
        const bool down = spot == HudSpot::MiddleLeft || spot == HudSpot::MiddleRight ||
                          (IsCorner(spot) && profile.StackDown[s]);
        float total = 0, across = 0;
        for (int p : pieces) {
            total += (down ? sizes.H[p] : sizes.W[p]);
            across = std::max(across, down ? sizes.W[p] : sizes.H[p]);
        }
        total += kHudGap * float(pieces.size() - 1);
        // Where the stack starts along its direction, and how each piece
        // lines up across it.
        float along = 0;
        if (down) {
            along = spot == HudSpot::MiddleLeft || spot == HudSpot::MiddleRight ? (kHudScreenH - total) / 2
                    : IsBottom(spot)                                          ? kHudScreenH - kHudMargin - total
                                                                              : kHudMargin;
        } else {
            along = spot == HudSpot::TopCenter || spot == HudSpot::BottomCenter ? (kHudScreenW - total) / 2
                    : IsRight(spot)                                            ? kHudScreenW - kHudMargin - total
                                                                               : kHudMargin;
        }
        // Pieces nearest the corner first: from a right or bottom edge the
        // order runs back from it.
        const bool reverse = down ? IsBottom(spot) : IsRight(spot);
        if (reverse) std::reverse(pieces.begin(), pieces.end());
        for (int p : pieces) {
            HudBox& b = out.Box[p];
            b.W = sizes.W[p];
            b.H = sizes.H[p];
            if (down) {
                b.Y = along;
                b.X = IsRight(spot) ? kHudScreenW - kHudMargin - b.W : kHudMargin;
                along += b.H + kHudGap;
            } else {
                b.X = along;
                b.Y = IsBottom(spot) ? kHudScreenH - kHudMargin - b.H : kHudMargin;
                along += b.W + kHudGap;
            }
        }
        (void)across;
    }
    // Every piece on the screen, and no two meeting.
    for (int p = 0; p < kHudPieceCount && out.Fits; ++p) {
        const HudBox& b = out.Box[p];
        if (b.X < 0 || b.Y < 0 || b.X + b.W > kHudScreenW || b.Y + b.H > kHudScreenH) {
            out.Fits = false;
            out.Problem = std::string(HudPieceName(HudPiece(p))) + " would leave the screen";
        }
        for (int q = p + 1; q < kHudPieceCount && out.Fits; ++q)
            if (b.Overlaps(out.Box[q], kHudGap / 2)) {
                out.Fits = false;
                out.Problem = std::string(HudPieceName(HudPiece(p))) + " and " + HudPieceName(HudPiece(q)) +
                              " would overlap";
            }
    }
    return out;
}

float MaxMinimapScale(const HudProfile& profile) {
    float best = 0.6f;
    for (int i = 0; i <= 20; ++i) {
        const float k = 0.6f + 0.05f * float(i);
        if (PlaceHud(profile, DefaultHudSizes(k)).Fits) best = k;
    }
    return best;
}

std::array<bool, kHudSpotCount> HudSpotsThatFit(const HudProfile& profile, HudPiece piece, const HudSizes& sizes) {
    std::array<bool, kHudSpotCount> fits{};
    for (int s = 0; s < kHudSpotCount; ++s) {
        HudProfile p = profile;
        if (p.At(piece) != HudSpot(s)) {
            p.At(piece) = HudSpot(s);
            p.Order[size_t(piece)] = 255;  // joins the end of that spot's stack
        }
        fits[s] = PlaceHud(p, sizes).Fits;
    }
    return fits;
}

HudBox HudKeepOutBox(HudKeepOut what) {
    switch (what) {
        case HudKeepOut::MessageWindow: return {40, 150, 320, 90};
    }
    return {};
}

}  // namespace albw
