// See albw_hud_panes.h.
#include "albw_hud_panes.h"

#include <cstring>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "oot3d_native_a32_memory.h"

namespace albw {

namespace {

constexpr uint32_t kPaneParent = 0x0C, kPaneChildren = 0x14, kPaneFlags = 0x44, kPaneName = 0x80;
constexpr uint32_t kPaneNameSize = 24;
// Shown when bit 0 is set and bit 4 clear: every pane the game hides has
// bit 4 set (0x10-0x13: the dimmers off, the X button's ring and item with
// nothing on X, the item panel closed), whatever bit 0 says.
constexpr uint8_t kPaneVisible = 0x01, kPaneHidden = 0x10, kPaneInfluencesAlpha = 0x02;
bool Shown(uint8_t flags) { return (flags & kPaneVisible) && !(flags & kPaneHidden); }
constexpr uint32_t kLayoutRoot = 0x84;
constexpr uint32_t kUiFieldLayout = 0x1C, kUiItemButtons = 0x158, kOwnerLayout = 0x1C;
constexpr uint32_t kSceneDimmers[] = {0x84, 0x88};
constexpr int kMaxPanes = 600;  // a search gives up after this many (the item buttons' layout has ~200)

class Reader {
public:
    explicit Reader(const Oot3dNativeGame::NativeA32Memory& memory) : mMemory(memory) {}

    // Copies (ReadBytes), not live pointers: a GetReadPointer is recorded as
    // escaped for the rest of the frame.
    uint32_t U32(uint32_t address) const {
        uint8_t b[4] = {};
        if (!mMemory.ReadBytes(address, b)) return 0;
        uint32_t v;
        std::memcpy(&v, b, 4);
        return v;
    }
    static bool InHeap(uint32_t address) { return address >= 0x14000000U && address < 0x18000000U && !(address & 3); }

    bool Named(uint32_t pane, std::string_view name) const {
        if (!InHeap(pane)) return false;
        char p[kPaneNameSize];
        if (name.size() >= kPaneNameSize ||
            !mMemory.ReadBytes(pane + kPaneName, std::span(reinterpret_cast<uint8_t*>(p), kPaneNameSize)))
            return false;
        return std::memcmp(p, name.data(), name.size()) == 0 && p[name.size()] == '\0';
    }
    // A layout's root pane, through the object at `owner` (its +0x1C).
    uint32_t Root(uint32_t owner) const {
        if (!InHeap(owner)) return 0;
        const uint32_t layout = U32(owner + kOwnerLayout);
        if (!InHeap(layout)) return 0;
        const uint32_t root = U32(layout + kLayoutRoot);
        return Named(root, "RootPane") ? root : 0;
    }
    // The first pane called `name` under `top` (itself included).
    // The first pane called `name` under `top` (itself included), or 0
    // (also when the tree is larger than a search allows).
    uint32_t Find(uint32_t top, std::string_view name) const {
        std::vector<uint32_t> stack{top};
        int seen = 0;
        while (!stack.empty() && seen < kMaxPanes) {
            const uint32_t pane = stack.back();
            stack.pop_back();
            ++seen;
            if (Named(pane, name)) return pane;
            const uint32_t head = pane + kPaneChildren;
            for (uint32_t node = U32(head), n = 0; node != head && InHeap(node) && n < 256; node = U32(node), ++n)
                stack.push_back(node - 4);
            if (stack.size() > size_t(kMaxPanes)) return 0;
        }
        return 0;
    }
    // Whether `pane` is `ancestor` or below it.
    bool Under(uint32_t pane, uint32_t ancestor) const {
        for (int n = 0; InHeap(pane) && n < 32; pane = U32(pane + kPaneParent), ++n)
            if (pane == ancestor) return true;
        return false;
    }
    // The flags and alpha bytes.
    std::pair<uint8_t, uint8_t> State(uint32_t pane) const {
        uint8_t b[2] = {};
        mMemory.ReadBytes(pane + kPaneFlags, b);
        return {b[0], b[1]};
    }
    // As drawn: 0 when it or a parent is hidden, else its alpha times each
    // parent's that passes its alpha down.
    float Opacity(uint32_t pane) const {
        if (!pane) return 0;
        auto [flags, alpha] = State(pane);
        if (!Shown(flags)) return 0;
        float o = alpha / 255.0f;
        uint32_t parent = U32(pane + kPaneParent);
        for (int n = 0; InHeap(parent) && n < 32; parent = U32(parent + kPaneParent), ++n) {
            std::tie(flags, alpha) = State(parent);
            if (!Shown(flags)) return 0;
            if (flags & kPaneInfluencesAlpha) o *= alpha / 255.0f;
        }
        return o;
    }

private:
    const Oot3dNativeGame::NativeA32Memory& mMemory;
};

}  // namespace

HudPanes HudPaneReader::Read(const Oot3dNativeGame::NativeA32Memory& memory, uint32_t scene, uint32_t lowerUi) {
    HudPanes out;
    const Reader r(memory);
    if (!Reader::InHeap(lowerUi)) return out;
    static_assert(kUiFieldLayout == kOwnerLayout, "the UI object holds its field layout as an owner does");
    const uint32_t mainRoot = r.Root(lowerUi);
    const uint32_t selectRoot = r.Root(r.U32(lowerUi + kUiItemButtons));
    if (!mainRoot || !selectRoot) return out;

    static constexpr const char* kNames[kCount] = {"N_Rupee_00", "P_Bbtn_00", "L_Warp_00", "P_Kinshi_00",
                                                   "L_Xbtn_00",  "P_Btn_00",  "L_Item_00", "L_Ybtn_00",
                                                   "P_Btn_00",   "L_Item_00", "N_Window_00"};
    // Each cached pane must still have its name and still hang where it was
    // found (under its own button and layout): a freed or rebuilt pane can
    // keep its old name in memory.
    const uint32_t parentOf[kCount] = {mainRoot,  mainRoot,          mainRoot,     mPanes[kWarp],
                                       selectRoot, mPanes[kXbtn],    mPanes[kXbtn], selectRoot,
                                       mPanes[kYbtn], mPanes[kYbtn], selectRoot};
    bool found = mainRoot == mMainRoot && selectRoot == mSelectRoot;
    for (int i = 0; found && i < kCount; ++i) found = r.Named(mPanes[i], kNames[i]) && r.Under(mPanes[i], parentOf[i]);
    if (!found) {
        // A search that failed is tried again when the layouts change, or
        // every half second, rather than every frame.
        if (mainRoot == mFailedMain && selectRoot == mFailedSelect && ++mFailedFrames < 30) return out;
        mFailedFrames = 0;
        // The ring and item names repeat in X's and Y's buttons: each is
        // looked for under its own button.
        mMainRoot = mainRoot, mSelectRoot = selectRoot;
        mPanes[kRupee] = r.Find(mainRoot, kNames[kRupee]);
        mPanes[kBbtn] = r.Find(mainRoot, kNames[kBbtn]);
        mPanes[kWarp] = r.Find(mainRoot, kNames[kWarp]);
        mPanes[kKinshi] = mPanes[kWarp] ? r.Find(mPanes[kWarp], kNames[kKinshi]) : 0;
        for (const Pane button : {kXbtn, kYbtn}) {
            mPanes[button] = r.Find(selectRoot, kNames[button]);
            mPanes[button + 1] = mPanes[button] ? r.Find(mPanes[button], kNames[button + 1]) : 0;
            mPanes[button + 2] = mPanes[button] ? r.Find(mPanes[button], kNames[button + 2]) : 0;
        }
        mPanes[kWindow] = r.Find(selectRoot, kNames[kWindow]);
        for (int i = 0; i < kCount; ++i) {
            if (!mPanes[i]) {
                mMainRoot = mSelectRoot = 0;
                mFailedMain = mainRoot, mFailedSelect = selectRoot;
                return out;
            }
        }
    }

    out.Valid = true;
    out.Rupees = r.Opacity(mPanes[kRupee]);
    out.B = r.Opacity(mPanes[kBbtn]);
    out.Bell = r.Opacity(mPanes[kWarp]);
    out.BellBlocked = r.Opacity(mPanes[kKinshi]) > 0.3f;
    // A button shows its ring (gold rimmed once the bell is had) or, before
    // then, only the item on it: either is the button showing.
    auto button = [&](Pane b) {
        const float shown = r.Opacity(mPanes[b]);
        const float ring = r.Opacity(mPanes[b + 1]), item = r.Opacity(mPanes[b + 2]);
        return shown * (ring > item ? ring : item);
    };
    out.X = button(kXbtn);
    out.Y = button(kYbtn);
    out.ItemPanel = r.Opacity(mPanes[kWindow]) > 0.5f;
    for (const uint32_t at : kSceneDimmers) {
        if (!Reader::InHeap(scene)) break;
        const uint32_t root = r.Root(r.U32(scene + at));
        const uint32_t head = root + kPaneChildren, first = root ? r.U32(head) : 0;
        if (root && first != head && r.Named(first - 4, "P_BG_00") && r.Opacity(first - 4) > 0.05f) out.Dimmed = true;
    }
    return out;
}

}  // namespace albw
