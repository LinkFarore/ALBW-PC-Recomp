// Shared 3DS GPU front half for every backend: Azahar's PICA core, the GPU and
// LCD registers, GSP commands (command lists, memory fills, display
// transfers, texture copies) and interrupts.  Command semantics mirror
// Azahar's VideoCore::GPU (src/video_core/gpu.cpp, GPL-2.0-or-later);
// interrupts are queued for the host instead of being scheduled on Azahar's
// timing system.  Backends supply the rasterizer and the presentation.
//
// Internal header: includes Azahar types.
#pragma once

#include "albw_gpu.h"
#include "albw_physical_memory.h"

#include "core/hle/service/gsp/gsp_interrupt.h"
#include "core/memory.h"
#include "video_core/pica/pica_core.h"
#include "video_core/pica/regs_external.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_software/sw_blitter.h"

#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace albw_gpu {

class PicaGpu : public Gpu {
public:
    PicaGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config);
    ~PicaGpu() override;

    // ---- NativeA32CtrPicaBridge ----
    bool WriteHardwareRegisters(uint32_t base, std::span<const uint32_t> values,
                                std::span<const uint32_t> masks, std::string* error) override;
    bool SubmitGspCommand(uint32_t control, const std::array<uint32_t, 7>& p,
                          std::span<const uint32_t>, Oot3dNativeGame::NativeA32CtrPicaSubmissionResult* result,
                          std::string*) override;
    bool SetFramebuffer(const Oot3dNativeGame::NativeA32CtrPicaFramebuffer& fb, std::string*) override;
    bool SetLcdForceBlack(bool forceBlack, std::string*) override;
    bool TakePendingInterrupts(std::vector<uint8_t>* interrupts, std::string*) override;
    void CpuWroteRegion(uint32_t address, uint32_t size) override;
    void CpuWillRead(uint32_t address, uint32_t size) override;

    // ---- Gpu ----
    void VBlank() override;
    uint64_t CommandListsProcessed() const override { return mCommandLists; }
    uint64_t BusyNanoseconds() const override { return mBusyNs; }
    std::vector<uint8_t> CaptureState() override;
    void FlushForSave() override;
    bool RestoreState(const std::vector<uint8_t>& state) override;
    bool DumpPicaState(const std::string& path) override;

protected:
    // Called by the backend once its rasterizer exists.
    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);
    // Called at each vblank after the interrupts are queued.
    virtual void Present() {}
    // After a savestate load: drop anything cached from guest memory.
    virtual void AfterRestore() {}

    Memory::MemorySystem& MemorySystem() { return mMemory; }
    Pica::PicaCore& Pica() { return mPica; }
    const PhysicalMemory& Physical() const { return mPhysical; }
    bool ForceBlack() const { return mForceBlack; }
    void AddBusy(uint64_t ns) { mBusyNs += ns; }

private:
    void Signal(Service::GSP::InterruptId id);
    uint32_t ReadReg(uint32_t vaddr);
    bool WriteReg(uint32_t vaddr, uint32_t data);
    void SubmitCmdList(u32 index);
    void MemoryFill(u32 index, u32 interruptIndex);
    void MemoryTransfer();

    Oot3dNativeGame::NativeA32Memory& mGuest;
    alignas(64) uint8_t mDummyMemory[64]{};
    Memory::MemorySystem& mMemory;
    PhysicalMemory mPhysical;
    Pica::PicaCore mPica;
    VideoCore::RasterizerInterface* mRasterizer = nullptr;
    std::unique_ptr<SwRenderer::SwBlitter> mBlitter;
    Service::GSP::InterruptHandler mInterruptHandler;
    std::mutex mInterruptLock;
    std::deque<uint8_t> mInterrupts;
    uint64_t mCommandLists = 0;
    uint64_t mBusyNs = 0;
    bool mForceBlack = false;
    // CpuWroteRegion: each 4 KB page's contents at its last flush, so a flush
    // of memory that didn't change doesn't throw the GPU's copies away (the
    // game flushes far more than it writes; re-decoding its textures every
    // frame made big rooms slow).
    std::unordered_map<uint32_t, uint64_t> mPageHashes;
    uint64_t mFlushChecked = 0, mFlushInvalidated = 0, mVBlanks = 0;
};

}  // namespace albw_gpu
