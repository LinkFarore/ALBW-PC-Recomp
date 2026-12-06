// See albw_widescreen.h.
#include "albw_widescreen.h"

#include "oot3d_native_a32_memory.h"

#include <bit>
#include <cmath>
#include <cstring>

namespace albw {

namespace {

constexpr uint32_t kPerspectiveCameraVtable = 0x006F6FFC;
constexpr uint32_t kCameraDirty = 0x04;    // u8, 1: rebuild the projection
constexpr uint32_t kCameraAspect = 0xAC;   // f32
constexpr uint32_t kHeapBase = 0x14000000; // the linear heap, where the game's heap lives
constexpr uint32_t kHeapSize = 0x04000000;
constexpr uint32_t kSceneGlobal = 0x007142C8;
constexpr float kNative = 400.0f / 240.0f;

bool Near(float a, float b) { return std::fabs(a - b) < 0.002f; }

}  // namespace

float Widescreen::Stretch() const { return mActive && mAspect > 0 ? mAspect / kNative : 1.0f; }

void Widescreen::Scan(Oot3dNativeGame::NativeA32Memory& memory) {
    mCameras.clear();
    // The heap is one region (the linear heap); find how much of it is mapped
    // and read it straight.
    if (mHeapSize == 0) {
        uint32_t lo = 0, hi = kHeapSize;
        while (hi - lo > 0x1000) {
            const uint32_t mid = (lo + hi) / 2 & ~0xFFFU;
            if (memory.GetReadPointer(kHeapBase, mid)) lo = mid;
            else hi = mid;
        }
        mHeapSize = lo;
    }
    const uint8_t* heap = mHeapSize ? memory.GetReadPointer(kHeapBase, mHeapSize) : nullptr;
    if (!heap) return;
    for (uint32_t off = 0; off + kCameraAspect + 4 <= mHeapSize; off += 4) {
        uint32_t word;
        std::memcpy(&word, heap + off, 4);
        if (word != kPerspectiveCameraVtable) continue;
        float aspect;
        std::memcpy(&aspect, heap + off + kCameraAspect, 4);
        if (Near(aspect, kNative) || (mApplied > 0 && Near(aspect, mApplied))) mCameras.push_back(kHeapBase + off);
    }
}

bool Widescreen::Frame(Oot3dNativeGame::NativeA32Memory& memory, bool field) {
    const bool want = mAspect > 0 && field;
    uint32_t scene = 0;
    memory.Read32(kSceneGlobal, &scene);
    // Find the cameras again after a scene change and once a second (rooms
    // and cutscenes make new ones).
    if (scene != mScene || ++mFrames >= 60 || (want && mCameras.empty() && mFrames % 10 == 0)) {
        mScene = scene;
        mFrames = 0;
        if (want || mApplied > 0) Scan(memory);
    }
    const float target = want ? mAspect : kNative;
    for (uint32_t camera : mCameras) {
        uint32_t vtable = 0, bits = 0;
        if (!memory.Read32(camera, &vtable) || vtable != kPerspectiveCameraVtable) continue;
        if (!memory.Read32(camera + kCameraAspect, &bits)) continue;
        const float aspect = std::bit_cast<float>(bits);
        if (Near(aspect, target)) continue;
        if (!Near(aspect, kNative) && !(mApplied > 0 && Near(aspect, mApplied))) continue;  // someone else's
        if (want) mApplied = target;
        memory.Write32(camera + kCameraAspect, std::bit_cast<uint32_t>(target));
        memory.Write8(camera + kCameraDirty, 1);
    }
    mActive = want && !mCameras.empty();
    return mActive;
}

}  // namespace albw
