#pragma once

#include "lobby.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

struct juice_agent;

namespace partyboard::net {

constexpr int kMaxPlayers = 4;

// One controller during one frame. The byte order is the same on every PC the game runs on.
struct Input {
    uint16_t button = 0;
    int8_t stickX = 0, stickY = 0, substickX = 0, substickY = 0;
    uint8_t triggerL = 0, triggerR = 0;
};
static_assert(sizeof(Input) == 8);

constexpr uint16_t kInputButtons = 0x1FFF;  // the real buttons
constexpr uint16_t kInputGames = 0x6000;    // 1 to 3: this player has that Nintendo 64 game, see input_games()
constexpr uint16_t kInputTakenOver = 0x8000; // the player left, these are the host's buttons

struct SessionInfo {
    std::string url;
    std::string id;
    std::string token;
    int slot = 0;
    int count = 0;
    std::string build;
    std::string disc;
    std::string certificates;
    std::string stunServer = "stun.cloudflare.com";
    uint16_t stunPort = 3478;
    bool relayOnly = false; // for tests
    // for tests: makes the direct connection worse than it is
    int testLoss = 0; // percent
    int testLag = 0;  // milliseconds
};

// A game that runs in step on several PCs. The host is slot 0. Every other player is connected to the host, who passes
// everyone's inputs along. Nothing but inputs is sent while the game runs.
class Session {
public:
    enum class Phase { Connecting, Setup, Ready, Running, Ended };
    enum class Wait { Ready, Waiting, Ended };
    struct Player {
        std::string name;
        bool here = false;   // still part of the game
        int ping = -1;       // in milliseconds, to the host (or from the host to this player)
        bool direct = false;
    };

    explicit Session(SessionInfo info);
    ~Session();

    bool is_host() const { return mInfo.slot == 0; }
    int slot() const { return mInfo.slot; }
    int count() const { return mInfo.count; }

    // Before the game starts. The host hands over its setup, everyone else receives it.
    void provide_setup(std::string setup);
    std::optional<std::string> take_setup();
    void setup_done();
    Phase phase();
    std::string status(); // what is going on before the game starts, or why it ended

    // While the game runs. submit() says what this player pressed when the game was at this frame, it counts a few
    // frames later. wait() gives the inputs of everyone for a frame.
    void submit(uint32_t frame, Input input);
    Wait wait(uint32_t frame, std::array<Input, kMaxPlayers> &inputs, std::chrono::milliseconds timeout);
    void report_state(uint32_t frame, uint32_t hash);
    bool take_desync(); // true once if the games are not the same anymore
    double pace();      // how much longer this PC's next frame should take, 1 is normal
    int waiting_slot();
    std::string waiting_for() { return player(waiting_slot()).name; }
    int delay();
    Player player(int slot);
    void drop(int slot); // the host goes on without someone
    void leave();
    // Something for another player that has nothing to do with the game itself. It goes through the server.
    void send_note(int slot, const nlohmann::json &note);
    std::vector<std::pair<int, nlohmann::json>> take_notes();

private:
    using clock = std::chrono::steady_clock;
    static constexpr uint32_t kHistory = 1024;

    struct Slot {
        std::string name;
        bool online = false;  // at the lobby server
        bool here = true;
        uint32_t have = 0;    // inputs before this frame are known
        std::array<Input, kHistory> inputs{};
    };
    // Someone this PC is connected to: every other player for the host, only the host for everyone else.
    struct Peer {
        Session *session = nullptr;
        int slot = 0;
        bool active = false;
        juice_agent *agent = nullptr;
        bool direct = false;
        clock::time_point started{};
        clock::time_point lastDirect{};
        clock::time_point lastHeard{};
        clock::time_point lastSent{};
        clock::time_point lastRelay{};
        bool dirty = false;
        std::array<uint32_t, kMaxPlayers> acked{};
        uint32_t frame = 0;          // where this player's game is
        clock::time_point frameTime{};
        uint32_t stamp = 0;          // echoed for measuring the ping
        clock::time_point stampTime{};
        std::array<float, 64> samples{};
        uint32_t sampleCount = 0;
        double rtt = -1;   // the usual ping of the last second or so
        double jitter = 0; // how much longer it sometimes takes
        bool ready = false;
        uint32_t hashFrame = 0;
        uint32_t hash = 0;
    };
    struct Inbox {
        enum Kind { Direct, Up, Down, Signal } kind;
        int slot;
        std::string data;
        clock::time_point due;
    };

    void run();
    void wake();
    void push_inbox(Inbox item);
    void tick(clock::time_point now);
    void handle_lobby(LobbySocket::Event &event);
    void handle_signal(int from, const nlohmann::json &d);
    void connect_direct(Peer &peer);
    void receive(int slot, bool direct, const char *data, size_t size);
    void receive_inputs(Peer &peer, const char *data, size_t size);
    void send_setup(int slot);
    void send_inputs(Peer &peer, clock::time_point now);
    void send_to(Peer &peer, const std::string &data);
    void relay(int to, const std::string &data);
    void extend_absent();
    void update_delay(clock::time_point now);
    void drop_locked(int slot);
    void end(const std::string &why);
    void check_hash();
    uint32_t milliseconds(clock::time_point now) const;
    bool everyone_here() const;

    SessionInfo mInfo;
    std::mutex mMutex;
    std::condition_variable mChanged; // for the game
    // The network thread sleeps on these. The libraries only ever touch the inbox, never mMutex.
    std::mutex mInboxMutex;
    std::condition_variable mWake;
    bool mWakeFlag = false;
    bool mStop = false;
    std::vector<Inbox> mInbox;

    std::unique_ptr<LobbySocket> mLobby;
    Phase mPhase = Phase::Connecting;
    std::string mStatus = "Connecting to the server...";
    clock::time_point mStart = clock::now();
    clock::time_point mAllReady{};
    std::array<Slot, kMaxPlayers> mSlots;
    std::array<Peer, kMaxPlayers> mPeers;

    std::string mSetup;
    bool mSetupSent = false;
    bool mSetupTaken = false;

    uint32_t mFrame = 0;
    int mDelay = 4;
    clock::time_point mDelayTime{};
    clock::time_point mDelayLower{};
    uint16_t mLateButtons = 0;
    std::array<std::pair<uint32_t, uint32_t>, 32> mHashes{};
    uint32_t mLastHashFrame = 0;
    bool mDesync = false;
    bool mDesyncTold = false;
    std::vector<std::pair<int, nlohmann::json>> mNotes;
    std::thread mThread;
};

}
