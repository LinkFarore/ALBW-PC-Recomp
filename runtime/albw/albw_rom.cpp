// First-run preparation from the player's own ROM: see albw_rom.h.
#include "albw_rom.h"
#include "albw_utf8.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <fstream>
#include <span>
#include <vector>

namespace albw {

namespace {

constexpr uint64_t kMediaUnit = 0x200;

uint32_t U32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }

bool ReadAt(std::ifstream& f, uint64_t offset, void* out, size_t size) {
    f.seekg(static_cast<std::streamoff>(offset));
    f.read(static_cast<char*>(out), static_cast<std::streamsize>(size));
    return f.good();
}

// The ExeFS .code compression (a backwards LZ77).  Adapted from Azahar's
// LZSS_Decompress (src/core/file_sys/ncch_container.cpp, GPL-2.0-or-later).
bool DecompressCode(std::span<const uint8_t> in, std::vector<uint8_t>& out) {
    if (in.size() < 8) return false;
    const uint8_t* footer = in.data() + in.size() - 8;
    const uint32_t topAndBottom = U32(footer);
    const uint32_t extra = U32(footer + 4);
    out.assign(in.size() + extra, 0);
    const size_t top = (topAndBottom >> 24) & 0xFF;
    const size_t bottom = topAndBottom & 0xFFFFFF;
    if (top > in.size() || bottom > in.size()) return false;
    size_t o = out.size();
    size_t index = in.size() - top;
    const size_t stop = in.size() - bottom;
    std::memcpy(out.data(), in.data(), in.size());
    while (index > stop) {
        uint8_t control = in[--index];
        for (int i = 0; i < 8; i++) {
            if (index <= stop || index == 0 || o == 0) break;
            if (control & 0x80) {
                if (index < 2) return false;
                index -= 2;
                uint32_t segOffset = in[index] | (in[index + 1] << 8);
                const uint32_t segSize = ((segOffset >> 12) & 15) + 3;
                segOffset = (segOffset & 0x0FFF) + 2;
                if (o < segSize) return false;
                for (uint32_t j = 0; j < segSize; j++) {
                    if (o + segOffset >= out.size()) return false;
                    const uint8_t b = out[o + segOffset];
                    out[--o] = b;
                }
            } else {
                if (o < 1) return false;
                out[--o] = in[--index];
            }
            control <<= 1;
        }
    }
    return true;
}

std::string CantWrite(const std::filesystem::path& path, const std::error_code& ec) {
    return "can't write " + path.string() + (ec ? " (" + ec.message() + ")" : std::string()) +
           ". Move the game's folder somewhere you can write to, like Documents (not Program Files).";
}

}  // namespace

std::string CheckGameData(const std::filesystem::path& dataDir, std::string* dumpPath) {
    namespace fs = std::filesystem;
    std::ifstream in(dataDir / "process_manifest.json");
    if (!in) return "no game data yet";
    const auto manifest = nlohmann::json::parse(in, nullptr, false);
    if (manifest.is_discarded() || !manifest.contains("source")) return "the game data is damaged";
    const auto& source = manifest["source"];
    std::error_code ec;
    const auto codeSize = fs::file_size(dataDir / "code.bin", ec);
    if (ec || codeSize != source.value("code_bin_size", uint64_t(0))) return "the game data is incomplete";
    const std::string dump = source.value("romfs_image_path", std::string());
    if (dumpPath) *dumpPath = dump;
    const auto dumpSize = fs::file_size(Utf8Path(dump), ec);
    if (ec) return "the dump isn't at " + dump + " any more";
    if (dumpSize != source.value("romfs_image_file_size", uint64_t(0))) return "the dump at " + dump + " has changed";
    return {};
}

std::string PrepareGameData(const std::filesystem::path& rom, const std::filesystem::path& templatePath,
                            const std::filesystem::path& dataDir) {
    namespace fs = std::filesystem;
    std::ifstream f(rom, std::ios::binary);
    if (!f) return "can't open " + rom.string();
    uint8_t ncsd[0x200];
    if (!ReadAt(f, 0, ncsd, sizeof ncsd) || std::memcmp(ncsd + 0x100, "NCSD", 4) != 0)
        return rom.filename().string() + " is not a 3DS cartridge dump (.3ds/.cci)";
    const uint64_t base = U32(ncsd + 0x120) * kMediaUnit;
    uint8_t ncch[0x200];
    {
        // A dump cut short (a failed copy or download) passes every header check
        // and then fails deep in the game: compare its size with the partition's.
        std::error_code ec;
        const uint64_t have = fs::file_size(rom, ec);
        const uint64_t need = base + uint64_t(U32(ncsd + 0x124)) * kMediaUnit;
        if (!ec && have < need)
            return "the dump is incomplete: the file is " + std::to_string(have >> 20) + " MB, but the game in it needs " +
                   std::to_string(need >> 20) + " MB. Copy or dump it again.";
    }
    if (!ReadAt(f, base, ncch, sizeof ncch) || std::memcmp(ncch + 0x100, "NCCH", 4) != 0)
        return "the dump has no game partition";
    if ((ncch[0x18F] & 4) == 0)
        return "the dump is encrypted; make a decrypted dump of your cartridge (e.g. with GodMode9) and try again";
    if (std::memcmp(ncch + 0x150, "CTR-P-BZL", 9) == 0 && ncch[0x159] != 'E') {
        // Another region's A Link Between Worlds: its program code is laid out
        // differently, and the port is built from the USA version's.
        const char r = static_cast<char>(ncch[0x159]);
        const char* region = r == 'P' ? "European" : r == 'J' ? "Japanese" : r == 'K' ? "Korean" : "a non-USA";
        return std::string("this is the ") + region +
               " version of A Link Between Worlds. The port only works with the USA version "
               "(CTR-P-BZLE) for now. The USA version has English, French and Spanish text "
               "(Esc > Game > Game language).";
    }
    if (std::memcmp(ncch + 0x150, "CTR-P-BZLE", 10) != 0)
        return "this isn't A Link Between Worlds (USA, CTR-P-BZLE)";

    uint8_t exheader[0x400];
    if (!ReadAt(f, base + 0x200, exheader, sizeof exheader)) return "can't read the extended header";
    const bool compressed = exheader[0x0D] & 1;

    // ExeFS: .code and the icon.
    const uint64_t exefs = base + U32(ncch + 0x1A0) * kMediaUnit;
    uint8_t exefsHeader[0x200];
    if (!ReadAt(f, exefs, exefsHeader, sizeof exefsHeader)) return "can't read the ExeFS";
    {
        std::error_code ec;
        fs::create_directories(dataDir, ec);
        if (ec || !fs::is_directory(dataDir)) return CantWrite(dataDir, ec);
    }
    bool haveCode = false;
    for (int i = 0; i < 10; i++) {
        const uint8_t* e = exefsHeader + i * 16;
        char name[9] = {};
        std::memcpy(name, e, 8);
        if (name[0] == 0) continue;
        std::vector<uint8_t> data(U32(e + 12));
        if (!ReadAt(f, exefs + 0x200 + U32(e + 8), data.data(), data.size())) return "can't read the ExeFS";
        if (std::strcmp(name, ".code") == 0) {
            std::vector<uint8_t> code;
            if (compressed) {
                if (!DecompressCode(data, code)) return "the game code is damaged";
            } else {
                code = std::move(data);
            }
            std::ofstream out(dataDir / "code.bin", std::ios::binary);
            out.write(reinterpret_cast<const char*>(code.data()), static_cast<std::streamsize>(code.size()));
            if (!out) return CantWrite(dataDir / "code.bin", {});
            haveCode = true;
        } else if (std::strcmp(name, "icon") == 0) {
            std::ofstream(dataDir / "exefs_icon", std::ios::binary)
                .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        }
    }
    if (!haveCode) return "the dump has no game code";

    // RomFS: read in place from the dump (IVFC level 3).
    const uint64_t romfs = base + U32(ncch + 0x1B0) * kMediaUnit;
    uint8_t ivfc[0x60];
    if (!ReadAt(f, romfs, ivfc, sizeof ivfc) || std::memcmp(ivfc, "IVFC", 4) != 0) return "the RomFS is damaged";
    const uint64_t masterSize = U32(ivfc + 0x08);
    const uint64_t blockSize = uint64_t(1) << U32(ivfc + 0x4C);
    const uint64_t level3 = ((0x60 + masterSize + blockSize - 1) / blockSize) * blockSize;

    nlohmann::json manifest;
    {
        std::ifstream t(templatePath);
        if (!t) return "missing " + templatePath.string();
        manifest = nlohmann::json::parse(t, nullptr, false);
        if (manifest.is_discarded()) return "damaged " + templatePath.string();
    }
    const auto tmpl = manifest["source_template"];
    manifest.erase("source_template");
    manifest["source"] = {
        {"code_bin_path", "code.bin"},
        {"code_bin_sha256", tmpl["code_bin_sha256"]},
        {"code_bin_size", tmpl["code_bin_size"]},
        {"romfs_image_path", fs::weakly_canonical(fs::absolute(rom)).string()},
        {"romfs_image_file_size", fs::file_size(rom)},
        {"romfs_service_offset", romfs + level3},
        {"romfs_service_size", tmpl["romfs_service_size"]},
        {"layout_authority", tmpl["layout_authority"]},
    };
    std::ofstream out(dataDir / "process_manifest.json");
    out << manifest.dump(1);
    if (!out) return CantWrite(dataDir / "process_manifest.json", {});
    return {};
}

}  // namespace albw
