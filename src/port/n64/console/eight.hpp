#pragma once

// Eight numbers of 16 bits at once, as the signal processor has them. Where the PC's processor can do that (every one
// with 64 bits from Intel and AMD can), it does.
#include <cstdint>
#include <cstring>

#if !defined(PARTYBOARD_NO_SIMD) && (defined(__SSE2__) || defined(_M_X64))
#include <emmintrin.h>
#define PARTYBOARD_EIGHT_SSE2 1
#endif

namespace partyboard::n64 {

#ifdef PARTYBOARD_EIGHT_SSE2

using Eight = __m128i;

inline Eight e_load(const int16_t *p) { return _mm_load_si128(reinterpret_cast<const __m128i *>(p)); }
inline void e_store(int16_t *p, Eight v) { _mm_store_si128(reinterpret_cast<__m128i *>(p), v); }
inline Eight e_zero() { return _mm_setzero_si128(); }
inline Eight e_all(int16_t v) { return _mm_set1_epi16(v); }
inline Eight e_add(Eight a, Eight b) { return _mm_add_epi16(a, b); }
inline Eight e_sub(Eight a, Eight b) { return _mm_sub_epi16(a, b); }
inline Eight e_adds(Eight a, Eight b) { return _mm_adds_epi16(a, b); } // stops at the largest and smallest number
inline Eight e_subs(Eight a, Eight b) { return _mm_subs_epi16(a, b); }
inline Eight e_low(Eight a, Eight b) { return _mm_mullo_epi16(a, b); } // the lower half of a * b
inline Eight e_high(Eight a, Eight b) { return _mm_mulhi_epi16(a, b); } // the upper one
inline Eight e_highu(Eight a, Eight b) { return _mm_mulhi_epu16(a, b); } // of two without a sign
inline Eight e_and(Eight a, Eight b) { return _mm_and_si128(a, b); }
inline Eight e_or(Eight a, Eight b) { return _mm_or_si128(a, b); }
inline Eight e_xor(Eight a, Eight b) { return _mm_xor_si128(a, b); }
inline Eight e_without(Eight a, Eight b) { return _mm_andnot_si128(b, a); } // a and not b
inline Eight e_same(Eight a, Eight b) { return _mm_cmpeq_epi16(a, b); } // all bits, or none
inline Eight e_more(Eight a, Eight b) { return _mm_cmpgt_epi16(a, b); }
inline Eight e_min(Eight a, Eight b) { return _mm_min_epi16(a, b); }
inline Eight e_max(Eight a, Eight b) { return _mm_max_epi16(a, b); }
inline Eight e_sign(Eight a) { return _mm_srai_epi16(a, 15); }
inline Eight e_top(Eight a) { return _mm_srli_epi16(a, 15); }
inline Eight e_twice(Eight a) { return _mm_add_epi16(a, a); }
inline Eight e_carry(Eight a, Eight b) // all bits where a + b doesn't fit, both without a sign
{
    return _mm_xor_si128(_mm_cmpeq_epi16(_mm_adds_epu16(a, b), _mm_add_epi16(a, b)), _mm_set1_epi16(-1));
}
inline Eight e_least(Eight a, Eight b) { return _mm_cmpeq_epi16(_mm_subs_epu16(b, a), _mm_setzero_si128()); } // a >= b, both without a sign
// high and middle are the two halves of numbers of 32 bits: each as the nearest one of 16
inline Eight e_fit(Eight middle, Eight high) { return _mm_packs_epi32(_mm_unpacklo_epi16(middle, high), _mm_unpackhi_epi16(middle, high)); }
inline Eight e_swap(Eight a) { return _mm_or_si128(_mm_slli_epi16(a, 8), _mm_srli_epi16(a, 8)); } // the two bytes of each
inline uint8_t e_bits(Eight mask) { return (uint8_t)_mm_movemask_epi8(_mm_packs_epi16(mask, _mm_setzero_si128())); }
inline Eight e_mask(uint8_t bits)
{
    const __m128i each = _mm_setr_epi16(1, 2, 4, 8, 16, 32, 64, 128);
    return _mm_cmpeq_epi16(_mm_and_si128(_mm_set1_epi16(bits), each), each);
}
inline Eight e_bytes(const uint8_t *p) { return e_swap(_mm_loadu_si128(reinterpret_cast<const __m128i *>(p))); }
inline void e_put_bytes(uint8_t *p, Eight v) { _mm_storeu_si128(reinterpret_cast<__m128i *>(p), e_swap(v)); }
inline Eight e_spread(Eight v, int e) // some of them, or one, for all
{
    switch (e) {
        case 2: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0xA0), 0xA0);
        case 3: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0xF5), 0xF5);
        case 4: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0x00), 0x00);
        case 5: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0x55), 0x55);
        case 6: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0xAA), 0xAA);
        case 7: return _mm_shufflehi_epi16(_mm_shufflelo_epi16(v, 0xFF), 0xFF);
        case 8: return _mm_unpacklo_epi64(_mm_shufflelo_epi16(v, 0x00), _mm_shufflelo_epi16(v, 0x00));
        case 9: return _mm_unpacklo_epi64(_mm_shufflelo_epi16(v, 0x55), _mm_shufflelo_epi16(v, 0x55));
        case 10: return _mm_unpacklo_epi64(_mm_shufflelo_epi16(v, 0xAA), _mm_shufflelo_epi16(v, 0xAA));
        case 11: return _mm_unpacklo_epi64(_mm_shufflelo_epi16(v, 0xFF), _mm_shufflelo_epi16(v, 0xFF));
        case 12: return _mm_unpackhi_epi64(_mm_shufflehi_epi16(v, 0x00), _mm_shufflehi_epi16(v, 0x00));
        case 13: return _mm_unpackhi_epi64(_mm_shufflehi_epi16(v, 0x55), _mm_shufflehi_epi16(v, 0x55));
        case 14: return _mm_unpackhi_epi64(_mm_shufflehi_epi16(v, 0xAA), _mm_shufflehi_epi16(v, 0xAA));
        case 15: return _mm_unpackhi_epi64(_mm_shufflehi_epi16(v, 0xFF), _mm_shufflehi_epi16(v, 0xFF));
        default: return v;
    }
}

#else

struct alignas(16) Eight { int16_t e[8]; };

template <typename F> inline Eight e_make(F f)
{
    Eight r;
    for (int i = 0; i < 8; i++) r.e[i] = (int16_t)f(i);
    return r;
}
inline int e_near(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
inline Eight e_load(const int16_t *p) { return e_make([&](int i) { return p[i]; }); }
inline void e_store(int16_t *p, const Eight &v) { std::memcpy(p, v.e, 16); }
inline Eight e_zero() { return Eight {}; }
inline Eight e_all(int16_t v) { return e_make([&](int) { return v; }); }
inline Eight e_add(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] + b.e[i]; }); }
inline Eight e_sub(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] - b.e[i]; }); }
inline Eight e_adds(const Eight &a, const Eight &b) { return e_make([&](int i) { return e_near(a.e[i] + b.e[i]); }); }
inline Eight e_subs(const Eight &a, const Eight &b) { return e_make([&](int i) { return e_near(a.e[i] - b.e[i]); }); }
inline Eight e_low(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] * b.e[i]; }); }
inline Eight e_high(const Eight &a, const Eight &b) { return e_make([&](int i) { return (a.e[i] * b.e[i]) >> 16; }); }
inline Eight e_highu(const Eight &a, const Eight &b) { return e_make([&](int i) { return ((uint32_t)(uint16_t)a.e[i] * (uint16_t)b.e[i]) >> 16; }); }
inline Eight e_and(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] & b.e[i]; }); }
inline Eight e_or(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] | b.e[i]; }); }
inline Eight e_xor(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] ^ b.e[i]; }); }
inline Eight e_without(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] & ~b.e[i]; }); }
inline Eight e_same(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] == b.e[i] ? -1 : 0; }); }
inline Eight e_more(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] > b.e[i] ? -1 : 0; }); }
inline Eight e_min(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] < b.e[i] ? a.e[i] : b.e[i]; }); }
inline Eight e_max(const Eight &a, const Eight &b) { return e_make([&](int i) { return a.e[i] > b.e[i] ? a.e[i] : b.e[i]; }); }
inline Eight e_sign(const Eight &a) { return e_make([&](int i) { return a.e[i] < 0 ? -1 : 0; }); }
inline Eight e_top(const Eight &a) { return e_make([&](int i) { return a.e[i] < 0 ? 1 : 0; }); }
inline Eight e_twice(const Eight &a) { return e_make([&](int i) { return a.e[i] * 2; }); }
inline Eight e_carry(const Eight &a, const Eight &b) { return e_make([&](int i) { return (uint16_t)a.e[i] + (uint16_t)b.e[i] > 0xFFFF ? -1 : 0; }); }
inline Eight e_least(const Eight &a, const Eight &b) { return e_make([&](int i) { return (uint16_t)a.e[i] >= (uint16_t)b.e[i] ? -1 : 0; }); }
inline Eight e_fit(const Eight &middle, const Eight &high)
{
    return e_make([&](int i) {
        const int32_t v = (int32_t)((uint32_t)(uint16_t)high.e[i] << 16 | (uint16_t)middle.e[i]);
        return e_near(v);
    });
}
inline uint8_t e_bits(const Eight &mask)
{
    int b = 0;
    for (int i = 0; i < 8; i++) b |= (mask.e[i] < 0) << i;
    return (uint8_t)b;
}
inline Eight e_mask(uint8_t bits) { return e_make([&](int i) { return bits >> i & 1 ? -1 : 0; }); }
inline Eight e_bytes(const uint8_t *p) { return e_make([&](int i) { return p[2 * i] << 8 | p[2 * i + 1]; }); }
inline void e_put_bytes(uint8_t *p, const Eight &v)
{
    for (int i = 0; i < 8; i++) p[2 * i] = (uint8_t)((uint16_t)v.e[i] >> 8), p[2 * i + 1] = (uint8_t)v.e[i];
}
inline Eight e_spread(const Eight &v, int e)
{
    return e_make([&](int i) { return v.e[e < 2 ? i : e < 4 ? (i & 6) | (e & 1) : e < 8 ? (i & 4) | (e & 3) : e & 7]; });
}

#endif

inline Eight e_choose(Eight mask, Eight yes, Eight no) { return e_or(e_and(mask, yes), e_without(no, mask)); }
inline Eight e_not(Eight a) { return e_xor(a, e_all(-1)); }
// The upper half of a * b, where only a has a sign
inline Eight e_high_mixed(Eight a, Eight b) { return e_sub(e_highu(a, b), e_and(b, e_sign(a))); }

} // namespace partyboard::n64
