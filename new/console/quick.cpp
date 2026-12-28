// The processor again, for the many instructions that only calculate, read and write memory, and go somewhere else. Each
// is taken apart once and then done from that. Everything unusual (devices, exceptions, hooks) is left to cpu.cpp, which
// says what is right: both have to do exactly the same.
#include "console.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace partyboard::n64 {

namespace {
enum Kind : uint8_t {
    NOTHING, // nothing is in the memory: a zero does nothing
    SLOW, // has to be done one by one
    SLL, SRL, SRA, SLLV, SRLV, SRAV, DSLL, DSRL, DSRA, DSLLV, DSRLV, DSRAV,
    MFHI, MTHI, MFLO, MTLO, MULT, MULTU, DIV, DIVU,
    ADD, SUB, AND, OR, XOR, NOR, SLT, SLTU, DADD, DSUB, COPY,
    ADDI, SLTI, SLTIU, ANDI, ORI, XORI, LUI, DADDI, LI,
    JR, JALR, J, JAL,
    BEQ, BNE, BLEZ, BGTZ, BLTZ, BGEZ, BEQZ, BNEZ, BEQL, BNEL, BLEZL, BGTZL, BLTZL, BGEZL,
    LB, LBU, LH, LHU, LW, LWU, LD, LWL, LWR, SB, SH, SW, SD, SWL, SWR, LWC1, LDC1, SWC1, SDC1,
    MFC1, MTC1, BC1F, BC1T, BC1FL, BC1TL,
    ADD_S, SUB_S, MUL_S, DIV_S, SQRT_S, ABS_S, MOV_S, NEG_S, TRUNC_W_S, CVT_D_S, COMPARE_S,
    ADD_D, SUB_D, MUL_D, DIV_D, SQRT_D, ABS_D, MOV_D, NEG_D, TRUNC_W_D, CVT_S_D, COMPARE_D,
    CVT_S_W, CVT_D_W
};
constexpr uint64_t kSign = 0x8000000000000000ull;
inline int64_t sx(uint32_t v) { return (int32_t)v; }
} // namespace

struct Console::Code {
    uint32_t raw;
    uint8_t kind, s, t, d;
    int32_t im;

    void read(uint32_t op);
};

Console::Code *Console::quick_codes()
{
    // Zeros, which the system only gives when they are used
    return static_cast<Code *>(std::calloc(kRamSize / 4, sizeof(Code)));
}

void Console::hook(uint32_t address, std::function<bool(Console &)> function)
{
    const uint32_t word = (address & kRamMask) >> 2;
    m_hooked[word >> 3] |= (uint8_t)(1 << (word & 7));
    m_hooks.emplace_back(address, std::move(function));
    m_code.get()[word].kind = SLOW; // for good: whoever waits for it wants to be asked every time
}

void Console::Code::read(uint32_t op)
{
    raw = op;
    kind = SLOW;
    s = (uint8_t)(op >> 21 & 31), t = (uint8_t)(op >> 16 & 31), d = (uint8_t)(op >> 11 & 31);
    im = (int16_t)op;
    const int a = (int)(op >> 6 & 31);
    const auto put = [this](Kind k, int32_t v) { kind = d == 0 ? NOTHING : k, im = v; }; // into d
    const auto get = [this](Kind k, int32_t v) { kind = t == 0 ? NOTHING : k, im = v; }; // into t
    const auto load = [this](Kind k) { kind = t == 0 ? SLOW : k; };
    const auto jump = [this](Kind k) { kind = k, im = (int32_t)((uint32_t)im << 2); };
    switch (op >> 26) {
        case 0x00:
            switch (op & 63) {
                case 0x00: put(SLL, a); break;
                case 0x02: put(SRL, a); break;
                case 0x03: put(SRA, a); break;
                case 0x04: put(SLLV, 0); break;
                case 0x06: put(SRLV, 0); break;
                case 0x07: put(SRAV, 0); break;
                case 0x08: kind = JR; break;
                case 0x09: kind = d == 0 ? JR : JALR; break;
                case 0x0F: kind = NOTHING; break;
                case 0x10: put(MFHI, 0); break;
                case 0x11: kind = MTHI; break;
                case 0x12: put(MFLO, 0); break;
                case 0x13: kind = MTLO; break;
                case 0x14: put(DSLLV, 0); break;
                case 0x16: put(DSRLV, 0); break;
                case 0x17: put(DSRAV, 0); break;
                case 0x18: kind = MULT; break;
                case 0x19: kind = MULTU; break;
                case 0x1A: kind = DIV; break;
                case 0x1B: kind = DIVU; break;
                case 0x20:
                case 0x21: put(ADD, 0); break;
                case 0x22:
                case 0x23: put(SUB, 0); break;
                case 0x24: put(AND, 0); break;
                case 0x25: put(t == 0 ? COPY : OR, 0); break;
                case 0x26: put(XOR, 0); break;
                case 0x27: put(NOR, 0); break;
                case 0x2A: put(SLT, 0); break;
                case 0x2B: put(SLTU, 0); break;
                case 0x2C:
                case 0x2D: put(t == 0 ? COPY : DADD, 0); break;
                case 0x2E:
                case 0x2F: put(DSUB, 0); break;
                case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x36: kind = NOTHING; break;
                case 0x38: put(DSLL, a); break;
                case 0x3A: put(DSRL, a); break;
                case 0x3B: put(DSRA, a); break;
                case 0x3C: put(DSLL, a + 32); break;
                case 0x3E: put(DSRL, a + 32); break;
                case 0x3F: put(DSRA, a + 32); break;
                default: break;
            }
            break;
        case 0x01:
            if (t == 0) jump(BLTZ);
            if (t == 1) jump(BGEZ);
            if (t == 2) jump(BLTZL);
            if (t == 3) jump(BGEZL);
            break;
        case 0x02: kind = J, im = (int32_t)((op & 0x3FFFFFF) << 2); break;
        case 0x03: kind = JAL, im = (int32_t)((op & 0x3FFFFFF) << 2); break;
        case 0x04: jump(t == 0 ? BEQZ : BEQ); break;
        case 0x05: jump(t == 0 ? BNEZ : BNE); break;
        case 0x06: jump(BLEZ); break;
        case 0x07: jump(BGTZ); break;
        case 0x14: jump(BEQL); break;
        case 0x15: jump(BNEL); break;
        case 0x16: jump(BLEZL); break;
        case 0x17: jump(BGTZL); break;
        case 0x08:
        case 0x09: get(s == 0 ? LI : ADDI, im); break;
        case 0x0A: get(SLTI, im); break;
        case 0x0B: get(SLTIU, im); break;
        case 0x0C: get(ANDI, (int32_t)(op & 0xFFFF)); break;
        case 0x0D: get(s == 0 ? LI : ORI, (int32_t)(op & 0xFFFF)); break;
        case 0x0E: get(XORI, (int32_t)(op & 0xFFFF)); break;
        case 0x0F: get(LI, (int32_t)(op << 16)); break;
        case 0x18:
        case 0x19: get(DADDI, im); break;
        case 0x20: load(LB); break;
        case 0x24: load(LBU); break;
        case 0x21: load(LH); break;
        case 0x25: load(LHU); break;
        case 0x22: load(LWL); break;
        case 0x26: load(LWR); break;
        case 0x23: load(LW); break;
        case 0x27: load(LWU); break;
        case 0x37: load(LD); break;
        case 0x28: kind = SB; break;
        case 0x29: kind = SH; break;
        case 0x2A: kind = SWL; break;
        case 0x2E: kind = SWR; break;
        case 0x2B: kind = SW; break;
        case 0x3F: kind = SD; break;
        case 0x2F: kind = NOTHING; break;
        case 0x31: kind = LWC1; break;
        case 0x35: kind = LDC1; break;
        case 0x39: kind = SWC1; break;
        case 0x3D: kind = SDC1; break;
        case 0x11: {
            const int f = (int)(op & 63);
            switch (s) {
                case 0: load(MFC1); break;
                case 4: kind = MTC1; break;
                case 8: jump(op >> 16 & 1 ? op >> 17 & 1 ? BC1TL : BC1T : op >> 17 & 1 ? BC1FL : BC1F); break;
                case 16: {
                    static constexpr Kind kKinds[8] = { ADD_S, SUB_S, MUL_S, DIV_S, SQRT_S, ABS_S, MOV_S, NEG_S };
                    if (f < 8) kind = kKinds[f];
                    if (f == 13) kind = TRUNC_W_S;
                    if (f == 33) kind = CVT_D_S;
                    if (f >= 48) kind = COMPARE_S;
                    s = (uint8_t)a; // where it goes
                    break;
                }
                case 17: {
                    static constexpr Kind kKinds[8] = { ADD_D, SUB_D, MUL_D, DIV_D, SQRT_D, ABS_D, MOV_D, NEG_D };
                    if (f < 8) kind = kKinds[f];
                    if (f == 13) kind = TRUNC_W_D;
                    if (f == 32) kind = CVT_S_D;
                    if (f >= 48) kind = COMPARE_D;
                    s = (uint8_t)a;
                    break;
                }
                case 20:
                    if (f == 32) kind = CVT_S_W;
                    if (f == 33) kind = CVT_D_W;
                    s = (uint8_t)a;
                    break;
                default: break;
            }
            break;
        }
        default: break;
    }
}

bool Console::quick(uint64_t until)
{
    Code *const codes = m_code.get();
    uint32_t *const ram = m_ram.data();
    int64_t *const r = m_cpu.r;
    uint8_t *const f = reinterpret_cast<uint8_t *>(m_cpu.f);
    uint32_t pc = 0, next = 0;
    uint64_t count = 0, limit = 0;
    bool slot = false;
    uint32_t odd = 0; // 1 if two registers of 32 bits belong together
    bool floats = false; // may they be used

    const auto take = [&] { // what the careful way may have changed
        pc = m_cpu.pc, next = m_cpu.next, count = m_cpu.count, slot = m_cpu.slot;
        limit = std::min(until, m_io.soonest);
        const uint32_t status = m_cpu.cop0[12];
        odd = status & 0x04000000 ? 0 : 1;
        floats = (status & 0x20000000) != 0;
        if (m_passed != pc) m_passed = 0;
    };
    const auto leave = [&] { m_cpu.pc = pc, m_cpu.next = next, m_cpu.count = count, m_cpu.slot = slot; };
    // The registers for numbers with a point, as the memory of this PC has them
    const auto word = [&](uint32_t i) {
        uint32_t v;
        std::memcpy(&v, f + 4 * (2 * i - (i & odd)), 4);
        return v;
    };
    const auto set_word = [&](uint32_t i, uint32_t v) { std::memcpy(f + 4 * (2 * i - (i & odd)), &v, 4); };
    const auto wide = [&](uint32_t i) { return m_cpu.f[i & ~odd]; };
    const auto set_wide = [&](uint32_t i, uint64_t v) { m_cpu.f[i & ~odd] = v; };
    const auto single = [&](uint32_t i) { return std::bit_cast<float>(word(i)); };
    const auto set_single = [&](uint32_t i, float v) { set_word(i, std::bit_cast<uint32_t>(v)); };
    const auto twofold = [&](uint32_t i) { return std::bit_cast<double>(wide(i)); };
    const auto set_twofold = [&](uint32_t i, double v) { set_wide(i, std::bit_cast<uint64_t>(v)); };
    const auto compare = [&](auto a, auto b, uint32_t op) {
        const bool none = std::isnan(a) || std::isnan(b);
        const bool is = none ? (op & 1) != 0 : (op & 2 && a == b) || (op & 4 && a < b);
        m_cpu.fcr31 = is ? m_cpu.fcr31 | 0x800000 : m_cpu.fcr31 & ~0x800000u;
    };

    take();
    if (!inside(pc) || !inside(next)) return false;
    while (count < limit) {
        const uint32_t i = (pc & kRamMask) >> 2;
        Code &o = codes[i];
        bool taken = false;
        uint32_t a, p; // an address, and where in the memory it is
        if (o.raw != ram[i]) {
            if (m_hooked[i >> 3] & 1 << (i & 7)) goto slow;
            o.read(ram[i]);
        }
        switch (o.kind) {
            case NOTHING: break;
            case SLL: r[o.d] = sx((uint32_t)r[o.t] << o.im); break;
            case SRL: r[o.d] = sx((uint32_t)r[o.t] >> o.im); break;
            case SRA: r[o.d] = sx((uint32_t)(r[o.t] >> o.im)); break;
            case SLLV: r[o.d] = sx((uint32_t)r[o.t] << (r[o.s] & 31)); break;
            case SRLV: r[o.d] = sx((uint32_t)r[o.t] >> (r[o.s] & 31)); break;
            case SRAV: r[o.d] = sx((uint32_t)(r[o.t] >> (r[o.s] & 31))); break;
            case DSLL: r[o.d] = (int64_t)((uint64_t)r[o.t] << o.im); break;
            case DSRL: r[o.d] = (int64_t)((uint64_t)r[o.t] >> o.im); break;
            case DSRA: r[o.d] = r[o.t] >> o.im; break;
            case DSLLV: r[o.d] = (int64_t)((uint64_t)r[o.t] << (r[o.s] & 63)); break;
            case DSRLV: r[o.d] = (int64_t)((uint64_t)r[o.t] >> (r[o.s] & 63)); break;
            case DSRAV: r[o.d] = r[o.t] >> (r[o.s] & 63); break;
            case MFHI: r[o.d] = m_cpu.hi; break;
            case MTHI: m_cpu.hi = r[o.s]; break;
            case MFLO: r[o.d] = m_cpu.lo; break;
            case MTLO: m_cpu.lo = r[o.s]; break;
            case MULT: {
                const int64_t v = (int64_t)(int32_t)r[o.s] * (int32_t)r[o.t];
                m_cpu.lo = sx((uint32_t)v);
                m_cpu.hi = v >> 32;
                count += 2;
                break;
            }
            case MULTU: {
                const uint64_t v = (uint64_t)(uint32_t)r[o.s] * (uint32_t)r[o.t];
                m_cpu.lo = sx((uint32_t)v);
                m_cpu.hi = sx((uint32_t)(v >> 32));
                count += 2;
                break;
            }
            case DIV: {
                const int32_t x = (int32_t)r[o.s], y = (int32_t)r[o.t];
                m_cpu.lo = y == 0 ? x < 0 ? 1 : -1 : sx((uint32_t)((int64_t)x / y));
                m_cpu.hi = y == 0 ? x : sx((uint32_t)((int64_t)x % y));
                count += 18;
                break;
            }
            case DIVU: {
                const uint32_t x = (uint32_t)r[o.s], y = (uint32_t)r[o.t];
                m_cpu.lo = y == 0 ? -1 : sx(x / y);
                m_cpu.hi = y == 0 ? sx(x) : sx(x % y);
                count += 18;
                break;
            }
            case ADD: r[o.d] = sx((uint32_t)r[o.s] + (uint32_t)r[o.t]); break;
            case SUB: r[o.d] = sx((uint32_t)r[o.s] - (uint32_t)r[o.t]); break;
            case AND: r[o.d] = r[o.s] & r[o.t]; break;
            case OR: r[o.d] = r[o.s] | r[o.t]; break;
            case XOR: r[o.d] = r[o.s] ^ r[o.t]; break;
            case NOR: r[o.d] = ~(r[o.s] | r[o.t]); break;
            case SLT: r[o.d] = r[o.s] < r[o.t]; break;
            case SLTU: r[o.d] = (uint64_t)r[o.s] < (uint64_t)r[o.t]; break;
            case DADD: r[o.d] = (int64_t)((uint64_t)r[o.s] + (uint64_t)r[o.t]); break;
            case DSUB: r[o.d] = (int64_t)((uint64_t)r[o.s] - (uint64_t)r[o.t]); break;
            case COPY: r[o.d] = r[o.s]; break;
            case ADDI: r[o.t] = sx((uint32_t)r[o.s] + (uint32_t)o.im); break;
            case SLTI: r[o.t] = r[o.s] < (int64_t)o.im; break;
            case SLTIU: r[o.t] = (uint64_t)r[o.s] < (uint64_t)(int64_t)o.im; break;
            case ANDI: r[o.t] = r[o.s] & o.im; break;
            case ORI: r[o.t] = r[o.s] | o.im; break;
            case XORI: r[o.t] = r[o.s] ^ o.im; break;
            case DADDI: r[o.t] = (int64_t)((uint64_t)r[o.s] + (uint64_t)(int64_t)o.im); break;
            case LI: r[o.t] = o.im; break;

            // ---- To somewhere else
            case JR:
            case JALR:
                a = (uint32_t)r[o.s];
                if (!inside(a)) {
                    leave();
                    return false;
                }
                if (o.kind == JALR) r[o.d] = sx(next + 4);
                count++;
                pc = next, next = a, slot = true;
                continue;
            case JAL: r[31] = sx(next + 4); [[fallthrough]];
            case J:
                a = (next & 0xF0000000) | (uint32_t)o.im;
                if (!inside(a)) {
                    leave();
                    return false;
                }
                count++;
                pc = next, next = a, slot = true;
                if (next == pc - 4 && ram[(pc & kRamMask) >> 2] == 0 && count < m_io.soonest) count = m_io.soonest;
                continue;
            case BEQ: taken = r[o.s] == r[o.t]; goto branch;
            case BNE: taken = r[o.s] != r[o.t]; goto branch;
            case BEQZ: taken = r[o.s] == 0; goto branch;
            case BNEZ: taken = r[o.s] != 0; goto branch;
            case BLEZ: taken = r[o.s] <= 0; goto branch;
            case BGTZ: taken = r[o.s] > 0; goto branch;
            case BLTZ: taken = r[o.s] < 0; goto branch;
            case BGEZ: taken = r[o.s] >= 0; goto branch;
            case BEQL: taken = r[o.s] == r[o.t]; goto likely;
            case BNEL: taken = r[o.s] != r[o.t]; goto likely;
            case BLEZL: taken = r[o.s] <= 0; goto likely;
            case BGTZL: taken = r[o.s] > 0; goto likely;
            case BLTZL: taken = r[o.s] < 0; goto likely;
            case BGEZL: taken = r[o.s] >= 0; goto likely;
            case BC1F:
            case BC1T:
                if (!floats) goto slow;
                taken = ((m_cpu.fcr31 >> 23 & 1) != 0) == (o.kind == BC1T);
                goto branch;
            case BC1FL:
            case BC1TL:
                if (!floats) goto slow;
                taken = ((m_cpu.fcr31 >> 23 & 1) != 0) == (o.kind == BC1TL);
                goto likely;

            // ---- Memory
            case LB:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = (int8_t)(ram[p >> 2] >> (24 - 8 * (p & 3)));
                break;
            case LBU:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = (uint8_t)(ram[p >> 2] >> (24 - 8 * (p & 3)));
                break;
            case LH:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = (int16_t)(ram[p >> 2] >> (16 - 8 * (p & 2)));
                break;
            case LHU:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = (uint16_t)(ram[p >> 2] >> (16 - 8 * (p & 2)));
                break;
            case LW:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = sx(ram[p >> 2]);
                break;
            case LWU:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                r[o.t] = ram[p >> 2];
                break;
            case LD:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize - 4) goto slow;
                r[o.t] = (int64_t)((uint64_t)ram[p >> 2] << 32 | ram[(p >> 2) + 1]);
                break;
            case LWL: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = (p & 3) * 8;
                r[o.t] = sx(ram[p >> 2] << n | (n ? (uint32_t)r[o.t] & ((1u << n) - 1) : 0));
                break;
            }
            case LWR: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = (3 - (p & 3)) * 8;
                r[o.t] = sx(ram[p >> 2] >> n | (n ? (uint32_t)r[o.t] & ~(~0u >> n) : 0));
                break;
            }
            case SB: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = 24 - 8 * (p & 3);
                ram[p >> 2] = (ram[p >> 2] & ~(0xFFu << n)) | (uint32_t)(uint8_t)r[o.t] << n;
                break;
            }
            case SH: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = 16 - 8 * (p & 2);
                ram[p >> 2] = (ram[p >> 2] & ~(0xFFFFu << n)) | (uint32_t)(uint16_t)r[o.t] << n;
                break;
            }
            case SW:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                ram[p >> 2] = (uint32_t)r[o.t];
                break;
            case SD:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize - 4) goto slow;
                ram[p >> 2] = (uint32_t)((uint64_t)r[o.t] >> 32);
                ram[(p >> 2) + 1] = (uint32_t)r[o.t];
                break;
            case SWL: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = (p & 3) * 8, mask = ~0u >> n;
                ram[p >> 2] = (ram[p >> 2] & ~mask) | (uint32_t)r[o.t] >> n;
                break;
            }
            case SWR: {
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize) goto slow;
                const uint32_t n = (3 - (p & 3)) * 8, mask = ~0u << n;
                ram[p >> 2] = (ram[p >> 2] & ~mask) | (uint32_t)r[o.t] << n;
                break;
            }
            case LWC1:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize || !floats) goto slow;
                set_word(o.t, ram[p >> 2]);
                break;
            case LDC1:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize - 4 || !floats) goto slow;
                set_wide(o.t, (uint64_t)ram[p >> 2] << 32 | ram[(p >> 2) + 1]);
                break;
            case SWC1:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize || !floats) goto slow;
                ram[p >> 2] = word(o.t);
                break;
            case SDC1:
                a = (uint32_t)r[o.s] + (uint32_t)o.im, p = a & 0x1FFFFFFF;
                if (p >= kRamSize - 4 || !floats) goto slow;
                ram[p >> 2] = (uint32_t)(wide(o.t) >> 32);
                ram[(p >> 2) + 1] = (uint32_t)wide(o.t);
                break;

            // ---- Numbers with a point: from d and t to s
            case MFC1:
                if (!floats) goto slow;
                r[o.t] = sx(word(o.d));
                break;
            case MTC1:
                if (!floats) goto slow;
                set_word(o.d, (uint32_t)r[o.t]);
                break;
            case ADD_S:
                if (!floats) goto slow;
                set_single(o.s, single(o.d) + single(o.t));
                count++;
                break;
            case SUB_S:
                if (!floats) goto slow;
                set_single(o.s, single(o.d) - single(o.t));
                count++;
                break;
            case MUL_S:
                if (!floats) goto slow;
                set_single(o.s, single(o.d) * single(o.t));
                count++;
                break;
            case DIV_S:
                if (!floats) goto slow;
                set_single(o.s, single(o.d) / single(o.t));
                count += 14;
                break;
            case SQRT_S:
                if (!floats) goto slow;
                set_single(o.s, std::sqrt(single(o.d)));
                count += 14;
                break;
            case ABS_S:
                if (!floats) goto slow;
                set_word(o.s, word(o.d) & 0x7FFFFFFF);
                count++;
                break;
            case MOV_S:
                if (!floats) goto slow;
                set_word(o.s, word(o.d));
                count++;
                break;
            case NEG_S:
                if (!floats) goto slow;
                set_word(o.s, word(o.d) ^ 0x80000000);
                count++;
                break;
            case TRUNC_W_S: {
                if (!floats) goto slow;
                const float v = single(o.d);
                if (!(v > -2147483648.0f && v < 2147483648.0f)) goto slow;
                set_word(o.s, (uint32_t)(int32_t)v);
                count++;
                break;
            }
            case CVT_D_S:
                if (!floats) goto slow;
                set_twofold(o.s, (double)single(o.d));
                count++;
                break;
            case COMPARE_S:
                if (!floats) goto slow;
                compare(single(o.d), single(o.t), o.raw);
                count++;
                break;
            case ADD_D:
                if (!floats) goto slow;
                set_twofold(o.s, twofold(o.d) + twofold(o.t));
                count += 2;
                break;
            case SUB_D:
                if (!floats) goto slow;
                set_twofold(o.s, twofold(o.d) - twofold(o.t));
                count += 2;
                break;
            case MUL_D:
                if (!floats) goto slow;
                set_twofold(o.s, twofold(o.d) * twofold(o.t));
                count += 2;
                break;
            case DIV_D:
                if (!floats) goto slow;
                set_twofold(o.s, twofold(o.d) / twofold(o.t));
                count += 29;
                break;
            case SQRT_D:
                if (!floats) goto slow;
                set_twofold(o.s, std::sqrt(twofold(o.d)));
                count += 29;
                break;
            case ABS_D:
                if (!floats) goto slow;
                set_wide(o.s, wide(o.d) & ~kSign);
                count += 2;
                break;
            case MOV_D:
                if (!floats) goto slow;
                set_wide(o.s, wide(o.d));
                count += 2;
                break;
            case NEG_D:
                if (!floats) goto slow;
                set_wide(o.s, wide(o.d) ^ kSign);
                count += 2;
                break;
            case TRUNC_W_D: {
                if (!floats) goto slow;
                const double v = twofold(o.d);
                if (!(v > -2147483648.0 && v < 2147483647.0)) goto slow;
                set_word(o.s, (uint32_t)(int32_t)v);
                count += 2;
                break;
            }
            case CVT_S_D:
                if (!floats) goto slow;
                set_single(o.s, (float)twofold(o.d));
                count += 2;
                break;
            case COMPARE_D:
                if (!floats) goto slow;
                compare(twofold(o.d), twofold(o.t), o.raw);
                count += 2;
                break;
            case CVT_S_W:
                if (!floats) goto slow;
                set_single(o.s, (float)(int32_t)word(o.d));
                break;
            case CVT_D_W:
                if (!floats) goto slow;
                set_twofold(o.s, (double)(int32_t)word(o.d));
                break;
            default: goto slow;
        }
        count++;
        slot = false;
        pc = next;
        next += 4;
        continue;

    likely:
        if (!taken) { // skips what comes after it
            count++;
            pc = next + 4;
            next = pc + 4;
            slot = false;
            continue;
        }
    branch:
        count++;
        slot = true;
        pc = next;
        next = taken ? pc + (uint32_t)o.im : pc + 4;
        if (o.im == -4 && taken && ram[(pc & kRamMask) >> 2] == 0 && count < m_io.soonest) count = m_io.soonest; // waits for something to happen
        continue;

    slow:
        leave();
        one();
        if (m_stop) return true;
        take();
        if (!inside(pc) || !inside(next)) return false;
    }
    leave();
    return true;
}

} // namespace partyboard::n64
