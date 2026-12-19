// See albw_touch.h.
#include "albw_touch.h"

#include <algorithm>
#include <cmath>

namespace albw {

namespace {
constexpr int kTapPressFrames = 4, kTapReleaseFrames = 3;
constexpr int kPointerHideFrames = 60 * 4;  // the pointer goes away after 4 s untouched
constexpr float kPointerSpeed = 5.0f;       // touch pixels per frame at full tilt
}  // namespace

void TouchInput::StartTap(TouchSpot spot) {
    mTap = spot;
    mTapFrames = kTapPressFrames + kTapReleaseFrames;
}

std::optional<std::pair<int, int>> TouchInput::Update(const ActionSet& held, float rx, float ry,
                                                      std::optional<std::pair<int, int>> mouse, uint16_t lowerMode, bool gameUi,
                                                      LayoutState& layout, bool wholeScreenShown) {
    const ActionSet pressed = held & ~mPrevious;
    mPrevious = held;
    const bool field = lowerMode == 12 || lowerMode == 13;

    // Shortcuts: tap the touch screen's own controls (spots in albw_touch.h).
    // In the Items or Gear menu the tab spots fall on its Close bar, so the
    // same button closes the menu again.
    // Only while the game's touch-screen UI is up: on the title and file
    // select the same spots are other buttons (the Gear tab's is "Erase").
    if (mTapFrames == 0 && gameUi) {
        if (pressed[int(Action::Items)]) StartTap(kItemsTab);
        else if (pressed[int(Action::Gear)]) StartTap(kGearTab);
        else if (pressed[int(Action::Bell)] && lowerMode == 13) StartTap(kBell);
        else if (pressed[int(Action::MapZoom)] && field) StartTap(kMapZoom);
    }

    // The pointer.
    // A resting thumb or a worn stick mustn't bring the touch screen up: a
    // real push (past 0.35, for a few frames) does.  Once moving, the
    // pointer keeps going down to the dead zone (0.2), so slowing down to
    // aim or turning back doesn't stop it.
    constexpr float kDeadZone = 0.2f, kStart = 0.35f;
    const float tilt = std::min(1.0f, std::hypot(rx, ry));
    if (mStickMoving) {
        mStickMoving = tilt > kDeadZone;
        mTiltFrames = 0;
    } else {
        mTiltFrames = tilt > kStart ? mTiltFrames + 1 : 0;
        mStickMoving = mTiltFrames >= 4;
    }
    const bool moving = mStickMoving;
    const bool tapHeld = held[int(Action::Tap)];
    if (moving) {
        // From nothing at the dead zone (fine aiming) to full speed at the edge.
        const float k = kPointerSpeed * (tilt - kDeadZone) / (1 - kDeadZone);
        mX = std::clamp(mX + rx * k, 0.0f, 319.0f);
        mY = std::clamp(mY + ry * k, 0.0f, 239.0f);
    }
    if (moving || tapHeld) {
        mIdleFrames = 0;
        // The single-screen field layout shows only HUD pieces of the touch
        // screen: bring the whole touch screen up while the pointer is used.
        if (layout.Kind == LayoutKind::Single && !layout.TouchOverlay()) {
            layout.UserToggle = !layout.UserToggle;
            mShownForPointer = true;
        }
    } else if (layout.PointerShown && ++mIdleFrames >= kPointerHideFrames) {
        layout.PointerShown = false;
        if (mShownForPointer && layout.UserToggle && layout.Context == UiContext::Field) layout.UserToggle = false;
        mShownForPointer = false;
    }
    // The game took over the layout (a menu opened or closed): it's no longer ours.
    if (mShownForPointer && !layout.UserToggle) mShownForPointer = false;

    const bool wasShown = layout.PointerShown;
    if (moving || tapHeld) layout.PointerShown = true;
    layout.PointerX = mX;
    layout.PointerY = mY;

    std::optional<std::pair<int, int>> touch;
    if (mTapFrames > 0) {
        if (mTapFrames > kTapReleaseFrames) touch = std::pair{mTap.X, mTap.Y};
        --mTapFrames;
    } else if (tapHeld && wasShown && wholeScreenShown) {
        // The first press only shows the pointer; touching starts once it's visible.
        touch = std::pair{int(std::lround(mX)), int(std::lround(mY))};
    } else if (mouse) {
        touch = mouse;
    }
    layout.PointerPressed = layout.PointerShown && tapHeld && touch.has_value();
    return touch;
}

}  // namespace albw
