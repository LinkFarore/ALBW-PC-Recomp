// Which field HUD pieces the game is showing, read from the game's own
// touch-screen layouts in its memory: the panes' visibility and alpha as the
// game's animations set them.  The port's HUD (drawn from the game's art, see
// albw_layout.cpp) shows and fades each piece with its touch-screen original,
// rather than judging the touch-screen picture by its colours.
//
// The game's layout library keeps each pane as an object in the linear heap
// (found 2026-12-18 in the USA release; the same in the other regions):
//   +0x00 vtable, +0x04/+0x08 links among its siblings, +0x0C parent,
//   +0x10 child count, +0x14/+0x18 the child list (its nodes are each
//   child's +0x04; the list is empty when +0x14 points at itself),
//   +0x1C translate, rotate, scale, size, +0x44 flags (shown when bit 0 is set and bit 4
//   clear; bit 1: its alpha passes to its children) and +0x45 alpha, +0x80 its name.
// A layout object holds its root pane at +0x84.  The lower-screen UI object
// (UiState::LowerUi) holds the field layout (Gm_MainSystemBaseB: rupees, B,
// Irene's bell) at +0x1C and, through +0x158, the item buttons' layout (X, Y
// and the item panel) at that object's +0x1C.  The scene's +0x84 and +0x88
// hold the touch screen's two dimmers (a black P_BG_00 at alpha 200), shown
// over it while the game is paused and the like.
#pragma once

#include <cstdint>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

struct HudPanes {
    bool Valid = false;  // the layouts were found; otherwise nothing below is known
    // How visible each piece is on the touch screen, 0 to 1.
    float Rupees = 0, B = 0, X = 0, Y = 0, Bell = 0;
    bool BellBlocked = false;  // the bell's "can't warp from here" mark is up
    bool ItemPanel = false;    // the item panel (the X/Y picker) is open
    bool Dimmed = false;       // the game has dimmed the touch screen
};

class HudPaneReader {
public:
    // `lowerUi` and `scene` as ProbeUi found them (0 when there are none).
    HudPanes Read(const Oot3dNativeGame::NativeA32Memory& memory, uint32_t scene, uint32_t lowerUi);

private:
    // Where the panes were last found; checked each frame by their names
    // and searched again when the game builds its layouts anew.
    enum Pane { kRupee, kBbtn, kWarp, kKinshi, kXbtn, kXring, kXitem, kYbtn, kYring, kYitem, kWindow, kCount };
    uint32_t mMainRoot = 0, mSelectRoot = 0;
    uint32_t mFailedMain = 0, mFailedSelect = 0;  // the layouts a search last failed in
    int mFailedFrames = 0;
    uint32_t mPanes[kCount] = {};
};

}  // namespace albw
