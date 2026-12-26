// The looks from Mario Party 3: which characters have theirs, and the files for the game
#include "port/n64.h"

#include "../character_files.h"
#include "../disc_file.h"
#include "library.hpp"
#include "port/genie.h"
#include "skin_model.hpp"

#include <aurora/lib/logging.hpp>

#include <map>

using namespace partyboard;

namespace {

aurora::Module Log("partyboard::skins");

u16 sSkins = 0;
std::map<s32, std::vector<u8>> sFiles;

constexpr s16 kGuests = 8; // from here on
constexpr s16 kLooks = kGuests + GUEST_NUM;

const GenieShape *shape(s16 charNo)
{
    static GenieShape shapes[kLooks];
    static bool tried[kLooks];
    const auto rom = n64::rom(3);
    if (rom == nullptr) {
        return nullptr;
    }
    if (!tried[charNo]) {
        tried[charNo] = true;
        if (!n64::skin_shape(*rom, charNo, shapes[charNo])) {
            Log.error("Cannot read the old look of character {}", charNo);
            shapes[charNo] = {};
        }
        if (charNo >= kGuests) {
            shapes[charNo].style = guest_style(charNo - kGuests);
        }
    }
    return shapes[charNo].triangles.empty() ? nullptr : &shapes[charNo];
}

} // namespace

const GenieShape *guest_old_shape(int guest)
{
    return shape(static_cast<s16>(kGuests + guest));
}

bool guest_old_model(int guest, const std::vector<u8> &base, std::vector<u8> &out)
{
    const auto rom = n64::rom(3);
    return rom != nullptr && n64::skin_build(*rom, kGuests + guest, base.data(), base.size(), out);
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
        if (!partyboard_skin_is(c) || partyboard_guest_is(c)) { // his files are made in genie.cpp
            continue;
        }
        if (character_is_model(dataNum, c)) {
            const std::vector<u8> base = disc_file(dataNum);
            if (base.empty() || !n64::skin_build(*n64::rom(3), c, base.data(), base.size(), out)) {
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

u16 partyboard_skins(void)
{
    return sSkins;
}

void partyboard_skins_set(u16 characters)
{
    if (characters != sSkins) {
        const bool guests = (characters ^ sSkins) >> kGuests != 0;
        sSkins = characters;
        if (guests) {
            guest_look_changed();
        }
        sFiles.clear();
        Log.info("Old looks: {:#x}", characters);
    }
}

void partyboard_skin_toggle(s16 charNo)
{
    if (GUEST_CHARNO_CHECK(charNo)) {
        charNo = kGuests + charNo - GUEST_CHARNO(0);
    }
    if (charNo >= 0 && charNo < kLooks) {
        partyboard_skins_set(static_cast<u16>(sSkins ^ 1 << charNo));
    }
}

BOOL partyboard_skin_is(s16 charNo)
{
    if (GUEST_CHARNO_CHECK(charNo)) {
        charNo = kGuests + charNo - GUEST_CHARNO(0);
    }
    else if (partyboard_guest_is(charNo)) {
        charNo = kGuests + partyboard_guest_at(charNo);
    }
    return charNo >= 0 && charNo < kLooks && (sSkins & 1 << charNo) != 0;
}

BOOL partyboard_skin_file(s32 dataNum, void **data, u32 *size)
{
    if (sSkins == 0 || (dataNum & 0x8000) || n64::rom(3) == nullptr) {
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
