#include "signal.hpp"

#include "eight.hpp"

namespace partyboard::n64 {

namespace {
enum Kind : uint8_t {
    NOTHING, SLL, SRL, SRA, SLLV, SRLV, SRAV, JR, JALR, BREAK, ADD, SUB, AND, OR, XOR, NOR, SLT, SLTU,
    BLTZ, BGEZ, BLTZAL, BGEZAL, J, JAL, BEQ, BNE, BLEZ, BGTZ, ADDI, SLTI, SLTIU, ANDI, ORI, XORI, LUI,
    MFC0, MTC0, MFC2, CFC2, MTC2, CTC2, LB, LBU, LH, LHU, LW, SB, SH, SW,
    LOAD16, STORE16, LOADS, STORES, TRANSFER, // vectors: sixteen bytes at a border of 16, two to eight at an even place, and all others
    UNKNOWN,
    VECTOR = 128 // and what it is
};

inline uint32_t swap(uint32_t v) { return v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24; }
inline uint32_t word(const uint8_t *p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return swap(v);
}
} // namespace

uint32_t Signal::control(int i)
{
    if (i < 8) {
        if (i == 5 || i == 6) return 0;
        if (i == 7) {
            const uint32_t v = c.m_io.sp[7];
            c.m_io.sp[7] = 1;
            return v;
        }
        return c.m_io.sp[i];
    }
    return i == 11 ? 0x80 : c.m_io.dp[i - 8];
}

bool Signal::set_control(int i, uint32_t v)
{
    switch (i) {
        case 0: c.m_io.sp[0] = v & 0x1FF8; break;
        case 1: c.m_io.sp[1] = v & 0xFFFFF8; break;
        case 2:
        case 3:
            c.m_io.sp[i] = v;
            c.signal_dma(i == 3);
            break;
        case 4: {
            uint32_t &s = c.m_io.sp[4];
            if (v & 8) c.interrupt(Console::MI_SP, false);
            if (v & 16) c.interrupt(Console::MI_SP, true);
            for (int k = 0; k < 10; k++) {
                if (v >> (5 + 2 * k) & 1) s &= ~(0x20u << k);
                if (v >> (6 + 2 * k) & 1) s |= 0x20u << k;
            }
            return !(v & 2);
        }
        case 7: c.m_io.sp[7] = 0; break;
        default: break;
    }
    return true;
}

void Signal::read(Op &o, uint32_t raw, uint32_t at) const
{
    const uint32_t op = swap(raw);
    const int s = op >> 21 & 31, t = op >> 16 & 31, d = op >> 11 & 31, a = op >> 6 & 31;
    const auto to = [](int r) { return (uint8_t)(r == 0 ? 32 : r); };
    o = { raw, UNKNOWN, (uint8_t)s, (uint8_t)t, 0, (uint32_t)(int16_t)op, op };
    const uint32_t aim = (at + 4 + (o.im << 2)) & 0xFFC;
    const auto change = [&](Kind k) { o.kind = k, o.d = to(t); };
    const auto jump = [&](Kind k) { o.kind = k, o.im = aim; };
    switch (op >> 26) {
        case 0x00:
            o.d = to(d);
            o.im = (uint32_t)a;
            switch (op & 63) {
                case 0x00: o.kind = d == 0 ? NOTHING : SLL; break;
                case 0x02: o.kind = SRL; break;
                case 0x03: o.kind = SRA; break;
                case 0x04: o.kind = SLLV; break;
                case 0x06: o.kind = SRLV; break;
                case 0x07: o.kind = SRAV; break;
                case 0x08: o.kind = JR; break;
                case 0x09: o.kind = JALR; break;
                case 0x0D: o.kind = BREAK; break;
                case 0x20:
                case 0x21: o.kind = ADD; break;
                case 0x22:
                case 0x23: o.kind = SUB; break;
                case 0x24: o.kind = AND; break;
                case 0x25: o.kind = OR; break;
                case 0x26: o.kind = XOR; break;
                case 0x27: o.kind = NOR; break;
                case 0x2A: o.kind = SLT; break;
                case 0x2B: o.kind = SLTU; break;
                default: break;
            }
            break;
        case 0x01: jump(t & 0x10 ? t & 1 ? BGEZAL : BLTZAL : t & 1 ? BGEZ : BLTZ); break;
        case 0x02: o.kind = J, o.im = op << 2 & 0xFFC; break;
        case 0x03: o.kind = JAL, o.im = op << 2 & 0xFFC; break;
        case 0x04: jump(BEQ); break;
        case 0x05: jump(BNE); break;
        case 0x06: jump(BLEZ); break;
        case 0x07: jump(BGTZ); break;
        case 0x08:
        case 0x09: change(ADDI); break;
        case 0x0A: change(SLTI); break;
        case 0x0B: change(SLTIU); break;
        case 0x0C: change(ANDI), o.im = op & 0xFFFF; break;
        case 0x0D: change(ORI), o.im = op & 0xFFFF; break;
        case 0x0E: change(XORI), o.im = op & 0xFFFF; break;
        case 0x0F: change(LUI), o.im = op << 16; break;
        case 0x10: o.kind = s == 0 ? MFC0 : MTC0, o.d = to(t); break;
        case 0x12:
            if (s & 0x10) {
                o.kind = (uint8_t)(VECTOR + (op & 63));
                o.s = (uint8_t)d, o.d = (uint8_t)a, o.im = op >> 21 & 15;
                break;
            }
            o.d = to(t);
            if (s == 0) o.kind = MFC2;
            if (s == 2) o.kind = CFC2;
            if (s == 4) o.kind = MTC2;
            if (s == 6) o.kind = CTC2;
            break;
        case 0x20: change(LB); break;
        case 0x24: change(LBU); break;
        case 0x21: change(LH); break;
        case 0x25: change(LHU); break;
        case 0x23:
        case 0x27: change(LW); break;
        case 0x28: o.kind = SB; break;
        case 0x29: o.kind = SH; break;
        case 0x2B: o.kind = SW; break;
        case 0x32:
        case 0x3A: {
            const bool load = op >> 26 == 0x32;
            const int e = op >> 7 & 15;
            if (d > 7 && d != 11) break;
            o.kind = TRANSFER;
            o.im = (uint32_t)((int32_t)((op & 0x7F) << 25) >> 25) << (d <= 3 ? d : d == 6 || d == 7 ? 3 : 4);
            o.d = (uint8_t)e;
            if (d >= 1 && d <= 3 && e % 2 == 0 && e + (1 << d) <= 16) {
                o.kind = load ? LOADS : STORES;
                o.d = (uint8_t)(e / 2);
                o.s = (uint8_t)s;
                o.word = op;
                o.im = (uint32_t)((int32_t)((op & 0x7F) << 25) >> 25) << d;
                break;
            }
            if (d == 4 && e == 0) o.kind = load ? LOAD16 : STORE16;
            break;
        }
        default: break;
    }
}

bool Signal::run()
{
    uint32_t *const r = m_r;
    uint32_t pc = c.m_io.spPc & 0xFFC, next = (pc + 4) & 0xFFC;
    const uint8_t *const code = c.m_io.imem;
    uint8_t *const memory = c.m_io.dmem;
    Eight low = e_load(m_acc[0].e), middle = e_load(m_acc[1].e), high = e_load(m_acc[2].e);
    Eight carry = e_mask(m_carry), other = e_mask(m_not), less = e_mask(m_less), clip = e_mask(m_clip), extra = e_mask(m_extra);
    const auto done = [&](bool well, uint32_t unknown) {
        e_store(m_acc[0].e, low), e_store(m_acc[1].e, middle), e_store(m_acc[2].e, high);
        m_carry = e_bits(carry), m_not = e_bits(other), m_less = e_bits(less), m_clip = e_bits(clip), m_extra = e_bits(extra);
        if (well) c.m_io.spPc = pc;
        else m_unknown = unknown;
        return well;
    };
    // The accumulator has 48 bits for each number: plus one that consists of three parts
    const auto more = [&](Eight l, Eight m, Eight h) {
        const Eight c0 = e_carry(low, l);
        low = e_add(low, l);
        const Eight c1 = e_carry(middle, m);
        middle = e_add(middle, m);
        const Eight c2 = e_and(c0, e_same(middle, e_all(-1)));
        middle = e_sub(middle, c0);
        high = e_sub(e_sub(e_add(high, h), c1), c2);
    };
    const auto twice = [&](Eight a, Eight b, Eight &l, Eight &m, Eight &h) { // a * b * 2
        const Eight pl = e_low(a, b), ph = e_high(a, b);
        l = e_twice(pl);
        m = e_or(e_twice(ph), e_top(pl));
        h = e_sign(ph);
    };
    const auto unsigned_fit = [&] { // 0 for what is less than that, all bits for what is more than 0x7FFF
        return e_without(e_or(middle, e_or(e_more(high, e_zero()), e_sign(middle))), e_sign(high));
    };
    const auto low_fit = [&] { // the lowest part, if the rest of it fits
        return e_choose(e_same(high, e_sign(middle)), low, e_not(e_sign(high)));
    };

    for (int steps = 0; steps < 20000000; steps++) {
        Op &o = m_ops[pc >> 2];
        uint32_t raw;
        std::memcpy(&raw, code + pc, 4);
        if (o.raw != raw) read(o, raw, pc);
        const uint32_t here = pc;
        pc = next;
        next = (next + 4) & 0xFFC;
        if (o.kind < VECTOR) {
            const uint32_t at = r[o.s] + o.im, a = at & 0xFFF;
            switch (o.kind) {
                case NOTHING: break;
                case SLL: r[o.d] = r[o.t] << o.im; break;
                case SRL: r[o.d] = r[o.t] >> o.im; break;
                case SRA: r[o.d] = (uint32_t)((int32_t)r[o.t] >> o.im); break;
                case SLLV: r[o.d] = r[o.t] << (r[o.s] & 31); break;
                case SRLV: r[o.d] = r[o.t] >> (r[o.s] & 31); break;
                case SRAV: r[o.d] = (uint32_t)((int32_t)r[o.t] >> (r[o.s] & 31)); break;
                case JR: next = r[o.s] & 0xFFC; break;
                case JALR: {
                    const uint32_t to = r[o.s];
                    r[o.d] = (here + 8) & 0xFFC;
                    next = to & 0xFFC;
                    break;
                }
                case BREAK: return done(true, 0);
                case ADD: r[o.d] = r[o.s] + r[o.t]; break;
                case SUB: r[o.d] = r[o.s] - r[o.t]; break;
                case AND: r[o.d] = r[o.s] & r[o.t]; break;
                case OR: r[o.d] = r[o.s] | r[o.t]; break;
                case XOR: r[o.d] = r[o.s] ^ r[o.t]; break;
                case NOR: r[o.d] = ~(r[o.s] | r[o.t]); break;
                case SLT: r[o.d] = (int32_t)r[o.s] < (int32_t)r[o.t]; break;
                case SLTU: r[o.d] = r[o.s] < r[o.t]; break;
                case BLTZ: if ((int32_t)r[o.s] < 0) next = o.im; break;
                case BGEZ: if ((int32_t)r[o.s] >= 0) next = o.im; break;
                case BLTZAL:
                case BGEZAL: {
                    const bool is = (int32_t)r[o.s] < 0;
                    r[31] = (here + 8) & 0xFFC;
                    if (is == (o.kind == BLTZAL)) next = o.im;
                    break;
                }
                case JAL: r[31] = (here + 8) & 0xFFC; [[fallthrough]];
                case J: next = o.im; break;
                case BEQ: if (r[o.s] == r[o.t]) next = o.im; break;
                case BNE: if (r[o.s] != r[o.t]) next = o.im; break;
                case BLEZ: if ((int32_t)r[o.s] <= 0) next = o.im; break;
                case BGTZ: if ((int32_t)r[o.s] > 0) next = o.im; break;
                case ADDI: r[o.d] = at; break;
                case SLTI: r[o.d] = (int32_t)r[o.s] < (int32_t)o.im; break;
                case SLTIU: r[o.d] = r[o.s] < o.im; break;
                case ANDI: r[o.d] = r[o.s] & o.im; break;
                case ORI: r[o.d] = r[o.s] | o.im; break;
                case XORI: r[o.d] = r[o.s] ^ o.im; break;
                case LUI: r[o.d] = o.im; break;
                case MFC0: r[o.d] = control((int)(o.word >> 11 & 31)); break;
                case MTC0:
                    if (!set_control((int)(o.word >> 11 & 31), r[o.t])) return done(true, 0);
                    break;
                case MFC2: {
                    const int v = o.word >> 11 & 31, e = o.word >> 7 & 15;
                    r[o.d] = (uint32_t)(int16_t)(get(v, e) << 8 | get(v, e + 1));
                    break;
                }
                case CFC2:
                    switch (o.word >> 11 & 3) {
                        case 0: r[o.d] = (uint32_t)(int16_t)(e_bits(other) << 8 | e_bits(carry)); break;
                        case 1: r[o.d] = (uint32_t)(int16_t)(e_bits(clip) << 8 | e_bits(less)); break;
                        default: r[o.d] = e_bits(extra); break;
                    }
                    break;
                case MTC2: {
                    const int v = o.word >> 11 & 31, e = o.word >> 7 & 15;
                    put(v, e, (uint8_t)(r[o.t] >> 8));
                    if (e != 15) put(v, e + 1, (uint8_t)r[o.t]);
                    break;
                }
                case CTC2: {
                    const uint32_t v = r[o.t];
                    switch (o.word >> 11 & 3) {
                        case 0: other = e_mask((uint8_t)(v >> 8)), carry = e_mask((uint8_t)v); break;
                        case 1: clip = e_mask((uint8_t)(v >> 8)), less = e_mask((uint8_t)v); break;
                        default: extra = e_mask((uint8_t)v); break;
                    }
                    break;
                }
                case LB: r[o.d] = (uint32_t)(int8_t)memory[a]; break;
                case LBU: r[o.d] = memory[a]; break;
                case LH: r[o.d] = (uint32_t)(int16_t)(memory[a] << 8 | byte(at + 1)); break;
                case LHU: r[o.d] = (uint32_t)(memory[a] << 8 | byte(at + 1)); break;
                case LW:
                    if (a <= 0xFFC) r[o.d] = word(memory + a);
                    else r[o.d] = (uint32_t)byte(at) << 24 | (uint32_t)byte(at + 1) << 16 | (uint32_t)byte(at + 2) << 8 | byte(at + 3);
                    break;
                case SB: memory[a] = (uint8_t)r[o.t]; break;
                case SH:
                    memory[a] = (uint8_t)(r[o.t] >> 8);
                    byte(at + 1) = (uint8_t)r[o.t];
                    break;
                case SW:
                    for (uint32_t k = 0; k < 4; k++) byte(at + k) = (uint8_t)(r[o.t] >> (24 - 8 * k));
                    break;
                case LOAD16:
                    if ((a & 15) == 0) e_store(m_v[o.t].e, e_bytes(memory + a));
                    else if ((a & 1) == 0) { // up to the next border
                        for (uint32_t k = 0; k < 16 - (a & 15); k += 2) m_v[o.t].e[k / 2] = (int16_t)(memory[a + k] << 8 | memory[a + k + 1]);
                    }
                    else transfer(o);
                    break;
                case STORE16:
                    if ((a & 15) == 0) e_put_bytes(memory + a, e_load(m_v[o.t].e));
                    else transfer(o);
                    break;
                case LOADS: {
                    const uint32_t n = 1u << (o.word >> 11 & 3);
                    if (a + n > 4096) transfer(o);
                    else {
                        for (uint32_t k = 0; k < n; k += 2) m_v[o.t].e[o.d + k / 2] = (int16_t)(memory[a + k] << 8 | memory[a + k + 1]);
                    }
                    break;
                }
                case STORES: {
                    const uint32_t n = 1u << (o.word >> 11 & 3);
                    if (a + n > 4096) transfer(o);
                    else {
                        for (uint32_t k = 0; k < n; k += 2) {
                            const uint16_t v = (uint16_t)m_v[o.t].e[o.d + k / 2];
                            memory[a + k] = (uint8_t)(v >> 8), memory[a + k + 1] = (uint8_t)v;
                        }
                    }
                    break;
                }
                case TRANSFER: transfer(o); break;
                default: return done(false, o.word);
            }
            continue;
        }

        const Eight s = e_load(m_v[o.s].e), t = e_spread(e_load(m_v[o.t].e), (int)o.im);
        Eight v;
        switch (o.kind - VECTOR) {
            case 0x00: // vmulf
            case 0x01: { // vmulu
                Eight l, m, h;
                twice(s, t, l, m, h);
                const Eight c0 = e_sign(l); // and half a one
                low = e_xor(l, e_all(-32768));
                high = e_sub(h, e_and(c0, e_same(m, e_all(-1))));
                middle = e_sub(m, c0);
                v = o.kind == VECTOR ? e_fit(middle, high) : unsigned_fit();
                break;
            }
            case 0x04: // vmudl
                v = low = e_highu(s, t);
                middle = high = e_zero();
                break;
            case 0x05: // vmudm
                low = e_low(s, t);
                v = middle = e_high_mixed(s, t);
                high = e_sign(middle);
                break;
            case 0x06: // vmudn
                v = low = e_low(s, t);
                middle = e_high_mixed(t, s);
                high = e_sign(middle);
                break;
            case 0x07: // vmudh
                low = e_zero();
                middle = e_low(s, t);
                high = e_high(s, t);
                v = e_fit(middle, high);
                break;
            case 0x08: // vmacf
            case 0x09: { // vmacu
                Eight l, m, h;
                twice(s, t, l, m, h);
                more(l, m, h);
                v = o.kind == VECTOR + 8 ? e_fit(middle, high) : unsigned_fit();
                break;
            }
            case 0x0C: // vmadl
                more(e_highu(s, t), e_zero(), e_zero());
                v = low_fit();
                break;
            case 0x0D: { // vmadm
                const Eight m = e_high_mixed(s, t);
                more(e_low(s, t), m, e_sign(m));
                v = e_fit(middle, high);
                break;
            }
            case 0x0E: { // vmadn
                const Eight m = e_high_mixed(t, s);
                more(e_low(s, t), m, e_sign(m));
                v = low_fit();
                break;
            }
            case 0x0F: // vmadh
                more(e_zero(), e_low(s, t), e_high(s, t));
                v = e_fit(middle, high);
                break;
            case 0x10: // vadd
                low = e_sub(e_add(s, t), carry);
                v = e_adds(e_subs(e_min(s, t), carry), e_max(s, t));
                carry = other = e_zero();
                break;
            case 0x11: { // vsub
                const Eight a = e_sub(t, carry), b = e_subs(t, carry); // one more to take away, if that is still a number
                low = e_sub(s, a);
                v = e_adds(e_subs(s, b), e_more(b, a));
                carry = other = e_zero();
                break;
            }
            case 0x13: { // vabs
                const Eight sign = e_sign(s), x = e_without(e_xor(t, sign), e_same(s, e_zero()));
                low = e_sub(x, sign);
                v = e_subs(x, sign);
                break;
            }
            case 0x14: // vaddc
                carry = e_carry(s, t);
                other = e_zero();
                v = low = e_add(s, t);
                break;
            case 0x15: // vsubc
                carry = e_not(e_least(s, t));
                other = e_not(e_same(s, t));
                v = low = e_sub(s, t);
                break;
            case 0x1D: // vsar
                v = o.im == 8 ? high : o.im == 9 ? middle : o.im == 10 ? low : e_zero();
                break;
            case 0x20: // vlt
                less = e_or(e_more(t, s), e_and(e_same(s, t), e_and(carry, other)));
                v = low = e_choose(less, s, t);
                clip = carry = other = e_zero();
                break;
            case 0x21: // veq
                less = e_without(e_same(s, t), other);
                v = low = e_choose(less, s, t);
                clip = carry = other = e_zero();
                break;
            case 0x22: // vne
                less = e_or(e_not(e_same(s, t)), other);
                v = low = e_choose(less, s, t);
                clip = carry = other = e_zero();
                break;
            case 0x23: // vge
                less = e_or(e_more(s, t), e_without(e_same(s, t), e_and(carry, other)));
                v = low = e_choose(less, s, t);
                clip = carry = other = e_zero();
                break;
            case 0x24: { // vcl
                const Eight zero = e_same(e_add(s, t), e_zero()), over = e_carry(s, t);
                const Eight le = e_choose(extra, e_or(zero, e_not(over)), e_without(zero, over));
                less = e_choose(e_without(carry, other), le, less);
                clip = e_choose(e_or(carry, other), clip, e_least(s, t));
                v = low = e_choose(carry, e_choose(less, e_sub(e_zero(), t), s), e_choose(clip, t, s));
                carry = other = extra = e_zero();
                break;
            }
            case 0x25: { // vch
                const Eight apart = e_sign(e_xor(s, t)), sum = e_add(s, t), below = e_sign(t);
                const Eight le = e_not(e_more(sum, e_zero())), ge = e_not(e_more(t, s));
                carry = apart;
                extra = e_and(apart, e_same(sum, e_all(-1)));
                other = e_choose(apart, e_without(e_not(e_same(sum, e_zero())), extra), e_not(e_same(s, t)));
                less = e_choose(apart, le, below);
                clip = e_choose(apart, below, ge);
                v = low = e_choose(apart, e_choose(le, e_sub(e_zero(), t), s), e_choose(ge, t, s));
                break;
            }
            case 0x26: { // vcr
                const Eight apart = e_sign(e_xor(s, t)), below = e_sign(t);
                const Eight le = e_sign(e_add(s, t)), ge = e_not(e_more(t, s));
                less = e_choose(apart, le, below);
                clip = e_choose(apart, below, ge);
                v = low = e_choose(apart, e_choose(le, e_not(t), s), e_choose(ge, t, s));
                carry = other = extra = e_zero();
                break;
            }
            case 0x27: // vmrg
                v = low = e_choose(less, s, t);
                carry = other = e_zero();
                break;
            case 0x28: v = low = e_and(s, t); break;
            case 0x29: v = low = e_not(e_and(s, t)); break;
            case 0x2A: v = low = e_or(s, t); break;
            case 0x2B: v = low = e_not(e_or(s, t)); break;
            case 0x2C: v = low = e_xor(s, t); break;
            case 0x2D: v = low = e_not(e_xor(s, t)); break;
            case 0x33: { // vmov
                alignas(16) int16_t from[8];
                e_store(from, t);
                low = t;
                m_v[o.d].e[o.s & 7] = from[o.s & 7];
                continue;
            }
            case 0x37: continue;
            default: return done(false, o.word);
        }
        e_store(m_v[o.d].e, v);
    }
    m_unknown = 0xFFFFFFFF; // it never ends
    return false;
}

// Between a vector and its memory, in all the ways that there are. Those that are common have a shorter way in run().
void Signal::transfer(const Op &o)
{
    const uint32_t op = o.word;
    const bool load = op >> 26 == 0x32;
    const int v = op >> 16 & 31, e = op >> 7 & 15, kind = op >> 11 & 31;
    const int32_t offset = (int32_t)((op & 0x7F) << 25) >> 25;
    const uint32_t base = m_r[op >> 21 & 31];
    switch (kind) {
        case 0:
        case 1:
        case 2:
        case 3: { // 1, 2, 4 or 8 bytes
            const int n = 1 << kind;
            const uint32_t a = base + (uint32_t)(offset * n);
            for (int i = 0; i < n; i++) {
                if (load) {
                    if (e + i < 16) put(v, e + i, byte(a + (uint32_t)i));
                }
                else byte(a + (uint32_t)i) = get(v, e + i);
            }
            return;
        }
        case 4: { // up to the next border of 16
            const uint32_t a = base + (uint32_t)(offset * 16);
            for (int i = 0; i < 16 - (int)(a & 15); i++) {
                if (load) {
                    if (e + i < 16) put(v, e + i, byte(a + (uint32_t)i));
                }
                else byte(a + (uint32_t)i) = get(v, e + i);
            }
            return;
        }
        case 5: { // what comes before it
            const uint32_t a = base + (uint32_t)(offset * 16);
            const int n = (int)(a & 15);
            for (int i = 0; i < n; i++) {
                if (load) {
                    if (16 - n + i + e < 16) put(v, 16 - n + i + e, byte((a & ~15u) + (uint32_t)i));
                }
                else byte((a & ~15u) + (uint32_t)i) = get(v, 16 - n + i + e);
            }
            return;
        }
        case 6:
        case 7: { // eight bytes to eight elements
            const uint32_t a = base + (uint32_t)(offset * 8);
            const int shift = kind == 6 ? 8 : 7;
            for (int i = 0; i < 8; i++) {
                if (load) m_v[v].e[i] = (int16_t)(byte((a & ~7u) + (uint32_t)((((int)(a & 7) - e + i) & 15))) << shift);
                else {
                    const int k = (e + i) & 15;
                    const uint16_t x = (uint16_t)m_v[v].e[k & 7];
                    byte(a + (uint32_t)i) = (uint8_t)(x >> ((k < 8) == (kind == 6) ? 8 : 7));
                }
            }
            return;
        }
        case 11: { // one element of each of eight vectors
            const uint32_t a = base + (uint32_t)(offset * 16);
            const uint32_t from = a & ~7u;
            for (int i = 0; i < 8; i++) {
                const int reg = (v & ~7) | ((e / 2 + i) & 7);
                if (load) {
                    const uint32_t q = from + ((uint32_t)(e + (int)(a & 8) + 2 * i) & 15);
                    m_v[reg].e[i] = (int16_t)(byte(q) << 8 | byte(q + 1));
                }
                else {
                    const uint32_t q = from + ((uint32_t)((int)(a & 7) + 2 * i) & 15);
                    byte(q) = (uint8_t)((uint16_t)m_v[reg].e[i] >> 8);
                    byte(q + 1) = (uint8_t)m_v[reg].e[i];
                }
            }
            return;
        }
        default: return;
    }
}

} // namespace partyboard::n64
