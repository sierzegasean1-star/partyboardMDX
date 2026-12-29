#ifndef NOMINMAX
#define NOMINMAX // windows.h comes with one of these
#endif
#include "port/n64mg.h"

#include "console/runner.hpp"
#include "console/screen.hpp"
#include "library.hpp"
#include "legacy_art.hpp"
#include "../disc_file.h"
#include "../genie_art.h"
#include "port/audio.h"
#include "port/legacy.h"
#include "port/netplay.h"

#include "game/object.h"
extern "C" {
#include "game/objsub.h"
#include "game/pad.h"
}
#include "game/data.h"
#include "game/board/dx.h"
#include "game/board/player.h"

#include <aurora/lib/logging.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <map>
#include <memory>
#include <string_view>
#include <thread>

#undef min
#undef max

using namespace partyboard;

namespace {
aurora::Module Log("partyboard::n64mg");

s32 g_next = -1;
// Those with threads stay if the game ends in some other way than partyboard_n64mg_shutdown
std::unique_ptr<n64::Runner> &g_run = *new std::unique_ptr<n64::Runner>;
u32 g_steps;
u64 g_sum;
bool g_playing;
f32 g_songs, g_sounds; // how loud they were last
bool g_apart;
s16 g_pads[4];
N64MgResult g_result;

struct Show { // in the book
    std::unique_ptr<n64::Runner> run;
    s32 no = -1, time = 0;
} g_shows[2];
constexpr s32 kDark = 45; // it isn't shown while it loads
std::vector<std::unique_ptr<n64::Runner>> g_left; // nobody waits for them, but they have to come to an end

const n64::MinigameInfo &info(s32 no) { return n64::minigames()[(size_t)std::clamp<s32>(no, 0, (s32)n64::minigames().size() - 1)]; }

// The places in the game's own table, one for each kind
s32 place(s32 kind)
{
    s32 first = 0;
    while (mgInfoTbl[first].ovl != DLL_n64mgdll) first++;
    return first + kind;
}

bool there(int game) { return partyboard_net_active() ? partyboard_net_game(game) != FALSE : n64::rom(game) != nullptr; }

// Those of the first game that came back in the second one. (Nothing of those two came back in the third.)
constexpr uint8_t kAgain[] = {
    0x07, // Hot Bob-omb
    0x0D, // Crazy Cutter
    0x0E, // Face Lift
    0x11, // Bowl Over
    0x13, // Balloon Burst
    0x16, // Skateboard Scamper
    0x18, // Platform Peril
    0x1A, // Mushroom Mix-Up, as Hexagon Heat
    0x1C, // Grab Bag
    0x1D, // Bobsled Run
    0x1E, // Bumper Balls
    0x21, // Tipsy Tourney
    0x22, // Bombs Away
    0x23, // Crane Game
    0x25, // Slot Car Derby
    0x26, // Mario Bandstand, as Toad Bandstand
    0x27, // Desert Dash, as Dungeon Dash
    0x28, // Shy Guy Says
    0x2E, // Hot Rope Jump
    0x2F, // Handcar Havoc
};

// What somebody has won, by the numbers of the old games
s16 item_of(int game, int item)
{
    static constexpr s16 kSecond[] = { DX_ITEM_MUSHROOM, DX_ITEM_SKELETON_KEY, DX_ITEM_PLUNDER_CHEST, DX_ITEM_BOWSER_PHONE, DX_ITEM_DUELING_SWORDS, DX_ITEM_WARP_BLOCK,
        DX_ITEM_GOLDEN_MUSHROOM, BOARD_ITEM_BOOS_CRYSTAL_BALL, BOARD_ITEM_BOWSER_SUIT, BOARD_ITEM_MAGIC_LAMP };
    static constexpr s16 kThird[] = { DX_ITEM_MUSHROOM, DX_ITEM_SKELETON_KEY, DX_ITEM_POISON_MUSHROOM, DX_ITEM_REVERSE_MUSHROOM, DX_ITEM_CELLULAR_SHOPPER, DX_ITEM_WARP_BLOCK,
        DX_ITEM_PLUNDER_CHEST, DX_ITEM_BOWSER_PHONE, DX_ITEM_DUELING_SWORDS, DX_ITEM_MYSTERY_SPHERE, DX_ITEM_GOLDEN_MUSHROOM, BOARD_ITEM_BOOS_CRYSTAL_BALL, BOARD_ITEM_GADDLIGHT,
        BOARD_ITEM_BOWSER_SUIT, BOARD_ITEM_MAGIC_LAMP, DX_ITEM_FLY_GUY, DX_ITEM_BARTER_BOX, DX_ITEM_CHANCE_CHARM, DX_ITEM_WACKY_WATCH };
    if (game == 2 && item >= 0 && item < (int)std::size(kSecond)) return kSecond[item];
    if (game == 3 && item >= 0 && item < (int)std::size(kThird)) return kThird[item];
    return -1;
}

void read_pad(n64::ConsolePad &to, s16 pad)
{
    to.buttons = 0;
    to.x = to.y = 0;
    if (pad < 0 || pad > 3) return;
    const u16 b = HuPadBtn[pad];
    static constexpr std::pair<u16, u16> kButtons[] = { { PAD_BUTTON_A, 0x8000 }, { PAD_BUTTON_B, 0x4000 }, { PAD_TRIGGER_Z, 0x2000 }, { PAD_TRIGGER_L, 0x2000 },
        { PAD_BUTTON_START, 0x1000 }, { PAD_BUTTON_UP, 0x800 }, { PAD_BUTTON_DOWN, 0x400 }, { PAD_BUTTON_LEFT, 0x200 }, { PAD_BUTTON_RIGHT, 0x100 },
        { PAD_BUTTON_Y, 0x20 }, { PAD_TRIGGER_R, 0x10 } };
    for (const auto &[from, bit] : kButtons) {
        if (b & from) to.buttons |= bit;
    }
    // The four yellow buttons
    const int cx = HuPadSubStkX[pad], cy = HuPadSubStkY[pad];
    if (cy > 30) to.buttons |= 8;
    if (cy < -30) to.buttons |= 4;
    if (cx < -30) to.buttons |= 2;
    if (cx > 30) to.buttons |= 1;
    // The old stick goes a little farther
    to.x = (s8)std::clamp(HuPadStkX[pad] * 80 / 72, -80, 80);
    to.y = (s8)std::clamp(HuPadStkY[pad] * 80 / 72, -80, 80);
}
} // namespace

s32 partyboard_n64mg_num(void) { return (s32)n64::minigames().size(); }
s32 partyboard_n64mg_game(s32 no) { return info(no).game; }
s32 partyboard_n64mg_kind(s32 no) { return (s32)info(no).kind; }
const char *partyboard_n64mg_name(s32 no) { return info(no).name; }
u32 partyboard_n64mg_mess(s32 no) { return 0x1B0000 | (LEGACY_TEXT_MINIGAME + (u32)no); }

BOOL partyboard_n64mg_ready(s32 no)
{
    if (no < 0 || no >= partyboard_n64mg_num()) return FALSE;
    return there(info(no).game);
}

BOOL partyboard_n64mg_offered(s32 no)
{
    if (!partyboard_n64mg_ready(no)) return FALSE;
    const n64::MinigameInfo &i = info(no);
    return i.game != 1 || !there(2) || std::find(std::begin(kAgain), std::end(kAgain), i.id) == std::end(kAgain);
}

// Bowser's Big Blast: Bowser's Bigger Blast
BOOL partyboard_n64mg_newer(s32 no) { return info(no).game == 2 && info(no).id == 0x41; }

s32 partyboard_n64mg_list(s32 at)
{
    static std::vector<s32> list;
    if (at <= 0) {
        list.clear();
        for (s32 no = 0; no < partyboard_n64mg_num(); no++) {
            if (partyboard_n64mg_offered(no)) list.push_back(no);
        }
        std::stable_sort(list.begin(), list.end(), [](s32 a, s32 b) { return std::string_view(info(a).name) < std::string_view(info(b).name); });
    }
    return at >= 0 && at < (s32)list.size() ? list[(size_t)at] : -1;
}

BOOL partyboard_n64mg_party(s32 no)
{
    const n64::MinigameInfo &i = info(no);
    if (i.kind != n64::MinigameKind::Single) return TRUE;
    return i.course < 0 && !(i.game == 3 && i.id > 0x40) && !(i.game == 1 && (i.id == 0x1B || i.id == 0x24 || i.id == 0x35));
}

s32 partyboard_n64mg_set(s32 no)
{
    g_next = no;
    if (no < 0) return -1;
    const s32 at = place(partyboard_n64mg_kind(no));
    mgInfoTbl[at].name_mess = partyboard_n64mg_mess(no);
    return at;
}

s32 partyboard_n64mg_get(void) { return g_next; }

BOOL partyboard_n64mg_is(s32 mg) { return mgInfoTbl[mg].ovl == DLL_n64mgdll; }

BOOL partyboard_n64mg_open(const N64MgPlayer players[4], u32 seed, BOOL rules, s32 pot)
{
    partyboard_n64mg_close();
    g_result = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, -1, -1 };
    if (g_next < 0) return FALSE;
    const n64::MinigameInfo &what = info(g_next);
    const auto rom = n64::rom(what.game);
    if (rom == nullptr) return FALSE;
    n64::Minigame::prepare(rom);
    if (!n64::Minigame::prepared(*rom)) {
        Log.error("Mario Party {} doesn't start", what.game);
        return FALSE;
    }

    n64::MinigameSetup setup;
    setup.seed = seed;
    setup.rules = rules != FALSE;
    setup.pot = (int16_t)pot;
    // Daisy and Waluigi came with the third game. In the others somebody who isn't there plays for them.
    u32 taken = 0;
    for (int i = 0; i < 4; i++) {
        if (players[i].character < 6 && !(what.kind == n64::MinigameKind::Duel && players[i].group == 2)) taken |= 1u << players[i].character;
    }
    for (int i = 0; i < 4; i++) {
        const N64MgPlayer &from = players[i];
        auto &to = setup.players[i];
        s16 c = from.character;
        if (what.kind == n64::MinigameKind::Duel && from.group == 2) { // only watches, and may be a copy of somebody
            for (c = 0; c < 5 && (taken >> c & 1); c++) {}
            taken |= 1u << c;
        }
        if (c >= 6) {
            if (what.game == 3) c = c == 6 ? 7 : 6;
            else {
                static constexpr s16 kInstead[2][6] = { { 2, 3, 0, 1, 4, 5 }, { 1, 4, 5, 0, 3, 2 } };
                for (const s16 other : kInstead[c - 6]) {
                    if (!(taken >> other & 1)) {
                        c = other;
                        break;
                    }
                }
                taken |= 1u << c;
            }
        }
        to.character = (u8)c;
        to.group = (u8)from.group;
        to.port = (u8)i;
        to.computer = from.pad < 0;
        to.difficulty = (u8)from.diff;
        to.coins = from.coins;
        to.stars = from.stars;
        g_pads[i] = from.pad;
    }
    // Those who don't take part come last in the groups
    s32 first = -1, second = -1;
    for (int i = 0; i < 4; i++) {
        if (setup.players[i].group == 0 && first < 0) first = i;
        if (setup.players[i].group == 1 && second < 0) second = i;
    }
    setup.player = (u8)std::max(first, 0);
    setup.opponent = (u8)std::max(second, 0);
    Log.info("{} (Mario Party {}), seed {:08x}", what.name, what.game, seed);
    auto game = std::make_unique<n64::Minigame>(rom, what, setup);
    if (!game->error().empty()) {
        Log.error("The old program doesn't start: {}", game->error());
        return FALSE;
    }
    g_run = std::make_unique<n64::Runner>(std::move(game));
    partyboard_audio_guest_volumes(&g_songs, &g_sounds);
    g_apart = false;
    g_playing = false;
    g_steps = 0;
    g_sum = 0;
    return TRUE;
}

// Fetches what the old program has made since the last time, and lets it go on with the buttons of now. While it does
// that this game shows its pictures.
s32 partyboard_n64mg_step(void)
{
    if (g_run == nullptr) return -1;
    const bool on = g_run->wait();
    n64::Console &c = g_run->game().console();
    g_sum = g_run->sum();
    g_playing = g_run->game().playing();
    for (int i = 0; i < 4; i++) {
        if (c.rumble[i] && g_pads[i] >= 0) omVibrate((s16)i, 3, 30, 0);
    }
    f32 songs, sounds;
    partyboard_audio_guest_volumes(&songs, &sounds);
    const size_t length = c.sound.size();
    const bool split = c.calm.size() == length;
    for (size_t i = 0; i < length; i++) { // from the volumes of before to the new ones
        const f32 at = (f32)(i + 1) / (f32)length;
        const f32 song = g_songs + (songs - g_songs) * at, sound = g_sounds + (sounds - g_sounds) * at;
        const f32 calm = split ? c.calm[i] : c.sound[i];
        c.sound[i] = (s16)std::clamp(calm * sound + (c.sound[i] - calm) * song, -32768.0f, 32767.0f);
    }
    const bool apart = songs != sounds || g_songs != g_sounds;
    g_songs = songs;
    g_sounds = sounds;
    if (length > 0) partyboard_audio_guest(c.sound.data(), length / 2, c.sound_rate());
    c.sound.clear();
    c.calm.clear();
    if (on) {
        if (apart != g_apart) c.set_apart(apart);
        g_apart = apart;
        for (int i = 0; i < 4; i++) read_pad(c.pads[i], g_pads[i]);
        g_run->start(1, ++g_steps % 30 == 0);
        return 0;
    }
    if (g_run->game().over()) {
        const n64::MinigameResult &r = g_run->game().result();
        for (int i = 0; i < 4; i++) {
            g_result.coins[i] = r.coins[i];
            g_result.place[i] = r.place[i];
        }
        g_result.winner = r.winner;
        g_result.item = partyboard_n64mg_party(g_next) ? item_of(info(g_next).game, r.item) : (s16)-1;
        return 1;
    }
    Log.error("The old program has stopped: {}", g_run->game().error());
    return -1;
}

u64 partyboard_n64mg_state(void) { return g_run != nullptr ? g_sum : 0; }

BOOL partyboard_n64mg_started(void) { return g_run != nullptr && g_playing; }

void partyboard_n64mg_draw(f32 bright)
{
    if (g_run == nullptr) return;
    n64::draw_scene(g_run->motion(), bright);
    g_run->motion().rest();
}

void partyboard_n64mg_result(N64MgResult *result) { *result = g_result; }

void partyboard_n64mg_close(void)
{
    for (s32 i = 0; i < 2; i++) partyboard_n64mg_show(i, -1);
    g_left.clear();
    g_run.reset();
    partyboard_audio_guest(nullptr, 0, 0);
    n64::forget_scenes();
}

// ---- The book in the Mini-Game Mode

namespace {
constexpr int kPitch = 36, kFirstTab = 17; // from one tab to the next, in the picture of a page
constexpr uint8_t kPageColor[3] = { 95, 115, 155 };

uint8_t *dot(GeniePicture &p, int x, int y) { return &p.rgba[4 * ((size_t)y * (size_t)p.width + (size_t)x)]; }

// A word like those on the tabs: yellow with a dark blue border. size: the height of its letters
void tab_word(GeniePicture &p, const char *word, float cx, float cy, float size)
{
    constexpr int kFine = 4;
    const float scale = 26 / size;
    for (int y = std::max(0, (int)(cy - size)); y < std::min(p.height, (int)(cy + size) + 1); y++) {
        for (int x = 0; x < p.width; x++) {
            int in = 0, near_ = 0;
            for (int k = 0; k < kFine * kFine; k++) {
                const float fx = (float)x + ((float)(k % kFine) + 0.5f) / kFine, fy = (float)y + ((float)(k / kFine) + 0.5f) / kFine;
                const float d = genie_text(word, (fx - cx) * scale, (fy - cy) * scale) / scale;
                if (d < size * 0.085f) in++;
                else if (d < size * 0.085f + 1.8f) near_++;
            }
            if (in + near_ == 0) continue;
            uint8_t *c = dot(p, x, y);
            constexpr float all = kFine * kFine;
            const float rest = 1 - (float)(in + near_) / all;
            constexpr float kIn[3] = { 255, 250, 0 }, kNear[3] = { 0, 0, 165 };
            for (int i = 0; i < 3; i++) c[i] = (uint8_t)((float)c[i] * rest + kIn[i] * (float)in / all + kNear[i] * (float)near_ / all);
            c[3] = std::max<uint8_t>(c[3], (uint8_t)(255 * (1 - rest)));
        }
    }
}

GeniePicture page_of(s32 file)
{
    GeniePicture p;
    genie_art_decode(disc_file(DATADIR_MGMODE | file), 0, p);
    return p;
}

// Takes the tab at one height off the page's edge and puts it to another height
void move_tab(GeniePicture &p, int from, int to)
{
    constexpr int kWidth = 58, kHalf = 27;
    const GeniePicture old = p;
    const auto row = [&](GeniePicture &onto, int y, const GeniePicture &source, int sy) {
        if (y >= 0 && y < p.height && sy >= 0 && sy < p.height) std::copy_n(&source.rgba[4 * (size_t)sy * (size_t)p.width], 4 * kWidth, dot(onto, 0, y));
    };
    for (int y = from - kHalf; y <= from + kHalf; y++) row(p, y, old, p.height / 3);
    for (int k = -kHalf; k <= kHalf; k++) row(p, to + k, old, from + k);
}

// The page for the old games, from the page "etc."
GeniePicture old_page()
{
    GeniePicture p = page_of(0x21);
    if (p.width < 300) return p;
    constexpr int kTab = 234;
    // Its color, with as much white and as much of the color as before
    constexpr float kOld[3] = { 125, 65, 200 };
    for (int y = kTab - 10; y <= kTab + 9; y++) { // without the word
        for (int x = 9; x < 50; x++) std::copy_n(dot(p, 52, kTab), 4, dot(p, x, y));
    }
    for (int i = 0; i < p.width * p.height; i++) {
        uint8_t *c = &p.rgba[4 * (size_t)i];
        if (c[0] < 20 && c[1] > 40) continue; // the paper
        float bb = 0, bw = 0, ww = 3, cb = 0, cw = 0;
        for (int k = 0; k < 3; k++) {
            const float b = kOld[k] / 255, v = (float)c[k] / 255;
            bb += b * b, bw += b, cb += v * b, cw += v;
        }
        const float d = bb * ww - bw * bw, much = std::max((cb * ww - cw * bw) / d, 0.0f), white = std::max((cw * bb - cb * bw) / d, 0.0f);
        for (int k = 0; k < 3; k++) c[k] = (uint8_t)std::clamp((float)kPageColor[k] * much + 255 * white, 0.0f, 255.0f);
    }
    const int to = kFirstTab + kPitch * 7;
    move_tab(p, kTab - 1, to);
    tab_word(p, "N64", 30, (float)to + 0.5f, 13);
    return p;
}

GeniePicture sign_of(int game)
{
    GeniePicture p;
    p.width = 56, p.height = 24;
    p.rgba.assign(4 * (size_t)(p.width * p.height), 0);
    const char word[] = { 'M', 'P', (char)('0' + game), 0 };
    tab_word(p, word, 28, 12, 15);
    return p;
}

// ---- An old minigame plays by itself in the book

s32 g_showSeed;
std::thread &g_prepare = *new std::thread;
} // namespace

BOOL partyboard_n64mg_file(s32 dataNum, void **data, u32 *size)
{
    if ((dataNum & ~0xFFFF) != (s32)DATADIR_MGMODE) return FALSE;
    const int file = dataNum & 0xFFFF;
    static std::map<int, std::vector<uint8_t>> files;
    if (file < N64MG_PAGE_FILE || file > N64MG_SIGN_FILE + 3) return FALSE;
    auto &f = files[file];
    if (f.empty()) f = n64::picture_file(file == N64MG_PAGE_FILE ? old_page() : sign_of(file - N64MG_SIGN_FILE));
    *data = f.data();
    *size = (u32)f.size();
    return TRUE;
}

void partyboard_n64mg_prepare(void)
{
    static std::atomic<bool> busy;
    if (busy) return;
    std::vector<std::shared_ptr<const n64::Rom>> roms;
    for (int game = 1; game <= 3; game++) {
        const auto rom = there(game) ? n64::rom(game) : nullptr;
        if (rom != nullptr && !n64::Minigame::prepared(*rom)) roms.push_back(rom);
    }
    if (roms.empty()) return;
    if (g_prepare.joinable()) g_prepare.join();
    busy = true;
    g_prepare = std::thread([roms] {
        for (const auto &rom : roms) n64::Minigame::prepare(rom);
        busy = false;
    });
}

void partyboard_n64mg_shutdown(void)
{
    if (g_prepare.joinable()) g_prepare.join();
    g_prepare = std::thread();
    for (Show &show : g_shows) show.run.reset();
    g_left.clear();
    g_run.reset();
}

void partyboard_n64mg_show(s32 place, s32 no)
{
    Show &show = g_shows[place];
    if (no != show.no) {
        show.no = no;
        show.time = 0;
        if (show.run != nullptr) {
            show.run->leave();
            g_left.push_back(std::move(show.run));
        }
    }
}

BOOL partyboard_n64mg_show_draw(s32 place, f32 x, f32 y, f32 width, f32 height)
{
    Show &show = g_shows[place];
    const n64::ScreenArea area = { x, y, width, height };
    std::erase_if(g_left, [](const auto &run) { return !run->busy(); });
    if (show.no < 0) return FALSE;
    if (show.run == nullptr) {
        constexpr s32 kWait = 25; // whoever only passes by doesn't start it
        const auto rom = ++show.time > kWait ? n64::rom(info(show.no).game) : nullptr;
        if (rom != nullptr && n64::Minigame::prepared(*rom)) {
            n64::MinigameSetup setup;
            setup.rules = false;
            setup.seed = (u32)++g_showSeed * 7919;
            static constexpr uint8_t kGroups[N64MG_KINDS][4] = { { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 0, 1, 1 }, { 0, 1, 2, 3 }, { 0, 1, 1, 1 }, { 0, 1, 2, 2 } };
            for (int i = 0; i < 4; i++) {
                auto &p = setup.players[i];
                p.character = (uint8_t)((i * 5 + g_showSeed) % 6);
                p.group = kGroups[partyboard_n64mg_kind(show.no)][i];
                p.port = (uint8_t)i;
                p.computer = true;
                p.difficulty = 1;
                p.coins = 50;
            }
            setup.pot = 20;
            const n64::MinigameInfo &what = info(show.no);
            show.run = std::make_unique<n64::Runner>([rom, what, setup] { return std::make_unique<n64::Minigame>(rom, what, setup); });
            show.time = 0;
            show.run->start(1, false, true);
        }
    }
    else if (!show.run->busy()) { // it takes as long as it needs: nothing here waits for it
        if (show.run->wait()) {
            constexpr s32 kLoads = 50;
            show.run->game().console().sound.clear();
            show.time++;
            // It loads and opens its curtain faster than it would
            show.run->start(show.time < kLoads ? 4 : 1, false, show.time < kDark);
        }
        else {
            show.run.reset();
            show.time = 0;
        }
    }
    n64::SceneMotion nothing, &motion = show.run != nullptr ? show.run->motion() : nothing;
    const bool there_ = motion.scene() != nullptr;
    n64::draw_scene(motion, there_ ? std::clamp((f32)(show.time - kDark) / 15.0f, 0.0f, 1.0f) : 1.0f, &area);
    motion.rest();
    return there_;
}
