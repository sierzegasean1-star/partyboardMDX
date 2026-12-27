// The looks from the Nintendo 64 games: which characters have which one, and the files for the game
#include "port/n64.h"

#include "../character_files.h"
#include "../disc_file.h"
#include "library.hpp"
#include "port/genie.h"
#include "port/netplay.h"
#include "skin_model.hpp"

#include <aurora/lib/logging.hpp>

#include <algorithm>
#include <iterator>
#include <map>

using namespace partyboard;

namespace {

aurora::Module Log("partyboard::skins");

std::map<s32, std::vector<u8>> sFiles;

constexpr s16 kGuests = 8; // from here on
constexpr s16 kLooks = kGuests + GUEST_NUM;
u8 sSkins[kLooks] = {}; // N64_LOOK_...

const GenieShape *shape(s16 charNo)
{
    static GenieShape shapes[kLooks][N64_LOOK_NUM];
    static bool tried[kLooks][N64_LOOK_NUM];
    const int look = sSkins[charNo];
    const auto rom = look == N64_LOOK_USUAL ? nullptr : n64::rom(n64::skin_game(look));
    if (rom == nullptr) {
        return nullptr;
    }
    GenieShape &his = shapes[charNo][look];
    if (!tried[charNo][look]) {
        tried[charNo][look] = true;
        if (!n64::skin_shape(*rom, charNo, look, his)) {
            Log.error("Cannot read look {} of character {}", look, charNo);
            his = {};
        }
        if (charNo >= kGuests) {
            his.style = guest_style(charNo - kGuests);
        }
    }
    return his.triangles.empty() ? nullptr : &his;
}

s16 index_of(s16 charNo) // -1: nobody
{
    if (GUEST_CHARNO_CHECK(charNo)) {
        return static_cast<s16>(kGuests + charNo - GUEST_CHARNO(0));
    }
    if (partyboard_guest_is(charNo)) {
        return static_cast<s16>(kGuests + partyboard_guest_at(charNo));
    }
    return charNo >= 0 && charNo < kGuests ? charNo : static_cast<s16>(-1);
}

} // namespace

const GenieShape *guest_old_shape(int guest)
{
    return shape(static_cast<s16>(kGuests + guest));
}

bool guest_old_model(int guest, const std::vector<u8> &base, std::vector<u8> &out)
{
    const int look = sSkins[kGuests + guest];
    const auto rom = look == N64_LOOK_USUAL ? nullptr : n64::rom(n64::skin_game(look));
    return rom != nullptr && n64::skin_build(*rom, kGuests + guest, look, base.data(), base.size(), out);
}

namespace {

bool drawn(GenieArt art) // the others are names, hands and colors, which stay
{
    switch (art) {
        case GENIE_ART_CARD: case GENIE_ART_SQUARE: case GENIE_ART_RESULT: case GENIE_ART_RESULT_GLAD: case GENIE_ART_RESULT_SAD:
        case GENIE_ART_HEAD: case GENIE_ART_HEAD_BIG: case GENIE_ART_ROUND: case GENIE_ART_OVAL: return true;
        default: return false;
    }
}

bool make(s32 dataNum, std::vector<u8> &out)
{
    bool changed = false;
    for (s16 c = 0; c < 8; c++) {
        if (sSkins[c] == N64_LOOK_USUAL || partyboard_guest_is(c)) { // his files are made in genie.cpp
            continue;
        }
        const auto rom = n64::rom(n64::skin_game(sSkins[c]));
        if (rom == nullptr) { // only somebody else has it
            continue;
        }
        if (character_is_model(dataNum, c)) {
            const std::vector<u8> base = disc_file(dataNum);
            if (base.empty() || !n64::skin_build(*rom, c, sSkins[c], base.data(), base.size(), out)) {
                Log.error("Cannot make the old look from {:#x}", dataNum);
                return false;
            }
            return true;
        }
        const CharacterArt *art = nullptr;
        s32 which = 0;
        if (!character_art_find(dataNum, c, art, which) || !drawn(art->art[which]) || shape(c) == nullptr) {
            continue;
        }
        if (out.empty()) {
            void *his = nullptr;
            u32 size = 0;
            if (art->inOneFile && partyboard_guest_file(dataNum, &his, &size)) { // the genie is on it too
                out.assign(static_cast<u8 *>(his), static_cast<u8 *>(his) + size);
            }
            else {
                out = disc_file(dataNum);
            }
        }
        if (out.empty() || !genie_art_apply(*shape(c), art->art[which], art->inOneFile ? c : -1, out, {})) {
            Log.error("Cannot draw the old look into {:#x}", dataNum);
            return false;
        }
        changed = true;
        if (!art->inOneFile) {
            break;
        }
    }
    return changed;
}

} // namespace

extern "C" {

void partyboard_skins_clear(void)
{
    for (s16 c = 0; c < kLooks; c++) {
        partyboard_skin_set(c < kGuests ? c : static_cast<s16>(GUEST_CHARNO(c - kGuests)), N64_LOOK_USUAL);
    }
}

u8 partyboard_skin_get(s16 charNo)
{
    const s16 c = index_of(charNo);
    return c < 0 ? static_cast<u8>(N64_LOOK_USUAL) : sSkins[c];
}

void partyboard_skin_set(s16 charNo, u8 look)
{
    const s16 c = index_of(charNo);
    if (c < 0 || look >= N64_LOOK_NUM || !n64::skin_has(c, look) || sSkins[c] == look) {
        return;
    }
    sSkins[c] = look;
    if (c >= kGuests) {
        guest_look_changed();
    }
    sFiles.clear();
    Log.info("Look {} for character {}", look, c);
}

BOOL partyboard_skin_next(s16 charNo)
{
    const s16 c = index_of(charNo);
    if (c < 0) {
        return FALSE;
    }
    for (int i = 1; i < N64_LOOK_NUM; i++) {
        const int look = (sSkins[c] + i) % N64_LOOK_NUM;
        const int game = n64::skin_game(look);
        // On the internet all PCs have to choose the same one, even if not all of them can show it
        if (n64::skin_has(c, look) && (game == 0 || (partyboard_net_active() ? partyboard_net_game_any(game) : partyboard_n64_game(game)))) {
            partyboard_skin_set(charNo, static_cast<u8>(look));
            return TRUE;
        }
    }
    return FALSE;
}

BOOL partyboard_skin_file(s32 dataNum, void **data, u32 *size)
{
    if (std::all_of(std::begin(sSkins), std::end(sSkins), [](u8 look) { return look == N64_LOOK_USUAL; }) || (dataNum & 0x8000)) {
        return FALSE;
    }
    auto it = sFiles.find(dataNum);
    if (it == sFiles.end()) {
        std::vector<u8> out;
        if (!make(dataNum, out)) {
            out.clear();
        }
        it = sFiles.emplace(dataNum, std::move(out)).first;
    }
    if (it->second.empty()) {
        return FALSE;
    }
    *data = it->second.data();
    *size = static_cast<u32>(it->second.size());
    return TRUE;
}

}
