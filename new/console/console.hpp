#pragma once

// A Nintendo 64, as far as the three Mario Party games need one. It runs their own program from the player's own ROM
// file, so their minigames are what they always were. Everything it does only depends on what it was given (the file,
// the buttons, and what is written into its memory), so on several PCs that play together it does exactly the same.
#include "../rom.hpp"

#include <cstdlib>
#include <functional>
#include <map>
#include <memory>

namespace partyboard::n64 {

struct Scene;
class Display;
class Signal; // the signal processor

struct ConsolePad {
    bool there = false;
    uint16_t buttons = 0; // as the controller sends them: 0x8000 A, 0x4000 B, 0x2000 Z, 0x1000 Start, ...
    int8_t x = 0, y = 0;
};

class Console {
public:
    // The program from the file (which has to outlive it), as it is after switching on.
    explicit Console(std::shared_ptr<const Rom> rom);
    ~Console();
    Console(const Console &) = delete;
    Console &operator=(const Console &) = delete;

    // One picture of the television, a sixtieth of a second. False if the program has crashed.
    bool frame();

    ConsolePad pads[4];
    bool rumble[4] = {};

    // The program stops when it comes to this address, before it does what is there. The function may change registers and
    // memory. One that returns true ends frame() right there; the next one goes on from it.
    void hook(uint32_t address, std::function<bool(Console &)> function);

    // ---- Memory, by the addresses that the program uses
    uint8_t read8(uint32_t a) const { return reinterpret_cast<const uint8_t *>(m_ram.data())[(a & kRamMask) ^ 3]; }
    uint16_t read16(uint32_t a) const { return reinterpret_cast<const uint16_t *>(m_ram.data())[((a & kRamMask) ^ 2) >> 1]; }
    uint32_t read32(uint32_t a) const { return m_ram[(a & kRamMask) >> 2]; }
    uint64_t sum() const // of all of it, to compare two of them
    {
        uint64_t h = m_cpu.pc;
        for (size_t i = 0; i + 1 < m_ram.size(); i += 2) h = (h ^ (m_ram[i] | (uint64_t)m_ram[i + 1] << 32)) * 0x100000001B3ull;
        return h;
    }
    void write8(uint32_t a, uint8_t v) { reinterpret_cast<uint8_t *>(m_ram.data())[(a & kRamMask) ^ 3] = v; }
    void write16(uint32_t a, uint16_t v) { reinterpret_cast<uint16_t *>(m_ram.data())[((a & kRamMask) ^ 2) >> 1] = v; }
    void write32(uint32_t a, uint32_t v) { m_ram[(a & kRamMask) >> 2] = v; }
    uint32_t reg(int i) const { return (uint32_t)m_cpu.r[i]; } // 2: result, 4 to 7: arguments, 29: stack, 31: return address
    void set_reg(int i, uint32_t v) { m_cpu.r[i] = (int32_t)v; }
    uint32_t pc() const { return m_cpu.pc; }

    // ---- What comes out
    std::shared_ptr<const Scene> picture() const; // the one that is on the television now, or nothing yet
    std::vector<int16_t> sound; // left and right in turn; whoever plays it takes it out
    uint32_t sound_rate() const { return m_soundRate; }
    // With this on, calm is the same as sound, only without the songs. It changes nothing for the program.
    void set_apart(bool on);
    std::vector<int16_t> calm;
    uint64_t frames() const { return m_frames; }
    const std::string &error() const { return m_error; }

    // ---- Everything that it remembers, to come back to it later
    struct State;
    std::shared_ptr<const State> save() const;
    void load(const State &state);

    static constexpr uint32_t kRamSize = 0x800000, kRamMask = kRamSize - 1;

private:
    friend class Display;
    friend class Signal;

    struct Cpu {
        int64_t r[32] = {}, hi = 0, lo = 0;
        uint64_t f[32] = {};
        uint32_t fcr31 = 0;
        uint32_t pc = 0, next = 4; // of the instruction to do, and of the one after it
        bool slot = false; // the instruction to do comes after a branch
        bool link = false;
        uint32_t cop0[32] = {};
        uint64_t count = 0; // 46.875 million times a second
        uint64_t countBase = 0;
    };
    enum Event { VIDEO, SOUND, CART, PADS, SIGNAL, DRAW, TIMER, EVENTS };
    enum Interrupt { MI_SP = 1, MI_SI = 2, MI_AI = 4, MI_VI = 8, MI_PI = 16, MI_DP = 32 };

    void run(uint64_t until);
    void one();
    bool quick(uint64_t until); // the same for many of them; false: do the next ones one by one
    static bool inside(uint32_t at) { return (at & 0xC0000003) == 0x80000000 && (at & 0x1FFFFFFF) < kRamSize; } // may the program be there
    void execute(uint32_t op);
    void special(uint32_t op);
    void cop0(uint32_t op);
    void cop1(uint32_t op);
    void exception(int code, int coprocessor = 0);
    void check_interrupts();
    void branch(bool taken, uint32_t op, bool likely);
    void fail(const char *text, uint32_t value);

    uint32_t load32(uint32_t a);
    void store32(uint32_t a, uint32_t v, uint32_t mask = 0xFFFFFFFF);
    uint32_t io_read(uint32_t a);
    void io_write(uint32_t a, uint32_t v);
    void schedule(Event e, uint64_t in);
    void next_event();
    void happen(Event e);
    void interrupt(uint32_t bit, bool on);
    void sound_start();
    void pads_transfer();
    void signal_start();
    void signal_dma(bool toRam);
    void calm_task();
    void calm_dma(bool toRam);

    uint64_t fpr(int i) const { return m_cpu.cop0[12] & 0x04000000 ? m_cpu.f[i] : m_cpu.f[i & ~1]; }
    void set_fpr(int i, uint64_t v) { m_cpu.f[m_cpu.cop0[12] & 0x04000000 ? i : i & ~1] = v; }
    uint32_t fprw(int i) const
    {
        return m_cpu.cop0[12] & 0x04000000 || !(i & 1) ? (uint32_t)m_cpu.f[i] : (uint32_t)(m_cpu.f[i & ~1] >> 32);
    }
    void set_fprw(int i, uint32_t v)
    {
        if (m_cpu.cop0[12] & 0x04000000 || !(i & 1)) m_cpu.f[i] = (m_cpu.f[i] & 0xFFFFFFFF00000000ull) | v;
        else m_cpu.f[i & ~1] = (m_cpu.f[i & ~1] & 0xFFFFFFFFull) | (uint64_t)v << 32;
    }

    struct Devices {
        uint64_t when[EVENTS] = {}, soonest = 0;
        uint32_t miIntr = 0, miMask = 0, miMode = 0;
        uint32_t vi[14] = {};
        uint32_t ai[6] = {}, aiCount = 0; // addresses and lengths of the two sounds, the rate
        uint64_t aiEnd = 0;
        uint32_t pi[13] = {};
        uint32_t si[1] = {}, siStatus = 0;
        uint32_t ri[8] = {}, dp[8] = {};
        uint32_t sp[8] = {}, spPc = 0; // memory, dram, lengths, status, semaphore
        bool drawing = false;
        uint8_t pif[64] = {};
        uint8_t eeprom[2048] = {};
        uint8_t dmem[4096] = {}, imem[4096] = {};
    };

    std::shared_ptr<const Rom> m_rom;
    std::vector<uint32_t> m_ram;
    // The instructions that have been done, taken apart. Each is only worth something as long as the same one is in the memory.
    struct Code;
    static Code *quick_codes();
    struct Release { void operator()(Code *code) const { std::free(code); } };
    std::unique_ptr<Code, Release> m_code;
    Cpu m_cpu;
    Devices m_io;
    std::vector<uint8_t> m_hooked; // a bit for every instruction
    std::vector<std::pair<uint32_t, std::function<bool(Console &)>>> m_hooks;
    uint32_t m_passed = 0; // the hook that has just been called
    uint32_t m_soundRate = 32000;
    uint64_t m_frames = 0;
    bool m_stop = false;
    std::string m_error;
    std::unique_ptr<Display> m_display;
    std::unique_ptr<Signal> m_signal;

    // What the memory would be without the songs, where that is another thing
    struct Calm {
        bool running = false;
        std::vector<uint8_t> bytes, kind; // kind: of eight bytes each
        std::vector<uint32_t> passing; // only for the task that runs
        std::vector<std::pair<uint32_t, uint32_t>> lasting; // from, to: where the task leaves sound
        std::map<uint32_t, bool> songs; // is it a song that plays with this voice, by the address of its volumes
    };
    std::unique_ptr<Calm> m_calm;
};

} // namespace partyboard::n64
