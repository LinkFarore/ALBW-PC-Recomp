// See albw_bflyt.h.
#include "albw_bflyt.h"

#include <cstring>

namespace albw {

namespace {

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
float F32(const uint8_t* p) {
    const uint32_t v = U32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

std::string CString(const uint8_t* p, size_t max) {
    size_t n = 0;
    while (n < max && p[n]) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

}  // namespace

bool Layout::Parse(const uint8_t* d, size_t size, std::string* error) {
    auto fail = [&](const char* why) {
        if (error) *error = why;
        mPanes.clear();
        mByName.clear();
        return false;
    };
    if (size < 0x14 || std::memcmp(d, "FLYT", 4) != 0 || U16(d + 4) != 0xFEFF) return fail("not a layout");
    mPanes.clear();
    mByName.clear();
    std::vector<std::string> textures;
    struct Material {
        std::string Texture;
        uint32_t Black = 0, White = 0xFFFFFFFF;
    };
    std::vector<Material> materials;
    std::vector<int> parents{-1};  // the open pane groups (pas1 ... pae1)
    int last = -1;
    size_t at = U16(d + 6);
    const int sections = U16(d + 0x10);
    for (int i = 0; i < sections && at + 8 <= size; ++i) {
        const uint8_t* s = d + at;
        const uint32_t length = U32(s + 4);
        if (length < 8 || at + length > size) return fail("a damaged layout");
        if (std::memcmp(s, "txl1", 4) == 0) {
            const int count = U16(s + 8);
            for (int t = 0; t < count && 12 + 4 * t + 4 <= int(length); ++t) {
                const uint32_t o = 12 + U32(s + 12 + 4 * t);
                std::string name = o < length ? CString(s + o, length - o) : "";
                if (name.size() > 6 && name.compare(name.size() - 6, 6, ".bflim") == 0) name.resize(name.size() - 6);
                textures.push_back(std::move(name));
            }
        } else if (std::memcmp(s, "mat1", 4) == 0) {
            const int count = U16(s + 8);
            for (int m = 0; m < count && 12 + 4 * m + 4 <= int(length); ++m) {
                const uint32_t o = U32(s + 12 + 4 * m);
                Material material;
                // Name (28), the black and white colours (RGBA bytes), flags
                // (texture maps in bits 0-1), then the texture maps (u16
                // texture, u8 wrap s, u8 wrap t).
                if (o <= length && length - o >= 0x24) material.Black = U32(s + o + 0x1C), material.White = U32(s + o + 0x20);
                if (o <= length && length - o >= 0x2C && (U32(s + o + 0x24) & 3) != 0) {
                    const uint16_t t = U16(s + o + 0x28);
                    if (t < textures.size()) material.Texture = textures[t];
                }
                materials.push_back(std::move(material));
            }
        } else if (std::memcmp(s, "pas1", 4) == 0) {
            parents.push_back(last);
        } else if (std::memcmp(s, "pae1", 4) == 0) {
            if (parents.size() > 1) parents.pop_back();
        } else if (length >= 0x54 && (std::memcmp(s, "pan1", 4) == 0 || std::memcmp(s, "pic1", 4) == 0 ||
                                      std::memcmp(s, "txt1", 4) == 0 || std::memcmp(s, "wnd1", 4) == 0 ||
                                      std::memcmp(s, "bnd1", 4) == 0 || std::memcmp(s, "prt1", 4) == 0)) {
            LayoutPane p;
            std::memcpy(p.Kind, s, 4);
            p.Parent = parents.back();
            p.Visible = s[8] & 1;
            // Origin: bits 0-1 horizontal (0 centre, 1 left, 2 right), bits
            // 2-3 vertical (0 centre, 1 top, 2 bottom).
            const int h = s[9] & 3, v = (s[9] >> 2) & 3;
            p.OriginX = h == 1 ? -1 : h == 2 ? 1 : 0;
            p.OriginY = v == 1 ? 1 : v == 2 ? -1 : 0;
            p.Alpha = s[10];
            p.Name = CString(s + 0x0C, 24);
            p.X = F32(s + 0x2C), p.Y = F32(s + 0x30);
            p.ScaleX = F32(s + 0x44), p.ScaleY = F32(s + 0x48);
            p.Width = F32(s + 0x4C), p.Height = F32(s + 0x50);
            if (std::memcmp(s, "pic1", 4) == 0 && length >= 0x88) {
                const uint16_t m = U16(s + 0x64);
                if (m < materials.size())
                    p.Texture = materials[m].Texture, p.Black = materials[m].Black, p.White = materials[m].White;
                if (s[0x66] > 0)
                    for (int c = 0; c < 4; ++c) p.U[c] = F32(s + 0x68 + 8 * c), p.V[c] = F32(s + 0x6C + 8 * c);
            }
            if (std::memcmp(s, "prt1", 4) == 0 && length >= 0x60) {
                // Property count, magnify x/y, then per property: the pane's
                // name (24), usage flags (4 bytes), and offsets (from this
                // section) to a pane, user data and basic info.  Basic info:
                // user data name (8), translate (3 floats), rotate (3),
                // scale (2), size (2), alpha; flag 0x08 says it moves.
                const uint32_t count = U32(s + 0x54);
                for (uint32_t k = 0; k < count && 0x60 + 40 * (k + 1) <= length; ++k) {
                    const uint8_t* e = s + 0x60 + 40 * k;
                    LayoutPane::Override o;
                    o.Pane = CString(e, 24);
                    const uint32_t basic = U32(e + 36);
                    if ((e[25] & 0x08) && basic && basic <= length && length - basic >= 52)
                        o.Moves = true, o.X = F32(s + basic + 8), o.Y = F32(s + basic + 12);
                    if (o.Moves) p.Overrides.push_back(std::move(o));
                }
            }
            last = int(mPanes.size());
            if (p.Parent < 0 && mPanes.empty()) mWidth = p.Width, mHeight = p.Height;  // the root pane
            mByName.emplace(p.Name, mPanes.size());
            mPanes.push_back(std::move(p));
        }
        at += length;
    }
    if (mPanes.empty()) return fail("a layout without panes");
    return true;
}

const LayoutPane* Layout::Find(std::string_view name) const {
    const auto it = mByName.find(name);
    return it == mByName.end() ? nullptr : &mPanes[it->second];
}

LayoutRect Layout::Rect(const LayoutPane& pane) const {
    // Up the parents: each one's position and scale apply to what's inside.
    float x = pane.X, y = pane.Y, sx = pane.ScaleX, sy = pane.ScaleY;
    for (int p = pane.Parent; p >= 0; p = mPanes[size_t(p)].Parent) {
        const LayoutPane& parent = mPanes[size_t(p)];
        x = parent.X + parent.ScaleX * x;
        y = parent.Y + parent.ScaleY * y;
        sx *= parent.ScaleX;
        sy *= parent.ScaleY;
    }
    const float w = pane.Width * sx, h = pane.Height * sy;
    LayoutRect r;
    r.Left = x - w * (pane.OriginX + 1) / 2;
    r.Right = r.Left + w;
    r.Top = y + h * (1 - pane.OriginY) / 2;
    r.Bottom = r.Top - h;
    return r;
}

}  // namespace albw
