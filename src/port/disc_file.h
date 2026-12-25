#ifndef DISC_FILE_H
#define DISC_FILE_H

#include <dolphin/types.h>

#include <vector>

// A file of the game's data as it is on the disc, decompressed. Empty if it cannot be read. Doesn't touch the game's memory.
std::vector<u8> disc_file(s32 dataNum);

#endif
