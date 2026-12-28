// The processor: what one instruction does.
#include "console.hpp"

#include <bit>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

namespace partyboard::n64 {

namespace {
inline int64_t sx(uint32_t v) { return (int32_t)v; }
inline int rs(uint32_t op) { return op >> 21 & 31; }
inline int rt(uint32_t op) { return op >> 16 & 31; }
inline int rd(uint32_t op) { return op >> 11 & 31; }
inline int sa(uint32_t op) { return op >> 6 & 31; }
inline int32_t im(uint32_t op) { return (int16_t)op; }

enum { C0_COUNT = 9, C0_COMPARE = 11, C0_STATUS = 12, C0_CAUSE = 13, C0_EPC = 14, C0_ERROR = 30 };

void multiply(uint64_t a, uint64_t b, uint64_t &hi, uint64_t &lo)
{
    const uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
    const uint64_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    const uint64_t mid = (ll >> 32) + (uint32_t)lh + (uint32_t)hl;
    lo = mid << 32 | (uint32_t)ll;
    hi = hh + (lh >> 32) + (hl >> 32) + (mid >> 32);
}

template <typename T> int64_t whole(T v, int mode, bool wide) // 0 nearest, 1 to zero, 2 up, 3 down
{
    if (std::isnan(v)) return wide ? std::numeric_limits<int64_t>::max() : std::numeric_limits<int32_t>::max();
    switch (mode) {
        case 0: {
            const T down = std::floor(v), part = v - down;
            v = part > (T)0.5 || (part == (T)0.5 && std::fmod(down, (T)2) != 0) ? down + 1 : down;
            break;
        }
        case 1: v = std::trunc(v); break;
        case 2: v = std::ceil(v); break;
        default: v = std::floor(v); break;
    }
    if (wide) {
        if (v >= (T)9223372036854775807.0 || v < (T)-9223372036854775808.0) return std::numeric_limits<int64_t>::max();
        return (int64_t)v;
    }
    if (v > (T)2147483647.0 || v < (T)-2147483648.0) return std::numeric_limits<int32_t>::max();
    return (int32_t)(int64_t)v;
}
} // namespace

void Console::fail(const char *text, uint32_t value)
{
    if (m_error.empty()) {
        char line[160];
        snprintf(line, sizeof(line), "%s %08x at %08x, called from %08x", text, value, m_cpu.pc, (uint32_t)m_cpu.r[31]);
        m_error = line;
    }
    m_stop = true;
}

void Console::exception(int code, int coprocessor)
{
    uint32_t *c = m_cpu.cop0;
    c[C0_CAUSE] = (c[C0_CAUSE] & 0xFF00) | (uint32_t)code << 2 | (uint32_t)coprocessor << 28;
    if (!(c[C0_STATUS] & 2)) {
        if (m_cpu.slot) {
            c[C0_CAUSE] |= 0x80000000;
            c[C0_EPC] = m_cpu.pc - 4;
        }
        else {
            c[C0_EPC] = m_cpu.pc;
        }
    }
    c[C0_STATUS] |= 2;
    m_cpu.pc = 0x80000180;
    m_cpu.next = m_cpu.pc + 4;
    m_cpu.slot = false;
}

void Console::check_interrupts()
{
    uint32_t *c = m_cpu.cop0;
    if (m_io.miIntr & m_io.miMask) c[C0_CAUSE] |= 0x400;
    else c[C0_CAUSE] &= ~0x400u;
    if ((c[C0_STATUS] & 7) == 1 && (c[C0_CAUSE] & c[C0_STATUS] & 0xFF00)) exception(0);
}

void Console::branch(bool taken, uint32_t op, bool likely)
{
    // pc is already that of the instruction after the branch
    if (taken) {
        m_cpu.next = m_cpu.pc + ((uint32_t)im(op) << 2);
        m_cpu.slot = true;
        if (m_cpu.next == m_cpu.pc - 4 && read32(m_cpu.pc) == 0) { // waits for something to happen
            if (m_cpu.count < m_io.soonest) m_cpu.count = m_io.soonest;
        }
    }
    else if (likely) { // skips what comes after it
        m_cpu.pc = m_cpu.next;
        m_cpu.next += 4;
    }
    else {
        m_cpu.slot = true;
    }
}

void Console::run(uint64_t until)
{
    while (m_cpu.count < until && !m_stop) {
        if (m_cpu.count >= m_io.soonest) {
            next_event();
            if (!m_cpu.slot) check_interrupts();
            else m_io.soonest = m_cpu.count + 1; // after the instruction that belongs to the branch
            continue;
        }
        while (m_cpu.count < until && m_cpu.count < m_io.soonest) { // the program itself can bring the next event nearer
            const uint32_t at = m_cpu.pc;
            if ((at & 0xC0000003) != 0x80000000 || (at & 0x1FFFFFFF) >= kRamSize) {
                fail("There is no program", at);
                return;
            }
            const uint32_t word = (at & kRamMask) >> 2;
            if (m_hooked[word >> 3] & 1 << (word & 7) && m_passed != at) {
                m_passed = at;
                for (auto &[address, function] : m_hooks) {
                    if (address == at && function(*this)) {
                        m_stop = true;
                        return;
                    }
                }
                continue; // it may have changed the address
            }
            m_passed = 0;
            const uint32_t op = m_ram[word];
            const bool slot = m_cpu.slot;
            m_cpu.count++;
            if (op == 0) {
                m_cpu.slot = false;
                m_cpu.pc = m_cpu.next;
                m_cpu.next += 4;
                continue;
            }
            // An exception needs to know the address of this instruction, so it is put back for the few that can cause one.
            m_cpu.slot = false;
            m_cpu.pc = m_cpu.next;
            m_cpu.next += 4;
            const uint32_t major = op >> 26;
            if ((major & 0x30) == 0x10 || (major & 0x33) == 0x31 || (major & 0x37) == 0x35) { // coprocessors
                if ((major == 0x11 || major >= 0x31) && !(m_cpu.cop0[C0_STATUS] & 0x20000000)) {
                    m_cpu.next = m_cpu.pc;
                    m_cpu.pc = at;
                    m_cpu.slot = slot;
                    exception(11, 1);
                    continue;
                }
            }
            else if (major == 0 && ((op & 63) == 12 || (op & 63) == 13)) {
                m_cpu.next = m_cpu.pc;
                m_cpu.pc = at;
                m_cpu.slot = slot;
                exception((op & 63) == 12 ? 8 : 9);
                continue;
            }
            execute(op);
            if (m_stop) return;
        }
    }
}

void Console::execute(uint32_t op)
{
    int64_t *r = m_cpu.r;
    switch (op >> 26) {
        case 0x00: special(op); break;
        case 0x01: { // regimm
            const int k = rt(op);
            const int64_t v = r[rs(op)];
            if (k & 0x10) r[31] = sx(m_cpu.pc + 4);
            switch (k & 0xF) {
                case 0: branch(v < 0, op, false); break;
                case 1: branch(v >= 0, op, false); break;
                case 2: branch(v < 0, op, true); break;
                case 3: branch(v >= 0, op, true); break;
                default: fail("Unknown instruction", op); break;
            }
            break;
        }
        case 0x03: r[31] = sx(m_cpu.pc + 4); [[fallthrough]];
        case 0x02:
            m_cpu.next = (m_cpu.pc & 0xF0000000) | (op & 0x3FFFFFF) << 2;
            m_cpu.slot = true;
            if (m_cpu.next == m_cpu.pc - 4 && read32(m_cpu.pc) == 0 && m_cpu.count < m_io.soonest) m_cpu.count = m_io.soonest;
            break;
        case 0x04: branch(r[rs(op)] == r[rt(op)], op, false); break;
        case 0x05: branch(r[rs(op)] != r[rt(op)], op, false); break;
        case 0x06: branch(r[rs(op)] <= 0, op, false); break;
        case 0x07: branch(r[rs(op)] > 0, op, false); break;
        case 0x14: branch(r[rs(op)] == r[rt(op)], op, true); break;
        case 0x15: branch(r[rs(op)] != r[rt(op)], op, true); break;
        case 0x16: branch(r[rs(op)] <= 0, op, true); break;
        case 0x17: branch(r[rs(op)] > 0, op, true); break;
        case 0x08:
        case 0x09: r[rt(op)] = sx((uint32_t)r[rs(op)] + (uint32_t)im(op)); break;
        case 0x0A: r[rt(op)] = r[rs(op)] < (int64_t)im(op); break;
        case 0x0B: r[rt(op)] = (uint64_t)r[rs(op)] < (uint64_t)(int64_t)im(op); break;
        case 0x0C: r[rt(op)] = r[rs(op)] & (op & 0xFFFF); break;
        case 0x0D: r[rt(op)] = r[rs(op)] | (op & 0xFFFF); break;
        case 0x0E: r[rt(op)] = r[rs(op)] ^ (op & 0xFFFF); break;
        case 0x0F: r[rt(op)] = sx(op << 16); break;
        case 0x10: cop0(op); break;
        case 0x11: cop1(op); break;
        case 0x18:
        case 0x19: r[rt(op)] = r[rs(op)] + im(op); break;
        case 0x1A: { // ldl
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (a & 7) * 8;
            const uint64_t v = (uint64_t)load32(a & ~7u) << 32 | load32((a & ~7u) + 4);
            r[rt(op)] = (int64_t)(v << n | (n ? (uint64_t)r[rt(op)] & ((1ull << n) - 1) : 0));
            break;
        }
        case 0x1B: { // ldr
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (7 - (a & 7)) * 8;
            const uint64_t v = (uint64_t)load32(a & ~7u) << 32 | load32((a & ~7u) + 4);
            r[rt(op)] = (int64_t)(v >> n | (n ? (uint64_t)r[rt(op)] & ~(~0ull >> n) : 0));
            break;
        }
        case 0x20: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            r[rt(op)] = (int8_t)(load32(a & ~3u) >> (24 - 8 * (a & 3)));
            break;
        }
        case 0x24: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            r[rt(op)] = (uint8_t)(load32(a & ~3u) >> (24 - 8 * (a & 3)));
            break;
        }
        case 0x21: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            r[rt(op)] = (int16_t)(load32(a & ~3u) >> (16 - 8 * (a & 2)));
            break;
        }
        case 0x25: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            r[rt(op)] = (uint16_t)(load32(a & ~3u) >> (16 - 8 * (a & 2)));
            break;
        }
        case 0x22: { // lwl
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (a & 3) * 8;
            r[rt(op)] = sx(load32(a & ~3u) << n | (n ? (uint32_t)r[rt(op)] & ((1u << n) - 1) : 0));
            break;
        }
        case 0x26: { // lwr
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (3 - (a & 3)) * 8;
            r[rt(op)] = sx(load32(a & ~3u) >> n | (n ? (uint32_t)r[rt(op)] & ~(~0u >> n) : 0));
            break;
        }
        case 0x30: m_cpu.link = true; [[fallthrough]];
        case 0x23: r[rt(op)] = sx(load32((uint32_t)r[rs(op)] + (uint32_t)im(op))); break;
        case 0x27: r[rt(op)] = load32((uint32_t)r[rs(op)] + (uint32_t)im(op)); break;
        case 0x28: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = 24 - 8 * (a & 3);
            store32(a & ~3u, (uint32_t)(uint8_t)r[rt(op)] << n, 0xFFu << n);
            break;
        }
        case 0x29: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = 16 - 8 * (a & 2);
            store32(a & ~3u, (uint32_t)(uint16_t)r[rt(op)] << n, 0xFFFFu << n);
            break;
        }
        case 0x2A: { // swl
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (a & 3) * 8;
            store32(a & ~3u, (uint32_t)r[rt(op)] >> n, ~0u >> n);
            break;
        }
        case 0x2E: { // swr
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (3 - (a & 3)) * 8;
            store32(a & ~3u, (uint32_t)r[rt(op)] << n, ~0u << n);
            break;
        }
        case 0x2B: store32((uint32_t)r[rs(op)] + (uint32_t)im(op), (uint32_t)r[rt(op)]); break;
        case 0x2C: { // sdl
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (a & 7) * 8;
            const uint64_t v = (uint64_t)r[rt(op)] >> n, m = ~0ull >> n;
            store32(a & ~7u, (uint32_t)(v >> 32), (uint32_t)(m >> 32));
            store32((a & ~7u) + 4, (uint32_t)v, (uint32_t)m);
            break;
        }
        case 0x2D: { // sdr
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op), n = (7 - (a & 7)) * 8;
            const uint64_t v = (uint64_t)r[rt(op)] << n, m = ~0ull << n;
            store32(a & ~7u, (uint32_t)(v >> 32), (uint32_t)(m >> 32));
            store32((a & ~7u) + 4, (uint32_t)v, (uint32_t)m);
            break;
        }
        case 0x2F: break; // cache
        case 0x31: set_fprw(rt(op), load32((uint32_t)r[rs(op)] + (uint32_t)im(op))); break;
        case 0x35: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            set_fpr(rt(op), (uint64_t)load32(a) << 32 | load32(a + 4));
            break;
        }
        case 0x37: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            r[rt(op)] = (int64_t)((uint64_t)load32(a) << 32 | load32(a + 4));
            break;
        }
        case 0x38:
            if (m_cpu.link) store32((uint32_t)r[rs(op)] + (uint32_t)im(op), (uint32_t)r[rt(op)]);
            r[rt(op)] = m_cpu.link;
            m_cpu.link = false;
            break;
        case 0x39: store32((uint32_t)r[rs(op)] + (uint32_t)im(op), fprw(rt(op))); break;
        case 0x3D: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            const uint64_t v = fpr(rt(op));
            store32(a, (uint32_t)(v >> 32));
            store32(a + 4, (uint32_t)v);
            break;
        }
        case 0x3F: {
            const uint32_t a = (uint32_t)r[rs(op)] + (uint32_t)im(op);
            store32(a, (uint32_t)((uint64_t)r[rt(op)] >> 32));
            store32(a + 4, (uint32_t)r[rt(op)]);
            break;
        }
        default: fail("Unknown instruction", op); break;
    }
    r[0] = 0;
}

void Console::special(uint32_t op)
{
    int64_t *r = m_cpu.r;
    const int d = rd(op);
    const int64_t s = r[rs(op)], t = r[rt(op)];
    switch (op & 63) {
        case 0x00: r[d] = sx((uint32_t)t << sa(op)); break;
        case 0x02: r[d] = sx((uint32_t)t >> sa(op)); break;
        case 0x03: r[d] = sx((uint32_t)(t >> sa(op))); break;
        case 0x04: r[d] = sx((uint32_t)t << (s & 31)); break;
        case 0x06: r[d] = sx((uint32_t)t >> (s & 31)); break;
        case 0x07: r[d] = sx((uint32_t)(t >> (s & 31))); break;
        case 0x09: r[d] = sx(m_cpu.pc + 4); [[fallthrough]];
        case 0x08:
            m_cpu.next = (uint32_t)s;
            m_cpu.slot = true;
            break;
        case 0x0F: break; // sync
        case 0x10: r[d] = m_cpu.hi; break;
        case 0x11: m_cpu.hi = s; break;
        case 0x12: r[d] = m_cpu.lo; break;
        case 0x13: m_cpu.lo = s; break;
        case 0x14: r[d] = (int64_t)((uint64_t)t << (s & 63)); break;
        case 0x16: r[d] = (int64_t)((uint64_t)t >> (s & 63)); break;
        case 0x17: r[d] = t >> (s & 63); break;
        case 0x18: {
            const int64_t v = (int64_t)(int32_t)s * (int32_t)t;
            m_cpu.lo = sx((uint32_t)v);
            m_cpu.hi = v >> 32;
            m_cpu.count += 2;
            break;
        }
        case 0x19: {
            const uint64_t v = (uint64_t)(uint32_t)s * (uint32_t)t;
            m_cpu.lo = sx((uint32_t)v);
            m_cpu.hi = sx((uint32_t)(v >> 32));
            m_cpu.count += 2;
            break;
        }
        case 0x1A: {
            const int32_t a = (int32_t)s, b = (int32_t)t;
            if (b == 0) {
                m_cpu.lo = a < 0 ? 1 : -1;
                m_cpu.hi = a;
            }
            else {
                m_cpu.lo = sx((uint32_t)((int64_t)a / b));
                m_cpu.hi = sx((uint32_t)((int64_t)a % b));
            }
            m_cpu.count += 18;
            break;
        }
        case 0x1B: {
            const uint32_t a = (uint32_t)s, b = (uint32_t)t;
            m_cpu.lo = b ? sx(a / b) : -1;
            m_cpu.hi = b ? sx(a % b) : sx(a);
            m_cpu.count += 18;
            break;
        }
        case 0x1C: {
            uint64_t hi, lo;
            multiply((uint64_t)s, (uint64_t)t, hi, lo);
            m_cpu.lo = (int64_t)lo;
            m_cpu.hi = (int64_t)(hi - (s < 0 ? (uint64_t)t : 0) - (t < 0 ? (uint64_t)s : 0));
            m_cpu.count += 4;
            break;
        }
        case 0x1D: {
            uint64_t hi, lo;
            multiply((uint64_t)s, (uint64_t)t, hi, lo);
            m_cpu.lo = (int64_t)lo;
            m_cpu.hi = (int64_t)hi;
            m_cpu.count += 4;
            break;
        }
        case 0x1E:
            if (t == 0) {
                m_cpu.lo = s < 0 ? 1 : -1;
                m_cpu.hi = s;
            }
            else if (t == -1) {
                m_cpu.lo = (int64_t)(0 - (uint64_t)s);
                m_cpu.hi = 0;
            }
            else {
                m_cpu.lo = s / t;
                m_cpu.hi = s % t;
            }
            m_cpu.count += 34;
            break;
        case 0x1F:
            m_cpu.lo = t ? (int64_t)((uint64_t)s / (uint64_t)t) : -1;
            m_cpu.hi = t ? (int64_t)((uint64_t)s % (uint64_t)t) : s;
            m_cpu.count += 34;
            break;
        case 0x20:
        case 0x21: r[d] = sx((uint32_t)s + (uint32_t)t); break;
        case 0x22:
        case 0x23: r[d] = sx((uint32_t)s - (uint32_t)t); break;
        case 0x24: r[d] = s & t; break;
        case 0x25: r[d] = s | t; break;
        case 0x26: r[d] = s ^ t; break;
        case 0x27: r[d] = ~(s | t); break;
        case 0x2A: r[d] = s < t; break;
        case 0x2B: r[d] = (uint64_t)s < (uint64_t)t; break;
        case 0x2C:
        case 0x2D: r[d] = (int64_t)((uint64_t)s + (uint64_t)t); break;
        case 0x2E:
        case 0x2F: r[d] = (int64_t)((uint64_t)s - (uint64_t)t); break;
        case 0x34: // teq: only used to notice a division by zero
        case 0x30:
        case 0x31:
        case 0x32:
        case 0x33:
        case 0x36: break;
        case 0x38: r[d] = (int64_t)((uint64_t)t << sa(op)); break;
        case 0x3A: r[d] = (int64_t)((uint64_t)t >> sa(op)); break;
        case 0x3B: r[d] = t >> sa(op); break;
        case 0x3C: r[d] = (int64_t)((uint64_t)t << (sa(op) + 32)); break;
        case 0x3E: r[d] = (int64_t)((uint64_t)t >> (sa(op) + 32)); break;
        case 0x3F: r[d] = t >> (sa(op) + 32); break;
        default: fail("Unknown instruction", op); break;
    }
}

void Console::cop0(uint32_t op)
{
    int64_t *r = m_cpu.r;
    uint32_t *c = m_cpu.cop0;
    if (op & 0x02000000) {
        switch (op & 63) {
            case 0x18: // eret
                if (c[C0_STATUS] & 4) {
                    m_cpu.pc = c[C0_ERROR];
                    c[C0_STATUS] &= ~4u;
                }
                else {
                    m_cpu.pc = c[C0_EPC];
                    c[C0_STATUS] &= ~2u;
                }
                m_cpu.next = m_cpu.pc + 4;
                m_cpu.link = false;
                check_interrupts();
                break;
            default: break; // the address translation, which these games have nothing in
        }
        return;
    }
    switch (rs(op)) {
        case 0:
        case 1:
            if (rd(op) == C0_COUNT) r[rt(op)] = sx((uint32_t)(m_cpu.count - m_cpu.countBase));
            else if (rd(op) == 1) r[rt(op)] = 31 - (int64_t)(m_cpu.count % 32); // random
            else r[rt(op)] = sx(c[rd(op)]);
            break;
        case 4:
        case 5: {
            const uint32_t v = (uint32_t)r[rt(op)];
            switch (rd(op)) {
                case C0_COUNT:
                    m_cpu.countBase = m_cpu.count - v;
                    schedule(TIMER, (uint32_t)(c[C0_COMPARE] - v - 1) + 1ull);
                    break;
                case C0_COMPARE:
                    c[C0_COMPARE] = v;
                    c[C0_CAUSE] &= ~0x8000u;
                    schedule(TIMER, (uint32_t)(v - (uint32_t)(m_cpu.count - m_cpu.countBase) - 1) + 1ull);
                    break;
                case C0_CAUSE: c[C0_CAUSE] = (c[C0_CAUSE] & ~0x300u) | (v & 0x300); break;
                case C0_STATUS:
                    c[C0_STATUS] = v;
                    check_interrupts();
                    break;
                default: c[rd(op)] = v; break;
            }
            break;
        }
        default: fail("Unknown instruction", op); break;
    }
}

void Console::cop1(uint32_t op)
{
    int64_t *r = m_cpu.r;
    const int k = rs(op), ft = rt(op), fs = rd(op), fd = sa(op);
    const auto compare = [&](auto a, auto b) {
        const bool none = std::isnan(a) || std::isnan(b);
        const bool is = (none && (op & 1)) || (!none && ((op & 2 && a == b) || (op & 4 && a < b)));
        m_cpu.fcr31 = is ? m_cpu.fcr31 | 0x800000 : m_cpu.fcr31 & ~0x800000u;
    };
    static constexpr int kRound[4] = { 0, 1, 2, 3 };
    switch (k) {
        case 0: r[ft] = sx(fprw(fs)); return;
        case 1: r[ft] = (int64_t)fpr(fs); return;
        case 2: r[ft] = fs == 31 ? sx(m_cpu.fcr31) : 0xA00; return;
        case 4: set_fprw(fs, (uint32_t)r[ft]); return;
        case 5: set_fpr(fs, (uint64_t)r[ft]); return;
        case 6:
            if (fs == 31) m_cpu.fcr31 = (uint32_t)r[ft] & ~0x3F000u;
            return;
        case 8: branch(((m_cpu.fcr31 >> 23 & 1) != 0) == ((op >> 16 & 1) != 0), op, (op >> 17 & 1) != 0); return;
        case 16: {
            const float a = std::bit_cast<float>(fprw(fs)), b = std::bit_cast<float>(fprw(ft));
            const auto put = [&](float v) { set_fprw(fd, std::bit_cast<uint32_t>(v)); };
            m_cpu.count += (op & 63) == 3 || (op & 63) == 4 ? 14 : 1;
            switch (op & 63) {
                case 0: { const volatile float v = a + b; put(v); return; }
                case 1: { const volatile float v = a - b; put(v); return; }
                case 2: { const volatile float v = a * b; put(v); return; }
                case 3: { const volatile float v = a / b; put(v); return; }
                case 4: put(std::sqrt(a)); return;
                case 5: set_fprw(fd, fprw(fs) & 0x7FFFFFFF); return;
                case 6: set_fprw(fd, fprw(fs)); return;
                case 7: set_fprw(fd, fprw(fs) ^ 0x80000000); return;
                case 8: case 9: case 10: case 11: set_fpr(fd, (uint64_t)whole(a, op & 3, true)); return;
                case 12: case 13: case 14: case 15: set_fprw(fd, (uint32_t)whole(a, op & 3, false)); return;
                case 33: set_fpr(fd, std::bit_cast<uint64_t>((double)a)); return;
                case 36: set_fprw(fd, (uint32_t)whole(a, kRound[m_cpu.fcr31 & 3], false)); return;
                case 37: set_fpr(fd, (uint64_t)whole(a, kRound[m_cpu.fcr31 & 3], true)); return;
                default: break;
            }
            if ((op & 63) >= 48) {
                compare(a, b);
                return;
            }
            break;
        }
        case 17: {
            const double a = std::bit_cast<double>(fpr(fs)), b = std::bit_cast<double>(fpr(ft));
            const auto put = [&](double v) { set_fpr(fd, std::bit_cast<uint64_t>(v)); };
            m_cpu.count += (op & 63) == 3 || (op & 63) == 4 ? 29 : 2;
            switch (op & 63) {
                case 0: { const volatile double v = a + b; put(v); return; }
                case 1: { const volatile double v = a - b; put(v); return; }
                case 2: { const volatile double v = a * b; put(v); return; }
                case 3: { const volatile double v = a / b; put(v); return; }
                case 4: put(std::sqrt(a)); return;
                case 5: set_fpr(fd, fpr(fs) & 0x7FFFFFFFFFFFFFFFull); return;
                case 6: set_fpr(fd, fpr(fs)); return;
                case 7: set_fpr(fd, fpr(fs) ^ 0x8000000000000000ull); return;
                case 8: case 9: case 10: case 11: set_fpr(fd, (uint64_t)whole(a, op & 3, true)); return;
                case 12: case 13: case 14: case 15: set_fprw(fd, (uint32_t)whole(a, op & 3, false)); return;
                case 32: set_fprw(fd, std::bit_cast<uint32_t>((float)a)); return;
                case 36: set_fprw(fd, (uint32_t)whole(a, kRound[m_cpu.fcr31 & 3], false)); return;
                case 37: set_fpr(fd, (uint64_t)whole(a, kRound[m_cpu.fcr31 & 3], true)); return;
                default: break;
            }
            if ((op & 63) >= 48) {
                compare(a, b);
                return;
            }
            break;
        }
        case 20:
            if ((op & 63) == 32) return set_fprw(fd, std::bit_cast<uint32_t>((float)(int32_t)fprw(fs)));
            if ((op & 63) == 33) return set_fpr(fd, std::bit_cast<uint64_t>((double)(int32_t)fprw(fs)));
            break;
        case 21:
            if ((op & 63) == 32) return set_fprw(fd, std::bit_cast<uint32_t>((float)(int64_t)fpr(fs)));
            if ((op & 63) == 33) return set_fpr(fd, std::bit_cast<uint64_t>((double)(int64_t)fpr(fs)));
            break;
        default: break;
    }
    fail("Unknown instruction", op);
}

} // namespace partyboard::n64
