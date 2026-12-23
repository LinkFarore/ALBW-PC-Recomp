#include "albw_top_hud.h"

#include "oot3d_native_a32_memory.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

namespace {

constexpr uint32_t kPaneParent = 0x0C, kPaneChildren = 0x14, kPaneTranslate = 0x1C, kPaneScale = 0x34, kPaneFlags = 0x44,
                   kPaneAlpha = 0x45, kPaneName = 0x80;
constexpr size_t kPaneNameSize = 24;
constexpr uint8_t kPaneInfluencesAlpha = 0x02;
constexpr uint32_t kHeapStart = 0x14000000U, kHeapEnd = 0x18000000U;

bool InHeap(uint32_t a) { return a >= kHeapStart && a < kHeapEnd && !(a & 3); }

uint32_t U32(const Oot3dNativeGame::NativeA32Memory& m, uint32_t a) {
    uint8_t b[4] = {};
    if (!m.ReadBytes(a, b)) return 0;
    uint32_t v;
    std::memcpy(&v, b, 4);
    return v;
}

bool Named(const Oot3dNativeGame::NativeA32Memory& m, uint32_t pane, std::string_view name) {
    if (!InHeap(pane)) return false;
    char p[kPaneNameSize];
    if (!m.ReadBytes(pane + kPaneName, std::span(reinterpret_cast<uint8_t*>(p), kPaneNameSize))) return false;
    return std::memcmp(p, name.data(), name.size()) == 0 && p[name.size()] == '\0';
}

// The direct child of `parent` called `name`, or 0.
uint32_t Child(const Oot3dNativeGame::NativeA32Memory& m, uint32_t parent, std::string_view name) {
    const uint32_t head = parent + kPaneChildren;
    for (uint32_t node = U32(m, head), n = 0; node != head && InHeap(node) && n < 256; node = U32(m, node), ++n)
        if (Named(m, node - 4, name)) return node - 4;
    return 0;
}

// The first pane called `name` below `top` (a few levels, a few dozen panes).
uint32_t Below(const Oot3dNativeGame::NativeA32Memory& m, uint32_t top, std::string_view name) {
    std::vector<uint32_t> stack{top};
    for (int seen = 0; !stack.empty() && seen < 96; ++seen) {
        const uint32_t pane = stack.back();
        stack.pop_back();
        if (pane != top && Named(m, pane, name)) return pane;
        const uint32_t head = pane + kPaneChildren;
        for (uint32_t node = U32(m, head), n = 0; node != head && InHeap(node) && n < 64; node = U32(m, node), ++n)
            stack.push_back(node - 4);
    }
    return 0;
}

std::string Numbered(const char* stem, int i) {
    char name[24];
    std::snprintf(name, sizeof name, "%s_%02d", stem, i);
    return name;
}

// The scene's +0xE4 holds the top-screen UI object (as its +0x80 holds the
// lower screen's, albw_context.cpp), which holds this layout at +0x1C; the
// layout holds its root pane at +0x84 (found 2026-12-22 in the USA release).
constexpr uint32_t kSceneUpperUi = 0xE4, kUiLayout = 0x1C, kLayoutRoot = 0x84;
// The same UI object's +0x7C holds the hearts' controller, which keeps where
// each heart goes (20 x {x, y, z} at +0x88, from when the layout was built):
// the game places the animated heart from it when health changes.  (Writing
// the table isn't enough: the hearts' drawn positions didn't follow.)
constexpr uint32_t kUiHearts = 0x7C, kHeartSlots = 0x88;

uint32_t LiveRoot(const Oot3dNativeGame::NativeA32Memory& m, uint32_t scene) {
    if (!InHeap(scene)) return 0;
    const uint32_t ui = U32(m, scene + kSceneUpperUi);
    const uint32_t layout = InHeap(ui) ? U32(m, ui + kUiLayout) : 0;
    const uint32_t root = InHeap(layout) ? U32(m, layout + kLayoutRoot) : 0;
    return Named(m, root, "RootPane") ? root : 0;
}

void WriteXY(Oot3dNativeGame::NativeA32Memory& m, uint32_t pane, float x, float y) {
    if (!pane) return;
    float v[2] = {x, y};
    m.WriteBytes(pane + kPaneTranslate, std::span(reinterpret_cast<const uint8_t*>(v), 8));
}

void WriteAlpha(Oot3dNativeGame::NativeA32Memory& m, uint32_t pane, float alpha) {
    if (!pane) return;
    uint8_t flags = 0;
    if (!m.ReadBytes(pane + kPaneFlags, std::span(&flags, 1))) return;
    const uint8_t a = uint8_t(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255));
    const uint8_t f = uint8_t(flags | kPaneInfluencesAlpha);
    m.WriteBytes(pane + kPaneFlags, std::span(&f, 1));
    m.WriteBytes(pane + kPaneAlpha, std::span(&a, 1));
}

}  // namespace

TopHudPositions TopHudPlaces(const HudProfile& profile, const HudPlacement& place) {
    using K = HudPartPlaces;
    TopHudPositions t{};
    auto lx = [](float x) { return x - kHudScreenW / 2; };
    auto ly = [](float y) { return kHudScreenH / 2 - y; };
    // Hearts: two rows of ten, with the small keys' row under them (over
    // them when the hearts sit at the bottom, as on the 3DS).
    const HudBox& h = place.Of(HudPiece::Hearts);
    const bool low = IsBottom(profile.At(HudPiece::Hearts));
    const float* rows = low ? K::kRowsLow : K::kRows;
    const float keys = low ? K::kKeysLow : K::kKeys;
    for (int i = 0; i < 20; ++i) {
        t.HeartX[i] = lx(h.X + K::kHeartX + K::kHeartStep * float(i % 10));
        t.HeartY[i] = ly(h.Y + rows[i < 10 ? 0 : 1]);
    }
    // The heart effects start on the second row's last three hearts (the
    // game moves them to the heart that changes).
    for (int i = 0; i < 3; ++i) {
        t.EffectX[i] = t.HeartX[19 - i];
        t.EffectY[i] = t.HeartY[19 - i];
    }
    for (int i = 0; i < 5; ++i) {
        t.KeyX[i] = lx(h.X + K::kHeartX + K::kKeyStep * float(i));
        t.KeyY[i] = ly(h.Y + keys);
    }
    const HudBox& e = place.Of(HudPiece::Energy);
    t.GaugeX = t.GaugeLX = t.ArrowX = lx(e.X + K::kGaugeX);
    t.GaugeY = ly(e.Y + K::kGaugeY);
    t.GaugeLY = ly(e.Y + K::kGaugeLY);
    t.ArrowY = ly(e.Y + K::kArrowY);
    const HudBox& b = place.Of(HudPiece::Buttons);
    t.AX = lx(b.X + K::kA[0]);
    t.AY = ly(b.Y + K::kA[1]);
    return t;
}

bool TopHud::Apply(Oot3dNativeGame::NativeA32Memory& memory, uint32_t scene, const TopHudPositions& at,
                   const TopHudOpacity& opacity) {
    // The layout, through the scene's own pointers each frame (never a
    // remembered address the game may have freed).  Its panes are found
    // again whenever its root changes, and each is checked by its name and
    // parent before it's written.
    const uint32_t root = LiveRoot(memory, scene);
    if (!root) {
        mRoot = 0;
        return false;
    }
    if (root != mRoot) {
        mRoot = root;
        mInOut = Child(memory, mRoot, "N_InOut_00");
        mPosition = mInOut ? Child(memory, mInOut, "N_Position_00") : 0;
        for (int i = 0; i < 20; ++i) mPanes[kHearts + i] = Child(memory, mPosition, Numbered("L_Heart", i));
        for (int i = 0; i < 3; ++i) mPanes[kEffects + i] = Child(memory, mPosition, Numbered("L_Effects", i));
        for (int i = 0; i < 5; ++i) mPanes[kKeys + i] = Child(memory, mPosition, Numbered("L_Key", i));
        mPanes[kGauge] = Child(memory, mInOut, "L_HangonGauge_00");
        mPanes[kGaugeL] = Child(memory, mInOut, "L_HangonGaugeL_00");
        const uint32_t mask = Child(memory, mInOut, "N_Mask_00");
        mPanes[kArrow] = mask ? Child(memory, mask, "N_Arrow_00") : 0;
        mPanes[kA] = Child(memory, mInOut, "L_DoButton_00");
        mFill[0] = mPanes[kGauge] ? Below(memory, mPanes[kGauge], "P_FillMaterial_00") : 0;
        mFill[1] = mPanes[kGaugeL] ? Below(memory, mPanes[kGaugeL], "P_FillMaterial_00") : 0;
    }
    if (!Named(memory, mInOut, "N_InOut_00") || U32(memory, mInOut + kPaneParent) != mRoot) {
        mRoot = 0;
        return false;
    }
    // A pane is written only while it's still the one it was: its name, and
    // its parent's.
    auto still = [&](uint32_t pane, std::string_view name, uint32_t parent) {
        return pane && Named(memory, pane, name) && U32(memory, pane + kPaneParent) == parent;
    };
    // The gauge's fill (its picture's height scale), to tell when it changes.
    mEnergy = 0;
    for (uint32_t fill : mFill) {
        float scale[2] = {};
        if (fill && Named(memory, fill, "P_FillMaterial_00") &&
            memory.ReadBytes(fill + kPaneScale, std::span(reinterpret_cast<uint8_t*>(scale), 8)))
            mEnergy += scale[1];
    }
    // The game's own table of where each heart goes, kept from when the
    // layout was built (the start-time places): when health changes it puts
    // the animated heart, and the heart it trades places with, at entries of
    // it.  A heart or effect found on one of those places while the profile
    // wants another grid is moved to the same entry of the profile's grid.
    float home[60] = {};
    bool haveHome = false;
    if (const uint32_t ui = U32(memory, scene + kSceneUpperUi), hearts = InHeap(ui) ? U32(memory, ui + kUiHearts) : 0;
        InHeap(hearts) && memory.ReadBytes(hearts + kHeartSlots, std::span(reinterpret_cast<uint8_t*>(home), sizeof home))) {
        const float step = HudPartPlaces::kHeartStep;
        haveHome = true;
        for (int i = 0; i < 20 && haveHome; ++i)
            haveHome = std::fabs(home[i * 3] - (home[0] + step * float(i % 10))) < 0.5f &&
                       std::fabs(home[i * 3 + 1] - (home[1] - (i < 10 ? 0.0f : step))) < 0.5f;
        haveHome = haveHome && (std::fabs(home[0] - at.HeartX[0]) >= 0.5f || std::fabs(home[1] - at.HeartY[0]) >= 0.5f);
    }
    // The entry of the table a position is on, or -1 (positions that are on
    // the profile's grid too are left alone).
    auto homeSlot = [&](float x, float y) {
        if (!haveHome) return -1;
        for (int j = 0; j < 20; ++j)
            if (std::fabs(x - at.HeartX[j]) < 0.5f && std::fabs(y - at.HeartY[j]) < 0.5f) return -1;
        for (int k = 0; k < 20; ++k)
            if (std::fabs(x - home[k * 3]) < 0.5f && std::fabs(y - home[k * 3 + 1]) < 0.5f) return k;
        return -1;
    };
    // Hearts.  The game moves some of them itself: L_Heart_19 (the animated
    // heart) goes onto the heart that's partly full (and with twenty, that
    // heart's own pane goes to the last slot), and the refill effects go
    // onto the heart that changes.  So the hearts aren't written every
    // frame.  Wherever they are, they sit on a grid of two rows of ten
    // slots, 14 apart; when that grid isn't where the profile wants it
    // (another profile chosen, a save state from another layout, a layout
    // built anew), all of them move by the difference.
    {
        float hx[20], hy[20];
        bool all = true;
        for (int i = 0; i < 20 && all; ++i) {
            float v[2] = {};
            all = still(mPanes[kHearts + i], Numbered("L_Heart", i), mPosition) &&
                  memory.ReadBytes(mPanes[kHearts + i] + kPaneTranslate, std::span(reinterpret_cast<uint8_t*>(v), 8));
            hx[i] = v[0], hy[i] = v[1];
        }
        if (!all) {
            mRoot = 0;  // found again next frame
            return false;
        }
        // Where the grid is: the first column and the first row most hearts
        // agree on (the one or two the game has moved don't count).
        auto mostCommon = [](const float* v, int n) {
            float best = v[0];
            int bestCount = 0;
            for (int i = 0; i < n; ++i) {
                int count = 0;
                for (int j = 0; j < n; ++j) count += std::fabs(v[i] - v[j]) < 0.5f;
                if (count > bestCount) best = v[i], bestCount = count;
            }
            return best;
        };
        float col0[20], row0[10];
        for (int i = 0; i < 20; ++i) col0[i] = hx[i] - HudPartPlaces::kHeartStep * float(i % 10);
        for (int i = 0; i < 10; ++i) row0[i] = hy[i];
        const float dx = at.HeartX[0] - mostCommon(col0, 20), dy = at.HeartY[0] - mostCommon(row0, 10);
        // Every grid (the profiles' and the 3DS's) has the same spacing, so the
        // hearts and the effects on them all move by the same amount.
        if (std::fabs(dx) >= 0.5f || std::fabs(dy) >= 0.5f) {
            for (int i = 0; i < 20; ++i) WriteXY(memory, mPanes[kHearts + i], hx[i] + dx, hy[i] + dy);
            for (int i = 0; i < 3; ++i) {
                const uint32_t e = mPanes[kEffects + i];
                float v[2] = {};
                if (still(e, Numbered("L_Effects", i), mPosition) &&
                    memory.ReadBytes(e + kPaneTranslate, std::span(reinterpret_cast<uint8_t*>(v), 8)))
                    WriteXY(memory, e, v[0] + dx, v[1] + dy);
            }
        }
    }
    for (int i = 0; i < 23; ++i) {
        const uint32_t pane = i < 20 ? mPanes[kHearts + i] : mPanes[kEffects + i - 20];
        float v[2] = {};
        if (!memory.ReadBytes(pane + kPaneTranslate, std::span(reinterpret_cast<uint8_t*>(v), 8))) continue;
        if (const int k = homeSlot(v[0], v[1]); k >= 0 &&
            still(pane, i < 20 ? Numbered("L_Heart", i) : Numbered("L_Effects", i - 20), mPosition))
            WriteXY(memory, pane, at.HeartX[k], at.HeartY[k]);
    }
    for (int i = 0; i < 5; ++i)
        if (still(mPanes[kKeys + i], Numbered("L_Key", i), mPosition))
            WriteXY(memory, mPanes[kKeys + i], at.KeyX[i], at.KeyY[i]);
    const bool gauge = still(mPanes[kGauge], "L_HangonGauge_00", mInOut);
    const bool gaugeL = still(mPanes[kGaugeL], "L_HangonGaugeL_00", mInOut);
    const bool a = still(mPanes[kA], "L_DoButton_00", mInOut);
    if (!gauge || !gaugeL || !a) {
        mRoot = 0;  // found again next frame
        return false;
    }
    WriteXY(memory, mPanes[kGauge], at.GaugeX, at.GaugeY);
    WriteXY(memory, mPanes[kGaugeL], at.GaugeLX, at.GaugeLY);
    WriteXY(memory, mPanes[kA], at.AX, at.AY);
    // The game's hide animation, now a one-pixel slide: its progress becomes
    // the HUD's fade.
    float slide[2] = {};
    if (memory.ReadBytes(mInOut + kPaneTranslate, std::span(reinterpret_cast<uint8_t*>(slide), 8)))
        mHidden = std::clamp(std::fabs(slide[1]) / kInOutSlide, 0.0f, 1.0f);
    WriteAlpha(memory, mInOut, 1.0f - mHidden);
    // Each piece's own opacity (stepping aside, or shown only for a moment).
    // The game never sets these panes' alpha (it hides the unused gauge by
    // its visible flag), so they're written every frame: 255 when shown.
    WriteAlpha(memory, mPosition, opacity.Hearts);
    WriteAlpha(memory, mPanes[kGauge], opacity.Energy);
    WriteAlpha(memory, mPanes[kGaugeL], opacity.Energy);
    WriteAlpha(memory, mPanes[kA], opacity.A);
    return true;
}

}  // namespace albw
