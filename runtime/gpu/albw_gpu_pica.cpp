// See albw_gpu_pica.h.
#include "albw_gpu_pica.h"

#include "common/archives.h"
#include "common/hash.h"

#include <boost/serialization/deque.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "common/settings.h"
#include <sstream>

namespace albw_gpu {

bool PhysicalPageCached(uint32_t paddr);  // azahar_core_shim.cpp

PhysicalMemory* g_physical = nullptr;

namespace {

using Service::GSP::InterruptId;

constexpr uint32_t kHwRegBase = 0x1EB00000U;  // GSP WriteHWRegs offsets are relative to this
constexpr uint32_t kGpuRegVaddr = 0x1EF00000U;
constexpr uint32_t kLcdRegVaddr = 0x1ED02000U;

// GSP command ids (low byte of the control word).
enum : uint32_t {
    kCmdRequestDma = 0,
    kCmdSubmitCmdList = 1,
    kCmdMemoryFill = 2,
    kCmdDisplayTransfer = 3,
    kCmdTextureCopy = 4,
    kCmdCacheFlush = 5,
};

class BusyTimer {
public:
    explicit BusyTimer(uint64_t& total) : mTotal(total), mStart(std::chrono::steady_clock::now()) {}
    ~BusyTimer() {
        mTotal += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - mStart)
                      .count();
    }

private:
    uint64_t& mTotal;
    std::chrono::steady_clock::time_point mStart;
};

}  // namespace

PicaGpu::PicaGpu(Oot3dNativeGame::NativeA32Memory& memory, const GpuConfig& config)
    : mGuest(memory),
      mMemory(*reinterpret_cast<Memory::MemorySystem*>(&mDummyMemory)),
      mPica(mMemory, nullptr) {
    mPhysical.SetResolver(
        [](void* user, uint32_t virt) -> uint8_t* {
            return static_cast<Oot3dNativeGame::NativeA32Memory*>(user)->DeviceRegionPointer(virt);
        },
        &memory);
    mPhysical.Add({Memory::FCRAM_PADDR, config.LinearHeapVirtual, config.LinearHeapSize});
    mPhysical.Add({Memory::VRAM_PADDR, config.VramVirtual, config.VramSize});
    g_physical = &mPhysical;
    mInterruptHandler = [this](InterruptId id, u64) { Signal(id); };
    if (std::getenv("ALBW_NO_SHADER_JIT")) Settings::values.use_shader_jit.SetValue(false);  // debugging
    mPica.SetInterruptHandler(mInterruptHandler);
}

PicaGpu::~PicaGpu() {
    if (g_physical == &mPhysical) g_physical = nullptr;
}

void PicaGpu::BindRasterizer(VideoCore::RasterizerInterface* rasterizer) {
    mRasterizer = rasterizer;
    mPica.BindRasterizer(rasterizer);
    mBlitter = std::make_unique<SwRenderer::SwBlitter>(mMemory, rasterizer);
}

// ---- Bridge ------------------------------------------------------------------

bool PicaGpu::WriteHardwareRegisters(uint32_t base, std::span<const uint32_t> values,
                                     std::span<const uint32_t> masks, std::string* error) {
    BusyTimer timer(mBusyNs);
    for (size_t i = 0; i < values.size(); ++i) {
        const uint32_t vaddr = kHwRegBase + base + static_cast<uint32_t>(i * 4);
        uint32_t value = values[i];
        if (!masks.empty()) value = (ReadReg(vaddr) & ~masks[i]) | (value & masks[i]);
        if (!WriteReg(vaddr, value)) {
            if (error) *error = "unsupported GPU register write";
            std::fprintf(stderr, "[gpu] write to unknown register %08x = %08x\n", vaddr, value);
        }
    }
    return true;
}

bool PicaGpu::SubmitGspCommand(uint32_t control, const std::array<uint32_t, 7>& p,
                               std::span<const uint32_t>,
                               Oot3dNativeGame::NativeA32CtrPicaSubmissionResult* result, std::string*) {
    BusyTimer timer(mBusyNs);
    auto& regs = mPica.regs;
    switch (control & 0xFFU) {
    case kCmdRequestDma:
        break;  // the host service performs DMA (with cache hooks) and raises its interrupt
    case kCmdSubmitCmdList: {
        auto& cmdbuffer = regs.internal.pipeline.command_buffer;
        cmdbuffer.addr[0].Assign(mPhysical.ToPhysical(p[0]) >> 3);
        cmdbuffer.size[0].Assign(p[1] >> 3);
        cmdbuffer.trigger[0] = 1;
        SubmitCmdList(0);
        ++mCommandLists;
        break;
    }
    case kCmdMemoryFill: {
        auto& memfill = regs.memory_fill_config;
        const bool bothBuffers = p[0] != 0 && p[3] != 0;
        if (p[0] != 0) {
            memfill[0].address_start = mPhysical.ToPhysical(p[0]) >> 3;
            memfill[0].address_end = mPhysical.ToPhysical(p[2]) >> 3;
            memfill[0].value_32bit = p[1];
            memfill[0].control = p[6] & 0xFFFF;
            MemoryFill(0, bothBuffers ? ~0U : 0U);
        }
        if (p[3] != 0) {
            memfill[1].address_start = mPhysical.ToPhysical(p[3]) >> 3;
            memfill[1].address_end = mPhysical.ToPhysical(p[5]) >> 3;
            memfill[1].value_32bit = p[4];
            memfill[1].control = p[6] >> 16;
            MemoryFill(1, bothBuffers ? 0U : 1U);
        }
        if (result) result->MemoryFillDeferredToGpu = true;
        break;
    }
    case kCmdDisplayTransfer: {
        auto& dt = regs.display_transfer_config;
        dt.input_address = mPhysical.ToPhysical(p[0]) >> 3;
        dt.output_address = mPhysical.ToPhysical(p[1]) >> 3;
        dt.input_size = p[2];
        dt.output_size = p[3];
        dt.flags = p[4];
        dt.trigger.Assign(1);
        MemoryTransfer();
        if (result) {
            result->DisplayTransferDeferredToGpu = true;
            result->DisplayTransferCpuCopySuppressed = true;
        }
        break;
    }
    case kCmdTextureCopy: {
        auto& tc = regs.display_transfer_config;
        tc.input_address = mPhysical.ToPhysical(p[0]) >> 3;
        tc.output_address = mPhysical.ToPhysical(p[1]) >> 3;
        tc.texture_copy.size = p[2];
        tc.texture_copy.input_size = p[3];
        tc.texture_copy.output_size = p[4];
        tc.flags = p[5];
        tc.trigger.Assign(1);
        MemoryTransfer();
        if (result) {
            result->DisplayTransferDeferredToGpu = true;
            result->DisplayTransferCpuCopySuppressed = true;
        }
        break;
    }
    case kCmdCacheFlush:
        // FlushCacheRegions: up to three (address, size) pairs the CPU wrote.
        for (int i = 0; i < 3; ++i)
            if (p[2 * i] != 0 && p[2 * i + 1] != 0) CpuWroteRegion(p[2 * i], p[2 * i + 1]);
        break;
    default:
        std::fprintf(stderr, "[gpu] unknown GSP command %08x\n", control);
        break;
    }
    return true;
}

bool PicaGpu::SetFramebuffer(const Oot3dNativeGame::NativeA32CtrPicaFramebuffer& fb, std::string*) {
    if (fb.Screen > 1) return false;
    auto& framebuffer = mPica.regs.framebuffer_config[fb.Screen];
    const uint32_t left = mPhysical.ToPhysical(fb.AddressLeft);
    const uint32_t right = mPhysical.ToPhysical(fb.AddressRight);
    if (fb.ActiveBuffer == 0) {
        framebuffer.address_left1 = left;
        framebuffer.address_right1 = right;
    } else {
        framebuffer.address_left2 = left;
        framebuffer.address_right2 = right;
    }
    framebuffer.stride = fb.Stride;
    framebuffer.format = fb.Format;
    framebuffer.active_fb = fb.ShownBuffer;
    return true;
}

bool PicaGpu::SetLcdForceBlack(bool forceBlack, std::string*) {
    mForceBlack = forceBlack;
    return true;
}

bool PicaGpu::TakePendingInterrupts(std::vector<uint8_t>* interrupts, std::string*) {
    std::lock_guard lock(mInterruptLock);
    interrupts->assign(mInterrupts.begin(), mInterrupts.end());
    mInterrupts.clear();
    return true;
}

void PicaGpu::CpuWroteRegion(uint32_t address, uint32_t size) {
    if (mRasterizer == nullptr || size == 0) return;
    BusyTimer timer(mBusyNs);
    static int debugLines = std::getenv("ALBW_FLUSH_STATS") ? 40 : 0;
    if (debugLines > 0 && size >= 0x100000) {
        --debugLines;
        std::fprintf(stderr, "[gpu] flush %08x +%x\n", address, size);
    }
    // Only the pages whose contents changed since they were last flushed are
    // invalidated, in runs of consecutive pages.
    constexpr uint32_t kPage = 0x1000;
    const uint64_t end64 = std::min<uint64_t>(uint64_t(address) + size + kPage - 1, 0x100000000ULL) & ~uint64_t(kPage - 1);
    uint32_t runStart = 0, runPages = 0;
    auto flushRun = [&] {
        if (runPages == 0) return;
        const uint32_t physical = mPhysical.ToPhysical(runStart);
        if (physical != 0) mRasterizer->InvalidateRegion(physical, runPages * kPage);
        mFlushInvalidated += uint64_t(runPages) * kPage;
        runPages = 0;
    };
    for (uint64_t page = address & ~(kPage - 1); page < end64; page += kPage) {
        const uint32_t vaddr = uint32_t(page);
        bool changed = true;
        const uint32_t paddr = mPhysical.ToPhysical(vaddr);
        if (paddr != 0 && !PhysicalPageCached(paddr)) {
            // The GPU holds nothing from this page: nothing to invalidate, and
            // the stored hash is forgotten (a copy made later is made from
            // what the page holds then).
            mPageHashes.erase(vaddr);
            flushRun();
            continue;
        }
        if (const uint8_t* data = mGuest.GetReadPointer(vaddr, kPage)) {
            const uint64_t hash = Common::ComputeHash64(data, kPage);
            auto [it, inserted] = mPageHashes.try_emplace(vaddr, hash);
            changed = inserted || it->second != hash;
            it->second = hash;
        }
        mFlushChecked += kPage;
        if (!changed) {
            flushRun();
            continue;
        }
        if (runPages == 0) runStart = vaddr;
        ++runPages;
    }
    flushRun();
}

void PicaGpu::CpuWillRead(uint32_t address, uint32_t size) {
    if (mRasterizer == nullptr) return;
    const uint32_t physical = mPhysical.ToPhysical(address);
    if (physical == 0) return;
    BusyTimer timer(mBusyNs);
    mRasterizer->FlushRegion(physical, size);
}

void PicaGpu::VBlank() {
    static const uint64_t interval = std::getenv("ALBW_FLUSH_STATS") ? 60 : 1200;
    if (++mVBlanks % interval == 0 && mFlushChecked > 0) {
        std::fprintf(stderr, "[gpu] last %llu frames: %.1f MB flushed by the game, %.1f MB of it changed\n",
                     (unsigned long long)interval, mFlushChecked / 1048576.0, mFlushInvalidated / 1048576.0);
        mFlushChecked = mFlushInvalidated = 0;
    }
    BusyTimer timer(mBusyNs);
    Present();
}

// ---- Savestates ------------------------------------------------------------

void PicaGpu::FlushForSave() {
    // Without this a loaded state's first frame showed black where the 3D
    // view goes (the game shows the picture it drew the frame before, which
    // only the renderer had), with the HUD drawn over it.
    if (mRasterizer) mRasterizer->FlushAll();
}

std::vector<uint8_t> PicaGpu::CaptureState() {
    std::ostringstream stream(std::ios::binary);
    {
        oarchive ar(stream);
        uint32_t version = 1;
        ar << version;
        ar << mPica;
        std::lock_guard lock(mInterruptLock);
        ar << mInterrupts;
        ar << mForceBlack;
        ar << mCommandLists;
    }
    const std::string bytes = stream.str();
    return {bytes.begin(), bytes.end()};
}

bool PicaGpu::RestoreState(const std::vector<uint8_t>& state) {
    mPageHashes.clear();
    try {
        std::istringstream stream(std::string(state.begin(), state.end()), std::ios::binary);
        iarchive ar(stream);
        uint32_t version = 0;
        ar >> version;
        if (version != 1) return false;
        ar >> mPica;
        {
            std::lock_guard lock(mInterruptLock);
            ar >> mInterrupts;
        }
        ar >> mForceBlack;
        ar >> mCommandLists;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[gpu] savestate: %s\n", e.what());
        return false;
    }
    // As VideoCore::GPU does when the renderer changes: cached shader and LUT
    // state is rebuilt from the registers.
    mPica.vs_setup.uniforms_dirty = true;
    mPica.vs_setup.cached_shader = nullptr;
    mPica.gs_setup.uniforms_dirty = true;
    mPica.gs_setup.cached_shader = nullptr;
    mPica.lighting.lut_dirty = mPica.lighting.LutAllDirty;
    mPica.fog.lut_dirty = true;
    mPica.proctex.table_dirty = mPica.proctex.TableAllDirty;
    if (mRasterizer) mRasterizer->ClearAll(false);
    AfterRestore();
    return true;
}

// ---- Internals -------------------------------------------------------------

void PicaGpu::Signal(InterruptId id) {
    std::lock_guard lock(mInterruptLock);
    mInterrupts.push_back(static_cast<uint8_t>(id));
}

uint32_t PicaGpu::ReadReg(uint32_t vaddr) {
    if ((vaddr & 0xFFFFF000U) == kLcdRegVaddr) {
        const uint32_t index = (vaddr - kLcdRegVaddr) / 4;
        return index < Pica::RegsLcd::NumIds() ? mPica.regs_lcd[index] : 0;
    }
    if (vaddr >= kGpuRegVaddr && vaddr < kGpuRegVaddr + 0x2000) {
        const uint32_t index = (vaddr - kGpuRegVaddr) / 4;
        return index < Pica::PicaCore::Regs::NUM_REGS ? mPica.regs.reg_array[index] : 0;
    }
    return 0;
}

bool PicaGpu::WriteReg(uint32_t vaddr, uint32_t data) {
    if ((vaddr & 0xFFFFF000U) == kLcdRegVaddr) {
        const uint32_t index = (vaddr - kLcdRegVaddr) / 4;
        if (index >= Pica::RegsLcd::NumIds()) return false;
        mPica.regs_lcd[index] = data;
        return true;
    }
    if (vaddr >= kGpuRegVaddr && vaddr < kGpuRegVaddr + 0x2000) {
        const uint32_t index = (vaddr - kGpuRegVaddr) / 4;
        if (index >= Pica::PicaCore::Regs::NUM_REGS) return false;
        mPica.regs.reg_array[index] = data;
        switch (index) {
        case GPU_REG_INDEX(memory_fill_config[0].trigger): MemoryFill(0, 0); break;
        case GPU_REG_INDEX(memory_fill_config[1].trigger): MemoryFill(1, 1); break;
        case GPU_REG_INDEX(display_transfer_config.trigger): MemoryTransfer(); break;
        case GPU_REG_INDEX(internal.pipeline.command_buffer.trigger[0]): SubmitCmdList(0); break;
        case GPU_REG_INDEX(internal.pipeline.command_buffer.trigger[1]): SubmitCmdList(1); break;
        default: break;
        }
        return true;
    }
    return false;
}

void PicaGpu::SubmitCmdList(u32 index) {
    auto& config = mPica.regs.internal.pipeline.command_buffer;
    if (!config.trigger[index]) return;
    mPica.ProcessCmdList(config.GetPhysicalAddress(index), config.GetSize(index), false);
    config.trigger[index] = 0;
}

void PicaGpu::MemoryFill(u32 index, u32 interruptIndex) {
    auto& config = mPica.regs.memory_fill_config[index];
    if (!config.trigger) return;
    if (!mRasterizer->AccelerateFill(config)) mBlitter->MemoryFill(config);
    if (config.GetStartAddress() != 0) {
        if (interruptIndex == 0) Signal(InterruptId::PSC0);
        else if (interruptIndex == 1) Signal(InterruptId::PSC1);
    }
    config.trigger.Assign(0);
    config.finished.Assign(1);
}

void PicaGpu::MemoryTransfer() {
    auto& config = mPica.regs.display_transfer_config;
    if (!config.trigger.Value()) return;
    if (config.is_texture_copy) {
        if (!mRasterizer->AccelerateTextureCopy(config)) mBlitter->TextureCopy(config);
    } else {
        if (!mRasterizer->AccelerateDisplayTransfer(config)) mBlitter->DisplayTransfer(config);
    }
    config.trigger.Assign(0);
    Signal(InterruptId::PPF);
}

bool PicaGpu::DumpPicaState(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t sizes[4] = {uint32_t(sizeof(mPica.regs)), uint32_t(sizeof(mPica.lighting.luts)),
                               uint32_t(sizeof(mPica.regs.internal)), uint32_t(sizeof(mPica.vs_setup.uniforms))};
    std::fwrite(sizes, sizeof sizes, 1, f);
    std::fwrite(&mPica.regs, sizeof(mPica.regs), 1, f);
    std::fwrite(&mPica.lighting.luts, sizeof(mPica.lighting.luts), 1, f);
    std::fwrite(&mPica.vs_setup.uniforms, sizeof(mPica.vs_setup.uniforms), 1, f);
    std::fclose(f);
    return true;
}

}  // namespace albw_gpu
