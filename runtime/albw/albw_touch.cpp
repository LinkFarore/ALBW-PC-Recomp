// See albw_touch.h.
#include "albw_touch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace albw {

namespace {
constexpr int kTapPressFrames = 4, kTapReleaseFrames = 3;
constexpr int kPointerHideFrames = 60 * 4;  // the pointer goes away after 4 s untouched
constexpr float kPointerSpeed = 5.0f;       // touch pixels per frame at full tilt
constexpr int kSettleFrames = 100;  // the destination map takes touches ~90 frames after the bell (Lorule)
}  // namespace

TouchSpot VaneSpot(float x, float z) {
    return {int(std::lround(179.3f + 0.6707f * x)), int(std::lround(102.9f + 0.6706f * z))};
}

std::optional<TouchSpot> IreneTravel::Update(const UiState& ui, bool canTap, std::string* failure) {
    ++mFrames;
    switch (mStage) {
    case Stage::Idle: return std::nullopt;
    case Stage::Ring:
        // The field, with the bell (mode 13) and no message up.
        if (mFrames > 2 && canTap && ui.Context == UiContext::Field && ui.Mode == 13 && !ui.MessageOpen) {
            mStage = Stage::WaitMap;
            mFrames = 0;
            std::fprintf(stderr, "[travel] ringing Irene's bell\n");
            return kBell;
        }
        if (mFrames > 120) {
            mStage = Stage::Idle;
            if (failure) *failure = "Irene's bell couldn't be rung here.";
        }
        return std::nullopt;
    case Stage::WaitMap:
        // The destination map is a touch-screen menu (mode 1).
        if (ui.Context == UiContext::Menu && ui.Mode == 1) {
            mStage = Stage::Settle;
            mFrames = 0;
            std::fprintf(stderr, "[travel] the destination map is up\n");
        } else if (mFrames > 180) {
            mStage = Stage::Idle;
            if (failure) *failure = "Irene didn't answer the bell here.";
        }
        return std::nullopt;
    case Stage::Settle:
        // Its vanes fly in first.
        if (ui.Context != UiContext::Menu) {
            mStage = Stage::Idle;  // closed (B): the player's choice
            std::fprintf(stderr, "[travel] the destination map closed (%s %d)\n", UiContextName(ui.Context), ui.Mode);
        } else if (mFrames >= kSettleFrames && canTap) {
            mStage = Stage::Chosen;
            mFrames = 0;
            std::fprintf(stderr, "[travel] touching the vane at %d, %d\n", mVane.X, mVane.Y);
            return mVane;
        }
        return std::nullopt;
    case Stage::Chosen:
        if (ui.MessageOpen) {
            // Irene has come (she talks before she flies): the player's again.
            mStage = Stage::Idle;
            std::fprintf(stderr, "[travel] Irene came\n");
        } else if (ui.Context != UiContext::Menu) {
            mStage = Stage::Idle;
            std::fprintf(stderr, "[travel] the destination map closed (%s %d)\n", UiContextName(ui.Context), ui.Mode);
        } else if ((mFrames >= 45 && !mOkTries) || (mFrames >= 105 && mOkTries == 1)) {
            // The OK button slides in after the choice; if the map is still
            // up a second later (the touch came too soon), once more.
            if (!canTap) return std::nullopt;
            std::fprintf(stderr, "[travel] OK%s\n", mOkTries ? " (again)" : "");
            ++mOkTries;
            return kTravelOk;
        } else if (mFrames > 165) {
            mStage = Stage::Idle;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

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
