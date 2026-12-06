// Prepares the game's data from the player's own decrypted cartridge dump:
// extracts code.bin and the icon, and writes process_manifest.json, which
// points the RomFS at the dump itself (nothing large is copied).  Nothing
// from the game ships with the port.
#pragma once

#include <filesystem>
#include <string>

namespace albw {

// Returns an empty string on success, or a message for the player.
std::string PrepareGameData(const std::filesystem::path& rom, const std::filesystem::path& templatePath,
                            const std::filesystem::path& dataDir);

}  // namespace albw
