#pragma once

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string>
#include <vector>

// Spotify instead of the game's music, with a queue of songs that everyone in a room shares. Every player listens with
// the Spotify app on their own PC. The game never touches the sound, it only tells the app which song is next. The
// host keeps the queue, everyone else sends wishes and gets it back.
namespace partyboard::music {

struct Song {
    int key = 0; // of this entry of the queue
    std::string id; // of the song at Spotify
    std::string title, artist;
    int duration = 0; // in milliseconds, 0: unknown
    std::string by;
    bool mine = false;
    bool removable = false; // by this player: an own song, or any for the host
    bool operator==(const Song &) const = default;
};

struct View {
    std::optional<Song> current;
    int elapsed = 0; // of the current song
    std::vector<Song> next;
    // What the app plays by itself while there is no song of the queue
    std::string otherTitle, otherArtist;
    bool operator==(const View &) const = default;
};

constexpr int kMaxSongs = 40;

void start();    // once the settings are there
void shutdown(); // writes the queue down for when the game starts again a moment later

bool possible(); // on this kind of computer
bool enabled();
void set_enabled(bool value); // also saves the setting
void update(); // for the main thread, with every picture

View view();
std::string status(); // one line on how it goes
bool shared(); // with other players
bool away();   // this player is listening to something else

// Finds the links of songs in a text. from: how it came here, for the message if there are none
bool is_link(const std::string &text);
void add(const std::string &text);
void add_copied(); // from the clipboard
void remove(int key);
void skip();
void rejoin(); // after listening to something else
void open_app();

bool silences_game(); // the game's own music has to be quiet
float game_music();   // 1: as usual, 0: silent, with something in between while it changes

// ---- for net/online.cpp

void receive(int slot, const nlohmann::json &message); // from another player

}
