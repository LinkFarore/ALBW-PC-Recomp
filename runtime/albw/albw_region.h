// The game's release regions.  Each region's program code is laid out
// differently, so the program carries one recompiled copy per region and picks
// the one that matches the player's dump (ActiveRegion), along with the few
// game addresses the port reads.
//
// Regions are compiled in when CMake is given their generated code
// (ALBW_GENERATED_DIR for USA, ALBW_GENERATED_DIR_EUR/_KOR/_JPN); a region
// without it is reported as not included in this build.
#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace albw {

struct ExternalRegion {
    uint32_t Start;
    uint32_t End;
};

enum class GameRegion { Usa, Eur, Kor, Jpn };

struct RegionInfo {
    GameRegion Region;
    const char* Key;          // "usa": config/albw-<key>.json, albw-<key>.process.json
    const char* Name;         // "USA", "European", ...
    char ProductLetter;       // CTR-P-BZL? : E, P, K, J
    const char* TitleId;      // 00040000000EC300, ...
    const char* CodeSha256;   // the decompressed code.bin
    uint32_t Languages;       // bit n: 3DS language n (0 JA, 1 EN, 2 FR, 3 DE, 4 IT, 5 ES, 7 KO)
    uint8_t DefaultLanguage;
    uint32_t SystemRegion;    // the 3DS region the game expects (CFG): 0 JPN, 1 USA, 2 EUR, 5 KOR
    const char* TextPrefix;   // text folders in the RomFS: US_English, EU_German, ...
    // Game addresses the port reads (see albw_context.cpp and albw_widescreen.cpp).
    uint32_t SceneGlobal;
    uint32_t LowerUiVtable;
    uint32_t PerspectiveCameraVtable;
    uint32_t PlayerSingleton;  // PlayerObjectSingleton::sInstance (albw_game_state.cpp)
    uint32_t PlayerDataVtable; // the vtable of the player data it points to
    uint32_t SceneInfo;        // a global pointing at where the player is (course, stage: albw_game_state.cpp)
    uint32_t MapManager;       // MapMgr::sInstance: the dungeon's rooms seen (albw_dungeon_map.cpp)
    uint32_t SaveData;         // the game file in play (event flags at +0x48: albw_game_state.cpp)
    uint32_t RodataStart;     // end of the program code (crash reports)
    std::span<const ExternalRegion> Thumb;  // code left to the interpreter
};

// The region of the running game (USA until SetActiveRegion).
const RegionInfo& ActiveRegion() noexcept;
// Selects a region; false if this build doesn't include its code.
bool SetActiveRegion(GameRegion region) noexcept;
// The region with this product-code letter (CTR-P-BZLx), or null.
const RegionInfo* RegionForProductLetter(char letter) noexcept;
const RegionInfo* RegionForKey(const std::string& key) noexcept;
const RegionInfo* RegionForCodeSha256(const std::string& sha256) noexcept;
// Whether this build has the region's code.
bool RegionIncluded(GameRegion region) noexcept;
// "USA, European" for messages.
std::string IncludedRegionNames();

}  // namespace albw
