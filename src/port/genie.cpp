#include "port/genie.h"
#include "port/n64.h"

#include "character_files.h"
#include "disc_file.h"
#include "genie_art.h"
#include "genie_props.h"
#include "puppet.hpp"

extern "C" {
#include "datadir_enum.h"
#include "dolphin/dvd.h"
#include "game/data.h"
s32 partyboard_data_entrynum(s32 dataNum);
}

#include <aurora/lib/logging.hpp>

#include <algorithm>
#include <map>
#include <vector>

namespace {

aurora::Module Log("partyboard::genie");

s16 sSlots[GUEST_NUM] = { GENIE_SLOT_NONE, GENIE_SLOT_NONE, GENIE_SLOT_NONE, GENIE_SLOT_NONE };
std::map<s32, std::vector<u8>> sFiles;

u32 be32(const u8 *p) { return static_cast<u32>(p[0]) << 24 | static_cast<u32>(p[1]) << 16 | static_cast<u32>(p[2]) << 8 | p[3]; }

// Straight from the disc and without the game's memory, so that it makes no difference to the game when it happens
bool read_disc(s32 entry, u32 offset, u32 size, std::vector<u8> &out)
{
    DVDFileInfo file;
    if (!DVDFastOpen(entry, &file)) {
        return false;
    }
    const u32 from = offset & ~31u;
    const u32 length = (offset - from + size + 31) & ~31u;
    std::vector<u8> raw(length + 32);
    u8 *aligned = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(raw.data()) + 31) & ~static_cast<uintptr_t>(31));
    const s32 got = DVDReadPrio(&file, aligned, static_cast<s32>(length), static_cast<s32>(from), 2);
    DVDClose(&file);
    if (got < static_cast<s32>(offset - from + size)) {
        return false;
    }
    out.assign(aligned + (offset - from), aligned + (offset - from + size));
    return true;
}

} // namespace

std::vector<u8> disc_file(s32 dataNum)
{
    const s32 entry = partyboard_data_entrynum(dataNum);
    const u32 index = static_cast<u32>(dataNum) & 0xFFFF;
    std::vector<u8> head, data;
    DVDFileInfo info;
    if (!DVDFastOpen(entry, &info)) {
        return {};
    }
    const u32 length = info.length;
    DVDClose(&info);
    if (!read_disc(entry, 0, 4, head) || index >= be32(head.data())) {
        return {};
    }
    const u32 count = be32(head.data());
    if (!read_disc(entry, 4 + 4 * index, index + 1 < count ? 8 : 4, head)) {
        return {};
    }
    const u32 from = be32(head.data());
    const u32 to = index + 1 < count ? be32(head.data() + 4) : length;
    if (to < from + 8 || to > length || !read_disc(entry, from, to - from, data)) {
        return {};
    }
    std::vector<u8> out((be32(data.data()) + 1024 + 31) & ~31u);
    data.resize(data.size() + 64);
    const u32 size = be32(data.data());
    HuDecodeData(data.data() + 8, out.data(), static_cast<s32>(size), static_cast<s32>(be32(data.data() + 4)));
    out.resize(size);
    return out;
}

namespace {

const s32 kModels[8][3] = {
    { DATADIR_MARIOMDL0, DATADIR_MARIOMDL1, DATADIR_MARIO },
    { DATADIR_LUIGIMDL0, DATADIR_LUIGIMDL1, DATADIR_LUIGI },
    { DATADIR_PEACHMDL0, DATADIR_PEACHMDL1, DATADIR_PEACH },
    { DATADIR_YOSHIMDL0, DATADIR_YOSHIMDL1, DATADIR_YOSHI },
    { DATADIR_WARIOMDL0, DATADIR_WARIOMDL1, DATADIR_WARIO },
    { DATADIR_DONKEYMDL0, DATADIR_DONKEYMDL1, DATADIR_DONKEY },
    { DATADIR_DAISYMDL0, DATADIR_DAISYMDL1, DATADIR_DAISY },
    { DATADIR_WALUIGIMDL0, DATADIR_WALUIGIMDL1, DATADIR_WALUIGI },
};

} // namespace

bool character_is_model(s32 dataNum, s16 charNo)
{
    const s32 dir = dataNum & ~0xFFFF;
    const s32 index = dataNum & 0xFFFF;
    if (charNo < 0 || charNo >= 8) {
        return false;
    }
    const s32 *dirs = kModels[charNo];
    return (dir == dirs[0] && index == 0) || (dir == dirs[1] && index < 3) || (dir == dirs[2] && index < 5);
}

namespace {

const std::vector<u8> &genie_on_disc() // his model from the Magic Lamp
{
    static std::vector<u8> genie;
    if (genie.empty()) {
        genie = disc_file(DATADIR_BOARD | 124);
    }
    return genie;
}

// Where the disc has the others: they are the hosts of boards
constexpr s32 kHost[GUEST_NUM] = { 0, DATADIR_BGUEST | 0, DATADIR_BGUEST | 18, DATADIR_BGUEST | 33 };

const partyboard::Puppet *puppet(s16 guest)
{
    static partyboard::Puppet puppets[GUEST_NUM];
    static bool tried[GUEST_NUM];
    if (!tried[guest]) {
        tried[guest] = true;
        if (!partyboard::puppet_from_disc(guest, disc_file(kHost[guest]), puppets[guest])) {
            Log.error("Cannot read the model of guest {}", guest);
            puppets[guest] = {};
        }
    }
    return puppets[guest].faces.empty() ? nullptr : &puppets[guest];
}

std::vector<u8> make_model(s16 guest, s32 dataNum)
{
    const std::vector<u8> base = disc_file(dataNum);
    std::vector<u8> out;
    if (!base.empty() && partyboard_skin_get(GUEST_CHARNO(guest)) != N64_LOOK_USUAL && guest_old_model(guest, base, out)) {
        return out;
    }
    if (!base.empty() && guest != GUEST_GENIE && puppet(guest) != nullptr
        && partyboard::puppet_build(*puppet(guest), partyboard::puppet_plan(guest, false), base.data(), base.size(), out)) {
        return out;
    }
    const std::vector<u8> &genie = genie_on_disc();
    if (guest != GUEST_GENIE || genie.empty() || base.empty() || !genie_model_build(base.data(), base.size(), genie.data(), genie.size(), out)) {
        Log.error("Cannot make guest {} from {:#x}", guest, dataNum);
        out.clear();
    }
    return out;
}

const CharacterArt kArt[] = {
    { DATADIR_BOARD | 30, 1, { GENIE_ART_HAND } },
    { DATADIR_BOARD | 46, 1, { GENIE_ART_ROUND } },
    { DATADIR_BOARD | 59, 1, { GENIE_ART_HEAD_BIG } },
    { DATADIR_BOARD | 67, 1, { GENIE_ART_SIGN } },
    { DATADIR_MGCONST | 0, 1, { GENIE_ART_HEAD } },
    { DATADIR_MGCONST | 12, 1, { GENIE_ART_HEAD } },
    { DATADIR_MGCONST | 56, 1, { GENIE_ART_HAND } },
    { DATADIR_M447 | 44, 1, { GENIE_ART_HEAD } },
    { DATADIR_RESULT | 34, 3, { GENIE_ART_RESULT, GENIE_ART_RESULT_GLAD, GENIE_ART_RESULT_SAD } },
    { DATADIR_BKUJIYA | 21, 1, { GENIE_ART_OVAL } },
    { DATADIR_BLAST5 | 0, 1, { GENIE_ART_OVAL } },
    { DATADIR_BPAUSE | 0, 0, { GENIE_ART_CARD }, true },
    { DATADIR_MENT | 26, 1, { GENIE_ART_CARD } },
    { DATADIR_MENT | 49, 1, { GENIE_ART_CARD } },
    { DATADIR_MENT | 78, 1, { GENIE_ART_CARD } },
    { DATADIR_MSTORY3 | 85, 1, { GENIE_ART_CARD } },
    { DATADIR_MSTORY3 | 122, 0, { GENIE_ART_NAME } },
    { DATADIR_MGMODE | 16, 1, { GENIE_ART_CARD } },
    { DATADIR_MGMODE | 74, 1, { GENIE_ART_SQUARE } },
    { DATADIR_MGMODE | 103, 1, { GENIE_ART_CARD } },
    { DATADIR_MGMODE | 126, 1, { GENIE_ART_CARD } },
    { DATADIR_MPEX | 62, 1, { GENIE_ART_SQUARE } },
    { DATADIR_MPEX | 76, 1, { GENIE_ART_CARD } },
    { DATADIR_MPEX | 107, 1, { GENIE_ART_CARD } },
    { DATADIR_M404 | 26, 1, { GENIE_ART_TINT } },
    { DATADIR_M459 | 50, 1, { GENIE_ART_BELL } },
};
constexpr s16 kHandCharacter = 5; // Donkey Kong's hand has no glove either
constexpr s16 kWario = 4, kYoshi = 3;

} // namespace

bool character_art_find(s32 dataNum, s16 charNo, const CharacterArt *&art, s32 &which)
{
    if (charNo < 0 || charNo >= 8) {
        return false;
    }
    for (const CharacterArt &a : kArt) {
        const s32 from = a.first + charNo * a.each;
        if ((dataNum >> 16) == (a.first >> 16) && dataNum >= from && dataNum < from + std::max<s32>(a.each, 1)) {
            art = &a;
            which = dataNum - from;
            return true;
        }
    }
    return false;
}

namespace {

const GenieShape *guest_shape(s16 guest)
{
    static GenieShape shapes[GUEST_NUM];
    static bool tried[GUEST_NUM];
    if (partyboard_skin_get(GUEST_CHARNO(guest)) != N64_LOOK_USUAL && guest_old_shape(guest) != nullptr) {
        return guest_old_shape(guest);
    }
    GenieShape &shape = shapes[guest];
    if (!tried[guest]) {
        tried[guest] = true;
        const bool good = guest == GUEST_GENIE ? !genie_on_disc().empty() && genie_shape_read(genie_on_disc().data(), genie_on_disc().size(), shape)
                                               : puppet(guest) != nullptr && partyboard::puppet_shape(*puppet(guest), guest == GUEST_BOO ? 0 : 62, shape);
        if (!good) {
            Log.error("Cannot draw guest {}", guest);
            shape = {};
        }
        shape.style = guest_style(guest);
    }
    return shape.triangles.empty() ? nullptr : &shape;
}

// Models that every character has one of: the file of a character is first + step * place. His is made from Wario's, unless source says so.
struct Prop {
    s32 first;
    s32 step;
    GenieProp prop;
    s16 source = kWario;
    s16 place[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
};
const Prop kProps[] = {
    { DATADIR_BLAST5 | 13, 1, GENIE_PROP_HEAD },
    { DATADIR_BKOOPASUIT | 0, 3, GENIE_PROP_HEAD_MODEL },
    { DATADIR_BKUJIYA | 9, 1, GENIE_PROP_HAND_MODEL, kHandCharacter },
    { DATADIR_M404 | 1, 1, GENIE_PROP_TINT },
    { DATADIR_M404 | 11, 1, GENIE_PROP_CLIP, kYoshi },
    { DATADIR_M406 | 0, 2, GENIE_PROP_TINT },
    { DATADIR_M406 | 1, 2, GENIE_PROP_TINT },
    { DATADIR_M406 | 16, 2, GENIE_PROP_TINT },
    { DATADIR_M406 | 17, 2, GENIE_PROP_TINT },
    { DATADIR_M406 | 69, 1, GENIE_PROP_HEAD_MODEL },
    { DATADIR_M407 | 5, 1, GENIE_PROP_TINT },
    { DATADIR_M407 | 13, 1, GENIE_PROP_TINT },
    { DATADIR_M408 | 2, 1, GENIE_PROP_BALLOON },
    { DATADIR_M410 | 0, 1, GENIE_PROP_TINT },
    { DATADIR_M411 | 1, 1, GENIE_PROP_PICTURE },
    { DATADIR_M413 | 13, 1, GENIE_PROP_FACES },
    { DATADIR_M413 | 21, 1, GENIE_PROP_CHUTE },
    { DATADIR_M417 | 6, 1, GENIE_PROP_TINT },
    { DATADIR_M421 | 6, 1, GENIE_PROP_TINT },
    { DATADIR_M421 | 14, 1, GENIE_PROP_TINT },
    { DATADIR_M421 | 22, 1, GENIE_PROP_TINT },
    { DATADIR_M421 | 30, 1, GENIE_PROP_HEAD_MODEL },
    { DATADIR_M422 | 30, 1, GENIE_PROP_CORK, kWario, { 0, 1, 2, 3, 4, 5, 7, 6 } },
    { DATADIR_M424 | 0, 2, GENIE_PROP_TINT },
    { DATADIR_M424 | 1, 2, GENIE_PROP_TINT },
    { DATADIR_M435 | 27, 1, GENIE_PROP_TINT, kWario, { 0, 1, 3, 2, 5, 4, 6, 7 } },
    { DATADIR_M443 | 5, 2, GENIE_PROP_DRAGSTER },
    { DATADIR_M443 | 6, 2, GENIE_PROP_TINT },
    { DATADIR_M444 | 36, 1, GENIE_PROP_ICON },
    { DATADIR_M446 | 10, 1, GENIE_PROP_HAND_MODEL, kHandCharacter },
    { DATADIR_M446 | 18, 1, GENIE_PROP_HAND, kHandCharacter },
    { DATADIR_M448 | 9, 1, GENIE_PROP_BADGE, kWario, { 0, 1, 2, 3, 4, 5, 7, 6 } },
    { DATADIR_M458 | 28, 1, GENIE_PROP_HEAD_SMALL },
    { DATADIR_M459 | 6, 1, GENIE_PROP_TINT },
};

const Prop *find_prop(s16 slot, s32 dataNum)
{
    for (const Prop &p : kProps) {
        if (slot != GENIE_SLOT_NONE && dataNum == p.first + p.step * p.place[slot]) {
            return &p;
        }
    }
    return nullptr;
}

std::vector<u8> make_prop(s16 guest, s32 dataNum, const Prop &p)
{
    const GenieShape *shape = guest_shape(guest);
    std::vector<u8> out = disc_file(p.first + p.step * p.place[p.source]);
    std::vector<std::vector<u8>> others;
    for (s32 i = 0; p.prop == GENIE_PROP_PICTURE && i < 8; i++) {
        others.push_back(disc_file(p.first + p.step * i));
    }
    if (p.prop == GENIE_PROP_HEAD_MODEL) {
        const std::vector<u8> base = out;
        const bool good = !base.empty()
            && (guest == GUEST_GENIE ? genie_head_build(base.data(), base.size(), genie_on_disc().data(), genie_on_disc().size(), out)
                                     : puppet(guest) != nullptr && partyboard::puppet_head_build(*puppet(guest), base.data(), base.size(), out));
        if (!good) {
            Log.error("Cannot make the head of guest {} from {:#x}", guest, dataNum);
            out.clear();
        }
        return out;
    }
    if (shape == nullptr || out.empty() || !genie_prop_apply(*shape, p.prop, out, others)) {
        Log.error("Cannot make guest {}'s version of {:#x}", guest, dataNum);
        out.clear();
    }
    return out;
}

// Onto out, which another guest may be on already
bool make_art(s16 guest, s16 slot, s32 dataNum, const CharacterArt &art, s32 which, std::vector<u8> &out)
{
    if (guest_shape(guest) == nullptr) {
        return false;
    }
    const GenieShape &shape = *guest_shape(guest);
    std::vector<std::vector<u8>> others;
    if (art.art[which] == GENIE_ART_SIGN) {
        for (s32 i = 0; i < 8; i++) {
            others.push_back(disc_file(art.first + i));
        }
    }
    if (art.art[which] == GENIE_ART_HAND || art.art[which] == GENIE_ART_BELL) {
        others.push_back(disc_file(art.first + kHandCharacter));
    }
    if (art.art[which] == GENIE_ART_TINT) {
        others.push_back(disc_file(art.first + kWario));
    }
    bool good;
    if (art.art[which] == GENIE_ART_NAME) { // the names in one picture, and then the characters, the last one first
        good = genie_art_apply(shape, GENIE_ART_NAME, 0, out, others, slot) && genie_art_apply(shape, GENIE_ART_BUST, 8 - slot, out, others);
    }
    else {
        good = genie_art_apply(shape, art.art[which], art.inOneFile ? slot : -1, out, others);
    }
    if (!good) {
        Log.error("Cannot draw guest {} into {:#x}", guest, dataNum);
    }
    return good;
}

// The file with everything of the guests on it that belongs there. Empty if there is nothing of them.
std::vector<u8> make_file(s32 dataNum)
{
    std::vector<u8> out;
    const CharacterArt *art = nullptr;
    s32 which = 0;
    if (dataNum & 0x8000) { // GUEST_DATANUM
        const s16 guest = dataNum >> 12 & 3;
        const s32 num = (dataNum & ~0xFFFF) | (dataNum & GUEST_DATANUM_FILE);
        if (character_art_find(num, 0, art, which)) {
            out = disc_file(num);
            if (!make_art(guest, 0, num, *art, which, out)) {
                out.clear();
            }
        }
        return out;
    }
    for (s16 guest = 0; guest < GUEST_NUM; guest++) {
        const s16 slot = sSlots[guest];
        if (slot == GENIE_SLOT_NONE) {
            continue;
        }
        if (const Prop *prop = find_prop(slot, dataNum)) {
            return make_prop(guest, dataNum, *prop);
        }
        if (character_is_model(dataNum, slot)) {
            return make_model(guest, dataNum);
        }
        if (character_art_find(dataNum, slot, art, which)) {
            std::vector<u8> next = out.empty() ? disc_file(dataNum) : out;
            if (make_art(guest, slot, dataNum, *art, which, next)) {
                out = std::move(next);
            }
        }
    }
    return out;
}

} // namespace

const GuestStyle &guest_style(int guest)
{
    static const GuestStyle styles[GUEST_NUM] = {
        {},
        { "TOAD", { 92, 170, 250 }, { 255, 206, 163 }, { -38, 0, 850, 1040 } },
        { "BOO", { 236, 236, 244 }, { 250, 250, 255 }, { -18, 0, 930, 780 }, true },
        { "KOOPA KID", { 240, 132, 28 }, { 250, 190, 40 }, { -58, -10, 850, 1060 } },
    };
    return styles[std::clamp(guest, 0, GUEST_NUM - 1)];
}

void guest_look_changed()
{
    sFiles.clear();
}

extern "C" {

s16 partyboard_guest_slot(s16 guest)
{
    return guest >= 0 && guest < GUEST_NUM ? sSlots[guest] : GENIE_SLOT_NONE;
}

void partyboard_guest_slot_set(s16 guest, s16 charNo)
{
    if (guest < 0 || guest >= GUEST_NUM) {
        return;
    }
    if (charNo < 0 || charNo >= 8) {
        charNo = GENIE_SLOT_NONE;
    }
    if (charNo != sSlots[guest]) {
        sSlots[guest] = charNo;
        Log.info("{} has the place of character {}", guest_style(guest).name, charNo);
        sFiles.clear();
    }
}

void partyboard_guests_clear(void)
{
    for (s16 guest = 0; guest < GUEST_NUM; guest++) {
        partyboard_guest_slot_set(guest, GENIE_SLOT_NONE);
    }
}

s16 partyboard_guest_at(s16 charNo)
{
    for (s16 guest = 0; guest < GUEST_NUM; guest++) {
        if (charNo != GENIE_SLOT_NONE && sSlots[guest] == charNo) {
            return guest;
        }
    }
    return GUEST_NONE;
}

const char *partyboard_guest_name(s16 charNo)
{
    return guest_style(partyboard_guest_at(charNo)).name;
}

const char *partyboard_guest_message(u32 id, const void *mess)
{
    // The game's letters: 0x10 is a space, 0x82 a comma, 0x85 a full stop
    static const char *const about[GUEST_NUM] = {
        "\x0b" "\x1e\x03" "Genie\x1e\x08\x10" "comes\x10" "from\x10" "the\x10" "Magic\x10" "Lamp\x82\nand\x10" "now\x10" "he\x10" "wants\x10" "to\x10" "play\x10" "too\x85",
        "\x0b" "\x1e\x03" "Toad\x1e\x08\x10" "knows\x10" "every\x10" "game\x85\nHe\x10" "has\x10" "hosted\x10" "most\x10" "of\x10" "them\x85",
        "\x0b" "\x1e\x03" "Boo\x1e\x08\x10" "keeps\x10" "what\x10" "he\x10" "steals\x82\nnow\x10" "that\x10" "he\x10" "plays\x10" "himself\x85",
        "\x0b" "\x1e\x03" "Koopa\x10" "Kid\x1e\x08\x10" "slipped\x10" "away\x10" "from\nBowser\x10" "to\x10" "join\x10" "the\x10" "party\x85",
    };
    static const char *const names[GUEST_NUM] = { "\x0b" "Genie", "\x0b" "Toad", "\x0b" "Boo", "\x0b" "Koopa\x10" "Kid" };
    if (id >= GUEST_MESS_ABOUT(0) && id < GUEST_MESS_ABOUT(GUEST_NUM)) {
        return about[id - GUEST_MESS_ABOUT(0)];
    }
    if (id == N64_MESS_SELECT) { // the button hints of the character select, with one more
        return "\x0b" "\x0e\x01\x1d\x10" "Select\x1d \x0e\x03\x1d\x10" "Choose\x1d \x0e\x05\x1d\x10" "Change\x10" "Skin\x1d \x0e\x04\x1d\x10" "Return\x1d";
    }
    if (mess != nullptr && id < 16 && partyboard_guest_at(static_cast<s16>(id % 8)) != GUEST_NONE) {
        const char *name = names[partyboard_guest_at(static_cast<s16>(id % 8))];
        return *static_cast<const char *>(mess) == '\x0b' ? name : name + 1;
    }
    return nullptr;
}

void partyboard_guests_place(s16 charNo[4])
{
    // Four places are always enough: whoever isn't a guest has at most one of these. The first ones are those whose
    // animations fit him best. Boo comes last, he has no legs.
    static const s16 order[GUEST_NUM][4] = { { 4, 0, 1, 7 }, { 0, 1, 4, 7 }, { 7, 1, 0, 4 }, { 4, 0, 1, 7 } };
    static const s16 turn[GUEST_NUM] = { GUEST_KOOPA_KID, GUEST_GENIE, GUEST_TOAD, GUEST_BOO };
    s16 slots[GUEST_NUM] = { GENIE_SLOT_NONE, GENIE_SLOT_NONE, GENIE_SLOT_NONE, GENIE_SLOT_NONE };
    for (const s16 guest : turn) {
        s16 *at = std::find(charNo, charNo + 4, GUEST_CHARNO(guest));
        if (at == charNo + 4) {
            continue;
        }
        for (const s16 o : order[guest]) {
            if (std::find(charNo, charNo + 4, o) == charNo + 4) {
                *at = slots[guest] = o;
                break;
            }
        }
    }
    for (s16 guest = 0; guest < GUEST_NUM; guest++) {
        partyboard_guest_slot_set(guest, slots[guest]);
    }
}

GXColor partyboard_guest_color(s16 charNo, GXColor color, u8 brightest)
{
    const s16 guest = partyboard_guest_at(charNo);
    if (guest != GUEST_NONE) {
        const float *own = guest_style(guest).color;
        const float most = std::max({ own[0], own[1], own[2] });
        color.r = static_cast<u8>(brightest * own[0] / most);
        color.g = static_cast<u8>(brightest * own[1] / most);
        color.b = static_cast<u8>(brightest * own[2] / most);
    }
    return color;
}

s32 partyboard_guest_voice(s32 seId, s16 *pitch)
{
    static const s16 host[GUEST_NUM][2] = { { 0, 0 }, { 0x36, 0x38 }, { 0x4B, 0x4D }, { 0x3E, 0x3F } }; // glad and not
    s16 charNo = GENIE_SLOT_NONE;
    s32 id = 0;
    *pitch = 0;
    if (seId >= 0x100 && seId < 0x300) {
        charNo = static_cast<s16>((seId - 0x100) >> 6);
        id = seId & 0x3F;
    }
    else if (seId >= 0x6D && seId < 0x7D) {
        charNo = static_cast<s16>((seId - 0x6D) & 7);
        id = 0x24;
    }
    const s16 guest = partyboard_guest_at(charNo);
    if (guest == GUEST_NONE) {
        return seId;
    }
    if (guest == GUEST_GENIE) {
        *pitch = -5500;
        return seId;
    }
    if (id < 0x20) { // steps and the like
        return guest == GUEST_BOO && (id == 1 || id == 5 || id == 0xD) ? -1 : seId;
    }
    const bool glad = id == 0x20 || id == 0x22 || id == 0x24 || id == 0x26 || id == 0x27 || id == 0x29 || id == 0x2B;
    return host[guest][!glad];
}

static const s16 kCells[2][SELECT_COLUMNS] = {
    { 0, 1, 2, 3, GUEST_CHARNO(GUEST_TOAD), GUEST_CHARNO(GUEST_GENIE) },
    { 4, 5, 6, 7, GUEST_CHARNO(GUEST_BOO), GUEST_CHARNO(GUEST_KOOPA_KID) },
};

s16 partyboard_select_column(s16 cell)
{
    for (const auto &row : kCells) {
        const s16 *at = std::find(row, row + SELECT_COLUMNS, cell);
        if (at != row + SELECT_COLUMNS) {
            return static_cast<s16>(at - row);
        }
    }
    return 0;
}

s16 partyboard_select_row(s16 cell)
{
    return std::find(kCells[1], kCells[1] + SELECT_COLUMNS, cell) != kCells[1] + SELECT_COLUMNS;
}

s16 partyboard_select_next(s16 cell)
{
    if (cell == 7) {
        return GUEST_CHARNO(0);
    }
    return cell == GUEST_CHARNO(GUEST_NUM - 1) ? 0 : static_cast<s16>(cell + 1);
}

s16 partyboard_select_move(const s32 cells[4], s16 player, s16 dx, s16 dy, u8 taken)
{
    const s16 from = static_cast<s16>(cells[player]);
    for (s32 way = 0; way < 3; way++) { // where both directions lead nowhere, one of them will do
        const s32 x = way == 2 ? 0 : dx, y = way == 1 ? 0 : dy;
        s32 column = partyboard_select_column(from), row = partyboard_select_row(from);
        while (x != 0 || y != 0) {
            const s32 c = std::clamp<s32>(column + x, 0, SELECT_COLUMNS - 1), r = std::clamp<s32>(row + y, 0, 1);
            if (c == column && r == row) {
                break;
            }
            column = c;
            row = r;
            const s16 cell = kCells[row][column];
            bool open = true;
            for (s32 i = 0; i < 4; i++) {
                open &= i == player || !(taken & 1 << i) || cells[i] != cell;
            }
            if (open) {
                return cell;
            }
        }
    }
    return from;
}

BOOL partyboard_guest_file(s32 dataNum, void **data, u32 *size)
{
    if ((dataNum & 0xC000) == 0xC000) { // see partyboard_legacy_prop
        return FALSE;
    }
    if (!(dataNum & 0x8000) && std::all_of(std::begin(sSlots), std::end(sSlots), [](s16 s) { return s == GENIE_SLOT_NONE; })) {
        return FALSE;
    }
    auto it = sFiles.find(dataNum);
    if (it == sFiles.end()) {
        it = sFiles.emplace(dataNum, make_file(dataNum)).first;
    }
    if (it->second.empty()) {
        return FALSE;
    }
    *data = it->second.data();
    *size = static_cast<u32>(it->second.size());
    return TRUE;
}

}
