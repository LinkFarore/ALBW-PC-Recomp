// See albw_bflim.h.
#include "albw_bflim.h"

#include <algorithm>
#include <cstring>

namespace albw {

namespace {

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint64_t U64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}

uint32_t Rgba(int r, int g, int b, int a) {
    return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | uint32_t(a) << 24;
}

// Position of (x, y) inside an 8x8 tile.
int Morton(int x, int y) {
    int m = 0;
    for (int i = 0; i < 3; ++i) m |= ((x >> i) & 1) << (2 * i) | ((y >> i) & 1) << (2 * i + 1);
    return m;
}

int NextPow2(int v) {
    int p = 8;
    while (p < v) p *= 2;
    return p;
}

// NW4F texture formats (the 3DS ones).
enum Format : uint8_t {
    L8 = 0, A8 = 1, LA4 = 2, LA8 = 3, RGB565 = 5, RGB8 = 6, RGBA5551 = 7, RGBA4 = 8, RGBA8 = 9,
    ETC1 = 10, ETC1A4 = 11, L4 = 18, A4 = 19,
};

int BitsPerPixel(uint8_t format) {
    switch (format) {
    case L8: case A8: case LA4: case ETC1A4: return 8;
    case LA8: case RGB565: case RGBA5551: case RGBA4: return 16;
    case RGB8: return 24;
    case RGBA8: return 32;
    case ETC1: case L4: case A4: return 4;
    default: return 0;
    }
}

// One 4x4 ETC1 block into out[y * 4 + x] (RGB, alpha left 0).
void DecodeEtc1Block(uint64_t word, uint32_t out[16]) {
    static constexpr int kModifiers[8][2] = {{2, 8},   {5, 17},  {9, 29},  {13, 42},
                                             {18, 60}, {24, 80}, {33, 106}, {47, 183}};
    const uint32_t hi = uint32_t(word >> 32), lo = uint32_t(word);
    const bool diff = (hi >> 1) & 1, flip = hi & 1;
    const int table1 = (hi >> 5) & 7, table2 = (hi >> 2) & 7;
    int base1[3], base2[3];
    if (diff) {
        auto c5 = [](int v) { return (v << 3) | (v >> 2); };
        auto s3 = [](int v) { return v & 4 ? v - 8 : v; };
        const int r = (hi >> 27) & 31, g = (hi >> 19) & 31, b = (hi >> 11) & 31;
        const int dr = s3((hi >> 24) & 7), dg = s3((hi >> 16) & 7), db = s3((hi >> 8) & 7);
        base1[0] = c5(r), base1[1] = c5(g), base1[2] = c5(b);
        base2[0] = c5((r + dr) & 31), base2[1] = c5((g + dg) & 31), base2[2] = c5((b + db) & 31);
    } else {
        auto c4 = [](int v) { return (v << 4) | v; };
        base1[0] = c4((hi >> 28) & 15), base1[1] = c4((hi >> 20) & 15), base1[2] = c4((hi >> 12) & 15);
        base2[0] = c4((hi >> 24) & 15), base2[1] = c4((hi >> 16) & 15), base2[2] = c4((hi >> 8) & 15);
    }
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y) {
            const int i = x * 4 + y;
            const bool msb = (lo >> (16 + i)) & 1, lsb = (lo >> i) & 1;
            const bool second = flip ? y >= 2 : x >= 2;
            const int* base = second ? base2 : base1;
            int mod = kModifiers[second ? table2 : table1][lsb];
            if (msb) mod = -mod;
            out[y * 4 + x] = Rgba(std::clamp(base[0] + mod, 0, 255), std::clamp(base[1] + mod, 0, 255),
                                  std::clamp(base[2] + mod, 0, 255), 0);
        }
}

}  // namespace

namespace {

// The 3DS GPU's layout: 8x8 tiles in Morton order, rows bottom first, the
// texture padded to powers of two.  Returns the stored picture (pw x ph,
// row 0 the bottom one); empty if `available` is short.
std::vector<uint32_t> DecodeTiles(const uint8_t* data, size_t available, int pw, int ph, uint8_t format) {
    const int bpp = BitsPerPixel(format);
    if (bpp == 0 || size_t(pw) * ph * bpp / 8 > available) return {};
    std::vector<uint32_t> stored(size_t(pw) * ph);
    const uint8_t* p = data;
    if (format == ETC1 || format == ETC1A4) {
        uint32_t block[16];
        for (int ty = 0; ty < ph / 8; ++ty)
            for (int tx = 0; tx < pw / 8; ++tx)
                for (int b = 0; b < 4; ++b) {
                    const int bx = (b & 1) * 4, by = (b >> 1) * 4;
                    uint64_t alpha = ~uint64_t(0);
                    if (format == ETC1A4) {
                        alpha = U64(p);
                        p += 8;
                    }
                    DecodeEtc1Block(U64(p), block);
                    p += 8;
                    for (int x = 0; x < 4; ++x)
                        for (int y = 0; y < 4; ++y) {
                            const uint32_t a = uint32_t((alpha >> (4 * (x * 4 + y))) & 15) * 17;
                            stored[size_t(ty * 8 + by + y) * pw + tx * 8 + bx + x] = block[y * 4 + x] | a << 24;
                        }
                }
        return stored;
    }
    for (int ty = 0; ty < ph / 8; ++ty)
        for (int tx = 0; tx < pw / 8; ++tx) {
            const size_t tile = size_t(ty * (pw / 8) + tx) * 64;
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    const size_t i = tile + Morton(x, y);
                    const uint8_t* q = data + i * bpp / 8;
                    uint32_t c = 0;
                    switch (format) {
                    case L8: c = Rgba(q[0], q[0], q[0], 255); break;
                    case A8: c = Rgba(255, 255, 255, q[0]); break;
                    case LA4: c = Rgba((q[0] >> 4) * 17, (q[0] >> 4) * 17, (q[0] >> 4) * 17, (q[0] & 15) * 17); break;
                    case LA8: c = Rgba(q[1], q[1], q[1], q[0]); break;
                    case RGB565: {
                        const int v = U16(q);
                        c = Rgba(((v >> 11) & 31) * 255 / 31, ((v >> 5) & 63) * 255 / 63, (v & 31) * 255 / 31, 255);
                        break;
                    }
                    case RGB8: c = Rgba(q[2], q[1], q[0], 255); break;
                    case RGBA5551: {
                        const int v = U16(q);
                        c = Rgba(((v >> 11) & 31) * 255 / 31, ((v >> 6) & 31) * 255 / 31, ((v >> 1) & 31) * 255 / 31,
                                 (v & 1) * 255);
                        break;
                    }
                    case RGBA4: {
                        const int v = U16(q);
                        c = Rgba(((v >> 12) & 15) * 17, ((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17);
                        break;
                    }
                    case RGBA8: c = Rgba(q[3], q[2], q[1], q[0]); break;
                    case L4: case A4: {
                        const int v = (i & 1 ? data[i / 2] >> 4 : data[i / 2] & 15) * 17;
                        c = format == L4 ? Rgba(v, v, v, 255) : Rgba(255, 255, 255, v);
                        break;
                    }
                    }
                    stored[size_t(ty * 8 + y) * pw + tx * 8 + x] = c;
                }
        }
    return stored;
}

}  // namespace

Image DecodeBflim(const uint8_t* data, size_t size, std::string* error) {
    auto fail = [&](const char* why) {
        if (error) *error = why;
        return Image{};
    };
    // The FLIM header (0x14 bytes, little-endian) and its "imag" block
    // (0x14) end the file, after the image data.
    if (size < 0x28 || std::memcmp(data + size - 0x28, "FLIM", 4) != 0 || U16(data + size - 0x24) != 0xFEFF ||
        std::memcmp(data + size - 0x14, "imag", 4) != 0)
        return fail("not a BFLIM texture");
    const uint8_t* imag = data + size - 0x14;
    int w = U16(imag + 8), h = U16(imag + 10);
    const uint8_t format = imag[14], swizzle = imag[15];
    if (w == 0 || h == 0) return fail("an empty texture");
    if (BitsPerPixel(format) == 0) return fail("an unknown texture format");
    // Stored turned (see the header): decode the stored shape.
    const bool turned = swizzle == 4 || swizzle == 8;
    if (turned) std::swap(w, h);
    const int pw = NextPow2(w), ph = NextPow2(h);
    const std::vector<uint32_t> stored = DecodeTiles(data, size_t(imag - data), pw, ph, format);
    if (stored.empty()) return fail("the texture is cut short");

    // Rows bottom first: the picture is the bottom h rows, flipped.
    auto at = [&](int x, int y) { return stored[size_t(ph - 1 - y) * pw + x]; };  // y from the top, within h
    auto inPicture = [&](int x, int y) { return at(x, y + (ph - h)); };
    Image out;
    if (!turned) {
        out.Width = w, out.Height = h;
        out.Rgba.resize(size_t(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) out.Rgba[size_t(y) * w + x] = inPicture(x, y);
    } else {
        // The stored picture is w x h (already swapped); turn it back to h x w.
        out.Width = h, out.Height = w;
        out.Rgba.resize(size_t(w) * h);
        for (int y = 0; y < out.Height; ++y)
            for (int x = 0; x < out.Width; ++x)
                out.Rgba[size_t(y) * out.Width + x] = swizzle == 4
                                                          ? inPicture(w - 1 - y, h - 1 - x)   // transposed
                                                          : inPicture(y, h - 1 - x);          // a quarter turn
    }
    return out;
}

Image DecodeBchTexture(const uint8_t* data, size_t size, int index, std::string* error) {
    auto fail = [&](const char* why) {
        if (error) *error = why;
        return Image{};
    };
    if (size < 0x2C || std::memcmp(data, "BCH", 3) != 0) return fail("not a BCH file");
    auto u32 = [&](size_t at) { return uint32_t(data[at] | data[at + 1] << 8 | data[at + 2] << 16 | uint32_t(data[at + 3]) << 24); };
    const uint32_t commands = u32(0x10), dataStart = u32(0x14), commandBytes = u32(0x28);
    if (commands > size || commandBytes > size - commands || dataStart > size) return fail("a damaged BCH header");
    // The GPU commands set each texture unit's size (register 0x82),
    // address (0x85, from the data section) and format (0x8E): in that order.
    int found = -1;
    uint32_t dims = 0, address = 0;
    bool haveDims = false, haveAddress = false;
    for (size_t i = commands; i + 8 <= size_t(commands) + commandBytes;) {
        const uint32_t param = u32(i), cmd = u32(i + 4);
        i += 8;
        const uint32_t reg = cmd & 0xFFFF, extra = (cmd >> 20) & 0x7FF;
        const bool sequential = (cmd >> 31) != 0;
        for (uint32_t k = 0; k <= extra; ++k) {
            const uint32_t value = k == 0 ? param : (i + 4 <= size ? u32(i) : 0);
            if (k > 0) i += 4;
            const uint32_t r = sequential ? reg + k : reg;
            if (r == 0x82) dims = value, haveDims = true;
            if (r == 0x85) address = value, haveAddress = true;
            if (r == 0x8E && haveDims && haveAddress && ++found == index) {
                // PICA formats to the NW4F ones the decoder uses.
                static const uint8_t kFormats[] = {RGBA8, RGB8, RGBA5551, RGB565, RGBA4, LA8, 0xFF, L8,
                                                   A8,    LA4,  L4,       A4,     ETC1,  ETC1A4};
                const uint32_t pica = value & 0xF;
                if (pica >= sizeof kFormats || kFormats[pica] == 0xFF) return fail("an unknown texture format");
                const int w = int(dims >> 16 & 0x7FF), h = int(dims & 0x7FF);
                if (w < 8 || h < 8 || (w & 7) || (h & 7)) return fail("an odd texture size");
                const size_t at = size_t(dataStart) + address;
                if (at >= size) return fail("the texture is outside the file");
                const std::vector<uint32_t> stored = DecodeTiles(data + at, size - at, w, h, kFormats[pica]);
                if (stored.empty()) return fail("the texture is cut short");
                Image out;
                out.Width = w, out.Height = h;
                out.Rgba.resize(size_t(w) * h);
                // Unlike a BFLIM, these are stored top row first: the map
                // pictures read in order have Death Mountain at the top and
                // Kakariko on the left, as the game shows them (flipping the
                // rows put the mountains at the bottom).
                out.Rgba = stored;
                return out;
            }
        }
        if (extra & 1) i += 4;  // padding to 8 bytes
    }
    return fail("no such texture in the BCH file");
}

}  // namespace albw
