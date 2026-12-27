// The pause menu: Start opens a full-screen menu in the style of the older
// Zeldas (The Minish Cap's especially), pages side by side, L and R to move
// between them.  Drawn by the port from the game's own art (albw_ui_atlas.h),
// map pictures and text (albw_messages.h), and filled from what the player
// has (albw_game_state.h); nothing is copied from the touch screen and
// nothing is tapped behind the scenes.  The game is held while it's open.
//
//   Items       every item, the cursor, its name and the game's description;
//               X / Y (or A, for Y) put the item on that button
//   Gear        the Gear screen's things: equipment, pendants, accessories,
//               and the counted treasures (Pieces of Heart, Maiamai, materials)
//   Map         Hyrule's and Lorule's maps (the game's pictures), Link on
//               them; zoom and pan; the weather vanes found, and Irene's
//               travel to one (through the game's own bell and map)
//   Saves       three quick-save slots (A saves, X loads, asking first),
//               the port's settings, and the game's own pause (Quit)
//
// Design and look: docs/single-screen-design.md ("The pause menu").
// On by default (Settings::PortPauseMenu, Esc > Game; off, Start opens the
// game's own pause).  Single-screen layout only.
#pragma once

#include "albw_sound.h"
#include "albw_context.h"
#include "albw_dungeon_map.h"
#include "albw_game_state.h"
#include "albw_input.h"
#include "albw_ui_draw.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

class GameText;

enum class PausePage : int { Items = 0, Collection = 1, Map = 2, Save = 3 };
constexpr int kPausePageCount = 4;

// The mouse, for the menu: where it is (window pixels) and what it did.
struct PausePointer {
    bool Present = false;  // over the window
    float X = 0, Y = 0;
    bool Moved = false;    // since the last frame (hovering moves the cursor)
    bool Clicked = false;  // the left button went down
    float Wheel = 0;       // notches, up positive
};

class PauseMenu {
public:
    // What's in a quick-save slot (shown on its card).
    struct SlotInfo {
        bool Exists = false;
        std::string When;    // "Today 21:05", "18 Dec 2026 21:05"
        std::string Place;   // "Hyrule", "Eastern Palace"... (may be empty)
        int Hearts = -1, MaxHearts = -1, Rupees = -1;  // quarter hearts; -1 not known
    };
    struct Hooks {
        std::function<std::string(int slot)> SaveState, LoadState;  // "" or an error
        std::function<SlotInfo(int slot)> Slot;
        std::function<void(const std::string&)> Notify;
        // How the player's button for an action looks (their binding, their device).
        std::function<ButtonGlyph(Action)> Glyph;
        std::function<void()> OpenSettings;
        std::function<void(MenuSound)> Sound;  // the game's menu sounds (albw_sound.h)
    };
    void SetHooks(Hooks hooks) { mHooks = std::move(hooks); }
    void SetText(const GameText* text) { mText = text; }
    // The dungeons' floor maps for the Map page (their pictures in the atlas).
    void SetDungeonMaps(const DungeonMaps* maps) { mDungeonMaps = maps; }

    bool IsOpen() const { return mOpen; }
    PausePage Page() const { return mPage; }

    // One frame, before the game's input is made.  `pressed` / `held`: the
    // actions; what the menu uses is cleared from `held` (the game doesn't
    // see it).  `enabled`: Start may open it now (the field, single layout).
    // `stickX`, `stickY`: the controller's left stick (-1..1, y down).
    // `player` is refreshed after the menu changes it.  `now`: seconds.
    // Returns true while the game should be held.
    bool Update(const ActionSet& pressed, ActionSet& held, float stickX, float stickY, const UiState& ui, bool enabled,
                PlayerState& player, Oot3dNativeGame::NativeA32Memory& memory, double now,
                const PausePointer& pointer = {});
    // It closed during the last Update: the buttons held then mustn't reach
    // the game until they're let go.
    bool ClosedThisFrame() const { return mClosedThisFrame; }
    // `quiet`: without the closing sound (leaving for the game's own pause or a load).
    void Close(bool quiet = false);
    void Back();  // Esc: a question's No, else Close

    // The game's Start for this frame (the Saves page's "Quit to title"
    // opens the game's own pause).
    bool InjectStart() const { return mInjectStart > 0; }

    // Whether Irene's bell can be rung where Link is (the HUD shows it and
    // not crossed out), from the frames before the menu opened.
    void SetBellUsable(bool usable) { mBellUsable = usable; }
    // The vane the player chose to fly to on the Map page (the menu has
    // closed); once.  The caller rings the bell (IreneTravel, albw_touch.h).
    const WeatherVane* TakeTravel() {
        const WeatherVane* v = mTravel;
        mTravel = nullptr;
        return v;
    }

    // Over the whole window.
    void Draw(UiPainter& paint, float width, float height, const PlayerState& player) const;

    // The Items page's order: the game's items, then the bottles.
    static constexpr int kColumns = 5, kRows = 4;
    static const std::array<Item, kColumns * kRows>& ItemOrder();

    // Design units (a 1920x1080 screen) for hit tests and drawing.
    struct Box {
        float X = 0, Y = 0, W = 0, H = 0;
        bool Contains(float px, float py) const { return px >= X && py >= Y && px < X + W && py < Y + H; }
    };

private:
    void Play(MenuSound sound) const;
    void Equip(Item item, bool onX, PlayerState& player, Oot3dNativeGame::NativeA32Memory& memory);
    void SetPage(PausePage page, const PlayerState& player);
    void MoveCursorTo(int index, const PlayerState& player);  // on the current page (the bracket glides)
    Box CursorBox(int index) const;
    int CursorCount() const;
    int Neighbour(int from, int dir) const;  // the element that way (wrapping)
    void RefreshSlots();
    void Activate(int index, PlayerState& player);  // A on an element
    void ConfirmYes();
    void CenterMapOnLink(const PlayerState& player);
    // The weather vanes (indexes into mDungeonMaps->Vanes()) found in a world.
    std::vector<int> FoundVanes(int world) const;
    // Starts choosing a vane to fly to (`index`, or the nearest to Link),
    // or says why Irene can't come.
    void ChooseVane(int index, const PlayerState& player);

    void DrawItems(UiPainter& p, const PlayerState& player) const;
    void DrawCollection(UiPainter& p, const PlayerState& player) const;
    void DrawMap(UiPainter& p, const PlayerState& player) const;
    void DrawDungeon(UiPainter& p, const PlayerState& player) const;
    // The dungeon Link is in, if its map can be shown; and its floors.
    const DungeonMapArt* Dungeon() const;
    // The dungeon's floors the floor list shows (indexes into its Floors,
    // top first): the game's own rule (DungeonState::FloorListed).
    std::vector<int> ListedFloors() const;
    void ShowFloor(int index);
    void DrawSaves(UiPainter& p) const;
    struct Card {
        const char* Icon = nullptr;  // null: "?" (not had)
        std::u16string Name, Body;
        std::string Footer;          // "On X", a count...
    };
    void DrawCard(UiPainter& p, const Box& box, const Card& card) const;
    void DrawPrompts(UiPainter& p, const PlayerState& player) const;
    void DrawConfirm(UiPainter& p) const;
    ButtonGlyph GlyphFor(Action a) const;

    Hooks mHooks;
    const GameText* mText = nullptr;
    bool mOpen = false, mClosedThisFrame = false;
    PausePage mPage = PausePage::Items;
    int mPageFrom = 0;         // the page before (the slide's direction)
    double mNow = 0, mPrevNow = 0, mOpenTime = 0, mPageTime = -10;
    std::array<int, kPausePageCount> mCursor{};  // each page's
    Box mCursorFrom;           // the bracket glides from here...
    double mCursorTime = -10;  // ...since then
    // Directions: the one held, and when it repeats.
    int mHeldDir = -1;
    double mRepeatAt = 0;
    int mStickDir = -1;        // the stick's, with hysteresis
    // The Saves page.
    std::array<SlotInfo, 3> mSlots;
    std::string mMessage;
    double mMessageTime = -10;
    struct Confirm {
        enum class What { None, Overwrite, Load } Kind = What::None;
        int Slot = 0;
        bool Yes = false;  // the focused choice (No first)
        double Time = 0;
    } mConfirm;
    // The Map page: which world (0 Hyrule, 1 Lorule), the zoom (and the one
    // it eases to), the middle of the view in the map's pixels (0..512).
    // 2: the dungeon Link is in, one floor at a time (mFloor: an index into
    // its floors, top first; the one before for the fade).
    int mMapWorld = 0;
    const DungeonMaps* mDungeonMaps = nullptr;
    // The weather vanes: which are found (read when the menu opens), the one
    // being chosen on the map (mChoosing), and the one chosen.
    std::vector<bool> mVaneFound;
    bool mChoosing = false;
    int mVane = -1;
    double mVaneTime = -10;
    const WeatherVane* mTravel = nullptr;
    bool mBellUsable = false;
    DungeonState mDungeon;  // read when the menu opens (the game is held)
    int mFloor = 0, mFloorFrom = 0;
    double mFloorTime = -10;
    float mMapZoom = 1, mMapZoomTarget = 1;
    float mMapX = 256, mMapY = 256;
    // The game's own pause (from "Quit to title"): its buttons are the game's.
    int mInjectStart = 0;
    bool mGamePause = false, mGamePauseSeen = false;
    double mGamePauseTime = 0;
    // Feedback for an equip: which button's socket flashes, since when.
    bool mFlashX = false;
    double mFlashTime = -10;
    // The frame's drawing, kept (the layout is built more than once a frame).
    mutable std::vector<albw_gpu::ScreenQuad> mDrawn;
    mutable uint64_t mDrawnFrame = ~uint64_t(0);
    mutable float mDrawnW = 0, mDrawnH = 0;
    uint64_t mFrame = 0;
    // Where things were drawn last (design units), for the mouse.
    struct Hit {
        Box Area;
        int Kind = 0;   // 1 a tab, 2 a cursor element, 3 a prompt, 4 a confirm choice, 5 a dungeon floor, 6 a vane
        int Value = 0;  // the page, element, action, choice, floor or vane
    };
    mutable std::vector<Hit> mHits;
    // Design units to window pixels, set for each Draw.
    struct View {
        float U = 1, Ox = 0, Oy = 0;
        float X(float x) const { return Ox + x * U; }
        float Y(float y) const { return Oy + y * U; }
        float S(float s) const { return s * U; }
    };
    mutable View mView;
    mutable float mViewW = 1920, mViewH = 1080;
};

}  // namespace albw
