// The player's settings: what the menu shows, saved as albw-settings.json
// next to the program.
#pragma once

#include "albw_hud_profile.h"

#include "albw_input.h"
#include "albw_layout.h"

#include <filesystem>
#include <string>
#include <vector>

namespace albw {

struct Settings {
    // Display
    LayoutKind Layout = LayoutKind::Single;
    bool Fullscreen = false;
    // The 3D view's shape: 0 the 3DS's 5:3, 1 16:9, 2 16:10 (Steam Deck),
    // 3 the window's own (between 16:10 and 16:9).
    int Aspect = 1;
    bool Widescreen() const { return Aspect != 0; }
    // Windowed: the window's size (kept as the player resizes it).
    int WindowWidth = 1280, WindowHeight = 720;
    // Fullscreen: 0x0 is borderless at the desktop's resolution; otherwise an
    // exclusive display mode (refresh 0: the mode's default).
    int FullscreenWidth = 0, FullscreenHeight = 0, FullscreenRefresh = 0;
    bool Vsync = true;
    bool SmoothScaling = true;  // linear filtering when the picture is scaled to the window
    bool Enhance = false;       // the optional contrast/colour look
    // Picture settings (the whole picture; albw_gpu::ScreenLayout::Picture).
    float Brightness = 0, Contrast = 1, Saturation = 1, Gamma = 1;
    int ColorFilter = 0;  // 0 off, 1 red-weak, 2 green-weak, 3 blue-weak
    bool Fxaa = false;
    // Screen filters (the Filters page; Vulkan): a look over the whole window
    // (0 off, 1 scanlines, 2 LCD grid, 3 CRT) at LookStrength percent
    // (25-100), the 3DS screen's colours (ScreenColours 1), a glow (0 off,
    // 1 soft, 2 strong), and Original 3DS sharpness: the 3D drawn at the 3DS's
    // own 400x240 and enlarged with crisp pixels (replaces the 3D resolution).
    int ScreenLook = 0;
    int LookStrength = 75;
    int ScreenColours = 0;
    int Glow = 0;
    bool Sharp3ds = false;
    // 3D rendering resolution: matched to the picture's size on screen (the
    // smallest whole multiple of the 3DS's 400x240 that covers it, scaled down
    // to fit), or a fixed multiple.
    bool AutoResolution = true;
    int ResolutionScale = 3;    // fixed: x the 3DS's
    int TextFont = 0;           // 0 the game's letters, 1 RocknRoll One, 2 Reggae One (next start)
    int TextureFilter = 0;      // Azahar's texture filters: 0 none, 1 Anime4K, 2 bicubic, 3 ScaleForce, 4 xBRZ, 5 MMPX
    bool AsyncShaders = false;  // compile in the background (may flash the touch screen while compiling)
    // The graphics card (Vulkan device name); empty: pick one (a dedicated
    // card before a built-in one). Next start.
    std::string Gpu;

    // HUD (single-screen layout)
    bool ShowMinimap = true;
    float MinimapOpacity = 0.92f;
    float MinimapScale = 1.0f;
    // Where each HUD piece sits (albw_hud_profile.h): the profile in use
    // (a preset or the player's own) and the player's saved ones.
    HudProfile Hud = HudPresets().front();
    std::vector<HudProfile> SavedHuds;
    // Each piece of the HUD can be hidden (an OLED screen, a cleaner picture).
    bool ShowHearts = true;   // the game's hearts (next start)
    bool ShowEnergy = true;   // the game's purple energy gauge (next start)
    bool ShowRupees = true;   // the rupee counter (and Irene's bell beside it)
    bool ShowButtons = true;  // the X / Y / B items

    // Texture packs (load/textures/00040000000EC300/ next to the program)
    bool CustomTextures = true;
    bool DumpTextures = false;  // writes every texture to dump/textures/ (next start)

    // Audio
    int Volume = 100;  // percent
    bool Mute = false;

    // Behaviour
    bool PauseInMenu = true;
    // Start in the field opens the port's pause menu (albw_pause.h); off, the
    // game's own pause (Continue / Quit).
    bool PortPauseMenu = true;
    // The 3DS earns Play Coins (for Hint Ghosts) as you walk with it; a PC
    // can't, so the coins are kept full (300) instead.
    bool FullPlayCoins = true;
    std::string Language = "en";  // the game's text: en, fr or es (next start)
    bool CheckForUpdates = true;  // ask GitHub for a newer release when the game starts
    bool ShowFps = false;

    InputBindings Input = DefaultBindings();
    float StickDeadZone = 0.15f;  // the left stick's dead zone (0.05-0.40)
    int TriggerPoint = 50;        // how far a trigger is pressed to count, in percent
    int WalkSpeed = 50;           // the Walk key's Circle Pad, in percent
    bool GameTextIcons = true;    // the game's button icons drawn as the player's buttons (next start)
    bool HideCursor = true;       // hide the mouse pointer while a controller is in use
    bool PauseUnfocused = false;  // pause the game while the window isn't in front
    bool MuteUnfocused = false;   // silence it while the window isn't in front
};

// The Filters page's one-click looks (they set the look, its strength, the
// colours, the glow and the sharpness; edge smoothing is left as it is).
struct LookPreset {
    const char* Name;
    int Look, Strength, Colours, Glow;
    bool Sharp;
};
const std::vector<LookPreset>& LookPresets();
int MatchingLookPreset(const Settings& s);  // -1: none (the player's own mix)
void ApplyLookPreset(Settings& s, int index);
// The screen filters for the presenter (albw_gpu::ScreenFilter).
albw_gpu::ScreenFilter ScreenFilterOf(const Settings& s);

std::filesystem::path SettingsPath(const std::filesystem::path& baseDir);
Settings LoadSettings(const std::filesystem::path& path);  // defaults for anything missing
bool SaveSettings(const Settings& s, const std::filesystem::path& path);

// Command-line options are for one run: `before` is what was loaded, `after`
// what the options made of it.  From then on SaveSettings writes the loaded
// values for anything the options changed, unless the player changes it
// during the run (in the menu, or with F1 / F2 / F11): NoteSettings, called
// every frame, sees that, even if it's changed back again later.
void SetCommandLineOverrides(const Settings& before, const Settings& after);
void NoteSettings(const Settings& live);

}  // namespace albw
