// Thumb (ARMv6K, Thumb-1 plus the ARMv6 additions) interpreter.
//
// A Link Between Worlds contains about 4 KB of Thumb code, all of it armcc C
// runtime (printf formatting, errno, wide-character and array-construction
// helpers).  The recompiler only translates ARM, so these run here.  Execution
// stops as soon as the guest leaves Thumb state (BX/BLX/POP to an ARM
// address); the native dispatcher continues from there.
//
// Written for this project; no third-party code.
#include "albw_interp.h"

#include <cstdio>

namespace albw {
namespace {

using oot3d::recomp::a32::ExecutionResult;
using oot3d::recomp::a32::ExitKind;
using oot3d::recomp::a32::FallbackReason;
using oot3d::recomp::a32::GuestState;
using Oot3dNativeGame::NativeA32Memory;

constexpr uint32_t N = 1U << 31, Z = 1U << 30, C = 1U << 29, V = 1U << 28;
constexpr uint32_t T = 1U << 5;

InterpStats gStats;

struct Cpu {
    GuestState& s;
    NativeA32Memory& m;
    uint32_t fault = 0;
    bool faulted = false;

    uint32_t& r(int i) { return s.r[i]; }
    bool flag(uint32_t f) const { return (s.cpsr & f) != 0; }
    void setNZ(uint32_t v) {
        s.cpsr = (s.cpsr & ~(N | Z)) | (v & N) | (v == 0 ? Z : 0);
    }
    void setC(bool c) { s.cpsr = c ? (s.cpsr | C) : (s.cpsr & ~C); }
    void setV(bool v) { s.cpsr = v ? (s.cpsr | V) : (s.cpsr & ~V); }
    uint32_t add(uint32_t a, uint32_t b, uint32_t carry, bool flags) {
        const uint64_t wide = uint64_t(a) + b + carry;
        const uint32_t res = static_cast<uint32_t>(wide);
        if (flags) {
            setNZ(res);
            setC(wide >> 32);
            setV(((~(a ^ b)) & (a ^ res)) >> 31);
        }
        return res;
    }
    uint32_t sub(uint32_t a, uint32_t b, uint32_t carry, bool flags) {
        return add(a, ~b, carry, flags);
    }
    uint32_t rd32(uint32_t a) {
        uint32_t v = 0;
        if (!m.Read32(a, &v)) { fault = a; faulted = true; }
        return v;
    }
    uint32_t rd16(uint32_t a) {
        uint16_t v = 0;
        if (!m.Read16(a, &v)) { fault = a; faulted = true; }
        return v;
    }
    uint32_t rd8(uint32_t a) {
        uint8_t v = 0;
        if (!m.Read8(a, &v)) { fault = a; faulted = true; }
        return v;
    }
    void wr32(uint32_t a, uint32_t v) { if (!m.Write32(a, v)) { fault = a; faulted = true; } }
    void wr16(uint32_t a, uint32_t v) { if (!m.Write16(a, uint16_t(v))) { fault = a; faulted = true; } }
    void wr8(uint32_t a, uint32_t v) { if (!m.Write8(a, uint8_t(v))) { fault = a; faulted = true; } }

    bool cond(uint32_t c) const {
        switch (c) {
        case 0: return flag(Z);
        case 1: return !flag(Z);
        case 2: return flag(C);
        case 3: return !flag(C);
        case 4: return flag(N);
        case 5: return !flag(N);
        case 6: return flag(V);
        case 7: return !flag(V);
        case 8: return flag(C) && !flag(Z);
        case 9: return !flag(C) || flag(Z);
        case 10: return flag(N) == flag(V);
        case 11: return flag(N) != flag(V);
        case 12: return !flag(Z) && flag(N) == flag(V);
        case 13: return flag(Z) || flag(N) != flag(V);
        default: return true;
        }
    }

    // Shifts with carry-out (immediate forms; amount 0 has the usual
    // special meanings for LSR/ASR = 32).
    uint32_t lsl(uint32_t v, uint32_t n, bool flags) {
        if (n == 0) return v;
        uint32_t res = n >= 32 ? 0 : v << n;
        if (flags) setC(n <= 32 ? (n == 32 ? (v & 1) : ((v >> (32 - n)) & 1)) : 0);
        return res;
    }
    uint32_t lsr(uint32_t v, uint32_t n, bool flags) {
        if (n == 0) return v;
        uint32_t res = n >= 32 ? 0 : v >> n;
        if (flags) setC(n <= 32 ? ((v >> (n - 1)) & 1) : 0);
        return res;
    }
    uint32_t asr(uint32_t v, uint32_t n, bool flags) {
        if (n == 0) return v;
        if (n >= 32) {
            if (flags) setC(v >> 31);
            return (v & N) ? 0xFFFFFFFFU : 0;
        }
        if (flags) setC((v >> (n - 1)) & 1);
        return static_cast<uint32_t>(static_cast<int32_t>(v) >> n);
    }
    uint32_t ror(uint32_t v, uint32_t n, bool flags) {
        if (n == 0) return v;
        n &= 31;
        uint32_t res = n ? (v >> n) | (v << (32 - n)) : v;
        if (flags) setC(res >> 31);
        return res;
    }
};

enum class Step { Continue, LeftThumb, Svc, Fault, Undefined };

// Executes one Thumb instruction at s.r[15].  PC reads see address + 4.
Step StepThumb(Cpu& c, uint32_t& svcImm) {
    GuestState& s = c.s;
    const uint32_t pc = s.r[15];
    const uint32_t op = c.rd16(pc);
    if (c.faulted) return Step::Fault;
    const uint32_t pcv = pc + 4;  // value of PC as an operand
    uint32_t next = pc + 2;
    auto R = [&](int i) -> uint32_t { return i == 15 ? pcv : s.r[i]; };
    auto setPcInterworking = [&](uint32_t target) -> Step {
        if (target & 1U) {
            s.r[15] = target & ~1U;
            return Step::Continue;
        }
        s.cpsr &= ~T;
        s.r[15] = target & ~3U;
        return Step::LeftThumb;
    };

    switch (op >> 11) {
    case 0x00: case 0x01: case 0x02: {  // LSL/LSR/ASR imm
        const uint32_t imm = (op >> 6) & 31, rm = (op >> 3) & 7, rd = op & 7;
        const uint32_t kind = op >> 11;
        uint32_t v;
        if (kind == 0) v = c.lsl(s.r[rm], imm, true);
        else v = kind == 1 ? c.lsr(s.r[rm], imm ? imm : 32, true) : c.asr(s.r[rm], imm ? imm : 32, true);
        s.r[rd] = v;
        c.setNZ(v);
        break;
    }
    case 0x03: {  // ADD/SUB register or 3-bit immediate
        const bool imm = op & (1 << 10), subtract = op & (1 << 9);
        const uint32_t rn = (op >> 3) & 7, rd = op & 7, x = (op >> 6) & 7;
        const uint32_t b = imm ? x : s.r[x];
        s.r[rd] = subtract ? c.sub(s.r[rn], b, 1, true) : c.add(s.r[rn], b, 0, true);
        break;
    }
    case 0x04: { const uint32_t rd = (op >> 8) & 7; s.r[rd] = op & 0xFF; c.setNZ(s.r[rd]); break; }  // MOV
    case 0x05: { c.sub(s.r[(op >> 8) & 7], op & 0xFF, 1, true); break; }  // CMP
    case 0x06: { const uint32_t rd = (op >> 8) & 7; s.r[rd] = c.add(s.r[rd], op & 0xFF, 0, true); break; }
    case 0x07: { const uint32_t rd = (op >> 8) & 7; s.r[rd] = c.sub(s.r[rd], op & 0xFF, 1, true); break; }
    case 0x08: {
        if ((op & 0xFC00) == 0x4000) {  // data processing register
            const uint32_t opc = (op >> 6) & 15, rm = (op >> 3) & 7, rd = op & 7;
            uint32_t a = s.r[rd], b = s.r[rm], res = 0;
            switch (opc) {
            case 0x0: res = a & b; s.r[rd] = res; c.setNZ(res); break;
            case 0x1: res = a ^ b; s.r[rd] = res; c.setNZ(res); break;
            case 0x2: { uint32_t n = b & 0xFF; res = n ? c.lsl(a, n, true) : a; s.r[rd] = res; c.setNZ(res); break; }
            case 0x3: { uint32_t n = b & 0xFF; res = n ? c.lsr(a, n, true) : a; s.r[rd] = res; c.setNZ(res); break; }
            case 0x4: { uint32_t n = b & 0xFF; res = n ? c.asr(a, n, true) : a; s.r[rd] = res; c.setNZ(res); break; }
            case 0x5: s.r[rd] = c.add(a, b, c.flag(C), true); break;
            case 0x6: s.r[rd] = c.sub(a, b, c.flag(C), true); break;
            case 0x7: { uint32_t n = b & 0xFF; res = a;
                if (n) { if ((n & 31) == 0) c.setC(a >> 31); else res = c.ror(a, n & 31, true); }
                s.r[rd] = res; c.setNZ(res); break; }
            case 0x8: c.setNZ(a & b); break;                              // TST
            case 0x9: s.r[rd] = c.sub(0, b, 1, true); break;              // NEG
            case 0xA: c.sub(a, b, 1, true); break;                        // CMP
            case 0xB: c.add(a, b, 0, true); break;                        // CMN
            case 0xC: res = a | b; s.r[rd] = res; c.setNZ(res); break;
            case 0xD: res = a * b; s.r[rd] = res; c.setNZ(res); break;    // MUL (C unchanged on v6)
            case 0xE: res = a & ~b; s.r[rd] = res; c.setNZ(res); break;   // BIC
            case 0xF: res = ~b; s.r[rd] = res; c.setNZ(res); break;       // MVN
            }
        } else if ((op & 0xFC00) == 0x4400) {  // hi-register ops / BX / BLX
            const uint32_t opc = (op >> 8) & 3;
            const uint32_t rm = (op >> 3) & 15;
            const uint32_t rd = (op & 7) | ((op >> 4) & 8);
            if (opc == 0) {
                const uint32_t v = R(rd) + R(rm);
                if (rd == 15) return setPcInterworking((v & ~1U) | 1U);
                s.r[rd] = v;
            } else if (opc == 1) {
                c.sub(R(rd), R(rm), 1, true);
            } else if (opc == 2) {
                if (rd == 15) { s.r[15] = R(rm) & ~1U; return Step::Continue; }
                s.r[rd] = R(rm);
            } else {
                const uint32_t target = R(rm);
                if (op & 0x80) s.r[14] = next | 1U;  // BLX
                return setPcInterworking(target);
            }
        } else {
            return Step::Undefined;
        }
        break;
    }
    case 0x09: {  // LDR literal
        const uint32_t rd = (op >> 8) & 7;
        s.r[rd] = c.rd32((pcv & ~3U) + ((op & 0xFF) << 2));
        break;
    }
    case 0x0A: case 0x0B: {  // load/store register offset
        const uint32_t opc = (op >> 9) & 7, rm = (op >> 6) & 7, rn = (op >> 3) & 7, rd = op & 7;
        const uint32_t a = s.r[rn] + s.r[rm];
        switch (opc) {
        case 0: c.wr32(a, s.r[rd]); break;
        case 1: c.wr16(a, s.r[rd]); break;
        case 2: c.wr8(a, s.r[rd]); break;
        case 3: s.r[rd] = static_cast<uint32_t>(static_cast<int8_t>(c.rd8(a))); break;
        case 4: s.r[rd] = c.rd32(a); break;
        case 5: s.r[rd] = c.rd16(a); break;
        case 6: s.r[rd] = c.rd8(a); break;
        case 7: s.r[rd] = static_cast<uint32_t>(static_cast<int16_t>(c.rd16(a))); break;
        }
        break;
    }
    case 0x0C: { const uint32_t rd = op & 7; c.wr32(s.r[(op >> 3) & 7] + (((op >> 6) & 31) << 2), s.r[rd]); break; }
    case 0x0D: { const uint32_t rd = op & 7; s.r[rd] = c.rd32(s.r[(op >> 3) & 7] + (((op >> 6) & 31) << 2)); break; }
    case 0x0E: { const uint32_t rd = op & 7; c.wr8(s.r[(op >> 3) & 7] + ((op >> 6) & 31), s.r[rd]); break; }
    case 0x0F: { const uint32_t rd = op & 7; s.r[rd] = c.rd8(s.r[(op >> 3) & 7] + ((op >> 6) & 31)); break; }
    case 0x10: { const uint32_t rd = op & 7; c.wr16(s.r[(op >> 3) & 7] + (((op >> 6) & 31) << 1), s.r[rd]); break; }
    case 0x11: { const uint32_t rd = op & 7; s.r[rd] = c.rd16(s.r[(op >> 3) & 7] + (((op >> 6) & 31) << 1)); break; }
    case 0x12: { const uint32_t rd = (op >> 8) & 7; c.wr32(s.r[13] + ((op & 0xFF) << 2), s.r[rd]); break; }
    case 0x13: { const uint32_t rd = (op >> 8) & 7; s.r[rd] = c.rd32(s.r[13] + ((op & 0xFF) << 2)); break; }
    case 0x14: { s.r[(op >> 8) & 7] = (pcv & ~3U) + ((op & 0xFF) << 2); break; }  // ADR
    case 0x15: { s.r[(op >> 8) & 7] = s.r[13] + ((op & 0xFF) << 2); break; }      // ADD rd, sp
    case 0x16: case 0x17: {  // miscellaneous
        if ((op & 0xFF00) == 0xB000) {
            const uint32_t imm = (op & 0x7F) << 2;
            s.r[13] = (op & 0x80) ? s.r[13] - imm : s.r[13] + imm;
        } else if ((op & 0xF600) == 0xB400) {  // PUSH / POP
            const bool load = op & (1 << 11);
            const bool extra = op & (1 << 8);
            const uint32_t list = op & 0xFF;
            if (!load) {
                uint32_t count = __builtin_popcount(list) + (extra ? 1 : 0);
                uint32_t a = s.r[13] - 4 * count;
                s.r[13] = a;
                for (int i = 0; i < 8; ++i) if (list & (1 << i)) { c.wr32(a, s.r[i]); a += 4; }
                if (extra) c.wr32(a, s.r[14]);
            } else {
                uint32_t a = s.r[13];
                for (int i = 0; i < 8; ++i) if (list & (1 << i)) { s.r[i] = c.rd32(a); a += 4; }
                uint32_t target = 0;
                if (extra) { target = c.rd32(a); a += 4; }
                s.r[13] = a;
                if (c.faulted) return Step::Fault;
                if (extra) return setPcInterworking(target);
            }
        } else if ((op & 0xFF00) == 0xB200) {  // SXTH/SXTB/UXTH/UXTB
            const uint32_t rm = s.r[(op >> 3) & 7], rd = op & 7;
            switch ((op >> 6) & 3) {
            case 0: s.r[rd] = static_cast<uint32_t>(static_cast<int16_t>(rm)); break;
            case 1: s.r[rd] = static_cast<uint32_t>(static_cast<int8_t>(rm)); break;
            case 2: s.r[rd] = rm & 0xFFFF; break;
            case 3: s.r[rd] = rm & 0xFF; break;
            }
        } else if ((op & 0xFF00) == 0xBA00) {  // REV/REV16/REVSH
            const uint32_t rm = s.r[(op >> 3) & 7], rd = op & 7;
            switch ((op >> 6) & 3) {
            case 0: s.r[rd] = __builtin_bswap32(rm); break;
            case 1: s.r[rd] = ((rm & 0x00FF00FFU) << 8) | ((rm >> 8) & 0x00FF00FFU); break;
            case 3: s.r[rd] = static_cast<uint32_t>(static_cast<int16_t>(
                        static_cast<uint16_t>(((rm & 0xFF) << 8) | ((rm >> 8) & 0xFF)))); break;
            default: return Step::Undefined;
            }
        } else if ((op & 0xFF00) == 0xBE00) {  // BKPT
            return Step::Undefined;
        } else if ((op & 0xFFE0) == 0xB660 || (op & 0xFFF7) == 0xB650) {  // CPS / SETEND
            break;
        } else if (op == 0xBF00 || (op & 0xFF0F) == 0xBF00) {  // hints (not on v6, harmless)
            break;
        } else {
            return Step::Undefined;
        }
        break;
    }
    case 0x18: case 0x19: {  // STMIA / LDMIA
        const bool load = op & (1 << 11);
        const uint32_t rn = (op >> 8) & 7, list = op & 0xFF;
        uint32_t a = s.r[rn];
        for (int i = 0; i < 8; ++i) {
            if (!(list & (1 << i))) continue;
            if (load) s.r[i] = c.rd32(a); else c.wr32(a, s.r[i]);
            a += 4;
        }
        if (!load || !(list & (1 << rn))) s.r[rn] = a;
        break;
    }
    case 0x1A: case 0x1B: {  // conditional branch / SVC
        const uint32_t cond = (op >> 8) & 15;
        if (cond == 15) {
            svcImm = op & 0xFF;
            s.r[15] = next;
            return Step::Svc;
        }
        if (cond == 14) return Step::Undefined;
        if (c.cond(cond)) {
            const int32_t off = static_cast<int8_t>(op & 0xFF) * 2;
            next = pcv + off;
        }
        break;
    }
    case 0x1C: {  // B
        const int32_t off = (static_cast<int32_t>((op & 0x7FF) << 21) >> 20);
        next = pcv + off;
        break;
    }
    case 0x1E: {  // BL/BLX prefix: LR = PC + (offset << 12)
        const int32_t off = (static_cast<int32_t>((op & 0x7FF) << 21) >> 9);
        s.r[14] = pcv + off;
        break;
    }
    case 0x1F: {  // BL suffix
        const uint32_t target = s.r[14] + ((op & 0x7FF) << 1);
        s.r[14] = next | 1U;
        s.r[15] = target;
        return c.faulted ? Step::Fault : Step::Continue;
    }
    case 0x1D: {  // BLX suffix (to ARM)
        if (op & 1) return Step::Undefined;
        const uint32_t target = (s.r[14] + ((op & 0x7FF) << 1)) & ~3U;
        s.r[14] = next | 1U;
        s.cpsr &= ~T;
        s.r[15] = target;
        return Step::LeftThumb;
    }
    default:
        return Step::Undefined;
    }
    if (c.faulted) return Step::Fault;
    s.r[15] = next;
    return Step::Continue;
}

}  // namespace

ExecutionResult InterpretGuest(GuestState& state, NativeA32Memory& memory,
                               uint64_t instructionBudget) {
    ++gStats.Entries;
    if (!IsThumbState(state)) {
        // Only Thumb code is interpreted; ARM code is always recompiled.
        return {ExitKind::Branch, state.r[15], FallbackReason::None, 0};
    }
    Cpu cpu{state, memory};
    for (uint64_t i = 0; i < instructionBudget; ++i) {
        uint32_t svc = 0;
        const uint32_t pc = state.r[15];
        const Step step = StepThumb(cpu, svc);
        ++gStats.Instructions;
        switch (step) {
        case Step::Continue:
            continue;
        case Step::LeftThumb:
            return {ExitKind::Branch, state.r[15], FallbackReason::None, 0};
        case Step::Svc:
            ++gStats.Svcs;
            // The process resumes at pc + 4.
            return {ExitKind::Svc, state.r[15] - 4U, FallbackReason::None, svc};
        case Step::Fault:
            state.r[15] = pc;
            return {ExitKind::MemoryFault, pc, FallbackReason::None, cpu.fault};
        case Step::Undefined:
            state.r[15] = pc;
            std::fprintf(stderr, "[thumb] undefined instruction at %08x\n", pc);
            return {ExitKind::Unsupported, pc, FallbackReason::Unsupported, pc};
        }
    }
    return {ExitKind::BlockLimit, state.r[15], FallbackReason::None, 0};
}

InterpStats GetInterpStats() noexcept { return gStats; }

}  // namespace albw
