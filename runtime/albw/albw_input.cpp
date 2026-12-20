// See albw_input.h.
#include "albw_input.h"

#include <algorithm>

namespace albw {

namespace {

struct Info {
    const char* Id;
    const char* Label;
    const char* Help;
};

constexpr Info kInfo[kActionCount] = {
    {"a", "A", "Talk, check, lift, merge into walls"},
    {"b", "B", "Sword"},
    {"x", "X", "The item on X"},
    {"y", "Y", "The item on Y"},
    {"l", "L", "Look around"},
    {"r", "R", "Shield"},
    {"zl", "ZL", "Not used by the game"},
    {"zr", "ZR", "Not used by the game"},
    {"start", "Start", "Pause"},
    {"select", "Select", "Items menu"},
    {"dpad_up", "D-pad up", ""},
    {"dpad_down", "D-pad down", ""},
    {"dpad_left", "D-pad left", ""},
    {"dpad_right", "D-pad right", ""},
    {"move_up", "Move up", "Circle Pad (controllers use the left stick)"},
    {"move_down", "Move down", "Circle Pad"},
    {"move_left", "Move left", "Circle Pad"},
    {"move_right", "Move right", "Circle Pad"},
    {"menu", "Menu", "Open or close this menu"},
    {"touch_screen", "Show touch screen", "Bring up the whole touch screen next to the picture"},
    {"tap", "Touch", "Touch where the pointer is (the right stick moves it); hold to drag"},
    {"items", "Items", "Open the Items menu"},
    {"gear", "Gear", "Open the Gear menu"},
    {"bell", "Bell", "Ring Irene's bell to fly to a weather vane"},
    {"map_zoom", "Zoom the map", "The map's + / - button"},
    {"next_layout", "Next layout", "Single screen, stacked, side by side, top screen only"},
    {"enhance", "Enhanced look", "More contrast and colour"},
    {"fullscreen", "Fullscreen", ""},
    {"quick_save", "Quick save state", "Save state slot 1"},
    {"quick_load", "Quick load state", "Load state slot 1"},
    {"walk", "Walk", "Hold to walk instead of run (the speed is set below)"},
};

Binding K(std::initializer_list<int> keys, std::initializer_list<const char*> pad = {}) {
    Binding b;
    b.Keys.assign(keys.begin(), keys.end());
    for (const char* p : pad) b.Pad.emplace_back(p);
    return b;
}

int gTriggerPoint = 16000;

bool PadHeld(SDL_GameController* pad, const std::string& name) {
    if (!pad) return false;
    const auto axis = SDL_GameControllerGetAxisFromString(name.c_str());
    if (axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
        return SDL_GameControllerGetAxis(pad, axis) > gTriggerPoint;
    const auto button = SDL_GameControllerGetButtonFromString(name.c_str());
    return button != SDL_CONTROLLER_BUTTON_INVALID && SDL_GameControllerGetButton(pad, button);
}

}  // namespace

void SetTriggerPoint(int percent) { gTriggerPoint = 32767 * std::clamp(percent, 10, 90) / 100; }

const char* ActionId(Action a) { return kInfo[int(a)].Id; }
const char* ActionLabel(Action a) { return kInfo[int(a)].Label; }
const char* ActionHelp(Action a) { return kInfo[int(a)].Help; }
bool IsGameButton(Action a) { return int(a) <= int(Action::PadRight); }

InputBindings DefaultBindings() {
    InputBindings b{};
    auto set = [&](Action a, Binding binding) { b[int(a)] = std::move(binding); };
    // Xbox labels: A confirms and B goes back as on PC; the 3DS's X and Y keep
    // their places (north and west).
    set(Action::A, K({SDL_SCANCODE_K}, {"a"}));
    set(Action::B, K({SDL_SCANCODE_J}, {"b"}));
    set(Action::X, K({SDL_SCANCODE_I}, {"y"}));
    set(Action::Y, K({SDL_SCANCODE_U}, {"x"}));
    set(Action::L, K({SDL_SCANCODE_Q}, {"leftshoulder"}));
    set(Action::R, K({SDL_SCANCODE_E}, {"rightshoulder"}));
    set(Action::ZL, K({}));  // the game doesn't use ZL / ZR
    set(Action::ZR, K({}));
    set(Action::Start, K({SDL_SCANCODE_RETURN}, {"start"}));
    set(Action::Select, K({SDL_SCANCODE_BACKSPACE}, {"back"}));
    set(Action::DUp, K({SDL_SCANCODE_UP}, {"dpup"}));
    set(Action::DDown, K({SDL_SCANCODE_DOWN}, {"dpdown"}));
    set(Action::DLeft, K({SDL_SCANCODE_LEFT}, {"dpleft"}));
    set(Action::DRight, K({SDL_SCANCODE_RIGHT}, {"dpright"}));
    set(Action::PadUp, K({SDL_SCANCODE_W}));
    set(Action::PadDown, K({SDL_SCANCODE_S}));
    set(Action::PadLeft, K({SDL_SCANCODE_A}));
    set(Action::PadRight, K({SDL_SCANCODE_D}));
    set(Action::Menu, K({SDL_SCANCODE_ESCAPE}, {"guide"}));
    set(Action::TouchScreen, K({SDL_SCANCODE_TAB}, {"rightstick"}));
    set(Action::Tap, K({}, {"righttrigger"}));
    // Shortcuts on number keys: letters would read as the game's own button
    // names ("B Cancel" isn't the bell).
    set(Action::Items, K({SDL_SCANCODE_1}));
    set(Action::Gear, K({SDL_SCANCODE_2}));
    set(Action::Bell, K({SDL_SCANCODE_3}, {"lefttrigger"}));
    set(Action::MapZoom, K({SDL_SCANCODE_M}));
    set(Action::NextLayout, K({SDL_SCANCODE_F1}));
    set(Action::Enhance, K({SDL_SCANCODE_F2}));
    set(Action::Fullscreen, K({SDL_SCANCODE_F11}));
    set(Action::QuickSave, K({SDL_SCANCODE_F5}));
    set(Action::QuickLoad, K({SDL_SCANCODE_F8}));
    set(Action::Walk, K({SDL_SCANCODE_LSHIFT}));
    return b;
}

ActionSet HeldActions(const InputBindings& bindings, const Uint8* keys, SDL_GameController* pad) {
    ActionSet held;
    for (int i = 0; i < kActionCount; ++i) {
        const auto& b = bindings[i];
        bool on = false;
        for (int k : b.Keys) on |= k > 0 && k < SDL_NUM_SCANCODES && keys[k];
        for (const auto& p : b.Pad) on |= PadHeld(pad, p);
        held[i] = on;
    }
    // Back+Start together opens the menu on controllers without a usable
    // Guide button; then neither reaches the game.
    if (PadHeld(pad, "back") && PadHeld(pad, "start")) {
        held[int(Action::Menu)] = true;
        held[int(Action::Start)] = held[int(Action::Select)] = false;
    }
    return held;
}

std::string KeyName(int scancode) {
    const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(scancode));
    return name && *name ? name : "?";
}

std::string PadName(const std::string& pad) {
    static const struct {
        const char* Id;
        const char* Name;
    } kNames[] = {
        {"a", "(A)"}, {"b", "(B)"}, {"x", "(X)"}, {"y", "(Y)"}, {"back", "Back"}, {"guide", "Guide"},
        {"start", "Start"}, {"leftstick", "Left stick click"}, {"rightstick", "Right stick click"},
        {"leftshoulder", "LB"}, {"rightshoulder", "RB"}, {"dpup", "D-pad up"}, {"dpdown", "D-pad down"},
        {"dpleft", "D-pad left"}, {"dpright", "D-pad right"}, {"lefttrigger", "LT"}, {"righttrigger", "RT"},
        {"misc1", "Share"}, {"paddle1", "Paddle 1"}, {"paddle2", "Paddle 2"}, {"paddle3", "Paddle 3"},
        {"paddle4", "Paddle 4"}, {"touchpad", "Touchpad"},
    };
    for (const auto& n : kNames)
        if (pad == n.Id) return n.Name;
    return pad;
}

std::string BindingText(const Binding& b) {
    std::string out;
    for (int k : b.Keys) out += (out.empty() ? "" : ", ") + KeyName(k);
    for (const auto& p : b.Pad) out += (out.empty() ? "" : ", ") + PadName(p);
    return out.empty() ? "-" : out;
}

bool CapturedKey(const SDL_Event& ev, int* scancode) {
    if (ev.type != SDL_KEYDOWN || ev.key.repeat) return false;
    *scancode = ev.key.keysym.scancode;
    return true;
}

bool CapturedPad(const SDL_Event& ev, std::string* pad) {
    if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        const char* name = SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(ev.cbutton.button));
        if (!name) return false;
        *pad = name;
        return true;
    }
    if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.value > 24000 &&
        (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
        *pad = SDL_GameControllerGetStringForAxis(static_cast<SDL_GameControllerAxis>(ev.caxis.axis));
        return true;
    }
    return false;
}

}  // namespace albw
