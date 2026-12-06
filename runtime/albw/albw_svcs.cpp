// System calls A Link Between Worlds uses that TriAevum's host does not
// implement, plus the shared wait path with timeout support.
//
// Kernel semantics follow the 3DS documentation (3dbrew) and Azahar's
// behaviour: results, register layouts and timeout codes.
#include "oot3d_native_a32_ctr_host_internal.h"

#include <algorithm>
#include <cstdio>

namespace Oot3dNativeGame {
namespace {
constexpr uint32_t kResultTimeout = 0x09401BFEU;
constexpr uint32_t kResultInvalidHandle = 0xD8E007F7U;
constexpr uint32_t kAlbwProcessId = 0x28U;
constexpr size_t kResourceMutex = 4;
constexpr size_t kResourceSharedMemory = 7;
}  // namespace

NativeA32HostResult NativeA32CtrHostServices::WaitOnObjects(
    std::vector<const HandleRecord*> handles, bool waitAll, int64_t timeoutNs,
    oot3d::recomp::a32::GuestState& state, NativeA32HostContext& context,
    NativeA32CtrSvcEvent event) {
    const auto isReady = [&](const HandleRecord* record) {
        return IsKernelObjectReady(*record->Object, context.ThreadId, context.Process);
    };
    if (waitAll && !handles.empty() && std::all_of(handles.begin(), handles.end(), isReady)) {
        for (const auto* record : handles) AcquireKernelObject(*record->Object, context.ThreadId);
        state.r[0] = kResultSuccess;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return {NativeA32HostAction::Resume};
    }
    if (!waitAll) {
        const auto ready = std::find_if(handles.begin(), handles.end(), isReady);
        if (ready != handles.end()) {
            AcquireKernelObject(*(*ready)->Object, context.ThreadId);
            state.r[0] = kResultSuccess;
            state.r[1] = static_cast<uint32_t>(std::distance(handles.begin(), ready));
            event.Handled = true;
            mSvcEvents.push_back(std::move(event));
            return {NativeA32HostAction::Resume};
        }
    }
    if (timeoutNs == 0) {
        state.r[0] = kResultTimeout;
        state.r[1] = 0xFFFFFFFFU;
        event.Name += ":poll";
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return {NativeA32HostAction::Resume};
    }
    SynchronizationWaiter waiter;
    waiter.Process = &context.Process;
    waiter.ThreadId = context.ThreadId;
    waiter.WaitAll = waitAll;
    for (const auto* handle : handles) waiter.Objects.push_back(handle->Object);
    if (timeoutNs > 0) {
        waiter.DeadlineTick = mSystemTicks + NanosecondsToCtrTicks(static_cast<uint64_t>(timeoutNs));
        event.Name += ":timeout=" + std::to_string(timeoutNs);
    }
    mSynchronizationWaiters.push_back(std::move(waiter));
    event.Handled = true;
    mSvcEvents.push_back(std::move(event));
    return {NativeA32HostAction::Wait};
}

std::optional<NativeA32HostResult> NativeA32CtrHostServices::HandleAlbwSvc(
    uint32_t immediate, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    NativeA32HostContext& context, NativeA32CtrSvcEvent& event) {
    const auto threadIdForHandle = [&](uint32_t handle) -> std::optional<uint32_t> {
        if (handle == kCurrentThreadHandle) return context.ThreadId;
        const auto* record = LookupHandle(handle);
        if (record != nullptr && record->Object->Type == "thread") return record->Object->ThreadId;
        return std::nullopt;
    };
    switch (immediate) {
    case 0x03:  // ExitProcess
        event.Name = "ExitProcess";
        event.Handled = true;
        std::fprintf(stderr, "[svc] ExitProcess\n");
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Terminate};
    case 0x0B: {  // GetThreadPriority(out r1, handle r1)
        event.Name = "GetThreadPriority";
        const auto id = threadIdForHandle(state.r[1]);
        const auto priority = id ? context.Process.ThreadPriority(*id) : std::nullopt;
        if (!priority) {
            state.r[0] = kResultInvalidHandle;
        } else {
            state.r[0] = kResultSuccess;
            state.r[1] = *priority;
        }
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x13: {  // CreateMutex(out handle r1, initialLocked r1)
        event.Name = "CreateMutex";
        auto object = std::make_shared<KernelObject>();
        object->Type = "mutex:guest";
        if (state.r[1] != 0U) {
            object->OwnerThreadId = context.ThreadId;
            object->RecursionCount = 1;
            object->AvailableCount = 0;
        } else {
            object->AvailableCount = 1;
        }
        state.r[0] = kResultSuccess;
        state.r[1] = CreateHandle(object);
        ++mConfig.ResourceCurrentValues[kResourceMutex];
        event.Handled = true;
        event.Detail = state.r[1];
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x1E: {  // CreateMemoryBlock(out r1; r0 other perm, r1 addr, r2 size, r3 my perm)
        event.Name = "CreateMemoryBlock";
        const uint32_t address = state.r[1];
        const uint32_t size = state.r[2];
        auto object = std::make_shared<KernelObject>();
        object->Type = "shared_memory:guest_block";
        object->FileSize = size;
        if (address != 0U) object->MappedAddress = address;  // backed by existing guest memory
        state.r[0] = kResultSuccess;
        state.r[1] = CreateHandle(object);
        ++mConfig.ResourceCurrentValues[kResourceSharedMemory];
        event.Name += ":address=0x";
        AppendHex8(event.Name, address);
        event.Name += ":size=0x";
        AppendHex8(event.Name, size);
        event.Handled = true;
        std::fprintf(stderr, "[svc] CreateMemoryBlock addr=%08x size=%08x perm=%x/%x\n", address,
                     size, state.r[3], state.r[0]);
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x1F: {  // MapMemoryBlock(r0 handle, r1 addr, r2 perm, r3 other perm)
        // The capture block of a library applet (albw_applets.cpp), mapped
        // where the kernel likes (address 0).  It is reused for every applet
        // and stays mapped.
        const auto* record = LookupHandle(state.r[0]);
        if (record == nullptr || record->Object->Type != "shared_memory:applet_capture") return std::nullopt;
        auto& block = *record->Object;
        event.Name = "MapMemoryBlock:applet_capture";
        if (!block.MappedAddress) {
            constexpr uint32_t kAppletCaptureAddress = 0x10800000U;  // in the shared-memory area
            std::string error;
            const uint32_t address = state.r[1] ? state.r[1] : kAppletCaptureAddress;
            if (!memory.MapRegion({block.Type, address, static_cast<size_t>(block.FileSize), true, true, {}},
                                  &error)) {
                std::fprintf(stderr, "[svc] MapMemoryBlock applet capture: %s\n", error.c_str());
                mSvcEvents.push_back(std::move(event));
                return NativeA32HostResult{NativeA32HostAction::Wait};
            }
            block.MappedAddress = address;
        }
        state.r[0] = kResultSuccess;
        event.Detail = *block.MappedAddress;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x20: {  // UnmapMemoryBlock(r0 handle, r1 addr)
        event.Name = "UnmapMemoryBlock";
        const auto* record = LookupHandle(state.r[0]);
        if (record == nullptr || !record->Object->Type.starts_with("shared_memory:")) {
            state.r[0] = kResultInvalidHandle;
        } else {
            // Mappings stay in place; the guest never touches the range again.
            state.r[0] = kResultSuccess;
        }
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x24: {  // WaitSynchronization1(r0 handle, r2:r3 timeout ns)
        event.Name = "WaitSynchronization1";
        const auto* record = LookupHandle(state.r[0]);
        event.Detail = state.r[0];
        if (record == nullptr) {
            state.r[0] = kResultInvalidHandle;
            event.Handled = false;
            mSvcEvents.push_back(std::move(event));
            return NativeA32HostResult{NativeA32HostAction::Resume};
        }
        event.Name += ":" + record->Object->Type;
        const int64_t timeoutNs = static_cast<int64_t>(
            static_cast<uint64_t>(state.r[2]) | (static_cast<uint64_t>(state.r[3]) << 32U));
        return WaitOnObjects({record}, false, timeoutNs, state, context, std::move(event));
    }
    case 0x35:  // GetProcessId(out r1, handle r1)
        event.Name = "GetProcessId";
        state.r[0] = kResultSuccess;
        state.r[1] = kAlbwProcessId;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    case 0x37: {  // GetThreadId(out r1, handle r1)
        event.Name = "GetThreadId";
        const auto id = threadIdForHandle(state.r[1]);
        state.r[0] = id ? kResultSuccess : kResultInvalidHandle;
        if (id) state.r[1] = *id;
        event.Handled = true;
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Resume};
    }
    case 0x3C:  // Break
        event.Name = "Break";
        std::fprintf(stderr, "[svc] Break reason=%u r1=%08x r2=%08x pc=%08x\n", state.r[0],
                     state.r[1], state.r[2], state.r[15]);
        mSvcEvents.push_back(std::move(event));
        return NativeA32HostResult{NativeA32HostAction::Fault, std::nullopt, 0x3C, "svcBreak"};
    default:
        (void)memory;
        return std::nullopt;
    }
}

}  // namespace Oot3dNativeGame
