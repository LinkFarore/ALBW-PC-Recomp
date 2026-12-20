// See albw_widescreen.h.
#include "albw_widescreen.h"

#include "albw_region.h"

#include "oot3d_native_a32_memory.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace albw {

namespace {

constexpr uint32_t kCameraDirty = 0x04;    // u8, 1: rebuild the projection
constexpr uint32_t kCameraAspect = 0xAC;   // f32
constexpr uint32_t kHeapBase = 0x14000000; // the linear heap, where the game's heap lives
constexpr uint32_t kHeapSize = 0x04000000;
constexpr uint32_t kChunk = 0x00100000;    // the background search reads 1 MB a frame
constexpr float kNative = 400.0f / 240.0f;
constexpr float kWide = 16.0f / 9.0f;  // what SetAspect is given when widescreen is on

bool Near(float a, float b) { return std::fabs(a - b) < 0.002f; }
// The aspects the port writes: 16:9, 16:10 and the window's own (a
// multiple of 1/256 between them), and the 3DS's own 5:3.  A camera with one
// of these is the top screen's; other aspects (the touch screen's 4:3, a
// letterboxed or offscreen camera) are someone else's.
constexpr float kLeast = 1.6f, kMost = 16.0f / 9.0f, kGrid = 256.0f;
bool Ours(float a) {
    if (Near(a, kNative) || Near(a, kMost) || Near(a, kLeast)) return true;
    return a > kLeast && a < kMost && std::fabs(a * kGrid - std::round(a * kGrid)) < 1e-3f;
}
}  // namespace

float Widescreen::Stretch() const { return mActive && mAspect > 0 ? mAspect / kNative : 1.0f; }

bool Widescreen::IsCamera(const uint8_t* p) const {
    uint32_t word;
    std::memcpy(&word, p, 4);
    if (word != ActiveRegion().PerspectiveCameraVtable) return false;
    float aspect;
    std::memcpy(&aspect, p + kCameraAspect, 4);
    return Ours(aspect);
}

const uint8_t* Widescreen::Heap(Oot3dNativeGame::NativeA32Memory& memory) {
    // The heap is one region (the linear heap); find how much of it is mapped.
    if (mHeapSize == 0) {
        uint32_t lo = 0, hi = kHeapSize;
        while (hi - lo > 0x1000) {
            const uint32_t mid = (lo + hi) / 2 & ~0xFFFU;
            if (memory.GetReadPointer(kHeapBase, mid)) lo = mid;
            else hi = mid;
        }
        mHeapSize = lo;
    }
    return mHeapSize > kCameraAspect + 4 ? memory.GetReadPointer(kHeapBase, mHeapSize) : nullptr;
}

// Searches [from, to) of the heap, adding cameras to `out`.
void Widescreen::Search(const uint8_t* heap, uint32_t from, uint32_t to, std::vector<uint32_t>& out) const {
    to = std::min(to, mHeapSize - (kCameraAspect + 4));
    for (uint32_t off = from; off < to; off += 4)
        if (IsCamera(heap + off)) out.push_back(kHeapBase + off);
}

void Widescreen::StateLoaded() {
    // The loaded memory may hold cameras this run never widened, so mApplied
    // (which marks a 16:9 camera as ours) can't be trusted: count 16:9 as ours
    // and force a full search on the next frame.
    if (mApplied == 0) mApplied = kWide;
    mScene = ~0U;
    mCameras.clear();
    mFound.clear();
    mScanning = false;
}

void Widescreen::ScanNow(Oot3dNativeGame::NativeA32Memory& memory) {
    const auto start = std::chrono::steady_clock::now();
    mCameras.clear();
    mFound.clear();
    mScanPos = 0;
    mScanning = false;
    if (const uint8_t* heap = Heap(memory)) Search(heap, 0, mHeapSize, mCameras);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (mLogs < 20) {
        ++mLogs;
        std::fprintf(stderr, "[widescreen] %zu camera(s), heap searched in %.1f ms\n", mCameras.size(), ms);
    }
}

void Widescreen::ScanStep(Oot3dNativeGame::NativeA32Memory& memory) {
    const uint8_t* heap = Heap(memory);
    if (!heap) return;
    Search(heap, mScanPos, mScanPos + kChunk, mFound);
    mScanPos += kChunk;
    if (mScanPos >= mHeapSize) {  // done: these are the cameras now
        mCameras.swap(mFound);
        mFound.clear();
        mScanPos = 0;
        mScanning = false;
    }
}

bool Widescreen::Frame(Oot3dNativeGame::NativeA32Memory& memory, bool field) {
    const bool want = mAspect > 0 && field;
    uint32_t scene = 0;
    if (ActiveRegion().SceneGlobal) memory.Read32(ActiveRegion().SceneGlobal, &scene);
    if (want || mApplied > 0) {
        if (scene != mScene) {
            // A new scene: find its cameras at once (the screen is changing
            // anyway), so its first frames are already right.
            mScene = scene;
            ScanNow(memory);
            mFrames = 0;
        } else if (mScanning) {
            ScanStep(memory);  // rooms and cutscenes add cameras: look again, a little each frame
        } else if (++mFrames >= (mCameras.empty() ? 30u : 120u)) {
            mFrames = 0;
            mScanning = true;
            mScanPos = 0;
            mFound.clear();
        }
    } else {
        mScene = scene;
    }
    const float target = want ? mAspect : kNative;
    for (uint32_t camera : mCameras) {
        uint32_t vtable = 0, bits = 0;
        if (!memory.Read32(camera, &vtable) || vtable != ActiveRegion().PerspectiveCameraVtable) continue;
        if (!memory.Read32(camera + kCameraAspect, &bits)) continue;
        const float aspect = std::bit_cast<float>(bits);
        if (Near(aspect, target)) continue;
        if (!Ours(aspect)) continue;  // someone else's
        if (want) mApplied = target;
        memory.Write32(camera + kCameraAspect, std::bit_cast<uint32_t>(target));
        memory.Write8(camera + kCameraDirty, 1);
    }
    mActive = want && !mCameras.empty();
    return mActive;
}

float ViewAspect(int setting, bool fillWindow, int width, int height) {
    switch (setting) {
    case 1: return kWide;
    case 2: return kLeast;
    case 3:
        // The window's shape, between 16:10 and 16:9 (the game's own text and
        // hearts are stretched with the view: no further than that).  Other
        // layouts than the single screen: 16:9.
        if (!fillWindow || width <= 0 || height <= 0) return kWide;
        {
            const float a = std::clamp(float(width) / float(height), kLeast, kMost);
            return Near(a, kLeast) || Near(a, kMost) ? a : std::round(a * kGrid) / kGrid;  // see Ours
        }
    default: return 0;
    }
}

}  // namespace albw
