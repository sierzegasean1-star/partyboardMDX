// Tests online play without the game: PARTYBOARD_NET_CHECK="server address,number of players,number of frames".
// Start it once per player with PARTYBOARD_NET_CHECK_HOST=1 for the first one. Used by the Windows build.
#include "check.hpp"
#include "session.hpp"

#include <cstdio>
#include <cstdlib>
#include <random>

namespace partyboard::net {

using namespace std::chrono_literals;
using clock = std::chrono::steady_clock;

static int number(const char *name) {
    const char *value = std::getenv(name);
    return value != nullptr ? std::atoi(value) : 0;
}

static int fail(const char *what) {
    std::printf("CHECK FAILED: %s\n", what);
    return 1;
}

int run_check(const char *arguments, const std::string &certificates) {
    std::string text = arguments;
    const size_t second = text.rfind(',');
    const size_t first = text.rfind(',', second - 1);
    if (second == std::string::npos || first == std::string::npos) {
        return fail("bad arguments");
    }
    const int players = std::atoi(text.c_str() + first + 1);
    const uint32_t frames = static_cast<uint32_t>(std::atoi(text.c_str() + second + 1));
    const std::string url = server_url(text.substr(0, first));
    const bool host = std::getenv("PARTYBOARD_NET_CHECK_HOST") != nullptr;

    SessionInfo info;
    info.url = url;
    info.certificates = certificates;
    info.relayOnly = number("PARTYBOARD_NET_TEST_RELAY") != 0;
    info.testLoss = number("PARTYBOARD_NET_TEST_LOSS");
    info.testLag = number("PARTYBOARD_NET_TEST_LAG");
    {
        LobbySocket lobby(url, certificates, false);
        const auto start = clock::now();
        bool started = false;
        bool inRoom = false;
        auto lastList = clock::time_point{};
        while (!started) {
            if (clock::now() - start > 60s) {
                return fail("no room after a minute");
            }
            for (auto &event : lobby.poll()) {
                if (event.type == LobbySocket::Event::Closed) {
                    std::printf("%s\n", event.data.c_str());
                    return fail("no connection to the server");
                }
                if (event.type == LobbySocket::Event::Open) {
                    if (frames == 0) { // only the connection
                        std::printf("CONNECTED to %s\n", url.c_str());
                        return 0;
                    }
                    lobby.send({{"t", "hello"}, {"v", kProtocol}, {"name", host ? "Host" : "Guest"}, {"build", "check"}, {"disc", "check"}});
                    if (host) {
                        lobby.send({{"t", "create"}, {"name", "Check room"}, {"password", "p\xC3\xA4ss"}, {"max", players}});
                    }
                }
                const std::string type = event.json.is_object() ? event.json.value("t", "") : "";
                if (type == "rooms" && !inRoom) {
                    for (const auto &room : event.json["rooms"]) {
                        if (room.value("name", "") == "Check room" && room.value("locked", false) && !room.value("playing", true)) {
                            lobby.send({{"t", "join"}, {"id", room["id"]}, {"password", "p\xC3\xA4ss"}});
                        }
                    }
                } else if (type == "room") {
                    inRoom = true;
                    if (host && static_cast<int>(event.json["members"].size()) == players) {
                        lobby.send({{"t", "start"}});
                    }
                } else if (type == "start") {
                    info.id = event.json.value("id", "");
                    info.token = event.json.value("token", "");
                    info.slot = event.json.value("slot", 0);
                    info.count = event.json.value("count", 0);
                    started = true;
                }
            }
            if (!host && !inRoom && clock::now() - lastList > 500ms) {
                lastList = clock::now();
                lobby.send({{"t", "list"}});
            }
            std::this_thread::sleep_for(10ms);
        }
    }

    // both sides know what the setup has to look like
    std::string setup(300000, '\0');
    std::minstd_rand content(7);
    for (char &c : setup) {
        c = static_cast<char>(content());
    }

    Session session(info);
    std::minstd_rand random(info.slot * 77 + 5);
    if (host) {
        session.provide_setup(setup);
    }
    while (session.phase() != Session::Phase::Running) {
        if (session.phase() == Session::Phase::Ended) {
            std::printf("%s\n", session.status().c_str());
            return fail("the session ended before it began");
        }
        if (session.phase() == Session::Phase::Setup) {
            if (!host) {
                const auto received = session.take_setup();
                if (!received || *received != setup) {
                    return fail("the setup arrived broken");
                }
            }
            session.setup_done();
        }
        std::this_thread::sleep_for(5ms);
    }

    const int leaveAt = number("PARTYBOARD_NET_TEST_LEAVE");
    uint64_t hash = 14695981039346656037ull;
    double waited = 0, longest = 0;
    int waits = 0, delays = 0, takenOver = 0;
    auto next = clock::now();
    for (uint32_t frame = 0; frame < frames; ++frame) {
        if (leaveAt != 0 && frame == static_cast<uint32_t>(leaveAt)) {
            session.leave();
            std::printf("left at frame %u\n", frame);
            return 0;
        }
        Input mine;
        mine.button = static_cast<uint16_t>(random());
        mine.stickX = static_cast<int8_t>(random());
        session.submit(frame, mine);
        std::array<Input, kMaxPlayers> inputs{};
        const auto before = clock::now();
        Session::Wait result;
        while ((result = session.wait(frame, inputs, 100ms)) == Session::Wait::Waiting) {
        }
        if (result == Session::Wait::Ended) {
            std::printf("%s\n", session.status().c_str());
            return leaveAt == 0 && number("PARTYBOARD_NET_TEST_MAY_END") != 0 ? 0 : fail("the session ended early");
        }
        const double ms = std::chrono::duration<double, std::milli>(clock::now() - before).count();
        waited += ms;
        longest = std::max(longest, ms);
        waits += ms > 3;
        delays += session.delay();
        for (int i = 0; i < info.count; ++i) {
            takenOver += (inputs[i].button & kInputTakenOver) != 0;
            const auto *bytes = reinterpret_cast<const uint8_t *>(&inputs[i]);
            for (size_t b = 0; b < sizeof(Input); ++b) {
                hash = (hash ^ bytes[b]) * 1099511628211ull;
            }
        }
        session.report_state(frame, static_cast<uint32_t>(hash));
        if (session.take_desync()) {
            return fail("the inputs are not the same");
        }
        next += std::chrono::nanoseconds(static_cast<int64_t>(1e9 / 60 * session.pace()));
        if (next < clock::now() - 50ms) {
            next = clock::now();
        }
        std::this_thread::sleep_until(next);
    }
    int ping = -1;
    bool direct = true;
    for (int i = 0; i < info.count; ++i) {
        const auto player = session.player(i);
        ping = std::max(ping, player.ping);
        direct &= player.ping < 0 || player.direct;
    }
    std::printf("CHECK OK slot %d frames %u hash %016llx direct %d ping %d delay %.1f, waits over 3 ms: %d, average %.2f ms, longest %.0f ms, taken over %d\n", info.slot,
        frames, static_cast<unsigned long long>(hash), direct, ping, static_cast<double>(delays) / frames, waits, waited / frames, longest, takenOver);
    std::fflush(stdout);
    std::this_thread::sleep_for(1500ms); // the others may still need the last inputs
    return 0;
}

}
