// Prepares the game's data from the player's own decrypted cartridge dump:
// extracts code.bin and the icon, and writes process_manifest.json, which
// points the RomFS at the dump itself (nothing large is copied).  Nothing
// from the game ships with the port.
#pragma once

#include <filesystem>
#include <string>

namespace albw {

// Whether data/ is ready to play from: the manifest, code.bin, and the dump it
// points to (same size as when the data was prepared). Returns an empty string
// if so, or what's wrong; `dumpPath` gets the dump the data was made from.
// `templateDir`: also check the data was made from the albw-<region>.process.json
// this version ships (none: that check is skipped).
std::string CheckGameData(const std::filesystem::path& dataDir, std::string* dumpPath = nullptr,
                          const std::filesystem::path& templateDir = {});

// Returns an empty string on success, or a message for the player.
// `dumpProblem` (optional) says whether a failure was the dump's fault (not
// a file that can't be written or a missing template).
std::string PrepareGameData(const std::filesystem::path& rom, const std::filesystem::path& templateDir,
                            const std::filesystem::path& dataDir, bool* dumpProblem = nullptr);

}  // namespace albw
