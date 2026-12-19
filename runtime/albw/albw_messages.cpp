// See albw_messages.h.
#include "albw_messages.h"

#include "albw_region.h"

#include <cstring>

namespace albw {

namespace {

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }

// Every file in a SARC, named or not (the text archives' are unnamed).
template <typename F>
void EachSarcFile(const std::vector<uint8_t>& d, F&& file) {
    if (d.size() < 0x20 || std::memcmp(d.data(), "SARC", 4) != 0) return;
    const uint32_t sfat = U16(&d[4]), dataStart = U32(&d[0x0C]);
    if (sfat + 12 > d.size()) return;
    const uint32_t count = U16(&d[sfat + 6]);
    for (uint32_t i = 0; i < count && sfat + 12 + 16 * i + 16 <= d.size(); ++i) {
        const uint32_t start = U32(&d[sfat + 12 + 16 * i + 8]), stop = U32(&d[sfat + 12 + 16 * i + 12]);
        if (stop < start || size_t(dataStart) + stop > d.size()) continue;
        file(&d[dataStart + start], size_t(stop - start));
    }
}

}  // namespace

std::string GameText::Load(RomFsPatcher& romfs, const std::string& archive, const std::vector<std::string>& prefixes) {
    const auto where = romfs.Find(archive);
    if (!where) return "game text: " + archive + " not found";
    return LoadArchive(Yaz0Decode(romfs.Read(where->first, where->second)), prefixes) + " from " + archive;
}

std::string GameText::LoadArchive(const std::vector<uint8_t>& sarc, const std::vector<std::string>& prefixes) {
    size_t before = mRaw.size();
    EachSarcFile(sarc, [&](const uint8_t* d, size_t size) {
        if (size < 0x20 || std::memcmp(d, "MsgStdBn", 8) != 0 || d[8] != 0xFF || d[9] != 0xFE) return;
        const uint8_t* lbl = nullptr;
        const uint8_t* txt = nullptr;
        size_t lblSize = 0, txtSize = 0;
        size_t p = 0x20;
        for (uint16_t s = 0, n = U16(d + 0x0E); s < n && p + 16 <= size; ++s) {
            const size_t length = U32(d + p + 4);
            if (p + 16 + length > size) return;
            if (std::memcmp(d + p, "LBL1", 4) == 0) lbl = d + p + 16, lblSize = length;
            if (std::memcmp(d + p, "TXT2", 4) == 0) txt = d + p + 16, txtSize = length;
            p = (p + 16 + length + 15) & ~size_t(15);
        }
        if (!lbl || !txt || lblSize < 4 || txtSize < 4) return;
        const uint32_t messages = U32(txt);
        if (4 + 4 * size_t(messages) > txtSize) return;
        auto raw = [&](uint32_t index) {
            const uint32_t start = U32(txt + 4 + 4 * index);
            const uint32_t stop = index + 1 < messages ? U32(txt + 4 + 4 * (index + 1)) : uint32_t(txtSize);
            return start < stop && stop <= txtSize ? std::vector<uint8_t>(txt + start, txt + stop) : std::vector<uint8_t>();
        };
        // Every label: the wanted ones kept, and what kind of file this is.
        bool items = false, upper = false, people = false;
        for (uint32_t b = 0, buckets = U32(lbl); b < buckets && 4 + 8 * size_t(b) + 8 <= lblSize; ++b) {
            uint32_t off = U32(lbl + 8 + 8 * b);
            for (uint32_t k = 0, count = U32(lbl + 4 + 8 * b); k < count && off < lblSize; ++k) {
                const uint8_t length = lbl[off];
                if (off + 1 + length + 4 > lblSize) break;
                const std::string label(reinterpret_cast<const char*>(lbl + off + 1), length);
                const uint32_t index = U32(lbl + off + 1 + length);
                off += 1 + length + 4;
                items = items || label.rfind("item_name_", 0) == 0;
                upper = upper || label.rfind("item_name_upper_", 0) == 0 || label.rfind("item_name__upper_", 0) == 0;
                people = people || label.rfind("npc_name_", 0) == 0;
                bool wanted = false;
                for (const auto& prefix : prefixes) wanted = wanted || label.rfind(prefix, 0) == 0;
                if (wanted && index < messages && !mRaw.count(label)) mRaw.emplace(label, raw(index));
            }
        }
        // The name tables (the game inserts names by their number).
        auto table = [&](std::vector<std::vector<uint8_t>>& t) {
            if (!t.empty()) return;
            for (uint32_t i = 0; i < messages; ++i) t.push_back(raw(i));
        };
        if (items) table(upper ? mItemNamesUpper : mItemNamesLower);
        if (people) table(mPeople);
    });
    // Resolved once (names filled in), for the menus to draw every frame.
    for (const auto& [label, raw] : mRaw) mText[label] = Resolve(raw);
    return "game text: " + std::to_string(mRaw.size() - before) + " messages";
}

std::u16string GameText::Resolve(const std::vector<uint8_t>& raw) const {
    std::u16string out;
    const uint8_t* p = raw.data();
    const size_t bytes = raw.size();
    for (size_t i = 0; i + 1 < bytes;) {
        const char16_t c = char16_t(U16(p + i));
        i += 2;
        if (c == 0) break;
        if (c == 0x0E) {
            // A tag: group, type, parameter length, parameters.
            if (i + 6 > bytes) break;
            const uint16_t group = U16(p + i), type = U16(p + i + 2), length = U16(p + i + 4);
            const uint8_t* params = p + i + 6;
            i += 6 + length;
            if (i > bytes) break;
            if (group == 2 && type == 2 && length >= 3) {
                // An item's name: its number, then capitalised or not.
                const auto& names = params[2] ? mItemNamesUpper : mItemNamesLower;
                if (params[0] < names.size()) out += Resolve(names[params[0]]);
            } else if (group == 2 && type == 0 && length >= 2) {
                // A person's name.
                const uint16_t who = U16(params);
                if (who < mPeople.size()) out += Resolve(mPeople[who]);
            }
            continue;
        }
        if (c == 0x0F) {  // a closing tag
            i += 4;
            continue;
        }
        // The font's button icons (A B X Y L R) stay, for the painter to
        // draw as the player's buttons (UiPainter::SetButtonGlyphs).
        if (c >= 0xE000 && c <= 0xE005) {
            out += c;
            continue;
        }
        if (c >= 0xE000 && c <= 0xF8FF) continue;  // other icons
        out += c;
    }
    return out;
}

const std::u16string& GameText::Get(std::string_view label) const {
    static const std::u16string kNone;
    const auto it = mText.find(label);
    return it == mText.end() ? kNone : it->second;
}

std::u32string GameText::Characters() const {
    std::u32string out;
    std::vector<bool> seen(0x110000);
    for (const auto& [label, text] : mText)
        for (size_t i = 0; i < text.size(); ++i) {
            char32_t c = text[i];
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
                c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00);
            if (c < seen.size() && !seen[c]) seen[c] = true, out += c;
        }
    return out;
}

std::string TextFolder(GameLanguage language) {
    const char* name = "English";
    switch (language) {
    case GameLanguage::French: name = "French"; break;
    case GameLanguage::Spanish: name = "Spanish"; break;
    case GameLanguage::German: name = "German"; break;
    case GameLanguage::Italian: name = "Italian"; break;
    case GameLanguage::Japanese: name = "Japanese"; break;
    case GameLanguage::Korean: name = "Korean"; break;
    default: break;
    }
    return std::string(ActiveRegion().TextPrefix) + name;
}

}  // namespace albw
