// See albw_layout.h.
#include "albw_layout.h"

#include "albw_pause.h"
#include "albw_ui_atlas.h"
#include "albw_ui_draw.h"

#include <algorithm>
#include <cstdlib>
#include <set>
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

// The top of the rupee plate (h window pixels high) in its box: against the
// screen's edge it's nearest (the bottom, as earlier versions had it, or the
// top), or the box's middle.
template <typename FY>
float RupeesTop(const LayoutState& state, FY Y, float h) {
    const HudBox& b = state.HudPlace.Of(HudPiece::Rupees);
    const HudSpot spot = state.HudProfile_.At(HudPiece::Rupees);
    if (IsBottom(spot)) return Y(b.Y + b.H) - h;
    if (spot == HudSpot::MiddleLeft || spot == HudSpot::MiddleRight) return Y(b.Y + b.H / 2) - h / 2;
    return Y(b.Y);
}

// Where the minimap (w x h window pixels, its frame 2 top-screen pixels
// around it) goes in its box: against the box's outer side, at its bottom
// (the floor's tab sits over the frame's top edge, in the box).
template <typename FX, typename FY>
std::pair<float, float> MinimapCorner(const LayoutState& state, FX X, FY Y, float w, float h) {
    const HudBox& b = state.HudPlace.Of(HudPiece::Minimap);
    const HudSpot spot = state.HudProfile_.At(HudPiece::Minimap);
    const float x = IsRight(spot)                                               ? X(b.X + b.W - 2) - w
                    : spot == HudSpot::TopCenter || spot == HudSpot::BottomCenter ? X(b.X + b.W / 2) - w / 2
                                                                                : X(b.X + 2);
    return {x, Y(b.Y + b.H - 2) - h};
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
    const HudPlacement& place = state.HudPlace;
    const HudBox& buttons = place.Of(HudPiece::Buttons);
    const HudBox& rupees = place.Of(HudPiece::Rupees);
    const bool rupeesRight = IsRight(state.HudProfile_.At(HudPiece::Rupees));

    // Button diamond, top-right, laid out like a controller's face buttons:
    // X top, Y left, B right (the A prompt, bottom, is the game's own).
    const float ring = 0.56f * s;  // window pixels per touch-screen pixel
    const float rr = 28 * ring;    // ring radius
    struct Button {
        float Cx, Cy;
    };
    using K = HudPartPlaces;
    const Button bx{buttons.X + K::kX[0], buttons.Y + K::kX[1]}, by{buttons.X + K::kY[0], buttons.Y + K::kY[1]},
        bb{buttons.X + K::kB[0], buttons.Y + K::kB[1]};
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
        // In its box (HUD profile), the bell after it.
        const float bellW = 0.56f * s * 1.15f * (kBell.X1 - kBell.X0) + 5 * s;
        r.X = rupeesRight ? X(rupees.X + rupees.W) - r.W - bellW : X(rupees.X);
        r.Y = RupeesTop(state, Y, r.H);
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
        const float plateW = (kRupees.X1 - kRupees.X0) * ring, bellW = r.W + 5 * s;
        r.X = (rupeesRight ? X(rupees.X + rupees.W) - plateW - bellW : X(rupees.X)) + plateW + 5 * s;
        r.Y = Y(rupees.Y + rupees.H / 2) - r.H / 2;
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
        const auto [mx, my] = MinimapCorner(state, X, Y, r.W, r.H);
        r.X = mx;
        r.Y = my;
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

// The field HUD drawn from the game's own art and what the player has (see
// LayoutState::Art), placed by the game's own layouts: the touch screen's
// item button (Gm_SelectItemRootBtn) for X, Y, B and the bell, and the
// top-screen rupee counter (Gm_RupeeT with its Gm_RupeeNum digits).  Each
// group keeps its layout's proportions and offsets; only where it goes and
// how large it is are the port's (the places AddFieldHud uses).  Which
// pieces show still follows the touch screen (HudVisibility).  The minimap
// is still the touch screen's.
void AddFieldHudArt(ScreenLayout& l, float s, float ox, float oy, const LayoutState& state) {
    const HudVisibility& vis = state.Hud;
    const PlayerState& player = state.Player;
    const UiAtlas& art = *state.Art;
    const Layout* button = art.FindLayout("Gm_SelectItemRootBtn");
    const Layout* counter = art.FindLayout("Gm_RupeeT");
    const Layout* digits = art.FindLayout("Gm_RupeeNum");
    auto X = [&](float x) { return ox + x * s * state.TopStretch; };
    auto Y = [&](float y) { return oy + y * s; };
    float alpha = 1;
    const float shadow = std::max(1.0f, 0.6f * s);  // drop shadow offset, window pixels
    constexpr int kShadow = 1, kPicture = 2, kBoth = 3;  // which of a picture's passes to draw
    // One picture: `key` in the atlas over the window rectangle; a texture
    // whose layout UVs run to 2 is the left half of a symmetric picture
    // (the game mirrors it), drawn with its mirror.  Snapped to whole pixels,
    // with a soft shadow below.
    auto draw = [&](std::string_view key, float x, float y, float w, float h, float opacity = 1.0f,
                    bool mirrored = false, uint32_t tint = 0xFFFFFFFF, int passes = kBoth) {
        const UiSprite* sp = art.Find(key);
        if (!sp || alpha * opacity <= 0.01f) return;
        const float x0 = std::round(x), y0 = std::round(y), x1 = std::round(x + w), y1 = std::round(y + h);
        auto quad = [&](float qx, float qw, bool flip, uint32_t color, float dy, float o) {
            ScreenQuad q;
            q.Screen = albw_gpu::kUiAtlas;
            q.Color = color;
            q.Rect.X = qx, q.Rect.Y = y0 + dy, q.Rect.W = qw, q.Rect.H = y1 - y0;
            q.Rect.Opacity = o * alpha;
            q.Rect.SrcX0 = flip ? sp->U1 : sp->U0, q.Rect.SrcX1 = flip ? sp->U0 : sp->U1;
            q.Rect.SrcY0 = sp->V0, q.Rect.SrcY1 = sp->V1;
            l.Extra.push_back(q);
        };
        for (int pass = 0; pass < 2; ++pass) {
            if (!(passes & (1 << pass))) continue;
            const uint32_t color = pass == 0 ? 0xFF000000 : tint;
            const float dy = pass == 0 ? shadow : 0, o = pass == 0 ? 0.4f * opacity : opacity;
            if (!mirrored) {
                quad(x0, x1 - x0, false, color, dy, o);
            } else {
                const float mid = std::round((x0 + x1) / 2);
                quad(x0, mid - x0, false, color, dy, o);
                quad(mid, x1 - mid, true, color, dy, o);
            }
        }
    };
    // A layout drawn with one of its panes' centre at (cx, cy), k window
    // pixels per layout pixel.
    struct Place {
        const Layout* L;
        float Cx, Cy, Lx, Ly, K;
        float WX(float x) const { return Cx + (x - Lx) * K; }
        float WY(float y) const { return Cy - (y - Ly) * K; }
    };
    auto placeAt = [](const Layout& lyt, const char* pane, float cx, float cy, float k) -> std::optional<Place> {
        const LayoutPane* p = lyt.Find(pane);
        if (!p) return std::nullopt;
        const LayoutRect r = lyt.Rect(*p);
        return Place{&lyt, cx, cy, r.CenterX(), r.CenterY(), k};
    };
    // A picture pane of the placed layout, with another texture if given.
    // Its material's colour is kept where it's a plain tint (black colour
    // black: the rupee plate's amber, the gem's black shadow); a material
    // with a black colour too (the X/Y/B badges, which the game's touch
    // screen recolours as it goes) is left as its texture.
    auto pane = [&](const Place& at, const char* name, std::string_view texture = {}, float opacity = 1.0f,
                    int passes = kBoth) {
        const LayoutPane* p = at.L->Find(name);
        if (!p) return;
        const LayoutRect r = at.L->Rect(*p);
        const std::string_view key = texture.empty() ? std::string_view(p->Texture) : texture;
        const uint32_t tint = (p->Black & 0x00FFFFFF) == 0 ? (p->White | 0xFF000000) : 0xFFFFFFFF;
        draw(key, at.WX(r.Left), at.WY(r.Top), r.Width() * at.K, r.Height() * at.K,
             opacity * p->Alpha / 255.0f * ((p->White >> 24) / 255.0f), p->U[1] > 1.5f, tint, passes);
    };
    auto hotspot = [&](float cx, float cy, float d, int tx, int ty) {
        if (alpha > 0.5f) l.Hotspots.push_back({cx - d / 2, cy - d / 2, d, d, tx, ty});
    };

    // The button diamond (positions as AddFieldHud): the item button
    // layout, its socket about 70 pixels across at 720 lines.
    const HudPlacement& place = state.HudPlace;
    const HudBox& buttons = place.Of(HudPiece::Buttons);
    const HudBox& rupees = place.Of(HudPiece::Rupees);
    const bool rupeesRight = IsRight(state.HudProfile_.At(HudPiece::Rupees));
    if (button) {
        const float k = 0.46f * s;
        // The badges name the buttons the player presses: the game's 3DS
        // letters on the keyboard (the game's messages use them), the
        // controller's own on a pad (its top button is Y, its left X).
        const bool pad = state.PadButtonLetters;
        struct Socket {
            float Cx, Cy, Alpha;
            const char* Badge;
            const char* Icon;
            int TouchX, TouchY;  // where the touch screen has it (0: nothing to touch)
        };
        const Socket sockets[] = {
            {buttons.X + HudPartPlaces::kX[0], buttons.Y + HudPartPlaces::kX[1], vis.X, pad ? "ISS_YbtnIcon_00" : "ISS_XbtnIcon_00",
             ItemIcon(player.X.What, player.X.Level, player.X.Contents), 289, 76},
            {buttons.X + HudPartPlaces::kY[0], buttons.Y + HudPartPlaces::kY[1], vis.Y, pad ? "ISS_XbtnIcon_00" : "ISS_YbtnIcon_00",
             ItemIcon(player.Y.What, player.Y.Level, player.Y.Contents), 289, 140},
            {buttons.X + HudPartPlaces::kB[0], buttons.Y + HudPartPlaces::kB[1], vis.B, "ISS_BbtnIcon_00", SwordIcon(uint8_t(player.SwordLevel)), 0, 0},
        };
        for (const Socket& b : sockets) {
            alpha = b.Alpha;
            const auto at = placeAt(*button, "P_Btn_00", X(b.Cx), Y(b.Cy), k);
            if (!at) break;
            pane(*at, "P_Btn_00");
            if (b.Icon) pane(*at, "L_Item_00", b.Icon);
            pane(*at, "P_BtnIcon_00", b.Badge);
            if (b.TouchX) hotspot(X(b.Cx), Y(b.Cy), 64 * k, b.TouchX, b.TouchY);
        }
    }

    // Rupees: the game's top-screen counter, its plate's visible left edge
    // beside the energy gauge (or top-left with the game's own HUD).
    float plateRight = X(rupees.X);
    alpha = player.RupeesValid ? vis.Rupees : 0.0f;
    if (const LayoutPane* frame = counter ? counter->Find("P_Frame_00") : nullptr) {
        const float k = 0.62f * s;
        const LayoutRect fr = counter->Rect(*frame);
        float left = fr.Left, right = fr.Right, bottom = fr.Bottom, top = fr.Top;
        if (const UiSprite* sp = art.Find(frame->Texture); sp && sp->OpaqueX1 > sp->OpaqueX0) {
            left = fr.Left + fr.Width() * sp->OpaqueX0 / sp->Width;
            right = fr.Left + fr.Width() * sp->OpaqueX1 / sp->Width;
            top = fr.Top - fr.Height() * sp->OpaqueY0 / sp->Height;
            bottom = fr.Top - fr.Height() * sp->OpaqueY1 / sp->Height;
        }
        const float plateW = (right - left) * k, plateH = (top - bottom) * k;
        // In its box (HUD profile), Irene's bell after it (64 x 0.33 across).
        const float bellW = 4 * s + 64 * 0.33f * s;
        const float px = rupeesRight ? X(rupees.X + rupees.W) - plateW - bellW : X(rupees.X);
        const float py = RupeesTop(state, Y, plateH);
        plateRight = px + plateW;
        const Place at{counter, px + plateW / 2, py + plateH / 2, (left + right) / 2, (top + bottom) / 2, k};
        // As the game draws it: the digit wheels (the L_Num_00 part, each
        // digit where the part's overrides move it) behind the plate, whose
        // four windows show them, then the gem over its own black shadow.
        pane(at, "P_Frame_00", {}, 1.0f, kShadow);
        const LayoutPane* part = counter->Find("L_Num_00");
        if (part && digits && player.RupeesValid) {
            // The part as Gm_RupeeT has it: centred, the same scale both
            // ways, magnify 1 and only moves among its overrides (the Kimo
            // counters' parts hide digits too, and would need those read).
            const LayoutRect pr = counter->Rect(*part);
            const float partScale = part->Width > 0 ? pr.Width() / part->Width : 1;
            int value = std::clamp(player.Rupees, 0, 9999);
            // P_Num_00 is the ones, P_Num_03 the thousands.
            for (int i = 0; i < 4; ++i, value /= 10) {
                const std::string name = "P_Num_0" + std::to_string(i);
                const LayoutPane* d = digits->Find(name);
                if (!d) continue;
                const LayoutRect dr = digits->Rect(*d);
                float dx = dr.CenterX(), dy = dr.CenterY();
                if (const auto* o = part->FindOverride(name); o && o->Moves) dx += o->X - d->X, dy += o->Y - d->Y;
                const float cx = pr.CenterX() + dx * partScale, cy = pr.CenterY() + dy * partScale;
                const float w = dr.Width() * partScale * k, h = dr.Height() * partScale * k;
                const std::string key = "RP_Num_01#" + std::to_string(value % 10);
                draw(key, at.WX(cx) - w / 2, at.WY(cy) - h / 2, w, h, 1.0f, false, 0xFFFFFFFF, kPicture);
            }
        }
        pane(at, "P_Frame_00", {}, 1.0f, kPicture);
        pane(at, "P_RupeeIcn_01", "Rupee", 1.0f, kPicture);
        pane(at, "P_RupeeIcn_00", "Rupee", 1.0f, kPicture);
    }

    // Irene's bell, right of the rupees, in a smaller item socket (on the
    // touch screen it sits at the bottom bar's left end, mode 13 only).
    alpha = player.HasBell() ? vis.Rupees * vis.Bell : 0.0f;
    if (button) {
        const float k = 0.33f * s;
        const float d = 64 * k;
        const float cx = plateRight + 4 * s + d / 2;
        const float cy = RupeesTop(state, Y, d) + d / 2;
        if (const auto at = placeAt(*button, "P_Btn_00", cx, cy, k)) {
            pane(*at, "P_Btn_00");
            pane(*at, "L_Item_00", "II_Warp32_01");
            // Where the bell can't be used, the game sets its "no" mark over
            // the icon (Gm_CategoryIconBtn's P_Kinshi_00: 16 across a 32
            // icon, 20 right and 6 up of its centre, alpha 160).
            if (const LayoutPane* icon = button->Find("L_Item_00"); icon && vis.BellBlocked) {
                const LayoutRect ir = button->Rect(*icon);
                const float u = ir.Width() / 32;  // layout units per icon pixel
                const float kx = at->WX(ir.CenterX() + 20 * u), ky = at->WY(ir.CenterY() + 6 * u);
                const float ks = 16 * u * at->K;
                // An alpha-only texture the material colours red, no shadow.
                draw("II_Kinshi32_00", kx - ks / 2, ky - ks / 2, ks, ks, 160 / 255.0f, false, 0xFF0000FF, kPicture);
            }
            hotspot(cx, cy, d, 30, 226);
        }
    }

    // The minimap: on the overworld, the game's own map picture around Link
    // (sharp at any size, his head where he is) in the game's gold-cornered
    // frame; in dungeons, the floor drawn from the game's pictures (below);
    // elsewhere (houses, caves) still the touch screen's (AddFieldHud's).
    const char* mapKey = player.Course == kCourseFieldLight  ? "Map:FieldLight"
                         : player.Course == kCourseFieldDark ? "Map:FieldDark"
                                                             : nullptr;
    const bool nativeMap = mapKey && player.PositionValid && art.Find(mapKey) && art.Find("SRC_WinFrame_02") &&
                           vis.DungeonMap < 0.5f;
    if (nativeMap && state.ShowMinimap && vis.Map > 0.01f) {
        const float scale = 0.5f * s * state.MinimapScale;
        const float w = std::round(176 * scale), h = std::round(150 * scale);
        const auto [mx, my] = MinimapCorner(state, X, Y, w, h);
        const float x = std::round(mx), y = std::round(my);
        // About two areas across around Link (the map: 512 pixels, 2 a unit).
        const float viewW = 136, viewH = viewW * h / w;
        const float lx = 256 + 2 * player.PosX, ly = 256 + 2 * player.PosZ;
        const float cx = std::clamp(lx, viewW / 2, 512 - viewW / 2), cy = std::clamp(ly, viewH / 2, 512 - viewH / 2);
        UiPainter p(l, art);
        p.SetOpacity(vis.Map * state.MinimapOpacity);
        p.Rect(x - 2 * s, y - 1 * s, w + 4 * s, h + 4 * s, 0x60000000, 6 * s);
        p.SpritePart(mapKey, (cx - viewW / 2) / 512, (cy - viewH / 2) / 512, (cx + viewW / 2) / 512,
                     (cy + viewH / 2) / 512, x, y, w, h);
        const int tunic = player.Level(Gear::Tunic);
        const char* head = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
        const float hx = x + (lx - (cx - viewW / 2)) / viewW * w, hy = y + (ly - (cy - viewH / 2)) / viewH * h;
        const float hs = 15 * s * std::sqrt(state.MinimapScale);
        p.Rect(hx - hs * 0.62f, hy - hs * 0.62f, hs * 1.24f, hs * 1.24f, 0x90000000, hs * 0.62f);
        p.SpriteFit(head, hx - hs / 2, hy - hs / 2, hs, hs);
        p.SetOpacity(vis.Map * std::min(1.0f, state.MinimapOpacity + 0.1f));
        p.NineSlice("SRC_WinFrame_02", "SRC_WinFrame_02#h", "SRC_WinFrame_02#v", "", x - 2 * s, y - 2 * s, w + 4 * s,
                    h + 4 * s, 14 * s);
    }
    // In a dungeon: Link's floor as the touch screen shows it (the game's
    // stone panel, the rooms not seen covered, its marks, Link), whole,
    // with the floor's name; while the touch screen shows its map.
    const DungeonMapArt* dungeon = state.Dungeon;
    const DungeonPiece* floor = dungeon ? dungeon->FloorPiece(state.DungeonRooms.LinkFloor) : nullptr;
    const bool nativeDungeon = floor && player.PositionValid && art.Find(floor->Key) &&
                               art.Find("DungeonMapBase_00") && art.Find("SRC_WinFrame_02") &&
                               vis.DungeonMap > 0.5f;
    if (nativeDungeon && state.ShowMinimap && vis.Map > 0.01f) {
        // The base's recessed part (as the pause menu's Map page draws it).
        constexpr float kBaseX0 = 70, kBaseY0 = 79, kBaseX1 = 251, kBaseY1 = 251, kBaseCentre = 160,
                        kMapOnBase = 0.9375f;
        const float scale = 0.5f * s * state.MinimapScale;
        const float h = std::round(150 * scale), w = std::round(h * (kBaseX1 - kBaseX0) / (kBaseY1 - kBaseY0));
        const auto [mx, my] = MinimapCorner(state, X, Y, w, h);
        const float x = std::round(mx), y = std::round(my);
        const float bs = h / (kBaseY1 - kBaseY0), ms = bs * kMapOnBase;
        const float left = x + (kBaseCentre - kBaseX0) * bs - dungeon->Size / 2.0f * ms;
        const float top = y + (kBaseCentre - kBaseY0) * bs - dungeon->Size / 2.0f * ms;
        UiPainter p(l, art);
        p.SetOpacity(vis.Map * state.MinimapOpacity);
        p.Rect(x - 2 * s, y - 1 * s, w + 4 * s, h + 4 * s, 0x60000000, 6 * s);
        p.SpritePart("DungeonMapBase_00", kBaseX0 / 256, kBaseY0 / 256, kBaseX1 / 256, kBaseY1 / 256, x, y, w, h);
        // Every piece from one origin snapped to the pixel (the covers meet
        // the floor's own edges).
        const float ox = std::round(left), oy = std::round(top);
        auto piece = [&](const DungeonPiece& pc, uint32_t tint) {
            const float x0 = ox + std::round(pc.X * ms), x1 = ox + std::round((pc.X + pc.W) * ms);
            const float y0 = oy + std::round(pc.Y * ms), y1 = oy + std::round((pc.Y + pc.H) * ms);
            p.Sprite(pc.Key, x0, y0, x1 - x0, y1 - y0, tint);
        };
        piece(*floor, 0xFFFFFFFF);
        for (const auto& r : dungeon->Rooms)
            if (r.Floor == floor->Floor && !state.DungeonRooms.RoomShown(r.Floor, r.Room)) piece(r, 0xFF504132);
        const float mark = 11 * s * std::sqrt(state.MinimapScale);
        for (const auto& icon : dungeon->Icons) {
            if (icon.Floor != floor->Floor || !state.DungeonRooms.IconShown(icon)) continue;
            const auto [tx, tz] = dungeon->TexelOf(icon.X, icon.Z, icon.ShiftX, icon.ShiftY);
            const float m = mark * icon.Size();
            p.SpriteFit(icon.Art(), left + tx * ms - m / 2, top + tz * ms - m / 2, m, m);
        }
        const auto [lx, lz] = dungeon->TexelOf(player.PosX, player.PosZ);
        const int tunic = player.Level(Gear::Tunic);
        const char* head = tunic == 3 ? "MapIcon16LinkB" : tunic == 4 ? "MapIcon16LinkR" : "MapIcon16LinkG";
        const float hx = std::clamp(left + lx * ms, x, x + w), hy = std::clamp(top + lz * ms, y, y + h);
        const float hs = 15 * s * std::sqrt(state.MinimapScale);
        p.Rect(hx - hs * 0.62f, hy - hs * 0.62f, hs * 1.24f, hs * 1.24f, 0x90000000, hs * 0.62f);
        p.SpriteFit(head, hx - hs / 2, hy - hs / 2, hs, hs);
        p.SetOpacity(vis.Map * std::min(1.0f, state.MinimapOpacity + 0.1f));
        p.NineSlice("SRC_WinFrame_02", "SRC_WinFrame_02#h", "SRC_WinFrame_02#v", "", x - 2 * s, y - 2 * s, w + 4 * s,
                    h + 4 * s, 14 * s);
        // The floor's name on a tab over the frame's top edge (clear of the
        // map).
        const std::string name = floor->Floor < 0 ? "B" + std::to_string(-floor->Floor)
                                                  : std::to_string(floor->Floor) + "F";
        const float ts = 11 * s * std::sqrt(state.MinimapScale), tw = p.TextWidth("title", name, ts);
        const float tabH = ts * 1.2f, tabX = x + 10 * s, tabY = y - 2 * s - tabH * 0.6f;
        p.Rect(tabX - s, tabY - s, tw + 10 * s, tabH + 2 * s, 0xFF7CD8F2, 4 * s);
        p.Rect(tabX, tabY, tw + 8 * s, tabH, 0xF0101820, 3 * s);
        p.Text("title", name, tabX + 4 * s, tabY + tabH * 0.04f, ts, 0xFFD9EEF6);
    }
    LayoutState rest = state;
    rest.Hud.X = rest.Hud.Y = rest.Hud.B = rest.Hud.Rupees = rest.Hud.Bell = 0;
    if (nativeMap || nativeDungeon) rest.Hud.Map = 0;
    AddFieldHud(l, s, ox, oy, rest);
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

// The top screen fills the window; over it, by what the game shows:
//  - the title: its prompt ("Press A", the game's words, the player's own
//    button) on the game's pause-screen plate, centred under the logo;
//  - the story told over paintings: its words as a caption along the bottom;
//  - otherwise (the file select and its dialogs): the whole touch screen as
//    a panel in the upper middle, clear of the file details the top screen
//    shows along its bottom, over the picture dimmed a little.  A touch
//    screen showing nothing (black, one colour) isn't brought up.
void AddNoUiOverlay(ScreenLayout& l, float s, float ox, float oy, const LayoutState& state) {
    UiPainter p(l, *state.Art);
    if (state.Glyphs) p.SetButtonGlyphs(state.Glyphs);
    const float topW = kTopW * state.TopStretch * s, topH = kTopH * s;
    auto X = [&](float x) { return ox + x * s * state.TopStretch; };
    auto Y = [&](float y) { return oy + y * s; };
    constexpr uint32_t kCream = 0xFFD9EEF6;
    // Words the port's lettering hasn't got letters for (the Japanese and
    // Korean versions): the touch screen as it is, as a panel, instead.
    const bool titleDrawable = state.TitleText.empty() || p.CanDraw("title", state.TitleText);
    const bool storyDrawable = state.StoryText.empty() || p.CanDraw("text", state.StoryText);
    if (state.TitleScreen && titleDrawable) {
        if (state.TitleOpacity > 0.01f && !state.TitleText.empty()) {
            // Centred under the logo's "A Link Between Worlds" banner, in line
            // with the copyright line below it.
            const float size = 15 * s, padX = 14 * s, h = 25 * s;
            const float w = p.TextWidth("title", state.TitleText, size) + 2 * padX;
            const float cx = X(200), cy = Y(190);
            const float x = cx - w / 2, y = cy - h / 2;
            p.SetOpacity(state.TitleOpacity);
            // A soft shadow under it, a little lower than the plate.
            const uint32_t shade = uint32_t(std::lround(0x55 * state.TitleOpacity)) << 24;
            l.Extra.push_back(Solid(x + 2 * s, y + 2.5f * s, w - 4 * s, h, shade, albw_gpu::Mask::RoundRect, h / 2));
            // The plate: the pause screen's (BtnPause_00), ends mirrored.
            const float k = h / 47.0f, th = 64 * k, ty = y - 9 * k, cap = std::min(32 * k, w / 2);
            p.Sprite("BtnPause_00", x, ty, cap, th);
            p.SpriteFlipped("BtnPause_00", x + w - cap, ty, cap, th, true, false);
            if (w > 2 * cap) p.Sprite("BtnPause_00#mid", x + cap - 1, ty, w - 2 * cap + 2, th);
            // The plate's gold frame sits a little above the middle of its
            // height (its shadow edge is below), so the words go 2.2 up to
            // be centred in the frame, the button icon with them.
            p.Text("title", state.TitleText, cx, cy - p.LineHeight("title", size) / 2 - 2.2f * s, size, kCream,
                   UiPainter::Align::Center);
            p.SetOpacity(1);
            // Clicking it touches the touch screen (the title takes a touch too).
            l.Hotspots.push_back({x, y, w, h, int(kBottomW / 2), int(kBottomH / 2)});
        }
        return;
    }
    if (state.StoryScreen && storyDrawable) {
        if (state.StoryOpacity <= 0.01f || state.StoryText.empty()) return;  // between captions: the painting alone
        // A caption band along the bottom of the picture.
        const float size = std::max(13.0f, 11.5f * s), wrap = std::min(topW * 0.8f, 1100.0f * s / 3);
        const float th = p.TextHeight("text", state.StoryText, size, wrap);
        const float pad = 10 * s, bandH = th + 2 * pad;
        const float y = oy + topH - bandH - 8 * s;
        p.SetOpacity(state.StoryOpacity);
        const uint32_t band = uint32_t(std::lround(0xB0 * state.StoryOpacity)) << 24;
        l.Extra.push_back(
            Solid(ox + (topW - wrap) / 2 - 3 * pad, y, wrap + 6 * pad, bandH, band, albw_gpu::Mask::RoundRect, 8 * s));
        p.Text("text", state.StoryText, ox + topW / 2, y + pad, size, kCream, UiPainter::Align::Center, wrap);
        p.SetOpacity(1);
        return;
    }
    // (The title's and story's scenes are known to be safe for the panel.)
    if (state.BottomBlank && !state.TitleScreen && !state.StoryScreen) return;
    // The touch screen as a panel: 62% of the picture's height, its top 4%
    // down, centred.
    const float ph = topH * 0.62f, pw = ph * kBottomW / kBottomH;
    const float px = ox + (topW - pw) / 2, py = oy + topH * 0.04f;
    l.Extra.push_back(Solid(ox, oy, topW, topH, 0x40000000, albw_gpu::Mask::None));
    l.Extra.push_back(Solid(px - 3 * s, py, pw + 6 * s, ph + 5 * s, 0x70000000, albw_gpu::Mask::RoundRect, 6 * s));
    l.Extra.push_back(Solid(px - 1.5f * s, py - 1.5f * s, pw + 3 * s, ph + 3 * s, 0xFF10263A, albw_gpu::Mask::RoundRect,
                            4 * s));
    ScreenRect r{px, py, pw, ph};
    r.Shape = albw_gpu::Mask::RoundRect;
    r.Radius = 3 * s;
    l.Extra.push_back({1, r});
}

}  // namespace

bool ScreenBlank(const albw_gpu::Screen& thumb) {
    if (thumb.Rgba.empty()) return false;
    // One colour within a few steps (a black screen, a plain fill).
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    for (size_t i = 0; i < thumb.Rgba.size(); i += 3) {
        const uint32_t px = thumb.Rgba[i];
        for (int c = 0; c < 3; ++c) {
            const int v = int(px >> (8 * c)) & 0xFF;
            lo[c] = std::min(lo[c], v), hi[c] = std::max(hi[c], v);
        }
    }
    return hi[0] - lo[0] < 12 && hi[1] - lo[1] < 12 && hi[2] - lo[2] < 12;
}

ScreenLayout ComputeLayout(const LayoutState& state, int width, int height) {
    ScreenLayout l;
    const float topW = kTopW * state.TopStretch;  // the top screen as shown (wider with widescreen)
    l.Width = width;
    l.Height = height;
    l.Enhance = state.Enhance ? 1.0f : 0.0f;
    l.Picture = state.Picture;
    l.Filter = state.Filter;
    switch (state.Kind) {
    case LayoutKind::Single: {
        const auto [s, ox, oy] = Fit(topW, kTopH, width, height);
        l.Top = {ox, oy, topW * s, kTopH * s};
        if (state.Pause && state.Art) {
            UiPainter paint(l, *state.Art);
            state.Pause->Draw(paint, float(width), float(height), state.Player);
            break;
        }
        // The story told over paintings (a field scene of its own): its
        // words as captions, no field HUD.
        const bool story = state.StoryScreen && !state.UserToggle;
        if ((story || (state.TouchOverlay() && state.Context == UiContext::Unknown && !state.UserToggle)) &&
            state.Art) {
            // No field UI (the title, file select, story, loads): the
            // picture fills the window and what the touch screen says comes
            // over it.
            AddNoUiOverlay(l, s, ox, oy, state);
            break;
        }
        // Tab without the field UI: the whole touch screen beside the
        // picture, whatever the overlay above decided (a way back to it).
        const bool wholeTouch = state.Context == UiContext::Unknown && state.UserToggle;
        if (state.TouchOverlay() || wholeTouch) {
            // Both screens side by side, as large as they fit: menus use
            // both (a menu on the touch screen, its descriptions on the top
            // screen).
            const float gap = 8;
            const auto [ps, px, py] = Fit(topW + gap + kBottomW, kTopH, width, height);
            l.Top = {px, py, topW * ps, kTopH * ps};
            l.Extra.push_back({1, ScreenRect{px + (topW + gap) * ps, py, kBottomW * ps, kBottomH * ps}});
            break;
        }
        if (state.Art && state.Player.Valid)
            AddFieldHudArt(l, s, ox, oy, state);
        else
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

UiArtList HudArt(float lettering) {
    const float k = std::clamp(lettering, 0.75f, 1.5f);
    const std::string common = "Archive/Lyt_Common.arc", game = "Archive/Lyt_Game.arc";
    UiArtList list;
    std::set<std::string, std::less<>> added;
    auto add = [&](const std::string& arc, const char* name) {
        if (name && added.insert(name).second) list.Art.push_back({arc, name});
    };
    // Every item icon at every level, every bottle's contents; the swords.
    for (int i = 0; i < int(Item::Count); ++i) {
        const Item item = Item(i);
        const bool bottle = item >= Item::Bottle1 && item <= Item::Bottle5;
        for (uint8_t level = kRented; level <= kNice; ++level)
            for (int c = 0; c <= (bottle ? int(BottleContents::PremiumMilk) : 0); ++c)
                add(item == Item::Bell ? game : common, ItemIcon(item, level, BottleContents(c)));
    }
    for (uint8_t level = 2; level <= 5; ++level) add(common, SwordIcon(level));
    for (const char* name : {"ISS_RootBtnOnOff", "ISS_XbtnIcon_00", "ISS_YbtnIcon_00", "ISS_BbtnIcon_00", "RP_Frame_00",
                             "II_Warp32_01", "II_Kinshi32_00"})
        add(game, name);
    // The rupee gem: the 14x20 around it in a 16x32 texture, the size of the
    // counter's gem pane.  The counter's digit wheel: RP_Num_01 is a 32x256
    // strip of 23-pixel cells, "9 0 1 ... 9" (the game's Gm_RupeeNum_WaitN
    // animations scroll it 23/256 a digit), each a white tile with a dark
    // digit that the game inks dark brown (Gm_RupeeNum_ColorNormal sets the
    // material's black colour to 76,35,0; the red of ColorCountStop isn't
    // followed).
    list.Art.push_back({game, "II_Rupy16x32_00", "Rupee", 1, 2, 14, 20});
    for (int d = 0; d <= 9; ++d) {
        UiArtRequest cell{game, "RP_Num_01", "RP_Num_01#" + std::to_string(d), 0, 23 * (d + 1), 32, 23};
        cell.Black = 0x0000234C;
        list.Art.push_back(std::move(cell));
    }
    for (const char* layout : {"Gm_SelectItemRootBtn", "Gm_RupeeT", "Gm_RupeeNum"})
        list.Layouts.push_back({game, layout});
    // The pause menu: the game's pause-screen plates (a left end, and a
    // column of its middle to stretch), its cursor brackets, and lettering.
    for (const char* plate : {"BtnPause_00", "BtnPause_01"}) {
        add(game, plate);
        list.Art.push_back({game, plate, std::string(plate) + "#mid", 29, 0, 2, 64});
    }
    add(game, "SRC_CursorLT_00");
    // The game's gold-cornered window (its base, tinted, and its frame) as
    // nine pieces: a corner, a column of its top edge, a row of its left
    // edge, and the middle.
    for (const char* window : {"SRC_WinFrameBase_00", "SRC_WinFrame_02"}) {
        add(game, window);
        list.Art.push_back({game, window, std::string(window) + "#h", 62, 0, 2, 64});
        list.Art.push_back({game, window, std::string(window) + "#v", 0, 62, 64, 2});
    }
    list.Art.push_back({game, "SRC_WinFrameBase_00", "SRC_WinFrameBase_00#c", 62, 62, 2, 2});
    add(game, "SRC_Heart_00");
    add("Archive/Lyt_Menu.arc", "FileNumberBase");
    // The map: the game's pictures of both overworlds (BCH textures), and
    // Link's head in each tunic.
    for (const char* world : {"FieldLight", "FieldDark"}) {
        UiArtRequest map{std::string("World/Layout/MapTexture/Lyt_") + world + ".bch", world,
                         std::string("Map:") + world};
        map.Bch = 0;
        list.Art.push_back(map);
    }
    for (const char* link : {"MapIcon16LinkG", "MapIcon16LinkB", "MapIcon16LinkR"}) add("Archive/Lyt_Field.arc", link);
    // The weather vanes, as the bell's destination map draws them.
    add("Archive/Lyt_Light.arc", "WarpIconLNew_00");
    add("Archive/Lyt_Dark.arc", "WarpIconDNew_00");
    // The dungeon maps (albw_dungeon_map.h): the touch screen's stone base,
    // its marks (stairs, entrance, chests, keys, doors, warp points), the
    // keys.
    for (const char* name : {"DungeonMapBase_00", "MapIconStairUp", "MapIconStairDown", "MapIconEntrance",
                             "MapIconTreasureBox", "MapIconKey", "MapIconLockedDoor", "MapIconBossDoor",
                             "MapIconWarpPoint", "MapIcon32Boss"})
        add("Archive/Lyt_Dungeon.arc", name);
    for (const char* name : {"KeySmall_00", "KeyBoss_00"}) add(game, name);
    // The Collection page (Lyt_Collect.arc's pictures).
    const std::string collect = "Archive/Lyt_Collect.arc";
    for (const char* name :
         {"CIS_Sword_00", "CIS_Sword_01", "CIS_Sword_02", "CIS_Sword_03", "CIS_Shield_00", "CIS_Shield_01",
          "CIS_Clothese_00", "CIS_Clothese_01", "CIS_Clothese_02", "CIS_Glove_00", "CIS_Glove_01", "CIS_Udewa_00",
          "CIS_Udewa_01", "CIS_Boots_00", "CIS_Mizukaki_00", "CIS_Pendant_00", "CIS_Pendant_01", "CIS_Pendant_02",
          "CIS_SubeSube_00", "CIS_Bee_00", "CIS_Torisetsu_00", "CIS_Heart_00", "CIS_Heart_01", "CIS_Heart_02",
          "CIS_Heart_03", "II_Kinsuta32_00", "II_KimoB32_00", "II_KimoP32_00", "II_KimoY32_00", "CIS_Rupee_00"})
        add(collect, name);
    list.Fonts.push_back({"title", TextFont::ReggaeOne, 64 * k, 3.5f * k});
    list.Fonts.push_back({"text", TextFont::RocknRollOne, 48 * k, 3.0f * k});
    // Dark lettering on the game's parchment: no outline.
    list.Fonts.push_back({"body", TextFont::RocknRollOne, 44 * k, 0.0f});
    list.Fonts.push_back({"heading", TextFont::ReggaeOne, 60 * k, 0.0f});
    // The PlayStation buttons' marks for the prompts (white, antialiased:
    // tinted where they're drawn), 96 pixels square.
    for (const char* key : {"ps-cross", "ps-circle", "ps-triangle", "ps-square"}) {
        constexpr int n = 96;
        const float c = n / 2.0f, k = n * 0.36f, stroke = n * 0.13f;
        auto segment = [](float px, float py, float ax, float ay, float bx, float by) {
            const float dx = bx - ax, dy = by - ay;
            const float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
            return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
        };
        Image image;
        image.Width = image.Height = n;
        image.Rgba.resize(size_t(n) * n);
        const std::string mark = key;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const float px = x + 0.5f, py = y + 0.5f;
                float d;
                if (mark == "ps-cross")
                    d = std::min(segment(px, py, c - k, c - k, c + k, c + k), segment(px, py, c - k, c + k, c + k, c - k));
                else if (mark == "ps-circle")
                    d = std::abs(std::hypot(px - c, py - c) - k);
                else if (mark == "ps-triangle") {
                    const float top = c - k, bottom = c + k * 0.62f;
                    d = std::min({segment(px, py, c, top, c - k, bottom), segment(px, py, c - k, bottom, c + k, bottom),
                                  segment(px, py, c + k, bottom, c, top)});
                } else {
                    const float h = k * 0.85f;
                    d = std::min({segment(px, py, c - h, c - h, c + h, c - h), segment(px, py, c + h, c - h, c + h, c + h),
                                  segment(px, py, c + h, c + h, c - h, c + h), segment(px, py, c - h, c + h, c - h, c - h)});
                }
                const float a = std::clamp(stroke / 2 + 0.5f - d, 0.0f, 1.0f);
                image.Rgba[size_t(y) * n + x] = uint32_t(std::lround(a * 255)) << 24 | 0x00FFFFFF;
            }
        list.Drawn.emplace_back(key, std::move(image));
    }
    return list;
}

bool HudArtComplete(const UiAtlas& art) {
    for (const char* key : {"ISS_RootBtnOnOff", "ISS_XbtnIcon_00", "ISS_YbtnIcon_00", "ISS_BbtnIcon_00", "RP_Frame_00",
                            "Rupee", "RP_Num_01#0", "RP_Num_01#9", "II_Warp32_01"})
        if (!art.Find(key)) return false;
    for (const char* layout : {"Gm_SelectItemRootBtn", "Gm_RupeeT", "Gm_RupeeNum"})
        if (!art.FindLayout(layout)) return false;
    return true;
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
    for (auto it = layout.Hotspots.rbegin(); it != layout.Hotspots.rend(); ++it)
        if (x >= it->X && y >= it->Y && x < it->X + it->W && y < it->Y + it->H)
            return std::pair{it->TouchX, it->TouchY};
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
