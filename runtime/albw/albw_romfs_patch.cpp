// See albw_romfs_patch.h.
#include "albw_romfs_patch.h"

#include "albw_top_hud.h"

#include <cstring>

namespace albw {

namespace {

uint32_t U32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint64_t U64(const uint8_t* p) { return U32(p) | (uint64_t(U32(p + 4)) << 32); }

std::string Utf16Name(const uint8_t* p, uint32_t bytes) {
    std::string out;
    for (uint32_t i = 0; i + 1 < bytes; i += 2) {
        const uint16_t c = U16(p + i);
        out.push_back(c < 0x80 ? char(c) : '?');
    }
    return out;
}

}  // namespace

bool RomFsPatcher::Open(const std::filesystem::path& image, uint64_t viewOffset, uint64_t viewSize,
                        std::string* error) {
    mImage.open(image, std::ios::binary);
    mViewOffset = viewOffset;
    mViewSize = viewSize;
    if (!mImage) {
        if (error) *error = "can't open the RomFS image";
        return false;
    }
    // RomFS level 3: header, directory and file metadata tables.
    const auto header = Read(0, 0x28);
    if (header.size() != 0x28 || U32(header.data()) != 0x28) {
        if (error) *error = "unexpected RomFS header";
        return false;
    }
    const uint32_t dirMetaOff = U32(&header[0x0C]), dirMetaSize = U32(&header[0x10]);
    const uint32_t fileMetaOff = U32(&header[0x1C]), fileMetaSize = U32(&header[0x20]);
    const uint32_t dataOff = U32(&header[0x24]);
    mDataOffset = dataOff;
    mAppendEnd = (viewSize + 0xF) & ~uint64_t(0xF);
    const auto dirs = Read(dirMetaOff, dirMetaSize);
    const auto files = Read(fileMetaOff, fileMetaSize);
    if (dirs.size() != dirMetaSize || files.size() != fileMetaSize) {
        if (error) *error = "short RomFS metadata";
        return false;
    }
    // Walk the tree from the root directory (offset 0).
    std::vector<std::pair<uint32_t, std::string>> stack{{0, ""}};
    while (!stack.empty()) {
        auto [dirOffset, prefix] = stack.back();
        stack.pop_back();
        if (dirOffset + 0x18 > dirs.size()) continue;
        const uint8_t* d = &dirs[dirOffset];
        for (uint32_t f = U32(d + 0x0C); f != 0xFFFFFFFFU && f + 0x20 <= files.size();) {
            const uint8_t* e = &files[f];
            const uint32_t nameLen = U32(e + 0x1C);
            if (f + 0x20 + nameLen > files.size()) break;
            const std::string name = prefix + Utf16Name(e + 0x20, nameLen);
            mFiles[name] = {dataOff + U64(e + 0x08), U64(e + 0x10)};
            mFileEntries[name] = fileMetaOff + f;
            f = U32(e + 0x04);
        }
        for (uint32_t c = U32(d + 0x08); c != 0xFFFFFFFFU && c + 0x18 <= dirs.size();) {
            const uint8_t* e = &dirs[c];
            const uint32_t nameLen = U32(e + 0x14);
            if (c + 0x18 + nameLen > dirs.size()) break;
            stack.push_back({c, prefix + Utf16Name(e + 0x18, nameLen) + "/"});
            c = U32(e + 0x04);
        }
    }
    return true;
}

std::vector<std::string> RomFsPatcher::FilesUnder(const std::string& folder) const {
    std::vector<std::string> out;
    for (auto it = mFiles.lower_bound(folder); it != mFiles.end() && it->first.compare(0, folder.size(), folder) == 0; ++it)
        out.push_back(it->first);
    return out;
}

std::optional<std::pair<uint64_t, uint64_t>> RomFsPatcher::Find(const std::string& path) const {
    const auto it = mFiles.find(path);
    if (it == mFiles.end()) return std::nullopt;
    return it->second;
}

std::vector<uint8_t> RomFsPatcher::Read(uint64_t viewOffset, uint64_t size) {
    if (viewOffset > mViewSize) return {};
    size = std::min(size, mViewSize - viewOffset);
    std::vector<uint8_t> bytes(size);
    mImage.clear();
    mImage.seekg(static_cast<std::streamoff>(mViewOffset + viewOffset));
    mImage.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    bytes.resize(static_cast<size_t>(mImage.gcount()));
    return bytes;
}

void RomFsPatcher::Patch(uint64_t viewOffset, std::vector<uint8_t> bytes) { mPatches[viewOffset] = std::move(bytes); }

bool RomFsPatcher::ReplaceFile(const std::string& path, std::vector<uint8_t> bytes) {
    const auto entry = mFileEntries.find(path);
    if (entry == mFileEntries.end()) return false;
    const uint64_t at = mAppendEnd;
    const uint64_t size = bytes.size();
    mAppendEnd = (at + size + 0xF) & ~uint64_t(0xF);
    mPatches[at] = std::move(bytes);
    // The metadata entry: +0x08 data offset (from the data area), +0x10 size.
    std::vector<uint8_t> fields(16);
    const uint64_t rel = at - mDataOffset;
    for (int i = 0; i < 8; ++i) fields[i] = uint8_t(rel >> (8 * i)), fields[8 + i] = uint8_t(size >> (8 * i));
    Patch(entry->second + 0x08, std::move(fields));
    mFiles[path] = {at, size};
    return true;
}

void RomFsPatcher::Apply(uint64_t viewOffset, std::span<uint8_t> bytes) const {
    const uint64_t end = viewOffset + bytes.size();
    // Patches are small; start from the last one that begins before `end`.
    for (auto it = mPatches.begin(); it != mPatches.end() && it->first < end; ++it) {
        const uint64_t pStart = it->first, pEnd = pStart + it->second.size();
        if (pEnd <= viewOffset) continue;
        const uint64_t from = std::max(pStart, viewOffset), to = std::min(pEnd, end);
        std::memcpy(bytes.data() + (from - viewOffset), it->second.data() + (from - pStart), to - from);
    }
}

// ---- The HUD layout ------------------------------------------------------------

std::map<std::string, std::pair<uint32_t, uint32_t>> SarcFiles(const std::vector<uint8_t>& d) {
    std::map<std::string, std::pair<uint32_t, uint32_t>> out;
    if (d.size() < 0x20 || std::memcmp(d.data(), "SARC", 4) != 0) return out;
    const uint32_t headerLen = U16(&d[4]), dataOff = U32(&d[0x0C]);
    const uint32_t sfat = headerLen;
    if (sfat + 12 > d.size() || std::memcmp(&d[sfat], "SFAT", 4) != 0) return out;
    const uint32_t count = U16(&d[sfat + 6]);
    const uint32_t names = sfat + 12 + 16 * count + 8;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* n = &d[sfat + 12 + 16 * i];
        const uint32_t attr = U32(n + 4), start = U32(n + 8), stop = U32(n + 12);
        const uint32_t nameAt = names + (attr & 0xFFFFFF) * 4;
        if (!(attr >> 24) || nameAt >= d.size()) continue;
        const char* name = reinterpret_cast<const char*>(&d[nameAt]);
        out[std::string(name, strnlen(name, d.size() - nameAt))] = {dataOff + start, stop - start};
    }
    return out;
}

namespace {

// Pane name -> offset of its section inside a FLYT layout.
std::map<std::string, uint32_t> FlytPanes(const uint8_t* d, uint32_t size) {
    std::map<std::string, uint32_t> out;
    if (size < 0x14 || std::memcmp(d, "FLYT", 4) != 0) return out;
    uint32_t o = U16(d + 6);
    const uint32_t sections = U16(d + 0x10);
    for (uint32_t i = 0; i < sections && o + 8 <= size; ++i) {
        const uint32_t sectionSize = U32(d + o + 4);
        if (sectionSize < 8) break;
        static const char* kPanes[] = {"pan1", "pic1", "txt1", "wnd1", "bnd1", "prt1"};
        for (const char* kind : kPanes) {
            if (std::memcmp(d + o, kind, 4) == 0 && o + 0x54 <= size) {
                const char* name = reinterpret_cast<const char*>(d + o + 12);
                out[std::string(name, strnlen(name, 24))] = o;
            }
        }
        o += sectionSize;
    }
    return out;
}

std::vector<uint8_t> Floats(float x, float y) {
    std::vector<uint8_t> b(8);
    std::memcpy(b.data(), &x, 4);
    std::memcpy(b.data() + 4, &y, 4);
    return b;
}

// Pane animation keys in a FLAN file: for (pane, tag, target), the offset of
// each key's value (float) inside the file.  Keys are (frame, value[, slope]).
std::vector<uint32_t> FlanKeyValues(const uint8_t* d, uint32_t size, const std::string& pane, const char* tag,
                                    uint8_t target, std::vector<uint32_t>* slopes = nullptr) {
    std::vector<uint32_t> out;
    if (size < 0x14 || std::memcmp(d, "FLAN", 4) != 0) return out;
    uint32_t o = U16(d + 6);
    const uint32_t sections = U16(d + 0x10);
    for (uint32_t i = 0; i < sections && o + 8 <= size; ++i) {
        const uint32_t sectionSize = U32(d + o + 4);
        if (sectionSize < 8 || o + sectionSize > size) break;
        if (std::memcmp(d + o, "pai1", 4) == 0 && sectionSize >= 0x14) {
            const uint32_t contents = U16(d + o + 0xE), table = o + U32(d + o + 0x10);
            for (uint32_t c = 0; c < contents && table + 4 * c + 4 <= size; ++c) {
                const uint32_t cb = o + U32(d + table + 4 * c);
                if (cb + 32 > size) break;
                if (pane != std::string(reinterpret_cast<const char*>(d + cb), strnlen(reinterpret_cast<const char*>(d + cb), 28)))
                    continue;
                const uint32_t infos = d[cb + 28];
                for (uint32_t k = 0; k < infos && cb + 32 + 4 * k + 4 <= size; ++k) {
                    const uint32_t ib = cb + U32(d + cb + 32 + 4 * k);
                    if (ib + 8 > size || std::memcmp(d + ib, tag, 4) != 0) continue;
                    const uint32_t targets = d[ib + 4];
                    for (uint32_t t = 0; t < targets && ib + 8 + 4 * t + 4 <= size; ++t) {
                        const uint32_t tb = ib + U32(d + ib + 8 + 4 * t);
                        if (tb + 12 > size || d[tb + 1] != target) continue;
                        const uint32_t keys = U16(d + tb + 4), keySize = d[tb + 2] == 2 ? 12 : 8;
                        const uint32_t first = tb + U32(d + tb + 8);
                        for (uint32_t key = 0; key < keys && first + keySize * key + keySize <= size; ++key) {
                            out.push_back(first + keySize * key + 4);
                            // Hermite keys (12 bytes) carry a slope after the value.
                            if (keySize == 12 && slopes) slopes->push_back(first + keySize * key + 8);
                        }
                    }
                }
            }
        }
        o += sectionSize;
    }
    return out;
}

}  // namespace

std::string AddHudLayoutPatches(RomFsPatcher& patcher, const TopHudPositions* at, bool hideHearts, bool hideEnergy) {
    const auto arc = patcher.Find("Archive/Lyt_Game.arc");
    if (!arc) return "HUD layout: Lyt_Game.arc not found";
    const auto archive = patcher.Read(arc->first, arc->second);
    const auto files = SarcFiles(archive);
    const auto lyt = files.find("blyt/Gm_MainGameSceneT.bflyt");
    if (lyt == files.end() || lyt->second.first + lyt->second.second > archive.size())
        return "HUD layout: Gm_MainGameSceneT not found";
    const uint8_t* flyt = &archive[lyt->second.first];
    const auto panes = FlytPanes(flyt, lyt->second.second);

    // Top-screen coordinates: origin at the centre, y up, 400x240.  The
    // hearts sit in two rows at the bottom-left (y -107 and -121, x from
    // -154); the small keys above them (y -85).  They move to the top-left,
    // keys below them.  The animations that place them for the bottom
    // (below) are flattened to match.
    // Hidden panes: scaled to nothing (no animation of this layout scales
    // them, so they stay hidden).
    int hidden = 0;
    auto hide = [&](const std::string& name) {
        const auto it = panes.find(name);
        if (it == panes.end()) return;
        patcher.Patch(arc->first + lyt->second.first + it->second + 0x44, Floats(0.0f, 0.0f));
        ++hidden;
    };
    for (int i = 0; hideHearts && i < 20; ++i) {
        char name[16];
        std::snprintf(name, sizeof name, "L_Heart_%02d", i);
        hide(name);
    }
    for (int i = 0; hideHearts && i < 3; ++i) {
        char name[16];
        std::snprintf(name, sizeof name, "L_Effects_%02d", i);
        hide(name);
    }
    if (hideEnergy) {
        hide("L_HangonGauge_00");
        hide("L_HangonGaugeL_00");
    }
    if (!at) return "HUD layout: " + std::to_string(hidden) + " panes hidden";

    // Each piece where the HUD profile puts it (albw_top_hud.h; moved again
    // live when the player picks another profile).
    int moved = 0;
    auto move = [&](const std::string& name, float x, float y) {
        const auto it = panes.find(name);
        if (it == panes.end()) return;
        patcher.Patch(arc->first + lyt->second.first + it->second + 0x2C, Floats(x, y));
        ++moved;
    };
    auto numbered = [](const char* stem, int i) {
        char name[16];
        std::snprintf(name, sizeof name, "%s_%02d", stem, i);
        return std::string(name);
    };
    for (int i = 0; i < 20; ++i) move(numbered("L_Heart", i), at->HeartX[i], at->HeartY[i]);
    for (int i = 0; i < 3; ++i) move(numbered("L_Effects", i), at->EffectX[i], at->EffectY[i]);
    for (int i = 0; i < 5; ++i) move(numbered("L_Key", i), at->KeyX[i], at->KeyY[i]);
    move("L_HangonGauge_00", at->GaugeX, at->GaugeY);
    move("L_HangonGaugeL_00", at->GaugeLX, at->GaugeLY);
    move("N_Arrow_00", at->ArrowX, at->ArrowY);
    // The A prompt (52 px on the 3DS) becomes the bottom of the button
    // diamond the PC build draws, a little smaller.
    if (const auto it = panes.find("L_DoButton_00"); it != panes.end()) {
        const uint64_t a = arc->first + lyt->second.first + it->second;
        patcher.Patch(a + 0x2C, Floats(at->AX, at->AY));
        patcher.Patch(a + 0x44, Floats(0.72f, 0.72f));
        ++moved;
    }
    // Animations of the same layout (anim/Gm_MainGameSceneT_*.bflan), N_
    // panes holding the hearts (N_Position_00) and the whole HUD (N_InOut_00):
    //   AppearHangonGauge  hearts start 28 px left until the energy gauge
    //                      exists (it would push them off-screen): no shift.
    //   Position           lifts the hearts 14 px when there are two rows
    //                      (so the bottom row stays put): rows grow down now.
    //   Up / Down          lift the HUD 30 px over things at the bottom: not
    //                      wanted with the pieces anywhere.
    //   InOut              slides the HUD 100 px down to hide it: now a
    //                      one-pixel slide whose progress the PC build turns
    //                      into a fade (albw_top_hud.cpp), wherever the
    //                      pieces are.
    struct KeyPatch {
        const char* Anim;
        const char* Pane;
        uint8_t Target;  // FLPA: 0 translate x, 1 translate y
        float Scale;     // new value = old value * Scale
    };
    static constexpr KeyPatch kKeyPatches[] = {
        {"anim/Gm_MainGameSceneT_AppearHangonGauge.bflan", "N_Position_00", 0, 0.0f},
        {"anim/Gm_MainGameSceneT_Position.bflan", "N_Position_00", 1, 0.0f},
        {"anim/Gm_MainGameSceneT_Up.bflan", "N_InOut_00", 1, 0.0f},
        {"anim/Gm_MainGameSceneT_Down.bflan", "N_InOut_00", 1, 0.0f},
        {"anim/Gm_MainGameSceneT_InOut.bflan", "N_InOut_00", 1, kInOutSlide / 100.0f},
    };
    int keys = 0;
    for (const auto& patch : kKeyPatches) {
        const auto anim = files.find(patch.Anim);
        if (anim == files.end() || anim->second.first + anim->second.second > archive.size()) continue;
        const uint8_t* flan = &archive[anim->second.first];
        // The values and the slopes between them scale together (a slope
        // left as it was would overshoot the scaled values).
        std::vector<uint32_t> slopes;
        std::vector<uint32_t> places = FlanKeyValues(flan, anim->second.second, patch.Pane, "FLPA", patch.Target, &slopes);
        places.insert(places.end(), slopes.begin(), slopes.end());
        for (uint32_t place : places) {
            float value = 0;
            std::memcpy(&value, flan + place, 4);
            value *= patch.Scale;
            if (value == 0.0f) value = 0.0f;  // no -0
            std::vector<uint8_t> bytes(4);
            std::memcpy(bytes.data(), &value, 4);
            patcher.Patch(arc->first + anim->second.first + place, std::move(bytes));
            ++keys;
        }
    }
    return "HUD layout: " + std::to_string(moved) + " panes moved, " + std::to_string(hidden) + " hidden, " +
           std::to_string(keys) + " animation keys changed";
}

}  // namespace albw
