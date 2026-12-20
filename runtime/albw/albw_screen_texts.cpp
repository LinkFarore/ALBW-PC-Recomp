// See albw_screen_texts.h.
#include "albw_screen_texts.h"

#include "albw_region.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "oot3d_native_a32_memory.h"

namespace albw {

namespace {

constexpr uint32_t kHeapStart = 0x14000000U, kHeapEnd = 0x18000000U;
constexpr uint32_t kPaneParent = 0x0C, kPaneChildren = 0x14, kPaneFlags = 0x44, kPaneName = 0x80;
constexpr uint32_t kTextString = 0xA4, kTextLength = 0xCE;
constexpr size_t kMaxText = 1024;  // characters read at most

class Reader {
public:
    explicit Reader(const Oot3dNativeGame::NativeA32Memory& memory) : mMemory(memory) {}
    static bool InHeap(uint32_t a) { return a >= kHeapStart && a < kHeapEnd && !(a & 3); }
    uint32_t U32(uint32_t a) const {
        uint8_t b[4] = {};
        if (!mMemory.ReadBytes(a, b)) return 0;
        uint32_t v;
        std::memcpy(&v, b, 4);
        return v;
    }
    bool Named(uint32_t pane, std::string_view name) const {
        if (!InHeap(pane)) return false;
        char p[24];
        if (!mMemory.ReadBytes(pane + kPaneName, std::span(reinterpret_cast<uint8_t*>(p), sizeof p))) return false;
        return std::memcmp(p, name.data(), name.size()) == 0 && p[name.size()] == '\0';
    }
    uint32_t Parent(uint32_t pane) const { return U32(pane + kPaneParent); }
    // The first child of `pane` (0 if none).
    uint32_t FirstChild(uint32_t pane) const {
        const uint32_t head = pane + kPaneChildren, node = U32(head);
        return InHeap(node) && node != head ? node - 4 : 0;
    }
    // As drawn: 0 when it or a parent is hidden, else its alpha times each
    // parent's that passes alpha down (as albw_hud_panes.cpp).
    float Opacity(uint32_t pane) const {
        float o = 1;
        bool first = true;
        for (int n = 0; InHeap(pane) && n < 32; pane = Parent(pane), ++n) {
            uint8_t b[2] = {};
            mMemory.ReadBytes(pane + kPaneFlags, b);
            if (!(b[0] & 1) || (b[0] & 0x10)) return 0;
            if (first || (b[0] & 2)) o *= b[1] / 255.0f;
            first = false;
        }
        return o;
    }
    // The pane's string: up to its length or a NUL, the game's control
    // tags (0x0E group, type, size, parameters; 0x0F closing) left out, the
    // button icons (U+E000..E005) kept for the painter.  Empty when it
    // doesn't look like text (a pane that isn't what it was).
    std::u16string Text(uint32_t pane) const {
        const uint32_t at = U32(pane + kTextString);
        uint8_t lb[2] = {};
        if (at < kHeapStart || at >= kHeapEnd || (at & 1) || !mMemory.ReadBytes(pane + kTextLength, lb)) return {};
        const size_t length = std::min<size_t>(kMaxText, size_t(lb[0] | lb[1] << 8));
        std::vector<uint8_t> raw(length * 2);
        if (length == 0 || !mMemory.ReadBytes(at, raw)) return {};
        std::u16string out;
        for (size_t i = 0; i + 1 < raw.size();) {
            const char16_t c = char16_t(raw[i] | raw[i + 1] << 8);
            i += 2;
            if (c == 0) break;
            if (c == 0x0E) {
                if (i + 6 > raw.size()) break;
                i += 6 + size_t(raw[i + 4] | raw[i + 5] << 8);
                continue;
            }
            if (c == 0x0F) {
                i += 4;
                continue;
            }
            if (c >= 0xE000 && c <= 0xE005) {
                out += c;
                continue;
            }
            if (c >= 0xE000 && c <= 0xF8FF) continue;   // other icons
            if (c < 0x20 && c != u'\n') return {};     // not text
            out += c;
        }
        return out;
    }
    // The title's prompt: RootPane > N_InOut_00 > T_PressButton_00, the
    // root's first child P_BG_00.
    bool IsTitle(uint32_t pane) const {
        if (!Named(pane, "T_PressButton_00")) return false;
        const uint32_t inOut = Parent(pane), root = Parent(inOut);
        return Named(inOut, "N_InOut_00") && Named(root, "RootPane") && Named(FirstChild(root), "P_BG_00");
    }
    // The story's caption: RootPane > T_Text_00, the root's first child P_Base_00.
    bool IsStory(uint32_t pane) const {
        if (!Named(pane, "T_Text_00")) return false;
        const uint32_t root = Parent(pane);
        return Named(root, "RootPane") && Named(FirstChild(root), "P_Base_00");
    }

    // One pass over [start, start + size) for the names in `names`: each
    // pane found that `checks[n]` accepts goes to found[n] (the last wins).
    template <size_t N, typename Check>
    void Search(uint32_t start, uint32_t size, const std::array<std::string_view, N>& names,
                const std::array<bool, N>& wanted, Check&& check, std::array<uint32_t, N>& found) const {
        // Page by page through the fast path only: a page the GPU writes to
        // (a frame buffer, a texture) would make a plain read wait for the GPU,
        // and no layout lives there.
        constexpr uint32_t kPage = 0x1000, kOverlap = 32;
        uint8_t buffer[kPage + kOverlap];
        for (uint32_t base = start; base < start + size && base < kHeapEnd; base += kPage) {
            if (!mMemory.ReadBytesFast(base, std::span(buffer, kPage))) continue;
            // A little of the next page, so a name starting near the edge is seen.
            if (base + kPage >= kHeapEnd || !mMemory.ReadBytesFast(base + kPage, std::span(buffer + kPage, kOverlap)))
                std::memset(buffer + kPage, 0, kOverlap);
            // Every name starts at a 4-aligned offset (the pane is aligned,
            // its name at +0x80): only those are compared.
            for (uint32_t off = 0; off < kPage; off += 4) {
                if (buffer[off] != 'T') continue;
                for (size_t n = 0; n < N; ++n) {
                    const auto& name = names[n];
                    if (!wanted[n] || off + name.size() + 1 > kPage + kOverlap ||
                        std::memcmp(buffer + off, name.data(), name.size()) != 0 || buffer[off + name.size()] != 0)
                        continue;
                    const uint32_t at = base + off;
                    if (at >= kHeapStart + kPaneName && check(n, at - kPaneName)) found[n] = at - kPaneName;
                }
            }
        }
    }

private:
    const Oot3dNativeGame::NativeA32Memory& mMemory;
};

}  // namespace

ScreenTexts ScreenTextReader::Read(const Oot3dNativeGame::NativeA32Memory& memory, bool look, bool touchBlank) {
    ScreenTexts out;
    const Reader r(memory);
    // The scene: its object and class (vtable), through the region's scene global.
    uint32_t scene = 0, sceneVtable = 0;
    if (const uint32_t global = ActiveRegion().SceneGlobal) {
        scene = r.U32(global);
        if (Reader::InHeap(scene)) sceneVtable = r.U32(scene);
        else scene = 0;
    }
    ++mFrame;
    if (scene != mScene) mScene = scene, mTitleSeenHere = false, mShownFrames = 0;
    if (!touchBlank && look) ++mShownFrames;
    // A pane found in one scene isn't trusted in the next (its layout went
    // with the old scene, however much of it is still in memory); panes found
    // before must also still be what they were.
    if (mTitle && (scene != mTitleScene || !r.IsTitle(mTitle))) mTitle = 0;
    if (mStory && (scene != mStoryScene || !r.IsStory(mStory))) mStory = 0;
    // The story is told after the title has been left alone: it's looked for
    // within two minutes of the title (in its own field scene, more slowly).
    const bool storyWindow = mTitleFrame && mFrame - mTitleFrame < 7200;
    // The search sweeps the heap a slice a frame (1 MB without the field UI:
    // about 64 frames for all of it; 256 KB in the story's field scene), so
    // it never holds a frame up.
    const std::array<bool, 2> wanted = {!mTitle && look, !mStory && (look || storyWindow)};
    if (wanted[0] || wanted[1]) {
        const uint32_t slice = look ? 1U << 20 : 1U << 18;
        if (mCursor < kHeapStart || mCursor >= kHeapEnd) mCursor = kHeapStart, mSweeps += look ? 1 : 0;
        std::array<uint32_t, 2> found = {mTitle, mStory};
        r.Search<2>(mCursor, slice, {"T_PressButton_00", "T_Text_00"}, wanted,
                    [&](size_t n, uint32_t p) {
                        // The title's layout as soon as it exists (shown
                                        // or not); the story's when it shows.
                        return n == 0 ? r.IsTitle(p) : r.IsStory(p) && r.Opacity(p) > 0;
                    },
                    found);
        if (found[0] != mTitle) mTitle = found[0], mTitleScene = scene;
        if (found[1] != mStory) mStory = found[1], mStoryScene = scene;
        mCursor += slice;
    }
    // Sweeps count from when the touch screen shows something (the title's
    // layout exists by then): a sweep during the intro proves nothing.
    if (!look || touchBlank) mSweeps = 0;
    if (mStory) {
        out.StoryShown = r.Opacity(r.Parent(mStory)) > 0.01f;
        out.StoryOpacity = r.Opacity(mStory);
        if (out.StoryOpacity > 0) out.Story = r.Text(mStory);
    }
    if (mTitle && look) {
        out.TitleShown = r.Opacity(r.Parent(mTitle)) > 0.01f;  // N_InOut_00: 0 once the file select is up
        out.TitleOpacity = r.Opacity(mTitle);
        if (out.TitleOpacity > 0) out.Title = r.Text(mTitle);
    }
    if (out.TitleShown) {
        mTitleFrame = mFrame;
        mTitleSeenHere = true;
        if (sceneVtable) mTitleSceneVtable = sceneVtable;
    }
    // Whether the touch screen may come up as a panel: in the title's scene
    // (the file select); when that scene isn't known yet, once a full search
    // hasn't found the title (rather than never: a save state loaded into the
    // file select, another version whose title wasn't found).
    if (mTitleSceneVtable && sceneVtable != mTitleSceneVtable)
        out.MenuScene = false;  // another kind of scene (play, its loads)
    else if (mTitle)            // the title's scene: once the title has shown (the intro before it
                                // has its own wood screen), or after 20 s of a touch screen showing
                                // something (a save state loaded into the file select)
        out.MenuScene = mTitleSeenHere || mShownFrames > 1200;
    else
        out.MenuScene = mSweeps >= 2;  // no title in memory at all (another version's names?)
    return out;
}

}  // namespace albw
