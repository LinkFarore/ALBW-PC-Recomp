// One running instance of the game: the CTR host, the recompiled process and
// a GPU backend, stepped one display refresh at a time.  Shared by the
// windowed game and the headless test runner.
#pragma once

#include "albw_top_hud.h"

#include "albw_dungeon_map.h"
#include "albw_font.h"

#include "albw_romfs_patch.h"
#include "albw_sound.h"
#include "albw_messages.h"
#include "albw_ui_atlas.h"

#include "albw_gpu.h"
#include "oot3d_native_a32_dsp_hle.h"
#include "oot3d_native_a32_ctr_host.h"
#include "oot3d_native_a32_process.h"
#include "oot3d_native_a32_process_image.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace albw {

using GpuFactory = std::function<std::unique_ptr<albw_gpu::Gpu>(Oot3dNativeGame::NativeA32Memory&,
                                                                 const albw_gpu::GpuConfig&)>;

struct SessionOptions {
    std::string ManifestPath;
    std::string CodePath;
    std::string SaveDir = "albw_savedata";
    bool TraceSvcs = false;
    // Where the game's top-screen hearts, energy gauge and A prompt start
    // (the player's HUD profile, albw_top_hud.h); none: where the 3DS has them.
    std::optional<TopHudPositions> HudPlaces;
    // The game's hearts / energy gauge hidden (the HUD settings).
    bool HideHearts = false, HideEnergy = false;
    // Reword the few messages that send the player to the Touch Screen.
    bool TextPatch = true;
    // The text font option: the game's letters redrawn (USA and European
    // versions; see albw_font.h).
    TextFont Font = TextFont::Game;
    // The button icons in the game's text, as the player's own buttons (albw_font.h).
    ButtonIcons Icons;
    // The game's language: the 3DS system language it reads (English, French, Spanish).
    GameLanguage Language = GameLanguage::English;
    // The game textures to load for the port's own HUD (UiAtlas::Build's
    // names); unset: none.
    std::function<UiArtList()> HudArt;
    // The software keyboard (renaming a file); unset: the game's suggestion.
    std::function<Oot3dNativeGame::NativeA32CtrHostConfig::AlbwKeyboardResult(
        const Oot3dNativeGame::NativeA32CtrHostConfig::AlbwKeyboardRequest&)>
        Keyboard;
};

class Session {
public:
    // Throws std::runtime_error when the game image can't be loaded.
    Session(const SessionOptions& options, const GpuFactory& makeGpu);
    ~Session();

    bool Alive() const;
    // One display refresh (1/60 s of guest time): sleepers woken on the way,
    // DSP audio frames and HID samples delivered, then vblank.
    bool Frame();

    // Screens as 400x480 RGB (top above bottom, bottom centred), the reference
    // harness's layout.
    std::vector<uint8_t> Screens400x480();
    bool WriteScreensPpm(const std::string& path);

    // Savestates (development; one file, zstd-compressed CBOR).  Taken
    // between refreshes.  Returns an empty string or an error.
    std::string SaveState(const std::string& path);
    std::string LoadState(const std::string& path);
    // How many savestates have been loaded (the presenter's helpers that keep
    // their own view of guest memory start over when it changes).
    uint32_t StateLoads() const { return mStateLoads; }

    void PrintThreads(FILE* out);
    void Report(FILE* out, double seconds);
    void WriteSvcTrace(const std::string& path);

    // Audio mixed by the DSP during the frames run since the last call:
    // interleaved stereo int16 at AudioSampleRate.
    static constexpr uint32_t AudioSampleRate = Oot3dNativeGame::NativeA32DspHle::NativeSampleRate;
    std::vector<int16_t> TakeAudio() { return std::exchange(mAudio, {}); }
    // The game's HUD art (empty if it couldn't be read or the GPU couldn't
    // take it); on the GPU already.
    const UiAtlas& Art() const { return mArt; }
    // The dungeons' floor maps (their pictures are in Art()).
    const DungeonMaps& Dungeons() const { return mDungeons; }
    // The game's own text the port's menus use (item names, descriptions).
    const GameText& Text() const { return mText; }
    // The game's sounds for the port's menus (empty if they couldn't be read).
    GameSound& Sound() { return mSound; }
    // Mixing can be switched off when nobody listens (tests); the game still
    // gets its DSP frame interrupts.
    void SetAudioEnabled(bool enabled) { mAudioEnabled = enabled; }

    Oot3dNativeGame::NativeA32HidState& Input() { return mInput; }
    Oot3dNativeGame::NativeA32Process& Process() { return *mProcess; }
    Oot3dNativeGame::NativeA32CtrHostServices& Host() { return *mHost; }
    albw_gpu::Gpu& Gpu() { return *mGpu; }
    uint64_t Frames() const { return mFrames; }
    const std::string& Error() const { return mResult.Error; }

private:
    Oot3dNativeGame::NativeA32ProcessRunResult RunUntilWait();

    std::optional<Oot3dNativeGame::NativeA32ProcessImageManifest> mManifest;
    // Before the host, whose RomFS hook tells the sounds what the game reads.
    std::shared_ptr<RomFsPatcher> mRomFs;  // kept for the music streams
    GameSound mSound;                      // the game's menu sounds and music (albw_sound.h)
    std::unique_ptr<Oot3dNativeGame::NativeA32CtrHostServices> mHost;
    std::unique_ptr<Oot3dNativeGame::NativeA32Process> mProcess;
    std::unique_ptr<albw_gpu::Gpu> mGpu;
    std::unique_ptr<Oot3dNativeGame::NativeA32DspHle> mDsp;
    std::vector<int16_t> mAudio;
    bool mAudioEnabled = true;
    Oot3dNativeGame::NativeA32ProcessRunResult mResult;
    Oot3dNativeGame::NativeA32HidState mInput;
    uint64_t mRemainder = 0;
    uint64_t mFrames = 0;
    uint32_t mStateLoads = 0;
    FontReplacement mFont;  // built with the RomFS patches, handed to the GPU once it exists
    UiAtlas mArt;           // the game's HUD art (albw_ui_atlas.h), on the GPU too
    DungeonMaps mDungeons;  // where the dungeon maps' pictures are in mArt
    GameText mText;         // the game's item names and descriptions (the pause menu)
};

// Button names used by the control protocol and config files.
uint32_t ButtonBit(const std::string& name);

}  // namespace albw
