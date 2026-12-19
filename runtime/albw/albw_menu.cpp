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
#include <fstream>

namespace albw {

namespace {

namespace fs = std::filesystem;

#include "menu_font.inc"  // kMenuFont: Roboto Medium (Apache-2.0), embedded at build time

constexpr float kFontPixels = 32.0f;  // the atlas size; the UI scales it to the window

enum Page { kGame, kDisplay, kGraphics, kHud, kTextures, kAudio, kControls, kAbout, kPageCount };
constexpr const char* kPageNames[kPageCount] = {"Game",          "Display", "Graphics", "HUD",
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

    if (Check("Widescreen (16:9)", &mSettings.Widescreen,
              "The 3D view is widened to 16:9: you see more at the sides instead of black bars. The game's own "
              "hearts and text are stretched a little (7%). Off: the 3DS's 5:3."))
        Changed();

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
    if (Check("Compile shaders in the background (next start)", &mSettings.AsyncShaders,
              "Smoother the first time an effect appears, but while a shader compiles that effect is "
              "missing for a moment and the touch screen can flash through. Off is recommended."))
        Changed();
}

void Menu::DrawHud() {
    Heading("Single-screen HUD");
    if (Check("Minimap", &mSettings.ShowMinimap, "The touch screen's map, bottom-right.")) Changed();
    ImGui::BeginDisabled(!mSettings.ShowMinimap);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    if (ImGui::SliderFloat("Minimap size", &mSettings.MinimapScale, 0.6f, 1.6f, "%.2fx")) Changed();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
    float opacity = mSettings.MinimapOpacity * 100;
    if (ImGui::SliderFloat("Minimap opacity", &opacity, 20, 100, "%.0f%%")) {
        mSettings.MinimapOpacity = opacity / 100;
        Changed();
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    if (Check("Original top-screen HUD (next start)", &mSettings.OriginalHud,
              "Keeps the hearts and the A prompt where the 3DS has them instead of moving them for the "
              "single-screen HUD. A save state made with the other choice brings its hearts back with "
              "it, so the rupees may cover them until the game is started again."))
        Changed();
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
    rows("The port", int(Action::Menu), int(Action::Menu));
    rows("##port2", int(Action::NextLayout), int(Action::QuickLoad));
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
    Heading("Thanks");
    Help("Azahar and Citra (GPL-2.0-or-later): the 3DS graphics core and texture packs.\n"
         "Dear ImGui (MIT): this menu.  SDL2 (zlib): window, controllers and sound.\n"
         "Roboto (Apache-2.0): the menu's font.\n"
         "The port is free software under the GPL-3.0; see the licence files next to the program.");
}

void Menu::DrawUpdates() {
    Heading("Updates");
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
