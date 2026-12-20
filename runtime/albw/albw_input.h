// Input bindings: every 3DS button and every PC-only action can be bound to
// keys and controller buttons (the menu's Controls tab).
#pragma once

#include <SDL.h>

#include <array>
#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

namespace albw {

enum class Action : int {
    // 3DS buttons
    A, B, X, Y, L, R, ZL, ZR, Start, Select, DUp, DDown, DLeft, DRight,
    // Circle Pad on keys (controllers use the left stick)
    PadUp, PadDown, PadLeft, PadRight,
    // The port
    Menu,         // the settings menu
    TouchScreen,  // show the whole touch screen (single-screen layout)
    Tap,          // touch where the pointer is (the right stick moves it)
    Items,        // touch shortcuts: the touch screen's Items and Gear tabs,
    Gear,         // and the map's bell (Irene)
    Bell,
    MapZoom,      // the map's zoom button
    NextLayout, Enhance, Fullscreen, QuickSave, QuickLoad,
    Walk,         // hold: the Circle Pad at the walking speed (keyboards have no half-tilt)
    Count
};
constexpr int kActionCount = static_cast<int>(Action::Count);

struct Binding {
    std::vector<int> Keys;          // SDL_Scancode
    std::vector<std::string> Pad;   // SDL controller names: "a", "leftshoulder", "righttrigger", ...
};
using InputBindings = std::array<Binding, kActionCount>;
using ActionSet = std::bitset<kActionCount>;

const char* ActionId(Action a);     // for the settings file: "a", "touch_screen", ...
const char* ActionLabel(Action a);  // for the menu: "A", "Show touch screen", ...
const char* ActionHelp(Action a);   // one line for the menu
bool IsGameButton(Action a);        // a 3DS input (as opposed to a port action)
InputBindings DefaultBindings();

// Which actions are held now.  `chord` adds the controller's Back+Start
// combination as Menu (and keeps it from reaching the game).
ActionSet HeldActions(const InputBindings& bindings, const Uint8* keys, SDL_GameController* pad);
// How far a trigger is pressed before it counts as held (percent, 10-90).
void SetTriggerPoint(int percent);

// Names for the menu ("K", "Left Shoulder" ...).
std::string KeyName(int scancode);
std::string PadName(const std::string& pad);
std::string BindingText(const Binding& b);

// The control that was just pressed (for rebinding): a key or a controller
// button/trigger, from an SDL event.
bool CapturedKey(const SDL_Event& ev, int* scancode);
bool CapturedPad(const SDL_Event& ev, std::string* pad);

}  // namespace albw
