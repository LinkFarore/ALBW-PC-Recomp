// Messages that send the player to the Touch Screen, reworded for the PC.
//
// The game's text is in <region>_<language>/*.szs (US_English, EU_German, ...): Yaz0-compressed SARC archives of
// MSBT message files.  The few messages about the Touch Screen are found by
// label, their text is edited (substring replacements, so the colour and
// pause codes around the words stay), and the archive is rebuilt, compressed
// again and handed to the game in place of the original
// (RomFsPatcher::ReplaceFile).  Of the
// game's 15,000 English messages only these few mention the touch screen as
// a control; "touch the Triforce" and the like are left alone.
#include "albw_romfs_patch.h"
#include "albw_region.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

namespace {

uint32_t Le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
void Put32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; ++i) v[at + i] = uint8_t(x >> (8 * i));
}
void Put16(std::vector<uint8_t>& v, size_t at, uint16_t x) {
    v[at] = uint8_t(x);
    v[at + 1] = uint8_t(x >> 8);
}

}  // namespace

// ---- Yaz0 ----
std::vector<uint8_t> Yaz0Decode(const std::vector<uint8_t>& in) {
    if (in.size() < 16 || std::memcmp(in.data(), "Yaz0", 4) != 0) return {};
    const uint32_t size = (uint32_t(in[4]) << 24) | (in[5] << 16) | (in[6] << 8) | in[7];
    std::vector<uint8_t> out;
    out.reserve(size);
    size_t i = 16;
    while (out.size() < size && i < in.size()) {
        const uint8_t code = in[i++];
        for (int bit = 7; bit >= 0 && out.size() < size; --bit) {
            if (code & (1 << bit)) {
                if (i >= in.size()) return {};
                out.push_back(in[i++]);
            } else {
                if (i + 1 >= in.size()) return {};
                const uint8_t b1 = in[i++], b2 = in[i++];
                const size_t dist = (size_t(b1 & 0xF) << 8 | b2) + 1;
                size_t n = b1 >> 4;
                if (n == 0) {
                    if (i >= in.size()) return {};
                    n = in[i++] + 0x12;
                } else {
                    n += 2;
                }
                if (dist > out.size()) return {};
                for (size_t k = 0; k < n && out.size() < size; ++k) out.push_back(out[out.size() - dist]);
            }
        }
    }
    return out.size() == size ? out : std::vector<uint8_t>{};
}

namespace {

// Compressed again (greedy matching over hash chains), so the archive stays
// about the size the game expects to load.
std::vector<uint8_t> Yaz0Encode(const std::vector<uint8_t>& data) {
    std::vector<uint8_t> out{'Y', 'a', 'z', '0'};
    const uint32_t size = uint32_t(data.size());
    out.push_back(uint8_t(size >> 24));
    out.push_back(uint8_t(size >> 16));
    out.push_back(uint8_t(size >> 8));
    out.push_back(uint8_t(size));
    out.resize(16, 0);
    constexpr size_t kWindow = 0x1000, kMaxLen = 0x111, kChain = 64;
    std::vector<int32_t> head(1 << 16, -1), prev(data.size(), -1);
    auto hash = [&](size_t i) { return (data[i] << 8 ^ data[i + 1] << 4 ^ data[i + 2]) & 0xFFFF; };
    auto insert = [&](size_t i) {
        if (i + 2 >= data.size()) return;
        const uint32_t h = hash(i);
        prev[i] = head[h];
        head[h] = int32_t(i);
    };
    size_t i = 0;
    while (i < data.size()) {
        const size_t codeAt = out.size();
        out.push_back(0);
        uint8_t code = 0;
        for (int bit = 7; bit >= 0 && i < data.size(); --bit) {
            size_t bestLen = 0, bestDist = 0;
            if (i + 2 < data.size()) {
                int32_t cand = head[hash(i)];
                for (size_t steps = 0; cand >= 0 && steps < kChain; ++steps, cand = prev[cand]) {
                    const size_t dist = i - size_t(cand);
                    if (dist > kWindow) break;
                    size_t len = 0;
                    const size_t limit = std::min(kMaxLen, data.size() - i);
                    while (len < limit && data[size_t(cand) + len] == data[i + len]) ++len;
                    if (len > bestLen) bestLen = len, bestDist = dist;
                    if (len == limit) break;
                }
            }
            if (bestLen >= 3) {
                const size_t d = bestDist - 1;
                if (bestLen >= 0x12) {
                    out.push_back(uint8_t(d >> 8));
                    out.push_back(uint8_t(d));
                    out.push_back(uint8_t(bestLen - 0x12));
                } else {
                    out.push_back(uint8_t(((bestLen - 2) << 4) | (d >> 8)));
                    out.push_back(uint8_t(d));
                }
                for (size_t k = 0; k < bestLen; ++k) insert(i + k);
                i += bestLen;
            } else {
                code |= uint8_t(1 << bit);
                out.push_back(data[i]);
                insert(i);
                ++i;
            }
        }
        out[codeAt] = code;
    }
    return out;
}

// ---- The rewording ----
struct Edit {
    const char* Label;
    std::u16string_view From;  // may hold control codes (Japanese ruby: \x0E, 0, 0, size, ...)
    std::u16string_view To;
};
// English.
constexpr Edit kEditsEnglish[] = {
    // The lamp's item-get text.
    {"kandelaar", u"Equip it\non the Touch Screen.", u"Equip it\nfrom the Items menu."},
    // The Maiamai, about the Maiamai Map button.
    {"lgt_FieldLight35_Kinsta_Msg27", u"tap the ", u"open the "},
    {"lgt_FieldLight35_Kinsta_Msg27", u"icon on\nyour Touch Screen!", u"from\nyour map!"},
    // Ravio, about the Quick Equip slider.
    {"lgt_NpcRental_30", u"look at the lower screen?", u"look at the Items menu?"},
    // Naming a file (the PC version asks in a text box).
    {"T_Guide_00", u"Type on the Touch Screen.", u"Type a name."},
};
// French (the USA version's Canadian French): the same messages.
constexpr Edit kEditsFrench[] = {
    {"kandelaar", u"Équipez-la depuis l'écran tactile.", u"Équipez-la depuis le menu des objets."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"Toi toucher l'icône de la ", u"Toi ouvrir la "},
    {"lgt_FieldLight35_Kinsta_Msg27", u" sur l'écran tactile!", u" sur ta carte!"},
    {"lgt_NpcRental_30", u"Regarde l'écran tactile, tu veux?", u"Regarde le menu des objets, tu veux?"},
    {"T_Guide_00", u"Tapez un nom sur l'écran.", u"Tapez un nom."},
};
// Spanish (the USA version's Latin American Spanish).
constexpr Edit kEditsSpanish[] = {
    {"kandelaar", u"Utiliza la pantalla táctil\npara equiparte con ella.", u"Equípala desde\nel menú de objetos."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"¡Toca el icono del ", u"¡Abre el "},
    {"lgt_FieldLight35_Kinsta_Msg27", u"en\nla pantalla táctil, por favor!", u"desde\ntu mapa, por favor!"},
    {"lgt_NpcRental_30", u"a la pantalla táctil?", u"al menú de objetos?"},
    {"T_Guide_00", u"Escribe en la pantalla táctil.", u"Escribe un nombre."},
};
// The European version's French, German, Italian and Spanish (its English is
// the USA version's, word for word).
constexpr Edit kEditsEuFrench[] = {
    {"kandelaar", u"Équipez-la depuis l'écran tactile.", u"Équipez-la depuis le menu des objets."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"Touche l'icône de la ", u"Ouvre la "},
    {"lgt_FieldLight35_Kinsta_Msg27", u" sur l'écran tactile !", u" sur ta carte !"},
    {"lgt_NpcRental_30", u"Regarde l'écran tactile, tu veux ?", u"Regarde le menu des objets, tu veux ?"},
    {"T_Guide_00", u"Tapez un nom sur l'écran.", u"Tapez un nom."},
};
constexpr Edit kEditsEuGerman[] = {
    {"kandelaar", u"Rüste sie auf dem unteren\nBildschirm aus.", u"Rüste sie im\nGegenstandsmenü aus."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"drückst du ihr Touchscreen-Emblem!", u"öffnest du sie auf deiner Karte!"},
    {"lgt_NpcRental_30", u"Sieh mal auf den\nunteren Bildschirm!", u"Sieh mal ins\nGegenstandsmenü!"},
    {"T_Guide_00", u"Verwende den Touchscreen.", u"Gib einen Namen ein."},
};
constexpr Edit kEditsEuItalian[] = {
    {"kandelaar", u"Usa il touch screen per\nequipaggiarla.", u"Equipaggiala dal\nmenu degli oggetti."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"Tocca il pulshante della ", u"Apri la "},
    {"lgt_FieldLight35_Kinsta_Msg27", u"\nshul touch screen!", u"\nshulla tua mappa!"},
    {"lgt_NpcRental_30", u"Ti dispiace dare un'occhiata\nal touch screen?", u"Ti dispiace dare un'occhiata\nal menu degli oggetti?"},
    {"T_Guide_00", u"Digita sul touch screen.", u"Digita un nome."},
};
constexpr Edit kEditsEuSpanish[] = {
    {"kandelaar", u"Utiliza la pantalla táctil\npara equiparte con ella.", u"Equípala desde\nel menú de objetos."},
    {"lgt_FieldLight35_Kinsta_Msg27", u"¡Toca el icono del ", u"¡Abre el "},
    {"lgt_FieldLight35_Kinsta_Msg27", u"en\nla pantalla táctil, porfa!", u"desde\ntu mapa, porfa!"},
    {"lgt_NpcRental_30", u"a la pantalla táctil?", u"al menú de objetos?"},
    {"T_Guide_00", u"Escribe en la pantalla táctil.", u"Escribe un nombre."},
};
// Korean.
constexpr Edit kEditsKorean[] = {
    {"kandelaar", u"아래 화면을 이용해서 세팅해 보자", u"아이템 메뉴에서 세팅해 보자"},
    {"lgt_FieldLight35_Kinsta_Msg27", u"아래 화면의 「달삐 맵」 버튼을\n플리즈 터치!", u"지도에서 「달삐 맵」을\n플리즈 열어 봐!"},
    {"lgt_NpcRental_30", u"아래 화면을 봐 주시겠어요?", u"아이템 메뉴를 봐 주시겠어요?"},
    {"T_Guide_00", u"터치하여 입력해 주십시오", u"이름을 입력해 주십시오"},
};
// Japanese.  下画面 ("lower screen") carries ruby (reading) codes, so they're
// part of what's replaced: \x0E, group 0, type 0, size, base length, reading length, reading.
using namespace std::string_view_literals;
constexpr Edit kEditsJapanese[] = {
    {"kandelaar",
     u"\x0E\0\0\x08\x02\x04した下\x0E\0\0\x0A\x04\x06がめん画面を\x0E\0\0\x08\x02\x04つか使ってセットしてみよう"sv,
     u"アイテムメニューからセットしてみよう"sv},
    {"lgt_FieldLight35_Kinsta_Msg27",
     u"\x0E\0\0\x08\x02\x04した下\x0E\0\0\x0A\x04\x06がめん画面の「マイマイマップ」ボタンを\nタッチして"sv,
     u"マップから「マイマイマップ」を\n開いて"sv},
    {"lgt_NpcRental_30", u"\x0E\0\0\x08\x02\x04した下\x0E\0\0\x0A\x04\x06がめん画面を"sv, u"アイテムメニューを"sv},
    {"T_Guide_00", u"タッチで入力してください"sv, u"名前を入力してください"sv},
};
std::span<const Edit> gEdits = kEditsEnglish;

std::u16string Chars(const uint8_t* p, size_t bytes) {
    std::u16string s(bytes / 2, u'\0');
    for (size_t i = 0; i < s.size(); ++i) s[i] = char16_t(Le16(p + 2 * i));
    return s;
}

// Edits one MSBT; empty if nothing changed.
std::vector<uint8_t> EditMsbt(const uint8_t* d, size_t size, int* changed) {
    if (size < 0x20 || std::memcmp(d, "MsgStdBn", 8) != 0 || d[8] != 0xFF || d[9] != 0xFE || d[0x0C] != 1)
        return {};
    const uint16_t sections = Le16(d + 0x0E);
    // Section positions.
    struct Section {
        size_t Start, Size;  // data start (after the 16-byte header), data size
        char Magic[5];
    };
    std::vector<Section> list;
    size_t p = 0x20;
    for (uint16_t i = 0; i < sections && p + 16 <= size; ++i) {
        Section s{};
        std::memcpy(s.Magic, d + p, 4);
        s.Size = Le32(d + p + 4);
        s.Start = p + 16;
        if (s.Start + s.Size > size) return {};
        list.push_back(s);
        p = (s.Start + s.Size + 15) & ~size_t(15);
    }
    const Section* lbl = nullptr;
    size_t txtIndex = SIZE_MAX;
    for (size_t i = 0; i < list.size(); ++i) {
        if (!std::strcmp(list[i].Magic, "LBL1")) lbl = &list[i];
        if (!std::strcmp(list[i].Magic, "TXT2")) txtIndex = i;
    }
    if (!lbl || txtIndex == SIZE_MAX) return {};
    // Labels → message index.
    std::vector<std::pair<std::string, uint32_t>> labels;
    {
        const uint8_t* o = d + lbl->Start;
        const uint32_t buckets = Le32(o);
        for (uint32_t b = 0; b < buckets && 4 + 8 * b + 8 <= lbl->Size; ++b) {
            uint32_t count = Le32(o + 4 + 8 * b), off = Le32(o + 8 + 8 * b);
            for (uint32_t k = 0; k < count && off < lbl->Size; ++k) {
                const uint8_t len = o[off];
                if (off + 1 + len + 4 > lbl->Size) break;
                labels.push_back({std::string(reinterpret_cast<const char*>(o + off + 1), len),
                                  Le32(o + off + 1 + len)});
                off += 1 + len + 4;
            }
        }
    }
    const Section& txt = list[txtIndex];
    const uint8_t* t = d + txt.Start;
    const uint32_t count = Le32(t);
    if (4 + 4 * size_t(count) > txt.Size) return {};
    std::vector<std::u16string> texts(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t a = Le32(t + 4 + 4 * i), b = i + 1 < count ? Le32(t + 8 + 4 * i) : uint32_t(txt.Size);
        if (a > b || b > txt.Size) return {};
        texts[i] = Chars(t + a, b - a);
    }
    int edits = 0;
    for (const auto& e : gEdits) {
        for (const auto& [label, index] : labels) {
            if (label != e.Label || index >= count) continue;
            auto& s = texts[index];
            const std::u16string from(e.From);
            const auto at = s.find(from);
            if (at == std::u16string::npos) continue;
            s.replace(at, from.size(), std::u16string(e.To));
            ++edits;
        }
    }
    if (!edits) return {};
    *changed += edits;
    // The new TXT2 data.
    std::vector<uint8_t> txt2(4 + 4 * size_t(count));
    Put32(txt2, 0, count);
    for (uint32_t i = 0; i < count; ++i) {
        Put32(txt2, 4 + 4 * i, uint32_t(txt2.size()));
        for (char16_t c : texts[i]) {
            txt2.push_back(uint8_t(c));
            txt2.push_back(uint8_t(c >> 8));
        }
    }
    // Rebuild: header, then each section with its 16-byte header and 0xAB padding.
    std::vector<uint8_t> out(d, d + 0x20);
    for (size_t i = 0; i < list.size(); ++i) {
        const Section& s = list[i];
        const size_t head = out.size();
        out.insert(out.end(), d + s.Start - 16, d + s.Start);
        if (i == txtIndex) {
            Put32(out, head + 4, uint32_t(txt2.size()));
            out.insert(out.end(), txt2.begin(), txt2.end());
        } else {
            out.insert(out.end(), d + s.Start, d + s.Start + s.Size);
        }
        while (out.size() % 16) out.push_back(0xAB);
    }
    Put32(out, 0x12, uint32_t(out.size()));
    return out;
}

// Edits the MSBTs in a SARC; empty if nothing changed.
std::vector<uint8_t> EditSarc(const std::vector<uint8_t>& d, int* changed) {
    if (d.size() < 0x20 || std::memcmp(d.data(), "SARC", 4) != 0 || d[6] != 0xFF || d[7] != 0xFE) return {};
    const uint32_t dataStart = Le32(&d[0x0C]);
    if (std::memcmp(&d[0x14], "SFAT", 4) != 0) return {};
    const uint16_t nodes = Le16(&d[0x1A]);
    struct Node {
        uint32_t Start, End;
        std::vector<uint8_t> Data;
        uint32_t Align;
    };
    std::vector<Node> list(nodes);
    bool any = false;
    for (uint16_t i = 0; i < nodes; ++i) {
        const size_t at = 0x20 + 16 * size_t(i);
        if (at + 16 > d.size()) return {};
        Node& n = list[i];
        n.Start = Le32(&d[at + 8]);
        n.End = Le32(&d[at + 12]);
        if (n.Start > n.End || dataStart + size_t(n.End) > d.size()) return {};
        // Keep each file's alignment (the largest power of two its offset had, up to 0x80).
        n.Align = 4;
        while (n.Align < 0x80 && (n.Start % (n.Align * 2)) == 0) n.Align *= 2;
        auto edited = EditMsbt(&d[dataStart + n.Start], n.End - n.Start, changed);
        if (!edited.empty()) {
            n.Data = std::move(edited);
            any = true;
        } else {
            n.Data.assign(d.begin() + dataStart + n.Start, d.begin() + dataStart + n.End);
        }
    }
    if (!any) return {};
    std::vector<uint8_t> out(d.begin(), d.begin() + dataStart);
    // Files in their original order, re-placed.
    std::vector<size_t> order(nodes);
    for (size_t i = 0; i < nodes; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return list[a].Start < list[b].Start; });
    uint32_t cursor = 0;
    for (size_t i : order) {
        Node& n = list[i];
        cursor = (cursor + n.Align - 1) & ~(n.Align - 1);
        out.resize(dataStart + cursor, 0);
        out.insert(out.end(), n.Data.begin(), n.Data.end());
        Put32(out, 0x20 + 16 * i + 8, cursor);
        Put32(out, 0x20 + 16 * i + 12, cursor + uint32_t(n.Data.size()));
        cursor += uint32_t(n.Data.size());
    }
    Put32(out, 0x08, uint32_t(out.size()));
    return out;
}

}  // namespace

std::string AddTextPatches(RomFsPatcher& patcher, GameLanguage language) {
    const bool eu = std::string(ActiveRegion().TextPrefix) == "EU_";
    const char* langName = "English";
    gEdits = kEditsEnglish;
    switch (language) {
    case GameLanguage::French: langName = "French", gEdits = eu ? std::span<const Edit>(kEditsEuFrench) : kEditsFrench; break;
    case GameLanguage::Spanish: langName = "Spanish", gEdits = eu ? std::span<const Edit>(kEditsEuSpanish) : kEditsSpanish; break;
    case GameLanguage::German: langName = "German", gEdits = kEditsEuGerman; break;
    case GameLanguage::Italian: langName = "Italian", gEdits = kEditsEuItalian; break;
    case GameLanguage::Japanese: langName = "Japanese", gEdits = kEditsJapanese; break;
    case GameLanguage::Korean: langName = "Korean", gEdits = kEditsKorean; break;
    default: break;
    }
    const std::string folderName = std::string(ActiveRegion().TextPrefix) + langName + "/";
    if (gEdits.empty()) return "text: nothing to reword in " + folderName;
    const char* folder = folderName.c_str();
    static const char* kArchives[] = {"AttractionDark", "AttractionLight", "CaveDark", "CaveLight", "CrossBattle",
                                      "Demo", "FieldDark", "FieldLight", "IndoorDark", "IndoorLight", "LanguageBoot"};
    int messages = 0, archives = 0;
    for (const char* name : kArchives) {
        const std::string path = std::string(folder) + name + ".szs";
        const auto where = patcher.Find(path);
        if (!where) continue;
        const auto sarc = Yaz0Decode(patcher.Read(where->first, where->second));
        if (sarc.empty()) continue;
        auto edited = EditSarc(sarc, &messages);
        if (edited.empty()) continue;
        auto packed = Yaz0Encode(edited);
        if (Yaz0Decode(packed) != edited) continue;  // never hand the game a bad archive
        if (patcher.ReplaceFile(path, std::move(packed))) ++archives;
    }
    char line[96];
    std::snprintf(line, sizeof line, "text: %d messages reworded in %d archives", messages, archives);
    return line;
}

}  // namespace albw
