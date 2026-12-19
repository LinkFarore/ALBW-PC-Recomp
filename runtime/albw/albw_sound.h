// The game's own sounds for the port's menus, read from the player's dump:
//  - sound effects from its sound archive (World/Sound/Jack.bcsar), rendered
//    once at start: the menu sounds are short sequences (notes on the
//    archive's instruments) or single waves, played back here as the game's
//    sound system plays them;
//  - its music streams (World/Sound/stream/*.bcstm), to keep the music the
//    game was playing going while the pause menu holds the game.
// Output is the game's own format: stereo 16-bit at 32728 Hz.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace albw {

class RomFsPatcher;

enum class MenuSound {
    PauseIn,     // SE_S_PAUSE_IN: the menu opens
    PauseOut,    // SE_S_PAUSE_OUT: it closes
    Cursor,      // SE_S_SELECT
    GearCursor,  // SE_S_COLECT_SELECT
    Tab,         // SE_S_DECIDE_Gm_CategoryBtn_L_Item_00: a page tab
    Decide,      // SE_S_DECIDE_S
    DecideLong,  // SE_S_DECIDE_L: saved / loaded
    Cancel,      // SE_S_CANCEL
    Equip,       // SE_S_ITEM_SET_BUTTON
    NotAllowed,  // SE_S_NG
    ZoomIn,      // SE_S_MAP_ZOOM_IN_DECIDE
    ZoomOut,     // SE_S_MAP_ZOOM_OUT_DECIDE
    WorldChange, // SE_S_MAP_CHANGE_START
    Count
};

class GameSound {
public:
    GameSound();
    ~GameSound();

    // Reads the sound archive and renders the menu sounds; a line for the
    // log.  `romfs` stays in use for the music streams.
    std::string Load(RomFsPatcher& romfs);
    bool Loaded() const { return mLoaded; }

    // Each read the game makes from the RomFS (view offsets): the music
    // stream it's reading tells which track is on and about where.
    void NoteRead(uint64_t offset, uint64_t size);

    void Play(MenuSound sound);
    // A menu sound as rendered (stereo, interleaved; empty if it couldn't be).
    const std::vector<int16_t>& Effect(MenuSound sound) const { return mEffects[size_t(sound)]; }
    // The music the game was playing, from about where it was; it fades in
    // and, on StopMusic, out.
    void StartMusic();
    void StopMusic();
    // The stream file the game was reading last ("" if none).
    std::string CurrentStream() const;

    // Adds the playing sounds to `samples` (stereo, interleaved): effects at
    // `effectsGain`, music at `musicGain`.
    void Mix(int16_t* samples, size_t frames, float effectsGain, float musicGain);

private:
    struct Stream;
    struct Voice {
        const std::vector<int16_t>* Samples = nullptr;
        size_t Position = 0;
    };
    bool mLoaded = false;
    RomFsPatcher* mRomFs = nullptr;
    std::array<std::vector<int16_t>, size_t(MenuSound::Count)> mEffects;  // stereo, interleaved
    std::vector<Voice> mVoices;
    // The music streams' places in the RomFS view, by offset.
    struct StreamFile {
        uint64_t Offset = 0, Size = 0;
        std::string Name;
        int Volume = 64;          // the game's volume for it, of 127
        uint64_t LastRead = 0;   // the end of the last read, from the file's start
        uint64_t ReadSerial = 0; // when (by read count) it was last read
        std::chrono::steady_clock::time_point ReadTime{};
    };
    std::vector<StreamFile> mStreamFiles;
    uint64_t mReads = 0;
    std::unique_ptr<Stream> mMusic;
    std::vector<float> mMixBuffer;
};

}  // namespace albw
