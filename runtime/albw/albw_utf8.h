// File names as UTF-8 strings.
//
// Paths travel through the program as std::string in UTF-8 (what
// std::filesystem::path::string() gives with MinGW's libstdc++). Windows'
// narrow file functions (fopen, and std::fstream opened with a std::string)
// read a name in the ANSI code page instead, so a folder whose name has
// letters outside it (Cyrillic, Polish, Greek, Japanese ...) can't be opened.
// Open files through these instead.
#pragma once

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace albw {

// A path from a UTF-8 string.
inline std::filesystem::path Utf8Path(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

// std::fopen with a UTF-8 name.
inline std::FILE* OpenFile(const std::string& utf8, const char* mode) {
#ifdef _WIN32
    const std::wstring name = Utf8Path(utf8).wstring();
    const std::wstring wmode(mode, mode + std::strlen(mode));
    return _wfopen(name.c_str(), wmode.c_str());
#else
    return std::fopen(utf8.c_str(), mode);
#endif
}

}  // namespace albw
