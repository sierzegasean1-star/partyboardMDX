#pragma once

#include <cstdint>
#include <vector>

namespace partyboard::n64 {

// Runs functions of a Nintendo 64 program. The big pictures of the Mario Party boards are stored in a format that
// only the games' own code can read, so that code does it: from the player's own ROM file, on this small processor.
// It knows the integer instructions that compiled C code uses, and nothing of the rest of the machine.
class Mips {
public:
    // code: the start of the ROM file, after its header, that the console copies to 0x80000400
    Mips(const uint8_t *code, size_t size);

    // Calls the function at the address with up to four arguments. False if it does something unknown, or never ends.
    bool call(uint32_t function, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0, uint32_t a3 = 0);

    uint8_t *memory(uint32_t address) { return m_ram.data() + (address & (kSize - 1)); }
    void write(uint32_t address, const uint8_t *data, size_t size);

    static constexpr uint32_t kSize = 0x1000000;

private:
    std::vector<uint8_t> m_ram;
};

} // namespace partyboard::n64
