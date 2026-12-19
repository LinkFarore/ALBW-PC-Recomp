// The software keyboard's frontend: the game asks for text (renaming a save
// file).  On Windows a small dialog over the game window; on Linux the
// desktop's entry box (zenity or kdialog) if it has one.  ALBW_KEYBOARD_TEXT
// answers for tests; with nothing to ask, the game's own suggestion.
#pragma once

#include "oot3d_native_a32_ctr_host.h"

struct SDL_Window;

namespace albw {

using KeyboardRequest = Oot3dNativeGame::NativeA32CtrHostConfig::AlbwKeyboardRequest;
using KeyboardResult = Oot3dNativeGame::NativeA32CtrHostConfig::AlbwKeyboardResult;

// `window` may be null (no parent window).
KeyboardResult AskForText(SDL_Window* window, const KeyboardRequest& request);

}  // namespace albw
