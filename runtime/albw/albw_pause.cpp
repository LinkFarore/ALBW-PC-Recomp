// See albw_pause.h.
#include "albw_pause.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace albw {

namespace {

constexpr const char* kPageNames[kPausePageCount] = {"Items", "Collection", "Map", "Save"};
constexpr int kSaveRows = 8;
constexpr int kTapWait = 20;  // frames for the game to open or close a screen after a tap

std::string SaveRowText(int row, bool haveState) {
    if (row < 3) return "Save state to slot " + std::to_string(row + 1);
    if (row < 6) return "Load slot " + std::to_string(row - 2) + (haveState ? "" : "  (empty)");
    if (row == 6) return "The game's pause screen (Continue / Quit)";
    return "Back to the game";
}

// Colours (ImGui, 0xAABBGGRR) matched to the game's gold and dark wood.
constexpr ImU32 kGold = IM_COL32(214, 170, 60, 255), kGoldDim = IM_COL32(225, 205, 150, 255);
constexpr ImU32 kWood = IM_COL32(58, 38, 16, 255), kBar = IM_COL32(30, 20, 8, 235);

}  // namespace

PauseMenu::Screen PauseMenu::ScreenOf(const UiState& ui) {
    if (ui.Context == UiContext::Unknown) return Screen::Other;
    switch (ui.Mode) {
    case 12: case 13: return Screen::Field;
    case 4: case 5: return Screen::Items;
    case 0: case 1: return Screen::Gear;
    default: return Screen::Other;
    }
}

PauseMenu::Screen PauseMenu::Wanted() const {
    if (mClosing) return Screen::Field;
    switch (mPage) {
    case PausePage::Items: return Screen::Items;
    case PausePage::Collection: return Screen::Gear;
    default: return Screen::Field;
    }
}

void PauseMenu::Close() {
    mClosing = true;
    mWait = 0;
}

bool PauseMenu::Update(const ActionSet& pressed, ActionSet& held, const UiState& ui, bool singleLayout,
                       bool touching, TouchInput& touch) {
    auto press = [&](Action a) { return pressed[int(a)]; };
    mScreen = ScreenOf(ui);
    bool justOpened = false;
    if (!mOpen) {
        if (press(Action::Start) && singleLayout && mScreen == Screen::Field && !ui.MessageOpen) {
            mOpen = true;
            mClosing = false;
            mPage = PausePage::Items;
            mWait = 0;
            mSaveRow = 0;
            mPendingPage = mPendingRow = -1;
            justOpened = true;
        } else {
            if (mInjectStart > 0) {
                --mInjectStart;
                held.set(int(Action::Start));
            }
            return false;
        }
    }

    if (!mClosing && !justOpened) {
        if (press(Action::Start) || press(Action::B)) Close();
        int page = int(mPage);
        if (press(Action::L)) page = (page + kPausePageCount - 1) % kPausePageCount;
        if (press(Action::R)) page = (page + 1) % kPausePageCount;
        if (mPendingPage >= 0) page = mPendingPage;
        mPendingPage = -1;
        if (page != int(mPage)) {
            mPage = PausePage(page);
            mSaveRow = 0;
        }
        if (mPage == PausePage::Save && !mClosing) {
            if (press(Action::DUp) || press(Action::PadUp)) mSaveRow = (mSaveRow + kSaveRows - 1) % kSaveRows;
            if (press(Action::DDown) || press(Action::PadDown)) mSaveRow = (mSaveRow + 1) % kSaveRows;
            int activate = press(Action::A) ? mSaveRow : -1;
            if (mPendingRow >= 0) activate = mSaveRow = mPendingRow;
            mPendingRow = -1;
            if (activate >= 0 && activate < 3 && mHooks.SaveState) {
                const auto error = mHooks.SaveState(activate + 1);
                if (mHooks.Notify) mHooks.Notify(error.empty() ? "State saved (slot " + std::to_string(activate + 1) + ")" : error);
            } else if (activate >= 3 && activate < 6 && mHooks.LoadState) {
                const int slot = activate - 2;
                if (mHooks.HasState && !mHooks.HasState(slot)) {
                    if (mHooks.Notify) mHooks.Notify("Slot " + std::to_string(slot) + " is empty");
                } else {
                    const auto error = mHooks.LoadState(slot);
                    if (mHooks.Notify) mHooks.Notify(error.empty() ? "State loaded (slot " + std::to_string(slot) + ")" : error);
                    if (error.empty()) {  // a new game state: nothing of ours to close
                        mOpen = mClosing = false;
                        held.reset();
                        return false;
                    }
                }
            } else if (activate == 6) {
                mStartAfterClose = true;
                Close();
            } else if (activate == 7) {
                Close();
            }
        }
    }

    // What the game mustn't see while the menu is open: the menu's own
    // buttons, and on the Map and Save pages everything (the picture is
    // held; only touches reach the map).
    for (Action a : {Action::Start, Action::Select, Action::L, Action::R, Action::B, Action::Items, Action::Gear,
                     Action::Bell, Action::MapZoom})
        held.reset(int(a));
    if (mPage == PausePage::Map || mPage == PausePage::Save || mClosing) {
        for (int i = 0; i < kActionCount; ++i)
            if (IsGameButton(Action(i))) held.reset(i);
    }

    // Drive the game's screens towards the page's.
    const Screen want = Wanted();
    if (mWait > 0) {
        --mWait;
    } else if (mScreen != want) {
        if (mScreen == Screen::Items || mScreen == Screen::Gear) {
            touch.Tap(kItemsTab);  // on the menu's Close bar: back to the field
            mWait = kTapWait;
        } else if (mScreen == Screen::Field) {
            touch.Tap(want == Screen::Items ? kItemsTab : kGearTab);
            mWait = kTapWait;
        }
        // Other (a message, a scene change): wait for the field.
    } else if (mClosing) {
        mOpen = mClosing = false;
        if (mStartAfterClose) {
            mStartAfterClose = false;
            mInjectStart = 8;
        }
        return false;
    }

    if (touching) mTouchFrames = 20;
    else if (mTouchFrames > 0) --mTouchFrames;
    const bool settled = mScreen == want && mWait == 0 && !touch.Tapping();
    return !mClosing && settled && (mPage == PausePage::Map || mPage == PausePage::Save) && mTouchFrames == 0;
}

void PauseMenu::Apply(LayoutState& layout) const {
    layout.PausePage = mOpen && !mClosing ? int(mPage) : -1;
    layout.PauseReady = mOpen && !mClosing && mScreen == Wanted() && mWait == 0;
}

void PauseMenu::Draw(ImFont* font, float W, float H) {
    if (!mOpen || mClosing) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float u = H / 1080.0f;  // design units: a 1080-line window
    const float fs = 40 * u;
    const ImGuiIO& io = ImGui::GetIO();
    const bool click = io.MouseDown[0] && !mMouseWasDown;
    mMouseWasDown = io.MouseDown[0];
    auto hit = [&](ImVec2 a, ImVec2 b) {
        return io.MousePos.x >= a.x && io.MousePos.x < b.x && io.MousePos.y >= a.y && io.MousePos.y < b.y;
    };
    auto text = [&](ImVec2 p, ImU32 c, const std::string& s, float size) { dl->AddText(font, size, p, c, s.c_str()); };
    auto width = [&](const std::string& s, float size) { return font->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()).x; };

    // The tabs.
    const float barW = std::min(W - 40 * u, 1480 * u), barH = 84 * u;
    const ImVec2 b0{(W - barW) / 2, 22 * u}, b1{b0.x + barW, b0.y + barH};
    dl->AddRectFilled(b0, b1, kBar, 24 * u);
    dl->AddRect(b0, b1, kGold, 24 * u, 0, 4 * u);
    const float cy = (b0.y + b1.y) / 2;
    for (auto [label, x] : {std::pair{"L", b0.x + 52 * u}, std::pair{"R", b1.x - 52 * u}}) {
        dl->AddCircleFilled({x, cy}, 30 * u, IM_COL32(70, 70, 70, 255));
        dl->AddCircle({x, cy}, 30 * u, IM_COL32(230, 230, 230, 255), 0, 3 * u);
        text({x - width(label, fs) / 2, cy - fs / 2}, IM_COL32_WHITE, label, fs);
    }
    float total = 0;
    for (const char* n : kPageNames) total += width(n, fs);
    const float inner = barW - 2 * 120 * u;
    const float gap = (inner - total) / (kPausePageCount - 1);
    float x = b0.x + 120 * u;
    for (int i = 0; i < kPausePageCount; ++i) {
        const float w = width(kPageNames[i], fs);
        const ImVec2 t0{x - 22 * u, cy - 28 * u}, t1{x + w + 22 * u, cy + 28 * u};
        const bool active = i == int(mPage);
        if (active) dl->AddRectFilled(t0, t1, kGold, 18 * u);
        text({x, cy - fs / 2}, active ? kWood : kGoldDim, kPageNames[i], fs);
        if (click && hit(t0, t1)) mPendingPage = i;
        x += w + gap;
    }

    // The Save page.
    if (mPage == PausePage::Save) {
        const float rowH = 74 * u, panelW = std::min(W - 80 * u, 980 * u);
        const ImVec2 p0{(W - panelW) / 2, 170 * u}, p1{p0.x + panelW, p0.y + kSaveRows * rowH + 40 * u};
        dl->AddRectFilled(p0, p1, IM_COL32(40, 28, 12, 240), 20 * u);
        dl->AddRect(p0, p1, kGold, 20 * u, 0, 4 * u);
        for (int r = 0; r < kSaveRows; ++r) {
            const ImVec2 r0{p0.x + 20 * u, p0.y + 20 * u + r * rowH}, r1{p1.x - 20 * u, r0.y + rowH - 8 * u};
            const bool have = r < 3 || r >= 6 || !mHooks.HasState || mHooks.HasState(r - 2);
            if (hit(r0, r1) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) mSaveRow = r;
            if (r == mSaveRow) dl->AddRectFilled(r0, r1, kGold, 14 * u);
            const ImU32 c = r == mSaveRow ? kWood : (have ? kGoldDim : IM_COL32(150, 140, 120, 255));
            text({r0.x + 24 * u, (r0.y + r1.y) / 2 - fs * 0.45f}, c, SaveRowText(r, have), fs * 0.9f);
            if (click && hit(r0, r1)) mPendingRow = r;
            if (r == 2 || r == 5)
                dl->AddLine({r0.x, r1.y + 4 * u}, {r1.x, r1.y + 4 * u}, IM_COL32(214, 170, 60, 120), 2 * u);
        }
    }

    // The hints.
    std::string hints = "L / R  Page";
    if (mPage == PausePage::Save) hints += "      A  Choose";
    else if (mPage == PausePage::Map) hints += "      Click or touch the map";
    hints += "      B  Back to the game";
    const float hs = 30 * u;
    text({(W - width(hints, hs)) / 2, H - 52 * u}, IM_COL32(225, 225, 225, 255), hints, hs);
}

}  // namespace albw
