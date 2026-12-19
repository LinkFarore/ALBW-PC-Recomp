// The player's settings: what the menu shows, saved as albw-settings.json
// next to the program.
#pragma once

#include "albw_input.h"
#include "albw_layout.h"

#include <filesystem>
#include <string>

namespace albw {

struct Settings {
    // Display
    LayoutKind Layout = LayoutKind::Single;
    bool Fullscreen = false;
    bool Widescreen = true;  // 16:9 3D view (the cameras see more at the sides)
    // Windowed: the window's size (kept as the player resizes it).
    int WindowWidth = 1280, WindowHeight = 720;
    // Fullscreen: 0x0 is borderless at the desktop's resolution; otherwise an
    // exclusive display mode (refresh 0: the mode's default).
    int FullscreenWidth = 0, FullscreenHeight = 0, FullscreenRefresh = 0;
    bool Vsync = true;
    bool SmoothScaling = true;  // linear filtering when the picture is scaled to the window
    bool Enhance = false;       // the optional contrast/colour look
    // 3D rendering resolution: matched to the picture's size on screen (the
    // smallest whole multiple of the 3DS's 400x240 that covers it, scaled down
    // to fit), or a fixed multiple.
    bool AutoResolution = true;
    int ResolutionScale = 3;    // fixed: x the 3DS's
    int TextFont = 0;           // 0 the game's letters, 1 RocknRoll One, 2 Reggae One (next start)
    int TextureFilter = 0;      // Azahar's texture filters: 0 none, 1 Anime4K, 2 bicubic, 3 ScaleForce, 4 xBRZ, 5 MMPX
    bool AsyncShaders = false;  // compile in the background (may flash the touch screen while compiling)

    // HUD (single-screen layout)
    bool ShowMinimap = true;
    float MinimapOpacity = 0.92f;
    float MinimapScale = 1.0f;
    bool OriginalHud = false;  // keep the hearts and A prompt where the 3DS has them (next start)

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
};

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
