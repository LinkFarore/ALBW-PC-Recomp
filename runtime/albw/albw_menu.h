// The in-game menu (Dear ImGui): display, graphics, HUD, texture packs,
// audio, controls and save states, opened with Esc, the controller's Guide
// button or Back+Start.  Also draws the small notices (FPS, "State saved").
#pragma once

#include "albw_settings.h"

#include <SDL.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct ImFont;

namespace albw {

class Updater;

class Menu {
public:
    struct Hooks {
        // A setting changed: apply it now (the menu saves the file itself).
        std::function<void()> Apply;
        // Save states: "" or an error.
        std::function<std::string(int slot)> SaveState;
        std::function<std::string(int slot)> LoadState;
        std::function<bool(int slot)> StateExists;
        std::function<void()> Quit;
    };
    struct Status {
        bool Vulkan = true;
        std::string GpuName;
        double Fps = 0;
        bool HaveController = false;
        std::string ControllerName;
        int RenderScale = 0;              // the 3D resolution in use, x 400x240
        int DrawWidth = 0, DrawHeight = 0;  // the window's pixels
    };

    Menu(Settings& settings, std::filesystem::path settingsPath, std::filesystem::path baseDir, Hooks hooks);

    // Sets up ImGui for `window` (context, style, font).  Call once.
    void Init(SDL_Window* window);
    void Shutdown();

    bool IsOpen() const { return mOpen; }
    void SetOpen(bool open);
    void Toggle() { SetOpen(!mOpen); }
    void SetPage(int page) { mPage = page; }
    // A setting changed outside the menu (the window was resized): saved
    // with the menu's next save.
    void MarkDirty() { mDirty = true; }
    // Rebinding takes the next key or controller button; true when the
    // event was used up by that (the game and ImGui shouldn't see it).
    bool ProcessEvent(const SDL_Event& ev);
    bool Capturing() const { return mCapture.Action >= 0; }

    // A short notice in the corner ("Layout: stacked").
    void Notify(std::string text);
    // The About page's update section uses this (optional).
    void SetUpdater(Updater* updater) { mUpdater = updater; }
    // Shown in place of the update section when something else updates the game.
    void SetUpdatesNote(std::string note) { mUpdatesNote = std::move(note); }
    // The graphics cards to choose from (Vulkan device names), and the one in use.
    void SetGpus(std::vector<std::string> names) { mGpus = std::move(names); }
    // The folder of the session logs (the About page opens it) and the log in use.
    void SetLogs(std::filesystem::path folder, std::filesystem::path current) {
        mLogFolder = std::move(folder);
        mLogFile = std::move(current);
    }
    // Builds this frame's UI (between ImGui::NewFrame and ImGui::Render).
    void Draw(const Status& status);
    // Where the Filters page wants its before/after picture this frame, in
    // ImGui's coordinates (W 0: nowhere), and the part of it in view.
    struct Rect {
        float X = 0, Y = 0, W = 0, H = 0;
        float ClipX0 = 0, ClipY0 = 0, ClipX1 = 0, ClipY1 = 0;
    };
    Rect FilterPreviewRect() const { return mFilterPreview; }

    // The texture pack folder (load/textures/00040000000EC300).
    std::filesystem::path TexturePackDir() const;
    std::filesystem::path TextureDumpDir() const;

private:
    void Save();
    void Changed() {
        mDirty = true;
        if (mHooks.Apply) mHooks.Apply();
    }
    void DrawGame();
    void DrawDisplay(const Status& status);
    void DrawGraphics(const Status& status);
    void DrawHud();
    void DrawHudPreview(const HudProfile& profile, const HudPlacement& place, float width);
    void DrawFilters(const Status& status);
    void DrawTexturePacks();
    void DrawAudio();
    void DrawControls(const Status& status);
    void DrawAbout(const Status& status);
    void DrawUpdates();
    void DrawCapturePopup();
    void ScanTexturePack();

    Rect mFilterPreview;
    Settings& mSettings;
    std::filesystem::path mSettingsPath, mBaseDir;
    Hooks mHooks;
    SDL_Window* mWindow = nullptr;
    bool mOpen = false, mDirty = false, mFocusFirst = false;
    int mPage = 0;
    struct {
        int Action = -1;
        bool Pad = false;  // waiting for a controller button (else a key)
    } mCapture;
    std::string mNotice;
    double mNoticeUntil = 0;
    std::string mStateMessage;
    Updater* mUpdater = nullptr;
    std::vector<std::string> mGpus;
    std::string mUpdatesNote;
    char mHudName[32] = {};  // "Save as" on the HUD page
    std::filesystem::path mLogFolder, mLogFile;
    // Texture pack scan (when the page is opened).
    struct {
        bool Scanned = false;
        size_t Files = 0;
        std::string Name, Author, Description;
    } mPack;
};

}  // namespace albw
