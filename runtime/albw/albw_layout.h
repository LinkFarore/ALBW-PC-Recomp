// Where the two 3DS screens go in the window.
//
// Single is the single-screen presentation (see the project's design doc):
// the top screen is the picture, the bottom screen's status pieces (items,
// rupees, map) are drawn as HUD crops over it, and the whole bottom screen
// comes up as an overlay when it's needed (menus, the map, file select).
// The other kinds are the classic two-screen arrangements.
#pragma once

#include "albw_context.h"
#include "albw_gpu.h"

#include <optional>
#include <utility>

namespace albw {

enum class LayoutKind { Single, Stacked, SideBySide, TopOnly };

// How much of each field HUD piece shows (0..1).  The touch screen doesn't
// always show them all (no items yet, cutscenes), and they make way for the
// game's message windows.
struct HudVisibility {
    float Rupees = 1, X = 1, Y = 1, B = 1, Map = 1;
    float Bell = 1;         // Irene's bell on the bottom bar (once the player has it)
    float DungeonMap = 0;   // 1: the map is a dungeon's (blue stone, floor list), not the field's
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
    // The pause menu (albw_pause.h): its page (-1 closed), and whether the
    // game shows that page's screen yet.
    int PausePage = -1;
    bool PauseReady = false;
    bool TouchOverlay() const { return (Context != UiContext::Field) != UserToggle; }
};

albw_gpu::ScreenLayout ComputeLayout(const LayoutState& state, int width, int height);

// A window point to bottom-screen (touch) coordinates, if it lands on
// something drawn from the bottom screen.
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
