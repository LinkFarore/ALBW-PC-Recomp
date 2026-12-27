// Touch without a touch screen.
//
// Everything A Link Between Worlds only does by touch (the Items and Gear
// tabs, the map's pins and zoom, the Maiamai map, Irene's bell) can be done
// three ways:
//   - the mouse, on anything drawn from the touch screen;
//   - the controller's touch pointer: the right stick moves it over the
//     touch screen (bringing the touch screen up if it's reduced to the
//     HUD), the Touch button (RT) touches, held to drag (pins);
//   - shortcuts: one button taps the touch screen's Items tab, Gear tab or
//     the bell for you.
#pragma once

#include "albw_input.h"
#include "albw_layout.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace albw {

// Where the touch-only controls are on the field touch screen, in
// touch-screen pixels (measured on the USA version).  Mode 13 has the bell
// at the bottom left and the tabs beside it; mode 12 (before Irene's bell)
// has only the two tabs, wider.  These spots are on the tabs in both, and in
// the Items and Gear menus they're on the "Close" bar, so a second press
// closes the menu.
struct TouchSpot {
    int X, Y;
};
constexpr TouchSpot kItemsTab{253, 226};
constexpr TouchSpot kGearTab{123, 226};
constexpr TouchSpot kBell{16, 226};      // mode 13 only
constexpr TouchSpot kMapZoom{25, 18};    // + / -
// Also by touch only, reached with the pointer or the mouse: the Maiamai map
// (25, 76), pins (22, 137: drag one onto the map; touch a pin to change or
// remove it), the Hyrule/Lorule map button (247, 178), scrolling the zoomed
// map (its edge arrows, or drag).

// Where the bell's destination map draws a weather vane (the middle of its
// icon), touch-screen pixels, from its place in the world (x, z): 0.67
// pixels a world unit.  Measured on the game's own icons (USA, Lorule:
// Skull Woods, Lorule Castle and Misery Mire agree within a pixel).
TouchSpot VaneSpot(float x, float z);
// The destination map's OK button (once a vane is chosen).
constexpr TouchSpot kTravelOk{240, 226};

// Irene's travel, for the pause menu's Map page: rings the bell, then on the
// game's own destination map touches the chosen vane and OK, so the game
// flies Link there itself (as a player on the 3DS would; the port moves
// nothing).
class IreneTravel {
public:
    void Start(TouchSpot vane) {
        mVane = vane;
        mStage = Stage::Ring;
        mFrames = 0;
        mOkTries = 0;
    }
    bool Active() const { return mStage != Stage::Idle; }
    // Stops (a state loaded, the game reset): nothing more is touched.
    void Cancel() { mStage = Stage::Idle; }
    // One game frame, with what the game shows (albw_context.h).  Returns a
    // spot to tap now; while `canTap` is false (a tap is still being made)
    // a tap that's due waits.  If it gives up, `failure` says why.
    std::optional<TouchSpot> Update(const UiState& ui, bool canTap, std::string* failure);

private:
    enum class Stage { Idle, Ring, WaitMap, Settle, Chosen } mStage = Stage::Idle;
    TouchSpot mVane{};
    int mFrames = 0;
    int mOkTries = 0;
};

class TouchInput {
public:
    // One frame.  `held` are the actions held now; (rx, ry) the right stick
    // (-1..1, y down); `mouse` a touch from the mouse this frame, if any.
    // May change `layout` (showing the touch screen for the pointer) and
    // returns the touch the game gets this frame.
    std::optional<std::pair<int, int>> Update(const ActionSet& held, float rx, float ry,
                                              std::optional<std::pair<int, int>> mouse, uint16_t lowerMode,
                                              bool gameUi, LayoutState& layout, bool wholeScreenShown);
    // The pointer brought the touch screen up (and will put it away again).
    bool ShowingForPointer() const { return mShownForPointer; }
    // A scripted tap at `spot` (the pause menu opens the game's screens so).
    void Tap(TouchSpot spot) { StartTap(spot); }
    bool Tapping() const { return mTapFrames > 0; }
    TouchSpot TapSpot() const { return mTap; }
    void CancelTap() { mTapFrames = 0; }

private:
    void StartTap(TouchSpot spot);

    ActionSet mPrevious;
    // A scripted tap: pressed for a few frames, then released.
    int mTapFrames = 0;
    TouchSpot mTap{};
    // The pointer.
    float mX = 160, mY = 120;
    int mIdleFrames = 0;
    int mTiltFrames = 0;        // how long the right stick has been pushed past the start (0.35)
    bool mStickMoving = false;  // the right stick is moving the pointer
    bool mShownForPointer = false;
};

}  // namespace albw
