// Physical address windows the 3DS GPU sees, mapped onto guest memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace albw_gpu {

struct PhysicalWindow {
    uint32_t Physical = 0;
    uint32_t Virtual = 0;
    size_t Size = 0;
};

// Resolves a guest virtual address to host bytes (mapped lazily by the guest).
using HostResolver = uint8_t* (*)(void* user, uint32_t virt);

class PhysicalMemory {
public:
    void SetResolver(HostResolver resolver, void* user) {
        mResolver = resolver;
        mUser = user;
    }
    void Add(const PhysicalWindow& w) { mWindows.push_back(w); }

    uint8_t* Pointer(uint32_t physical) const {
        for (const auto& w : mWindows) {
            if (physical >= w.Physical && physical - w.Physical < w.Size)
                return mResolver ? mResolver(mUser, w.Virtual + (physical - w.Physical)) : nullptr;
        }
        return nullptr;
    }

    // The window holding `physical`: its host base, size and the offset of
    // `physical` inside it.  Windows are contiguous in host memory.
    bool Locate(uint32_t physical, uint8_t** base, size_t* size, size_t* offset) const {
        for (const auto& w : mWindows) {
            if (physical >= w.Physical && physical - w.Physical < w.Size) {
                *base = mResolver ? mResolver(mUser, w.Virtual) : nullptr;
                *size = w.Size;
                *offset = physical - w.Physical;
                return *base != nullptr;
            }
        }
        return false;
    }

    // Guest virtual address to physical (0 if not GPU-visible).
    uint32_t ToPhysical(uint32_t virt) const {
        for (const auto& w : mWindows) {
            if (virt >= w.Virtual && virt - w.Virtual < w.Size) return w.Physical + (virt - w.Virtual);
        }
        return 0;
    }

private:
    std::vector<PhysicalWindow> mWindows;
    HostResolver mResolver = nullptr;
    void* mUser = nullptr;
};

extern PhysicalMemory* g_physical;

}  // namespace albw_gpu
