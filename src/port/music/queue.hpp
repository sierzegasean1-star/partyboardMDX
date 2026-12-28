#pragma once

#include "music.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>

namespace partyboard::music {

using clock = std::chrono::steady_clock;

struct Entry {
    int key = 0;
    std::string id, title, artist;
    int duration = 0;
    std::string by;    // the player's name
    std::string owner; // who may take it out again
};

// The queue itself. Only the host's counts, everyone else has a copy.
struct Queue {
    std::string name; // keys only mean something together with it
    int nextKey = 1;
    std::optional<Entry> current;
    clock::time_point since{}; // when the current song began, moved along while nobody listens
    std::vector<Entry> next;

    int elapsed(clock::time_point now) const;
    // Goes on to the next song, or to none
    void advance(clock::time_point now);
    Entry *find(int key);

    nlohmann::json write(clock::time_point now, size_t most) const;
    bool read(const nlohmann::json &json, clock::time_point now);
};

bool valid_id(const std::string &id);
std::string clean_text(const std::string &text, size_t most);
std::string random_name();
std::vector<std::string> find_songs(const std::string &text); // the ids of all links

}
