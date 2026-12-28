#include "minigame.hpp"

#include <algorithm>
#include <map>
#include <mutex>

namespace partyboard::n64 {

namespace {
constexpr MinigameKind P4 = MinigameKind::FourPlayer, V3 = MinigameKind::OneVsThree, V2 = MinigameKind::TwoVsTwo, BA = MinigameKind::Battle, P1 = MinigameKind::Single,
                       DU = MinigameKind::Duel;

// Where the three programs keep what is needed here
struct Places {
    uint32_t go; // the function that goes from one part of the program to another: which one, what for, and how
    uint32_t seed; // of its random numbers
    uint32_t overlay; // the part that runs
    uint32_t players;
    uint32_t playerSize;
    uint32_t explained; // not 0: without the explanation
    uint32_t current; // whose turn it is
    uint32_t minigame;
    int minigameSize;
    int results; // the part that comes after the minigame, or -1
};
constexpr Places kPlaces[3] = {
    { 0x8005E044, 0x800C2FF4, 0x800F09F4, 0x800F32B0, 0x30, 0x800ED5E3, 0x800ED5DC, 0x800ED5DE, 2, -1 },
    { 0x800771EC, 0x800C99B4, 0x800FA63C, 0x800FD2C0, 0x34, 0x800F93CD, 0x800F93C6, 0x800F93C8, 2, -1 },
    { 0x80048228, 0x80097650, 0x800CE200, 0x800D1108, 0x38, 0x800CD06B, 0x800CD067, 0x800CD068, 1, 0x71 },
};

// The programs of the games at the moment when they want to go to their first part, right after they have started
std::mutex g_mutex, g_starting;
std::map<const Rom *, std::shared_ptr<const Console::State>> g_started;

std::shared_ptr<const Console::State> started(const Rom &rom)
{
    const std::lock_guard lock(g_mutex);
    const auto it = g_started.find(&rom);
    return it != g_started.end() ? it->second : nullptr;
}
} // namespace

const std::vector<MinigameInfo> &minigames()
{
    static const std::vector<MinigameInfo> list = {
#include "minigames.inc"
    };
    return list;
}

void Minigame::prepare(const std::shared_ptr<const Rom> &rom)
{
    const std::lock_guard lock(g_starting);
    if (prepared(*rom)) return;
    const uint32_t go = kPlaces[rom->game() - 1].go;
    Console console(rom);
    for (auto &pad : console.pads) pad.there = true;
    console.hook(go, [](Console &) { return true; }); // it stands there, before the first instruction of the function
    for (int i = 0; i < 600 && console.pc() != go; i++) {
        if (!console.frame()) break;
    }
    const std::lock_guard lock2(g_mutex);
    g_started[rom.get()] = console.pc() == go ? console.save() : nullptr;
}

bool Minigame::prepared(const Rom &rom) { return started(rom) != nullptr; }

Minigame::Minigame(std::shared_ptr<const Rom> rom, const MinigameInfo &info, const MinigameSetup &setup)
    : m_console(rom)
    , m_info(info)
    , m_setup(setup)
{
    for (auto &pad : m_console.pads) pad.there = true;
    if (const auto state = started(*rom)) {
        m_console.load(*state);
        begin();
    }
    m_console.hook(kPlaces[m_info.game - 1].go, [this](Console &) { return leaves(); });
}

bool Minigame::frame()
{
    if (m_over) return false;
    return m_console.frame() && !m_over;
}

bool Minigame::playing() const { return (int)m_console.read32(kPlaces[m_info.game - 1].overlay) == m_overlay; }

void Minigame::begin()
{
    Console &c = m_console;
    const Places &p = kPlaces[m_info.game - 1];
    const auto flag = [&](uint32_t flags, int n, bool on) {
        const uint8_t v = c.read8(flags + (uint32_t)n / 8);
        c.write8(flags + (uint32_t)n / 8, (uint8_t)(on ? v | 1 << n % 8 : v & ~(1 << n % 8)));
    };
    for (uint32_t i = 0; i < 4; i++) {
        const auto &from = m_setup.players[i];
        const uint32_t to = p.players + i * p.playerSize;
        const uint8_t hard = std::min<uint8_t>(from.difficulty, m_info.game == 3 ? 3 : 2);
        c.write8(to, from.group);
        c.write8(to + 1, hard);
        if (m_info.game == 3) {
            c.write8(to + 2, from.port);
            c.write8(to + 3, from.character);
            c.write8(to + 4, (uint8_t)((c.read8(to + 4) & ~1) | (from.computer ? 1 : 0)));
            c.write16(to + 6, 0);
            c.write16(to + 8, 0);
            c.write16(to + 0xA, (uint16_t)from.coins);
            c.write8(to + 0xE, (uint8_t)from.stars);
            for (uint32_t k = 0; k < 3; k++) c.write8(to + 0x18 + k, 0xFF);
        }
        else {
            if (m_info.game == 1) c.write8(to + 2, hard);
            c.write8(to + 3, from.port);
            c.write8(to + 4, from.character);
            c.write16(to + 6, (uint16_t)((c.read16(to + 6) & ~1) | (from.computer ? 1 : 0)));
            c.write16(to + 8, (uint16_t)from.coins);
            c.write16(to + 0xA, 0);
            if (m_info.game == 1) c.write16(to + 0xC, (uint16_t)from.stars);
            else {
                c.write16(to + 0xC, 0);
                c.write16(to + 0xE, (uint16_t)from.stars);
                c.write8(to + 0x19, 0xFF);
            }
        }
    }
    c.write32(p.seed, m_setup.seed);
    c.write8(p.explained, m_setup.rules ? 0 : 1);
    if (m_info.game == 3) c.write8(p.current, m_setup.player);
    else c.write16(p.current, m_setup.player);
    if (p.minigameSize == 2) c.write16(p.minigame, m_info.id);
    else c.write8(p.minigame, m_info.id);

    int to = 0, how = 0;
    switch (m_info.game) {
        case 1:
            c.write16(0x800C599C, 0xFFFF); // the sounds of the title are loaded: others, please
            to = 0x6F;
            how = 0x94;
            break;
        case 2: {
            c.write16(0x800CD52A, 0xFFFF);
            m_overlay = (int)c.read32(0x800CAD90 + (m_info.id - 1u) * 8);
            constexpr uint32_t flags = 0x800F8CD8;
            flag(flags, 0xC, false);
            flag(flags, 0x13, false);
            c.write16(0x800CAFEE, (uint16_t)m_info.course);
            to = m_info.id < 30 ? 0x5F : 0x60;
            how = 0x84;
            if (m_info.kind == BA) c.write16(0x800F9208, (uint16_t)m_setup.pot);
            if (m_info.kind == DU) {
                c.write16(0x800F93AA, (uint16_t)(m_info.id - 0x3B)); // the board that has this duel
                c.write16(0x800F8D1C, (uint16_t)(1 << m_setup.player));
                c.write16(0x800F8D1A, (uint16_t)(1 << m_setup.opponent));
                flag(flags, 0x17, false); // without coins of its own
                flag(flags, 0x19, false);
                c.write32(0x800FC880, 0xFFFFFFFF);
                c.write32(0x800F8C5C, 0xFFFFFFFF);
                to = m_overlay;
                how = 0x192;
            }
            break;
        }
        default: {
            m_overlay = (int)c.read32(0x800A6D40 + (m_info.id - 1u) * 0x14);
            // It comes from the board, as far as it knows
            constexpr uint32_t history = 0x800D2010;
            c.write16(0x800A1768, 1);
            for (uint32_t i = 0; i < 2; i++) {
                c.write32(history + 8 * i, i == 0 ? 0x47 : 0x70);
                c.write16(history + 8 * i + 4, 0);
                c.write16(history + 8 * i + 6, 0x192);
            }
            c.write16(0x800CD0B0, m_setup.opponent);
            c.write16(0x800CD0B2, 0);
            c.write16(0x800CC698, (uint16_t)m_setup.pot);
            to = 0x70;
            how = 0x192;
            break;
        }
    }
    c.set_reg(4, (uint32_t)to);
    c.set_reg(5, 0);
    c.set_reg(6, (uint32_t)how);
}

bool Minigame::leaves()
{
    Console &c = m_console;
    const Places &p = kPlaces[m_info.game - 1];
    const int from = (int)c.read32(p.overlay), to = (int)c.reg(4);
    const int rules = m_info.game == 1 ? 0x6F : m_info.game == 3 ? 0x70 : m_info.id < 30 ? 0x5F : 0x60;
    if (from == rules) {
        if (m_info.game == 1) m_overlay = to;
        return false;
    }
    if (from != m_overlay) return false;
    if (to == rules) { // that was for practice
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t at = p.players + i * p.playerSize;
            if (m_info.game == 3) {
                c.write16(at + 6, 0);
                c.write16(at + 8, 0);
            }
            else {
                c.write16(at + 0xA, 0);
                if (m_info.game == 2) c.write16(at + 0xC, 0);
            }
        }
        return false;
    }
    read_result();
    m_over = true;
    return true;
}

void Minigame::read_result()
{
    Console &c = m_console;
    const Places &p = kPlaces[m_info.game - 1];
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t at = p.players + i * p.playerSize;
        const auto &before = m_setup.players[i];
        const auto half = [&](uint32_t o) { return (int16_t)c.read16(at + o); };
        // What it has given directly, and what it leaves for the results: coins, or the place in a battle, or an item
        int won = half(m_info.game == 3 ? 0xA : 8) - before.coins;
        won += half(m_info.game == 3 ? 6 : 0xA);
        const int more = m_info.game == 1 ? 0 : half(m_info.game == 2 ? 0xC : 8);
        const bool other = m_info.kind == BA || (m_info.kind == P1 && m_info.id <= (m_info.game == 2 ? 6 : 0x41) && m_info.game != 1);
        const int place = other ? more : 0;
        if (!other) won += more;
        m_result.coins[i] = (int16_t)std::max(won, -(int)before.coins);
        m_result.place[i] = (int8_t)place;
    }
    if (m_info.game == 2 && m_info.kind == DU) m_result.winner = (int8_t)c.read32(0x800FC880);
    if (m_info.kind == P1 && m_info.game != 1) m_result.item = m_result.place[m_setup.player];
}

} // namespace partyboard::n64
