// Where the two 3DS screens go in the window.
//
// Single is the single-screen presentation (see the project's design doc):
// the top screen is the picture, the bottom screen's status pieces (items,
// rupees, map) are drawn as HUD crops over it, and the whole bottom screen
// comes up as an overlay when it's needed (menus, the map, file select).
// The other kinds are the classic two-screen arrangements.
#pragma once

#include "albw_context.h"
#include "albw_dungeon_map.h"
#include "albw_game_state.h"
#include "albw_gpu.h"
#include "albw_hud_profile.h"
#include "albw_ui_draw.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace albw {

class UiAtlas;
class PauseMenu;
struct UiArtList;

enum class LayoutKind { Single, Stacked, SideBySide, TopOnly };

// How much of each field HUD piece shows (0..1).  The touch screen doesn't
// always show them all (no items yet, cutscenes), and they make way for the
// game's message windows.
struct HudVisibility {
    float Rupees = 1, X = 1, Y = 1, B = 1, Map = 1;
    float Bell = 1;         // Irene's bell on the bottom bar (once the player has it)
    float DungeonMap = 0;   // 1: the map is a dungeon's (blue stone, floor list), not the field's
    bool BellBlocked = false;  // the game marks the bell "can't warp from here"
};

struct LayoutState {
    LayoutKind Kind = LayoutKind::Single;
    // Single: what the game shows decides whether the touch screen comes up
    // large over the dimmed picture (menus, title, file select) or is
    // reduced to HUD pieces (field).  The player can flip that (Tab).
    UiContext Context = UiContext::Field;
    bool UserToggle = false;
    HudVisibility Hud;
    bool Enhance = false;  // the optional contrast/colour look (F2)
    albw_gpu::PictureSettings Picture;  // brightness, colour filter, FXAA...
    albw_gpu::ScreenFilter Filter;      // scanlines, LCD grid, CRT, colours, glow
    // The minimap (field HUD): shown at all, its size and opacity.
    bool ShowMinimap = true;
    // Widescreen: the top screen's buffer holds a 16:9 view squeezed into
    // 400x240; it's drawn this much wider (16:9 / 5:3 = 1.0667; 1: off).
    float TopStretch = 1.0f;
    float MinimapScale = 1.0f, MinimapOpacity = 0.92f;
    // The controller's touch pointer, in touch-screen pixels, drawn when the
    // whole touch screen is shown; Pressed while it touches.
    bool PointerShown = false, PointerPressed = false;
    float PointerX = 160, PointerY = 120;
    // Where each HUD piece sits (the player's HUD profile placed, see
    // albw_hud_profile.h), in top-screen pixels.
    HudProfile HudProfile_ = HudPresets().front();
    HudPlacement HudPlace = PlaceHud(HudPresets().front(), DefaultHudSizes(1.0f));
    // The game's own art (albw_ui_atlas.h) and what the player has: with
    // both, the field HUD is drawn from them; without (no atlas: the
    // software renderer, or art missing), from pieces of the touch screen.
    const UiAtlas* Art = nullptr;  // null: no art (or not all of it)
    PlayerState Player;
    // In a dungeon: its floor maps and the rooms seen (the minimap is drawn
    // from them instead of the touch screen's).
    const DungeonMapArt* Dungeon = nullptr;
    DungeonState DungeonRooms;
    // The HUD's button letters: the controller's (Xbox) rather than the
    // 3DS's, after the player last used a controller.
    bool PadButtonLetters = false;
    // The pause menu while it's open (albw_pause.h): drawn over the dimmed
    // picture instead of the HUD.
    const PauseMenu* Pause = nullptr;
    // Screens without the field UI (no lower-screen UI object): the title's
    // prompt and the story's caption read from the game (albw_screen_texts.h)
    // are drawn over the picture; anything else on the touch screen (the
    // file select) comes up as a panel over the picture, unless it's blank.
    std::u16string TitleText, StoryText;
    float TitleOpacity = 0, StoryOpacity = 0;
    bool TitleScreen = false;   // the title is up (its prompt blinks within it)
    bool StoryScreen = false;   // the story over paintings is up (between its captions too)
    bool BottomBlank = false;   // the touch screen shows nothing (one colour)
    // The game's button icons in its text (0..5: A B X Y L R) as the
    // player's own buttons.
    std::function<ButtonGlyph(int)> Glyphs;
    bool TouchOverlay() const { return (Context != UiContext::Field) != UserToggle; }
};

albw_gpu::ScreenLayout ComputeLayout(const LayoutState& state, int width, int height);

// The touch screen shows one flat colour (nothing to bring up).
bool ScreenBlank(const albw_gpu::Screen& thumb);

// The game art the field HUD draws with (for UiAtlas::Build), and whether
// an atlas has all of it that the HUD can't do without.
// `lettering`: the window's height over 1080 (0.75..1.5), so the port's
// letters are drawn near the size they're shown at.
UiArtList HudArt(float lettering = 1.0f);
bool HudArtComplete(const UiAtlas& art);

// A window point to bottom-screen (touch) coordinates, if it lands on
// something drawn from the bottom screen or on a HUD piece standing for it.
std::optional<std::pair<int, int>> WindowToTouch(const albw_gpu::ScreenLayout& layout, float x, float y);
// Whether the whole touch screen is drawn (an overlay or a two-screen
// layout): then every part of it can be touched.
bool WholeTouchScreenShown(const albw_gpu::ScreenLayout& layout);

// Which HUD pieces the touch screen is showing, from a small copy of it
// (Gpu::ReadBottomThumbnail): 1 shown, 0 not.
HudVisibility MeasureHud(const albw_gpu::Screen& bottomThumbnail);
// The touch screen shows the item panel over the map (getting an item: "equip
// it on the Touch Screen"), which wants the touch screen up.
bool ItemPanelShown(const albw_gpu::Screen& bottomThumbnail);
// Moves `current` towards `target` by at most `step` per piece.
void FadeHud(HudVisibility& current, const HudVisibility& target, float step);

const char* LayoutName(LayoutKind kind);
LayoutKind NextLayout(LayoutKind kind);

}  // namespace albw
