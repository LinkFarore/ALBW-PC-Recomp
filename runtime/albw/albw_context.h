// What the game is showing, read from its memory each refresh, so the
// single-screen layout can follow it (see docs/single-screen-design.md).
#pragma once

#include <cstdint>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

enum class UiContext {
    Unknown,  // no field UI: title, file select, loading
    Field,    // playing: the touch screen shows the map, items and rupees
    Menu,     // the touch screen holds a menu (Items, Gear ...)
};

struct UiState {
    UiContext Context = UiContext::Unknown;
    uint16_t Mode = 0;  // the game's lower-screen mode (13/12 field, 5 items, 1 gear ...)
    bool MessageOpen = false;  // a message window is up (talk, signs, cutscene text)
    uint32_t Scene = 0, LowerUi = 0;  // the game's scene and lower-screen UI objects (0: none)
};

UiState ProbeUi(Oot3dNativeGame::NativeA32Memory& memory);

const char* UiContextName(UiContext context);

}  // namespace albw
