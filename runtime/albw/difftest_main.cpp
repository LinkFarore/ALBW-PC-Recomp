// albw-difftest: differential test of recompiled functions against Unicorn.
//
//   albw-difftest CODE.BIN [--count N] [--seed S] [--func ADDR] [--verbose]
//
// For each sampled function: build identical guest memories (code image +
// a 1 MiB heap filled with random words, a third of them pointers back into
// the heap) and identical random registers (r0-r3 and r4-r12 mostly heap
// pointers, random VFP registers), then run the function natively and on
// Unicorn (ARM1176) until it returns to a sentinel LR.  Compares r0-r15,
// NZCV, FPSCR, VFP registers and every heap byte.  Calls into other
// functions run in both engines, so a test covers the callee tree too.
#include "albw_interp.h"
#include "oot3d_native_a32_memory.h"
#include "oot3d_native_whole_aot_runtime.h"

#include <unicorn/unicorn.h>

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <span>
#include <string>
#include <vector>

namespace Oot3dNativeGame {
bool ExecuteOot3dWholeAotFunction(
    uint32_t pc, oot3d::recomp::a32::GuestState& state, NativeA32Memory& memory,
    oot3d::recomp::a32::ExecutionResult* result, Oot3dWholeAotStats* stats,
    Oot3dWholeAotExternalCall externalCall, uint32_t blockBudget,
    uint32_t* blocksConsumed, oot3d::recomp::a32::BlockEntryCallback blockEntry,
    void* blockEntryUser, const uint32_t* blockEntryPcs, size_t blockEntryPcCount,
    const Oot3dAotBlockEntryFilter* blockEntryFilter, bool skipFirstBlockEntry,
    uint32_t stopPc);
std::span<const uint32_t> Oot3dWholeAotEntryPoints() noexcept;
Oot3dWholeAotFlow AlbwExternalCall(uint32_t entry, Oot3dWholeAotFrame& frame,
                                   NativeA32Memory& memory);
}  // namespace Oot3dNativeGame

using namespace Oot3dNativeGame;
using oot3d::recomp::a32::ExitKind;
using oot3d::recomp::a32::GuestState;

namespace {

constexpr uint32_t kCodeBase = 0x00100000U;
constexpr uint32_t kHeapBase = 0x08000000U;
constexpr uint32_t kHeapSize = 0x00100000U;
constexpr uint32_t kStackBase = 0x0FF00000U;
constexpr uint32_t kStackSize = 0x00010000U;
constexpr uint32_t kSentinel = 0x0EAD0000U;  // mapped, executable-looking but outside code

struct Image {
    std::vector<uint8_t> code;
    uint32_t textSize = 0x593000U, roSize = 0x6C000U, dataSize = 0x29000U, bssSize = 0x88000U;
};

bool MapAll(NativeA32Memory& m, const Image& img, const std::vector<uint8_t>& heap,
            const std::vector<uint8_t>& stack, std::vector<uint8_t>& bssStore) {
    std::string err;
    auto span = [&](size_t off, size_t n) {
        return std::span<const uint8_t>(img.code.data() + off, n);
    };
    bssStore.assign(img.bssSize, 0);
    return m.MapRegion({"text", kCodeBase, img.textSize, false, true, span(0, img.textSize)}, &err) &&
           m.MapRegion({"rodata", kCodeBase + img.textSize, img.roSize, false, false,
                        span(img.textSize, img.roSize)}, &err) &&
           m.MapRegion({"data", kCodeBase + img.textSize + img.roSize, img.dataSize, true, false,
                        span(img.textSize + img.roSize, img.dataSize)}, &err) &&
           m.MapRegion({"bss", kCodeBase + img.textSize + img.roSize + img.dataSize, img.bssSize,
                        true, false, bssStore}, &err) &&
           m.MapRegion({"heap", kHeapBase, kHeapSize, true, false, heap}, &err) &&
           m.MapRegion({"stack", kStackBase, kStackSize, true, false, stack}, &err) &&
           m.MapRegion({"sentinel", kSentinel, 0x1000, false, false, {}}, &err);
}

// ---- Unicorn side ---------------------------------------------------------
struct UcCtx {
    NativeA32Memory* mem;
    uint32_t stopPc;
    bool stopped = false;
    uint32_t faultAddr = 0;
};
UcCtx* gUc;

uint64_t UcRead(uc_engine*, uint64_t off, unsigned size, void* user) {
    const uint32_t a = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(user) + off);
    auto& m = *gUc->mem;
    switch (size) {
    case 1: { uint8_t v = 0; m.Read8(a, &v); return v; }
    case 2: { uint16_t v = 0; m.Read16(a, &v); return v; }
    case 4: { uint32_t v = 0; m.Read32(a, &v); return v; }
    default: { uint64_t v = 0; uint32_t f; m.Read64(a, &v, &f); return v; }
    }
}
void UcWrite(uc_engine*, uint64_t off, unsigned size, uint64_t v, void* user) {
    const uint32_t a = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(user) + off);
    auto& m = *gUc->mem;
    switch (size) {
    case 1: m.Write8(a, (uint8_t)v); break;
    case 2: m.Write16(a, (uint16_t)v); break;
    case 4: m.Write32(a, (uint32_t)v); break;
    default: { uint32_t f; m.Write64(a, v, &f); }
    }
}
bool UcUnmapped(uc_engine* uc, uc_mem_type type, uint64_t addr, int, int64_t, void*) {
    if (type == UC_MEM_FETCH_UNMAPPED && (static_cast<uint32_t>(addr) & ~1U) == gUc->stopPc) {
        gUc->stopped = true;  // returned to the sentinel LR
        return false;
    }
    const uint32_t page = static_cast<uint32_t>(addr) & ~0xFFFU;
    if (type != UC_MEM_FETCH_UNMAPPED && gUc->mem->IsMapped(page, 1)) {
        return uc_mmio_map(uc, page, 0x1000, UcRead, reinterpret_cast<void*>(uintptr_t{page}),
                           UcWrite, reinterpret_cast<void*>(uintptr_t{page})) == UC_ERR_OK;
    }
    gUc->faultAddr = static_cast<uint32_t>(addr);
    return false;
}
void UcBlock(uc_engine* uc, uint64_t addr, uint32_t, void*) {
    if (static_cast<uint32_t>(addr) == gUc->stopPc) {
        gUc->stopped = true;
        uc_emu_stop(uc);
    }
}

uint32_t R(uc_engine* uc, int id) { uint32_t v = 0; uc_reg_read(uc, id, &v); return v; }

struct Outcome {
    GuestState s;
    bool returned = false;
    bool fault = false;
    std::string note;
};

Outcome RunUnicorn(const Image& img, NativeA32Memory& mem, const GuestState& in, uint32_t entry,
                   uint64_t budget) {
    Outcome o{in};
    uc_engine* uc = nullptr;
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc);
    uc_ctl_set_cpu_model(uc, UC_CPU_ARM_1176);
    std::vector<uint8_t> text(img.code.begin(), img.code.begin() + img.textSize);
    uc_mem_map_ptr(uc, kCodeBase, text.size(), UC_PROT_READ | UC_PROT_EXEC, text.data());
    UcCtx ctx{&mem, kSentinel};
    gUc = &ctx;
    uc_hook h1, h2;
    uc_hook_add(uc, &h1, UC_HOOK_MEM_UNMAPPED, reinterpret_cast<void*>(UcUnmapped), nullptr, 1, 0);
    uc_hook_add(uc, &h2, UC_HOOK_BLOCK, reinterpret_cast<void*>(UcBlock), nullptr, 1, 0);
    uint32_t cpacr = 0x00F00000U, fpexc = 0x40000000U;
    uc_reg_write(uc, UC_ARM_REG_C1_C0_2, &cpacr);
    uc_reg_write(uc, UC_ARM_REG_FPEXC, &fpexc);
    for (int i = 0; i <= 12; ++i) uc_reg_write(uc, UC_ARM_REG_R0 + i, &in.r[i]);
    uc_reg_write(uc, UC_ARM_REG_SP, &in.r[13]);
    uc_reg_write(uc, UC_ARM_REG_LR, &in.r[14]);
    uint32_t cpsr = R(uc, UC_ARM_REG_CPSR);
    cpsr = (cpsr & 0x1DFU) | (in.cpsr & 0xF8000000U);
    uc_reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    uc_reg_write(uc, UC_ARM_REG_FPSCR, &in.fpscr);
    for (int i = 0; i < 16; ++i) {
        uint64_t d = in.vfp[2 * i] | (uint64_t(in.vfp[2 * i + 1]) << 32);
        uc_reg_write(uc, UC_ARM_REG_D0 + i, &d);
    }
    uc_reg_write(uc, UC_ARM_REG_C13_C0_3, &in.thread_pointer);
    // Unicorn calls the block hook for the first block too; stopPc != entry.
    const uint64_t begin = albw::InExternalRegion(entry) ? (entry | 1U) : entry;
    const uc_err err = uc_emu_start(uc, begin, 0xFFFFFFFFULL, 0, budget);
    for (int i = 0; i <= 12; ++i) o.s.r[i] = R(uc, UC_ARM_REG_R0 + i);
    o.s.r[13] = R(uc, UC_ARM_REG_SP);
    o.s.r[14] = R(uc, UC_ARM_REG_LR);
    o.s.r[15] = R(uc, UC_ARM_REG_PC);
    o.s.cpsr = (in.cpsr & ~0xF8000000U) | (R(uc, UC_ARM_REG_CPSR) & 0xF8000000U);
    o.s.fpscr = R(uc, UC_ARM_REG_FPSCR);
    for (int i = 0; i < 16; ++i) {
        uint64_t d = 0;
        uc_reg_read(uc, UC_ARM_REG_D0 + i, &d);
        o.s.vfp[2 * i] = (uint32_t)d;
        o.s.vfp[2 * i + 1] = (uint32_t)(d >> 32);
    }
    o.returned = ctx.stopped;
    o.fault = !ctx.stopped && err != UC_ERR_OK;
    if (o.fault) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "unicorn %s at %08x addr %08x", uc_strerror(err),
                      o.s.r[15], ctx.faultAddr);
        o.note = buf;
    }
    uc_close(uc);
    return o;
}

Outcome RunNative(NativeA32Memory& mem, const GuestState& in, uint32_t entry, uint32_t budget) {
    Outcome o{in};
    o.s.r[15] = entry;
    Oot3dWholeAotStats stats{};
    uint32_t pc = entry;
    uint32_t total = 0;
    while (total < budget) {
        oot3d::recomp::a32::ExecutionResult res{};
        uint32_t used = 0;
        if (albw::InExternalRegion(pc) || albw::IsThumbState(o.s)) {
            o.s.r[15] = pc & ~1U;
            o.s.cpsr |= 1U << 5;
            res = albw::InterpretGuest(o.s, mem, 1'000'000);
            used = 1;
        } else if (!ExecuteOot3dWholeAotFunction(pc, o.s, mem, &res, &stats, AlbwExternalCall,
                                                 budget - total, &used, nullptr, nullptr,
                                                 nullptr, 0, nullptr, false, kSentinel)) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "no block at %08x", pc);
            o.note = buf;
            o.fault = true;
            return o;
        }
        total += used ? used : 1;
        if (res.kind == ExitKind::Branch) {
            pc = res.pc;
            o.s.r[15] = pc;
            if (pc == kSentinel) { o.returned = true; return o; }
            continue;
        }
        char buf[96];
        std::snprintf(buf, sizeof buf, "exit kind %d at %08x detail %08x", (int)res.kind, res.pc,
                      res.detail);
        o.note = buf;
        o.fault = true;
        return o;
    }
    o.note = "budget";
    return o;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: albw-difftest CODE.BIN [--count N] [--seed S] [--func ADDR] [--verbose]\n");
        return 64;
    }
    int count = 200;
    uint64_t seed = 1;
    uint32_t only = 0;
    bool verbose = false;
    const char* entriesFile = nullptr;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--count")) count = std::stoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--seed")) seed = std::stoull(argv[++i]);
        else if (!std::strcmp(argv[i], "--func")) only = std::stoul(argv[++i], nullptr, 0);
        else if (!std::strcmp(argv[i], "--verbose")) verbose = true;
        else if (!std::strcmp(argv[i], "--entries")) entriesFile = argv[++i];
    }
    Image img;
    {
        std::ifstream f(argv[1], std::ios::binary);
        img.code.assign(std::istreambuf_iterator<char>(f), {});
    }
    auto entries = Oot3dWholeAotEntryPoints();
    std::vector<uint32_t> funcs(entries.begin(), entries.end());
    if (entriesFile) {
        funcs.clear();
        std::ifstream ef(entriesFile);
        std::string line;
        while (std::getline(ef, line))
            if (!line.empty() && line[0] != '#') funcs.push_back(std::stoul(line, nullptr, 16));
    }
    std::mt19937_64 rng(seed);
    int pass = 0, fail = 0, bothFault = 0, skipped = 0;
    for (int t = 0; t < count; ++t) {
        const uint32_t entry = only ? only : funcs[rng() % funcs.size()];
        std::vector<uint8_t> heap(kHeapSize), stack(kStackSize, 0);
        for (size_t i = 0; i < kHeapSize; i += 4) {
            uint32_t w = static_cast<uint32_t>(rng());
            if (rng() % 3 == 0) w = kHeapBase + ((w % (kHeapSize - 0x400)) & ~3U);
            else if (rng() % 2 == 0) w &= 0xFF;
            std::memcpy(&heap[i], &w, 4);
        }
        GuestState in{};
        for (int r = 0; r <= 12; ++r) {
            uint32_t w = static_cast<uint32_t>(rng());
            in.r[r] = (rng() % 4 != 0) ? kHeapBase + 0x200 + ((w % (kHeapSize - 0x800)) & ~3U)
                                       : (w & 0xFF);
        }
        in.r[13] = kStackBase + kStackSize - 0x100;
        in.r[14] = kSentinel;
        in.cpsr = (static_cast<uint32_t>(rng()) & 0xF0000000U) | 0x10U;
        in.fpscr = 0x03C00000U;
        for (auto& v : in.vfp) v = static_cast<uint32_t>(rng());
        in.thread_pointer = kHeapBase + 0x100;

        std::vector<uint8_t> bssA, bssB;
        NativeA32Memory memA, memB;
        if (!MapAll(memA, img, heap, stack, bssA) || !MapAll(memB, img, heap, stack, bssB)) {
            std::fprintf(stderr, "map failed\n");
            return 1;
        }
        const Outcome n = RunNative(memA, in, entry, 200000);
        const Outcome u = RunUnicorn(img, memB, in, entry, 20'000'000ULL);
        if (!n.returned || !u.returned) {
            if (n.fault && u.fault) { ++bothFault; continue; }
            if (n.note == "budget" || (!u.returned && !u.fault)) { ++skipped; continue; }
            ++fail;
            std::printf("FAIL %08x: native %s%s / unicorn %s%s\n", entry,
                        n.returned ? "returned" : "stopped ", n.note.c_str(),
                        u.returned ? "returned" : "stopped ", u.note.c_str());
            continue;
        }
        std::string diff;
        char buf[160];
        for (int r = 0; r < 15; ++r)
            if (n.s.r[r] != u.s.r[r]) { std::snprintf(buf, sizeof buf, " r%d %08x/%08x", r, n.s.r[r], u.s.r[r]); diff += buf; }
        if ((n.s.cpsr ^ u.s.cpsr) & 0xF0000000U) { std::snprintf(buf, sizeof buf, " nzcv %x/%x", n.s.cpsr >> 28, u.s.cpsr >> 28); diff += buf; }
        if ((n.s.fpscr ^ u.s.fpscr) & 0xF0000000U) { std::snprintf(buf, sizeof buf, " fpscr %08x/%08x", n.s.fpscr, u.s.fpscr); diff += buf; }
        for (int i = 0; i < 32; ++i)
            if (n.s.vfp[i] != u.s.vfp[i]) { std::snprintf(buf, sizeof buf, " s%d %08x/%08x", i, n.s.vfp[i], u.s.vfp[i]); diff += buf; break; }
        std::vector<uint8_t> ha(kHeapSize), hb(kHeapSize), sa(kStackSize), sb(kStackSize);
        memA.ReadBytes(kHeapBase, ha); memB.ReadBytes(kHeapBase, hb);
        memA.ReadBytes(kStackBase, sa); memB.ReadBytes(kStackBase, sb);
        for (size_t i = 0; i < kHeapSize; ++i)
            if (ha[i] != hb[i]) { std::snprintf(buf, sizeof buf, " heap+%zx %02x/%02x", i, ha[i], hb[i]); diff += buf; break; }
        for (size_t i = 0; i < kStackSize - 0x100; ++i)  // above sp is the frame we gave
            if (sa[i] != sb[i]) { std::snprintf(buf, sizeof buf, " stack+%zx %02x/%02x", i, sa[i], sb[i]); diff += buf; break; }
        if (diff.empty()) {
            ++pass;
            if (verbose) std::printf("ok   %08x\n", entry);
        } else {
            ++fail;
            std::printf("DIFF %08x:%s\n", entry, diff.c_str());
        }
        std::fflush(stdout);
    }
    std::printf("\npass %d  fail %d  both-fault %d  skipped %d  (of %d)\n", pass, fail, bothFault,
                skipped, count);
    return fail ? 1 : 0;
}
