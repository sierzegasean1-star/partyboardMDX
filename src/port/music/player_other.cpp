#include "player.hpp"

#include <cstdlib>

namespace partyboard::music {

std::string song_uri(const std::string &id, int form) {
    static constexpr const char *kEnds[Player::kForms] = {"", "?play=true", ":play"};
    return "spotify:track:" + id + kEnds[form % Player::kForms];
}

std::unique_ptr<Player> create_player() {
    if (const char *test = std::getenv("PARTYBOARD_SPOTIFY_TEST")) {
        return create_test_player(test);
    }
    return create_system_player();
}

#ifndef _WIN32
std::unique_ptr<Player> create_system_player(const std::string &) { return nullptr; }
#endif

}
