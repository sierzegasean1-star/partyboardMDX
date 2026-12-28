#pragma once

#include "console.hpp"

namespace partyboard::n64 {

// The signal processor of the console, instruction by instruction. It mixes the sound here. (What it does for pictures is
// in display.cpp, in another way.)
class Signal {
public:
    explicit Signal(Console &console) : c(console) {}
    // From where it stands until it stops. False if there is an instruction that it doesn't know.
    bool run();
    uint32_t unknown() const { return m_unknown; }

private:
    struct alignas(16) Vector { int16_t e[8]; };

    void vector(uint32_t op);
    bool transfer(uint32_t op);
    uint32_t control(int i);
    bool set_control(int i, uint32_t v); // false: it stops
    static Vector spread(const Vector &v, int e);

    uint8_t &byte(uint32_t a) { return c.m_io.dmem[a & 0xFFF]; }
    // Bytes of a vector as the program counts them
    uint8_t get(int v, int i) const { return (uint8_t)((uint16_t)m_v[v].e[(i & 15) >> 1] >> (i & 1 ? 0 : 8)); }
    void put(int v, int i, uint8_t b)
    {
        int16_t &e = m_v[v].e[(i & 15) >> 1];
        e = (int16_t)(i & 1 ? ((uint16_t)e & 0xFF00) | b : ((uint16_t)e & 0xFF) | b << 8);
    }

    Console &c;
    uint32_t m_r[32] = {};
    Vector m_v[32] = {};
    int64_t m_acc[8] = {};
    uint8_t m_carry = 0, m_not = 0, m_less = 0, m_clip = 0, m_extra = 0; // a bit for each of the eight
    uint32_t m_unknown = 0;
};

} // namespace partyboard::n64
