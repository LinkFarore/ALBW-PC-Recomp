// Connects TriAevum's process dispatcher to ALBW's generated whole-program
// code and to the fallback interpreter.
#include "albw_interp.h"
#include "oot3d_native_compiled_functions.h"
#include "oot3d_native_a32_memory.h"
#include "oot3d_native_whole_aot_runtime.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Oot3dNativeGame {

// Defined by the generated code (tools/recomp).
bool ExecuteOot3dWholeAotFunction(
    uint32_t pc, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    oot3d::recomp::a32::ExecutionResult* result, Oot3dWholeAotStats* stats,
    Oot3dWholeAotExternalCall externalCall, uint32_t blockBudget,
    uint32_t* blocksConsumed, oot3d::recomp::a32::BlockEntryCallback blockEntry,
    void* blockEntryUser, const uint32_t* blockEntryPcs, size_t blockEntryPcCount,
    const Oot3dAotBlockEntryFilter* blockEntryFilter, bool skipFirstBlockEntry,
    uint32_t stopPc);

namespace {

Oot3dWholeAotStats gStats;

}  // namespace

// Called by generated code for BL/BLX into the interpreted region.  The
// interpreter runs until execution leaves the region; the caller continues
// natively if that is its own return address, otherwise the flow unwinds to
// the dispatcher.
Oot3dWholeAotFlow AlbwExternalCall(uint32_t entry, Oot3dWholeAotFrame& frame,
                                   NativeA32Memory& memory) {
    // ALBW_CRASH_TEST=game (or game:N, the Nth such call): crash here,
    // inside a game function's call, to check that albw.log names the game
    // functions on the stack.
    static const long crashAt = [] {
        const char* value = std::getenv("ALBW_CRASH_TEST");
        if (value == nullptr || std::strncmp(value, "game", 4) != 0 || (value[4] != 0 && value[4] != ':'))
            return 0L;
        return value[4] == ':' ? std::max(1L, std::strtol(value + 5, nullptr, 10)) : 1L;
    }();
    static long calls = 0;
    if (crashAt > 0 && ++calls == crashAt) {
        std::fprintf(stderr, "[crash test] crashing inside a call from the game's code (to %08x)\n", entry);
        *static_cast<volatile int*>(nullptr) = 1;
    }
    auto& state = frame.Guest;
    state.r[15] = entry & ~1U;
    if (entry & 1U) state.cpsr |= 1U << 5;
    else state.cpsr &= ~(1U << 5);
    const auto exit = albw::InterpretGuest(state, memory);
    using oot3d::recomp::a32::ExitKind;
    switch (exit.kind) {
    case ExitKind::Branch:
        return {Oot3dWholeAotFlowKind::Returned, state.r[15], 0};
    case ExitKind::Svc:
        return {Oot3dWholeAotFlowKind::Svc, exit.pc, exit.detail};
    case ExitKind::BlockLimit:
        return {Oot3dWholeAotFlowKind::BlockLimit, state.r[15], 0};
    case ExitKind::MemoryFault:
        return {Oot3dWholeAotFlowKind::MemoryFault, state.r[15], exit.detail};
    default:
        return {Oot3dWholeAotFlowKind::Unsupported, state.r[15], exit.detail};
    }
}

bool ExecuteOot3dCompiledFunction(
    uint32_t pc, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    oot3d::recomp::a32::ExecutionResult* result, uint32_t blockBudget,
    uint32_t* blocksConsumed, oot3d::recomp::a32::BlockEntryCallback blockEntry,
    void* blockEntryUser, const uint32_t* blockEntryPcs, size_t blockEntryPcCount,
    bool skipFirstBlockEntry, bool /*enableManualCompiledFunctions*/,
    bool /*enableWholeAot*/, uint32_t stopPc) {
    if (albw::InExternalRegion(pc) || albw::IsThumbState(state)) {
        // External regions hold only Thumb code: entering one (e.g. through
        // a BX to an odd address that generated code masked) is Thumb state.
        state.r[15] = pc & ~1U;
        state.cpsr |= 1U << 5;
        *result = albw::InterpretGuest(state, memory);
        if (blocksConsumed != nullptr) *blocksConsumed = 1U;
        return true;
    }
    const bool ok = ExecuteOot3dWholeAotFunction(
        pc, state, memory, result, &gStats, AlbwExternalCall, blockBudget, blocksConsumed,
        blockEntry, blockEntryUser, blockEntryPcs, blockEntryPcCount, nullptr,
        skipFirstBlockEntry, stopPc);
    if (!ok) {
        std::fprintf(stderr, "[dispatch] no compiled block at %08x (lr=%08x)\n", pc, state.r[14]);
    }
    return ok;
}

bool ExecuteOot3dCompiledFunction(uint32_t pc, oot3d::recomp::a32::GuestState& state,
                                  oot3d::recomp::a32::MemoryBus& memory,
                                  oot3d::recomp::a32::ExecutionResult* result, void*) {
    return ExecuteOot3dCompiledFunction(pc, state, static_cast<NativeA32Memory&>(memory),
                                        result);
}

Oot3dWholeAotStats AlbwWholeAotStats() noexcept { return gStats; }

}  // namespace Oot3dNativeGame
