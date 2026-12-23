// The game's own top-screen HUD pieces (the hearts with the small keys, the
// energy gauge and the A prompt), moved to where the player's HUD profile
// puts them (albw_hud_profile.h), live.
//
// They're panes of the layout Gm_MainGameSceneT.  The game reads it from the
// RomFS once, where the start-time patch (albw_romfs_patch.cpp) puts them for
// the profile the game started with; after that, a profile chosen in the
// menu moves them by writing their positions in the game's memory, every
// frame, and wherever the game builds the layout anew.  The layout is found
// through the scene's pointers each frame (layout of a pane: albw_hud_panes.h).
//
// The game hides this HUD (cutscenes, menus) with an animation that slid
// N_InOut_00 off the bottom of the screen; with the pieces anywhere, that
// slide is patched down to a pixel and turned into a fade here (the pane's
// alpha, passed to its children).
#pragma once

#include "albw_hud_profile.h"

#include <cstdint>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

// Positions in the layout (origin at the screen's centre, y up) for each
// game pane, from the profile's boxes.  Used by the start-time patch too.
struct TopHudPositions {
    float HeartX[20], HeartY[20];
    float EffectX[3], EffectY[3];
    float KeyX[5], KeyY[5];
    float GaugeX, GaugeY, GaugeLX, GaugeLY, ArrowX, ArrowY;
    float AX, AY;
};
TopHudPositions TopHudPlaces(const HudProfile& profile, const HudPlacement& place);

// How far the game's hide animation (InOut) moves N_InOut_00 once patched
// (it was 100 pixels): the fade reads its progress from it.
constexpr float kInOutSlide = 1.0f;

// How much each of the game's pieces shows (0..1): stepping aside for the
// message window, or a profile showing it only for a moment.
struct TopHudOpacity {
    float Hearts = 1, Energy = 1, A = 1;
};

class TopHud {
public:
    // Moves the panes (when the layout is found), fades them as the game
    // hides its HUD, and gives each piece its opacity.  `scene`: the game's
    // scene object (UiState::Scene; 0 when there's none).  Returns whether
    // the layout was found.
    bool Apply(Oot3dNativeGame::NativeA32Memory& memory, uint32_t scene, const TopHudPositions& at,
               const TopHudOpacity& opacity);
    // How much the game is hiding its HUD (0 shown, 1 hidden), as last read.
    float Hidden() const { return mHidden; }
    // The energy gauge's fill as the game draws it (any measure: it's for
    // telling when it changes).
    float Energy() const { return mEnergy; }

private:
    uint32_t mRoot = 0, mInOut = 0, mPosition = 0;
    enum { kHearts = 0, kEffects = 20, kKeys = 23, kGauge = 28, kGaugeL, kArrow, kA, kCount };
    uint32_t mPanes[kCount] = {};
    uint32_t mFill[2] = {};  // the gauges' fill pictures
    float mHidden = 0, mEnergy = 0;
};

}  // namespace albw
