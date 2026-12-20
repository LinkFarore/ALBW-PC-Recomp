// First-run preparation from the player's own ROM: see albw_rom.h.
#include "albw_rom.h"

#include "albw_region.h"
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

std::string TemplateHash(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint64_t h = 1469598103934665603ULL;  // FNV-1a: only "is it the same file"
    for (unsigned char c : text) h = (h ^ c) * 1099511628211ULL;
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

std::string CheckGameData(const std::filesystem::path& dataDir, std::string* dumpPath,
                          const std::filesystem::path& templateDir) {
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
    // Made from the template this version ships (a new version may change it).
    if (!templateDir.empty()) {
        const std::string name = source.value("template_file", std::string());
        if (name.empty()) return "the game data is from an older version";
        if (TemplateHash(templateDir / name) != source.value("template_hash", std::string()))
            return "the game data is from another version";
    }
    return {};
}

std::string PrepareGameData(const std::filesystem::path& rom, const std::filesystem::path& templateDir,
                            const std::filesystem::path& dataDir, bool* dumpProblem) {
    namespace fs = std::filesystem;
    // Until said otherwise, a failure is about the dump the player gave.
    if (dumpProblem) *dumpProblem = true;
    auto notDump = [&](std::string message) {
        if (dumpProblem) *dumpProblem = false;
        return message;
    };
    std::ifstream f(rom, std::ios::binary);
    if (!f) return "can't open " + rom.string();
    // A cartridge dump (.3ds/.cci: NCSD) or an installable title (.cia) holding
    // the game's NCCH partition; either way the game is read from the file in place.
    uint8_t ncsd[0x200];
    if (!ReadAt(f, 0, ncsd, sizeof ncsd)) return "can't read " + rom.filename().string();
    uint64_t base = 0, partitionSize = 0;
    if (std::memcmp(ncsd + 0x100, "NCSD", 4) == 0) {
        base = U32(ncsd + 0x120) * kMediaUnit;
        partitionSize = uint64_t(U32(ncsd + 0x124)) * kMediaUnit;
    } else if (U32(ncsd) == 0x2020) {
        // CIA: header, certificates, ticket, TMD, then the contents (each section 64-byte aligned).
        const auto align = [](uint64_t x) { return (x + 63) & ~uint64_t(63); };
        const uint64_t certs = U32(ncsd + 0x08), ticket = U32(ncsd + 0x0C), tmd = U32(ncsd + 0x10);
        const uint64_t tmdAt = align(0x2020) + align(certs) + align(ticket);
        base = tmdAt + align(tmd);
        // The TMD's first content record: encrypted (type bit 0) and size.
        uint8_t sigType[4];
        if (!ReadAt(f, tmdAt, sigType, 4)) return "can't read the .cia";
        const uint32_t type = uint32_t(sigType[0]) << 24 | sigType[1] << 16 | sigType[2] << 8 | sigType[3];
        const uint64_t sig = type == 0x10003 ? 0x200 + 0x3C : type == 0x10004 ? 0x100 + 0x3C : 0x3C + 0x40;
        uint8_t record[0x30];
        if (!ReadAt(f, tmdAt + 4 + sig + 0xC4 + 64 * 0x24, record, sizeof record)) return "can't read the .cia";
        if (record[7] & 1)
            return "the .cia is encrypted (as the eShop sends it). Decrypt it first, e.g. with GodMode9 on a 3DS "
                   "(\"Decrypt file\"), and use the decrypted file";
        for (int i = 8; i < 16; ++i) partitionSize = partitionSize << 8 | record[i];
    } else {
        return rom.filename().string() + " is not a 3DS game dump (.3ds, .cci or a decrypted .cia)";
    }
    uint8_t ncch[0x200];
    {
        // A dump cut short (a failed copy or download) passes every header check
        // and then fails deep in the game: compare its size with the partition's.
        std::error_code ec;
        const uint64_t have = fs::file_size(rom, ec);
        const uint64_t need = base + partitionSize;
        if (!ec && have < need)
            return "the dump is incomplete: the file is " + std::to_string(have >> 20) + " MB, but the game in it needs " +
                   std::to_string(need >> 20) + " MB. Copy or dump it again.";
    }
    if (!ReadAt(f, base, ncch, sizeof ncch) || std::memcmp(ncch + 0x100, "NCCH", 4) != 0)
        return "the dump has no game partition";
    if ((ncch[0x18F] & 4) == 0)
        return "the dump is encrypted; make a decrypted dump (e.g. with GodMode9) and try again";
    if (std::memcmp(ncch + 0x150, "CTR-P-BZL", 9) != 0)
        return "this isn't A Link Between Worlds (its product code isn't CTR-P-BZLx)";
    const RegionInfo* region = RegionForProductLetter(static_cast<char>(ncch[0x159]));
    if (!region) return "this is a version of A Link Between Worlds the port doesn't know";
    if (!RegionIncluded(region->Region))
        return std::string("this is the ") + region->Name +
               " version of A Link Between Worlds, which this build doesn't include yet. It works with: " +
               IncludedRegionNames() + ".";
    const auto templatePath = templateDir / (std::string("albw-") + region->Key + ".process.json");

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
        if (ec || !fs::is_directory(dataDir)) return notDump(CantWrite(dataDir, ec));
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
            if (!out) return notDump(CantWrite(dataDir / "code.bin", {}));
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
        if (!t) return notDump("missing " + templatePath.string() + " (it comes with the program: unpack the whole download)");
        manifest = nlohmann::json::parse(t, nullptr, false);
        if (manifest.is_discarded()) return notDump("damaged " + templatePath.string());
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
        {"template_file", templatePath.filename().string()},
        {"template_hash", TemplateHash(templatePath)},
    };
    std::ofstream out(dataDir / "process_manifest.json");
    out << manifest.dump(1);
    if (!out) return notDump(CantWrite(dataDir / "process_manifest.json", {}));
    return {};
}

}  // namespace albw
