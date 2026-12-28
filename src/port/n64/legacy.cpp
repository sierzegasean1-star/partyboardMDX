// The boards of the three Nintendo 64 games: where their spaces are, their pictures, and the camera for these.
#include "port/legacy.h"
#include "port/n64mg.h"

#include "legacy_art.hpp"
#include "prop.hpp"
#include "library.hpp"
#include "wipe.hpp"
#include "port/art.h"
#include "port/netplay.h"

#include <aurora/lib/logging.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <thread>

extern "C" {
#include "datadir_enum.h"
#include "game/gamework_data.h"
#include "game/board/tile.h"

extern "C" s32 BoardModsStarPriceGet(void);
}

bool partyboard_art_rgba(const char *file, GeniePicture &out); // art.cpp

using namespace partyboard;

namespace {

aurora::Module Log("partyboard::legacy");

// What the game should know about a space
struct Row {
    s16 a, b; // the spaces in the ROM that it is on, or in the middle of
    s16 x, y, z; // to add to that
    u8 type;
    u32 flag;
    u8 jumps; // a bit for every link: players jump there
    u8 event; // where a Happening Space takes a player
    u8 links[4];
};

#include "legacy_data.inc"

struct Board {
    const char *name;
    const char *line; // for the board select
    const char *about; // what the host says about it
    u8 game, picture; // the directory with the picture
    u16 file; // with the spaces
    u8 theme; // whose host, music and texts: 0 Toad, 1 Goomba, 2 Shy Guy, 3 Boo, 4 Koopa Troopa
    const Row *rows;
    int count;
};

#define ROWS(x) x, (int)(sizeof(x) / sizeof(x[0]))
const Board kBoards[LEGACY_BOARD_NUM] = {
    { "DK's Jungle Adventure", "Jungle paths over a canyon.", "It's the jungle from the very first party. Two bridges lead over the canyon. Try not to look down!", 1, 0, 69, 2, ROWS(dkRows) },
    { "Peach's Birthday Cake", "A stroll over a huge cake.", "Somebody baked a cake as big as a town. Walk all over it, but please don't eat the path!", 1, 7, 70, 1, ROWS(peachRows) },
    { "Yoshi's Tropical Island", "Two islands and two bridges.", "Two islands, two bridges, and fruit wherever you look. Which side has the Star?", 1, 18, 71, 4, ROWS(yoshiRows) },
    { "Wario's Battle Canyon", "Five hills, joined by cannons.", "Cannons are the only way from one hill to the next. Hold on to your hats!", 1, 27, 72, 1, ROWS(warioRows) },
    { "Luigi's Engine Room", "A maze of pipes and engines.", "Pipes, doors and engines everywhere. Nobody knows what half of them are for!", 1, 39, 73, 3, ROWS(luigiRows) },
    { "Mario's Rainbow Castle", "A castle high above the clouds.", "This castle floats on the clouds. Just follow the road, and don't step off it!", 1, 47, 74, 0, ROWS(marioRows) },
    { "Bowser's Magma Mountain", "A climb with lava on all sides.", "It's hot, and there is lava on all sides. Take a shortcut if you dare!", 1, 56, 75, 1, ROWS(bowserRows) },
    { "Eternal Star", "Pieces of a star, joined by warps.", "These are the pieces of a star, far out in space. Warp from one to the next, and see where you end up!", 1, 68, 76, 0, ROWS(eternalRows) },
    { "Pirate Land", "Three islands and long bridges.", "Ahoy! Three islands, and long bridges between them. And see that ship? It has cannons!", 2, 10, 65, 4, ROWS(pirateRows) },
    { "Western Land", "A town with a railway around it.", "A town in the canyon, with a railway all around it. If you walk on the tracks, watch out for the Steamer!", 2, 2, 64, 1, ROWS(westernRows) },
    { "Space Land", "A station with roads like a wheel.", "A station among the stars, with roads like the spokes of a wheel. Choose the right one in the middle!", 2, 24, 67, 0, ROWS(spaceRows) },
    { "Mystery Land", "Strange places, hidden in the fog.", "Four strange places in the fog. They say that something carries people off, and it isn't from this world!", 2, 30, 68, 2, ROWS(mysteryRows) },
    { "Horror Land", "A haunted village by day and night.", "By day it's only a crooked old village. But when night falls, you are never alone here!", 2, 16, 66, 3, ROWS(horrorRows) },
    { "Bowser Land", "An amusement park all about Bowser.", "Bowser built an amusement park, and all of it is about himself. Don't stand in the way of his parade!", 2, 37, 69, 3, ROWS(bowserlandRows) },
    { "Chilly Waters", "Snow, and a big frozen lake.", "Snow, penguins and a frozen lake. Let's hope that the ice is thick enough!", 3, 3, 570, 0, ROWS(chillyRows) },
    { "Deep Bloober Sea", "Two roads at the bottom of the sea.", "This board is at the bottom of the sea. Hold your breath, and keep away from the big fish!", 3, 6, 571, 4, ROWS(blooberRows) },
    { "Spiny Desert", "Endless sand, and a mirage.", "Sand as far as you can see. Is that path really there, or is it only a mirage?", 3, 9, 572, 2, ROWS(spinyRows) },
    { "Woody Woods", "Crossroads among living trees.", "Trees with faces, and some of them look back. Pick your way through the woods!", 3, 12, 573, 2, ROWS(woodyRows) },
    { "Creepy Cavern", "An old mine full of crystals.", "A mine full of crystals, with old rails from one end to the other. Bring a light!", 3, 15, 574, 3, ROWS(cavernRows) },
    { "Waluigi's Island", "An island with a trap everywhere.", "Waluigi made this island himself, so don't trust anything on it. Good luck!", 3, 18, 575, 4, ROWS(waluigiRows) },
};

// One unit there: the paths get as long as those of this game
float board_scale(const Board &b) { return b.game == 1 ? 8.5f : 5.3f; }
int space_directory(const Board &b) { return b.game == 3 ? 19 : 10; }

struct V { float x = 0, y = 0, z = 0; };
V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V operator*(V a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float length(V a) { return std::sqrt(dot(a, a)); }
V unit(V a) { return a * (1 / length(a)); }
Vec out(V a) { return { a.x, a.y, a.z }; }

constexpr float kDegree = 3.14159265f / 180;
constexpr uint32_t kHorrorNight = 21; // its other picture
constexpr int kDetail = 2; // the picture gets this many times as many dots
constexpr int kCell = 32; // dots of the picture between two points of the ground

struct Open {
    int board = -1;
    std::vector<V> places; // of the spaces in the ROM
    n64::Picture picture; // larger than in the ROM
    n64::Picture night; // the same for Horror Land at night
    // the camera of the picture: right, up and back
    V eye, right, up, back;
    float focal = 0; // in dots
    std::vector<Vec> points;
    LegacyGround ground{};
};
Open g_open;
float g_depth = 1;

// Dots of the picture
void project(const Open &o, V p, float &x, float &y)
{
    const V v = p - o.eye;
    const float depth = -dot(v, o.back);
    x = o.picture.width * 0.5f + o.focal * dot(v, o.right) / depth;
    y = o.picture.height * 0.5f - o.focal * dot(v, o.up) / depth;
}
// What is around the picture: what is at its upper and lower edge, but darker
GXColor edge_color(const n64::Picture &picture)
{
    u32 sum[3] = {}, n = 0;
    for (int x = 0; x < picture.width; x += 7) {
        for (const int y : { 0, picture.height - 1 }) {
            const u8 *p = &picture.rgba[4 * ((size_t)y * picture.width + x)];
            for (int c = 0; c < 3; c++) {
                sum[c] += p[c];
            }
            n++;
        }
    }
    return { (u8)(sum[0] / n / 2), (u8)(sum[1] / n / 2), (u8)(sum[2] / n / 2), 255 };
}
// One of the old board's own spaces, and not the platform of a star or a building. Some of them are moved along the path,
// to leave the same room on both sides of an arrow.
bool own_space(const Row &r)
{
    const bool building = r.type == 0 && r.links[0] == 0 && (r.x != 0 || r.z != 0);
    return r.a == r.b && (r.flag & 0x06000000) == 0 && !building;
}
// The place at a height that is on a dot
V place(const Open &o, float x, float y, float height)
{
    const V ray = o.right * ((x - o.picture.width * 0.5f) / o.focal) + o.up * ((o.picture.height * 0.5f - y) / o.focal) - o.back;
    return o.eye + ray * ((height - o.eye.y) / ray.y);
}

bool read_places(const Board &board, const n64::Rom &rom, std::vector<V> &places)
{
    const n64::Bytes d = rom.file(space_directory(board), board.file);
    if (d.size() < 12) {
        return false;
    }
    const size_t count = n64::be16(&d[0]), at = n64::be16(&d[board.game == 1 ? 6 : 4]);
    if (count == 0 || at + 16 * count > d.size()) {
        return false;
    }
    const float scale = board_scale(board);
    for (size_t i = 0; i < count; i++) {
        const uint8_t *p = &d[at + 16 * i];
        places.push_back(V { n64::befloat(p + 4), n64::befloat(p + 8), n64::befloat(p + 12) } * scale);
    }
    for (int i = 0; i < board.count; i++) {
        if ((size_t)board.rows[i].a >= count || (size_t)board.rows[i].b >= count) {
            return false;
        }
    }
    return true;
}

V row_place(const Open &o, const Row &r)
{
    V p = (o.places[r.a] + o.places[r.b]) * 0.5f;
    p.x += r.x;
    p.y += r.y;
    p.z += r.z;
    return p;
}

// The game's letters, in lines and pages that fit its windows
std::string say(const std::string &text, size_t wide = 29)
{
    static const std::map<char, char> kSigns = { { ' ', '\x10' }, { ',', '\x82' }, { '.', '\x85' }, { '!', '\xc2' }, { '?', '\xc3' }, { '\'', '\\' }, { '-', '=' } };
    std::string out = "    ";
    size_t line = 0;
    int lines = 0;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find(' ', at), text.size());
        if (line > 0 && line + 1 + end - at > wide) {
            lines++;
            // a new page after three lines
            out += lines % 3 == 0 ? "\xff    " : "\n    ";
            line = 0;
        }
        else if (line > 0) {
            out += '\x10';
            line++;
        }
        for (; at < end; at++, line++) {
            const auto sign = kSigns.find(text[at]);
            out += sign != kSigns.end() ? sign->second : text[at];
        }
        at++;
    }
    return out;
}

// The sign with the name of a board, as its own game shows it
GeniePicture sign(s32 legacy)
{
    const Board &board = kBoards[legacy];
    const auto rom = n64::rom(board.game);
    if (rom == nullptr) {
        return {};
    }
    const auto first = [&](u32 directory, u32 file) {
        auto all = n64::small_pictures(rom->file(directory, file));
        return all.empty() ? GeniePicture {} : std::move(all[0]);
    };
    if (board.game == 1) {
        return first(10, 276 + legacy);
    }
    if (board.game == 2) {
        static const u16 kFiles[] = { 422, 406, 500, 502, 581, 547 };
        return first(10, kFiles[legacy - 8]);
    }
    const GeniePicture back = first(19, 22 + legacy - 14), name = first(19, 28 + legacy - 14);
    GeniePicture out;
    out.width = back.width;
    out.height = back.height + 16;
    out.rgba.resize(4 * (size_t)out.width * out.height);
    n64::put(out, back, 0, 0);
    n64::put(out, name, 0, out.height - name.height - 4);
    return out;
}

const char *kGameNames[4] = { "", "Mario Party", "Mario Party 2", "Mario Party 3" };

std::string letters(const std::string &text) // without lines
{
    return say(text, 999).substr(4);
}

// ---- Mario Party 3 marks its shops, banks and Boo with signs painted on the ground. This game's own pieces stand there,
// and there is only one bank, so the signs would look out under them or promise something that isn't there.
const n64::Sign kChilly[] = {
    { n64::SIGN_BOARD, 478, 145, 541, 192, { 212, 222, 230 }, 14 },
    { n64::SIGN_HEXAGON, 528, 157, 575, 191, { 212, 222, 230 }, 14 },
    { n64::SIGN_BOARD, 530, 223, 609, 275, { 206, 222, 230 }, 14 },
    { n64::SIGN_BOARD, 317, 605, 405, 669, { 213, 224, 230 }, 14 },
    { n64::SIGN_BOARD, 666, 608, 741, 667, { 213, 222, 230 }, 14 },
    { n64::SIGN_HEXAGON, 726, 619, 783, 662, { 213, 222, 230 }, 14 },
    { n64::SIGN_ROUND, 927, 432, 997, 483, { 65, 78, 107 }, 45 }
};
const n64::Sign kBloober[] = {
    { n64::SIGN_BOARD, 499, 136, 562, 182, { 0, 0, 16 }, 45 },
    { n64::SIGN_HEXAGON, 550, 147, 595, 181, { 0, 0, 16 }, 45 },
    { n64::SIGN_BOARD, 671, 231, 749, 281, { 0, 12, 24 }, 45 },
    { n64::SIGN_BOARD, 400, 604, 488, 667, { 0, 131, 106 }, 45 },
    { n64::SIGN_BOARD, 717, 609, 791, 670, { 0, 139, 122 }, 45 },
    { n64::SIGN_HEXAGON, 776, 626, 830, 667, { 0, 139, 122 }, 45 },
    { n64::SIGN_ROUND, 713, 135, 776, 179, { 0, 8, 24 }, 45 }
};
const n64::Sign kSpiny[] = {
    { n64::SIGN_BOARD, 157, 215, 221, 262, { 238, 152, 93 }, 45 },
    { n64::SIGN_HEXAGON, 208, 204, 256, 235, { 238, 152, 93 }, 45 },
    { n64::SIGN_BOARD, 772, 234, 840, 284, { 16, 16, 52 }, 45 },
    { n64::SIGN_HEXAGON, 803, 264, 850, 297, { 16, 16, 52 }, 45 },
    { n64::SIGN_BOARD, 642, 339, 720, 391, { 38, 32, 74 }, 45 },
    { n64::SIGN_BOARD, 760, 603, 845, 667, { 255, 205, 106 }, 45 },
    { n64::SIGN_ROUND, 922, 273, 989, 319, { 17, 21, 59 }, 45 }
};
const n64::Sign kWoody[] = {
    { n64::SIGN_BOARD, 144, 405, 212, 459, { 65, 82, 22 }, 45 },
    { n64::SIGN_HEXAGON, 134, 446, 186, 482, { 65, 82, 22 }, 45 },
    { n64::SIGN_BOARD, 960, 469, 1030, 525, { 59, 106, 24 }, 45 },
    { n64::SIGN_HEXAGON, 993, 514, 1043, 550, { 59, 106, 24 }, 45 },
    { n64::SIGN_BOARD, 855, 193, 930, 242, { 25, 57, 16 }, 45 },
    { n64::SIGN_BOARD, 562, 604, 644, 666, { 74, 135, 32 }, 45 },
    { n64::SIGN_ROUND, 637, 145, 699, 187, { 40, 66, 24 }, 45 }
};
const n64::Sign kCavern[] = {
    { n64::SIGN_BOARD, 310, 145, 372, 192, { 111, 31, 12 }, 45 },
    { n64::SIGN_HEXAGON, 361, 146, 407, 178, { 111, 31, 12 }, 45 },
    { n64::SIGN_BOARD, 753, 621, 824, 678, { 62, 86, 66 }, 45 },
    { n64::SIGN_HEXAGON, 810, 633, 867, 674, { 62, 86, 66 }, 45 },
    { n64::SIGN_BOARD, 252, 315, 329, 367, { 128, 55, 28 }, 45 },
    { n64::SIGN_BOARD, 875, 422, 955, 478, { 44, 53, 49 }, 45 },
    { n64::SIGN_ROUND, 405, 461, 473, 514, { 196, 149, 75 }, 36 }
};
const n64::Sign kWaluigi[] = {
    { n64::SIGN_BOARD, 204, 346, 270, 397, { 205, 190, 120 }, 40 },
    { n64::SIGN_HEXAGON, 255, 352, 301, 387, { 205, 190, 120 }, 40 },
    { n64::SIGN_BOARD, 752, 366, 819, 417, { 57, 116, 21 }, 45 },
    { n64::SIGN_HEXAGON, 806, 374, 854, 408, { 57, 116, 21 }, 45 },
    { n64::SIGN_BOARD, 570, 215, 642, 264, { 47, 99, 12 }, 45 },
    { n64::SIGN_BOARD, 827, 621, 909, 683, { 49, 107, 9 }, 45 },
    { n64::SIGN_ROUND, 899, 179, 962, 224, { 49, 105, 12 }, 45 }
};
struct SignList {
    const n64::Sign *signs;
    int count;
};
const SignList kSigns[6] = { { kChilly, (int)std::size(kChilly) }, { kBloober, (int)std::size(kBloober) }, { kSpiny, (int)std::size(kSpiny) }, { kWoody, (int)std::size(kWoody) }, { kCavern, (int)std::size(kCavern) }, { kWaluigi, (int)std::size(kWaluigi) } };

// ---- The things on the boards: where they are in the ROM, and how large they are here
constexpr s32 kPropFile = 0xC000; // files of the board's directory from here on
struct PropSource {
    u8 directory;
    u16 file;
    n64::PropLook look;
    int game = 1;
};
constexpr float kGate = 255; // how high 400 units of the gates of Mario Party 2 are: next to a player as high as they were
const PropSource kProps[LEGACY_PROP_NUM] = {
    { 0, 105, { 250 } }, // Whomp
    { 10, 156, { 170 } }, // Coin Stone
    { 10, 151, { 330, 0, 1, { 1, 1, 1 }, true } }, // boulder
    { 10, 158, { 170 } }, // Goomba
    { 10, 168, { 230 } }, // the flowers of his lottery
    { 10, 170, { 230 } },
    { 0, 73, { 190 } }, // Piranha Plant
    { 0, 79, { 230 } }, // Thwomp
    { 10, 177, { 230 } }, // the fish that carries Toad
    { 10, 189, { 260 } }, // cannons
    { 10, 191, { 330 } },
    { 10, 201, { 130 } }, // Bob-ombs
    { 10, 202, { 130 } },
    { 0, 106, { 190 } }, // Fly Guy
    { 10, 203, { 170, 0, 1, { 1.0f, 0.42f, 0.38f } } }, // the doors, which had lamps in these colors
    { 10, 204, { 170, 0, 1, { 0.45f, 0.62f, 1.0f } } },
    { 10, 104, { 330 } }, // Bowser
    { 10, 104, { 120, 0, 1, { 1, 1, 1 }, true } },
    { 10, 225, { 120, 0, 1, { 1, 1, 1 }, true } }, // a star
    { 10, 245, { 150, 0, 1, { 1, 1, 1 }, true } }, // a glowing rock
    { 10, 1, { 90, 0, 1, { 1, 1, 1 }, true } }, // the dice block
    { 8, 189, { 230 }, 2 }, // Thwomp
    { 10, 420, { 210 }, 2 }, // Sushi
    { 10, 421, { 110, 0, 1, { 1, 1, 1 }, true }, 2 }, // cannonball
    { 10, 394, { 250 }, 2 }, // Steamer
    { 10, 395, { 120 }, 2 },
    { 8, 7, { 150, 0, 1, { 1, 1, 1 }, true }, 2 }, // Toad and a Goomba, for the block
    { 8, 166, { 150, 0, 1, { 1, 1, 1 }, true }, 2 },
    { 10, 485, { 170 }, 2 }, // the speeders with a Thwomp and a Whomp in them
    { 10, 486, { 190 }, 2 },
    { 10, 484, { 120 }, 2 }, // and who chases them
    { 10, 515, { 330 }, 2 }, // UFO
    { 10, 518, { 170 }, 2 }, // Shy Guy
    { 10, 563, { 250 }, 2 }, // Whomp
    { 10, 555, { 210, 0, 1, { 1, 1, 1 }, true }, 2 }, // Mr. I
    { 8, 193, { 170 }, 2 }, // Boo
    { 10, 529, { 2.7f, 180 }, 2 }, // a sign that lies on the ground: footprints
    { 8, 176, { 250 }, 2 }, // the parade
    { 10, 538, { 250 }, 2 },
    { 10, 533, { 230 }, 2 },
    { 10, 531, { 180 }, 2 },
    { 10, 534, { 220 }, 2 },
    { 10, 535, { 210 }, 2 },
    { 10, 539, { 250 }, 2 },
    { 19, 353, { 330, 0, 1, { 1, 1, 1 }, true }, 3 }, // the snowman's face, asleep and awake
    { 19, 358, { 330, 0, 1, { 1, 1, 1 }, true }, 3 },
    { 19, 356, { 330, 0, 1, { 1, 1, 1 }, true }, 3 }, // snowball
    { 19, 365, { 110 }, 3 }, // where the big fish blows
    { 19, 362, { 2600 }, 3 }, // tentacle
    { 19, 363, { 170, 0, 1, { 1, 1, 1 }, true }, 3 }, // torpedo
    { 19, 370, { 1.18f }, 3 }, // whirls of sand
    { 19, 371, { 1.18f }, 3 },
    { 19, 368, { 300 }, 3 }, // cacti
    { 19, 369, { 300 }, 3 },
    { 10, 342, { 190 }, 3 }, // Monty Mole
    { 19, 375, { 260 }, 3 },
    { 19, 379, { 140, 0, 1, { 1, 1, 1 }, true }, 3 }, // fruit
    { 19, 380, { 140, 0, 1, { 1, 1, 1 }, true }, 3 },
    { 19, 381, { 140, 0, 1, { 1, 1, 1 }, true }, 3 },
    { 19, 382, { 140, 0, 1, { 1, 1, 1 }, true }, 3 },
    { 10, 206, { 620 }, 3 }, // Whomp King
    { 10, 231, { 180 }, 3 }, // Thwomp
    { 19, 385, { 190 }, 3 }, // mine cart
    { 19, 389, { 190 }, 3 }, // pipes
    { 19, 390, { 190 }, 3 },
    { 19, 391, { 340 }, 3 }, // drawbridge
    { 19, 392, { 230 }, 3 }, // an arrow that lies on the ground
    { 19, 354, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 354, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 354, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 }, // gates
    { 19, 359, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 359, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 359, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 },
    { 19, 366, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 366, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 366, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 },
    { 19, 373, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 373, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 373, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 },
    { 19, 383, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 383, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 383, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 },
    { 19, 387, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME }, 3 }, { 19, 387, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT }, 3 }, { 19, 387, { 212, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT }, 3 },
    { 10, 415, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 2, 1 }, { 0, 0 } }, 2 }, { 10, 415, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 2, 1 }, { 0, 0 } }, 2 }, { 10, 415, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 2, 1 }, { 0, 0 } }, 2 }, // gates of Pirate Land
    { 10, 405, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 3, 4 }, { 0, 180 } }, 2 }, { 10, 405, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 3, 4 }, { 0, 180 } }, 2 }, { 10, 405, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 3, 4 }, { 0, 180 } }, 2 },
    { 10, 482, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 7, 6 }, { 0, 0 } }, 2 }, { 10, 482, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 7, 6 }, { 0, 0 } }, 2 }, { 10, 482, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 7, 6 }, { 0, 0 } }, 2 },
    { 10, 512, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 3, -1 }, { 0, 0 } }, 2 }, { 10, 512, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 3, -1 }, { 0, 0 } }, 2 }, { 10, 512, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 3, -1 }, { 0, 0 } }, 2 },
    { 10, 554, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 3, -1 }, { 0, 0 } }, 2 }, { 10, 554, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 3, -1 }, { 0, 0 } }, 2 }, { 10, 554, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 3, -1 }, { 0, 0 } }, 2 },
    { 10, 528, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::FRAME, { 4, 7 }, { 0, 0 } }, 2 }, { 10, 528, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_LEFT, { 4, 7 }, { 0, 0 } }, 2 }, { 10, 528, { kGate, 0, 1, { 1, 1, 1 }, false, n64::PropLook::DOOR_RIGHT, { 4, 7 }, { 0, 0 } }, 2 },
};

std::string g_say[8];

// The texts of the board select, see port/legacy.h
const char *menu_text(int index)
{
    static std::map<int, std::string> texts;
    auto &t = texts[index];
    if (!t.empty()) {
        return t.c_str();
    }
    if (index < LEGACY_TEXT_LINE) {
        t = "\x0b" + letters(partyboard_legacy_name(index - LEGACY_TEXT_NAME));
    }
    else if (index < LEGACY_TEXT_MISSING) { // like the ones of the game's own boards: the name, where it is from, a line about it
        const s32 i = index - LEGACY_TEXT_LINE;
        if (i < LEGACY_BOARD_NUM) {
            t = "\x0b\x1e\x07\x1d" + letters(kBoards[i].name) + "\x1d\x1e\x08 \x1e\x03" + letters(kGameNames[kBoards[i].game]) + "\x1e\x08\n" + letters(kBoards[i].line);
        }
    }
    else if (index < LEGACY_TEXT_HINT) {
        const std::string game = letters(kGameNames[std::clamp(index - LEGACY_TEXT_MISSING, 1, 3)]);
        t = partyboard_net_active() ? "\x0b" + letters("Not everyone has the file of") + "\n\x1e\x03" + game + "\x1e\x08\x85"
                                    : "\x0b" + letters("This needs your") + "\x10\x1e\x03" + game + "\x1e\x08\x10" + letters("file.") + "\n" + letters("Press F1, then Settings, N64.");
    }
    else {
        t = "\x0b\x0e\x01\x1d\x10" "Select\x1d \x0e\x03\x1d\x10" "Choose\x1d \x0e\x04\x1d\x10" "Return\x1d";
    }
    return t.c_str();
}

// The boards as a whole, for the board select. Each takes a while, so another thread does that.
class Views {
public:
    void start(s32 first)
    {
        m_wanted = first;
        if (m_thread.joinable()) {
            if (!m_ended && !m_stop) {
                return;
            }
            m_thread.join();
        }
        m_ended = m_stop = false;
        std::array<std::shared_ptr<const n64::Rom>, 4> roms;
        for (int game = 1; game <= 3; game++) {
            roms[game] = n64::rom(game);
        }
        m_thread = std::thread([this, roms] { run(roms); });
    }
    void want(s32 legacy) { m_wanted = legacy; }
    void stop() { m_stop = true; } // after the board that it is at
    const GeniePicture *get(s32 legacy) const { return m_done[legacy] ? &m_views[legacy] : nullptr; }
    ~Views()
    {
        stop();
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

private:
    void run(const std::array<std::shared_ptr<const n64::Rom>, 4> &roms)
    {
        while (!m_stop) {
            int next = -1;
            for (int i = 0; i < LEGACY_BOARD_NUM; i++) { // the nearest one first
                if (!m_done[i] && roms[kBoards[i].game] != nullptr && (next < 0 || std::abs(i - m_wanted) < std::abs(next - m_wanted))) {
                    next = i;
                }
            }
            if (next < 0) {
                break;
            }
            n64::Picture p = n64::picture(*roms[kBoards[next].game], kBoards[next].picture);
            GeniePicture whole;
            whole.width = p.width;
            whole.height = p.height;
            whole.rgba = std::move(p.rgba);
            m_views[next] = n64::fit(whole, 512, 384);
            m_done[next] = true;
        }
        m_ended = true;
    }

    std::thread m_thread;
    std::atomic<bool> m_stop = false, m_ended = true;
    std::atomic<int> m_wanted = 0;
    std::array<std::atomic<bool>, LEGACY_BOARD_NUM> m_done{};
    std::array<GeniePicture, LEGACY_BOARD_NUM> m_views;
};
Views g_views;

std::map<s32, std::vector<u8>> g_files;
std::string g_text[2];

const Row *row(s32 space)
{
    if (g_open.board < 0 || space < 1 || space > kBoards[g_open.board].count) {
        return nullptr;
    }
    return &kBoards[g_open.board].rows[space - 1];
}

} // namespace

extern "C" {

s32 partyboard_legacy_theme(s32 board)
{
    const s32 i = board - BOARD_ID_LEGACY;
    return i >= 0 && i < LEGACY_BOARD_NUM ? kBoards[i].theme : 0;
}

s32 partyboard_legacy_rom(s32 legacy)
{
    return legacy >= 0 && legacy < LEGACY_BOARD_NUM ? kBoards[legacy].game : 0;
}

const char *partyboard_legacy_name(s32 legacy)
{
    return legacy >= 0 && legacy < LEGACY_BOARD_NUM ? kBoards[legacy].name : "";
}

BOOL partyboard_legacy_ready(s32 legacy)
{
    if (legacy < 0 || legacy >= LEGACY_BOARD_NUM) {
        return FALSE;
    }
    return partyboard_net_active() ? partyboard_net_game(kBoards[legacy].game) : n64::rom(kBoards[legacy].game) != nullptr;
}

BOOL partyboard_legacy_open(s32 legacy)
{
    if (legacy < 0 || legacy >= LEGACY_BOARD_NUM) {
        return FALSE;
    }
    if (g_open.board == legacy) { // back from a minigame
        return TRUE;
    }
    const Board &board = kBoards[legacy];
    const auto rom = n64::rom(board.game);
    Open o;
    if (rom == nullptr || !read_places(board, *rom, o.places)) {
        Log.error("Cannot read the spaces of {}", board.name);
        return FALSE;
    }
    o.picture = n64::picture(*rom, board.picture);
    if (o.picture.empty()) {
        Log.error("Cannot read the picture of {}", board.name);
        return FALSE;
    }
    const float scale = board_scale(board);
    const auto &e = o.picture.eye, &t = o.picture.target, &u = o.picture.up;
    o.eye = V { e[0], e[1], e[2] } * scale;
    o.back = unit(V { e[0], e[1], e[2] } - V { t[0], t[1], t[2] });
    o.right = unit(cross({ u[0], u[1], u[2] }, o.back));
    o.up = cross(o.back, o.right);
    if (board.game == 3) {
        const SignList &list = kSigns[legacy - 14];
        n64::wipe(o.picture, list.signs, list.count);
    }
    legacy_enlarge(o.picture, kDetail);
    o.focal = o.picture.height * 0.5f / std::tan(o.picture.fov * kDegree / 2);

    float lowest = 0;
    for (int i = 0; i < board.count; i++) {
        lowest = std::min(lowest, row_place(o, board.rows[i]).y);
    }
    o.ground.columns = o.picture.width / (kCell * kDetail);
    o.ground.rows = o.picture.height / (kCell * kDetail);
    o.ground.side = o.ground.columns * 3 / 10 + 1; // a wide window shows more than the old games' screen
    o.ground.over = o.ground.rows / 5 + 1;
    for (int y = -o.ground.over; y <= o.ground.rows + o.ground.over; y++) {
        for (int x = -o.ground.side; x <= o.ground.columns + o.ground.side; x++) {
            o.points.push_back(out(place(o, (float)x * o.picture.width / o.ground.columns, (float)y * o.picture.height / o.ground.rows, lowest - 1)));
        }
    }
    o.ground.edge = edge_color(o.picture);
    if (legacy == LEGACY_HORROR_LAND) {
        o.night = n64::picture(*rom, kHorrorNight);
        if (!o.night.empty()) {
            legacy_enlarge(o.night, kDetail);
        }
    }
    o.board = legacy;
    g_open = std::move(o);
    g_open.ground.rgba = g_open.picture.rgba.data();
    g_open.ground.width = g_open.picture.width;
    g_open.ground.height = g_open.picture.height;
    g_open.ground.points = g_open.points.data();
    g_files.clear();
    // the first words of the host: his voice, and a page or two
    const std::string voice = { '\x0b', '\x1c', (char)(2 + 3 * board.theme) };
    g_text[0] = voice + say("Welcome to " + std::string(board.name) + "!") + "\xff";
    g_text[1] = "\x0b" + say(board.about) + "\xff" + say("Now, let's decide the order of play!") + "\xff";
    Log.info("{}: {} spaces, picture {}x{}", board.name, board.count, g_open.picture.width, g_open.picture.height);
    return TRUE;
}

void partyboard_legacy_night(BOOL night)
{
    if (g_open.board < 0 || g_open.night.empty()) {
        return;
    }
    const n64::Picture &picture = night ? g_open.night : g_open.picture;
    g_open.ground.rgba = picture.rgba.data();
    g_open.ground.edge = edge_color(picture);
}

s32 partyboard_legacy_spaces(BoardSpace *spaces, s32 max, s16 star[8])
{
    if (g_open.board < 0) {
        return 0;
    }
    const Board &board = kBoards[g_open.board];
    const int count = std::min<int>(board.count, max);
    for (int i = 0; i < count; i++) {
        const Row &r = board.rows[i];
        BoardSpace &s = spaces[i];
        s = {};
        s.pos = out(row_place(g_open, r));
        s.scale = { 1, 1, 1 };
        s.type = r.type;
        if ((r.flag & 0x06000000) != 0 || (i > 0 && (board.rows[i - 1].flag & 0x02000000) != 0 && r.links[0] == 0)) {
            s.pos.y += BOARD_TILE_HEIGHT; // on the platforms of the star, the shops and so on
        }
        s.flag = r.flag;
        for (const u8 l : r.links) {
            if (l != 0) {
                s.link[s.link_cnt++] = l;
            }
        }
        if (s.type == 8) {
            s.type = 1;
            star[s.flag >> 16 & 7] = (s16)(i + 1);
            s.flag &= ~0x70000u;
        }
    }
    return count;
}

BOOL partyboard_legacy_jump(s32 from, s32 to)
{
    for (const auto [a, b] : { std::pair(from, to), std::pair(to, from) }) { // also when walking backwards
        const Row *r = row(a);
        for (int i = 0; r != nullptr && i < 4; i++) {
            if (r->links[i] == b && (r->jumps >> i & 1)) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

s32 partyboard_legacy_space(s32 original)
{
    const Row *rows = g_open.board >= 0 ? kBoards[g_open.board].rows : nullptr;
    for (int i = 0; rows != nullptr && i < kBoards[g_open.board].count; i++) {
        if (rows[i].a == original && own_space(rows[i])) {
            return i + 1;
        }
    }
    return 0;
}

s32 partyboard_legacy_original(s32 space)
{
    const Row *r = row(space);
    return r != nullptr && own_space(*r) ? r->a : -1;
}

void partyboard_legacy_place(s32 original, Vec *pos)
{
    *pos = original >= 0 && (size_t)original < g_open.places.size() ? out(g_open.places[(size_t)original]) : Vec {};
}

s32 partyboard_legacy_prop(LegacyProp prop)
{
    return DATADIR_BOARD | kPropFile | prop;
}

u32 partyboard_legacy_say(const char *text, BOOL portrait)
{
    static u32 count;
    static const bool test = std::getenv("PARTYBOARD_DX_TEST") != nullptr;
    if (test) {
        std::string one = text;
        std::replace(one.begin(), one.end(), '\n', ' ');
        std::printf("DX says: turn %d player %d (%d coins, %d stars): %s\n", GWSystem.turn, GWSystem.player_curr, GWPlayer[GWSystem.player_curr].coins,
            GWPlayer[GWSystem.player_curr].stars, one.c_str());
    }
    std::string &out = g_say[count % std::size(g_say)];
    const std::string start = portrait ? "    " : "";
    out = "\x0b" + start;
    std::string word;
    const auto flush = [&] {
        const size_t from = word.find_first_not_of(' '), to = word.find_last_not_of(' ');
        if (from == std::string::npos) {
            out += std::string(word.size(), '\x10');
        }
        else {
            out += std::string(from, '\x10') + letters(word.substr(from, to + 1 - from)) + std::string(word.size() - 1 - to, '\x10');
        }
        word.clear();
    };
    for (const char *p = text; *p; p++) {
        switch (*p) {
            case '\n': flush(); out += "\n" + start; break;
            case '~': flush(); out += "\xff" + start; break;
            case '|': flush(); out += "  \x0f"; break;
            case '{': flush(); out += "\x1e\x03"; break;
            case '}': flush(); out += "\x1e\x08"; break;
            case '#': {
                flush();
                const bool number = p[1] >= '1' && p[1] <= '4';
                out += '\x1f';
                out += number ? static_cast<char>(*++p - '0') : '\x01';
                break;
            }
            default: word += *p; break;
        }
    }
    flush();
    // The last page waits for a button like the others, unless it asks something
    if (out.back() != '\xff' && std::strchr(text, '|') == nullptr) out += '\xff';
    return 0x1B0000 | (LEGACY_TEXT_SAY + count++ % static_cast<u32>(std::size(g_say)));
}

s32 partyboard_legacy_event(s32 space)
{
    const Row *r = row(space);
    return r != nullptr ? r->event : 0;
}

const LegacyGround *partyboard_legacy_ground(void)
{
    return g_open.board >= 0 ? &g_open.ground : nullptr;
}

void partyboard_legacy_view(const Vec *target, f32 zoom, f32 fov, f32 aspect, f32 nnear, f32 ffar, LegacyView *view)
{
    const Open &o = g_open;
    if (zoom < 3200) { // the pictures are not made for being looked at as closely as this game's boards
        zoom = 3200 - (3200 - zoom) * 0.6f;
    }
    // how much of the picture is in view, and not beyond its edges
    const float tall = std::tan(fov * kDegree / 2) * zoom; // from the middle to the top
    V at { target->x, target->y, target->z };
    float x, y;
    project(o, at, x, y);
    const float half = o.focal * tall / -dot(at - o.eye, o.back);
    const auto inside = [](float v, float h, float size) { return h * 2 >= size ? size / 2 : std::clamp(v, h, size - h); };
    at = place(o, inside(x, half * aspect, (float)o.picture.width), inside(y, half, (float)o.picture.height), at.y);

    // One game has its pictures from so far away that places in front of the camera would lose their decimals. Nearer on
    // the same line, everything on the ground still is where it is in the picture.
    const V eye = o.eye * std::min(1.f, 23000 / length(o.eye));
    const V line = at - eye;
    const float distance = length(line);
    const float farther = distance / zoom;
    g_depth = farther;
    view->pos = out(eye);
    view->up = out(o.up);
    view->target = out(at);
    view->fov = 2 * std::atan(tall / distance) / kDegree;
    view->nnear = nnear * farther;
    view->ffar = ffar * farther;
    view->rot = { std::asin(line.y / distance) / kDegree, std::atan2(-line.x, -line.z) / kDegree, 0 };
}

f32 partyboard_legacy_depth(void)
{
    return g_depth;
}

void partyboard_legacy_depth_reset(void)
{
    g_depth = 1;
}

void partyboard_legacy_menu(BOOL open)
{
    if (open) {
        g_views.start(0);
    }
    else {
        g_views.stop();
    }
}

const u8 *partyboard_legacy_picture(s32 legacy, LegacyPicture kind, s32 *width, s32 *height)
{
    static std::map<int, GeniePicture> signs;
    const GeniePicture *p = nullptr;
    if (kind == LEGACY_PICTURE_LOGO) {
        static const GeniePicture logo = [] {
            GeniePicture l;
            partyboard_art_rgba("n64-logo.png", l);
            return l;
        }();
        p = &logo;
    }
    else if (legacy < 0 || legacy >= LEGACY_BOARD_NUM) {
        return nullptr;
    }
    else if (kind == LEGACY_PICTURE_BOARD) {
        g_views.want(legacy);
        p = g_views.get(legacy);
    }
    else {
        auto it = signs.find(legacy);
        if (it == signs.end()) {
            GeniePicture s = sign(legacy);
            if (s.width == 0) {
                return nullptr; // its ROM may still come
            }
            it = signs.emplace(legacy, n64::fit(s, 512, 256, 4)).first;
        }
        p = &it->second;
    }
    if (p == nullptr || p->rgba.empty()) {
        return nullptr;
    }
    *width = p->width;
    *height = p->height;
    return p->rgba.data();
}

BOOL partyboard_legacy_file(s32 dataNum, void **data, u32 *size)
{
    const s32 legacy = GWLegacyGet();
    if (legacy < 0 || g_open.board != legacy) {
        return FALSE;
    }
    if ((dataNum & ~0xFFF) == (s32)(DATADIR_BOARD | kPropFile) && (dataNum & 0xFFF) < LEGACY_PROP_NUM) {
        auto &file = g_files[dataNum];
        const PropSource &source = kProps[dataNum & 0xFFF];
        const auto rom = n64::rom(source.game);
        if (file.empty() && rom != nullptr) {
            n64::Form form;
            if (!form.load(rom->file(source.directory, source.file)) || !n64::prop_build(form, source.look, file)) {
                Log.error("Cannot read the model {}/{} of {}", source.directory, source.file, kGameNames[source.game]);
                file.clear();
            }
        }
        if (file.empty()) {
            return FALSE;
        }
        *data = file.data();
        *size = (u32)file.size();
        return TRUE;
    }
    if (dataNum != (s32)(DATADIR_BOARD | (0x57 + kBoards[legacy].theme))) { // the sign of the board that lends its host
        return FALSE;
    }
    auto &file = g_files[dataNum];
    if (file.empty()) {
        file = n64::picture_file(n64::fit(sign(legacy), 256, 192, 2));
    }
    *data = file.data();
    *size = (u32)file.size();
    return TRUE;
}

// A sprite's file with the board's sign on it, for the panel with the settings
const void *partyboard_legacy_plate(s32 legacy, u32 *size)
{
    static std::map<int, std::vector<uint8_t>> plates;
    if (legacy < 0 || legacy >= LEGACY_BOARD_NUM) {
        return nullptr;
    }
    auto &file = plates[legacy];
    if (file.empty()) {
        file = n64::picture_file(n64::fit(sign(legacy), 336, 176, 2));
    }
    *size = (u32)file.size();
    return file.data();
}

const char *partyboard_legacy_message(u32 id)
{
    if (id >> 16 == 0x1B && (id & 0xFFFF) >= LEGACY_TEXT_MINIGAME && (id & 0xFFFF) < LEGACY_TEXT_MINIGAME + (u32)partyboard_n64mg_num()) {
        static std::map<u32, std::string> names;
        std::string &name = names[id & 0xFFFF];
        if (name.empty()) name = "\x0b" + letters(partyboard_n64mg_name((s32)(id & 0xFFFF) - LEGACY_TEXT_MINIGAME));
        return name.c_str();
    }
    if (id >> 16 == 0x1B && (id & 0xFFFF) >= LEGACY_TEXT_SAY && (id & 0xFFFF) < LEGACY_TEXT_SAY + std::size(g_say)) {
        return g_say[(id & 0xFFFF) - LEGACY_TEXT_SAY].c_str();
    }
    if ((id & 0xFFFF) >= LEGACY_TEXT_NAME && (id & 0xFFFF) <= LEGACY_TEXT_HINT) {
        return menu_text(id & 0xFFFF);
    }
    const s32 legacy = GWLegacyGet();
    if (legacy == LEGACY_ETERNAL_STAR && id >> 16 == 0xC && (id & 0xFFFF) < 54 && (id & 0xFFFF) % 9 < 5) { // Baby Bowser has the Star here
        // built once per price: the window keeps the pointer while it writes
        static std::string baby[5];
        static s32 built = -1;
        if (built != BoardModsStarPriceGet()) {
            built = BoardModsStarPriceGet();
            const std::string price = letters(std::to_string(built));
            const std::string star = "\x1e\x07" + letters("Star") + "\x1e\x08", coins = "\x1e\x05" + price + "\x10" + letters("coins") + "\x1e\x08";
            baby[0] = "\x0b    " + letters("Nyah nyah! I've got the") + "\x10" + star + "\x82\n    " + letters("and you don't!") + "\xff";
            baby[1] = "\x0b    " + letters("Want to play dice for it?") + "\n    " + letters("That's") + "\x10" + coins + "\xc2\n      \x0f" + letters("Yes") + "  \x0e\x13\x10x\x10" + price
                + "\n      \x0f" + letters("No") + "\n      \x0f" + letters("View Map");
            baby[2] = "\x0b    " + letters("Without") + "\x10" + coins + "\x10" + letters("I won't play with") + "\n    " + letters("you. Come back when you're rich!") + "\xff";
            baby[4] = "\x0b    " + letters("Scared? Ha! I knew it!") + "\xff";
        }
        return baby[(id & 0xFFFF) % 9].empty() ? nullptr : baby[(id & 0xFFFF) % 9].c_str();
    }
    if (id >> 16 != 0x15 || legacy < 0 || g_open.board != legacy) {
        return nullptr;
    }
    const s32 theme = kBoards[legacy].theme;
    return id == 0x150001u + theme ? g_text[0].c_str() : id == 0x150007u + theme ? g_text[1].c_str() : nullptr;
}

} // extern "C"
