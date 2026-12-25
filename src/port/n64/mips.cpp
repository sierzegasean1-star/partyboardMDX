#include "mips.hpp"

#include <algorithm>
#include <cstring>

namespace partyboard::n64 {

namespace {

constexpr uint32_t kReturn = 0x80FFF000; // calling back here ends a call
constexpr uint32_t kStack = 0x80FF0000;
constexpr uint32_t kMask = Mips::kSize - 1;
constexpr long kLimit = 200000000; // instructions in one call

inline uint32_t load32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
inline void store32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

} // namespace

Mips::Mips(const uint8_t *code, size_t size)
    : m_ram(kSize + 8)
{
    std::copy_n(code, std::min<size_t>(size, 0x100000 - 0x400), m_ram.data() + 0x400);
}

void Mips::write(uint32_t address, const uint8_t *data, size_t size)
{
    address &= kMask;
    std::copy_n(data, std::min<size_t>(size, kSize - address), m_ram.data() + address);
}

bool Mips::call(uint32_t function, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    uint32_t r[32] = {};
    uint32_t hi = 0, lo = 0;
    uint8_t *const ram = m_ram.data();
    r[4] = a0;
    r[5] = a1;
    r[6] = a2;
    r[7] = a3;
    r[29] = kStack;
    r[31] = kReturn;

    uint32_t pc = function, next = function + 4;
    for (long n = 0; n < kLimit; n++) {
        if (pc == kReturn) {
            return true;
        }
        const uint32_t op = load32(ram + (pc & kMask));
        const uint32_t rs = op >> 21 & 31, rt = op >> 16 & 31, rd = op >> 11 & 31, sa = op >> 6 & 31;
        const uint32_t imm = (uint32_t)(int32_t)(int16_t)op, uimm = op & 0xFFFF;
        const uint32_t branch = pc + 4 + (imm << 2);
        uint32_t after = next + 4;
        bool skip = false; // the "likely" branches leave the next instruction out when they aren't taken
        const uint32_t at = r[rs] + imm;

        switch (op >> 26) {
            case 0:
                switch (op & 63) {
                    case 0: r[rd] = r[rt] << sa; break;
                    case 2: r[rd] = r[rt] >> sa; break;
                    case 3: r[rd] = (uint32_t)((int32_t)r[rt] >> sa); break;
                    case 4: r[rd] = r[rt] << (r[rs] & 31); break;
                    case 6: r[rd] = r[rt] >> (r[rs] & 31); break;
                    case 7: r[rd] = (uint32_t)((int32_t)r[rt] >> (r[rs] & 31)); break;
                    case 8: after = r[rs]; break;
                    case 9: {
                        const uint32_t to = r[rs];
                        r[rd] = pc + 8;
                        after = to;
                        break;
                    }
                    case 15: break; // sync
                    case 16: r[rd] = hi; break;
                    case 17: hi = r[rs]; break;
                    case 18: r[rd] = lo; break;
                    case 19: lo = r[rs]; break;
                    case 24: {
                        const int64_t v = (int64_t)(int32_t)r[rs] * (int32_t)r[rt];
                        hi = (uint32_t)((uint64_t)v >> 32);
                        lo = (uint32_t)v;
                        break;
                    }
                    case 25: {
                        const uint64_t v = (uint64_t)r[rs] * r[rt];
                        hi = (uint32_t)(v >> 32);
                        lo = (uint32_t)v;
                        break;
                    }
                    case 26:
                        if (r[rt] && !(r[rs] == 0x80000000 && r[rt] == 0xFFFFFFFF)) {
                            lo = (uint32_t)((int32_t)r[rs] / (int32_t)r[rt]);
                            hi = (uint32_t)((int32_t)r[rs] % (int32_t)r[rt]);
                        }
                        break;
                    case 27:
                        if (r[rt]) {
                            lo = r[rs] / r[rt];
                            hi = r[rs] % r[rt];
                        }
                        break;
                    case 32: case 33: r[rd] = r[rs] + r[rt]; break;
                    case 34: case 35: r[rd] = r[rs] - r[rt]; break;
                    case 36: r[rd] = r[rs] & r[rt]; break;
                    case 37: r[rd] = r[rs] | r[rt]; break;
                    case 38: r[rd] = r[rs] ^ r[rt]; break;
                    case 39: r[rd] = ~(r[rs] | r[rt]); break;
                    case 42: r[rd] = (int32_t)r[rs] < (int32_t)r[rt]; break;
                    case 43: r[rd] = r[rs] < r[rt]; break;
                    case 48: case 49: case 50: case 51: case 52: case 54: break; // traps
                    default: return false;
                }
                break;
            case 1: {
                const bool taken = (rt & 1) ? (int32_t)r[rs] >= 0 : (int32_t)r[rs] < 0;
                if (rt & 16) {
                    r[31] = pc + 8;
                }
                if ((rt & ~19u) != 0) {
                    return false;
                }
                if (taken) {
                    after = branch;
                }
                else {
                    skip = (rt & 2) != 0;
                }
                break;
            }
            case 3: r[31] = pc + 8; [[fallthrough]];
            case 2: after = (next & 0xF0000000) | (op & 0x3FFFFFF) << 2; break;
            case 4: if (r[rs] == r[rt]) after = branch; break;
            case 5: if (r[rs] != r[rt]) after = branch; break;
            case 6: if ((int32_t)r[rs] <= 0) after = branch; break;
            case 7: if ((int32_t)r[rs] > 0) after = branch; break;
            case 20: if (r[rs] == r[rt]) after = branch; else skip = true; break;
            case 21: if (r[rs] != r[rt]) after = branch; else skip = true; break;
            case 22: if ((int32_t)r[rs] <= 0) after = branch; else skip = true; break;
            case 23: if ((int32_t)r[rs] > 0) after = branch; else skip = true; break;
            case 8: case 9: r[rt] = at; break;
            case 10: r[rt] = (int32_t)r[rs] < (int32_t)imm; break;
            case 11: r[rt] = r[rs] < imm; break;
            case 12: r[rt] = r[rs] & uimm; break;
            case 13: r[rt] = r[rs] | uimm; break;
            case 14: r[rt] = r[rs] ^ uimm; break;
            case 15: r[rt] = uimm << 16; break;
            case 32: r[rt] = (uint32_t)(int32_t)(int8_t)ram[at & kMask]; break;
            case 33: r[rt] = (uint32_t)(int32_t)(int16_t)(ram[at & kMask] << 8 | ram[(at + 1) & kMask]); break;
            case 34: { // lwl
                const uint32_t shift = (at & 3) * 8, v = load32(ram + (at & kMask & ~3u));
                r[rt] = (v << shift) | (shift ? r[rt] & ((1u << shift) - 1) : 0);
                break;
            }
            case 35: r[rt] = load32(ram + (at & kMask)); break;
            case 36: r[rt] = ram[at & kMask]; break;
            case 37: r[rt] = (uint32_t)(ram[at & kMask] << 8 | ram[(at + 1) & kMask]); break;
            case 38: { // lwr
                const uint32_t shift = (3 - (at & 3)) * 8, v = load32(ram + (at & kMask & ~3u));
                r[rt] = (v >> shift) | (shift ? r[rt] & ~(0xFFFFFFFFu >> shift) : 0);
                break;
            }
            case 40: ram[at & kMask] = (uint8_t)r[rt]; break;
            case 41:
                ram[at & kMask] = (uint8_t)(r[rt] >> 8);
                ram[(at + 1) & kMask] = (uint8_t)r[rt];
                break;
            case 42: // swl
                for (uint32_t i = at & 3, k = 0; i < 4; i++, k++) {
                    ram[(at & kMask & ~3u) + i] = (uint8_t)(r[rt] >> (24 - 8 * k));
                }
                break;
            case 43: store32(ram + (at & kMask), r[rt]); break;
            case 46: // swr
                for (int32_t i = (int32_t)(at & 3), k = 0; i >= 0; i--, k++) {
                    ram[(at & kMask & ~3u) + (uint32_t)i] = (uint8_t)(r[rt] >> (8 * k));
                }
                break;
            case 47: break; // cache
            case 49: case 53: case 57: case 61: break; // registers for numbers with a point: saved and restored, never used
            default: return false;
        }
        r[0] = 0;
        if (skip) {
            pc = next + 4;
            next = pc + 4;
        }
        else {
            pc = next;
            next = after;
        }
    }
    return false;
}

} // namespace partyboard::n64
