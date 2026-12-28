#pragma once

#include <chrono>
#include <memory>
#include <string>

// The Spotify app on this PC, as the queue sees it. Nothing here uses Spotify's developer interface: songs start through
// the app's own links, and what is playing comes from the media controls of the operating system, the ones that also
// belong to the media keys of a keyboard. Everything may take a moment, so all of it runs on the queue's thread.
namespace partyboard::music {

struct Playing {
    bool known = false; // the operating system tells what is playing
    bool app = false;   // Spotify is there
    bool playing = false;
    std::string title, artist;
    int position = -1; // in milliseconds, -1 if the app doesn't tell
    int duration = 0;  // 0: unknown
    bool operator==(const Playing &) const = default;
};

class Player {
public:
    virtual ~Player() = default;
    virtual Playing poll() = 0;
    // form: there are a few ways to write a link that starts by itself, 0 is the usual one
    virtual bool open(const std::string &id, int form) = 0;
    virtual void open_app() = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void seek(int position) = 0;
    static constexpr int kForms = 3;
};

std::string song_uri(const std::string &id, int form);

// PARTYBOARD_SPOTIFY_TEST=file is a player that only pretends, see player_test.cpp. nullptr: not possible here
std::unique_ptr<Player> create_player();
std::unique_ptr<Player> create_test_player(const char *file);
// for tests: every program with media controls counts as Spotify
std::unique_ptr<Player> create_system_player(const std::string &app = "spotify");

// Title, artist and duration of a song, like the preview of a link in a chat
struct SongInfo {
    std::string title, artist;
    int duration = 0; // in milliseconds
    std::string problem; // with its page
};
bool look_up(const std::string &id, const std::string &certificates, SongInfo &info);
bool read_page(const std::string &page, SongInfo &info);

int run_check(const char *what, const std::string &certificates); // check.cpp

}
