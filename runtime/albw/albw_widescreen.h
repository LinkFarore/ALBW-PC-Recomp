// Widescreen: the game's 3D cameras see a 16:9 view.
//
// Every perspective camera in the game is an object whose vtable is
// RegionInfo::PerspectiveCameraVtable; it keeps its aspect ratio (5:3 for the top
// screen) at +0xAC and a "projection changed" flag at +0x04 (both set by the
// game's SetPerspective, 0x0049840C, and the constructor, 0x00498564).  The
// port finds those objects in the game's heap and changes 5:3 to the shape
// chosen (16:9, 16:10 or the window's: ViewAspect), so
// the projection (and the game's own culling) take in a wider view.  The
// picture is still drawn into the 3DS's 400x240 buffer, a little squeezed,
// and the presenter shows that buffer 16:9 (LayoutState::TopStretch), so the
// scene comes out with the right proportions and more of it at the sides.
// The 2D HUD drawn by the game into the same buffer is stretched by the same
// factor (at most 6.7%).
#pragma once

#include <cstdint>
#include <vector>

namespace Oot3dNativeGame {
class NativeA32Memory;
}

namespace albw {

class Widescreen {
public:
    // The aspect the cameras should have (0: leave them at 5:3).
    void SetAspect(float aspect) { mAspect = aspect; }
    // Once per frame.  `field`: the player is in the field (3D on the top
    // screen); elsewhere the cameras go back to 5:3.  Returns whether the
    // cameras are widened now (the presenter stretches the top screen then).
    bool Frame(Oot3dNativeGame::NativeA32Memory& memory, bool field);
    // The top screen's horizontal stretch for the presenter (1: none).
    float Stretch() const;
    // A savestate was loaded: its cameras may have been widened by another
    // run (or with widescreen on, if it's off now), so they're looked for
    // again at once, 16:9 ones included, and set to what's wanted now.
    void StateLoaded();
    size_t CameraCount() const { return mCameras.size(); }

private:
    // Cameras are found by searching the heap: all at once on a scene change,
    // and then again every two seconds a megabyte per frame (rooms and
    // cutscenes add cameras), so no single frame pays for the whole search.
    bool IsCamera(const uint8_t* p) const;
    const uint8_t* Heap(Oot3dNativeGame::NativeA32Memory& memory);
    void Search(const uint8_t* heap, uint32_t from, uint32_t to, std::vector<uint32_t>& out) const;
    void ScanNow(Oot3dNativeGame::NativeA32Memory& memory);
    void ScanStep(Oot3dNativeGame::NativeA32Memory& memory);

    float mAspect = 0, mApplied = 0;  // wanted; last written (to undo it)
    uint32_t mHeapSize = 0;
    bool mActive = false, mScanning = false;
    uint32_t mFrames = 0, mScene = 0, mScanPos = 0;
    int mLogs = 0;
    std::vector<uint32_t> mCameras, mFound;
};

// The 3D view's aspect for the Aspect setting (Settings::Aspect: 0 the 3DS's
// 5:3, which is 0 here; 1 16:9; 2 16:10; 3 the window's own, between them,
// when the top screen fills the window).
float ViewAspect(int setting, bool fillWindow, int width, int height);

}  // namespace albw
