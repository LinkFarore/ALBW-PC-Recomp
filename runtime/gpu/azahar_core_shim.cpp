// Definitions for the few emulator-core functions Azahar's video_core calls.
//
// video_core is linked from Azahar without citra_core.  PICA and the
// rasterizers only need physical-memory access, which we serve from the
// recompiled game's own memory: FCRAM (the application linear heap) and VRAM.
// The MemorySystem object itself is never constructed; the GPU bridge passes
// a dummy reference and every member here ignores `this`.
#include "core/memory.h"

#include "albw_physical_memory.h"

namespace Memory {

u8* MemorySystem::GetPhysicalPointer(PAddr address) {
    return albw_gpu::g_physical ? albw_gpu::g_physical->Pointer(address) : nullptr;
}

bool MemorySystem::IsValidPhysicalAddress(PAddr address) {
    return albw_gpu::g_physical && albw_gpu::g_physical->Pointer(address) != nullptr;
}

// The hardware rasterizers' cache reads and writes guest memory through
// MemoryRefs: a BackingMem over the window (FCRAM or VRAM) holding the address.
namespace {
class WindowMem final : public BackingMem {
public:
    WindowMem(u8* base, std::size_t size) : mBase(base), mSize(size) {}
    u8* GetPtr() override { return mBase; }
    const u8* GetPtr() const override { return mBase; }
    std::size_t GetSize() const override { return mSize; }

private:
    u8* mBase;
    std::size_t mSize;
};
}  // namespace

MemoryRef MemorySystem::GetPhysicalRef(PAddr address) {
    static std::shared_ptr<WindowMem> cache[4];
    u8* base = nullptr;
    std::size_t size = 0, offset = 0;
    if (!albw_gpu::g_physical || !albw_gpu::g_physical->Locate(address, &base, &size, &offset)) return {};
    for (auto& entry : cache) {
        if (entry && entry->GetPtr() == base && entry->GetSize() == size) return MemoryRef(entry, offset);
    }
    for (auto& entry : cache) {
        if (!entry) {
            entry = std::make_shared<WindowMem>(base, size);
            return MemoryRef(entry, offset);
        }
    }
    return MemoryRef(std::make_shared<WindowMem>(base, size), offset);
}

// Hardware rasterizers mark pages they hold copies of so Azahar's CPU can trap
// accesses.  The recompiled game accesses memory directly; coherence comes
// from the game's own cache maintenance instead (PicaGpu::CpuWroteRegion /
// CpuWillRead).  The marks are kept so CpuWroteRegion can skip the pages
// the GPU holds nothing from.
namespace {
constexpr PAddr kVramStart = 0x18000000, kVramEnd = 0x18600000;
constexpr PAddr kFcramStart = 0x20000000, kFcramEnd = 0x28000000;
std::vector<uint8_t> g_vramCached((kVramEnd - kVramStart) >> CITRA_PAGE_BITS);
std::vector<uint8_t> g_fcramCached((kFcramEnd - kFcramStart) >> CITRA_PAGE_BITS);
uint8_t* CachedFlag(PAddr page) {
    if (page >= kVramStart && page < kVramEnd) return &g_vramCached[(page - kVramStart) >> CITRA_PAGE_BITS];
    if (page >= kFcramStart && page < kFcramEnd) return &g_fcramCached[(page - kFcramStart) >> CITRA_PAGE_BITS];
    return nullptr;
}
}  // namespace

void MemorySystem::RasterizerMarkRegionCached(PAddr start, u32 size, bool cached) {
    if (size == 0) return;
    const PAddr end = start + size;
    for (PAddr page = start & ~(CITRA_PAGE_SIZE - 1); page < end; page += CITRA_PAGE_SIZE)
        if (uint8_t* flag = CachedFlag(page)) *flag = cached ? 1 : 0;
}

}  // namespace Memory

namespace albw_gpu {
// Whether the GPU holds a copy of anything in this physical page (unknown
// addresses count as yes).
bool PhysicalPageCached(uint32_t paddr) {
    const uint8_t* flag = Memory::CachedFlag(paddr & ~(Memory::CITRA_PAGE_SIZE - 1));
    return flag == nullptr || *flag != 0;
}
}  // namespace albw_gpu

// ---- Never-called emulator-core symbols ----------------------------------
// Azahar's own GPU wrapper, renderer front-ends and Boost-serialization
// constructors reference these.  The port never constructs those objects, so
// every definition aborts if reached.
#include "core/core.h"
#include "core/frontend/image_interface.h"
#include "core/core_timing.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/framebuffer_layout.h"
#include "core/hle/kernel/kernel.h"
#include "core/perf_stats.h"

#include <cstdio>
#include <cstdlib>

namespace {
[[noreturn]] void Unreachable(const char* what) {
    std::fprintf(stderr, "[gpu] unexpected call into emulator core: %s\n", what);
    std::abort();
}
}  // namespace

// Storage for Core::System::s_instance (never constructed or used).
alignas(64) unsigned char albw_fake_system_instance[1 << 16] __asm__("_ZN4Core6System10s_instanceE");

// Some video_core constructors take a Core::System& they only store.  The
// custom-texture manager also takes the system's image interface, Azahar's
// own (core/frontend/image_interface.cpp, built with the port: PNG and DDS
// texture packs, PNG dumps).

void Core::System::RegisterImageInterface(std::shared_ptr<Frontend::ImageInterface> image_interface) {
    registered_image_interface = std::move(image_interface);
}

Core::System& AlbwFakeSystem() {
    auto& system = *reinterpret_cast<Core::System*>(albw_fake_system_instance);
    if (!system.GetImageInterface()) system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
    return system;
}

namespace Core {
bool PerfStats::game_frames_updated = false;
VideoCore::CustomTexManager& System::CustomTexManager() { Unreachable("System::CustomTexManager"); }
VideoCore::GPU& System::GPU() { Unreachable("System::GPU"); }
// PicaCore::CommandList::serialize asks for the memory system on load; its
// physical-pointer lookups don't use the object (see above).
alignas(64) static unsigned char albw_fake_memory_system[64];
Memory::MemorySystem& System::Memory() { return *reinterpret_cast<Memory::MemorySystem*>(albw_fake_memory_system); }
Timing& System::CoreTiming() { Unreachable("System::CoreTiming"); }
Kernel::KernelSystem& System::Kernel() { Unreachable("System::Kernel"); }
void PerfStats::BeginSystemFrame() { Unreachable("PerfStats"); }
void PerfStats::EndSystemFrame() { Unreachable("PerfStats"); }
void PerfStats::EndGameFrame() { Unreachable("PerfStats"); }
void PerfStats::StartSwap() { Unreachable("PerfStats"); }
void PerfStats::EndSwap() { Unreachable("PerfStats"); }
void FrameLimiter::DoFrameLimiting(std::chrono::microseconds) { Unreachable("FrameLimiter"); }
std::chrono::microseconds Timing::GetGlobalTimeUs() const { Unreachable("Timing"); }
TimingEventType* Timing::RegisterEvent(const std::string&, TimedCallback) { Unreachable("Timing"); }
void Timing::ScheduleEvent(s64, const TimingEventType*, std::uintptr_t, std::size_t, bool) {
    Unreachable("Timing");
}
}  // namespace Core

namespace Kernel {
std::shared_ptr<Process> KernelSystem::GetCurrentProcess() const { Unreachable("Kernel"); }
}

namespace Memory {
void MemorySystem::CopyBlock(const Kernel::Process&, VAddr, VAddr, std::size_t) {
    Unreachable("CopyBlock");
}
PAddr& MemorySystem::Plugin3GXFramebufferAddress() { Unreachable("Plugin3GX"); }
void MemorySystem::RasterizerFlushVirtualRegion(VAddr, u32, FlushMode) {
    Unreachable("RasterizerFlushVirtualRegion");
}
}  // namespace Memory

namespace Frontend {
void EmuWindow::UpdateCurrentFramebufferLayout(u32, u32, bool) { Unreachable("EmuWindow"); }
}

namespace Layout {
u32 FramebufferLayout::GetScalingRatio() const { Unreachable("Layout"); }
}

// ---- Window plumbing for the Vulkan backend ---------------------------------
// EmuWindow's constructor lives in Azahar's core (touch-input factories the
// port doesn't use); the port's window only carries handles and a size.
namespace Frontend {
class EmuWindow::TouchState {};
EmuWindow::EmuWindow() = default;
EmuWindow::EmuWindow(bool is_secondary_) : is_secondary{is_secondary_} {}
EmuWindow::~EmuWindow() = default;
GraphicsContext::~GraphicsContext() = default;
}  // namespace Frontend

// ---- Azahar's log (texture packs, shaders, Vulkan) ----
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/settings.h"
#include "albw_gpu.h"

namespace albw_gpu {
void StartEmulatorLog(const std::string& userDir) {
    // Also where texture packs are found (load/, dump/); the log goes to log/.
    FileUtil::SetUserPath(userDir);
    // Warnings and errors; Render's "no replacement for this texture" warning
    // would repeat for every texture a pack doesn't replace.
    Settings::values.log_filter.SetValue("*:Warning Render:Error");
    Common::Log::Initialize("albw_gpu_log.txt");
    Common::Log::SetColorConsoleBackendEnabled(true);
    Common::Log::Start();
}
}  // namespace albw_gpu
