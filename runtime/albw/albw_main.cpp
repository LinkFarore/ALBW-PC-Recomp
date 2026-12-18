// albw: the game in a window (SDL2 + Vulkan).
//
//   albw [--data DIR] [--save DIR] [--scale N] [--layout single|stacked|side|top]
//        [--fullscreen] [--software] [--control]
//
// DIR holds the files extracted from the player's own ROM
// (process_manifest.json, code.bin, RomFS image); default: ./data.
// Settings (the menu: Esc, the controller's Guide button or Back+Start) are
// kept in albw-settings.json next to the program; command-line options
// override them for that run.
//
// Default controls (all rebindable in the menu):
//   Circle Pad   WASD            / left stick
//   D-pad        arrow keys      / d-pad
//   A B X Y      K J I U         / A B Y X (Xbox labels: A confirms, B back; 3DS X/Y keep their places)
//   L R          Q E             / LB RB
//   ZL ZR        1 3             / -
//   Start Select Enter Backspace / Start Back
//   Touch        mouse on anything drawn from the touch screen;
//                right stick moves a pointer over the touch screen, RT touches
//   Items, Gear  R, G (taps the touch screen's tabs);  Bell: B / LT
//   Touch screen Tab / right stick click: show the whole touch screen (single-screen layout)
//   Menu Esc / Guide / Back+Start, F1 cycle layout, F2 enhanced look, F11 fullscreen,
//   F5 / F8 quick save / load state
#include "albw_control.h"
#include "albw_utf8.h"
#include "albw_crashlog.h"
#include "albw_update.h"
#include "albw_selftest.h"
#include "albw_context.h"
#include "albw_input.h"
#include "albw_keyboard.h"
#include "albw_layout.h"
#include "albw_menu.h"
#include "albw_rom.h"
#include "albw_session.h"
#include "albw_settings.h"
#include "albw_touch.h"
#include "albw_pause.h"
#include "albw_widescreen.h"

#include <SDL.h>
#include <SDL_syswm.h>
#include <SDL_vulkan.h>
#include <imgui.h>
#include <imgui_impl_sdl2.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <vector>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>  // CommandLineToArgvW
#endif

#ifndef ALBW_VERSION
#define ALBW_VERSION "dev"
#endif

namespace {

namespace fs = std::filesystem;

// The game writes over every save file, without a word, when it finds one
// missing or damaged: on a PC that's an import without SaveCommon.bin, or a
// bad copy. So each start whose save folder differs from the last backup
// copies it to save-backups/<date-time>/ (the newest 10 are kept; they're a
// few KB each). Returns the new backup's folder, or an empty path.
fs::path BackUpSaves(const fs::path& saveDir) {
    std::error_code ec;
    if (!fs::is_directory(saveDir, ec) || fs::is_empty(saveDir, ec)) return {};
    auto readAll = [](const fs::path& dir) {
        std::map<std::string, std::string> files;
        std::error_code e;
        for (const auto& entry : fs::directory_iterator(dir, e)) {
            if (!entry.is_regular_file(e)) continue;
            std::ifstream in(entry.path(), std::ios::binary);
            std::ostringstream data;
            data << in.rdbuf();
            files[entry.path().filename().string()] = data.str();
        }
        return files;
    };
    const auto files = readAll(saveDir);
    if (files.empty()) return {};
    const fs::path root = saveDir.parent_path() / "save-backups";
    std::vector<fs::path> backups;
    for (const auto& entry : fs::directory_iterator(root, ec))
        if (entry.is_directory(ec)) backups.push_back(entry.path());
    std::sort(backups.begin(), backups.end());
    if (!backups.empty() && readAll(backups.back()) == files) return {};
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
    const fs::path backup = root / stamp;
    fs::create_directories(backup, ec);
    if (ec) return {};
    for (const auto& [name, data] : files)
        std::ofstream(backup / name, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
    backups.push_back(backup);
    while (backups.size() > 10) {
        fs::remove_all(backups.front(), ec);
        backups.erase(backups.begin());
    }
    return backup;
}
using albw::Action;

albw_gpu::WindowHandle HandleFor(SDL_Window* window) {
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(window, &wm)) throw std::runtime_error(SDL_GetError());
    albw_gpu::WindowHandle h;
    int w = 0, hgt = 0;
    SDL_Vulkan_GetDrawableSize(window, &w, &hgt);
    h.width = static_cast<uint32_t>(w);
    h.height = static_cast<uint32_t>(hgt);
    switch (wm.subsystem) {
#ifdef SDL_VIDEO_DRIVER_WINDOWS
    case SDL_SYSWM_WINDOWS:
        h.kind = albw_gpu::WindowHandle::Kind::Win32;
        h.surface = wm.info.win.window;
        break;
#endif
#ifdef SDL_VIDEO_DRIVER_X11
    case SDL_SYSWM_X11:
        h.kind = albw_gpu::WindowHandle::Kind::X11;
        h.display = wm.info.x11.display;
        h.surface = reinterpret_cast<void*>(wm.info.x11.window);
        break;
#endif
#ifdef SDL_VIDEO_DRIVER_WAYLAND
    case SDL_SYSWM_WAYLAND:
        h.kind = albw_gpu::WindowHandle::Kind::Wayland;
        h.display = wm.info.wl.display;
        h.surface = wm.info.wl.surface;
        break;
#endif
    default: throw std::runtime_error("unsupported window system");
    }
    return h;
}

// The 3DS buttons held, from the actions.
uint32_t GameButtons(const albw::ActionSet& held) {
    static const struct {
        Action A;
        const char* Name;
    } kMap[] = {
        {Action::A, "a"},         {Action::B, "b"},           {Action::X, "x"},          {Action::Y, "y"},
        {Action::L, "l"},         {Action::R, "r"},           {Action::ZL, "zl"},        {Action::ZR, "zr"},
        {Action::Start, "start"}, {Action::Select, "select"}, {Action::DUp, "up"},       {Action::DDown, "down"},
        {Action::DLeft, "left"},  {Action::DRight, "right"},
    };
    uint32_t b = 0;
    for (const auto& m : kMap)
        if (held[int(m.A)]) b |= albw::ButtonBit(m.Name);
    return b;
}

albw::LayoutKind LayoutFromArg(const std::string& v) {
    return v == "top"       ? albw::LayoutKind::TopOnly
           : v == "side"    ? albw::LayoutKind::SideBySide
           : v == "stacked" ? albw::LayoutKind::Stacked
                            : albw::LayoutKind::Single;
}

std::string LayoutTitle(albw::LayoutKind k) {
    switch (k) {
    case albw::LayoutKind::Single: return "Single screen";
    case albw::LayoutKind::Stacked: return "Stacked";
    case albw::LayoutKind::SideBySide: return "Side by side";
    case albw::LayoutKind::TopOnly: return "Top screen only";
    }
    return "";
}

}  // namespace

int main(int argc, char** argv) {
    SDL_SetMainReady();
#ifdef _WIN32
    // Windows hands main() its arguments in the ANSI code page, which loses
    // letters outside it (a dump or save folder named in Cyrillic, Polish,
    // Japanese ...). Take them from the wide command line as UTF-8 instead.
    std::vector<std::string> utf8Args;
    std::vector<char*> utf8Argv;
    {
        int count = 0;
        if (LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
            for (int i = 0; i < count; ++i) {
                const auto u8 = fs::path(wide[i]).u8string();
                utf8Args.emplace_back(u8.begin(), u8.end());
            }
            LocalFree(wide);
            for (auto& arg : utf8Args) utf8Argv.push_back(arg.data());
            utf8Argv.push_back(nullptr);
            argc = count;
            argv = utf8Argv.data();
        }
    }
#endif
    // Paths are relative to the executable's folder, so double-clicking works.
    fs::path baseDir = fs::current_path();
    if (char* base = SDL_GetBasePath()) {
        baseDir = fs::u8path(base);
        if (!baseDir.has_filename()) baseDir = baseDir.parent_path();  // drop the trailing separator
        SDL_free(base);
    }
    const fs::path settingsPath = albw::SettingsPath(baseDir);
    albw::Settings settings = albw::LoadSettings(settingsPath);

    fs::path dataDir = baseDir / "data";
    fs::path romPath;
    albw::SessionOptions options;
    options.SaveDir = (baseDir / "save").string();
    SDL_Window* window = nullptr;
    options.Keyboard = [&window](const albw::KeyboardRequest& request) { return albw::AskForText(window, request); };
    bool software = false, control = false, validation = false, originalHud = settings.OriginalHud;
    bool selftest = false, console = false;
    int soakMinutes = 3;
    // Command-line options override the settings.
    albw::Settings& run = settings;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--data") dataDir = albw::Utf8Path(next());
        else if (a == "--save") options.SaveDir = next();
        else if (a == "--rom") romPath = albw::Utf8Path(next());
        else if (a.size() > 4 && a[0] != '-') romPath = albw::Utf8Path(a);  // a dump dropped onto the program
        else if (a == "--scale") run.ResolutionScale = std::max(1, std::stoi(next())), run.AutoResolution = false;
        else if (a == "--layout") run.Layout = LayoutFromArg(next());
        else if (a == "--fullscreen") run.Fullscreen = true;
        else if (a == "--software") software = true;
        else if (a == "--control") control = true;
        else if (a == "--selftest") selftest = true;
        else if (a == "--soak") soakMinutes = std::max(0, std::stoi(next()));
        else if (a == "--windowed") run.Fullscreen = false;
        else if (a == "--console") console = true;
        else if (a == "--validation") validation = true;
        else if (a == "--no-vsync") run.Vsync = false;
        else if (a == "--vsync") run.Vsync = true;
        else if (a == "--original-hud") originalHud = true;
        else if (a == "--original-text") options.TextPatch = false;
        else if (a == "--language") run.Language = next();
        else if (a == "--enhance") run.Enhance = true;
    }
#ifdef _WIN32
    // The program has no console window; --console opens one for its messages.
    if (console && AllocConsole()) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
#endif
    // albw.log next to the program (the console, and crash reports).
    if (!control) albw::StartLogFile(baseDir / (selftest ? "selftest.log" : "albw.log"));
    std::fprintf(stderr, "ALBW PC Recomp %s\n", ALBW_VERSION);
    albw::InstallCrashHandler();
    // The self-test plays the game in a second copy of the program (--control).
    if (selftest) return albw::RunSelfTest(baseDir, soakMinutes);
    // Azahar's log (log/albw_gpu_log.txt) and its user folder: texture packs
    // live next to the program, in Azahar's folder layout.
    const auto u8 = baseDir.u8string();
    std::string userDir(u8.begin(), u8.end());
    userDir += static_cast<char>(fs::path::preferred_separator);
    albw_gpu::StartEmulatorLog(userDir);

    options.HudLayoutPatch = !originalHud;
    // The game picks its language from the 3DS system language.  The USA
    // version has English, French and Spanish, the European one also German
    // and Italian; a language the player's copy lacks falls back to its usual one.
    options.Language = albw::LanguageFromCode(settings.Language);
    options.Font = static_cast<albw::TextFont>(settings.TextFont);
    // Play Coins (Hint Ghosts): the 3DS counts steps; here they're kept full.
    if (settings.FullPlayCoins) {
        const fs::path dir = fs::path(options.SaveDir).parent_path() / "extdata_f000000b";
        std::error_code ec;
        fs::create_directories(dir, ec);
        uint8_t coins[20] = {0x00, 0x4F, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xDE, 0x07, 12, 29};
        if (FILE* f = albw::OpenFile((dir / "gamecoin.dat").string(), "rb")) {
            std::fread(coins, 1, sizeof coins, f);
            std::fclose(f);
        }
        if ((coins[4] | coins[5] << 8) < 300) {
            coins[4] = 300 & 0xFF;
            coins[5] = 300 >> 8;
            if (FILE* f = albw::OpenFile((dir / "gamecoin.dat").string(), "wb")) {
                std::fwrite(coins, 1, sizeof coins, f);
                std::fclose(f);
            }
        }
    }
    if (!control) {
        const fs::path saveDir = albw::Utf8Path(options.SaveDir);
        const fs::path backup = BackUpSaves(saveDir);
        if (!backup.empty()) std::fprintf(stderr, "saves backed up to %s\n", backup.string().c_str());
        // Saves brought from a 3DS without SaveCommon.bin: the game would start
        // fresh and write over them.
        std::error_code ec;
        bool slots = false;
        for (const char* name : {"Save_0.bin", "Save_1.bin", "Save_2.bin"}) slots |= fs::exists(saveDir / name, ec);
        if (slots && !fs::exists(saveDir / "SaveCommon.bin", ec)) {
            const std::string text =
                "Your save folder has save files but no SaveCommon.bin.\n\n"
                "The game needs all four files from your 3DS: Save_0.bin, Save_1.bin, Save_2.bin and "
                "SaveCommon.bin. Without SaveCommon.bin it starts fresh and writes over the others.\n\n"
                "A copy of your files is in the save-backups folder.";
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Quit"},
                {0, 1, "Start fresh"},
            };
            const SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING, nullptr, "A Link Between Worlds", text.c_str(),
                                         2, buttons, nullptr};
            int choice = 0;
            std::fprintf(stderr, "%s\n", text.c_str());
            if (SDL_ShowMessageBox(&box, &choice) != 0 || choice != 1) return 0;
        }
    }
    options.ManifestPath = (dataDir / "process_manifest.json").string();
    options.CodePath = (dataDir / "code.bin").string();

    // First run: prepare the game data from the player's own dump (a .3ds or
    // .cci next to the program, or one given on the command line).
    // Again when the data is unusable: code.bin gone, or the dump it reads from
    // moved, deleted or changed (the folder was moved after the first run).
    std::string previousDump;
    const std::string dataProblem = albw::CheckGameData(dataDir, &previousDump);
    if (!dataProblem.empty()) std::fprintf(stderr, "game data: %s\n", dataProblem.c_str());
    if (!dataProblem.empty() || !romPath.empty()) {
        if (romPath.empty()) {
            // The program's folder first, then the folder above it.
            for (const auto& dir : {baseDir, baseDir.parent_path()}) {
                std::error_code ec;
                for (const auto& entry : fs::directory_iterator(dir, ec)) {
                    auto ext = entry.path().extension().string();
                    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (entry.is_regular_file() && (ext == ".3ds" || ext == ".cci" || ext == ".cia")) {
                        romPath = entry.path();
                        break;
                    }
                }
                if (!romPath.empty()) break;
            }
        }
        std::string error;
        if (romPath.empty()) {
            error = "Put your decrypted dump of A Link Between Worlds (a .3ds, .cci or decrypted .cia file) in\n" +
                    baseDir.string() + "\nand start the game again.";
            if (!previousDump.empty())
                error += "\n\nThe game reads its files from the dump while you play, and it isn't at\n" + previousDump +
                         "\nany more. Keep the dump next to the program.";
        } else {
            std::fprintf(stderr, "preparing game data from %s\n", romPath.string().c_str());
            error = albw::PrepareGameData(romPath, baseDir, dataDir);
            if (!error.empty()) error = "Couldn't use " + romPath.filename().string() + ": " + error;
        }
        if (!error.empty()) {
            std::fprintf(stderr, "%s\n", error.c_str());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "A Link Between Worlds", error.c_str(), nullptr);
            return 1;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (software ? 0 : SDL_WINDOW_VULKAN);
    window = SDL_CreateWindow("The Legend of Zelda: A Link Between Worlds", SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED, settings.WindowWidth, settings.WindowHeight, flags);
    if (!window) {
        std::fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        return 1;
    }
#ifdef _WIN32
    // The window's icon from the program's resources (albw.rc).
    {
        SDL_SysWMinfo wm;
        SDL_VERSION(&wm.version);
        if (SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_WINDOWS) {
            HINSTANCE self = GetModuleHandleW(nullptr);
            if (HICON bigIcon = static_cast<HICON>(LoadImageW(self, MAKEINTRESOURCEW(1), IMAGE_ICON, 256, 256, 0)))
                SendMessageW(wm.info.win.window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
            if (HICON smallIcon = static_cast<HICON>(LoadImageW(self, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0)))
                SendMessageW(wm.info.win.window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
        }
    }
#endif

    {
        std::error_code ec;
        fs::create_directories(baseDir / "load" / "textures" / "00040000000EC300", ec);
        // Dumping writes a pack.json template there first (Azahar's), so the folder must exist.
        if (settings.DumpTextures) fs::create_directories(baseDir / "dump" / "textures" / "00040000000EC300", ec);
    }
    albw_gpu::VulkanOptions vk;
    vk.ResolutionScale = settings.ResolutionScale;
    // Vsync on means mailbox here (see ApplySettings): no tearing, and presenting never
    // blocks the game, which the audio paces.
    vk.Vsync = settings.Vsync;
    vk.LinearFilter = settings.SmoothScaling;
    vk.Validation = validation;
    vk.TextureFilter = settings.TextureFilter;
    vk.AsyncShaders = settings.AsyncShaders;
    vk.UserDir = userDir;
    vk.CustomTextures = settings.CustomTextures;
    vk.DumpTextures = settings.DumpTextures;

    albw::LayoutState layout;
    albw::Widescreen widescreen;
    SDL_Renderer* sdlRenderer = nullptr;
    SDL_Texture* sdlTexture = nullptr;
    bool running = true;
    try {
        albw::Session game(options, [&](auto& memory, const auto& config) -> std::unique_ptr<albw_gpu::Gpu> {
            if (!software) {
                try {
                    return albw_gpu::CreateVulkanGpu(memory, config, HandleFor(window), vk);
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "Vulkan unavailable (%s); using the software renderer\n", e.what());
                    software = true;
                }
            }
            return albw_gpu::CreateSoftwareGpu(memory, config);
        });
        if (software) {
            sdlRenderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
            sdlTexture = SDL_CreateTexture(sdlRenderer, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, 400, 480);
        }

        // ---- Layout ----
        int drawW = 0, drawH = 0;
        auto pushLayout = [&]() { game.Gpu().SetLayout(albw::ComputeLayout(layout, drawW, drawH)); };

        // ---- Settings applied while playing ----
        // The 3D resolution: a whole multiple of 400x240 (Azahar's rasterizer
        // scales by integers); "auto" takes the smallest one that covers the
        // top screen's size in the window, and the presenter scales it to the
        // exact pixels.
        auto renderScale = [&]() {
            if (!settings.AutoResolution) return std::clamp(settings.ResolutionScale, 1, 10);
            albw::LayoutState field = layout;
            field.Context = albw::UiContext::Field;
            field.UserToggle = false;
            const auto l = albw::ComputeLayout(field, drawW, drawH);
            return std::clamp(int(std::ceil(l.Top.H / 240.0f - 0.02f)), 1, 10);
        };
        int liveScale = 0;
        albw_gpu::Gpu::LiveOptions live;
        auto pushLive = [&]() {
            live.ResolutionScale = renderScale();
            live.LinearFilter = settings.SmoothScaling;
            live.Vsync = settings.Vsync;
            live.TextureFilter = settings.TextureFilter;
            live.CustomTextures = settings.CustomTextures;
            game.Gpu().SetLiveOptions(live);
            if (int(live.ResolutionScale) != liveScale) {
                liveScale = live.ResolutionScale;
                std::fprintf(stderr, "[gpu] 3D at %dx%d (%dx) for a %dx%d window\n", 400 * liveScale, 240 * liveScale,
                             liveScale, drawW, drawH);
            }
        };
        auto resize = [&]() {
            SDL_Vulkan_GetDrawableSize(window, &drawW, &drawH);
            if (!software) game.Gpu().Resize(drawW, drawH);
            pushLayout();
            if (!software && settings.AutoResolution && renderScale() != liveScale) pushLive();
        };
        bool fullscreen = !settings.Fullscreen;  // applied below
        int fullscreenMode[3] = {-1, -1, -1};
        int windowSize[2] = {settings.WindowWidth, settings.WindowHeight};
        auto applySettings = [&]() {
            layout.Kind = settings.Layout;
            layout.Enhance = settings.Enhance;
            widescreen.SetAspect(settings.Widescreen ? 16.0f / 9.0f : 0.0f);
            layout.ShowMinimap = settings.ShowMinimap;
            layout.MinimapScale = settings.MinimapScale;
            layout.MinimapOpacity = settings.MinimapOpacity;
            const int mode[3] = {settings.FullscreenWidth, settings.FullscreenHeight, settings.FullscreenRefresh};
            const bool modeChanged = std::memcmp(mode, fullscreenMode, sizeof mode) != 0;
            if (settings.Fullscreen != fullscreen || (fullscreen && modeChanged)) {
                fullscreen = settings.Fullscreen;
                std::memcpy(fullscreenMode, mode, sizeof mode);
                if (!fullscreen) {
                    SDL_SetWindowFullscreen(window, 0);
                } else if (mode[0] > 0 && mode[1] > 0) {
                    // Exclusive: the display switches to that mode.
                    SDL_DisplayMode want{0, mode[0], mode[1], mode[2], nullptr}, closest{};
                    const int display = std::max(0, SDL_GetWindowDisplayIndex(window));
                    if (SDL_GetClosestDisplayMode(display, &want, &closest)) SDL_SetWindowDisplayMode(window, &closest);
                    SDL_SetWindowFullscreen(window, 0);
                    SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN);
                } else {
                    SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
                }
            }
            // The window size from the menu (windowed only; dragging the
            // window's edge also changes it, below).
            if (!fullscreen && (settings.WindowWidth != windowSize[0] || settings.WindowHeight != windowSize[1])) {
                windowSize[0] = settings.WindowWidth;
                windowSize[1] = settings.WindowHeight;
                SDL_SetWindowSize(window, windowSize[0], windowSize[1]);
                SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
            }
            if (!software) {
                SDL_Vulkan_GetDrawableSize(window, &drawW, &drawH);
                pushLive();
            }
            resize();
        };

        // ---- Save states ----
        const fs::path statesDir = baseDir / "states";
        auto statePath = [&](int slot) { return statesDir / ("slot" + std::to_string(slot) + ".state"); };

        // ---- The menu ----
        albw::Menu::Hooks hooks;
        hooks.Apply = applySettings;
        hooks.SaveState = [&](int slot) {
            std::error_code ec;
            fs::create_directories(statesDir, ec);
            return game.SaveState(statePath(slot).string());
        };
        hooks.LoadState = [&](int slot) { return game.LoadState(statePath(slot).string()); };
        hooks.StateExists = [&](int slot) { return fs::exists(statePath(slot)); };
        hooks.Quit = [&]() { running = false; };
        albw::Menu menu(settings, settingsPath, baseDir, hooks);
        bool menuReady = false;
        if (!software) {
            menu.Init(window);
            menuReady = game.Gpu().InitOverlay();
            if (!menuReady) std::fprintf(stderr, "[menu] the overlay couldn't start; Esc quits\n");
        }
        applySettings();

        // Updates from the GitHub Releases page (the menu's About page).
        albw::Updater updater(baseDir, ALBW_VERSION);
        updater.CleanUp();
        menu.SetUpdater(&updater);
        if (settings.CheckForUpdates && !control && menuReady) updater.Check();
        bool updateNoticed = false;

        // ---- Following the game ----
        // After each frame: the touch screen comes up for the game's menus,
        // and the HUD pieces follow what it shows (fading over ~8 frames).
        albw::UiState ui;
        auto followGame = [&]() {
            ui = albw::ProbeUi(game.Process().Memory());
            // Widescreen while the 3D field is on the top screen.
            static uint32_t stateLoads = 0;
            bool justLoaded = false;
            if (game.StateLoads() != stateLoads) {
                stateLoads = game.StateLoads();
                widescreen.StateLoaded();
                justLoaded = true;
            }
            layout.TopStretch = widescreen.Frame(game.Process().Memory(), ui.Context == albw::UiContext::Field)
                                    ? widescreen.Stretch()
                                    : 1.0f;
            albw_gpu::Screen thumb;
            const bool haveThumb = layout.Kind == albw::LayoutKind::Single && game.Gpu().ReadBottomThumbnail(&thumb);
            // Getting an item puts the item panel over the map with "equip it
            // on the Touch Screen": bring the touch screen up, as for menus.
            auto context = ui.Context;
            if (context == albw::UiContext::Field && haveThumb && albw::ItemPanelShown(thumb))
                context = albw::UiContext::Menu;
            // A new context must hold for a moment before the layout follows:
            // scene changes and loads pass through other states for a frame or
            // two, which would flash the whole touch screen over the picture.
            static albw::UiContext pending = albw::UiContext::Field;
            static int pendingFrames = 0;
            if (context == layout.Context) {
                pendingFrames = 0;
            } else if (justLoaded && context != albw::UiContext::Unknown) {
                // A loaded state is already where it is: take its layout at
                // once (waiting showed the old layout over the new picture).
                layout.Context = context;
                layout.UserToggle = false;
                pendingFrames = 0;
            } else {
                if (context != pending) pending = context, pendingFrames = 0;
                // Menus come up quickly; leaving the field for no UI (title,
                // file select, loads) takes longer to be sure.
                const int needed = context == albw::UiContext::Unknown ? 90 : 6;
                if (++pendingFrames >= needed) {
                    layout.Context = context;
                    layout.UserToggle = false;
                    pendingFrames = 0;
                }
            }
            static uint16_t lastMode = 0xFFFF;  // new lower-screen modes, for reports
            if (ui.Mode != lastMode) {
                std::fprintf(stderr, "[ui] lower screen mode %u (%s)\n", ui.Mode, albw::UiContextName(ui.Context));
                lastMode = ui.Mode;
            }
            if (haveThumb && !layout.TouchOverlay()) {
                auto target = albw::MeasureHud(thumb);
                if (ui.Mode != 13) target.Bell = 0;  // only mode 13 has Irene's bell
                if (ui.MessageOpen) target.Rupees = target.Map = 0;  // make way for the message window
                albw::FadeHud(layout.Hud, target, 0.125f);
            }
        };

        // ---- Input ----
        SDL_GameController* pad = nullptr;
        bool mouseDown = false;
        albw::TouchInput touchInput;
        // The pause menu (Start in the field, single-screen layout).
        albw::PauseMenu pause;
        bool pauseHold = false, touchedLastFrame = false;
        {
            albw::PauseMenu::Hooks ph;
            ph.SaveState = [&](int slot) {
                std::error_code ec;
                fs::create_directories(statesDir, ec);
                return game.SaveState(statePath(slot).string());
            };
            ph.LoadState = [&](int slot) { return game.LoadState(statePath(slot).string()); };
            ph.HasState = [&](int slot) { return fs::exists(statePath(slot)); };
            ph.Notify = [&](const std::string& text) { menu.Notify(text); };
            pause.SetHooks(std::move(ph));
        }
        albw::ActionSet previous;
        std::optional<std::pair<float, float>> testClick;  // control mode's `click`
        bool holdGameUntilReleased = false;  // after the menu closes, until the buttons that closed it are up
        bool capturedLastFrame = false;      // a key was being bound (its press ends that, not more)
        // Actions for one frame: the port's own (edges), then the game's input.
        // `extra` adds held actions and (rx, ry) the right stick (control mode).
        auto handleInput = [&](albw::ActionSet held, float rx, float ry, bool menuOpen) {
            const bool capturing = menuReady && menu.Capturing();
            if (capturing || capturedLastFrame) {
                // The key that's being bound (or that cancelled it) does nothing else.
                capturedLastFrame = capturing;
                previous = held;
                held.reset();
            }
            const albw::ActionSet pressed = held & ~previous;
            previous = held;
            auto edge = [&](Action a) { return pressed[int(a)]; };
            if (edge(Action::Menu)) {
                if (menuReady) {
                    menu.Toggle();
                    if (!menu.IsOpen()) holdGameUntilReleased = true;
                } else {
                    running = false;  // no menu (software renderer): Esc quits as before
                }
            }
            if (menuOpen || (menuReady && menu.IsOpen())) {
                game.Input().Buttons = 0;
                game.Input().CirclePadX = game.Input().CirclePadY = 0;
                game.Input().TouchPressed = false;
                return;
            }
            if (edge(Action::Fullscreen)) {
                settings.Fullscreen = !settings.Fullscreen;
                applySettings();
            }
            if (edge(Action::NextLayout)) {
                settings.Layout = albw::NextLayout(settings.Layout);
                applySettings();
                menu.Notify("Layout: " + LayoutTitle(settings.Layout));
            }
            if (edge(Action::Enhance)) {
                settings.Enhance = !settings.Enhance;
                applySettings();
                menu.Notify(settings.Enhance ? "Enhanced look on" : "Enhanced look off");
            }
            if (edge(Action::TouchScreen)) layout.UserToggle = !layout.UserToggle;
            if (edge(Action::QuickSave)) {
                std::error_code ec;
                fs::create_directories(statesDir, ec);
                const auto error = game.SaveState(statePath(1).string());
                menu.Notify(error.empty() ? "State saved (slot 1)" : error);
            }
            if (edge(Action::QuickLoad)) {
                const auto error = fs::exists(statePath(1)) ? game.LoadState(statePath(1).string())
                                                            : std::string("No state in slot 1 yet (F5 saves)");
                menu.Notify(error.empty() ? "State loaded (slot 1)" : error);
            }

            // The pause menu takes Start in the field (and its own buttons while open).
            pauseHold = pause.Update(pressed, held, ui, settings.Layout == albw::LayoutKind::Single, touchedLastFrame,
                                     touchInput);
            pause.Apply(layout);

            // The game's buttons.
            uint32_t buttons = GameButtons(held);
            if (holdGameUntilReleased) {
                if (buttons == 0) holdGameUntilReleased = false;
                buttons = 0;
            }
            auto& in = game.Input();
            in.Buttons = buttons;
            float sx = 0, sy = 0;
            if (held[int(Action::PadLeft)]) sx -= 1;
            if (held[int(Action::PadRight)]) sx += 1;
            if (held[int(Action::PadUp)]) sy += 1;
            if (held[int(Action::PadDown)]) sy -= 1;
            if (sx != 0 && sy != 0) sx *= 0.7071f, sy *= 0.7071f;
            if (pad) {
                const float px = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
                const float py = -SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
                if (std::hypot(px, py) > 0.15f) sx = px, sy = py;
            }
            in.CirclePadX = static_cast<int16_t>(std::lround(std::clamp(sx, -1.f, 1.f) * 156));
            in.CirclePadY = static_cast<int16_t>(std::lround(std::clamp(sy, -1.f, 1.f) * 156));

            // Touch: shortcuts, the controller's pointer, the mouse.
            std::optional<std::pair<int, int>> mouse;
            if (testClick) {  // control mode: a click at window pixels (tests)
                if (auto t = albw::WindowToTouch(albw::ComputeLayout(layout, drawW, drawH), testClick->first,
                                                 testClick->second))
                    mouse = *t;
            } else if (mouseDown && !(menuReady && ImGui::GetIO().WantCaptureMouse)) {
                int mx = 0, my = 0, ww = 0, wh = 0;
                SDL_GetMouseState(&mx, &my);
                SDL_GetWindowSize(window, &ww, &wh);
                const float fx = mx * float(drawW) / std::max(1, ww), fy = my * float(drawH) / std::max(1, wh);
                if (auto t = albw::WindowToTouch(albw::ComputeLayout(layout, drawW, drawH), fx, fy)) mouse = *t;
            }
            const bool whole = albw::WholeTouchScreenShown(albw::ComputeLayout(layout, drawW, drawH));
            const auto touch = touchInput.Update(held, rx, ry, mouse, ui.Mode, ui.Context != albw::UiContext::Unknown, layout, whole);
            touchedLastFrame = mouse.has_value() || (touch.has_value() && !touchInput.Tapping());
            in.TouchPressed = touch.has_value();
            if (touch) {
                in.TouchX = static_cast<uint16_t>(touch->first);
                in.TouchY = static_cast<uint16_t>(touch->second);
            }
        };

        // ---- The menu's frame (ImGui) ----
        using clock = std::chrono::steady_clock;
        double fps = 0;
        uint64_t fpsFrames = 0;
        auto fpsStart = clock::now();
        auto buildUi = [&]() {
            if (!menuReady) return;
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();
            albw::Menu::Status status;
            status.Vulkan = !software;
            status.Fps = fps;
            status.RenderScale = liveScale;
            status.DrawWidth = drawW;
            status.DrawHeight = drawH;
            status.HaveController = pad != nullptr;
            if (pad) status.ControllerName = SDL_GameControllerName(pad) ? SDL_GameControllerName(pad) : "Controller";
            menu.Draw(status);
            if (!menu.IsOpen()) pause.Draw(menu.PauseFont(), ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
            ImGui::Render();
        };

        if (control) {
            // Test commands for the window: "layout single|stacked|side|top [field|menu|unknown]",
            // "wshot PATH" (the composed window as PPM), "follow N", "act ACTION N" (hold a
            // bound action for N frames, as when playing), "rstick X Y N" (the right stick,
            // -1..1, for N frames), "menu open|close|page N", "ui".
            game.SetAudioEnabled(true);
            int menuPage = -1;
            (void)menuPage;
            // Keep the window answering Windows (else it turns "Not
            // responding" when clicked); its input is ignored here.
            auto pumpWindow = [] {
                SDL_PumpEvents();
                SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
            };
            auto stepFrames = [&](int n, albw::ActionSet held, float rx, float ry) {
                for (int i = 0; i < n && game.Alive(); ++i) {
                    pumpWindow();
                    handleInput(held, rx, ry, false);
                    buildUi();
                    pushLayout();
                    if ((menuReady && menu.IsOpen() && settings.PauseInMenu) || pauseHold) game.Gpu().Redraw();
                    else game.Frame();
                    game.TakeAudio();
                    followGame();
                }
                handleInput({}, 0, 0, false);
                pushLayout();
            };
            return albw::RunControlLoop(game, [&](const std::string& cmd, std::istream& args) {
                if (cmd == "layout") {
                    std::string kind, extra;
                    args >> kind >> extra;
                    settings.Layout = LayoutFromArg(kind);
                    applySettings();
                    layout.Context = extra == "menu"      ? albw::UiContext::Menu
                                     : extra == "unknown" ? albw::UiContext::Unknown
                                                          : albw::UiContext::Field;
                    layout.UserToggle = false;
                    pushLayout();
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "enhance") {
                    std::string v;
                    args >> v;
                    settings.Enhance = v == "on";
                    applySettings();
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "update") {  // update check|install|state|relaunch: the updater, for tests
                    std::string what;
                    args >> what;
                    if (what == "check") updater.Check();
                    else if (what == "install") updater.Install();
                    else if (what == "relaunch") std::printf("relaunched %d\n", int(updater.Relaunch()));
                    static const char* names[] = {"idle", "checking", "up-to-date", "available", "downloading", "ready", "failed"};
                    std::printf("update %s latest=%s progress=%.2f error=%s\nok\n", names[int(updater.GetState())],
                                updater.Latest().c_str(), updater.Progress(), updater.Error().c_str());
                    return true;
                }
                if (cmd == "follow") {  // follow N: N frames, the layout following the game as when playing
                    int n = 0;
                    args >> n;
                    for (int i = 0; i < n && game.Alive(); ++i) {
                        pumpWindow();
                        // The pause menu runs on the input path (its taps, its waits);
                        // otherwise the raw `hold` / `stick` inputs stay as set.
                        if (pause.IsOpen()) handleInput({}, 0, 0, false);
                        buildUi();
                        pushLayout();
                        if (pauseHold) game.Gpu().Redraw();
                        else game.Frame();
                        game.TakeAudio();
                        followGame();
                        pushLayout();
                    }
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "act") {  // act ACTION N: hold a bound action (by its settings id) for N frames
                    std::string id;
                    int n = 1;
                    args >> id >> n;
                    albw::ActionSet held;
                    for (int i = 0; i < albw::kActionCount; ++i)
                        if (id == albw::ActionId(static_cast<Action>(i))) held[i] = true;
                    if (held.none()) {
                        std::printf("err no action %s\n", id.c_str());
                        return true;
                    }
                    stepFrames(n, held, 0, 0);
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "click") {  // click X Y N: the mouse held at window pixel (X, Y) for N frames
                    float x = 0, y = 0;
                    int n = 8;
                    args >> x >> y >> n;
                    testClick = std::pair{x, y};
                    const auto t = albw::WindowToTouch(albw::ComputeLayout(layout, drawW, drawH), x, y);
                    stepFrames(n - 1, albw::ActionSet{}, 0, 0);
                    testClick.reset();
                    stepFrames(1, albw::ActionSet{}, 0, 0);  // the release
                    if (t) std::printf("ok touch %d %d\n", t->first, t->second);
                    else std::printf("ok nothing there (window %dx%d)\n", drawW, drawH);
                    return true;
                }
                if (cmd == "rstick") {  // rstick X Y N [tap]: the right stick for N frames, optionally touching
                    float x = 0, y = 0;
                    int n = 1;
                    std::string tap;
                    args >> x >> y >> n >> tap;
                    albw::ActionSet held;
                    if (tap == "tap") held[int(Action::Tap)] = true;
                    stepFrames(n, held, x, y);
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "menu") {  // menu open|close|page N
                    std::string what;
                    args >> what;
                    if (what == "open") menu.SetOpen(true);
                    else if (what == "close") menu.SetOpen(false);
                    else if (what == "page") {
                        int page = 0;
                        args >> page;
                        // Pages by LB/RB order: step there from the first.
                        menu.SetOpen(false);
                        menu.SetOpen(true);
                        menu.SetPage(page);
                    }
                    for (int i = 0; i < 3; ++i) {  // a few UI frames so it settles
                        buildUi();
                        game.Gpu().Redraw();
                    }
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "set") {  // set scale N (0 auto) | window W H | fullscreen 0/1 | filter N | packs 0/1 | vsync 0/1
                    std::string key;
                    int value = 0;
                    args >> key >> value;
                    if (key == "scale") settings.AutoResolution = value == 0, settings.ResolutionScale = std::max(1, value);
                    else if (key == "window") {  // set window W H
                        int h = 0;
                        args >> h;
                        settings.WindowWidth = value, settings.WindowHeight = h;
                    } else if (key == "fullscreen") settings.Fullscreen = value != 0;
                    else if (key == "widescreen") settings.Widescreen = value != 0;
                    else if (key == "filter") settings.TextureFilter = value;
                    else if (key == "packs") settings.CustomTextures = value != 0;
                    else if (key == "vsync") settings.Vsync = value != 0;
                    applySettings();
                    std::printf("ok\n");
                    return true;
                }
                if (cmd == "hostwrite") {  // hostwrite ADDR HEX: write even read-only guest memory (code constants)
                    std::string a, hex;
                    args >> a >> hex;
                    std::vector<uint8_t> bytes;
                    for (size_t i = 0; i + 1 < hex.size(); i += 2) bytes.push_back(uint8_t(std::stoul(hex.substr(i, 2), nullptr, 16)));
                    std::printf(game.Process().Memory().WriteHostBytes(uint32_t(std::stoul(a, nullptr, 16)), bytes) ? "ok\n" : "err\n");
                    return true;
                }
                if (cmd == "crash") {  // test the crash report
                    volatile int* nowhere = nullptr;
                    *nowhere = 1;
                    return true;
                }
                if (cmd == "ui") {  // probe the game's UI context and follow it
                    const auto probe = albw::ProbeUi(game.Process().Memory());
                    layout.Context = probe.Context;
                    layout.UserToggle = false;
                    pushLayout();
                    std::printf("%s %u\nok\n", albw::UiContextName(probe.Context), probe.Mode);
                    return true;
                }
                if (cmd == "wshot") {
                    const std::string path = albw::ReadPath(args);
                    albw_gpu::Screen shot;
                    if (!game.Gpu().ReadWindow(&shot)) {
                        std::printf("err no window picture\n");
                        return true;
                    }
                    if (FILE* f = albw::OpenFile(path, "wb")) {
                        std::fprintf(f, "P6\n%d %d\n255\n", shot.Width, shot.Height);
                        for (uint32_t c : shot.Rgba) {
                            const uint8_t rgb[3] = {uint8_t(c), uint8_t(c >> 8), uint8_t(c >> 16)};
                            std::fwrite(rgb, 1, 3, f);
                        }
                        std::fclose(f);
                    } else {
                        std::printf("err can't write %s\n", path.c_str());
                        return true;
                    }
                    std::printf("ok %d %d\n", shot.Width, shot.Height);
                    return true;
                }
                return false;
            }, pumpWindow);
        }

        // Audio: the DSP's 32728 Hz stereo, queued as it's mixed.  The audio
        // device is the clock: a frame runs whenever less than the target
        // (90 ms to start) of sound is queued, so the game runs at exactly the
        // speed the sound plays and a slow frame (a shader compiling, a scene
        // loading) is absorbed by the queue.  If the queue runs dry anyway the
        // target grows (up to 200 ms) and shrinks back slowly while all is well.
        SDL_AudioDeviceID audio = 0;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            std::fprintf(stderr, "no audio: %s\n", SDL_GetError());
        } else {
            SDL_AudioSpec want{}, have{};
            want.freq = static_cast<int>(albw::Session::AudioSampleRate);
            want.format = AUDIO_S16SYS;
            want.channels = 2;
            want.samples = 1024;
            audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
            if (audio == 0) std::fprintf(stderr, "no audio: %s\n", SDL_GetError());
            else if (have.freq != want.freq) {
                // Let SDL resample: reopen at the game's rate without the change flag.
                SDL_CloseAudioDevice(audio);
                audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
            }
            if (audio) SDL_PauseAudioDevice(audio, 0);
        }
        constexpr Uint32 kBytesPerSecond = albw::Session::AudioSampleRate * 4;
        constexpr Uint32 kMinTargetMs = 90, kMaxTargetMs = 200;
        Uint32 targetMs = kMinTargetMs;
        uint64_t framesSinceUnderrun = 0;
        auto targetQueued = [&] { return kBytesPerSecond / 1000 * targetMs; };
        const Uint32 maxQueued = kBytesPerSecond / 2;  // safety: never more than 0.5 s behind
        uint64_t statFrames = 0, statUnderruns = 0;
        double statWorstMs = 0, statSumMs = 0, lastFrameMs = 0;
        int slowFrameLogs = 0;
        auto statStart = clock::now();

        const auto frameTime = std::chrono::nanoseconds(16'713'000);  // 59.83 Hz
        auto nextFrame = clock::now();
        bool audioPaused = false;
        if (menuReady && !fs::exists(settingsPath)) {
            menu.Notify("Esc or the controller's Guide button (or Back+Start) opens the menu");
            albw::SaveSettings(settings, settingsPath);
        }
        while (running && game.Alive()) {
            if (!updateNoticed && updater.GetState() == albw::Updater::State::Available) {
                updateNoticed = true;
                menu.Notify("Version " + updater.Latest() + " is out: Esc, then About, to update");
            }
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                if (menuReady && menu.ProcessEvent(ev)) continue;
                if (menuReady) ImGui_ImplSDL2_ProcessEvent(&ev);
                switch (ev.type) {
                case SDL_QUIT: running = false; break;
                case SDL_WINDOWEVENT:
                    if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        resize();
                        // Remember a window size the player chose by dragging.
                        const Uint32 wf = SDL_GetWindowFlags(window);
                        if (!(wf & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
                            int w = 0, h = 0;
                            SDL_GetWindowSize(window, &w, &h);
                            if (w != settings.WindowWidth || h != settings.WindowHeight) {
                                settings.WindowWidth = windowSize[0] = w;
                                settings.WindowHeight = windowSize[1] = h;
                                menu.MarkDirty();
                            }
                        }
                    }
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!pad) pad = SDL_GameControllerOpen(ev.cdevice.which);
                    break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (pad && ev.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad))) {
                        SDL_GameControllerClose(pad);
                        pad = nullptr;
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN:
                    if (ev.button.button == SDL_BUTTON_LEFT) mouseDown = true;
                    break;
                case SDL_MOUSEBUTTONUP:
                    if (ev.button.button == SDL_BUTTON_LEFT) mouseDown = false;
                    break;
                default: break;
                }
            }

            // Input for this frame.
            const Uint8* keys = SDL_GetKeyboardState(nullptr);
            albw::ActionSet held = albw::HeldActions(settings.Input, keys, pad);
            // While the menu has the keyboard (typing isn't used, but
            // navigation is), only the menu key reaches the port.
            float rx = 0, ry = 0;
            if (pad) {
                rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f;
                ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f;
            }
            handleInput(held, rx, ry, false);
            if (!running) break;
            const bool wasOpen = menuReady && menu.IsOpen();
            buildUi();
            // Closed from inside (B, "Back to the game"): the button that did
            // it mustn't reach the game.
            if (wasOpen && !menu.IsOpen()) holdGameUntilReleased = true;
            pushLayout();

            const bool paused = (menuReady && menu.IsOpen() && settings.PauseInMenu) || pauseHold;
            if (audio && paused != audioPaused) {
                SDL_PauseAudioDevice(audio, paused ? 1 : 0);
                audioPaused = paused;
            }
            if (paused) {
                // The game waits; the menu still draws over its last frame.
                game.Gpu().Redraw();
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
                nextFrame = clock::now();
                continue;
            }

            // Pace: by the audio queue when there's sound, else by the clock.
            if (audio) {
                while (running && SDL_GetQueuedAudioSize(audio) > targetQueued()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                if (SDL_GetQueuedAudioSize(audio) == 0 && statFrames > 0) {
                    ++statUnderruns;
                    framesSinceUnderrun = 0;
                    if (targetMs < kMaxTargetMs) {
                        targetMs = std::min(kMaxTargetMs, targetMs + 20);
                        std::fprintf(stderr, "[audio] the sound ran dry after a %.0f ms frame; buffer now %u ms\n",
                                     lastFrameMs, targetMs);
                    }
                } else if (++framesSinceUnderrun % 1800 == 0 && targetMs > kMinTargetMs) {
                    targetMs -= 10;  // 30 s without a gap: give some latency back
                }
            }
            const auto frameStart = clock::now();
            game.Frame();  // the Vulkan backend presents at vblank
            {
                const double ms = std::chrono::duration<double, std::milli>(clock::now() - frameStart).count();
                lastFrameMs = ms;
                if (ms > 50 && slowFrameLogs < 200) {
                    ++slowFrameLogs;
                    std::fprintf(stderr, "[perf] slow frame: %.0f ms\n", ms);
                }
                statSumMs += ms;
                statWorstMs = std::max(statWorstMs, ms);
                if (++statFrames % 600 == 0) {
                    const double seconds = std::chrono::duration<double>(clock::now() - statStart).count();
                    std::fprintf(stderr, "[perf] %.1f fps, frame %.1f ms avg / %.1f ms worst, audio underruns %llu\n",
                                 600 / seconds, statSumMs / 600, statWorstMs, (unsigned long long)statUnderruns);
                    statStart = clock::now();
                    statSumMs = statWorstMs = 0;
                    statUnderruns = 0;
                }
                ++fpsFrames;
                const double since = std::chrono::duration<double>(clock::now() - fpsStart).count();
                if (since >= 0.5) {
                    fps = fpsFrames / since;
                    fpsFrames = 0;
                    fpsStart = clock::now();
                }
            }
            followGame();
            {
                auto samples = game.TakeAudio();
                const int volume = settings.Mute ? 0 : settings.Volume;
                if (volume < 100)
                    for (auto& s : samples) s = static_cast<int16_t>(s * volume / 100);
                if (audio && !samples.empty() && SDL_GetQueuedAudioSize(audio) < maxQueued)
                    SDL_QueueAudio(audio, samples.data(), static_cast<Uint32>(samples.size() * sizeof(int16_t)));
            }

            if (software) {
                const auto rgb = game.Screens400x480();
                SDL_UpdateTexture(sdlTexture, nullptr, rgb.data(), 400 * 3);
                SDL_RenderClear(sdlRenderer);
                int w = 0, h = 0;
                SDL_GetRendererOutputSize(sdlRenderer, &w, &h);
                const float s = std::min(w / 400.f, h / 480.f);
                const SDL_Rect dst{int((w - 400 * s) / 2), int((h - 480 * s) / 2), int(400 * s), int(480 * s)};
                SDL_RenderCopy(sdlRenderer, sdlTexture, nullptr, &dst);
                SDL_RenderPresent(sdlRenderer);
            }

            if (!audio) {
                nextFrame += frameTime;
                const auto now = clock::now();
                if (nextFrame > now) std::this_thread::sleep_until(nextFrame);
                else if (now - nextFrame > std::chrono::milliseconds(100)) nextFrame = now;  // running slow: don't catch up
            }
        }
        if (!game.Alive()) std::fprintf(stderr, "the game stopped: %s\n", game.Error().c_str());
        if (menuReady) {
            menu.SetOpen(false);  // saves changed settings
            menu.Shutdown();
        }
        if (pad) SDL_GameControllerClose(pad);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "A Link Between Worlds", e.what(), window);
        return 1;
    }
    if (sdlTexture) SDL_DestroyTexture(sdlTexture);
    if (sdlRenderer) SDL_DestroyRenderer(sdlRenderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
