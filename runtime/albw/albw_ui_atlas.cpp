// See albw_ui_atlas.h.
#include "albw_ui_atlas.h"

#include "albw_romfs_patch.h"

#include <algorithm>
#include <cstring>
#include <cstdint>
#include <numeric>

namespace albw {

Image PackImages(const std::vector<const Image*>& images, std::vector<PackedRect>* rects, int width) {
    constexpr int kBorder = 2;
    rects->assign(images.size(), {});
    std::vector<size_t> order(images.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return images[a]->Height > images[b]->Height; });
    // Shelves, left to right.
    int x = 0, y = 0, shelf = 0;
    for (size_t i : order) {
        const int w = images[i]->Width + 2 * kBorder, h = images[i]->Height + 2 * kBorder;
        if (w > width) width = w;  // a texture wider than the atlas widens it
        if (x + w > width) {
            x = 0;
            y += shelf;
            shelf = 0;
        }
        (*rects)[i] = {x + kBorder, y + kBorder, images[i]->Width, images[i]->Height};
        x += w;
        shelf = std::max(shelf, h);
    }
    int height = 8;
    while (height < y + shelf) height *= 2;
    Image out;
    out.Width = width;
    out.Height = height;
    out.Rgba.assign(size_t(width) * height, 0);
    for (size_t i = 0; i < images.size(); ++i) {
        const Image& im = *images[i];
        const PackedRect& r = (*rects)[i];
        // Each pixel of the bordered area takes the nearest pixel of the image.
        for (int dy = -kBorder; dy < im.Height + kBorder; ++dy)
            for (int dx = -kBorder; dx < im.Width + kBorder; ++dx)
                out.Rgba[size_t(r.Y + dy) * width + r.X + dx] =
                    im.At(std::clamp(dx, 0, im.Width - 1), std::clamp(dy, 0, im.Height - 1));
    }
    return out;
}

std::string UiAtlas::Build(RomFsPatcher& romfs, const UiArtList& list) {
    Clear();
    const auto& art = list.Art;
    const auto& layouts = list.Layouts;
    // Each archive read and listed once.
    struct Archive {
        std::vector<uint8_t> Bytes;
        std::map<std::string, std::pair<uint32_t, uint32_t>> Files;
    };
    std::map<std::string, Archive> archives;
    auto file = [&](const std::string& path, const std::string& name) -> std::pair<const uint8_t*, size_t> {
        auto arc = archives.find(path);
        if (arc == archives.end()) {
            Archive a;
            if (const auto where = romfs.Find(path)) {
                a.Bytes = romfs.Read(where->first, where->second);
                if (a.Bytes.size() >= 4 && std::memcmp(a.Bytes.data(), "Yaz0", 4) == 0) a.Bytes = Yaz0Decode(a.Bytes);
                a.Files = SarcFiles(a.Bytes);
            }
            arc = archives.emplace(path, std::move(a)).first;
        }
        const auto f = arc->second.Files.find(name);
        if (f == arc->second.Files.end() || size_t(f->second.first) + f->second.second > arc->second.Bytes.size())
            return {nullptr, 0};
        return {arc->second.Bytes.data() + f->second.first, f->second.second};
    };

    std::string missing;
    auto note = [&](const std::string& what) { missing += (missing.empty() ? "" : ", ") + what; };
    std::map<std::string, Image> decoded;  // by archive:texture
    std::vector<std::string> keys;
    std::vector<Image> images;
    for (const auto& r : art) {
        const std::string id = r.Archive + ":" + r.Texture;
        auto it = decoded.find(id);
        if (it == decoded.end()) {
            Image image;
            if (r.Bch >= 0) {
                if (const auto where = romfs.Find(r.Archive)) {
                    const std::vector<uint8_t> bytes = romfs.Read(where->first, where->second);
                    image = DecodeBchTexture(bytes.data(), bytes.size(), r.Bch);
                }
            } else if (const auto [data, size] = file(r.Archive, "timg/" + r.Texture + ".bflim"); data) {
                image = DecodeBflim(data, size);
            }
            it = decoded.emplace(id, std::move(image)).first;
        }
        const Image& whole = it->second;
        const std::string key = r.Key.empty() ? r.Texture : r.Key;
        if (whole.Empty()) {
            note(key);
            continue;
        }
        Image image;
        if (r.W > 0) {
            if (r.X < 0 || r.Y < 0 || r.X + r.W > whole.Width || r.Y + r.H > whole.Height) {
                note(key);
                continue;
            }
            image.Width = r.W, image.Height = r.H;
            image.Rgba.resize(size_t(r.W) * r.H);
            for (int y = 0; y < r.H; ++y)
                for (int x = 0; x < r.W; ++x) image.Rgba[size_t(y) * r.W + x] = whole.At(r.X + x, r.Y + y);
        } else {
            image = whole;
        }
        if (r.Black != 0 || r.White != 0xFFFFFFFF) {
            for (uint32_t& texel : image.Rgba) {
                uint32_t mixed = 0;
                for (int shift = 0; shift < 32; shift += 8) {
                    const int t = (texel >> shift) & 0xFF, b = (r.Black >> shift) & 0xFF, w = (r.White >> shift) & 0xFF;
                    mixed |= uint32_t((b * (255 - t) + w * t + 127) / 255) << shift;
                }
                texel = mixed;
            }
        }
        keys.push_back(key);
        images.push_back(std::move(image));
    }
    for (const auto& [key, image] : list.Drawn) {
        if (image.Empty()) continue;
        keys.push_back(key);
        images.push_back(image);
    }
    // The port's lettering: Latin letters with the accents the European
    // languages use, and a little punctuation.
    std::u32string codes;
    for (char32_t c = 0x20; c < 0x7F; ++c) codes += c;
    for (char32_t c = 0xA0; c < 0x180; ++c) codes += c;
    codes += U"\u2018\u2019\u201C\u201D\u2026\u2013\u2014\u2022\u00D7\u2192\u0152\u0153";
    for (const char32_t c : list.Characters)
        if (c >= 0x180 && c < 0xE000 && codes.find(c) == std::u32string::npos) codes += c;
    struct PendingGlyph {
        std::string Font;
        UiGlyph Glyph;
        size_t Image = SIZE_MAX;
    };
    std::vector<PendingGlyph> pendingGlyphs;
    std::vector<uint8_t> gameFont;
    bool gameFontRead = false;
    for (const auto& f : list.Fonts) {
        UiGlyphSet set = RasterizeUiGlyphs(f.Font, f.PixelHeight, f.Outline, codes);
        if (set.Glyphs.empty()) {
            note(f.Key);
            continue;
        }
        // Letters the typeface hasn't got (Japanese, Korean): the game's own.
        std::u32string missing;
        {
            std::vector<char32_t> have;
            for (const auto& g : set.Glyphs) have.push_back(g.Code);
            std::sort(have.begin(), have.end());
            for (const char32_t c : codes)
                if (c >= 0x180 && !std::binary_search(have.begin(), have.end(), c)) missing += c;
        }
        if (!missing.empty() && !list.GameFontFolder.empty()) {
            if (!gameFontRead) gameFont = GameTextFont(romfs, list.GameFontFolder), gameFontRead = true;
            if (!gameFont.empty()) {
                UiGlyphSet extra = RasterizeGameGlyphs(gameFont, f.PixelHeight * 0.92f, f.Outline, missing);
                for (auto& g : extra.Glyphs) set.Glyphs.push_back(std::move(g));
            }
        }
        UiFont& font = mFonts[f.Key];
        font.PixelHeight = f.PixelHeight, font.Ascent = set.Ascent, font.LineHeight = set.LineHeight;
        for (auto& g : set.Glyphs) {
            PendingGlyph p{f.Key, std::move(g)};
            if (!p.Glyph.Picture.Empty()) {
                p.Image = images.size();
                keys.push_back(f.Key + ":" + std::to_string(uint32_t(p.Glyph.Code)));
                images.push_back(std::move(p.Glyph.Picture));
            }
            pendingGlyphs.push_back(std::move(p));
        }
    }
    std::vector<const Image*> pointers;
    for (const auto& im : images) pointers.push_back(&im);
    std::vector<PackedRect> rects;
    // Wider when there's a lot (Japanese and Korean letters), so it stays
    // a reasonable shape for the GPU.
    size_t area = 0;
    for (const auto& im : images) area += size_t(im.Width + 4) * (im.Height + 4);
    if (!images.empty()) mPixels = PackImages(pointers, &rects, area > size_t(1024) * 3072 ? 2048 : 1024);
    for (size_t i = 0; i < keys.size(); ++i) {
        const PackedRect& r = rects[i];
        UiSprite sprite{float(r.X) / mPixels.Width, float(r.Y) / mPixels.Height, float(r.X + r.W) / mPixels.Width,
                        float(r.Y + r.H) / mPixels.Height, r.W, r.H};
        // The opaque part (alpha over 1/8).
        const Image& im = images[i];
        int x0 = im.Width, y0 = im.Height, x1 = 0, y1 = 0;
        for (int y = 0; y < im.Height; ++y)
            for (int x = 0; x < im.Width; ++x)
                if ((im.At(x, y) >> 24) > 32) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
        if (x1 > x0) sprite.OpaqueX0 = x0, sprite.OpaqueY0 = y0, sprite.OpaqueX1 = x1, sprite.OpaqueY1 = y1;
        mSprites[keys[i]] = sprite;
    }
    for (const auto& p : pendingGlyphs) {
        UiFontGlyph g;
        g.Left = p.Glyph.Left, g.Top = p.Glyph.Top, g.Advance = p.Glyph.Advance;
        if (p.Image != SIZE_MAX) g.Sprite = Find(keys[p.Image]);
        mFonts[p.Font].Add(p.Glyph.Code, g);
    }
    for (const auto& r : layouts) {
        const auto [data, size] = file(r.Archive, "blyt/" + r.Layout + ".bflyt");
        Layout layout;
        if (!data || !layout.Parse(data, size)) {
            note(r.Layout);
            continue;
        }
        mLayouts.emplace(r.Layout, std::move(layout));
    }
    std::string report = "UI art: " + std::to_string(mSprites.size()) + " pictures in a " +
                         std::to_string(mPixels.Width) + "x" + std::to_string(mPixels.Height) + " atlas, " +
                         std::to_string(mLayouts.size()) + " layouts, " + std::to_string(mFonts.size()) + " fonts";
    if (!missing.empty()) report += "; not found: " + missing;
    return report;
}

const UiSprite* UiAtlas::Find(std::string_view key) const {
    const auto it = mSprites.find(key);
    return it == mSprites.end() ? nullptr : &it->second;
}

const UiFont* UiAtlas::FindFont(std::string_view key) const {
    const auto it = mFonts.find(key);
    return it == mFonts.end() ? nullptr : &it->second;
}

const Layout* UiAtlas::FindLayout(std::string_view name) const {
    const auto it = mLayouts.find(name);
    return it == mLayouts.end() ? nullptr : &it->second;
}

}  // namespace albw
