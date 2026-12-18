// See albw_layout.h.
#include "albw_layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace albw {

namespace {

using albw_gpu::ScreenLayout;
using albw_gpu::ScreenQuad;
using albw_gpu::ScreenRect;

constexpr float kTopW = 400, kTopH = 240, kBottomW = 320, kBottomH = 240;

// Pieces of the bottom screen in the field (bottom-screen pixels), measured
// on the native build (Lorule field).
struct Crop {
    float X0, Y0, X1, Y1;
};
constexpr Crop Circle(float cx, float cy, float r) { return {cx - r, cy - r, cx + r, cy + r}; }
constexpr Crop kRupees{256, 4, 319, 28};
constexpr Crop kRingX = Circle(289, 76, 28), kLabelX = Circle(265, 50, 7.5f);
constexpr Crop kRingY = Circle(289, 140, 28), kLabelY = Circle(265, 114, 7.5f);
constexpr Crop kItemB{287.5f, 178.5f, 313.5f, 205.5f}, kLabelB = Circle(287, 180.5f, 6.5f);
constexpr Crop kMap{57, 17, 233, 191};  // the map itself, inside its parchment border
// In a dungeon the touch screen shows the dungeon's map on blue stone: its
// name above, the map in an inset, the floor list (2F / 1F / B1...) on the
// left.  The field crop above cut the name and the floors in half.
constexpr Crop kDungeonMap{70, 26, 252, 202};    // the inset with the map
constexpr Crop kDungeonFloors{4, 36, 66, 168};   // up to four floors, the current one lit
// Irene's bell, left end of the bottom bar (mode 13 only).
constexpr Crop kBell{3, 215, 57, 238};

// Colours (0xAABBGGRR) matched to the touch screen's rings.
constexpr uint32_t kGold = 0xFF2C7AA6, kDarkWood = 0xFF10263A, kShadow = 0x80000000;

ScreenRect Place(const Crop& c, float x, float y, float scale, float opacity = 1.0f) {
    ScreenRect r;
    r.X = x;
    r.Y = y;
    r.W = (c.X1 - c.X0) * scale;
    r.H = (c.Y1 - c.Y0) * scale;
    r.Opacity = opacity;
    r.SrcX0 = c.X0 / kBottomW;
    r.SrcX1 = c.X1 / kBottomW;
    r.SrcY0 = c.Y0 / kBottomH;
    r.SrcY1 = c.Y1 / kBottomH;
    return r;
}

// A crop centred on (cx, cy).
ScreenRect PlaceAt(const Crop& c, float cx, float cy, float scale, albw_gpu::Mask shape, float radius = 0) {
    ScreenRect r = Place(c, 0, 0, scale);
    r.X = cx - r.W / 2;
    r.Y = cy - r.H / 2;
    r.Shape = shape;
    r.Radius = radius;
    return r;
}

ScreenQuad Solid(float x, float y, float w, float h, uint32_t color, albw_gpu::Mask shape, float radius = 0) {
    ScreenQuad q;
    q.Screen = -1;
    q.Color = color;
    q.Rect.X = x, q.Rect.Y = y, q.Rect.W = w, q.Rect.H = h;
    q.Rect.Shape = shape;
    q.Rect.Radius = radius;
    return q;
}

ScreenQuad Disc(float cx, float cy, float r, uint32_t color) {
    return Solid(cx - r, cy - r, 2 * r, 2 * r, color, albw_gpu::Mask::Ellipse);
}

// The field HUD drawn over the top screen: s = window pixels per top-screen
// pixel, (ox, oy) = the top screen's corner.  The game's own top-screen HUD
// is moved by the layout patch (albw_romfs_patch.cpp) to match: hearts
// top-left, the A prompt at the bottom of the button diamond.
void AddFieldHud(ScreenLayout& l, float s, float ox, float oy, const LayoutState& state) {
    const HudVisibility& vis = state.Hud;
    using albw_gpu::Mask;
    // Positions in the top screen's 400x240 (stretched with widescreen, so
    // the diamond stays around the game's A prompt); sizes aren't stretched.
    auto X = [&](float x) { return ox + x * s * state.TopStretch; };
    auto Y = [&](float y) { return oy + y * s; };
    float alpha = 1;  // the piece being added
    auto push = [&](ScreenQuad q) {
        q.Rect.Opacity *= alpha;
        if (q.Rect.Opacity > 0.01f) l.Extra.push_back(q);
    };
    auto add = [&](const ScreenRect& r) { push({1, r}); };

    // Button diamond, top-right, laid out like a controller's face buttons:
    // X top, Y left, B right (the A prompt, bottom, is the game's own).
    const float ring = 0.56f * s;  // window pixels per touch-screen pixel
    const float rr = 28 * ring;    // ring radius
    struct Button {
        float Cx, Cy;
    };
    const Button bx{346, 22}, by{314, 54}, bb{378, 54};
    auto label = [&](const Crop& c, float cx, float cy) {
        push(Disc(cx, cy, 7.5f * ring + 1.0f * s, kShadow));
        add(PlaceAt(c, cx, cy, ring, Mask::Ellipse));
    };
    for (const auto& [b, ringCrop, labelCrop, a] :
         {std::tuple{bx, kRingX, kLabelX, vis.X}, std::tuple{by, kRingY, kLabelY, vis.Y}}) {
        alpha = a;
        push(Disc(X(b.Cx), Y(b.Cy), rr + 1.5f * s, kShadow));
        add(PlaceAt(ringCrop, X(b.Cx), Y(b.Cy), ring, Mask::Ellipse));
        label(labelCrop, X(b.Cx) - 24 * ring, Y(b.Cy) - 26 * ring);
    }
    // B: the touch screen shows the sword without a ring; draw one to match.
    alpha = vis.B;
    push(Disc(X(bb.Cx), Y(bb.Cy), rr + 1.5f * s, kShadow));
    push(Disc(X(bb.Cx), Y(bb.Cy), rr, kGold));
    push(Disc(X(bb.Cx), Y(bb.Cy), rr - 5 * ring, kDarkWood));
    add(PlaceAt(kItemB, X(bb.Cx), Y(bb.Cy), ring * 1.25f, Mask::Ellipse));
    label(kLabelB, X(bb.Cx) - 24 * ring, Y(bb.Cy) - 26 * ring);

    // Rupees, bottom-left beside the energy gauge.
    alpha = vis.Rupees;
    {
        ScreenRect r = Place(kRupees, 0, 0, ring);
        r.X = X(46);
        r.Y = Y(240 - 5) - r.H;
        r.Shape = Mask::RoundRect;
        r.Radius = 4 * s;
        push(Solid(r.X - s, r.Y - s, r.W + 2 * s, r.H + 2 * s, kShadow, Mask::RoundRect, 5 * s));
        add(r);
    }

    // Irene's bell, beside the rupees: clicking it rings the bell (the
    // piece maps back to the touch screen like the others).
    alpha = vis.Bell * vis.Rupees;
    {
        ScreenRect r = Place(kBell, 0, 0, ring * 1.15f);
        r.X = X(46) + (kRupees.X1 - kRupees.X0) * ring + 5 * s;
        r.Y = Y(240 - 5) - r.H;
        r.Shape = Mask::RoundRect;
        r.Radius = 4 * s;
        push(Solid(r.X - s, r.Y - s, r.W + 2 * s, r.H + 2 * s, kShadow, Mask::RoundRect, 5 * s));
        add(r);
    }

    // Minimap, bottom-right, in a gold frame.  A dungeon's map gets its own
    // crop, with the floor list beside it.
    alpha = state.ShowMinimap ? vis.Map : 0.0f;
    const bool dungeon = vis.DungeonMap > 0.5f;
    {
        const float scale = 0.5f * s * state.MinimapScale;
        ScreenRect r = Place(dungeon ? kDungeonMap : kMap, 0, 0, scale, state.MinimapOpacity);
        r.X = X(400 - 7) - r.W;
        r.Y = Y(240 - 7) - r.H;
        r.Shape = Mask::RoundRect;
        r.Radius = 5 * s;
        const float f = 1.5f * s;
        push(Solid(r.X - f - s, r.Y - f - s, r.W + 2 * (f + s), r.H + 2 * (f + s), kShadow, Mask::RoundRect,
                   r.Radius + f + s));
        // The frame fades with the map's opacity, a little less.
        const float frameAlpha = alpha;
        alpha *= std::min(1.0f, state.MinimapOpacity + 0.1f);
        push(Solid(r.X - f, r.Y - f, r.W + 2 * f, r.H + 2 * f, kGold, Mask::RoundRect, r.Radius + f));
        alpha = frameAlpha;
        add(r);
        if (dungeon) {  // the floors, left of the map, on their own
            ScreenRect f2 = Place(kDungeonFloors, 0, 0, scale * 1.15f, state.MinimapOpacity);
            f2.X = r.X - f - 3 * s - f2.W;
            f2.Y = r.Y + (r.H - f2.H) / 2;
            f2.Shape = Mask::RoundRect;
            f2.Radius = 3 * s;
            push(Solid(f2.X - s, f2.Y - s, f2.W + 2 * s, f2.H + 2 * s, kShadow, Mask::RoundRect, 4 * s));
            add(f2);
        }
    }
}

// The pause menu's pages over the dimmed picture (the tabs and the Save
// page are drawn by the frontend with Dear ImGui, albw_pause.cpp).
void AddPauseMenu(ScreenLayout& l, const LayoutState& state, float W, float H) {
    using albw_gpu::Mask;
    l.Extra.push_back(Solid(0, 0, W, H, 0xC8000000, Mask::None));
    if (!state.PauseReady || state.PausePage == 3) return;
    const float u = H / 1080.0f;
    const float top = 135 * u, bottom = H - 80 * u, avail = bottom - top;
    auto framed = [&](int screen, const Crop& c, float x, float y, float scale) {
        const float sw = screen == 1 ? kBottomW : kTopW, sh = screen == 1 ? kBottomH : kTopH;
        ScreenRect r;
        r.X = x, r.Y = y, r.W = (c.X1 - c.X0) * scale, r.H = (c.Y1 - c.Y0) * scale;
        r.SrcX0 = c.X0 / sw, r.SrcX1 = c.X1 / sw, r.SrcY0 = c.Y0 / sh, r.SrcY1 = c.Y1 / sh;
        r.Shape = Mask::RoundRect;
        r.Radius = 12 * u;
        const float f = 7 * u;
        l.Extra.push_back(Solid(r.X - f, r.Y - f, r.W + 2 * f, r.H + 2 * f, kGold, Mask::RoundRect, r.Radius + f));
        l.Extra.push_back({screen, r});
        return r;
    };
    // The touch screen without its bottom bar (the game's "Close", the tabs).
    if (state.PausePage == 0 || state.PausePage == 1) {
        const Crop page{0, 0, 320, 206};
        const Crop description{0, 0, 400, 240};  // the top screen: the game's description of the item
        const float gap = 40 * u;
        // The page as large as fits beside a top screen 0.36 of its width.
        float k = std::min(avail / (page.Y1 - page.Y0), (W - 3 * gap) / ((page.X1 - page.X0) * 1.62f));
        const float pw = (page.X1 - page.X0) * k, dw = pw * 0.62f;
        const float x0 = (W - pw - gap - dw) / 2;
        framed(1, page, x0, top + (avail - (page.Y1 - page.Y0) * k) / 2, k);
        const float dk = dw / (description.X1 - description.X0);
        framed(0, description, x0 + pw + gap, top + (avail - (page.Y1 - page.Y0) * k) / 2, dk);
    } else if (state.PausePage == 2) {
        const Crop map{0, 0, 262, 206};  // the map with its zoom, Maiamai, pins and world buttons
        const float k = std::min(avail / (map.Y1 - map.Y0), (W - 80 * u) / (map.X1 - map.X0));
        framed(1, map, (W - (map.X1 - map.X0) * k) / 2, top + (avail - (map.Y1 - map.Y0) * k) / 2, k);
    }
}

// The full touch screen's rectangle in the window, if it's drawn.
const ScreenRect* WholeTouchRect(const ScreenLayout& l) {
    for (auto it = l.Extra.rbegin(); it != l.Extra.rend(); ++it)
        if (it->Screen == 1 && it->Rect.SrcX0 == 0 && it->Rect.SrcX1 == 1 && it->Rect.SrcY0 == 0 &&
            it->Rect.SrcY1 == 1)
            return &it->Rect;
    return l.Bottom.W > 0 ? &l.Bottom : nullptr;
}

// The controller's touch pointer: a ring (larger and filled while touching).
void AddPointer(ScreenLayout& l, const LayoutState& state) {
    const ScreenRect* r = WholeTouchRect(l);
    if (!state.PointerShown || !r) return;
    const float k = r->W / kBottomW;
    const float cx = r->X + state.PointerX * k, cy = r->Y + state.PointerY * k;
    // A stylus tip: white disc in a dark outline, gold while touching.
    const float radius = (state.PointerPressed ? 6.5f : 8.0f) * k;
    l.Extra.push_back(Disc(cx, cy, radius + 1.5f * k, 0x90000000));
    l.Extra.push_back(Disc(cx, cy, radius, 0xF0FFFFFF));
    l.Extra.push_back(Disc(cx, cy, radius * 0.55f, state.PointerPressed ? 0xFF2CB4F0 : 0xFF404040));
}

// Scale and offset fitting content of the given size into the window.
std::array<float, 3> Fit(float contentW, float contentH, int width, int height) {
    const float s = std::min(width / contentW, height / contentH);
    return {s, (width - contentW * s) / 2, (height - contentH * s) / 2};
}

}  // namespace

ScreenLayout ComputeLayout(const LayoutState& state, int width, int height) {
    ScreenLayout l;
    const float topW = kTopW * state.TopStretch;  // the top screen as shown (wider with widescreen)
    l.Width = width;
    l.Height = height;
    l.Enhance = state.Enhance ? 1.0f : 0.0f;
    switch (state.Kind) {
    case LayoutKind::Single: {
        const auto [s, ox, oy] = Fit(topW, kTopH, width, height);
        l.Top = {ox, oy, topW * s, kTopH * s};
        if (state.PausePage >= 0) {
            AddPauseMenu(l, state, float(width), float(height));
            break;
        }
        if (state.TouchOverlay()) {
            // Both screens side by side, as large as they fit: menus, the
            // title and file select use both (a menu on the touch screen, its
            // descriptions and the file details on the top screen).
            const float gap = 8;
            const auto [ps, px, py] = Fit(topW + gap + kBottomW, kTopH, width, height);
            l.Top = {px, py, topW * ps, kTopH * ps};
            l.Extra.push_back({1, ScreenRect{px + (topW + gap) * ps, py, kBottomW * ps, kBottomH * ps}});
            break;
        }
        AddFieldHud(l, s, ox, oy, state);
        break;
    }
    case LayoutKind::Stacked: {
        const auto [s, ox, oy] = Fit(topW, kTopH + kBottomH, width, height);
        l.Top = {ox, oy, topW * s, kTopH * s};
        l.Bottom = {ox + (topW - kBottomW) / 2 * s, oy + kTopH * s, kBottomW * s, kBottomH * s};
        break;
    }
    case LayoutKind::SideBySide: {
        const auto [s, ox, oy] = Fit(topW + kBottomW, kTopH, width, height);
        l.Top = {ox, oy, topW * s, kTopH * s};
        l.Bottom = {ox + topW * s, oy, kBottomW * s, kBottomH * s};
        break;
    }
    case LayoutKind::TopOnly: {
        const auto [s, ox, oy] = Fit(topW, kTopH, width, height);
        l.Top = {ox, oy, topW * s, kTopH * s};
        break;
    }
    }
    AddPointer(l, state);
    return l;
}

bool WholeTouchScreenShown(const ScreenLayout& layout) { return WholeTouchRect(layout) != nullptr; }

std::optional<std::pair<int, int>> WindowToTouch(const ScreenLayout& layout, float x, float y) {
    auto hit = [&](const ScreenRect& r) -> std::optional<std::pair<int, int>> {
        if (r.W <= 0 || x < r.X || y < r.Y || x >= r.X + r.W || y >= r.Y + r.H) return std::nullopt;
        const float u = r.SrcX0 + (x - r.X) / r.W * (r.SrcX1 - r.SrcX0);
        const float v = r.SrcY0 + (y - r.Y) / r.H * (r.SrcY1 - r.SrcY0);
        return std::pair{std::clamp(int(u * kBottomW), 0, int(kBottomW) - 1),
                         std::clamp(int(v * kBottomH), 0, int(kBottomH) - 1)};
    };
    for (auto it = layout.Extra.rbegin(); it != layout.Extra.rend(); ++it) {
        if (it->Screen != 1) continue;
        if (auto p = hit(it->Rect)) return p;
    }
    return hit(layout.Bottom);
}

HudVisibility MeasureHud(const albw_gpu::Screen& thumb) {
    // A piece shows when its area is bright enough: the touch screen is
    // dimmed or black during cutscenes and leaves out what isn't there yet.
    auto lit = [&](const Crop& c, int minimumLuma) {
        const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
        const int x0 = std::max(0, int(c.X0 * sx)), x1 = std::min(thumb.Width, int(c.X1 * sx));
        const int y0 = std::max(0, int(c.Y0 * sy)), y1 = std::min(thumb.Height, int(c.Y1 * sy));
        int64_t sum = 0, total = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
                sum += (int(p & 0xFF) * 3 + int((p >> 8) & 0xFF) * 6 + int((p >> 16) & 0xFF)) / 10;
                ++total;
            }
        }
        return total && sum > minimumLuma * total ? 1.0f : 0.0f;
    };
    // The X and Y rings appear once items can be set: look for the gold ring
    // itself (the wood shows either way).
    auto ring = [&](const Crop& c) {
        const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
        const float cx = (c.X0 + c.X1) / 2, cy = (c.Y0 + c.Y1) / 2;
        int gold = 0, total = 0;
        for (int y = int(c.Y0 * sy); y < int(c.Y1 * sy) && y < thumb.Height; ++y) {
            for (int x = int(c.X0 * sx); x < int(c.X1 * sx) && x < thumb.Width; ++x) {
                const float d = std::hypot(x / sx - cx, y / sy - cy);
                if (d < 21 || d > 27) continue;
                const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
                const int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
                gold += r > 100 && g > 70 && b * 10 < r * 6 && r - b > 50;
                ++total;
            }
        }
        return total && gold * 8 > total ? 1.0f : 0.0f;  // ~33% when shown, 0 when not
    };
    // Before Irene's bell (lower-screen mode 12) a ring has no gold rim and
    // shows only when an item is on that button: look for the item's icon,
    // which varies far more than the wood behind it (sd ~55 against ~4).
    auto icon = [&](const Crop& c) {
        const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
        const float cx = (c.X0 + c.X1) / 2, cy = (c.Y0 + c.Y1) / 2;
        double sum = 0, sum2 = 0;
        int n = 0;
        for (int y = int(c.Y0 * sy); y < int(c.Y1 * sy) && y < thumb.Height; ++y) {
            for (int x = int(c.X0 * sx); x < int(c.X1 * sx) && x < thumb.Width; ++x) {
                if (std::hypot(x / sx - cx, y / sy - cy) > 18) continue;
                const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
                const double l = (int(p & 0xFF) * 3 + int((p >> 8) & 0xFF) * 6 + int((p >> 16) & 0xFF)) / 10.0;
                sum += l, sum2 += l * l, ++n;
            }
        }
        if (n == 0) return 0.0f;
        const double mean = sum / n;
        return std::sqrt(std::max(0.0, sum2 / n - mean * mean)) > 20 ? 1.0f : 0.0f;
    };
    HudVisibility v;
    if (thumb.Rgba.empty()) return v;
    // Mean brightness when shown (Link's house, Lorule): rupees ~87, the map
    // ~125, the B slot ~41 empty; dimmed for cutscenes they fall far below.
    v.Rupees = lit(kRupees, 45);
    v.X = std::max(ring(kRingX), icon(kRingX));
    v.Y = std::max(ring(kRingY), icon(kRingY));
    v.B = lit(kItemB, 25);
    v.Map = lit(kMap, 60);
    // The bell: a bright yellow bell on the wood (mode 13); mode 12 has the
    // Gear tab's brown lettering there instead.
    {
        const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
        int yellow = 0, total = 0;
        for (int y = int(kBell.Y0 * sy); y < int(kBell.Y1 * sy) && y < thumb.Height; ++y) {
            for (int x = int(kBell.X0 * sx); x < int(kBell.X1 * sx) && x < thumb.Width; ++x) {
                const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
                const int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
                yellow += r > 190 && g > 140 && b < 110;
                ++total;
            }
        }
        v.Bell = total && yellow * 25 > total ? 1.0f : 0.0f;
    }
    // A dungeon's map: the inset is blue stone (blue above red), where the
    // field's parchment is orange.
    {
        const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
        int blue = 0, total = 0;
        for (int y = int(kDungeonMap.Y0 * sy); y < int(kDungeonMap.Y1 * sy) && y < thumb.Height; ++y) {
            for (int x = int(kDungeonMap.X0 * sx); x < int(kDungeonMap.X1 * sx) && x < thumb.Width; ++x) {
                const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
                const int r = p & 0xFF, b = (p >> 16) & 0xFF;
                blue += b > r + 12;
                ++total;
            }
        }
        v.DungeonMap = total && blue * 2 > total ? 1.0f : 0.0f;
    }
    return v;
}

bool ItemPanelShown(const albw_gpu::Screen& thumb) {
    // The panel is a grid of tan squares covering the map: ~99% of the map
    // area tan, against at most ~25% for the field maps (Lorule's).
    if (thumb.Rgba.empty()) return false;
    const float sx = thumb.Width / kBottomW, sy = thumb.Height / kBottomH;
    int tan = 0, total = 0;
    for (int y = int(kMap.Y0 * sy); y < int(kMap.Y1 * sy) && y < thumb.Height; ++y) {
        for (int x = int(kMap.X0 * sx); x < int(kMap.X1 * sx) && x < thumb.Width; ++x) {
            const uint32_t p = thumb.Rgba[size_t(y) * thumb.Width + x];
            const int r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;
            tan += r > 150 && g > 110 && b < 120 && r - b > 60;
            ++total;
        }
    }
    return total && tan * 10 > total * 7;
}

void FadeHud(HudVisibility& current, const HudVisibility& target, float step) {
    auto fade = [&](float& c, float t) { c = c < t ? std::min(t, c + step) : std::max(t, c - step); };
    fade(current.Rupees, target.Rupees);
    fade(current.X, target.X);
    fade(current.Y, target.Y);
    fade(current.B, target.B);
    fade(current.Map, target.Map);
    fade(current.Bell, target.Bell);
    current.DungeonMap = target.DungeonMap;  // a switch, not a fade
}

const char* LayoutName(LayoutKind kind) {
    switch (kind) {
    case LayoutKind::Single: return "single screen";
    case LayoutKind::Stacked: return "stacked";
    case LayoutKind::SideBySide: return "side by side";
    case LayoutKind::TopOnly: return "top screen only";
    }
    return "?";
}

LayoutKind NextLayout(LayoutKind kind) {
    switch (kind) {
    case LayoutKind::Single: return LayoutKind::Stacked;
    case LayoutKind::Stacked: return LayoutKind::SideBySide;
    case LayoutKind::SideBySide: return LayoutKind::TopOnly;
    case LayoutKind::TopOnly: return LayoutKind::Single;
    }
    return LayoutKind::Single;
}

}  // namespace albw
