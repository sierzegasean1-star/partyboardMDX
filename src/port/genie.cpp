#include "port/genie.h"
#include "port/n64.h"

#include "character_files.h"
#include "disc_file.h"
#include "genie_art.h"
#include "genie_props.h"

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

s16 sSlot = GENIE_SLOT_NONE;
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

std::vector<u8> make_model(s32 dataNum)
{
    const std::vector<u8> &genie = genie_on_disc();
    const std::vector<u8> base = disc_file(dataNum);
    std::vector<u8> out;
    if (partyboard_skin_is(GENIE_CHARNO) && !base.empty() && genie_old_model(base, out)) {
        return out;
    }
    if (genie.empty() || base.empty() || !genie_model_build(base.data(), base.size(), genie.data(), genie.size(), out)) {
        Log.error("Cannot make the genie's model from {:#x}", dataNum);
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

const GenieShape *genie_shape()
{
    static GenieShape shape;
    if (partyboard_skin_is(GENIE_CHARNO) && genie_old_shape() != nullptr) {
        return genie_old_shape();
    }
    if (shape.triangles.empty() && (genie_on_disc().empty() || !genie_shape_read(genie_on_disc().data(), genie_on_disc().size(), shape))) {
        shape = {};
        return nullptr;
    }
    return &shape;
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

const Prop *find_prop(s32 dataNum)
{
    for (const Prop &p : kProps) {
        if (sSlot != GENIE_SLOT_NONE && dataNum == p.first + p.step * p.place[sSlot]) {
            return &p;
        }
    }
    return nullptr;
}

std::vector<u8> make_prop(s32 dataNum, const Prop &p)
{
    const GenieShape *shape = genie_shape();
    std::vector<u8> out = disc_file(p.first + p.step * p.place[p.source]);
    std::vector<std::vector<u8>> others;
    for (s32 i = 0; p.prop == GENIE_PROP_PICTURE && i < 8; i++) {
        others.push_back(disc_file(p.first + p.step * i));
    }
    if (p.prop == GENIE_PROP_HEAD_MODEL) {
        const std::vector<u8> base = out;
        if (base.empty() || !genie_head_build(base.data(), base.size(), genie_on_disc().data(), genie_on_disc().size(), out)) {
            Log.error("Cannot make the genie's head from {:#x}", dataNum);
            out.clear();
        }
        return out;
    }
    if (shape == nullptr || out.empty() || !genie_prop_apply(*shape, p.prop, out, others)) {
        Log.error("Cannot make the genie's version of {:#x}", dataNum);
        out.clear();
    }
    return out;
}

std::vector<u8> make_art(s32 dataNum, const CharacterArt &art, s32 which)
{
    if (genie_shape() == nullptr) {
        return {};
    }
    const GenieShape &shape = *genie_shape();
    std::vector<u8> out = disc_file(dataNum & ~0x8000);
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
        good = genie_art_apply(shape, GENIE_ART_NAME, 0, out, others, sSlot) && genie_art_apply(shape, GENIE_ART_BUST, 8 - sSlot, out, others);
    }
    else {
        good = genie_art_apply(shape, art.art[which], art.inOneFile ? sSlot : -1, out, others);
    }
    if (!good) {
        Log.error("Cannot draw the genie into {:#x}", dataNum);
        out.clear();
    }
    return out;
}

} // namespace

void genie_look_changed()
{
    sFiles.clear();
}

extern "C" {

s16 partyboard_genie_slot(void)
{
    return sSlot;
}

void partyboard_genie_slot_set(s16 charNo)
{
    if (charNo < 0 || charNo >= 8) {
        charNo = GENIE_SLOT_NONE;
    }
    if (charNo != sSlot) {
        sSlot = charNo;
        Log.info("The genie has the place of character {}", charNo);
        sFiles.clear();
    }
}

BOOL partyboard_genie_is(s16 charNo)
{
    return charNo != GENIE_SLOT_NONE && charNo == sSlot;
}

const char *partyboard_genie_message(u32 id, const void *mess)
{
    // The game's letters: 0x10 is a space, 0x82 a comma, 0x85 a full stop
    if (id == GENIE_MESS_ABOUT) {
        return "\x0b" "\x1e\x03" "Genie\x1e\x08\x10" "comes\x10" "from\x10" "the\x10" "Magic\x10" "Lamp\x82\nand\x10" "now\x10" "he\x10" "wants\x10" "to\x10" "play\x10" "too\x85";
    }
    if (id == N64_MESS_SELECT) { // the button hints of the character select, with one more
        return "\x0b" "\x0e\x01\x1d\x10" "Select\x1d \x0e\x03\x1d\x10" "Choose\x1d \x0e\x04\x1d\x10" "Return\x1d \x0e\x05\x1d\x10" "N64\x10" "Look\x1d";
    }
    if (mess != nullptr && sSlot != GENIE_SLOT_NONE && (id == static_cast<u32>(sSlot) || id == static_cast<u32>(sSlot) + 8)) {
        return *static_cast<const char *>(mess) == '\x0b' ? "\x0b" "Genie" : "Genie";
    }
    return nullptr;
}

void partyboard_genie_place(s16 charNo[4])
{
    // Bodies like his own first: the animations are theirs
    static const s16 order[] = { 4, 0, 1, 7 };
    s16 slot = GENIE_SLOT_NONE;
    for (int i = 0; i < 4; i++) {
        if (charNo[i] != GENIE_CHARNO) {
            continue;
        }
        for (const s16 o : order) {
            if (std::find(charNo, charNo + 4, o) == charNo + 4) {
                slot = o;
                break;
            }
        }
        charNo[i] = slot;
        break;
    }
    partyboard_genie_slot_set(slot);
}

GXColor partyboard_genie_color(s16 charNo, GXColor color, u8 brightest)
{
    if (partyboard_genie_is(charNo)) {
        color.r = 0;
        color.g = brightest;
        color.b = static_cast<u8>(brightest * 94 / 100);
    }
    return color;
}

s16 partyboard_genie_pitch(s32 seId)
{
    if (sSlot == GENIE_SLOT_NONE) {
        return 0;
    }
    const bool voice = seId >= 0x100 + (sSlot << 6) && seId < 0x140 + (sSlot << 6);
    const bool menu = seId == 0x6D + sSlot || seId == 0x75 + sSlot;
    return voice || menu ? -5500 : 0;
}

BOOL partyboard_genie_file(s32 dataNum, void **data, u32 *size)
{
    const CharacterArt *art = nullptr;
    s32 which = 0;
    const Prop *prop = find_prop(dataNum);
    if (prop == nullptr && !character_is_model(dataNum, sSlot) && !character_art_find(dataNum & ~0x8000, dataNum & 0x8000 ? 0 : sSlot, art, which)) {
        return FALSE;
    }
    auto it = sFiles.find(dataNum);
    if (it == sFiles.end()) {
        it = sFiles.emplace(dataNum, prop != nullptr ? make_prop(dataNum, *prop) : art != nullptr ? make_art(dataNum, *art, which) : make_model(dataNum)).first;
    }
    if (it->second.empty()) {
        return FALSE;
    }
    *data = it->second.data();
    *size = static_cast<u32>(it->second.size());
    return TRUE;
}

}
