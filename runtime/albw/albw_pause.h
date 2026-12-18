// The pause menu: Start opens a full-screen menu in the style of the older
// Zeldas (The Minish Cap's especially): pages side by side, L and R to move
// between them.
//
//   Items       the game's own Items screen (equip to X / Y, descriptions)
//   Collection  the game's own Gear screen (pendants, paintings, Maiamai,
//               Heart Pieces, materials)
//   Map         the touch screen's map: the world, or the dungeon's floors
//   Save        save-state slots, the game's own pause screen (Continue /
//               Quit to the title), back to the game
//
// The game's screens stay the game's: the port opens and closes them by
// tapping the touch screen's tabs behind the scenes and draws them large,
// with the page tabs (Dear ImGui) over the dimmed picture.  On the Map and
// Save pages the game is held (nothing moves), except for a moment while
// the map is touched (zoom, floors, pins), which needs the game to answer.
// Single-screen layout only; the two-screen layouts keep Start as the game's.
#pragma once

#include "albw_context.h"
#include "albw_input.h"
#include "albw_layout.h"
#include "albw_touch.h"

#include <functional>
#include <string>

struct ImFont;

namespace albw {

enum class PausePage : int { Items = 0, Collection = 1, Map = 2, Save = 3 };
constexpr int kPausePageCount = 4;

class PauseMenu {
public:
    struct Hooks {
        std::function<std::string(int slot)> SaveState, LoadState;  // "" or an error
        std::function<bool(int slot)> HasState;
        std::function<void(const std::string&)> Notify;
    };
    void SetHooks(Hooks hooks) { mHooks = std::move(hooks); }

    bool IsOpen() const { return mOpen; }
    PausePage Page() const { return mPage; }

    // One frame, before the game's input is made.  `pressed` / `held`: the
    // actions; `touching`: the mouse or pointer touches the touch screen this
    // frame.  Starts taps through `touch`, and clears from `held` what the
    // game mustn't see (Start, L, R, B while open...).  Returns true when the
    // game should be held this frame.
    bool Update(const ActionSet& pressed, ActionSet& held, const UiState& ui, bool singleLayout, bool touching,
                TouchInput& touch);

    // The game's buttons to add this frame (the Save page's "pause screen"
    // presses the game's Start).
    bool InjectStart() const { return mInjectStart > 0; }

    // For the layout: which page to draw, and whether the game shows that
    // page's screen yet (else the content waits behind the dimmed picture).
    void Apply(LayoutState& layout) const;

    // The tabs, the hints and the Save page, over the picture (ImGui, inside
    // the frontend's frame).  Clicks on tabs and Save rows are handled here.
    void Draw(ImFont* font, float windowW, float windowH);

private:
    enum class Screen { Field, Items, Gear, Other };
    static Screen ScreenOf(const UiState& ui);
    Screen Wanted() const;
    void Close();

    Hooks mHooks;
    bool mOpen = false, mClosing = false;
    PausePage mPage = PausePage::Items;
    Screen mScreen = Screen::Other;
    int mWait = 0;          // frames to let the game answer a tap
    int mTouchFrames = 0;   // the map was touched lately: let the game run
    int mInjectStart = 0;
    bool mStartAfterClose = false;  // the Save page's "pause screen": the game's Start once closed
    int mSaveRow = 0;
    int mPendingPage = -1;  // a tab clicked in Draw
    int mPendingRow = -1;   // a Save row clicked in Draw
    bool mMouseWasDown = false;
};

}  // namespace albw
