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

// The single-screen HUD: hearts (and small keys) move from the bottom-left
// to the top-left of the top screen, as in other Zelda games.  Returns a
// line for the log.
std::string AddHudLayoutPatches(RomFsPatcher& patcher);

// Messages that talk about the Touch Screen, reworded for the PC (see
// albw_text_patch.cpp).  Returns a line for the log.
// The game languages the USA version has (the 3DS system language it reads).
enum class GameLanguage { English = 1, French = 2, Spanish = 5 };
std::string AddTextPatches(RomFsPatcher& patcher, GameLanguage language = GameLanguage::English);

}  // namespace albw
