// albw.log next to the program: everything the console shows, and, if the
// game crashes, what crashed and where (module offsets, matched later
// against the unstripped build), so a crash report is one file to send.
#pragma once

#include <filesystem>

namespace albw {

// Copies the console output (stderr and stdout) to `path` as it's written.
void StartLogFile(const std::filesystem::path& path);
// On a crash: the exception, its address and a backtrace to the log, then a
// message box pointing at the log.
void InstallCrashHandler();

}  // namespace albw
