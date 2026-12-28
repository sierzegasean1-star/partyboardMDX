// The console around its processor: memory, television, sound, cartridge, controllers, and what tells the program that
// one of them is done.
#include "console.hpp"

#include "display.hpp"
#include "signal.hpp"

#include <algorithm>
#include <cstring>

namespace partyboard::n64 {

namespace {
constexpr uint64_t kSecond = 46875000; // the processor counts this far in one
constexpr uint64_t kField = kSecond / 60;
constexpr uint32_t kSoundClock = 48681812;
enum { SP_HALT = 1, SP_BROKE = 2, SP_INTR_BREAK = 0x40, SP_SIG2 = 0x200 };

uint8_t pak_check(const uint8_t *data) // of the 32 bytes that go to or come from what is plugged into a controller
{
    uint8_t c = 0;
    for (int i = 0; i <= 32; i++) {
        for (int m = 0x80; m != 0; m >>= 1) {
            const uint8_t x = c & 0x80 ? 0x85 : 0;
            c = (uint8_t)(c << 1);
            if (i < 32 && (data[i] & m)) c |= 1;
            c ^= x;
        }
    }
    return c;
}
} // namespace

struct Console::State {
    std::vector<uint32_t> ram;
    Cpu cpu;
    Devices io;
    uint32_t soundRate, passed;
    uint64_t frames;
    std::shared_ptr<const Display::State> display;
};

Console::Console(std::shared_ptr<const Rom> rom)
    : m_rom(std::move(rom))
    , m_ram(kRamSize / 4)
    , m_code(quick_codes())
    , m_hooked(kRamSize / 32)
    , m_display(std::make_unique<Display>(*this))
    , m_signal(std::make_unique<Signal>(*this))
{
    const Bytes &d = m_rom->data();
    const uint32_t entry = be32(&d[8]);
    for (uint32_t i = 0; i < 0x100000; i += 4) write32(entry + i, be32(&d[0x1000 + i]));
    // What the start-up program of a cartridge leaves behind
    write32(0x300, 1); // television: NTSC
    write32(0x308, 0xB0000000);
    write32(0x318, 0x400000); // how much memory there is
    m_cpu.pc = entry;
    m_cpu.next = entry + 4;
    m_cpu.cop0[12] = 0x34000000;
    m_cpu.cop0[15] = 0xB22;
    m_cpu.cop0[16] = 0x7006E463;
    m_cpu.r[20] = 1;
    m_cpu.r[22] = 0x3F;
    m_cpu.r[29] = (int32_t)0xA4001FF0;
    m_io.sp[4] = SP_HALT;
    m_io.vi[3] = 2;
    m_io.vi[6] = 525;
    m_io.ri[3] = 0x14;
    m_io.when[VIDEO] = kField;
    m_io.soonest = kField;
}

Console::~Console() = default;

std::shared_ptr<const Console::State> Console::save() const
{
    auto s = std::make_shared<State>();
    s->ram = m_ram;
    s->cpu = m_cpu;
    s->io = m_io;
    s->soundRate = m_soundRate;
    s->passed = m_passed;
    s->frames = m_frames;
    s->display = m_display->save();
    return s;
}

void Console::load(const State &s)
{
    m_ram = s.ram;
    m_cpu = s.cpu;
    m_io = s.io;
    m_soundRate = s.soundRate;
    m_passed = s.passed;
    m_frames = s.frames;
    m_display->load(*s.display);
    m_error.clear();
    m_stop = false;
    sound.clear();
    calm.clear();
    if (m_calm) set_apart(true); // from the beginning
}

bool Console::frame()
{
    if (!m_error.empty()) return false;
    m_stop = false;
    run((m_cpu.count / kField + 1) * kField);
    return m_error.empty();
}

std::shared_ptr<const Scene> Console::picture() const { return m_display->picture(m_io.vi[1] & 0xFFFFFF, m_io.vi[2]); }

// ---- What happens later

void Console::schedule(Event e, uint64_t in)
{
    m_io.when[e] = m_cpu.count + std::max<uint64_t>(in, 1);
    m_io.soonest = std::min(m_io.soonest, m_io.when[e]);
}

void Console::next_event()
{
    for (int e = 0; e < EVENTS; e++) {
        if (m_io.when[e] != 0 && m_io.when[e] <= m_cpu.count) {
            m_io.when[e] = 0;
            happen((Event)e);
        }
    }
    m_io.soonest = ~0ull;
    for (const uint64_t w : m_io.when) {
        if (w != 0) m_io.soonest = std::min(m_io.soonest, w);
    }
}

void Console::interrupt(uint32_t bit, bool on)
{
    m_io.miIntr = on ? m_io.miIntr | bit : m_io.miIntr & ~bit;
    if (on && (m_io.miIntr & m_io.miMask)) m_io.soonest = std::min(m_io.soonest, m_cpu.count); // have it looked at
}

void Console::happen(Event e)
{
    switch (e) {
        case VIDEO:
            m_frames++;
            m_display->shown(m_io.vi[1] & 0xFFFFFF, m_io.vi[2]);
            m_io.when[VIDEO] = (m_cpu.count / kField + 1) * kField;
            if (m_io.vi[3] < m_io.vi[6]) interrupt(MI_VI, true);
            break;
        case SOUND:
            m_io.aiCount--;
            if (m_io.aiCount > 0) {
                m_io.ai[0] = m_io.ai[2];
                m_io.ai[1] = m_io.ai[3];
                sound_start();
            }
            interrupt(MI_AI, true);
            break;
        case CART:
            m_io.pi[4] &= ~3u;
            interrupt(MI_PI, true);
            break;
        case PADS:
            m_io.siStatus &= ~1u;
            interrupt(MI_SI, true);
            break;
        case SIGNAL:
            m_io.sp[4] |= SP_HALT | SP_BROKE | (m_io.drawing ? SP_SIG2 : 0);
            if (m_io.sp[4] & SP_INTR_BREAK) interrupt(MI_SP, true);
            break;
        case DRAW: interrupt(MI_DP, true); break;
        case TIMER:
            m_cpu.cop0[13] |= 0x8000;
            schedule(TIMER, 1ull << 32);
            break;
        default: break;
    }
}

// ---- Memory

uint32_t Console::load32(uint32_t a)
{
    const uint32_t p = a & 0x1FFFFFFF;
    if (p < kRamSize) return m_ram[p >> 2];
    if (p >= 0x10000000 && p < 0x1FC00000) {
        const uint32_t at = p - 0x10000000;
        const Bytes &d = m_rom->data();
        return at + 4 <= d.size() ? be32(&d[at & ~3u]) : 0;
    }
    return io_read(p);
}

void Console::store32(uint32_t a, uint32_t v, uint32_t mask)
{
    const uint32_t p = a & 0x1FFFFFFF;
    if (p < kRamSize) {
        uint32_t &m = m_ram[p >> 2];
        m = (m & ~mask) | (v & mask);
        return;
    }
    io_write(p, v);
}

uint32_t Console::io_read(uint32_t p)
{
    const uint32_t i = p >> 2 & 0xF;
    switch (p >> 20) {
        case 0x03F: return 0;
        case 0x040:
            if (p < 0x04001000) return be32(&m_io.dmem[p & 0xFFC]);
            if (p < 0x04002000) return be32(&m_io.imem[p & 0xFFC]);
            if (p >= 0x04080000) return m_io.spPc;
            if (i == 5 || i == 6) return 0;
            if (i == 7) {
                const uint32_t v = m_io.sp[7];
                m_io.sp[7] = 1;
                return v;
            }
            return m_io.sp[i & 7];
        case 0x041: return i == 3 ? 0x80 : m_io.dp[i & 7];
        case 0x043:
            switch (i) {
                case 0: return m_io.miMode;
                case 1: return 0x02020102;
                case 2: return m_io.miIntr;
                case 3: return m_io.miMask;
                default: return 0;
            }
        case 0x044:
            if (i == 4) return (uint32_t)((m_cpu.count % kField) * (m_io.vi[6] + 1) / kField) & ~1u;
            return i < 14 ? m_io.vi[i] : 0;
        case 0x045:
            if (i == 3) return (m_io.aiCount > 1 ? 0x80000001 : 0) | (m_io.aiCount > 0 ? 0x40000000 : 0);
            if (i == 1) {
                if (m_io.aiCount == 0 || m_io.aiEnd <= m_cpu.count) return 0;
                return (uint32_t)((m_io.aiEnd - m_cpu.count) * m_soundRate / kSecond * 4) & ~7u;
            }
            return 0;
        case 0x046: return i < 13 ? m_io.pi[i] : 0;
        case 0x047: return m_io.ri[i & 7];
        case 0x048:
            if (i == 6) return m_io.siStatus | (m_io.miIntr & MI_SI ? 0x1000 : 0);
            return m_io.si[0];
        case 0x1FC: return p >= 0x1FC007C0 && p < 0x1FC00800 ? be32(&m_io.pif[p & 0x3C]) : 0;
        default: break;
    }
    if (p >= 0x1FC00800) return 0; // neither are a developer's tools
    if (p >= 0x05000000 && p < 0x10000000) return p << 16 | (p & 0xFFFF); // nothing is plugged in there
    fail("There is no memory", p);
    return 0;
}

void Console::io_write(uint32_t p, uint32_t v)
{
    const uint32_t i = p >> 2 & 0xF;
    const auto put = [&](uint8_t *to) {
        for (int k = 0; k < 4; k++) to[k] = (uint8_t)(v >> (24 - 8 * k));
    };
    switch (p >> 20) {
        case 0x03F: return;
        case 0x040:
            if (p < 0x04001000) return put(&m_io.dmem[p & 0xFFC]);
            if (p < 0x04002000) return put(&m_io.imem[p & 0xFFC]);
            if (p >= 0x04080000) {
                m_io.spPc = v & 0xFFC;
                return;
            }
            switch (i) {
                case 0: m_io.sp[0] = v & 0x1FF8; break;
                case 1: m_io.sp[1] = v & 0xFFFFF8; break;
                case 2:
                case 3:
                    m_io.sp[i] = v;
                    signal_dma(i == 3);
                    break;
                case 4: {
                    uint32_t &s = m_io.sp[4];
                    const uint32_t before = s;
                    if (v & 1) s &= ~(uint32_t)SP_HALT;
                    if (v & 2) s |= SP_HALT;
                    if (v & 4) s &= ~(uint32_t)SP_BROKE;
                    if (v & 8) interrupt(MI_SP, false);
                    if (v & 16) interrupt(MI_SP, true);
                    for (int k = 0; k < 10; k++) { // single step, stop on break, and eight signals
                        if (v >> (5 + 2 * k) & 1) s &= ~(0x20u << k);
                        if (v >> (6 + 2 * k) & 1) s |= 0x20u << k;
                    }
                    if ((before & SP_HALT) && !(s & SP_HALT)) signal_start();
                    break;
                }
                case 7: m_io.sp[7] = 0; break;
                default: break;
            }
            return;
        case 0x041: m_io.dp[i & 7] = v; return;
        case 0x043:
            if (i == 0) {
                if (v & 0x800) interrupt(MI_DP, false);
                m_io.miMode = v & 0x7F;
            }
            if (i == 3) {
                for (int k = 0; k < 6; k++) {
                    if (v >> (2 * k) & 1) m_io.miMask &= ~(1u << k);
                    if (v >> (2 * k + 1) & 1) m_io.miMask |= 1u << k;
                }
                m_io.soonest = std::min(m_io.soonest, m_cpu.count);
            }
            return;
        case 0x044:
            if (i == 4) interrupt(MI_VI, false);
            else if (i < 14) m_io.vi[i] = v;
            return;
        case 0x045:
            switch (i) {
                case 0: m_io.ai[m_io.aiCount ? 2 : 0] = v & 0xFFFFF8; break;
                case 1:
                    if ((v & 0x3FFF8) == 0 || m_io.aiCount > 1) break;
                    m_io.ai[m_io.aiCount ? 3 : 1] = v & 0x3FFF8;
                    m_io.aiCount++;
                    if (m_io.aiCount == 1) {
                        sound_start();
                        interrupt(MI_AI, true);
                    }
                    break;
                case 3: interrupt(MI_AI, false); break;
                case 4: m_soundRate = kSoundClock / ((v & 0x3FFF) + 1); break;
                default: break;
            }
            return;
        case 0x046:
            switch (i) {
                case 0: m_io.pi[0] = v & 0xFFFFFE; break;
                case 1: m_io.pi[1] = v; break;
                case 2:
                    m_io.pi[4] |= 1;
                    schedule(CART, 100);
                    break;
                case 3: {
                    const uint32_t length = (v & 0xFFFFFF) + 1, from = (m_io.pi[1] & 0x1FFFFFFF) - 0x10000000, to = m_io.pi[0];
                    const Bytes &d = m_rom->data();
                    if (((from | to | length) & 3) == 0 && (uint64_t)from + length <= d.size() && to + length <= kRamSize) {
                        for (uint32_t k = 0; k < length; k += 4) m_ram[(to + k) >> 2] = be32(&d[from + k]);
                    }
                    else {
                        for (uint32_t k = 0; k < length && to + k < kRamSize; k++) write8(to + k, (uint64_t)from + k < d.size() ? d[from + k] : 0);
                    }
                    m_io.pi[4] |= 1;
                    schedule(CART, 100 + length / 4);
                    break;
                }
                case 4:
                    if (v & 2) interrupt(MI_PI, false);
                    break;
                default:
                    if (i < 13) m_io.pi[i] = v & 0xFF;
                    break;
            }
            return;
        case 0x047: m_io.ri[i & 7] = v; return;
        case 0x048:
            switch (i) {
                case 0: m_io.si[0] = v & 0xFFFFF8; break;
                case 1: // answers of the controllers
                    pads_transfer();
                    for (uint32_t k = 0; k < 64; k++) write8(m_io.si[0] + k, m_io.pif[k]);
                    m_io.siStatus |= 1;
                    schedule(PADS, 2000);
                    break;
                case 4: // questions to them
                    for (uint32_t k = 0; k < 64; k++) m_io.pif[k] = read8(m_io.si[0] + k);
                    m_io.siStatus |= 1;
                    schedule(PADS, 2000);
                    break;
                case 6: interrupt(MI_SI, false); break;
                default: break;
            }
            return;
        case 0x1FC:
            if (p >= 0x1FC007C0 && p < 0x1FC00800) put(&m_io.pif[p & 0x3C]);
            return;
        default: break;
    }
    if (p >= 0x05000000) return;
    fail("There is no memory", p);
}

// ---- Sound

void Console::sound_start()
{
    const uint32_t from = m_io.ai[0], length = m_io.ai[1];
    for (uint32_t k = 0; k < length; k += 2) sound.push_back((int16_t)read16(from + k));
    if (m_calm) {
        const uint8_t *b = m_calm->bytes.data(), *kind = m_calm->kind.data();
        for (uint32_t k = 0; k < length; k += 2) {
            const uint32_t a = (from + k) & kRamMask & ~1u;
            calm.push_back((int16_t)(kind[a >> 3] ? be16(b + a) : read16(a)));
        }
    }
    const uint64_t time = (uint64_t)(length / 4) * kSecond / std::max(m_soundRate, 1u);
    m_io.aiEnd = m_cpu.count + time;
    schedule(SOUND, time);
}

// ---- Controllers and the chip with the saved game

void Console::pads_transfer()
{
    uint8_t *p = m_io.pif;
    int channel = 0;
    for (int at = 0; at < 63 && channel < 5;) {
        const int send = p[at];
        if (send == 0xFE) break;
        if (send == 0xFF || send == 0xFD) {
            at++;
            continue;
        }
        if (send == 0) {
            at++;
            channel++;
            continue;
        }
        const int n = send & 0x3F, back = p[at + 1] & 0x3F;
        uint8_t *q = p + at + 2, *a = q + n;
        if (at + 2 + n + back > 64) break;
        if (channel == 4) {
            const uint32_t size = m_rom->game() == 3 ? 2048 : 512;
            switch (q[0]) {
                case 0x00:
                case 0xFF:
                    a[0] = 0;
                    a[1] = size == 2048 ? 0xC0 : 0x80;
                    a[2] = 0;
                    break;
                case 0x04:
                    for (int k = 0; k < 8 && k < back; k++) a[k] = m_io.eeprom[(q[1] * 8u + (uint32_t)k) % size];
                    break;
                case 0x05:
                    for (int k = 0; k < 8 && k < n - 2; k++) m_io.eeprom[(q[1] * 8u + (uint32_t)k) % size] = q[2 + k];
                    if (back > 0) a[0] = 0;
                    break;
                default: break;
            }
        }
        else if (!pads[channel].there) {
            p[at + 1] |= 0x80;
        }
        else {
            const ConsolePad &pad = pads[channel];
            switch (q[0]) {
                case 0x00:
                case 0xFF:
                    a[0] = 5;
                    a[1] = 0;
                    a[2] = 1; // something is plugged into it
                    break;
                case 0x01:
                    a[0] = (uint8_t)(pad.buttons >> 8);
                    a[1] = (uint8_t)pad.buttons;
                    a[2] = (uint8_t)pad.x;
                    a[3] = (uint8_t)pad.y;
                    break;
                case 0x02: { // that it can rumble
                    const uint32_t where = (uint32_t)(q[1] << 8 | q[2]) & 0xFFE0;
                    std::memset(a, where >= 0x8000 && where < 0x9000 ? 0x80 : 0, 32);
                    a[32] = pak_check(a);
                    break;
                }
                case 0x03: {
                    const uint32_t where = (uint32_t)(q[1] << 8 | q[2]) & 0xFFE0;
                    if (where == 0xC000) rumble[channel] = q[3] != 0;
                    a[0] = pak_check(q + 3);
                    break;
                }
                default: p[at + 1] |= 0x80; break;
            }
        }
        at += 2 + n + back;
        channel++;
    }
}

// ---- The signal processor

void Console::signal_dma(bool toRam)
{
    if (m_calm && m_calm->running) {
        calm_dma(toRam);
        return;
    }
    const uint32_t v = m_io.sp[toRam ? 3 : 2], length = ((v & 0xFFF) | 7) + 1, count = (v >> 12 & 0xFF) + 1, skip = v >> 20 & 0xFF8;
    uint8_t *memory = m_io.sp[0] & 0x1000 ? m_io.imem : m_io.dmem;
    uint32_t inside = m_io.sp[0] & 0xFF8, outside = m_io.sp[1];
    for (uint32_t c = 0; c < count; c++) {
        for (uint32_t k = 0; k < length; k += 4) { // everything lies at borders of eight
            uint8_t *here = &memory[(inside + k) & 0xFFC];
            if (toRam) write32(outside + k, be32(here));
            else {
                const uint32_t v = read32(outside + k);
                here[0] = (uint8_t)(v >> 24), here[1] = (uint8_t)(v >> 16), here[2] = (uint8_t)(v >> 8), here[3] = (uint8_t)v;
            }
        }
        inside += length;
        outside += length + skip;
    }
    m_io.sp[0] = (m_io.sp[0] & 0x1000) | (inside & 0xFFF);
    m_io.sp[1] = outside & 0xFFFFFF;
}

// ---- The sound without the songs
// The task that makes the sound is done twice. The first time the voices of the songs are left out, and all that it writes
// goes somewhere else, so that the program and its memory never know.

namespace {
enum : uint8_t { REAL, LASTING, PASSING };
// Where the sound library of each game has its voices: a pointer to it, its lists of the voices that play, and in a voice
// where the address of its volumes is (compact: of the library for the small sound program of the third game)
struct Library { uint32_t pointer, lists[2]; bool compact; };
constexpr Library kLibraries[] = {{0x800C64D0, {0x0C, 0x14}, false}, {0x800CDE50, {0x0C, 0x14}, false}, {0x800A2884, {0x18, 0x20}, true}};
}

void Console::set_apart(bool on)
{
    calm.clear();
    if (!on) {
        m_calm.reset();
        return;
    }
    m_calm = std::make_unique<Calm>();
    m_calm->bytes.resize(kRamSize);
    m_calm->kind.resize(kRamSize / 8);
}

void Console::calm_dma(bool toRam)
{
    const uint32_t v = m_io.sp[toRam ? 3 : 2], length = ((v & 0xFFF) | 7) + 1, count = (v >> 12 & 0xFF) + 1, skip = v >> 20 & 0xFF8;
    uint8_t *memory = m_io.sp[0] & 0x1000 ? m_io.imem : m_io.dmem, *bytes = m_calm->bytes.data(), *kind = m_calm->kind.data();
    uint32_t inside = m_io.sp[0] & 0xFF8, outside = m_io.sp[1];
    for (uint32_t c = 0; c < count; c++) {
        for (uint32_t k = 0; k < length; k += 8) {
            const uint32_t a = (outside + k) & kRamMask & ~7u;
            uint8_t *here = &memory[(inside + k) & 0xFF8];
            if (!toRam) {
                for (uint32_t i = 0; i < 8; i++) here[i] = kind[a >> 3] ? bytes[a + i] : read8(a + i);
                continue;
            }
            std::copy_n(here, 8, bytes + a);
            if (kind[a >> 3] != REAL) continue;
            const bool lasting = std::any_of(m_calm->lasting.begin(), m_calm->lasting.end(), [a](const auto &r) { return a >= r.first && a < r.second; });
            kind[a >> 3] = lasting ? LASTING : PASSING;
            if (!lasting) m_calm->passing.push_back(a >> 3);
        }
        inside += length;
        outside += length + skip;
    }
    m_io.sp[0] = (m_io.sp[0] & 0x1000) | (inside & 0xFFF);
    m_io.sp[1] = outside & 0xFFFFFF;
}

void Console::calm_task()
{
    const Library &library = kLibraries[m_rom->game() - 1];
    const auto known = [](uint32_t a) { return a >= 0x80000000 && a < 0x80000000 + kRamSize; };
    Calm &m = *m_calm;
    if (const uint32_t all = read32(library.pointer); known(all)) {
        for (const uint32_t list : library.lists) {
            uint32_t voice = read32(all + list);
            for (int i = 0; i < 64 && known(voice); i++, voice = read32(voice)) {
                const uint32_t volumes = library.compact ? read32(voice + 0x54) : read32(read32(voice + 0xC) + 0x14);
                const uint32_t user = read32(voice + 8);
                // The ones of a song know which note they belong to
                if (known(user)) m.songs[volumes & kRamMask] = read32(user + 0x10) == user - 4;
            }
        }
    }
    const uint8_t *task = &m_io.dmem[0xFC0];
    const uint32_t from = be32(task + 0x30), size = be32(task + 0x34);
    uint32_t bytes = 0;
    m.lasting.clear();
    for (uint32_t a = from & kRamMask; a + 8 <= (from & kRamMask) + std::min(size, 0x20000u); a += 8) {
        const uint32_t w0 = read32(a), w1 = read32(a + 4) & kRamMask;
        switch (w0 >> 24 & 0x7F) {
            case 3: // mix a voice with its volumes
                if (const auto song = m.songs.find(w1); song != m.songs.end() && song->second) {
                    // Nothing to do instead. The small program doesn't count that one, but loading nothing does nothing too.
                    std::fill_n(&m.bytes[a & kRamMask], 8, (uint8_t)0);
                    if (library.compact) m.bytes[a & kRamMask] = 4;
                    m.kind[(a & kRamMask) >> 3] = PASSING;
                    m.passing.push_back((a & kRamMask) >> 3);
                }
                break;
            case 6: // sound into memory
                if (library.compact) bytes = w0 >> 12 & 0xFFF;
                m.lasting.emplace_back(w1 & ~7u, (w1 + bytes + 7) & ~7u);
                break;
            case 8: // where, and how much
                if (!library.compact && !(w0 >> 16 & 8)) bytes = read32(a + 4) & 0xFFFF;
                break;
            default: break;
        }
    }
    const Devices before = m_io;
    Signal other(*m_signal);
    m.running = true;
    other.run();
    m.running = false;
    m_io = before;
    for (const uint32_t k : m.passing) m.kind[k] = REAL;
    m.passing.clear();
}

void Console::signal_start()
{
    const uint8_t *task = &m_io.dmem[0xFC0];
    m_io.drawing = be32(task) == 1;
    if (m_io.drawing) {
        m_display->run(be32(task + 0x30), be32(task + 0x18), be32(task + 0x10));
        schedule(SIGNAL, 60000);
        schedule(DRAW, 90000);
        return;
    }
    if (m_calm) calm_task();
    if (!m_signal->run()) {
        fail("The signal processor cannot do", m_signal->unknown());
        return;
    }
    schedule(SIGNAL, 20000);
}

} // namespace partyboard::n64
