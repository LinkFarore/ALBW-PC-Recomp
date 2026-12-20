// albw --selftest [--soak MINUTES]
//
// Plays the game by itself and writes selftest/report.html: boots to the title,
// goes through the file select into the player's last save, walks, opens and
// closes the Items and Gear menus with the shortcuts, zooms the map, uses the
// controller pointer, goes through every page of the port's menu and every
// layout, changes resolution and texture settings, saves and loads a state,
// then presses random buttons for a few minutes.  Each step checks the
// picture (not black, not frozen) and the game's UI state, and the game runs
// in a separate process, so a crash or a hang is caught and reported with the
// step it happened in.  The player's saves are copied first; the test never
// writes to them.
#pragma once

#include <filesystem>

namespace albw {

// `userDir`: where the game keeps its saves and data (the program's folder,
// or RecompLauncher's data folder).
int RunSelfTest(const std::filesystem::path& userDir, int soakMinutes);

}  // namespace albw
