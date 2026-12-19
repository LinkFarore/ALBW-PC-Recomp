// See albw_context.h.  Addresses were found in the USA release with the
// harness by diffing memory as the touch-screen menus open and close
// (2026-10-19); other regions' are in albw_region.cpp.
#include "albw_context.h"

#include "albw_region.h"

#include "oot3d_native_a32_memory.h"

namespace albw {

namespace {

// A global pointing at the current scene object (RegionInfo::SceneGlobal).  In
// the game scene its +0x80 holds the lower-screen UI object (vtable
// RegionInfo::LowerUiVtable); on the title and file select it's null.  The UI
// object's +0x176 (u8) is the lower-screen mode; +0x170 holds the rupee count it
// shows.  (+0x177 is another field: 0 in USA, not in the Japanese version.)
constexpr uint32_t kSceneLowerUi = 0x80;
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
    uint8_t mode = 0;
    const auto& region = ActiveRegion();
    if (!region.SceneGlobal) return state;
    if (!memory.Read32(region.SceneGlobal, &scene) || !InLinearHeap(scene)) return state;
    if (!memory.Read32(scene + kSceneLowerUi, &ui) || !InLinearHeap(ui)) return state;
    if (!memory.Read32(ui, &vtable) || vtable != region.LowerUiVtable) return state;
    if (!memory.Read8(ui + kLowerUiMode, &mode)) return state;
    state.Mode = mode;
    state.Scene = scene, state.LowerUi = ui;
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
