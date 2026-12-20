// See albw_font.h.
#include "albw_font.h"

#include "albw_romfs_patch.h"

#include <algorithm>
#include <array>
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

// One button icon into a cell's masks (`fill`: the text's colour, `edge`:
// the outline's), over the box (x0, y0)-(x1, y1) the game's icon fills, in
// replacement pixels: a ring in the text colour round a middle in the
// outline colour, with the symbol in the text colour; an outline outside.
void DrawButtonIcon(const ButtonIcon& icon, float x0, float y0, float x1, float y1, int cw, int ch,
                    std::vector<float>& fill, std::vector<float>& edge) {
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    const float rx = (x1 - x0) / 2 - kOutline * 0.6f, ry = (y1 - y0) / 2 - kOutline * 0.6f;
    const float ring = std::max(3.0f, rx * 0.16f);
    const bool round = icon.Kind == ButtonIcon::Shape::Round;
    const float corner = round ? 0 : std::min(rx, ry) * 0.45f;
    // Signed distance to the shape's border (negative inside).
    auto shape = [&](float x, float y) {
        if (round) return std::hypot((x - cx) / rx, (y - cy) / ry) * std::min(rx, ry) - std::min(rx, ry);
        const float qx = std::abs(x - cx) - (rx - corner), qy = std::abs(y - cy) - (ry - corner);
        return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - corner;
    };
    // The symbol's mask, 0..1, over the middle.
    std::vector<float> mark(size_t(cw) * ch, 0.0f);
    const float inner = std::min(rx, ry) - ring;  // the middle's half size
    const float stroke = std::max(2.5f, inner * 0.22f);
    auto segment = [&](float px, float py, float ax, float ay, float bx, float by) {
        const float dx = bx - ax, dy = by - ay;
        const float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
    };
    if (icon.Symbol != ButtonIcon::Mark::None) {
        const float k = inner * 0.62f;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                const float px = x + 0.5f, py = y + 0.5f;
                float d = 1e9f;
                switch (icon.Symbol) {
                case ButtonIcon::Mark::Cross:
                    d = std::min(segment(px, py, cx - k, cy - k, cx + k, cy + k),
                                 segment(px, py, cx - k, cy + k, cx + k, cy - k));
                    break;
                case ButtonIcon::Mark::Circle: d = std::abs(std::hypot(px - cx, py - cy) - k); break;
                case ButtonIcon::Mark::Triangle: {
                    const float ty = cy - k, by = cy + k * 0.62f, hx = k * 1.0f;
                    d = std::min({segment(px, py, cx, ty, cx - hx, by), segment(px, py, cx - hx, by, cx + hx, by),
                                  segment(px, py, cx + hx, by, cx, ty)});
                    break;
                }
                case ButtonIcon::Mark::Square: {
                    const float h = k * 0.85f;
                    d = std::min({segment(px, py, cx - h, cy - h, cx + h, cy - h), segment(px, py, cx + h, cy - h, cx + h, cy + h),
                                  segment(px, py, cx + h, cy + h, cx - h, cy + h), segment(px, py, cx - h, cy + h, cx - h, cy - h)});
                    break;
                }
                default: break;
                }
                mark[size_t(y) * cw + x] = std::clamp(stroke / 2 + 0.5f - d, 0.0f, 1.0f);
            }
    } else if (!icon.Label.empty()) {
        // The label in RocknRoll One, as large as fits the middle.
        stbtt_fontinfo font{};
        if (stbtt_InitFont(&font, kRocknRollTtf, stbtt_GetFontOffsetForIndex(kRocknRollTtf, 0))) {
            const float boxW = inner * (round ? 1.5f : 1.65f), boxH = inner * 1.75f;
            float scale = stbtt_ScaleForPixelHeight(&font, boxH);
            // The label's letters (UTF-8 to code points).
            std::u32string letters;
            for (size_t i = 0; i < icon.Label.size();) {
                const unsigned char b = static_cast<unsigned char>(icon.Label[i]);
                const int extra = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
                char32_t c = extra ? char32_t(b & (0x3F >> extra)) : char32_t(b);
                for (int k = 1; k <= extra && i + k < icon.Label.size(); ++k)
                    c = c << 6 | (static_cast<unsigned char>(icon.Label[i + k]) & 0x3F);
                letters += c;
                i += size_t(extra) + 1;
            }
            auto width = [&](float sc) {
                float w = 0;
                for (char32_t c : letters) {
                    int adv = 0, lsb = 0;
                    stbtt_GetCodepointHMetrics(&font, int(c), &adv, &lsb);
                    w += adv * sc;
                }
                return w;
            };
            if (width(scale) > boxW) scale *= boxW / width(scale);
            int ascent = 0, descent = 0, gap = 0;
            stbtt_GetFontVMetrics(&font, &ascent, &descent, &gap);
            // Capitals centred: the cap height is about 0.7 of the ascent.
            const float baseline = cy + ascent * scale * 0.35f;
            float pen = cx - width(scale) / 2;
            for (char32_t ch32 : letters) {
                const int c = int(ch32);
                int adv = 0, lsb = 0, bx0, by0, bx1, by1;
                stbtt_GetCodepointHMetrics(&font, c, &adv, &lsb);
                stbtt_GetCodepointBitmapBox(&font, c, scale, scale, &bx0, &by0, &bx1, &by1);
                const int bw = bx1 - bx0, bh = by1 - by0;
                if (bw > 0 && bh > 0) {
                    std::vector<unsigned char> bmp(size_t(bw) * bh);
                    stbtt_MakeCodepointBitmap(&font, bmp.data(), bw, bh, bw, scale, scale, c);
                    const int left = int(std::lround(pen)) + bx0, top = int(std::lround(baseline)) + by0;
                    for (int y = 0; y < bh; ++y)
                        for (int x = 0; x < bw; ++x) {
                            const int X = left + x, Y = top + y;
                            if (X >= 0 && X < cw && Y >= 0 && Y < ch)
                                mark[size_t(Y) * cw + X] = std::max(mark[size_t(Y) * cw + X], bmp[size_t(y) * bw + x] / 255.0f);
                        }
                }
                pen += adv * scale;
            }
        }
    }
    // Letters a little bolder, like the game's (2 px wider each way).
    if (icon.Symbol == ButtonIcon::Mark::None && !icon.Label.empty()) {
        const std::vector<float> thin = mark;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                float v = 0;
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int X = x + dx, Y = y + dy;
                        if (X >= 0 && X < cw && Y >= 0 && Y < ch && dx * dx + dy * dy <= 5)
                            v = std::max(v, thin[size_t(Y) * cw + X]);
                    }
                mark[size_t(y) * cw + x] = v;
            }
    }
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            const float d = shape(x + 0.5f, y + 0.5f);
            const float inside = std::clamp(0.5f - d, 0.0f, 1.0f);                 // the shape
            const float middle = std::clamp(0.5f - (d + ring), 0.0f, 1.0f);       // inside the ring
            const float outline = std::clamp(kOutline * 0.5f + 0.5f - d, 0.0f, 1.0f);  // just outside it
            const float m = mark[size_t(y) * cw + x] * middle;
            fill[size_t(y) * cw + x] = std::max(inside - middle, m);
            edge[size_t(y) * cw + x] = std::max(outline, middle);
        }
}

}  // namespace

FontReplacement BuildFontReplacementFromBffnt(const std::vector<uint8_t>& f, const unsigned char* ttf,
                                              std::string* report, const ButtonIcons& icons, bool keepPixels) {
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
            if (!drawn && icons.Use && code >= 0xE000 && code <= 0xE005) {
                int inkT = t.CellH, inkB = -1;
                for (int y = 0; y < t.CellH; ++y)
                    for (int x = 0; x < t.CellW; ++x)
                        if (orig(x, y) >= 9) inkT = std::min(inkT, y), inkB = std::max(inkB, y);
                DrawButtonIcon(icons.Icons[code - 0xE000], float(inkL * kScale), float(inkT * kScale),
                               float((inkR + 1) * kScale), float((inkB + 1) * kScale), cw, ch, fill, edge);
                drawn = true;
                ++result.Drawn;
            }
            if (!drawn && keepPixels) {
                // The game's letter exactly as it is, only larger (sampled
                // as the GPU would sample the original): the text looks the
                // same as without the replacement.
                for (int y = 0; y < ch; ++y)
                    for (int x = 0; x < cw; ++x) {
                        const float fx = (x + 0.5f) / kScale - 0.5f, fy = (y + 0.5f) / kScale - 0.5f;
                        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
                        const float ax = fx - x0, ay = fy - y0;
                        float v = 0;
                        for (int k = 0; k < 4; ++k)
                            v += ((k & 1) ? ax : 1 - ax) * ((k >> 1) ? ay : 1 - ay) * orig(x0 + (k & 1), y0 + (k >> 1));
                        out[size_t(oy * kScale + y) * W + ox * kScale + x] = v;
                    }
                ++result.Kept;
                continue;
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
                                     std::string* report, const ButtonIcons& icons) {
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
    const unsigned char* ttf = choice == TextFont::Game        ? nullptr
                               : choice == TextFont::ReggaeOne ? kReggaeTtf
                                                               : kRocknRollTtf;
    const char* name = choice == TextFont::Game ? "the game's" : choice == TextFont::ReggaeOne ? "Reggae One" : "RocknRoll One";
    FontReplacement all;
    std::string part;
    all = BuildFontReplacementFromBffnt(fonts[0], ttf, &part, icons, choice == TextFont::Game);
    *report = std::string("text font ") + name + ": " + part;
    // The Hylian script's font has no icons: with the game's letters it's
    // left as it is.
    for (size_t i = 1; i < fonts.size() && choice != TextFont::Game; ++i) {
        auto more = BuildFontReplacementFromBffnt(fonts[i], nullptr, &part);
        for (auto& sheet : more.Sheets) all.Sheets.push_back(std::move(sheet));
        all.Kept += more.Kept;
        *report += "; other font: " + part;
    }
    return all;
}

std::vector<uint8_t> GameTextFont(RomFsPatcher& romfs, const std::string& regionFolder) {
    const auto where = romfs.Find(regionFolder + "/RegionBoot.szs");
    if (!where) return {};
    std::vector<uint8_t> best;
    size_t bestSize = 0;
    for (auto& entry : SarcEntries(Yaz0Decode(romfs.Read(where->first, where->second)))) {
        Tglp t;
        if (entry.size() >= 4 && std::memcmp(entry.data(), "FFNT", 4) == 0 && ParseTglp(entry, &t) &&
            size_t(t.SheetSize) * t.Sheets > bestSize) {
            bestSize = size_t(t.SheetSize) * t.Sheets;
            best = std::move(entry);
        }
    }
    return best;
}

UiGlyphSet RasterizeGameGlyphs(const std::vector<uint8_t>& f, float pixelHeight, float outline,
                               const std::u32string& codes) {
    UiGlyphSet set;
    Tglp t;
    if (!ParseTglp(f, &t)) return set;
    const auto cmap = ParseCmap(f);
    // Widths: CWDH sections of (left, glyph width, advance) per glyph.
    std::map<int, std::array<int, 3>> widths;
    for (size_t i = FindSection(f, "CWDH"), guard = 0; i != std::string::npos && i + 16 <= f.size() && guard < 64;
         ++guard) {
        const int first = U16(&f[i + 8]), last = U16(&f[i + 10]);
        const uint32_t next = U32(&f[i + 12]);
        for (int g = first; g <= last && i + 16 + 3 * size_t(g - first) + 3 <= f.size(); ++g) {
            const uint8_t* e = &f[i + 16 + 3 * size_t(g - first)];
            widths[g] = {int(int8_t(e[0])), int(e[1]), int(e[2])};
        }
        if (next < 8 || next - 8 <= i) break;
        i = next - 8;
    }
    const float k = pixelHeight / float(t.CellH);
    set.Ascent = t.Baseline * k + outline;
    set.LineHeight = t.CellH * k * 1.1f;
    std::map<int, std::vector<uint8_t>> sheets;
    const int perSheet = t.Cols * t.Rows;
    const int pad = int(std::ceil(outline)) + 1;
    for (const char32_t code : codes) {
        const auto c = cmap.find(uint32_t(code));
        if (c == cmap.end()) continue;
        const int g = c->second;
        const auto w = widths.find(g);
        if (w == widths.end() || g / perSheet >= t.Sheets) continue;
        auto& sheet = sheets[g / perSheet];
        if (sheet.empty()) sheet = DecodeA4(&f[t.Offset + size_t(g / perSheet) * t.SheetSize], t.W, t.H);
        const int cell = g % perSheet, cx = (cell % t.Cols) * (t.CellW + 1), cy = (cell / t.Cols) * (t.CellH + 1);
        auto at = [&](float x, float y) {  // the cell, bilinear, 0..15
            x = std::clamp(x, 0.0f, float(t.CellW - 1)), y = std::clamp(y, 0.0f, float(t.CellH - 1));
            const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, t.CellW - 1), y1 = std::min(y0 + 1, t.CellH - 1);
            const float fx = x - x0, fy = y - y0;
            auto v = [&](int px, int py) { return float(sheet[size_t(cy + py) * t.W + cx + px]); };
            return (v(x0, y0) * (1 - fx) + v(x1, y0) * fx) * (1 - fy) + (v(x0, y1) * (1 - fx) + v(x1, y1) * fx) * fy;
        };
        UiGlyph out;
        out.Code = code;
        out.Advance = float(w->second[2]) * k;
        const int glyphW = std::min(w->second[1], t.CellW);
        if (glyphW > 0) {
            const int W = int(std::ceil(glyphW * k)) + 2 * pad, H = int(std::ceil(t.CellH * k)) + 2 * pad;
            out.Picture.Width = W, out.Picture.Height = H;
            out.Picture.Rgba.assign(size_t(W) * H, 0);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const float v = at((x - pad + 0.5f) / k - 0.5f, (y - pad + 0.5f) / k - 0.5f);
                    // The game's letters: ~8 the outline, 15 the letter.
                    const float fill = Smooth(0.35f, 0.65f, (v - 8) / 7), edge = std::min(1.0f, v / 8);
                    const float a = outline > 0 ? std::max(edge, fill) : fill;
                    const float share = a > 0 ? fill / a : 0;
                    const uint32_t c8 = uint32_t(std::lround(0x20 + (255 - 0x20) * share));
                    const uint32_t A = uint32_t(std::lround(255 * std::clamp(a, 0.0f, 1.0f)));
                    out.Picture.Rgba[size_t(y) * W + x] = c8 | c8 << 8 | c8 << 16 | A << 24;
                }
            out.Left = w->second[0] * k - pad;
            out.Top = -t.Baseline * k - pad;
        }
        set.Glyphs.push_back(std::move(out));
    }
    return set;
}

UiGlyphSet RasterizeUiGlyphs(TextFont choice, float pixelHeight, float outline, const std::u32string& codes) {
    UiGlyphSet set;
    const unsigned char* ttf = choice == TextFont::ReggaeOne ? kReggaeTtf : kRocknRollTtf;
    stbtt_fontinfo font{};
    if (!stbtt_InitFont(&font, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) return set;
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &gap);
    const float scale = stbtt_ScaleForPixelHeight(&font, pixelHeight);
    set.Ascent = ascent * scale + outline;
    set.LineHeight = (ascent - descent + gap) * scale;
    const int pad = int(std::ceil(outline)) + 1;
    for (const char32_t code : codes) {
        const int glyph = stbtt_FindGlyphIndex(&font, int(code));
        if (glyph == 0 && code != U' ') continue;
        UiGlyph g;
        g.Code = code;
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&font, glyph, &advance, &bearing);
        g.Advance = advance * scale;
        int x0, y0, x1, y1;
        stbtt_GetGlyphBitmapBox(&font, glyph, scale, scale, &x0, &y0, &x1, &y1);
        const int bw = x1 - x0, bh = y1 - y0;
        if (bw > 0 && bh > 0) {
            std::vector<unsigned char> bmp(size_t(bw) * bh);
            stbtt_MakeGlyphBitmap(&font, bmp.data(), bw, bh, bw, scale, scale, glyph);
            const int W = bw + 2 * pad, H = bh + 2 * pad;
            std::vector<float> fill(size_t(W) * H, 0.0f), edge(size_t(W) * H, 0.0f);
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) fill[size_t(y + pad) * W + x + pad] = bmp[size_t(y) * bw + x] / 255.0f;
            // The outline: coverage spread by `outline` pixels.
            const int r = int(std::ceil(outline + 1));
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const float v = fill[size_t(y) * W + x];
                    if (v <= 0.0f) continue;
                    for (int dy = -r; dy <= r; ++dy)
                        for (int dx = -r; dx <= r; ++dx) {
                            const int X = x + dx, Y = y + dy;
                            if (X < 0 || X >= W || Y < 0 || Y >= H) continue;
                            const float a = std::clamp(outline + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f) * v;
                            float& e = edge[size_t(Y) * W + X];
                            e = std::max(e, a);
                        }
                }
            g.Picture.Width = W, g.Picture.Height = H;
            g.Picture.Rgba.resize(size_t(W) * H);
            for (size_t i = 0; i < g.Picture.Rgba.size(); ++i) {
                // White over a dark outline (premultiplied mix, then straight).
                const float f = fill[i], e = std::max(edge[i], f);
                const float a = e;
                const float c = a > 0 ? f / a : 0;  // the share of white
                const uint32_t v = uint32_t(std::lround(0x20 + (255 - 0x20) * c));  // outline 0x20 .. white
                const uint32_t A = uint32_t(std::lround(255 * a));
                g.Picture.Rgba[i] = v | v << 8 | v << 16 | A << 24;
            }
            g.Left = float(x0 - pad);
            g.Top = float(y0 - pad);
        }
        set.Glyphs.push_back(std::move(g));
    }
    return set;
}

}  // namespace albw
