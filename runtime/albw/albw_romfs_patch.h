// Changes to game data as the game reads it from the RomFS (the dump is never
// modified).  Used for the single-screen HUD: the top-screen layout's panes
// are moved by editing their positions in the layout file.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace albw {

class RomFsPatcher {
public:
    // `viewOffset`/`viewSize`: the RomFS level-3 area inside `image`, as the
    // game sees it (offset 0 = the level-3 header).
    bool Open(const std::filesystem::path& image, uint64_t viewOffset, uint64_t viewSize, std::string* error);

    // A file's place in the view (offset, size), e.g. "Archive/Lyt_Game.arc".
    std::optional<std::pair<uint64_t, uint64_t>> Find(const std::string& path) const;
    std::vector<uint8_t> Read(uint64_t viewOffset, uint64_t size);
    // The files in a folder and below it ("World/Sound/stream/"), by path.
    std::vector<std::string> FilesUnder(const std::string& folder) const;

    void Patch(uint64_t viewOffset, std::vector<uint8_t> bytes);
    // Replaces a whole file with new contents of any size: they're appended
    // past the end of the view and the file's metadata entry points there.
    bool ReplaceFile(const std::string& path, std::vector<uint8_t> bytes);
    // How far past the view the appended files reach (for the file service).
    uint64_t ExtraSize() const { return mAppendEnd > mViewSize ? mAppendEnd - mViewSize : 0; }
    // Applies the patches to bytes read from `viewOffset`.
    void Apply(uint64_t viewOffset, std::span<uint8_t> bytes) const;
    size_t PatchCount() const { return mPatches.size(); }

private:
    std::ifstream mImage;
    uint64_t mViewOffset = 0, mViewSize = 0;
    std::map<std::string, std::pair<uint64_t, uint64_t>> mFiles;
    std::map<std::string, uint64_t> mFileEntries;  // view offset of each file's metadata entry
    uint64_t mDataOffset = 0, mAppendEnd = 0;
    std::map<uint64_t, std::vector<uint8_t>> mPatches;  // by view offset
};

struct TopHudPositions;
// The single-screen HUD: the game's top-screen hearts (and small keys), energy
// gauge and A prompt moved where the player's HUD profile puts them
// (albw_top_hud.h), and the animations that would move them flattened.
// `at` null: they stay where the 3DS has them.  `hideHearts` / `hideEnergy`:
// those panes scaled to nothing.  Returns a line for the log.
std::string AddHudLayoutPatches(RomFsPatcher& patcher, const TopHudPositions* at, bool hideHearts = false,
                                bool hideEnergy = false);

// The named files in a SARC archive: name -> (offset, size) inside it.
std::map<std::string, std::pair<uint32_t, uint32_t>> SarcFiles(const std::vector<uint8_t>& archive);

// Yaz0 (the game's .szs archives): the decompressed bytes, or empty if damaged.
std::vector<uint8_t> Yaz0Decode(const std::vector<uint8_t>& in);

// Messages that talk about the Touch Screen, reworded for the PC (see
// albw_text_patch.cpp).  Returns a line for the log.
// The game languages the USA version has (the 3DS system language it reads).
// The 3DS system language codes the game reads.  Which ones a copy of the game
// has depends on its region (RegionInfo::Languages).
enum class GameLanguage { Japanese = 0, English = 1, French = 2, German = 3, Italian = 4, Spanish = 5, Korean = 7 };

// Settings codes ("en") and names (in the language itself, UTF-8).
struct LanguageName {
    GameLanguage Language;
    const char* Code;
    const char* Name;
};
inline constexpr LanguageName kLanguageNames[] = {
    {GameLanguage::English, "en", "English"},
    {GameLanguage::French, "fr", "Fran\xC3\xA7" "ais"},
    {GameLanguage::German, "de", "Deutsch"},
    {GameLanguage::Italian, "it", "Italiano"},
    {GameLanguage::Spanish, "es", "Espa\xC3\xB1" "ol"},
    {GameLanguage::Japanese, "ja", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"},
    {GameLanguage::Korean, "ko", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"},
};
inline const char* kLanguageNamesEnglish(GameLanguage language) {
    switch (language) {
    case GameLanguage::Japanese: return "Japanese";
    case GameLanguage::English: return "English";
    case GameLanguage::French: return "French";
    case GameLanguage::German: return "German";
    case GameLanguage::Italian: return "Italian";
    case GameLanguage::Spanish: return "Spanish";
    case GameLanguage::Korean: return "Korean";
    }
    return "?";
}
inline GameLanguage LanguageFromCode(const std::string& code) {
    for (const auto& l : kLanguageNames)
        if (code == l.Code) return l.Language;
    return GameLanguage::English;
}
inline bool IsLanguageCode(const std::string& code) {
    for (const auto& l : kLanguageNames)
        if (code == l.Code) return true;
    return false;
}
std::string AddTextPatches(RomFsPatcher& patcher, GameLanguage language = GameLanguage::English);

}  // namespace albw
