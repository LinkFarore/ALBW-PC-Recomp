// albw.log next to the program: everything the console shows, and, if the
// game crashes, what crashed and where (module offsets, matched later
// against the unstripped build), so a crash report is one file to send.
#pragma once

#include <filesystem>

namespace albw {

// Copies the console output (stderr and stdout) to `path` as it's written,
// and to `session` too when given (logs/albw_<date-time>.log: a bug report's
// log stays there after later starts, crashes included).
void StartLogFile(const std::filesystem::path& path, const std::filesystem::path& session = {});
// On a crash: the exception, its address and a backtrace to the log, then a
// message box pointing at the log.
void InstallCrashHandler();
// logs/albw_<now>.log, and keeping only the newest `keep` of those.
std::filesystem::path SessionLogPath(const std::filesystem::path& folder);
void PruneSessionLogs(const std::filesystem::path& folder, size_t keep = 10);

}  // namespace albw
