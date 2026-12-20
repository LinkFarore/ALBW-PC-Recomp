// The touch screen's words on screens without the field UI (the title's
// "Press A", the story told over paintings when the title is left alone),
// read from the game's own layouts in its memory so the single-screen layout
// can show them over the picture instead of showing the whole touch screen.
//
// A text pane (nw::lyt TextBox, a pane: see albw_hud_panes.h) keeps its
// string as UTF-16 through +0xA4, and its length in characters at +0xCE
// (found 2026-12-19 in the USA release: "Press \uE000", 7).  The layouts are
// Lyt_Menu.arc's Mn_TitleB (RootPane > P_BG_00, N_InOut_00 > T_PressButton_00;
// N_InOut_00's alpha is 0 once the file select takes over) and Mn_StoryDemoB
// (RootPane > P_Base_00, T_Text_00).  They aren't hung from anything the
// port already knows, so they're found by their names in the linear heap,
// then checked by name and parents each frame.
#pragma once

#include <cstdint>
#include <string>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

struct ScreenTexts {
    // The touch screen may come up as a panel: the scene is the title's (the
    // file select is part of it), or the title hasn't been found at all.
    bool MenuScene = false;
    bool TitleShown = false; // the title's layout is up (its prompt blinks within it)
    float TitleOpacity = 0;  // the title's prompt, as shown (0: blinked off, or not on screen)
    std::u16string Title;    // "Press \uE000" (the game's A icon), in the game's language
    bool StoryShown = false; // the story's layout is up (between captions too)
    float StoryOpacity = 0;  // the story's caption
    std::u16string Story;
};

class ScreenTextReader {
public:
    // `look`: the game shows no field UI now (the title is looked for only
    // then; the story, told in a field scene, always).
    // `touchBlank`: the touch screen shows nothing now (searches then don't
    // count toward "the title isn't there").
    ScreenTexts Read(const Oot3dNativeGame::NativeA32Memory& memory, bool look, bool touchBlank = false);

private:
    uint32_t mTitle = 0, mStory = 0;            // the text panes, once found
    uint32_t mTitleScene = 0, mStoryScene = 0;  // the scene object each was found in
    uint32_t mCursor = 0;                       // where the heap search goes on next frame
    int mSweeps = 0;                            // full sweeps since the field UI went
    uint32_t mTitleSceneVtable = 0;             // the scene's class while the title was up
    uint64_t mFrame = 0, mTitleFrame = 0;       // frames read, and the last with the title up
    uint32_t mScene = 0;                        // the scene object last frame
    bool mTitleSeenHere = false;                // the title has shown in this scene
    int mShownFrames = 0;                       // frames in this scene with something on the touch screen
};

}  // namespace albw
