#pragma once

#include "rom.hpp"

namespace partyboard::n64 {

// Where the player's own copies of the three Nintendo 64 games are

// Looks at the files that the settings name, then next to the disc image and next to the program, also in folders
// called "n64" and "roms" there. Only the first bytes of each file are read.
void find_roms();
// The game's file, or nothing. The first call reads the whole file and makes sure that it is complete.
std::shared_ptr<const Rom> rom(int game);
// The path of its file, or empty
std::string rom_path(int game);
// What a player chose. Sets the settings and returns which game it is (1 to 3), or 0 and why not.
int choose_rom(const std::string &path, std::string &error);
const char *game_name(int game);

} // namespace partyboard::n64
