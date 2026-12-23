// See albw_menu.h.
#include "albw_menu.h"
#include "albw_romfs_patch.h"
#include "albw_region.h"
#include "albw_update.h"

#include <imgui.h>
#include <imgui_impl_sdl2.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace albw {

namespace {

namespace fs = std::filesystem;

#include "menu_font.inc"  // kMenuFont: Roboto Medium (Apache-2.0), embedded at build time

constexpr float kFontPixels = 32.0f;  // the atlas size; the UI scales it to the window

enum Page { kGame, kDisplay, kGraphics, kHud, kFilters, kTextures, kAudio, kControls, kAbout, kPageCount };
constexpr const char* kPageNames[kPageCount] = {"Game",          "Display", "Graphics", "HUD",  "Filters",
                                                "Texture packs", "Audio",   "Controls", "About"};

const ImVec4 kAccent{0.36f, 0.78f, 0.45f, 1.0f};  // Hyrule green
const ImVec4 kGold{0.93f, 0.78f, 0.36f, 1.0f};
const ImVec4 kDim{0.70f, 0.72f, 0.76f, 1.0f};

void Help(const char* text) {
    if (!text || !*text) return;
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void Heading(const char* text) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, kGold);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Spacing();
}

bool Check(const char* label, bool* value, const char* help = nullptr) {
    const bool changed = ImGui::Checkbox(label, value);
    if (help) {
        ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
        Help(help);
        ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
    }
    ImGui::Spacing();
    return changed;
}

void ApplyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::StyleColorsDark(&st);
    st.WindowRounding = 10;
    st.ChildRounding = 8;
    st.FrameRounding = 6;
    st.PopupRounding = 8;
    st.GrabRounding = 6;
    st.TabRounding = 6;
    st.ScrollbarRounding = 8;
    st.WindowPadding = {18, 16};
    st.FramePadding = {10, 6};
    st.ItemSpacing = {10, 8};
    st.WindowBorderSize = 1;
    st.FrameBorderSize = 0;
    auto* c = st.Colors;
    c[ImGuiCol_WindowBg] = {0.07f, 0.08f, 0.10f, 0.94f};
    c[ImGuiCol_ChildBg] = {0.10f, 0.11f, 0.14f, 0.85f};
    c[ImGuiCol_PopupBg] = {0.09f, 0.10f, 0.13f, 0.97f};
    c[ImGuiCol_Border] = {0.93f, 0.78f, 0.36f, 0.35f};
    c[ImGuiCol_FrameBg] = {0.17f, 0.19f, 0.23f, 1.0f};
    c[ImGuiCol_FrameBgHovered] = {0.22f, 0.26f, 0.30f, 1.0f};
    c[ImGuiCol_FrameBgActive] = {0.25f, 0.32f, 0.30f, 1.0f};
    c[ImGuiCol_Header] = {0.20f, 0.42f, 0.27f, 0.85f};
    c[ImGuiCol_HeaderHovered] = {0.26f, 0.55f, 0.34f, 0.90f};
    c[ImGuiCol_HeaderActive] = {0.30f, 0.62f, 0.38f, 1.0f};
    c[ImGuiCol_Button] = {0.20f, 0.42f, 0.27f, 0.85f};
    c[ImGuiCol_ButtonHovered] = {0.26f, 0.55f, 0.34f, 1.0f};
    c[ImGuiCol_ButtonActive] = {0.30f, 0.62f, 0.38f, 1.0f};
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kGold;
    c[ImGuiCol_Separator] = {0.93f, 0.78f, 0.36f, 0.25f};
    c[ImGuiCol_NavCursor] = kGold;
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = {0.09f, 0.10f, 0.13f, 1.0f};
    c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.55f};
}

std::string PathText(const fs::path& p) {
#ifdef _WIN32
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.string();
#endif
}

void OpenFolder(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string url = "file:///" + PathText(dir);
    for (auto& c : url)
        if (c == '\\') c = '/';
    SDL_OpenURL(url.c_str());
}

}  // namespace

Menu::Menu(Settings& settings, fs::path settingsPath, fs::path baseDir, Hooks hooks)
    : mSettings(settings), mSettingsPath(std::move(settingsPath)), mBaseDir(std::move(baseDir)),
      mHooks(std::move(hooks)) {}

fs::path Menu::TexturePackDir() const { return mBaseDir / "load" / "textures" / "00040000000EC300"; }
fs::path Menu::TextureDumpDir() const { return mBaseDir / "dump" / "textures" / "00040000000EC300"; }

void Menu::Init(SDL_Window* window) {
    mWindow = window;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // the menu keeps no window positions
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ApplyStyle();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kMenuFont), int(sizeof kMenuFont), kFontPixels, &cfg);
    ImGui_ImplSDL2_InitForVulkan(window);
}

void Menu::Shutdown() {
    if (mDirty) Save();
    ImGui_ImplSDL2_Shutdown();
}

void Menu::SetOpen(bool open) {
    if (open == mOpen) return;
    mOpen = open;
    mCapture.Action = -1;
    mStateMessage.clear();
    if (open) {
        mFocusFirst = true;
        mPack.Scanned = false;
    } else if (mDirty) {
        Save();
    }
}

void Menu::Save() {
    if (!SaveSettings(mSettings, mSettingsPath))
        std::fprintf(stderr, "could not save %s\n", PathText(mSettingsPath).c_str());
    mDirty = false;
}

void Menu::Notify(std::string text) {
    if (!ImGui::GetCurrentContext()) return;
    mNotice = std::move(text);
    mNoticeUntil = ImGui::GetTime() + 2.5;
}

bool Menu::ProcessEvent(const SDL_Event& ev) {
    if (mCapture.Action < 0) return false;
    const bool key = ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP;
    const bool pad = ev.type == SDL_CONTROLLERBUTTONDOWN || ev.type == SDL_CONTROLLERBUTTONUP ||
                     ev.type == SDL_CONTROLLERAXISMOTION;
    if (!key && !pad) return false;
    if (ev.type == SDL_KEYDOWN && ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
        mCapture.Action = -1;  // cancel
        return true;
    }
    auto& binding = mSettings.Input[mCapture.Action];
    int scancode = 0;
    std::string button;
    bool done = false;
    if (!mCapture.Pad && CapturedKey(ev, &scancode)) {
        if (scancode == SDL_SCANCODE_DELETE) {
            binding.Keys.clear();
        } else {
            // A key does one thing: take it off any other action.
            for (int i = 0; i < kActionCount; ++i) {
                auto& keys = mSettings.Input[i].Keys;
                if (i != mCapture.Action && std::erase(keys, scancode))
                    Notify(KeyName(scancode) + " moved from " + ActionLabel(static_cast<Action>(i)));
            }
            binding.Keys = {scancode};
        }
        done = true;
    } else if (mCapture.Pad && ev.type == SDL_KEYDOWN && ev.key.keysym.scancode == SDL_SCANCODE_DELETE) {
        binding.Pad.clear();
        done = true;
    } else if (mCapture.Pad && CapturedPad(ev, &button)) {
        for (int i = 0; i < kActionCount; ++i) {
            auto& pads = mSettings.Input[i].Pad;
            if (i != mCapture.Action && std::erase(pads, button))
                Notify(PadName(button) + " moved from " + ActionLabel(static_cast<Action>(i)));
        }
        binding.Pad = {button};
        done = true;
    }
    if (done) {
        mCapture.Action = -1;
        Changed();
    }
    return true;  // nothing reaches the game or the menu while waiting
}

void Menu::Draw(const Status& status) {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 display = io.DisplaySize;
    // Text about 1/40 of the window's height, never tiny.
    const float ui = std::clamp(display.y / 40.0f, 15.0f, 40.0f);
    io.FontGlobalScale = ui / kFontPixels;
    mFilterPreview = {};  // set again below while the Filters page shows it

    // The corner notices, menu open or not.
    if (mSettings.ShowFps) {
        ImGui::SetNextWindowPos({10, 10});
        ImGui::SetNextWindowBgAlpha(0.45f);
        ImGui::Begin("##fps", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::Text("%.0f FPS", status.Fps);
        ImGui::End();
    }
    if (!mNotice.empty() && ImGui::GetTime() < mNoticeUntil) {
        ImGui::SetNextWindowPos({display.x * 0.5f, display.y - ui * 2.2f}, ImGuiCond_Always, {0.5f, 1.0f});
        ImGui::SetNextWindowBgAlpha(0.75f);
        ImGui::Begin("##notice", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::TextUnformatted(mNotice.c_str());
        ImGui::End();
    }
    if (!mOpen) return;

    // Controller: LB/RB change page, B closes (as Esc does).
    if (!Capturing() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1)) mPage = (mPage + kPageCount - 1) % kPageCount, mFocusFirst = true;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1)) mPage = (mPage + 1) % kPageCount, mFocusFirst = true;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) && !ImGui::IsAnyItemActive()) {
            SetOpen(false);
            return;
        }
    }

    // Dim the game behind the menu.
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, IM_COL32(0, 0, 0, 110));

    const ImVec2 size{std::min(display.x * 0.9f, ui * 44), std::min(display.y * 0.88f, ui * 28)};
    ImGui::SetNextWindowPos({display.x * 0.5f, display.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::Begin("##menu", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    // Title.
    ImGui::PushStyleColor(ImGuiCol_Text, kGold);
    ImGui::TextUnformatted("A Link Between Worlds");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextUnformatted("  PC port menu");
    const char* hint = status.HaveController ? "LB/RB: page    B: back to the game" : "Esc: back to the game";
    ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(hint).x);
    ImGui::TextUnformatted(hint);
    ImGui::PopStyleColor();
    ImGui::Separator();

    // Pages on the left, the page on the right.
    const float side = ui * 8.5f;
    ImGui::BeginChild("##pages", {side, 0}, ImGuiChildFlags_Borders);
    for (int i = 0; i < kPageCount; ++i) {
        if (ImGui::Selectable(kPageNames[i], mPage == i, 0, {0, ui * 1.6f})) mPage = i;
        if (mFocusFirst && mPage == i) {
            ImGui::SetItemDefaultFocus();
            ImGui::SetKeyboardFocusHere(-1);
        }
    }
    ImGui::EndChild();
    mFocusFirst = false;
    ImGui::SameLine();
    ImGui::BeginChild("##page", {0, 0}, ImGuiChildFlags_Borders);
    switch (mPage) {
    case kGame: DrawGame(); break;
    case kDisplay: DrawDisplay(status); break;
    case kGraphics: DrawGraphics(status); break;
    case kHud: DrawHud(); break;
    case kFilters: DrawFilters(status); break;
    case kTextures: DrawTexturePacks(); break;
    case kAudio: DrawAudio(); break;
    case kControls: DrawControls(status); break;
    case kAbout: DrawAbout(status); break;
    }
    ImGui::EndChild();
    ImGui::End();
}

void Menu::DrawGame() {
    Heading("Game");
    const float w = ImGui::GetFontSize() * 9;
    if (ImGui::Button("Back to the game", {w, 0})) SetOpen(false);
    ImGui::Spacing();
    Check("Pause while the menu is open", &mSettings.PauseInMenu) ? Changed() : void();
    Check("Start opens the port's pause menu", &mSettings.PortPauseMenu,
          "Items, gear, the map and quick saves on one screen. Off, Start opens the game's own pause "
          "(Continue / Quit).")
        ? Changed()
        : void();
    Check("Keep Play Coins full (next start)", &mSettings.FullPlayCoins,
          "Hint Ghosts take Play Coins, which the 3DS gives you for walking around with it. On PC they're "
          "kept at 300 instead.")
        ? Changed()
        : void();
    Check("Pause when the window is in the background", &mSettings.PauseUnfocused,
          "The game stops while another window is in front (alt-tab), and goes on when you come back.")
        ? Changed()
        : void();
    Check("Mute when the window is in the background", &mSettings.MuteUnfocused) ? Changed() : void();
    {
        // The languages the player's copy of the game has.
        const auto& region = ActiveRegion();
        std::vector<const LanguageName*> langs;
        for (const auto& l : kLanguageNames)
            if (region.Languages & (1U << static_cast<unsigned>(l.Language))) langs.push_back(&l);
        if (langs.size() > 1) {
            int language = -1;
            for (size_t i = 0; i < langs.size(); ++i)
                if (mSettings.Language == langs[i]->Code) language = int(i);
            if (language < 0)  // not in this copy: the game shows its usual one
                for (size_t i = 0; i < langs.size(); ++i)
                    if (static_cast<unsigned>(langs[i]->Language) == region.DefaultLanguage) language = int(i);
            ImGui::SetNextItemWidth(w);
            if (ImGui::Combo("Game language (next start)", &language,
                             [](void* data, int i) { return static_cast<const LanguageName**>(data)[i]->Name; },
                             langs.data(), int(langs.size()))) {
                mSettings.Language = langs[language]->Code;
                Changed();
            }
            std::string help = std::string("The ") + region.Name + " version of the game has ";
            for (size_t i = 0; i < langs.size(); ++i) {
                if (i) help += i + 1 == langs.size() ? " and " : ", ";
                help += kLanguageNamesEnglish(langs[i]->Language);
            }
            Help((help + " text.").c_str());
        }
    }

    Heading("Save states");
    Help("A snapshot of the whole game at this moment, separate from the game's own save files. "
         "F5 saves to slot 1 and F8 loads it. Experimental: keep saving in the game as usual.");
    ImGui::Spacing();
    for (int slot = 1; slot <= 3; ++slot) {
        ImGui::PushID(slot);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Slot %d", slot);
        ImGui::SameLine(ImGui::GetFontSize() * 4);
        if (ImGui::Button("Save", {w * 0.6f, 0}) && mHooks.SaveState) {
            const auto error = mHooks.SaveState(slot);
            mStateMessage = error.empty() ? "Saved to slot " + std::to_string(slot) : error;
        }
        ImGui::SameLine();
        const bool exists = mHooks.StateExists && mHooks.StateExists(slot);
        ImGui::BeginDisabled(!exists);
        if (ImGui::Button("Load", {w * 0.6f, 0}) && mHooks.LoadState) {
            const auto error = mHooks.LoadState(slot);
            mStateMessage = error.empty() ? "Loaded slot " + std::to_string(slot) : error;
            if (error.empty()) SetOpen(false);
        }
        ImGui::EndDisabled();
        if (!exists) {
            ImGui::SameLine();
            Help("(empty)");
        }
        ImGui::PopID();
    }
    if (!mStateMessage.empty()) Help(mStateMessage.c_str());

    Heading("Quit");
    if (ImGui::Button("Quit the game", {w, 0})) ImGui::OpenPopup("Quit?");
    Help("Save in the game first: progress since the last save is lost.");
    if (ImGui::BeginPopupModal("Quit?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Quit A Link Between Worlds?");
        ImGui::Spacing();
        if (ImGui::Button("Quit", {w * 0.7f, 0}) && mHooks.Quit) mHooks.Quit();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", {w * 0.7f, 0}) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
            ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::EndPopup();
    }
}

void Menu::DrawDisplay(const Status& status) {
    Heading("Screens");
    static const char* kLayouts[] = {"Single screen (recommended)", "Stacked (like the 3DS)", "Side by side",
                                     "Top screen only"};
    int layout = static_cast<int>(mSettings.Layout);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::Combo("Layout", &layout, kLayouts, IM_ARRAYSIZE(kLayouts))) {
        mSettings.Layout = static_cast<LayoutKind>(layout);
        Changed();
    }
    Help("Single screen shows the top screen with the touch screen's items, rupees and map as a HUD; "
         "the whole touch screen comes up beside it for menus. F1 cycles the layouts.");

    static const char* kAspects[] = {"3DS (5:3)", "Widescreen 16:9", "16:10 (fills a Steam Deck)",
                                     "Match the window (16:10 to 16:9)"};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::BeginCombo("3D view", kAspects[std::clamp(mSettings.Aspect, 0, 3)])) {
        for (int i = 0; i < 4; ++i)
            if (ImGui::Selectable(kAspects[i], mSettings.Aspect == i)) {
                mSettings.Aspect = i;
                Changed();
            }
        ImGui::EndCombo();
    }
    Help("The 3D view's shape, so it fills your screen without black bars. 16:9 shows more at the sides "
         "than the 3DS; 16:10 a little less (it fills a 16:10 screen). The game's own hearts and text "
         "follow the shape a little (at most 7%). \"Match the window\" applies with the single-screen layout "
         "(the others use 16:9).");

    Heading("Resolution");
    if (Check("Fullscreen", &mSettings.Fullscreen, "F11 also switches.")) Changed();

    // Fullscreen: the desktop's resolution (borderless) or one of the
    // display's modes (exclusive).
    {
        const int display = mWindow ? std::max(0, SDL_GetWindowDisplayIndex(mWindow)) : 0;
        SDL_DisplayMode desktop{};
        SDL_GetDesktopDisplayMode(display, &desktop);
        char preview[64];
        if (mSettings.FullscreenWidth <= 0)
            std::snprintf(preview, sizeof preview, "Desktop, %d x %d (borderless)", desktop.w, desktop.h);
        else
            std::snprintf(preview, sizeof preview, "%d x %d, %d Hz", mSettings.FullscreenWidth,
                          mSettings.FullscreenHeight, mSettings.FullscreenRefresh);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
        if (ImGui::BeginCombo("Fullscreen resolution", preview)) {
            char item[64];
            std::snprintf(item, sizeof item, "Desktop, %d x %d (borderless)", desktop.w, desktop.h);
            if (ImGui::Selectable(item, mSettings.FullscreenWidth <= 0)) {
                mSettings.FullscreenWidth = mSettings.FullscreenHeight = mSettings.FullscreenRefresh = 0;
                Changed();
            }
            const int modes = SDL_GetNumDisplayModes(display);
            for (int m = 0; m < modes; ++m) {
                SDL_DisplayMode mode{};
                if (SDL_GetDisplayMode(display, m, &mode) != 0) continue;
                std::snprintf(item, sizeof item, "%d x %d, %d Hz", mode.w, mode.h, mode.refresh_rate);
                const bool selected = mode.w == mSettings.FullscreenWidth && mode.h == mSettings.FullscreenHeight &&
                                      mode.refresh_rate == mSettings.FullscreenRefresh;
                if (ImGui::Selectable(item, selected)) {
                    mSettings.FullscreenWidth = mode.w;
                    mSettings.FullscreenHeight = mode.h;
                    mSettings.FullscreenRefresh = mode.refresh_rate;
                    Changed();
                }
            }
            ImGui::EndCombo();
        }
        Help("Borderless uses the desktop's resolution and switches instantly. A display mode changes the "
             "monitor's resolution and refresh rate while the game is fullscreen.");
    }
    ImGui::Spacing();

    // Windowed: any size.
    {
        static const int kSizes[][2] = {{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080},
                                        {2560, 1440}, {3200, 1800}, {3840, 2160}};
        char preview[48];
        std::snprintf(preview, sizeof preview, "%d x %d", mSettings.WindowWidth, mSettings.WindowHeight);
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
        if (ImGui::BeginCombo("Window size", preview)) {
            for (const auto& size : kSizes) {
                char item[48];
                std::snprintf(item, sizeof item, "%d x %d", size[0], size[1]);
                if (ImGui::Selectable(item, size[0] == mSettings.WindowWidth && size[1] == mSettings.WindowHeight)) {
                    mSettings.WindowWidth = size[0];
                    mSettings.WindowHeight = size[1];
                    Changed();
                }
            }
            ImGui::EndCombo();
        }
        static int custom[2] = {0, 0};
        if (custom[0] == 0) custom[0] = mSettings.WindowWidth, custom[1] = mSettings.WindowHeight;
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9);
        ImGui::InputInt2("##custom", custom);
        ImGui::SameLine();
        if (ImGui::Button("Use this size")) {
            mSettings.WindowWidth = std::clamp(custom[0], 320, 16384);
            mSettings.WindowHeight = std::clamp(custom[1], 200, 16384);
            Changed();
        }
        Help("Any size you like (width x height); dragging the window's edge also works and is remembered.");
    }
    if (status.DrawWidth > 0) {
        ImGui::Spacing();
        ImGui::Text("Now: %d x %d pixels", status.DrawWidth, status.DrawHeight);
    }

    Heading("Picture");
    if (Check("Vsync", &mSettings.Vsync, "No tearing. The game's speed doesn't depend on it.")) Changed();
    if (Check("Smooth scaling", &mSettings.SmoothScaling,
              "Filters the picture when it's scaled to the window. Off: sharp pixels.")) Changed();
    if (Check("Enhanced look", &mSettings.Enhance,
              "A little more contrast and colour and a soft vignette (F2). The game's lighting is unchanged."))
        Changed();
    if (Check("Show FPS", &mSettings.ShowFps)) Changed();

    Heading("Colour and light");
    // Shown as percentages around the default; stored as the shader's factors.
    auto percent = [&](const char* label, float* value, float lo, float hi, float zero, float scale) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
        float v = (*value - zero) * scale;
        if (ImGui::SliderFloat(label, &v, (lo - zero) * scale, (hi - zero) * scale, "%+.0f%%",
                               ImGuiSliderFlags_AlwaysClamp)) {
            *value = std::clamp(v / scale + zero, lo, hi);
            Changed();
        }
    };
    percent("Brightness", &mSettings.Brightness, -0.5f, 0.5f, 0.0f, 100.0f);
    percent("Contrast", &mSettings.Contrast, 0.5f, 1.5f, 1.0f, 100.0f);
    percent("Colour", &mSettings.Saturation, 0.0f, 2.0f, 1.0f, 100.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderFloat("Gamma", &mSettings.Gamma, 0.5f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) Changed();
    Help("For the game's picture. Gamma above 1 lifts the mid-tones (black and white stay put). "
         "\"Reset colour and light\" below puts them all back.");
    static const char* kFilters[] = {"Off", "Red-blind or red-weak (protan)", "Green-blind or green-weak (deutan)",
                                     "Blue-blind or blue-weak (tritan)"};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::BeginCombo("Colour-vision filter", kFilters[std::clamp(mSettings.ColorFilter, 0, 3)])) {
        for (int i = 0; i < 4; ++i)
            if (ImGui::Selectable(kFilters[i], mSettings.ColorFilter == i)) {
                mSettings.ColorFilter = i;
                Changed();
            }
        ImGui::EndCombo();
    }
    Help("Shifts the colours your eyes confuse into ones they tell apart, in the game and the HUD: hearts, "
         "rupees, switches and crystals stand out.");
    if (ImGui::Button("Reset colour and light")) {
        mSettings.Brightness = 0, mSettings.Contrast = 1, mSettings.Saturation = 1, mSettings.Gamma = 1;
        mSettings.ColorFilter = 0;
        Changed();
    }
    Help("Scanlines, an LCD grid, a CRT look, the 3DS screen's colours and edge smoothing are on the "
         "Filters page.");
}

void Menu::DrawGraphics(const Status& status) {
    Heading("Rendering");
    if (!status.Vulkan) Help("Vulkan isn't available on this PC: the game uses the software renderer, "
                             "and these settings don't apply.");
    char preview[64];
    if (mSettings.AutoResolution) std::snprintf(preview, sizeof preview, "Match the screen (recommended)");
    else
        std::snprintf(preview, sizeof preview, "%dx  (%d x %d)", mSettings.ResolutionScale,
                      400 * mSettings.ResolutionScale, 240 * mSettings.ResolutionScale);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::BeginCombo("3D resolution", preview)) {
        if (ImGui::Selectable("Match the screen (recommended)", mSettings.AutoResolution)) {
            mSettings.AutoResolution = true;
            Changed();
        }
        for (int s = 1; s <= 10; ++s) {
            char item[48];
            std::snprintf(item, sizeof item, "%dx  (%d x %d)%s", s, 400 * s, 240 * s, s == 1 ? "  as on 3DS" : "");
            if (ImGui::Selectable(item, !mSettings.AutoResolution && s == mSettings.ResolutionScale)) {
                mSettings.AutoResolution = false;
                mSettings.ResolutionScale = s;
                Changed();
            }
        }
        ImGui::EndCombo();
    }
    if (mSettings.Sharp3ds)
        Help("Original 3DS sharpness is on (Filters page): the 3D is drawn at the 3DS's 400 x 240 while it is.");
    if (status.RenderScale > 0 && status.DrawWidth > 0) {
        // The top screen's size in the single-screen layout.
        const float k = std::min(status.DrawWidth / 400.0f, status.DrawHeight / 240.0f);
        ImGui::Text("Now: 3D drawn at %d x %d, shown at %d x %d", 400 * status.RenderScale, 240 * status.RenderScale,
                    int(400 * k + 0.5f), int(240 * k + 0.5f));
    }
    Help("The game draws its 3D at a whole multiple of the 3DS's 400 x 240 (that's how the 3DS graphics "
         "core scales). \"Match the screen\" picks the smallest one at least as large as the picture on "
         "your screen and scales it down to the exact pixels, which also smooths edges. A fixed multiple "
         "can go higher for extra smoothing (supersampling) or lower for slower graphics cards.");
    ImGui::Spacing();
    static const char* kFilters[] = {"None", "Anime4K", "Bicubic", "ScaleForce", "xBRZ", "MMPX"};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::Combo("Texture filter", &mSettings.TextureFilter, kFilters, IM_ARRAYSIZE(kFilters))) Changed();
    Help("Upscales the game's own textures as they load. Texture packs replace textures instead.");
    ImGui::Spacing();
    static const char* kFonts[] = {"The game's", "RocknRoll One", "Reggae One"};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
    if (ImGui::Combo("Text font (next start)", &mSettings.TextFont, kFonts, IM_ARRAYSIZE(kFonts))) Changed();
    Help("Redraws the game's letters at full resolution, in the same places and sizes, so text stays "
         "sharp at any resolution: RocknRoll One is closest to the game's own, Reggae One is the "
         "rounder lettering of other Zelda games' menus. A few symbols (and the Hylian script) keep "
         "the game's shapes, enlarged. USA and European versions.");
    ImGui::Spacing();
    if (mGpus.size() > 1) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 17);
        const std::string current = mSettings.Gpu.empty() ? "Automatic" : mSettings.Gpu;
        if (ImGui::BeginCombo("Graphics card (next start)", current.c_str())) {
            if (ImGui::Selectable("Automatic", mSettings.Gpu.empty())) {
                mSettings.Gpu.clear();
                Changed();
            }
            for (const auto& name : mGpus)
                if (ImGui::Selectable(name.c_str(), mSettings.Gpu == name)) {
                    mSettings.Gpu = name;
                    Changed();
                }
            ImGui::EndCombo();
        }
        Help((std::string("Automatic picks a dedicated graphics card over a built-in one (laptops often have "
                          "both). Now in use: ") + status.GpuName + ".").c_str());
        ImGui::Spacing();
    }
    if (Check("Compile shaders in the background (next start)", &mSettings.AsyncShaders,
              "Smoother the first time an effect appears, but while a shader compiles that effect is "
              "missing for a moment and the touch screen can flash through. Off is recommended."))
        Changed();
}

void Menu::DrawHud() {
    Heading("HUD layout");
    HudProfile& hud = mSettings.Hud;
    const HudSizes sizes = DefaultHudSizes(FittedMinimapScale(hud, mSettings.MinimapScale));
    // A preset edited becomes the player's own ("Custom") until saved.
    // A saved one keeps its edits (they're the player's own).
    auto edited = [&]() {
        if (hud.Preset) {
            hud.Preset = false;
            hud.Name = "Custom";
        }
        for (auto& p : mSettings.SavedHuds)
            if (hud.Name != "Custom" && p.Name == hud.Name) p = hud;
        Changed();
    };

    // Profiles: the presets, then the player's saved ones.
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
    if (ImGui::BeginCombo("Profile", hud.Name.c_str())) {
        for (const auto& p : HudPresets())
            if (ImGui::Selectable(p.Name.c_str(), hud.Preset && hud.Name == p.Name)) {
                hud = p;
                Changed();
            }
        if (!mSettings.SavedHuds.empty()) ImGui::Separator();
        for (const auto& p : mSettings.SavedHuds)
            if (ImGui::Selectable((p.Name + "##saved").c_str(), !hud.Preset && hud.Name == p.Name)) {
                hud = p;
                Changed();
            }
        ImGui::EndCombo();
    }
    // Save the current layout under a name (an existing one is replaced).
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
    ImGui::InputTextWithHint("##hudname", "Name", mHudName, sizeof mHudName);
    ImGui::SameLine();
    // Not under a preset's name, nor "Custom" (an edited preset's).
    bool nameTaken = std::string(mHudName) == "Custom";
    for (const auto& p : HudPresets()) nameTaken |= p.Name == mHudName;
    ImGui::BeginDisabled(mHudName[0] == '\0' || nameTaken);
    if (ImGui::Button("Save as")) {
        HudProfile saved = hud;
        saved.Name = mHudName;
        saved.Preset = false;
        bool replaced = false;
        for (auto& p : mSettings.SavedHuds)
            if (p.Name == saved.Name) p = saved, replaced = true;
        if (!replaced) mSettings.SavedHuds.push_back(saved);
        hud = saved;
        mHudName[0] = '\0';
        Changed();
    }
    ImGui::EndDisabled();
    if (nameTaken && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("That name belongs to a ready-made profile: choose another.");
    const auto savedIt = std::find_if(mSettings.SavedHuds.begin(), mSettings.SavedHuds.end(),
                                      [&](const HudProfile& p) { return !hud.Preset && p.Name == hud.Name; });
    if (savedIt != mSettings.SavedHuds.end()) {
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            mSettings.SavedHuds.erase(savedIt);
            hud.Name = "Custom";
            Changed();
        }
    }
    ImGui::Spacing();

    // The preview, then where each piece goes.
    const HudPlacement place = PlaceHud(hud, sizes);
    DrawHudPreview(hud, place, std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 22));
    ImGui::Spacing();
    if (ImGui::BeginTable("hudpieces", 3, ImGuiTableFlags_SizingFixedFit)) {
        for (int i = 0; i < kHudPieceCount; ++i) {
            const HudPiece piece = HudPiece(i);
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(HudPieceName(piece));
            ImGui::TableNextColumn();
            // Only the spots it fits in (the others would overlap something
            // or leave the screen).
            const auto fits = HudSpotsThatFit(hud, piece, sizes);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.5f);
            if (ImGui::BeginCombo("##spot", HudSpotName(hud.At(piece)))) {
                for (int sp = 0; sp < kHudSpotCount; ++sp) {
                    const bool here = hud.At(piece) == HudSpot(sp);
                    const ImGuiSelectableFlags flags = fits[sp] || here ? 0 : ImGuiSelectableFlags_Disabled;
                    std::string label = HudSpotName(HudSpot(sp));
                    if (!fits[sp] && !here) label += "  (full)";
                    if (ImGui::Selectable(label.c_str(), here, flags) && !here) {
                        hud.At(piece) = HudSpot(sp);
                        hud.Order[i] = 255;  // the end of that spot's stack
                        // Renumber so each spot's order stays 0, 1, 2...
                        for (int s2 = 0; s2 < kHudSpotCount; ++s2) {
                            std::vector<int> in;
                            for (int q = 0; q < kHudPieceCount; ++q)
                                if (hud.Spot[q] == HudSpot(s2)) in.push_back(q);
                            std::stable_sort(in.begin(), in.end(),
                                             [&](int a, int b) { return hud.Order[a] < hud.Order[b]; });
                            for (size_t k = 0; k < in.size(); ++k) hud.Order[in[k]] = uint8_t(k);
                        }
                        edited();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::TableNextColumn();
            // Earlier / later in its spot's stack (nearer the corner or edge).
            int shared = 0;
            for (int q = 0; q < kHudPieceCount; ++q) shared += hud.Spot[q] == hud.At(piece);
            if (shared > 1) {
                auto swapWith = [&](int delta) {
                    for (int q = 0; q < kHudPieceCount; ++q)
                        if (q != i && hud.Spot[q] == hud.At(piece) && hud.Order[q] == hud.Order[i] + delta) {
                            std::swap(hud.Order[q], hud.Order[i]);
                            if (PlaceHud(hud, sizes).Fits) edited();
                            else std::swap(hud.Order[q], hud.Order[i]);  // that order doesn't fit
                            return;
                        }
                };
                ImGui::BeginDisabled(hud.Order[i] == 0);
                if (ImGui::ArrowButton("##earlier", ImGuiDir_Up)) swapWith(-1);
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("Nearer the corner or edge");
                ImGui::SameLine();
                ImGui::BeginDisabled(hud.Order[i] + 1 >= shared);
                if (ImGui::ArrowButton("##later", ImGuiDir_Down)) swapWith(+1);
                ImGui::EndDisabled();
                ImGui::SameLine();
            }
            if (piece != HudPiece::Hearts && piece != HudPiece::Buttons) {
                bool brief = hud.Brief[i];
                if (ImGui::Checkbox("Only on change", &brief)) {
                    hud.Brief[i] = brief;
                    edited();
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    // Corners holding two or more pieces: side by side or one under the other.
    for (HudSpot corner : {HudSpot::TopLeft, HudSpot::TopRight, HudSpot::BottomLeft, HudSpot::BottomRight}) {
        int count = 0;
        for (int q = 0; q < kHudPieceCount; ++q) count += hud.Spot[q] == corner;
        if (count < 2) continue;
        bool down = hud.StackDown[size_t(corner)];
        const std::string label = std::string(HudSpotName(corner)) + ": one under the other";
        HudProfile tried = hud;
        tried.StackDown[size_t(corner)] = !down;
        ImGui::BeginDisabled(!PlaceHud(tried, sizes).Fits);
        if (ImGui::Checkbox(label.c_str(), &down)) {
            hud.StackDown[size_t(corner)] = down;
            edited();
        }
        ImGui::EndDisabled();
    }
    if (!place.Fits) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.45f, 1.0f));
        ImGui::TextWrapped("%s: choose another spot.", place.Problem.c_str());
        ImGui::PopStyleColor();
    }
    Help("Pieces in the same spot stack without overlapping, each in the room it takes at its largest (twenty "
         "hearts, every button). Pieces in the message window's way step aside while it's open. \"Only on change\" "
         "shows a piece for a few seconds after it changes.");

    Heading("Pieces");
    if (Check("Minimap", &mSettings.ShowMinimap, "The touch screen's map.")) Changed();
    ImGui::BeginDisabled(!mSettings.ShowMinimap);
    // Up to what the layout leaves room for (a larger size set with another
    // profile is kept, and drawn at this one's largest).
    const float maxScale = MaxMinimapScale(hud);
    float scale = std::min(mSettings.MinimapScale, maxScale);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderFloat("Minimap size", &scale, 0.6f, std::max(0.61f, maxScale), "%.2fx")) {
        mSettings.MinimapScale = scale;
        Changed();
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    float opacity = mSettings.MinimapOpacity * 100;
    if (ImGui::SliderFloat("Minimap opacity", &opacity, 20, 100, "%.0f%%")) {
        mSettings.MinimapOpacity = opacity / 100;
        Changed();
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (Check("Rupees", &mSettings.ShowRupees, "The rupee counter (and Irene's bell beside it).")) Changed();
    if (Check("Item buttons", &mSettings.ShowButtons, "The X, Y and B items.")) Changed();
    if (Check("Hearts (next start)", &mSettings.ShowHearts,
              "The game's hearts. Hiding them (and the energy gauge) helps OLED screens that can burn in "
              "a picture that never moves."))
        Changed();
    if (Check("Energy gauge (next start)", &mSettings.ShowEnergy, "The purple gauge for items and wall merging."))
        Changed();
}

// The HUD as the profile places it, on a small picture of the top screen:
// each piece drawn roughly as it looks, at its largest.
void Menu::DrawHudPreview(const HudProfile& profile, const HudPlacement& place, float width) {
    const float k = width / kHudScreenW, height = kHudScreenH * k;
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height + ImGui::GetTextLineHeightWithSpacing()));
    auto P = [&](float x, float y) { return ImVec2(o.x + x * k, o.y + y * k); };
    // A field: grass with a path, darker at the edges.
    d->AddRectFilledMultiColor(P(0, 0), P(400, 240), IM_COL32(86, 148, 70, 255), IM_COL32(98, 160, 76, 255),
                               IM_COL32(66, 120, 56, 255), IM_COL32(60, 112, 52, 255));
    d->AddRectFilled(P(170, 0), P(230, 240), IM_COL32(170, 140, 92, 255));
    d->AddCircleFilled(P(200, 130), 7 * k, IM_COL32(40, 150, 60, 255));  // Link
    // Where the message window comes up (pieces there step aside).
    const HudBox mw = HudKeepOutBox(HudKeepOut::MessageWindow);
    d->AddRect(P(mw.X, mw.Y), P(mw.X + mw.W, mw.Y + mw.H), IM_COL32(255, 255, 255, 70), 6 * k, 0, 1.0f);
    const ImU32 gold = IM_COL32(232, 196, 92, 255), wood = IM_COL32(60, 38, 22, 255);
    for (int i = 0; i < kHudPieceCount; ++i) {
        const HudBox& b = place.Box[i];
        const float alpha = profile.Brief[i] ? 0.55f : 1.0f;  // shown only now and then
        auto A = [&](ImU32 c) { return (c & 0x00FFFFFF) | (ImU32(((c >> 24) & 0xFF) * alpha) << 24); };
        switch (HudPiece(i)) {
        case HudPiece::Hearts: {
            using K = HudPartPlaces;
            const bool low = IsBottom(profile.At(HudPiece::Hearts));
            const float* rows = low ? K::kRowsLow : K::kRows;
            const ImU32 red = A(IM_COL32(222, 40, 52, 255));
            for (int h = 0; h < 20; ++h) {
                const float cx = b.X + K::kHeartX + K::kHeartStep * float(h % 10), cy = b.Y + rows[h < 10 ? 0 : 1];
                d->AddCircleFilled(P(cx - 2.5f, cy - 1.5f), 3.6f * k, red);
                d->AddCircleFilled(P(cx + 2.5f, cy - 1.5f), 3.6f * k, red);
                d->AddTriangleFilled(P(cx - 6, cy), P(cx + 6, cy), P(cx, cy + 6), red);
            }
            const float ky = b.Y + (low ? K::kKeysLow : K::kKeys);
            for (int key = 0; key < 3; ++key) {
                const float kx = b.X + K::kHeartX + K::kKeyStep * float(key);
                d->AddRectFilled(P(kx - 4, ky - 5), P(kx + 4, ky + 5), A(IM_COL32(200, 200, 210, 255)), 2 * k);
            }
            break;
        }
        case HudPiece::Energy: {
            using K = HudPartPlaces;
            const float cx = b.X + K::kGaugeX, cy = b.Y + K::kGaugeY;
            d->AddRectFilled(P(cx - 11, cy - 42), P(cx + 11, cy + 40), A(IM_COL32(120, 64, 28, 255)), 8 * k);
            d->AddRectFilled(P(cx - 6, cy - 36), P(cx + 6, cy + 34), A(IM_COL32(170, 80, 220, 255)), 5 * k);
            break;
        }
        case HudPiece::Rupees:
            d->AddRectFilled(P(b.X, b.Y + 3), P(b.X + 58, b.Y + 20), A(wood), 3 * k);
            d->AddCircleFilled(P(b.X + 7, b.Y + 10.5f), 5 * k, A(IM_COL32(60, 200, 90, 255)));
            for (int g = 0; g < 4; ++g)
                d->AddRectFilled(P(b.X + 15 + 10.5f * float(g), b.Y + 5), P(b.X + 23 + 10.5f * float(g), b.Y + 16),
                                 A(IM_COL32(240, 236, 220, 255)), 1.5f * k);
            d->AddCircleFilled(P(b.X + 73, b.Y + 10.5f), 10 * k, A(wood));
            d->AddCircle(P(b.X + 73, b.Y + 10.5f), 10 * k, A(gold), 0, 1.5f);
            break;
        case HudPiece::Buttons: {
            using K = HudPartPlaces;
            for (const float* c : {K::kX, K::kY, K::kB}) {
                d->AddCircleFilled(P(b.X + c[0], b.Y + c[1]), 15 * k, A(wood));
                d->AddCircle(P(b.X + c[0], b.Y + c[1]), 15 * k, A(gold), 0, 2.0f);
            }
            d->AddCircleFilled(P(b.X + K::kA[0], b.Y + K::kA[1]), 12 * k, A(IM_COL32(48, 30, 18, 230)));
            d->AddCircle(P(b.X + K::kA[0], b.Y + K::kA[1]), 12 * k, A(gold), 0, 1.5f);
            const ImVec2 ts = ImGui::CalcTextSize("A");
            const ImVec2 ac = P(b.X + K::kA[0], b.Y + K::kA[1]);
            d->AddText(ImVec2(ac.x - ts.x / 2, ac.y - ts.y / 2), A(IM_COL32(255, 255, 255, 255)), "A");
            break;
        }
        case HudPiece::Minimap:
            d->AddRectFilled(P(b.X + 2, b.Y + 10), P(b.X + b.W - 2, b.Y + b.H - 2), A(IM_COL32(214, 190, 128, 235)),
                             4 * k);
            d->AddRect(P(b.X + 2, b.Y + 10), P(b.X + b.W - 2, b.Y + b.H - 2), A(gold), 4 * k, 0, 2.0f);
            d->AddLine(P(b.X + 12, b.Y + 40), P(b.X + b.W - 14, b.Y + 30), A(IM_COL32(80, 130, 200, 255)), 2.0f);
            d->AddCircleFilled(P(b.X + b.W / 2, b.Y + b.H / 2 + 5), 3 * k, A(IM_COL32(40, 150, 60, 255)));
            break;
        }
    }
    d->AddRect(P(0, 0), P(400, 240), IM_COL32(255, 255, 255, 120), 0, 0, 1.0f);
    // Under it, what it shows.
    d->AddText(ImVec2(o.x, o.y + height + 2), ImGui::GetColorU32(kDim),
               "Preview: each piece at its largest; the outline is the message window");
}

void Menu::DrawFilters(const Status& status) {
    Heading("Screen filters");
    if (!status.Vulkan) Help("These need Vulkan: with the software renderer the picture is drawn without them.");
    const float font = ImGui::GetFontSize();
    const bool table = ImGui::BeginTable("##filters", 2, ImGuiTableFlags_SizingFixedFit);
    if (table) {
        ImGui::TableSetupColumn("settings", ImGuiTableColumnFlags_WidthFixed, font * 16.5f);
        ImGui::TableSetupColumn("preview", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
    }
    // The settings.
    auto combo = [&](const char* label, int* value, const char* const* items, int count) {
        ImGui::SetNextItemWidth(font * 7.5f);
        bool changed = false;
        if (ImGui::BeginCombo(label, items[std::clamp(*value, 0, count - 1)])) {
            for (int i = 0; i < count; ++i)
                if (ImGui::Selectable(items[i], *value == i)) *value = i, changed = true;
            ImGui::EndCombo();
        }
        return changed;
    };
    const auto& presets = LookPresets();
    const int match = MatchingLookPreset(mSettings);
    ImGui::SetNextItemWidth(font * 7.5f);
    if (ImGui::BeginCombo("Preset", match >= 0 ? presets[size_t(match)].Name : "Your own")) {
        for (int i = 0; i < int(presets.size()); ++i)
            if (ImGui::Selectable(presets[size_t(i)].Name, match == i)) {
                ApplyLookPreset(mSettings, i);
                Changed();
            }
        ImGui::EndCombo();
    }
    ImGui::Spacing();
    static const char* const kLooks[] = {"Off", "Scanlines", "LCD grid", "CRT"};
    if (combo("Screen look", &mSettings.ScreenLook, kLooks, 4)) Changed();
    ImGui::BeginDisabled(mSettings.ScreenLook == 0);
    ImGui::SetNextItemWidth(font * 7.5f);
    if (ImGui::SliderInt("Strength", &mSettings.LookStrength, 25, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp))
        Changed();
    ImGui::EndDisabled();
    static const char* const kColours[] = {"As drawn", "3DS screen"};
    if (combo("Colours", &mSettings.ScreenColours, kColours, 2)) Changed();
    static const char* const kGlow[] = {"Off", "Soft", "Strong"};
    if (combo("Glow", &mSettings.Glow, kGlow, 3)) Changed();
    ImGui::Spacing();
    if (ImGui::Checkbox("Original 3DS sharpness", &mSettings.Sharp3ds)) Changed();
    ImGui::BeginDisabled(mSettings.Sharp3ds);
    if (ImGui::Checkbox("Smooth jagged edges", &mSettings.Fxaa)) Changed();
    ImGui::EndDisabled();

    // The before/after picture: the filter pass draws it into this box.
    if (table) ImGui::TableNextColumn();
    const float w = std::max(font * 8.0f, std::min(ImGui::GetContentRegionAvail().x, font * 17.0f));
    const float h = std::round(w * 0.6f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy({w, h});
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool active = ScreenFilterOf(mSettings).Active();
    if (active && status.Vulkan) {
        const ImVec2 clipMin = dl->GetClipRectMin(), clipMax = dl->GetClipRectMax();
        mFilterPreview = {std::round(pos.x), std::round(pos.y), std::round(w), h, clipMin.x, clipMin.y, clipMax.x,
                          clipMax.y};
    } else {
        dl->AddRectFilled(pos, {pos.x + w, pos.y + h}, IM_COL32(20, 22, 26, 255));
        const char* text = status.Vulkan ? "Choose a look to compare it here." : "Needs Vulkan.";
        const ImVec2 ts = ImGui::CalcTextSize(text, nullptr, false, w - font);
        dl->AddText(nullptr, 0.0f, {pos.x + (w - ts.x) * 0.5f, pos.y + (h - ts.y) * 0.5f},
                    ImGui::GetColorU32(kDim), text, nullptr, w - font);
    }
    dl->AddRect({pos.x - 1, pos.y - 1}, {pos.x + w + 1, pos.y + h + 1}, ImGui::GetColorU32(kDim));
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextUnformatted("As drawn");
    ImGui::SameLine(0.0f, std::max(ImGui::GetStyle().ItemSpacing.x,
                                   w - ImGui::CalcTextSize("As drawn").x - ImGui::CalcTextSize("Filtered").x));
    ImGui::TextUnformatted("Filtered");
    ImGui::PopStyleColor();
    if (table) ImGui::EndTable();

    ImGui::Spacing();
    Help("The preview enlarges the middle of the picture; the game behind the menu changes too as you choose.");
    Help("Scanlines: dark lines between the 3DS's pixel rows. LCD grid: the gaps between the pixels of the "
         "3DS's screen. CRT: an old TV's rows, its red, green and blue stripes and darker corners. The lines "
         "follow the 3DS's pixels, so they show best in a large window or full screen, and fade out in a "
         "small one. They cover the HUD and this menu too.");
    Help("3DS screen colours: the paler, slightly cool colours of the 3DS's own screen. Glow: bright parts "
         "spread a little light around them.");
    Help("Original 3DS sharpness draws the 3D at the 3DS's own 400 x 240 and enlarges it with crisp, square "
         "pixels; while it's on it replaces the 3D resolution (Graphics page), on both halves of the preview. "
         "Smooth jagged edges (FXAA) softens stair-stepped edges when the 3D is drawn at the screen's "
         "resolution or higher.");
}

void Menu::ScanTexturePack() {
    mPack = {};
    mPack.Scanned = true;
    const fs::path dir = TexturePackDir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        auto ext = it->path().extension().string();
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (it->is_regular_file(ec) && (ext == ".png" || ext == ".dds")) ++mPack.Files;
    }
    std::ifstream in(dir / "pack.json");
    if (in) {
        auto j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_object()) {
            mPack.Name = j.value("name", "");
            mPack.Author = j.value("author", "");
            mPack.Description = j.value("description", "");
        }
    }
}

void Menu::DrawTexturePacks() {
    if (!mPack.Scanned) ScanTexturePack();
    Heading("Texture packs");
    if (Check("Use texture packs", &mSettings.CustomTextures,
              "Replaces the game's textures with the images in the folder below as they're used "
              "(upscaled textures, retextures). Azahar/Citra packs for the USA version work as they are."))
        Changed();
    ImGui::TextUnformatted("Folder:");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, kGold);
    ImGui::TextWrapped("%s", PathText(TexturePackDir()).c_str());
    ImGui::PopStyleColor();
    if (ImGui::Button("Open the folder")) OpenFolder(TexturePackDir());
    ImGui::SameLine();
    if (ImGui::Button("Look again")) ScanTexturePack();
    ImGui::Spacing();
    if (mPack.Files == 0) {
        Help("No textures in it yet. Unpack a pack so its .png (or .dds) files and pack.json are in this "
             "folder (subfolders are fine), then restart the game.");
    } else {
        ImGui::Text("%zu texture files", mPack.Files);
        if (!mPack.Name.empty() || !mPack.Author.empty())
            ImGui::Text("%s%s%s", mPack.Name.c_str(), mPack.Author.empty() ? "" : "  by ", mPack.Author.c_str());
        if (!mPack.Description.empty()) Help(mPack.Description.c_str());
        Help("Changes to the folder are picked up when the game starts.");
    }

    Heading("Making packs");
    if (Check("Dump textures (next start)", &mSettings.DumpTextures,
              "Writes every texture the game uses, as PNG, so they can be upscaled or redrawn. Name the "
              "edited files as they were dumped and put them in the pack folder."))
        Changed();
    ImGui::TextUnformatted("Dumps go to:");
    ImGui::SameLine();
    ImGui::TextWrapped("%s", PathText(TextureDumpDir()).c_str());
    if (ImGui::Button("Open the dump folder")) OpenFolder(TextureDumpDir());
}

void Menu::DrawAudio() {
    Heading("Sound");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderInt("Volume", &mSettings.Volume, 0, 100, "%d%%")) Changed();
    ImGui::Spacing();
    if (Check("Mute", &mSettings.Mute)) Changed();
}

void Menu::DrawControls(const Status& status) {
    Heading("Touch screen");
    Help("Everything the game does by touch works without a touch screen:\n"
         "- Mouse: click anything drawn from the touch screen.\n"
         "- Controller: move the right stick to bring up the touch screen with a pointer; the Touch button "
         "touches (hold it to drag a pin onto the map). The pointer goes away after a few seconds.\n"
         "- Shortcuts below open the Items and Gear menus (press again to close), ring Irene's bell and "
         "zoom the map in one press. Select also opens the Items menu.\n"
         "- Show touch screen (Tab, right stick click) brings the whole touch screen up beside the picture.");
    ImGui::Spacing();
    if (status.HaveController) ImGui::Text("Controller: %s", status.ControllerName.c_str());
    else Help("No controller connected.");

    auto rows = [&](const char* title, int first, int last) {
        Heading(title);
        const float col = ImGui::GetFontSize() * 9.5f;
        if (!ImGui::BeginTable(title, 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) return;
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Keyboard", ImGuiTableColumnFlags_WidthFixed, col);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthFixed, col);
        ImGui::TableHeadersRow();
        for (int i = first; i <= last; ++i) {
            const auto a = static_cast<Action>(i);
            auto& b = mSettings.Input[i];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(ActionLabel(a));
            if (*ActionHelp(a) && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ActionHelp(a));
            ImGui::TableNextColumn();
            std::string keys;
            for (int k : b.Keys) keys += (keys.empty() ? "" : ", ") + KeyName(k);
            if (ImGui::Button(keys.empty() ? "-##k" : (keys + "##k").c_str(), {-FLT_MIN, 0})) {
                mCapture.Action = i;
                mCapture.Pad = false;
                ImGui::OpenPopup("Press a key");
            }
            ImGui::TableNextColumn();
            std::string pads;
            for (const auto& p : b.Pad) pads += (pads.empty() ? "" : ", ") + PadName(p);
            if (ImGui::Button(pads.empty() ? "-##p" : (pads + "##p").c_str(), {-FLT_MIN, 0})) {
                mCapture.Action = i;
                mCapture.Pad = true;
                ImGui::OpenPopup("Press a key");
            }
            // The popup belongs to the page so it opens over it.
            if (mCapture.Action == i) DrawCapturePopup();
            ImGui::PopID();
        }
        ImGui::EndTable();
    };
    rows("Touch screen shortcuts", int(Action::TouchScreen), int(Action::MapZoom));
    rows("3DS buttons", int(Action::A), int(Action::DRight));
    Help("The Circle Pad is the left stick on controllers; on the keyboard it's these keys:");
    rows("Circle Pad (keyboard)", int(Action::PadUp), int(Action::PadRight));
    rows("##walk", int(Action::Walk), int(Action::Walk));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderInt("Walking speed", &mSettings.WalkSpeed, 20, 90, "%d%%")) Changed();
    rows("The port", int(Action::Menu), int(Action::Menu));
    rows("##port2", int(Action::NextLayout), int(Action::QuickLoad));
    Heading("Controller");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    float dead = mSettings.StickDeadZone * 100;
    if (ImGui::SliderFloat("Stick dead zone", &dead, 5, 40, "%.0f%%")) {
        mSettings.StickDeadZone = dead / 100;
        Changed();
    }
    Help("How far the left stick moves before Link does. Raise it if Link creeps on his own.");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderInt("Trigger press point", &mSettings.TriggerPoint, 10, 90, "%d%%")) Changed();
    Help("How far a trigger (LT, RT) is pressed before it counts.");
    if (Check("Your buttons in the game's text (next start)", &mSettings.GameTextIcons,
              "The A, B, X, Y, L and R icons in the game's messages show the controller plugged in at "
              "start (its letters, or PlayStation's marks) or your keys. Off: the 3DS's buttons."))
        Changed();
    if (Check("Hide the mouse pointer while playing with a controller", &mSettings.HideCursor,
              "It comes back as soon as the mouse moves."))
        Changed();
    ImGui::Spacing();
    if (ImGui::Button("Reset all controls")) {
        mSettings.Input = DefaultBindings();
        Changed();
        Notify("Controls reset");
    }
}

void Menu::DrawCapturePopup() {
    if (mCapture.Action < 0) return;
    if (ImGui::BeginPopupModal("Press a key", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav)) {
        const auto a = static_cast<Action>(mCapture.Action);
        ImGui::Text("%s", ActionLabel(a));
        ImGui::Spacing();
        ImGui::TextUnformatted(mCapture.Pad ? "Press a controller button or trigger." : "Press a key.");
        Help("Delete clears it, Esc cancels.");
        if (mCapture.Action < 0) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void Menu::DrawAbout(const Status& status) {
    Heading("The Legend of Zelda: A Link Between Worlds, PC port");
#ifdef ALBW_VERSION
#ifdef ALBW_TEST_HOOKS
    ImGui::Text("Version %s (TEST BUILD: not for release)", ALBW_VERSION);
#else
    ImGui::Text("Version %s", ALBW_VERSION);
#endif
#endif
    Help("A native recompilation of the 3DS game, played from your own dump of the cartridge. "
         "No game data is included with the port.");
    ImGui::Spacing();
    ImGui::Text("Graphics: %s", status.Vulkan ? (status.GpuName.empty() ? std::string("Vulkan") : "Vulkan, " + status.GpuName).c_str()
                                              : "software renderer");
    ImGui::Spacing();
    DrawUpdates();
    Heading("Problems");
    Help("Each start writes a log (the newest 10 are kept). A bug report needs the one from the session "
         "where it happened.");
    if (!mLogFolder.empty() && ImGui::Button("Open the logs folder")) OpenFolder(mLogFolder);
    if (!mLogFile.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Copy this session's log")) {
            std::ifstream in(mLogFile, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            std::string log = text.str();
            // The user name in paths stays out of a public report: the home
            // folder becomes ~ (both slash styles, and Wine's Z: form).
            std::string home;
            if (const char* h = std::getenv("USERPROFILE")) home = h;
            else if (const char* h2 = std::getenv("HOME")) home = h2;
            if (home.size() > 3) {
                for (std::string from : {home, std::string("Z:") + home}) {
                    for (int pass = 0; pass < 2; ++pass) {
                        if (pass == 1) std::replace(from.begin(), from.end(), '/', '\\');
                        for (size_t at = log.find(from); at != std::string::npos; at = log.find(from, at + 1))
                            log.replace(at, from.size(), "~");
                    }
                }
            }
            // Issues take long text, but keep the paste to its last 60 KB,
            // from the start of a line.
            std::string tail = log;
            if (tail.size() > 60000) {
                tail = tail.substr(tail.size() - 60000);
                const size_t line = tail.find('\n');
                if (line != std::string::npos) tail = tail.substr(line + 1);
            }
            Notify(SDL_SetClipboardText(tail.c_str()) == 0 ? "Log copied: paste it into your report"
                                                            : "Couldn't copy the log");
        }
    }
    Heading("Thanks");
    Help("Azahar and Citra (GPL-2.0-or-later): the 3DS graphics core and texture packs.\n"
         "Dear ImGui (MIT): this menu.  SDL2 (zlib): window, controllers and sound.\n"
         "Roboto (Apache-2.0): the menu's font.\n"
         "The port is free software under the GPL-3.0; see the licence files next to the program.");
}

void Menu::DrawUpdates() {
    Heading("Updates");
    if (!mUpdatesNote.empty()) Help(mUpdatesNote.c_str());
    if (!mUpdater) return;
    Updater& u = *mUpdater;
    const float w = ImGui::GetFontSize() * 11;
    using State = Updater::State;
    switch (u.GetState()) {
    case State::Idle:
        if (ImGui::Button("Check for updates", {w, 0})) u.Check();
        break;
    case State::Checking:
        ImGui::TextUnformatted("Checking...");
        break;
    case State::UpToDate:
        ImGui::TextUnformatted("You have the latest version.");
        if (ImGui::Button("Check again", {w, 0})) u.Check();
        break;
    case State::Available:
    case State::Failed: {
        if (u.GetState() == State::Failed) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.42f, 1));
            ImGui::TextWrapped("%s", u.Error().c_str());
            ImGui::PopStyleColor();
        }
        if (u.CanInstall()) {
            ImGui::Text("Version %s is available.", u.Latest().c_str());
            if (ImGui::Button("Download and install", {w, 0})) u.Install();
            std::string help = "Replaces the program's files; your saves, settings, save states and texture "
                               "packs stay as they are.";
            if (const uint64_t mb = (u.DownloadSize() + 500000) / 1000000) help += " About " + std::to_string(mb) + " MB.";
            Help(help.c_str());
            const std::string notes = u.Notes();
            if (!notes.empty()) {
                ImGui::Spacing();
                ImGui::BeginChild("notes", {0, ImGui::GetFontSize() * 9}, ImGuiChildFlags_Borders);
                ImGui::TextWrapped("%s", notes.c_str());
                ImGui::EndChild();
            }
        } else if (ImGui::Button("Try again", {w, 0})) {
            u.Check();
        }
        if (ImGui::Button("Open the Releases page", {w, 0})) SDL_OpenURL(u.ReleasesPage().c_str());
        break;
    }
    case State::ReleasesOnly:
        ImGui::Text("Version %s is out.", u.Latest().c_str());
        ImGui::TextWrapped("%s Get it from the Releases page.", u.Error().c_str());
        if (ImGui::Button("Open the Releases page", {w, 0})) SDL_OpenURL(u.ReleasesPage().c_str());
        break;
    case State::Downloading: {
        ImGui::Text("Downloading version %s...", u.Latest().c_str());
        ImGui::ProgressBar(u.Progress(), {w * 1.5f, 0});
        break;
    }
    case State::Ready:
        ImGui::Text("Version %s is installed.", u.Latest().c_str());
        Help("Restart to use it. Save in the game first: progress since the last save is lost.");
        if (ImGui::Button("Restart now", {w, 0})) {
            if (u.Relaunch() && mHooks.Quit) mHooks.Quit();
            else Notify("Couldn't start the new version: start albw.exe again yourself");
        }
        break;
    }
    ImGui::Spacing();
    if (Check("Check for updates when the game starts", &mSettings.CheckForUpdates)) Changed();
}

}  // namespace albw
