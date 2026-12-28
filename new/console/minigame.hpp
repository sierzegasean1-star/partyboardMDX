#pragma once

// A minigame of one of the three Nintendo 64 games, from the explanation to the result. The old program plays it; this
// tells it who takes part, and reads what they have won.
#include "console.hpp"

namespace partyboard::n64 {

enum class MinigameKind : uint8_t { FourPlayer, OneVsThree, TwoVsTwo, Battle, Single, Duel };

struct MinigameInfo {
    uint8_t game; // 1 to 3
    uint8_t id; // its number in that game
    MinigameKind kind;
    const char *name;
    int8_t course = -1; // of those that have several
};
const std::vector<MinigameInfo> &minigames(); // all of them

struct MinigameSetup {
    struct Player {
        uint8_t character = 0; // in the order of the old games: Mario, Luigi, Peach, Yoshi, Wario, Donkey Kong, Waluigi, Daisy
        uint8_t group = 0;
        uint8_t port = 0;
        bool computer = false;
        uint8_t difficulty = 0; // 0 to 3
        int16_t coins = 0, stars = 0;
    } players[4];
    uint32_t seed = 0; // for everything that is left to chance
    bool rules = true; // begins with the explanation
    uint8_t player = 0, opponent = 1; // who plays, if not all of them do
    int16_t pot = 0; // of a battle
};

struct MinigameResult {
    int16_t coins[4] = {}; // that they have got (or lost)
    int8_t place[4] = {}; // 0 the first, in a battle
    int8_t winner = -1; // of a duel. -1: nobody
    int8_t item = -1; // that was won, in the numbering of its game
};

class Minigame {
public:
    Minigame(std::shared_ptr<const Rom> rom, const MinigameInfo &info, const MinigameSetup &setup);
    // Starts the old program up to the place where every minigame begins. It takes a moment, but only once.
    static void prepare(const std::shared_ptr<const Rom> &rom);
    static bool prepared(const Rom &rom);

    // A sixtieth of a second. False when it is over, or if the old program has crashed (then there is an error())
    bool frame();
    bool over() const { return m_over; }
    bool playing() const; // it is past the explanation
    const MinigameResult &result() const { return m_result; }
    Console &console() { return m_console; }
    const std::string &error() const { return m_console.error(); }

private:
    void begin();
    bool leaves(); // the old program goes from one of its parts to another. True if it is over
    void read_result();

    Console m_console;
    MinigameInfo m_info;
    MinigameSetup m_setup;
    MinigameResult m_result;
    int m_overlay = -1; // the part of the old program that is the minigame
    bool m_over = false;
};

} // namespace partyboard::n64
