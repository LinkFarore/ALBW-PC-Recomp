// Fallback interpreter for guest code the recompiler does not translate.
//
// ALBW's first 0xAC4 bytes hold the armcc C runtime (printf internals, errno,
// wide-character helpers) with ARM and Thumb interleaved; the process entry
// point is there too.  That region (config/albw-usa.json "external_regions")
// runs on Unicorn.  The interpreter executes while the guest is inside an
// external region or in Thumb state, and stops as soon as execution reaches
// ARM code outside it; the native dispatcher continues from there.  Calls in
// either direction and SVCs therefore need no nesting: every hand-over is a
// plain "continue at PC" exit.
#pragma once

#include "oot3d_native_a32_memory.h"
#include "recomp/a32_runtime.h"

#include <cstdint>

namespace albw {

struct ExternalRegion {
    uint32_t Start;
    uint32_t End;
};

// The regions the recompiler left to the interpreter (from the game config).
#include "albw_regions.inc"

inline bool InExternalRegion(uint32_t pc) noexcept {
    for (const auto& r : kExternalRegions) {
        if (pc >= r.Start && pc < r.End) return true;
    }
    return false;
}

inline bool IsThumbState(const oot3d::recomp::a32::GuestState& s) noexcept {
    return (s.cpsr & (1U << 5)) != 0U;
}

// Runs guest code from state.r[15] (Thumb when state.cpsr.T is set) until it
// leaves the interpreted domain, hits an SVC or uses up the instruction budget.
//   Branch:     state.r[15] = first native (ARM, non-external) PC reached
//   Svc:        pc = resume PC - 4 (the process resumes at pc + 4), detail = imm
//   BlockLimit: budget exhausted, state.r[15] = next PC
//   MemoryFault / Unsupported on errors.
oot3d::recomp::a32::ExecutionResult InterpretGuest(
    oot3d::recomp::a32::GuestState& state,
    Oot3dNativeGame::NativeA32Memory& memory,
    uint64_t instructionBudget = 50'000'000ULL);

struct InterpStats {
    uint64_t Entries = 0;
    uint64_t Instructions = 0;
    uint64_t Svcs = 0;
    uint64_t MmioChunks = 0;
};
InterpStats GetInterpStats() noexcept;

}  // namespace albw
