// See albw_font.h.
#include "albw_font.h"

#include "albw_romfs_patch.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace albw {

namespace {

// RocknRoll One (latin + latin-ext subsets merged) and Reggae One, embedded by
// CMake from runtime/third_party/fonts/.
#include "rocknroll_font.inc"  // kRocknRollTtf
#include "reggae_font.inc"    // kReggaeTtf (latin, latin-ext and cyrillic subsets)

constexpr int kScale = 4;          // the replacement sheet is this many times the game's
constexpr float kOutline = 5.5f;   // outline radius in replacement pixels (the game's is ~1.4 px)

uint32_t U32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

// Every file in a SARC, named or not (RegionBoot.szs keeps its fonts unnamed).
std::vector<std::vector<uint8_t>> SarcEntries(const std::vector<uint8_t>& d) {
    std::vector<std::vector<uint8_t>> out;
    if (d.size() < 0x20 || std::memcmp(d.data(), "SARC", 4) != 0) return out;
    const uint32_t headerLen = U16(&d[4]), dataOff = U32(&d[0x0C]);
    if (headerLen + 12 > d.size() || std::memcmp(&d[headerLen], "SFAT", 4) != 0) return out;
    const uint32_t count = U16(&d[headerLen + 6]);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = headerLen + 12 + 16 * size_t(i);
        if (at + 16 > d.size()) break;
        const uint32_t start = U32(&d[at + 8]), stop = U32(&d[at + 12]);
        if (stop < start || dataOff + size_t(stop) > d.size()) continue;
        out.emplace_back(d.begin() + dataOff + start, d.begin() + dataOff + stop);
    }
    return out;
}

struct Tglp {
    int CellW = 0, CellH = 0, Sheets = 0, Baseline = 0, Format = 0, Cols = 0, Rows = 0, W = 0, H = 0;
    uint32_t SheetSize = 0, Offset = 0;
};

size_t FindSection(const std::vector<uint8_t>& f, const char* magic) {
    for (size_t i = 0; i + 4 <= f.size(); ++i)
        if (std::memcmp(&f[i], magic, 4) == 0) return i;
    return std::string::npos;
}

bool ParseTglp(const std::vector<uint8_t>& f, Tglp* t) {
    const size_t i = FindSection(f, "TGLP");
    if (i == std::string::npos || i + 32 > f.size()) return false;
    t->CellW = f[i + 8], t->CellH = f[i + 9], t->Sheets = f[i + 10];
    t->SheetSize = U32(&f[i + 12]);
    t->Baseline = U16(&f[i + 16]), t->Format = U16(&f[i + 18]);
    t->Cols = U16(&f[i + 20]), t->Rows = U16(&f[i + 22]);
    t->W = U16(&f[i + 24]), t->H = U16(&f[i + 26]);
    t->Offset = U32(&f[i + 28]);
    return t->Format == 0x0B && t->W > 0 && t->H > 0 && t->Cols > 0 && t->Rows > 0 && t->Sheets > 0 &&
           size_t(t->Offset) + size_t(t->SheetSize) * t->Sheets <= f.size() &&
           t->SheetSize == uint32_t(t->W) * t->H / 2;
}

// Character code -> glyph index (CMAP sections: direct, table, scan).
std::map<uint32_t, int> ParseCmap(const std::vector<uint8_t>& f) {
    std::map<uint32_t, int> m;
    size_t i = FindSection(f, "CMAP");
    for (int guard = 0; i != std::string::npos && i + 20 <= f.size() && guard < 256; ++guard) {
        const uint32_t begin = U16(&f[i + 8]), end = U16(&f[i + 10]), method = U16(&f[i + 12]);
        const uint32_t next = U32(&f[i + 16]);
        const size_t p = i + 20;
        if (method == 0 && p + 2 <= f.size()) {
            const int first = U16(&f[p]);
            for (uint32_t c = begin; c <= end; ++c) m[c] = first + int(c - begin);
        } else if (method == 1) {
            for (uint32_t c = begin; c <= end && p + 2 * (c - begin) + 2 <= f.size(); ++c) {
                const int g = U16(&f[p + 2 * (c - begin)]);
                if (g != 0xFFFF) m[c] = g;
            }
        } else if (method == 2 && p + 2 <= f.size()) {
            const uint32_t n = U16(&f[p]);
            for (uint32_t k = 0; k < n && p + 2 + 4 * k + 4 <= f.size(); ++k)
                m[U16(&f[p + 2 + 4 * k])] = U16(&f[p + 4 + 4 * k]);
        }
        if (next < 8 || next - 8 <= i) break;
        i = next - 8;
    }
    return m;
}

// The A4 sheet as rows top to bottom (8x8 tiles in Morton order, as the 3DS keeps them).
std::vector<uint8_t> DecodeA4(const uint8_t* data, int w, int h) {
    std::vector<uint8_t> out(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int m = 0;
            for (int b = 0; b < 3; ++b) m |= ((x >> b) & 1) << (2 * b) | ((y >> b) & 1) << (2 * b + 1);
            const size_t tile = (size_t(y / 8) * (w / 8) + x / 8) * 32;
            const uint8_t byte = data[tile + m / 2];
            out[size_t(y) * w + x] = (m & 1) ? byte >> 4 : byte & 15;
        }
    }
    return out;
}

float Smooth(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

}  // namespace

FontReplacement BuildFontReplacementFromBffnt(const std::vector<uint8_t>& f, const unsigned char* ttf,
                                              std::string* report) {
    FontReplacement result;
    Tglp t;
    if (f.size() < 0x14 || std::memcmp(f.data(), "FFNT", 4) != 0 || !ParseTglp(f, &t)) {
        *report = "the game's font isn't in the expected form (FFNT, A4 sheets)";
        return result;
    }
    stbtt_fontinfo font{};
    if (ttf && !stbtt_InitFont(&font, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) {
        *report = "the built-in font didn't load";
        return result;
    }
    const auto cmap = ParseCmap(f);
    std::map<int, uint32_t> codeOf;  // glyph -> its first character
    for (const auto& [c, g] : cmap)
        if (!codeOf.count(g)) codeOf[g] = c;

    const int W = t.W * kScale, H = t.H * kScale;
    const int cw = t.CellW * kScale, ch = t.CellH * kScale;
    const int perSheet = t.Cols * t.Rows;
    std::vector<std::vector<uint8_t>> sheets;
    for (int s = 0; s < t.Sheets; ++s) sheets.push_back(DecodeA4(&f[t.Offset + size_t(s) * t.SheetSize], t.W, t.H));

    // The size: RocknRoll's capital H as tall as the game's (its letter
    // part, without the outline).
    float pixelScale = 0;
    if (ttf && cmap.count('H')) {
        const int g = cmap.at('H');
        const auto& sheet = sheets[g / perSheet];
        const int cx = (g % perSheet % t.Cols) * (t.CellW + 1) + 1, cy = (g % perSheet / t.Cols) * (t.CellH + 1) + 1;
        int top = t.CellH, bottom = -1;
        for (int y = 0; y < t.CellH; ++y)
            for (int x = 0; x < t.CellW; ++x)
                if (sheet[size_t(cy + y) * t.W + cx + x] >= 12) top = std::min(top, y), bottom = std::max(bottom, y);
        int x0, y0, x1, y1;
        if (bottom >= top && stbtt_GetCodepointBox(&font, 'H', &x0, &y0, &x1, &y1) && y1 > y0)
            pixelScale = float(bottom - top + 1) * kScale / float(y1 - y0);
    }
    if (ttf && pixelScale <= 0) {
        *report = "the game's font has no H to measure";
        return result;
    }

    std::vector<float> fill(size_t(cw) * ch), edge(size_t(cw) * ch);
    for (int s = 0; s < t.Sheets; ++s) {
        const auto& src = sheets[s];
        std::vector<float> out(size_t(W) * H, 0.0f);  // 0..15, top row first
        // Between cells: the game's padding, enlarged (empty in practice).
        for (int i = 0; i < perSheet; ++i) {
            const int g = s * perSheet + i;
            const int ox = (i % t.Cols) * (t.CellW + 1) + 1, oy = (i / t.Cols) * (t.CellH + 1) + 1;
            if (ox + t.CellW > t.W || oy + t.CellH > t.H) continue;
            auto orig = [&](int x, int y) -> float {
                x = std::clamp(x, 0, t.CellW - 1), y = std::clamp(y, 0, t.CellH - 1);
                return src[size_t(oy + y) * t.W + ox + x];
            };
            // The game's letter: its ink's horizontal middle.
            int inkL = t.CellW, inkR = -1;
            for (int y = 0; y < t.CellH; ++y)
                for (int x = 0; x < t.CellW; ++x)
                    if (orig(x, y) >= 9) inkL = std::min(inkL, x), inkR = std::max(inkR, x);
            if (inkR < 0) continue;  // blank (a space, or an unused cell)

            const auto code = codeOf.count(g) ? codeOf[g] : 0u;
            const int ttfGlyph = ttf && code ? stbtt_FindGlyphIndex(&font, int(code)) : 0;
            std::fill(fill.begin(), fill.end(), 0.0f);
            std::fill(edge.begin(), edge.end(), 0.0f);
            bool drawn = false;
            if (ttfGlyph != 0) {
                int bx0, by0, bx1, by1;
                stbtt_GetGlyphBitmapBox(&font, ttfGlyph, pixelScale, pixelScale, &bx0, &by0, &bx1, &by1);
                const int bw = bx1 - bx0, bh = by1 - by0;
                if (bw > 0 && bh > 0) {
                    std::vector<unsigned char> bmp(size_t(bw) * bh);
                    stbtt_MakeGlyphBitmap(&font, bmp.data(), bw, bh, bw, pixelScale, pixelScale, ttfGlyph);
                    const float centre = (inkL + inkR + 1) * 0.5f * kScale;
                    const int left = int(std::lround(centre - bw * 0.5f));
                    const int top = t.Baseline * kScale + by0;
                    for (int y = 0; y < bh; ++y)
                        for (int x = 0; x < bw; ++x) {
                            const int X = left + x, Y = top + y;
                            if (X >= 0 && X < cw && Y >= 0 && Y < ch) fill[size_t(Y) * cw + X] = bmp[size_t(y) * bw + x] / 255.0f;
                        }
                    // The outline: everything within kOutline of the letter.
                    const int r = int(std::ceil(kOutline + 1));
                    for (int y = 0; y < ch; ++y)
                        for (int x = 0; x < cw; ++x) {
                            const float v = fill[size_t(y) * cw + x];
                            if (v < 0.5f) continue;
                            for (int dy = -r; dy <= r; ++dy)
                                for (int dx = -r; dx <= r; ++dx) {
                                    const int X = x + dx, Y = y + dy;
                                    if (X < 0 || X >= cw || Y < 0 || Y >= ch) continue;
                                    const float a = std::clamp(kOutline + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
                                    float& e = edge[size_t(Y) * cw + X];
                                    e = std::max(e, a);
                                }
                        }
                    drawn = true;
                    ++result.Drawn;
                }
            }
            if (!drawn) {
                // The game's own letter, enlarged with clean edges: its two
                // levels (outline below 8, letter above) as separate masks.
                for (int y = 0; y < ch; ++y)
                    for (int x = 0; x < cw; ++x) {
                        const float fx = (x + 0.5f) / kScale - 0.5f, fy = (y + 0.5f) / kScale - 0.5f;
                        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
                        const float ax = fx - x0, ay = fy - y0;
                        auto both = [&](float* o, float* l) {
                            float vo = 0, vl = 0;
                            for (int k = 0; k < 4; ++k) {
                                const int X = x0 + (k & 1), Y = y0 + (k >> 1);
                                const float w = ((k & 1) ? ax : 1 - ax) * ((k >> 1) ? ay : 1 - ay);
                                const float v = orig(X, Y);
                                vo += w * std::min(1.0f, v / 8.0f);
                                vl += w * std::clamp((v - 8.0f) / 7.0f, 0.0f, 1.0f);
                            }
                            *o = vo, *l = vl;
                        };
                        float o, l;
                        both(&o, &l);
                        edge[size_t(y) * cw + x] = Smooth(0.3f, 0.6f, o);
                        fill[size_t(y) * cw + x] = Smooth(0.3f, 0.6f, l);
                    }
                ++result.Kept;
            }
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x) {
                    const float l = fill[size_t(y) * cw + x], o = std::max(edge[size_t(y) * cw + x], l);
                    out[size_t(oy * kScale + y) * W + ox * kScale + x] = 8.0f * o + 7.0f * l;
                }
        }
        FontSheetReplacement r;
        r.GuestBytes.assign(f.begin() + t.Offset + size_t(s) * t.SheetSize,
                            f.begin() + t.Offset + size_t(s + 1) * t.SheetSize);
        r.GuestWidth = uint32_t(t.W), r.GuestHeight = uint32_t(t.H);
        r.Width = uint32_t(W), r.Height = uint32_t(H);
        r.Rgba.assign(size_t(W) * H * 4, 0);
        for (int y = 0; y < H; ++y)  // bottom row first, as the renderer's textures are
            for (int x = 0; x < W; ++x)
                r.Rgba[(size_t(H - 1 - y) * W + x) * 4 + 3] =
                    uint8_t(std::lround(std::clamp(out[size_t(y) * W + x], 0.0f, 15.0f) * 17.0f));
        result.Sheets.push_back(std::move(r));
    }
    *report = std::to_string(result.Drawn) + " letters redrawn, " + std::to_string(result.Kept) +
              " of the game's own enlarged";
    return result;
}

FontReplacement BuildFontReplacement(RomFsPatcher& romfs, const std::string& regionFolder, TextFont choice,
                                     std::string* report) {
    const std::string path = regionFolder + "/RegionBoot.szs";
    const auto where = romfs.Find(path);
    if (!where) {
        *report = "text font: no " + path;
        return {};
    }
    const auto sarc = Yaz0Decode(romfs.Read(where->first, where->second));
    // Two fonts: the text (one big sheet of 18x24 cells) and the Hylian script
    // (one row of 18x23 cells).  The text font gets the chosen typeface, the
    // other keeps its own letters, enlarged.
    std::vector<std::vector<uint8_t>> fonts;
    for (auto& entry : SarcEntries(sarc)) {
        Tglp t;
        if (entry.size() >= 4 && std::memcmp(entry.data(), "FFNT", 4) == 0 && ParseTglp(entry, &t))
            fonts.push_back(std::move(entry));
    }
    if (fonts.empty()) {
        *report = "text font: no font found in " + path;
        return {};
    }
    std::sort(fonts.begin(), fonts.end(), [](const auto& a, const auto& b) {
        Tglp ta, tb;
        ParseTglp(a, &ta), ParseTglp(b, &tb);
        return size_t(ta.SheetSize) * ta.Sheets > size_t(tb.SheetSize) * tb.Sheets;
    });
    const unsigned char* ttf = choice == TextFont::ReggaeOne ? kReggaeTtf : kRocknRollTtf;
    const char* name = choice == TextFont::ReggaeOne ? "Reggae One" : "RocknRoll One";
    FontReplacement all;
    std::string part;
    all = BuildFontReplacementFromBffnt(fonts[0], ttf, &part);
    *report = std::string("text font ") + name + ": " + part;
    for (size_t i = 1; i < fonts.size(); ++i) {
        auto more = BuildFontReplacementFromBffnt(fonts[i], nullptr, &part);
        for (auto& sheet : more.Sheets) all.Sheets.push_back(std::move(sheet));
        all.Kept += more.Kept;
        *report += "; other font: " + part;
    }
    return all;
}

}  // namespace albw
