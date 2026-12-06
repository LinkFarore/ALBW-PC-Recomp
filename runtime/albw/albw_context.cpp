// See albw_context.h.  Addresses are for the USA release (code.bin SHA-1
// e6ab7d66...), found with the harness by diffing memory as the touch-screen
// menus open and close (2026-10-19).
#include "albw_context.h"

#include "oot3d_native_a32_memory.h"

namespace albw {

namespace {

// A global pointing at the current scene object.  In the game scene its +0x80
// holds the lower-screen UI object (vtable 0x6F1690); on the title and file
// select it's null.  The UI object's +0x176 (u16) is the lower-screen mode;
// +0x170 holds the rupee count it shows.
constexpr uint32_t kSceneGlobal = 0x007142C8;
constexpr uint32_t kSceneLowerUi = 0x80;
constexpr uint32_t kLowerUiVtable = 0x006F1690;
constexpr uint32_t kLowerUiMode = 0x176;
// 13: the field with the Items/Gear tabs; 12: the same before they're
// unlocked (the start of the game, in Link's house).
constexpr uint16_t kModeField = 13, kModeFieldEarly = 12;
// The scene's +0x5B8 (u8) is 1 while a message window is up, 0 otherwise
// (found by diffing memory through the opening dialogue, 2026-10-19).
constexpr uint32_t kSceneMessageOpen = 0x5B8;

bool InLinearHeap(uint32_t address) { return address >= 0x14000000U && address < 0x18000000U; }

}  // namespace

UiState ProbeUi(Oot3dNativeGame::NativeA32Memory& memory) {
    UiState state;
    uint32_t scene = 0, ui = 0, vtable = 0;
    uint16_t mode = 0;
    if (!memory.Read32(kSceneGlobal, &scene) || !InLinearHeap(scene)) return state;
    if (!memory.Read32(scene + kSceneLowerUi, &ui) || !InLinearHeap(ui)) return state;
    if (!memory.Read32(ui, &vtable) || vtable != kLowerUiVtable) return state;
    if (!memory.Read16(ui + kLowerUiMode, &mode)) return state;
    state.Mode = mode;
    state.Context = mode == kModeField || mode == kModeFieldEarly ? UiContext::Field : UiContext::Menu;
    uint8_t message = 0;
    state.MessageOpen = memory.Read8(scene + kSceneMessageOpen, &message) && message == 1;
    return state;
}

const char* UiContextName(UiContext context) {
    switch (context) {
    case UiContext::Unknown: return "no field UI";
    case UiContext::Field: return "field";
    case UiContext::Menu: return "touch-screen menu";
    }
    return "?";
}

}  // namespace albw
