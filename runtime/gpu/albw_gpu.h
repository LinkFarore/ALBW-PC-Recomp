// The 3DS GPU for the native port, built on Azahar's video_core.
//
// Implements the host's NativeA32CtrPicaBridge: GSP commands (command lists,
// memory fills, display transfers, texture copies), GPU register writes and
// framebuffer swaps go to Azahar's PICA core and rasterizer, exactly as in
// Azahar's own VideoCore::GPU.  The header exposes no Azahar types.
#pragma once

#include "oot3d_native_a32_ctr_pica_bridge.h"
#include "oot3d_native_a32_memory.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace albw_gpu {

struct GpuConfig {
    uint32_t LinearHeapVirtual = 0;
    size_t LinearHeapSize = 0;
    uint32_t VramVirtual = 0;
    size_t VramSize = 0;
};

struct Screen {
    int Width = 0;   // 400 (top) or 320 (bottom)
    int Height = 0;  // 240
    std::vector<uint32_t> Rgba;  // row-major, R in the low byte
};

// Where a 3DS screen goes in the window, in window pixels (landscape).
enum class Mask : uint8_t { None, Ellipse, RoundRect };

struct ScreenRect {
    float X = 0, Y = 0, W = 0, H = 0;  // W == 0: not drawn
    float Opacity = 1.0f;
    // The part of the 3DS screen shown, normalised (0..1, landscape).
    float SrcX0 = 0, SrcY0 = 0, SrcX1 = 1, SrcY1 = 1;
    // Shape of the quad: soft-edged ellipse or rounded rectangle (radius and
    // edge softness in window pixels).
    Mask Shape = Mask::None;
    float Radius = 0, Softness = 1.5f;
};

// The player's picture settings, for the 3DS screens (the port's HUD art
// gets the colour-vision filter only, so it stays like the frames around it):
// brightness -0.5..0.5 (0), contrast 0.5..1.5 (1), saturation 0..2 (1), gamma
// 0.5..2 (1); a colour-vision filter that moves the colours a red-, green-
// or blue-weak eye confuses into ones it tells apart (0 off, 1 protan,
// 2 deutan, 3 tritan); FXAA on the top screen (smooths jagged edges).
struct PictureSettings {
    float Brightness = 0, Contrast = 1, Saturation = 1, Gamma = 1;
    int ColorFilter = 0;
    bool Fxaa = false;
    // Original 3DS sharpness: the 3DS screens are enlarged with crisp pixel
    // edges (each 3DS pixel a sharp square, its edge blended over one window
    // pixel), for a 3D drawn at the 3DS's own 400x240.
    bool Sharp = false;
    bool Neutral() const {
        return Brightness == 0 && Contrast == 1 && Saturation == 1 && Gamma == 1 && ColorFilter == 0;
    }
};

// Screen filters over the whole window (game, HUD and the port's menu),
// on the 3DS's pixel grid (that of the top screen as shown, or the bottom
// screen's when the top one isn't): a look (0 off, 1 scanlines, 2 LCD grid,
// 3 CRT) at Strength 0.25..1, the 3DS screen's colours (Colours 1) and a
// glow around bright parts (0 off, 1 soft, 2 strong).
struct ScreenFilter {
    int Look = 0;
    float Strength = 0.75f;
    int Colours = 0;
    int Glow = 0;
    bool Active() const { return Look != 0 || Colours != 0 || Glow != 0; }
};

// A before/after picture of the filters (the menu's preview), in window
// pixels: the middle of the game's picture, enlarged until a 3DS pixel is
// about 9 window pixels; the left half as drawn, the right half filtered.
struct FilterPreview {
    float X = 0, Y = 0, W = 0, H = 0;  // W 0: none
    // Only this part of it is shown (the menu's scrolled view).
    float ClipX0 = 0, ClipY0 = 0, ClipX1 = 1e9f, ClipY1 = 1e9f;
};

// ScreenQuad::Screen for the port's own art (Gpu::SetUiAtlas).
inline constexpr int kUiAtlas = 3;

// One quad in the window: a 3DS screen (or a crop of it), a solid colour
// (frames, shadows, dimming), or a piece of the UI atlas (Screen kUiAtlas:
// Rect.Src* are atlas coordinates, 0..1, and Color tints it, 0xFFFFFFFF as is).
struct ScreenQuad {
    int Screen = 0;  // 0 top, 1 bottom, -1 solid colour, kUiAtlas
    ScreenRect Rect;
    uint32_t Color = 0xFF000000;  // 0xAABBGGRR
};

// A place in the window that touches the touch screen at (TouchX, TouchY)
// when clicked: the port's own HUD pieces stand for the touch screen's.
struct TouchHotspot {
    float X = 0, Y = 0, W = 0, H = 0;
    int TouchX = 0, TouchY = 0;
};

struct ScreenLayout {
    uint32_t Width = 0, Height = 0;  // filled in by the backend
    ScreenRect Top, Bottom;
    // Drawn after Top and Bottom, in order (single-screen composition).
    std::vector<ScreenQuad> Extra;
    // Not drawn; checked before the quads (last first).
    std::vector<TouchHotspot> Hotspots;
    // Optional look for the top screen (0 off .. 1): more contrast and colour
    // and a soft vignette.  The game's own lighting is unchanged.
    float Enhance = 0;
    PictureSettings Picture;  // brightness, colour filter, FXAA (see PictureSettings)
    ScreenFilter Filter;      // scanlines, LCD grid, CRT, colours, glow (Vulkan only)
};

// A native window for a hardware backend.
struct WindowHandle {
    enum class Kind { X11, Wayland, Win32, Cocoa } kind = Kind::X11;
    void* display = nullptr;  // X11 Display* / wl_display*
    void* surface = nullptr;  // X11 Window / wl_surface* / HWND
    uint32_t width = 0, height = 0;
};

struct VulkanOptions {
    uint32_t ResolutionScale = 1;  // internal resolution, x native
    uint32_t PhysicalDevice = 0;
    bool Vsync = true;
    bool LinearFilter = true;
    bool Validation = false;
    int TextureFilter = 0;  // see Gpu::LiveOptions
    bool AsyncShaders = false;
    // Texture packs: load/textures/00040000000EC300/ and (dumping)
    // dump/textures/00040000000EC300/ under UserDir (ends with a separator).
    std::string UserDir;
    bool CustomTextures = false;
    bool DumpTextures = false;  // only at start
};

class Gpu : public Oot3dNativeGame::NativeA32CtrPicaBridge {
public:
    // The display refreshed: show the current framebuffers in the window
    // (hardware backends).  The host raises the vblank interrupts itself.
    virtual void VBlank() = 0;
    // Reads the screen currently shown (0 = top, 1 = bottom), as the
    // software renderer presents it.
    virtual bool ReadScreen(int screen, Screen* out) = 0;
    virtual uint64_t CommandListsProcessed() const = 0;
    // Savestates: the GPU's registers and pipeline state (memory, including
    // VRAM, is saved with the process).
    virtual std::vector<uint8_t> CaptureState() = 0;
    // Before a savestate's memory is taken: writes back everything the GPU
    // holds only on its side (the renderer's copies of framebuffers drawn this
    // frame and before), so the saved memory has the pictures in it.
    virtual void FlushForSave() {}
    // A texture the game uploads (found by its raw bytes, whatever their
    // address) is shown as this RGBA8 image instead, at any size: the text
    // font option.  Rows bottom first.  Hardware backends; before the first frame.
    virtual void AddReplacementTexture(const std::vector<uint8_t>& guestBytes, uint32_t guestWidth,
                                       uint32_t guestHeight, uint32_t width, uint32_t height,
                                       std::vector<uint8_t> rgba) {
        (void)guestBytes, (void)guestWidth, (void)guestHeight, (void)width, (void)height, (void)rgba;
    }
    virtual bool RestoreState(const std::vector<uint8_t>& state) = 0;
    // The port's own 2D art (HUD and menu pieces decoded from the game's
    // textures, and lettering): one RGBA8 image, straight alpha, top row
    // first, drawn by kUiAtlas quads.  Replaces the previous one.  Waits for
    // the GPU to finish what it has (a stall): call it at start, not while
    // playing.  Hardware backends.
    // False if it couldn't (no memory, or a backend without it).
    virtual bool SetUiAtlas(uint32_t width, uint32_t height, const std::vector<uint32_t>& rgba) {
        (void)width, (void)height, (void)rgba;
        return false;
    }
    // Development: skip drawing (command lists still run, transfers and fills
    // still happen) to get through long stretches quickly.  Software only.
    virtual void SetRendering(bool enabled) { (void)enabled; }
    // Window presentation (hardware backends; no-ops otherwise).
    virtual void SetLayout(const ScreenLayout& layout) { (void)layout; }
    // The window's picture as composed by the current layout (hardware
    // backends; for tests).
    virtual bool ReadWindow(Screen* out) { (void)out; return false; }
    virtual void Resize(uint32_t width, uint32_t height) { (void)width; (void)height; }
    // A small copy of the bottom screen (160x120) from a frame or two ago,
    // read back without stalling: the HUD checks which pieces of the touch
    // screen are showing.  Hardware backends; false when none is ready yet.
    virtual bool ReadBottomThumbnail(Screen* out) { (void)out; return false; }
    // Debugging: the PICA register file and lighting LUTs, raw, to a file.
    virtual bool DumpPicaState(const std::string& path) { (void)path; return false; }
    // Debugging (software backend): every triangle's vertices plus a hash of
    // the register file, to a file; empty path stops.
    virtual bool TraceTriangles(const std::string& path) { (void)path; return false; }
    // Wall time spent executing GSP commands (rasterizing, blits), for profiling.
    virtual uint64_t BusyNanoseconds() const = 0;

    // ---- The menu (hardware backends) ----
    // Settings that change while playing.  Resolution, texture filter and
    // texture packs take effect on the next frame (cached textures are
    // rebuilt); vsync recreates the swapchain.
    struct LiveOptions {
        uint32_t ResolutionScale = 3;
        bool LinearFilter = true;
        bool Vsync = true;
        int TextureFilter = 0;  // Azahar's: 0 none, 1 Anime4K, 2 bicubic, 3 ScaleForce, 4 xBRZ, 5 MMPX
        bool CustomTextures = false;
    };
    virtual void SetLiveOptions(const LiveOptions& options) { (void)options; }
    // The menu's filter preview for the frames that follow (W 0: none).
    virtual void SetFilterPreview(const FilterPreview& preview) { (void)preview; }
    // Draws Dear ImGui's current draw data (ImGui::GetDrawData()) over every
    // presented frame.  The frontend owns the ImGui context and calls
    // ImGui::Render() before each frame; the backend is done reading the draw
    // data when Present returns.
    virtual bool InitOverlay() { return false; }
    // Presents the last frame again, with the overlay (the game is paused).
    virtual void Redraw() {}
};

// Starts Azahar's log (userDir/log/albw_gpu_log.txt and the console) and
// sets userDir as Azahar's user folder (texture packs).  Call once, first.
void StartEmulatorLog(const std::string& userDir);

// Software rasterizer (Azahar's RasterizerSoftware): bit-exact with the
// reference harness, slow.  The Vulkan path comes later.
std::unique_ptr<Gpu> CreateSoftwareGpu(Oot3dNativeGame::NativeA32Memory& memory,
                                       const GpuConfig& config);

// The Vulkan devices (graphics cards) in the order Vulkan lists them, and
// which to use: the one named `preferred` if it's there, else the first
// dedicated card, else the first.  Empty when Vulkan isn't available.
struct VulkanDevice {
    std::string Name;
    bool Discrete = false;
};
std::vector<VulkanDevice> ListVulkanDevices();
uint32_t PickVulkanDevice(const std::vector<VulkanDevice>& devices, const std::string& preferred);

// Azahar's RasterizerVulkan, presented to `window`.  Throws on failure.
std::unique_ptr<Gpu> CreateVulkanGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config,
                                     const WindowHandle& window, const VulkanOptions& options);

}  // namespace albw_gpu
