#include "port/genie.h"

#include "genie_art.h"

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

bool is_model(s32 dataNum)
{
    const s32 dir = dataNum & ~0xFFFF;
    const s32 index = dataNum & 0xFFFF;
    if (sSlot == GENIE_SLOT_NONE) {
        return false;
    }
    const s32 *dirs = kModels[sSlot];
    return (dir == dirs[0] && index == 0) || (dir == dirs[1] && index < 3) || (dir == dirs[2] && index < 5);
}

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
    if (genie.empty() || base.empty() || !genie_model_build(base.data(), base.size(), genie.data(), genie.size(), out)) {
        Log.error("Cannot make the genie's model from {:#x}", dataNum);
        out.clear();
    }
    return out;
}

// Every set of pictures that has one for each character: the first file, how many files each has, and which picture of the file (-1: all)
struct Art {
    s32 first;
    s32 each;
    GenieArt art[3];
    bool inOneFile = false;
};
const Art kArt[] = {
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
};
constexpr s16 kHandCharacter = 5; // Donkey Kong's hand has no glove either

bool find_art(s32 dataNum, const Art *&art, s32 &which)
{
    const s32 slot = dataNum & 0x8000 ? 0 : sSlot;
    dataNum &= ~0x8000;
    if (slot == GENIE_SLOT_NONE) {
        return false;
    }
    for (const Art &a : kArt) {
        const s32 from = a.first + slot * a.each;
        if ((dataNum >> 16) == (a.first >> 16) && dataNum >= from && dataNum < from + std::max<s32>(a.each, 1)) {
            art = &a;
            which = dataNum - from;
            return true;
        }
    }
    return false;
}

std::vector<u8> make_art(s32 dataNum, const Art &art, s32 which)
{
    static GenieShape shape;
    if (shape.triangles.empty() && (genie_on_disc().empty() || !genie_shape_read(genie_on_disc().data(), genie_on_disc().size(), shape))) {
        shape = {};
        return {};
    }
    std::vector<u8> out = disc_file(dataNum & ~0x8000);
    std::vector<std::vector<u8>> others;
    if (art.art[which] == GENIE_ART_SIGN) {
        for (s32 i = 0; i < 8; i++) {
            others.push_back(disc_file(art.first + i));
        }
    }
    if (art.art[which] == GENIE_ART_HAND) {
        others.push_back(disc_file(art.first + kHandCharacter));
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
    const Art *art = nullptr;
    s32 which = 0;
    if (!is_model(dataNum) && !find_art(dataNum, art, which)) {
        return FALSE;
    }
    auto it = sFiles.find(dataNum);
    if (it == sFiles.end()) {
        it = sFiles.emplace(dataNum, art != nullptr ? make_art(dataNum, *art, which) : make_model(dataNum)).first;
    }
    if (it->second.empty()) {
        return FALSE;
    }
    *data = it->second.data();
    *size = static_cast<u32>(it->second.size());
    return TRUE;
}

}
