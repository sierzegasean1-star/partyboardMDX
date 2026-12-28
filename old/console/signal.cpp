#include "signal.hpp"

#include <algorithm>

namespace partyboard::n64 {

namespace {
inline int64_t wide(int64_t v) { return (int64_t)((uint64_t)v << 16) >> 16; } // 48 bits
inline int16_t clamp16(int64_t v) { return (int16_t)std::clamp<int64_t>(v, -32768, 32767); }
inline int16_t clamp_low(int64_t acc) // the lowest part, if the rest of it fits
{
    const int64_t high = acc >> 16;
    if (high < -32768) return 0;
    if (high > 32767) return -1;
    return (int16_t)acc;
}
} // namespace

Signal::Vector Signal::spread(const Vector &v, int e)
{
    Vector r;
    for (int i = 0; i < 8; i++) {
        const int from = e < 2 ? i : e < 4 ? (i & 6) | (e & 1) : e < 8 ? (i & 4) | (e & 3) : e & 7;
        r.e[i] = v.e[from];
    }
    return r;
}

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

bool Signal::run()
{
    uint32_t *r = m_r;
    uint32_t pc = c.m_io.spPc & 0xFFC, next = (pc + 4) & 0xFFC;
    const uint8_t *imem = c.m_io.imem;
    for (int steps = 0; steps < 20000000; steps++) {
        const uint32_t op = be32(imem + pc);
        const int s = op >> 21 & 31, t = op >> 16 & 31, d = op >> 11 & 31, a = op >> 6 & 31;
        const uint32_t im = (uint32_t)(int16_t)op, at = r[s] + im;
        const auto jump = [&](uint32_t to) { return to & 0xFFC; };
        const uint32_t here = pc, aim = jump(pc + 4 + (im << 2));
        pc = next;
        next = (next + 4) & 0xFFC;
        switch (op >> 26) {
            case 0x00:
                switch (op & 63) {
                    case 0x00: r[d] = r[t] << a; break;
                    case 0x02: r[d] = r[t] >> a; break;
                    case 0x03: r[d] = (uint32_t)((int32_t)r[t] >> a); break;
                    case 0x04: r[d] = r[t] << (r[s] & 31); break;
                    case 0x06: r[d] = r[t] >> (r[s] & 31); break;
                    case 0x07: r[d] = (uint32_t)((int32_t)r[t] >> (r[s] & 31)); break;
                    case 0x09: {
                        const uint32_t to = r[s];
                        r[d] = (here + 8) & 0xFFC;
                        next = jump(to);
                        break;
                    }
                    case 0x08: next = jump(r[s]); break;
                    case 0x0D:
                        c.m_io.spPc = pc;
                        return true;
                    case 0x20:
                    case 0x21: r[d] = r[s] + r[t]; break;
                    case 0x22:
                    case 0x23: r[d] = r[s] - r[t]; break;
                    case 0x24: r[d] = r[s] & r[t]; break;
                    case 0x25: r[d] = r[s] | r[t]; break;
                    case 0x26: r[d] = r[s] ^ r[t]; break;
                    case 0x27: r[d] = ~(r[s] | r[t]); break;
                    case 0x2A: r[d] = (int32_t)r[s] < (int32_t)r[t]; break;
                    case 0x2B: r[d] = r[s] < r[t]; break;
                    default: m_unknown = op; return false;
                }
                break;
            case 0x01: {
                const bool less = (int32_t)r[s] < 0;
                if (t & 0x10) r[31] = (here + 8) & 0xFFC;
                if (less != ((t & 1) != 0)) next = aim;
                break;
            }
            case 0x03: r[31] = (here + 8) & 0xFFC; [[fallthrough]];
            case 0x02: next = jump(op << 2); break;
            case 0x04: if (r[s] == r[t]) next = aim; break;
            case 0x05: if (r[s] != r[t]) next = aim; break;
            case 0x06: if ((int32_t)r[s] <= 0) next = aim; break;
            case 0x07: if ((int32_t)r[s] > 0) next = aim; break;
            case 0x08:
            case 0x09: r[t] = at; break;
            case 0x0A: r[t] = (int32_t)r[s] < (int32_t)im; break;
            case 0x0B: r[t] = r[s] < im; break;
            case 0x0C: r[t] = r[s] & (op & 0xFFFF); break;
            case 0x0D: r[t] = r[s] | (op & 0xFFFF); break;
            case 0x0E: r[t] = r[s] ^ (op & 0xFFFF); break;
            case 0x0F: r[t] = op << 16; break;
            case 0x10:
                if (s == 0) r[t] = control(d);
                else if (!set_control(d, r[t])) {
                    c.m_io.spPc = pc;
                    return true;
                }
                break;
            case 0x12:
                if (s & 0x10) {
                    vector(op);
                    if (m_unknown) return false;
                    break;
                }
                switch (s) {
                    case 0: r[t] = (uint32_t)(int16_t)(get(d, op >> 7 & 15) << 8 | get(d, (op >> 7 & 15) + 1)); break;
                    case 2:
                        switch (d & 3) {
                            case 0: r[t] = (uint32_t)(int16_t)(m_not << 8 | m_carry); break;
                            case 1: r[t] = (uint32_t)(int16_t)(m_clip << 8 | m_less); break;
                            default: r[t] = m_extra; break;
                        }
                        break;
                    case 4:
                        put(d, op >> 7 & 15, (uint8_t)(r[t] >> 8));
                        if ((op >> 7 & 15) != 15) put(d, (op >> 7 & 15) + 1, (uint8_t)r[t]);
                        break;
                    case 6:
                        switch (d & 3) {
                            case 0: m_not = (uint8_t)(r[t] >> 8), m_carry = (uint8_t)r[t]; break;
                            case 1: m_clip = (uint8_t)(r[t] >> 8), m_less = (uint8_t)r[t]; break;
                            default: m_extra = (uint8_t)r[t]; break;
                        }
                        break;
                    default: m_unknown = op; return false;
                }
                break;
            case 0x20: r[t] = (uint32_t)(int8_t)byte(at); break;
            case 0x24: r[t] = byte(at); break;
            case 0x21: r[t] = (uint32_t)(int16_t)(byte(at) << 8 | byte(at + 1)); break;
            case 0x25: r[t] = (uint32_t)(byte(at) << 8 | byte(at + 1)); break;
            case 0x23:
            case 0x27: r[t] = (uint32_t)byte(at) << 24 | (uint32_t)byte(at + 1) << 16 | (uint32_t)byte(at + 2) << 8 | byte(at + 3); break;
            case 0x28: byte(at) = (uint8_t)r[t]; break;
            case 0x29:
                byte(at) = (uint8_t)(r[t] >> 8);
                byte(at + 1) = (uint8_t)r[t];
                break;
            case 0x2B:
                for (uint32_t k = 0; k < 4; k++) byte(at + k) = (uint8_t)(r[t] >> (24 - 8 * k));
                break;
            case 0x32:
            case 0x3A:
                if (!transfer(op)) {
                    m_unknown = op;
                    return false;
                }
                break;
            default: m_unknown = op; return false;
        }
        r[0] = 0;
    }
    m_unknown = 0xFFFFFFFF; // it never ends
    return false;
}

bool Signal::transfer(uint32_t op)
{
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
            return true;
        }
        case 4: { // up to the next border of 16
            const uint32_t a = base + (uint32_t)(offset * 16);
            for (int i = 0; i < 16 - (int)(a & 15); i++) {
                if (load) {
                    if (e + i < 16) put(v, e + i, byte(a + (uint32_t)i));
                }
                else byte(a + (uint32_t)i) = get(v, e + i);
            }
            return true;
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
            return true;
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
            return true;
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
            return true;
        }
        default: return false;
    }
}

void Signal::vector(uint32_t op)
{
    const int d = op >> 6 & 31;
    const Vector s = m_v[op >> 11 & 31], t = spread(m_v[op >> 16 & 31], op >> 21 & 15);
    Vector r = m_v[d];
    const auto each = [&](auto f) {
        for (int i = 0; i < 8; i++) f(i, s.e[i], t.e[i]);
    };
    const auto low = [&](int i, int64_t v) { m_acc[i] = (m_acc[i] & ~0xFFFFll) | (v & 0xFFFF); };
    const auto bit = [](uint8_t m, int i) { return m >> i & 1; };
    switch (op & 63) {
        case 0x00: // vmulf
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = a * b * 2 + 0x8000;
                r.e[i] = clamp16(m_acc[i] >> 16);
            });
            break;
        case 0x01: // vmulu
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = a * b * 2 + 0x8000;
                const int64_t v = m_acc[i] >> 16;
                r.e[i] = (int16_t)(v < 0 ? 0 : v > 32767 ? 0xFFFF : v);
            });
            break;
        case 0x04: // vmudl
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = (int64_t)((uint32_t)(uint16_t)a * (uint32_t)(uint16_t)b >> 16);
                r.e[i] = (int16_t)m_acc[i];
            });
            break;
        case 0x05: // vmudm
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = a * (uint16_t)b;
                r.e[i] = (int16_t)(m_acc[i] >> 16);
            });
            break;
        case 0x06: // vmudn
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = (int64_t)(uint16_t)a * b;
                r.e[i] = (int16_t)m_acc[i];
            });
            break;
        case 0x07: // vmudh
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = (a * b) * 65536;
                r.e[i] = clamp16(m_acc[i] >> 16);
            });
            break;
        case 0x08: // vmacf
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + a * b * 2);
                r.e[i] = clamp16(m_acc[i] >> 16);
            });
            break;
        case 0x09: // vmacu
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + a * b * 2);
                const int64_t v = m_acc[i] >> 16;
                r.e[i] = (int16_t)(v < 0 ? 0 : v > 32767 ? 0xFFFF : v);
            });
            break;
        case 0x0C: // vmadl
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + (int64_t)((uint32_t)(uint16_t)a * (uint32_t)(uint16_t)b >> 16));
                r.e[i] = clamp_low(m_acc[i]);
            });
            break;
        case 0x0D: // vmadm
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + a * (uint16_t)b);
                r.e[i] = clamp16(m_acc[i] >> 16);
            });
            break;
        case 0x0E: // vmadn
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + (int64_t)(uint16_t)a * b);
                r.e[i] = clamp_low(m_acc[i]);
            });
            break;
        case 0x0F: // vmadh
            each([&](int i, int64_t a, int64_t b) {
                m_acc[i] = wide(m_acc[i] + a * b * 65536);
                r.e[i] = clamp16(m_acc[i] >> 16);
            });
            break;
        case 0x10: // vadd
            each([&](int i, int32_t a, int32_t b) {
                const int32_t v = a + b + bit(m_carry, i);
                low(i, v);
                r.e[i] = clamp16(v);
            });
            m_carry = m_not = 0;
            break;
        case 0x11: // vsub
            each([&](int i, int32_t a, int32_t b) {
                const int32_t v = a - b - bit(m_carry, i);
                low(i, v);
                r.e[i] = clamp16(v);
            });
            m_carry = m_not = 0;
            break;
        case 0x13: // vabs
            each([&](int i, int32_t a, int32_t b) {
                const int32_t v = a < 0 ? -b : a > 0 ? b : 0;
                low(i, v);
                r.e[i] = clamp16(v);
            });
            break;
        case 0x14: // vaddc
            m_not = 0;
            {
                uint8_t carry = 0;
                each([&](int i, int32_t a, int32_t b) {
                    const uint32_t v = (uint32_t)(uint16_t)a + (uint16_t)b;
                    low(i, v);
                    r.e[i] = (int16_t)v;
                    carry |= (uint8_t)((v >> 16 & 1) << i);
                });
                m_carry = carry;
            }
            break;
        case 0x15: // vsubc
        {
            uint8_t carry = 0, not_ = 0;
            each([&](int i, int32_t a, int32_t b) {
                const int32_t v = (int32_t)(uint16_t)a - (uint16_t)b;
                low(i, v);
                r.e[i] = (int16_t)v;
                carry |= (uint8_t)((v < 0) << i);
                not_ |= (uint8_t)((v != 0) << i);
            });
            m_carry = carry;
            m_not = not_;
            break;
        }
        case 0x1D: { // vsar
            const int e = op >> 21 & 15;
            for (int i = 0; i < 8; i++) r.e[i] = (int16_t)(e == 8 ? m_acc[i] >> 32 : e == 9 ? m_acc[i] >> 16 : e == 10 ? m_acc[i] : 0);
            break;
        }
        case 0x20: // vlt
        case 0x21: // veq
        case 0x22: // vne
        case 0x23: { // vge
            uint8_t less = 0;
            each([&](int i, int32_t a, int32_t b) {
                const bool both = bit(m_carry, i) && bit(m_not, i);
                bool is = false;
                switch (op & 63) {
                    case 0x20: is = a < b || (a == b && both); break;
                    case 0x21: is = a == b && !bit(m_not, i); break;
                    case 0x22: is = a != b || bit(m_not, i); break;
                    default: is = a > b || (a == b && !both); break;
                }
                r.e[i] = (int16_t)(is ? a : b);
                low(i, r.e[i]);
                less |= (uint8_t)(is << i);
            });
            m_less = less;
            m_clip = m_carry = m_not = 0;
            break;
        }
        case 0x24: { // vcl
            uint8_t less = m_less, clip = m_clip;
            each([&](int i, int32_t a, int32_t b) {
                if (bit(m_carry, i)) {
                    if (!bit(m_not, i)) {
                        const uint32_t sum = (uint32_t)(uint16_t)a + (uint16_t)b;
                        const bool zero = (sum & 0xFFFF) == 0, over = sum > 0xFFFF;
                        const bool le = bit(m_extra, i) ? zero || !over : zero && !over;
                        less = (uint8_t)((less & ~(1 << i)) | le << i);
                    }
                    r.e[i] = (int16_t)(bit(less, i) ? -b : a);
                }
                else {
                    if (!bit(m_not, i)) clip = (uint8_t)((clip & ~(1 << i)) | ((uint16_t)a >= (uint16_t)b) << i);
                    r.e[i] = (int16_t)(bit(clip, i) ? b : a);
                }
                low(i, r.e[i]);
            });
            m_less = less;
            m_clip = clip;
            m_carry = m_not = m_extra = 0;
            break;
        }
        case 0x25: { // vch
            uint8_t less = 0, clip = 0, carry = 0, not_ = 0, extra = 0;
            each([&](int i, int32_t a, int32_t b) {
                if ((a ^ b) < 0) {
                    carry |= (uint8_t)(1 << i);
                    clip |= (uint8_t)((b < 0) << i);
                    less |= (uint8_t)((a + b <= 0) << i);
                    extra |= (uint8_t)((a + b == -1) << i);
                    not_ |= (uint8_t)((a + b != 0 && a != ~b) << i);
                    r.e[i] = (int16_t)(a + b <= 0 ? -b : a);
                }
                else {
                    less |= (uint8_t)((b < 0) << i);
                    clip |= (uint8_t)((a - b >= 0) << i);
                    not_ |= (uint8_t)((a - b != 0 && a != ~b) << i);
                    r.e[i] = (int16_t)(a - b >= 0 ? b : a);
                }
                low(i, r.e[i]);
            });
            m_less = less, m_clip = clip, m_carry = carry, m_not = not_, m_extra = extra;
            break;
        }
        case 0x26: { // vcr
            uint8_t less = 0, clip = 0;
            each([&](int i, int32_t a, int32_t b) {
                if ((a ^ b) < 0) {
                    clip |= (uint8_t)((b < 0) << i);
                    less |= (uint8_t)((a + b + 1 <= 0) << i);
                    r.e[i] = (int16_t)(a + b + 1 <= 0 ? ~b : a);
                }
                else {
                    less |= (uint8_t)((b < 0) << i);
                    clip |= (uint8_t)((a - b >= 0) << i);
                    r.e[i] = (int16_t)(a - b >= 0 ? b : a);
                }
                low(i, r.e[i]);
            });
            m_less = less, m_clip = clip, m_carry = m_not = m_extra = 0;
            break;
        }
        case 0x27: // vmrg
            each([&](int i, int32_t a, int32_t b) {
                r.e[i] = (int16_t)(bit(m_less, i) ? a : b);
                low(i, r.e[i]);
            });
            m_carry = m_not = 0;
            break;
        case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D:
            each([&](int i, int32_t a, int32_t b) {
                const int kind = op & 63;
                const int32_t v = kind < 0x2A ? a & b : kind < 0x2C ? a | b : a ^ b;
                r.e[i] = (int16_t)(kind & 1 ? ~v : v);
                low(i, r.e[i]);
            });
            break;
        case 0x33: // vmov
            each([&](int i, int32_t, int32_t b) { low(i, b); });
            r.e[op >> 11 & 7] = t.e[op >> 11 & 7];
            break;
        case 0x37: return;
        default: m_unknown = op; return;
    }
    m_v[d] = r;
}

} // namespace partyboard::n64
