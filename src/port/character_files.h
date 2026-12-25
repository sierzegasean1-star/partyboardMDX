#ifndef CHARACTER_FILES_H
#define CHARACTER_FILES_H

#include "genie_art.h"

#include <dolphin/types.h>

// Which files of the disc show a character

bool character_is_model(s32 dataNum, s16 charNo);

// A set of pictures that has one for each character: the first file, how many files each has, and what is on them
struct CharacterArt {
    s32 first;
    s32 each;
    GenieArt art[3];
    bool inOneFile = false; // eight pictures in one file
};
bool character_art_find(s32 dataNum, s16 charNo, const CharacterArt *&art, s32 &which);

#endif
