// A player that only pretends, for tests without Spotify: PARTYBOARD_SPOTIFY_TEST=file.json with the songs there are,
// {"songs": {"<id>": {"title": "..", "artist": "..", "seconds": 20}}, "form": 1, "paused": true, "ad": 5}
// form: which way of writing a link starts by itself. paused: none does. ad: seconds of advertising before every song.
// It writes down what it was told, and goes on with a song of its own when one is over, like the real one.
#include "player.hpp"

#include <filesystem>

#include "port/main.h"

#include <aurora/lib/logging.hpp>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>

namespace partyboard::music {
namespace {

using namespace std::chrono_literals;
using clock = std::chrono::steady_clock;

aurora::Module Log("partyboard::music");

nlohmann::json read(const char *file) {
    std::ifstream stream(file);
    auto json = nlohmann::json::parse(stream, nullptr, false);
    return json.is_object() ? json : nlohmann::json::object();
}

class TestPlayer : public Player {
public:
    explicit TestPlayer(const char *file) : mJson(read(file)), mForm(mJson.value("form", 0)), mPaused(mJson.value("paused", false)) {
        // the real one keeps playing while the game restarts
        const auto before = read((PartyBoard_ConfigPath / "spotify_test.json").string().c_str());
        const auto age = std::chrono::system_clock::now().time_since_epoch() - std::chrono::milliseconds(before.value("time", 0ll));
        if (age < 1min) {
            mState = {true, true, before.value("playing", false), before.value("title", ""), before.value("artist", ""), before.value("position", 0),
                before.value("duration", 0)};
            mLast = clock::now() - std::chrono::duration_cast<clock::duration>(age);
        }
    }

    ~TestPlayer() override {
        std::ofstream(PartyBoard_ConfigPath / "spotify_test.json")
            << nlohmann::json{{"time", std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()},
                   {"playing", mState.playing}, {"title", mState.title}, {"artist", mState.artist}, {"position", mState.position}, {"duration", mState.duration}};
    }

    Playing poll() override {
        const auto now = clock::now();
        if (mState.playing) {
            if (now < mAdUntil) {
                return {true, true, true, "Advertisement", "Spotify", 0, 0};
            }
            mState.position += static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - std::max(mLast, mAdUntil)).count());
            if (mState.position >= mState.duration) {
                Log.info("TEST Spotify: goes on with a song of its own");
                mState = {true, true, true, "Something Similar", "Somebody Else", 0, 200000};
            }
        }
        mLast = now;
        return mState;
    }

    bool open(const std::string &id, int form) override {
        Log.info("TEST Spotify: open {}", song_uri(id, form));
        if (!mJson["songs"].contains(id)) {
            return true;
        }
        const auto &song = mJson["songs"][id];
        if (mPaused || form == mForm) {
            mState = {true, true, !mPaused, song.value("title", ""), song.value("artist", ""), 0, song.value("seconds", 20) * 1000};
            mLast = clock::now();
            mAdUntil = mLast + std::chrono::seconds(mJson.value("ad", 0));
        }
        return true;
    }

    void open_app() override { Log.info("TEST Spotify: open the app"); }
    void play() override {
        Log.info("TEST Spotify: play");
        mState.playing = true;
        mLast = clock::now();
    }
    void pause() override {
        Log.info("TEST Spotify: pause");
        mState.playing = false;
    }
    void seek(int position) override {
        Log.info("TEST Spotify: seek {}", position);
        mState.position = position;
    }

private:
    nlohmann::json mJson;
    int mForm;
    bool mPaused;
    Playing mState{true, true, false, "", "", 0, 0};
    clock::time_point mLast{}, mAdUntil{};
};

}

std::unique_ptr<Player> create_test_player(const char *file) { return std::make_unique<TestPlayer>(file); }

}
