#include "session.hpp"

#include <juice/juice.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>

namespace partyboard::net {
namespace {

using namespace std::chrono_literals;

enum Message : uint8_t { kInputs = 1, kReady = 2, kSetup = 3, kGo = 4, kBye = 5 };

constexpr double kFrameMs = 1000.0 / 60.0;
constexpr int kMinDelay = 2;
constexpr int kMaxDelay = 20;
constexpr uint32_t kInputsPerPacket = 32;
constexpr size_t kChunk = 32 * 1024;

struct Header {
    uint8_t type;
    uint8_t delay;    // from the host
    uint16_t held;    // how long the echoed stamp was kept, in milliseconds
    uint32_t frame;   // where the sender's game is
    uint32_t stamp;
    uint32_t echo;
    uint32_t hashFrame;
    uint32_t hash;
    uint32_t have[kMaxPlayers];
};
struct Block {
    uint8_t slot;
    uint8_t count;
    uint16_t unused;
    uint32_t start;
};
static_assert(sizeof(Header) == 40 && sizeof(Block) == 8);

double to_ms(std::chrono::steady_clock::duration duration) { return std::chrono::duration<double, std::milli>(duration).count(); }

}

Session::Session(SessionInfo info) : mInfo(std::move(info)) {
    juice_set_log_level(JUICE_LOG_LEVEL_NONE);
    for (int i = 0; i < kMaxPlayers; ++i) {
        mPeers[i].session = this;
        mPeers[i].slot = i;
        mPeers[i].active = i < mInfo.count && i != mInfo.slot && (is_host() || i == 0);
        mSlots[i].here = i < mInfo.count;
        mSlots[i].name = "Player " + std::to_string(i + 1);
    }
    mLobby = std::make_unique<LobbySocket>(mInfo.url, mInfo.certificates, true, [this] { wake(); });
    mThread = std::thread([this] { run(); });
}

Session::~Session() {
    {
        std::lock_guard lock(mInboxMutex);
        mStop = true;
        mWakeFlag = true;
    }
    mWake.notify_all();
    mThread.join();
    for (Peer &peer : mPeers) {
        if (peer.agent != nullptr) {
            juice_destroy(peer.agent);
        }
    }
    mLobby.reset();
}

void Session::wake() {
    {
        std::lock_guard lock(mInboxMutex);
        mWakeFlag = true;
    }
    mWake.notify_one();
}

void Session::push_inbox(Inbox item) {
    {
        std::lock_guard lock(mInboxMutex);
        mInbox.push_back(std::move(item));
        mWakeFlag = true;
    }
    mWake.notify_one();
}

uint32_t Session::milliseconds(clock::time_point now) const { return static_cast<uint32_t>(to_ms(now - mStart)); }

// ---- network thread

void Session::run() {
    std::minstd_rand random{std::random_device{}()};
    while (true) {
        std::vector<Inbox> items;
        {
            std::unique_lock lock(mInboxMutex);
            mWake.wait_for(lock, 4ms, [this] { return mWakeFlag; });
            mWakeFlag = false;
            if (mStop) {
                return;
            }
            const auto now = clock::now();
            const auto later = std::stable_partition(mInbox.begin(), mInbox.end(), [&](const Inbox &item) { return item.due <= now; });
            items.assign(std::make_move_iterator(mInbox.begin()), std::make_move_iterator(later));
            mInbox.erase(mInbox.begin(), later);
        }
        auto events = mLobby->poll();

        std::lock_guard lock(mMutex);
        for (auto &event : events) {
            handle_lobby(event);
        }
        for (const Inbox &item : items) {
            Peer &peer = mPeers[item.slot];
            switch (item.kind) {
                case Inbox::Up:
                    peer.direct = true;
                    peer.lastDirect = clock::now();
                    break;
                case Inbox::Down:
                    peer.direct = false;
                    break;
                case Inbox::Signal:
                    mLobby->send({{"t", "sig"}, {"to", item.slot}, {"d", nlohmann::json::parse(item.data, nullptr, false)}});
                    break;
                case Inbox::Direct:
                    if (mInfo.testLoss == 0 || static_cast<int>(random() % 100) >= mInfo.testLoss) {
                        receive(item.slot, true, item.data.data(), item.data.size());
                    }
                    break;
            }
        }
        tick(clock::now());
        mChanged.notify_all();
    }
}

void Session::handle_lobby(LobbySocket::Event &event) {
    switch (event.type) {
        case LobbySocket::Event::Open:
            mLobby->send({{"t", "hello"}, {"v", kProtocol}, {"build", mInfo.build}, {"disc", mInfo.disc}});
            mLobby->send({{"t", "resume"}, {"id", mInfo.id}, {"token", mInfo.token}});
            if (mPhase == Phase::Connecting) {
                mStatus = "Waiting for everyone...";
            }
            return;
        case LobbySocket::Event::Closed:
            return; // it connects again by itself
        case LobbySocket::Event::Binary:
            if (event.data.size() >= 2) {
                receive(static_cast<uint8_t>(event.data[0]), false, event.data.data() + 1, event.data.size() - 1);
            }
            return;
        case LobbySocket::Event::Json:
            break;
    }
    const auto &json = event.json;
    const std::string type = json.value("t", "");
    if (type == "error" && mPhase != Phase::Running) {
        end(json.value("text", "The server reported a problem."));
    } else if (type == "sig" && json.contains("d") && json["d"].is_object() && json["d"].contains("m")) {
        if (mNotes.size() < 200) {
            mNotes.emplace_back(json.value("from", -1), json["d"]["m"]);
        }
    } else if (type == "sig") {
        handle_signal(json.value("from", -1), json.contains("d") ? json["d"] : nlohmann::json());
    } else if (type == "room" && json.contains("members") && json["members"].is_array()) {
        const auto &members = json["members"];
        for (int i = 0; i < mInfo.count && i < static_cast<int>(members.size()); ++i) {
            const bool wasOnline = std::exchange(mSlots[i].online, members[i].value("online", false));
            mSlots[i].name = members[i].value("name", mSlots[i].name);
            Peer &peer = mPeers[i];
            if (mSlots[i].online && peer.active && peer.agent == nullptr && !mInfo.relayOnly) {
                connect_direct(peer);
            }
            if (mSlots[i].online && !wasOnline && mSetupSent && !peer.ready && peer.active) {
                send_setup(i);
            }
        }
    }
}

void Session::connect_direct(Peer &peer) {
    juice_config_t config{};
    config.concurrency_mode = JUICE_CONCURRENCY_MODE_POLL;
    config.stun_server_host = mInfo.stunServer.empty() ? nullptr : mInfo.stunServer.c_str();
    config.stun_server_port = mInfo.stunPort;
    config.user_ptr = &peer;
    config.cb_state_changed = [](juice_agent_t *, juice_state_t state, void *user) {
        Peer &peer = *static_cast<Peer *>(user);
        if (state == JUICE_STATE_CONNECTED || state == JUICE_STATE_COMPLETED) {
            peer.session->push_inbox({Inbox::Up, peer.slot, {}, {}});
        } else if (state == JUICE_STATE_FAILED || state == JUICE_STATE_DISCONNECTED) {
            peer.session->push_inbox({Inbox::Down, peer.slot, {}, {}});
        }
    };
    config.cb_candidate = [](juice_agent_t *, const char *sdp, void *user) {
        Peer &peer = *static_cast<Peer *>(user);
        peer.session->push_inbox({Inbox::Signal, peer.slot, nlohmann::json({{"c", sdp}}).dump(), {}});
    };
    config.cb_gathering_done = [](juice_agent_t *, void *user) {
        Peer &peer = *static_cast<Peer *>(user);
        peer.session->push_inbox({Inbox::Signal, peer.slot, R"({"e":1})", {}});
    };
    config.cb_recv = [](juice_agent_t *, const char *data, size_t size, void *user) {
        Peer &peer = *static_cast<Peer *>(user);
        peer.session->push_inbox(
            {Inbox::Direct, peer.slot, std::string(data, size), clock::now() + std::chrono::milliseconds(peer.session->mInfo.testLag)});
    };
    peer.agent = juice_create(&config);
    if (peer.agent == nullptr) {
        return;
    }
    char sdp[JUICE_MAX_SDP_STRING_LEN];
    if (juice_get_local_description(peer.agent, sdp, sizeof(sdp)) == 0) {
        mLobby->send({{"t", "sig"}, {"to", peer.slot}, {"d", {{"s", sdp}}}});
    }
    juice_gather_candidates(peer.agent);
}

void Session::handle_signal(int from, const nlohmann::json &d) {
    if (from < 0 || from >= kMaxPlayers || !mPeers[from].active || !d.is_object() || mInfo.relayOnly) {
        return;
    }
    Peer &peer = mPeers[from];
    if (peer.agent == nullptr) {
        connect_direct(peer);
    }
    if (peer.agent == nullptr) {
        return;
    }
    if (d.contains("s") && d["s"].is_string()) {
        juice_set_remote_description(peer.agent, d["s"].get<std::string>().c_str());
    }
    if (d.contains("c") && d["c"].is_string()) {
        juice_add_remote_candidate(peer.agent, d["c"].get<std::string>().c_str());
    }
    if (d.contains("e")) {
        juice_set_remote_gathering_done(peer.agent);
    }
}

void Session::relay(int to, const std::string &data) { mLobby->send_binary(std::string(1, static_cast<char>(to)) + data); }

void Session::send_to(Peer &peer, const std::string &data) {
    if (peer.direct && clock::now() - peer.lastDirect < 2s) {
        if (juice_send(peer.agent, data.data(), data.size()) == 0) {
            return;
        }
    }
    relay(peer.slot, data);
}

void Session::send_setup(int slot) {
    for (size_t offset = 0; offset < mSetup.size(); offset += kChunk) {
        const uint32_t position[2] = {static_cast<uint32_t>(mSetup.size()), static_cast<uint32_t>(offset)};
        std::string data(1, static_cast<char>(kSetup));
        data.append(reinterpret_cast<const char *>(position), sizeof(position));
        data.append(mSetup, offset, kChunk);
        relay(slot, data);
    }
}

void Session::receive(int slot, bool direct, const char *data, size_t size) {
    if (slot < 0 || slot >= kMaxPlayers || !mPeers[slot].active || size == 0) {
        return;
    }
    Peer &peer = mPeers[slot];
    if (!mSlots[slot].here) {
        if (data[0] == kInputs && is_host()) {
            send_to(peer, std::string(1, static_cast<char>(kBye)));
        }
        return;
    }
    peer.lastHeard = clock::now();
    if (direct) {
        peer.lastDirect = peer.lastHeard;
    }
    switch (data[0]) {
        case kInputs:
            receive_inputs(peer, data, size);
            break;
        case kReady:
            peer.ready = true;
            break;
        case kSetup:
            if (!is_host() && size > 9 && !mSetupTaken) {
                uint32_t position[2];
                std::memcpy(position, data + 1, sizeof(position));
                if (position[1] == 0) {
                    mSetup.clear();
                }
                if (position[1] == mSetup.size() && position[0] <= 64u * 1024 * 1024) {
                    mSetup.append(data + 9, size - 9);
                    if (mSetup.size() == position[0]) {
                        mPhase = Phase::Setup;
                        mStatus = "Getting ready...";
                    }
                }
            }
            break;
        case kGo:
            if (!is_host() && size >= 2 && mPhase != Phase::Running && mPhase != Phase::Ended) {
                mDelay = std::clamp<int>(static_cast<uint8_t>(data[1]), kMinDelay, kMaxDelay);
                for (Slot &s : mSlots) {
                    s.have = mDelay;
                }
                mPhase = Phase::Running;
            }
            break;
        case kBye:
            if (is_host()) {
                drop_locked(slot);
            } else {
                end("The host ended the game.");
            }
            break;
    }
}

void Session::receive_inputs(Peer &peer, const char *data, size_t size) {
    Header header;
    if (size < sizeof(header)) {
        return;
    }
    std::memcpy(&header, data, sizeof(header));
    const auto now = clock::now();
    peer.stamp = header.stamp;
    peer.stampTime = now;
    if (header.echo != 0) {
        const double rtt = std::max(0.0, static_cast<double>(milliseconds(now)) - header.echo - header.held);
        // A PC that froze for a moment does not make the line slow, so single long ones do not count.
        peer.samples[peer.sampleCount++ % peer.samples.size()] = static_cast<float>(rtt);
        auto sorted = peer.samples;
        const auto end = sorted.begin() + std::min<size_t>(peer.sampleCount, sorted.size());
        std::sort(sorted.begin(), end);
        const size_t count = end - sorted.begin();
        peer.rtt = sorted[count / 2];
        peer.jitter = sorted[count * 9 / 10] - peer.rtt;
    }
    if (mPhase != Phase::Running) {
        return;
    }
    if (header.frame > peer.frame || peer.frameTime == clock::time_point{}) {
        peer.frame = header.frame;
        peer.frameTime = now;
    }
    if (!is_host()) {
        mDelay = std::clamp<int>(header.delay, kMinDelay, kMaxDelay);
    }
    for (int i = 0; i < kMaxPlayers; ++i) {
        peer.acked[i] = std::max(peer.acked[i], std::min(header.have[i], mSlots[i].have));
    }
    if (header.hashFrame > peer.hashFrame) {
        peer.hashFrame = header.hashFrame;
        peer.hash = header.hash;
        check_hash();
    }
    size_t at = sizeof(header);
    while (at + sizeof(Block) <= size) {
        Block block;
        std::memcpy(&block, data + at, sizeof(block));
        at += sizeof(block);
        if (at + block.count * sizeof(Input) > size || block.slot >= mInfo.count || block.slot == mInfo.slot || (is_host() && block.slot != peer.slot)) {
            return;
        }
        Slot &slot = mSlots[block.slot];
        for (uint32_t i = 0; i < block.count; ++i) {
            if (block.start + i == slot.have) {
                Input input;
                std::memcpy(&input, data + at + i * sizeof(Input), sizeof(input));
                if (is_host()) {
                    input.button &= kInputButtons | kInputGames;
                } else if ((input.button & kInputTakenOver) != 0) {
                    slot.here = false;
                }
                slot.inputs[slot.have % kHistory] = input;
                ++slot.have;
                if (is_host()) {
                    for (Peer &other : mPeers) {
                        other.dirty |= other.active && other.slot != peer.slot;
                    }
                }
            }
        }
        at += block.count * sizeof(Input);
    }
}

void Session::send_inputs(Peer &peer, clock::time_point now) {
    Header header{};
    header.type = kInputs;
    header.delay = static_cast<uint8_t>(mDelay);
    header.frame = mFrame;
    header.stamp = std::max(1u, milliseconds(now));
    if (peer.stampTime != clock::time_point{}) {
        const double held = to_ms(now - peer.stampTime);
        if (held < 1000) {
            header.held = static_cast<uint16_t>(held);
            header.echo = peer.stamp;
        }
    }
    header.hashFrame = mLastHashFrame;
    header.hash = mHashes[(mLastHashFrame / 60) % mHashes.size()].second;
    for (int i = 0; i < kMaxPlayers; ++i) {
        header.have[i] = mSlots[i].have;
    }
    std::string data(reinterpret_cast<const char *>(&header), sizeof(header));
    if (mPhase == Phase::Running) {
        for (int i = 0; i < mInfo.count; ++i) {
            if (is_host() ? i == peer.slot : i != mInfo.slot) {
                continue;
            }
            const Slot &slot = mSlots[i];
            const uint32_t start = std::max(peer.acked[i], slot.have > kHistory ? slot.have - kHistory : 0);
            const uint32_t count = std::min(slot.have - start, kInputsPerPacket);
            if (count == 0) {
                continue;
            }
            const Block block{static_cast<uint8_t>(i), static_cast<uint8_t>(count), 0, start};
            data.append(reinterpret_cast<const char *>(&block), sizeof(block));
            for (uint32_t f = start; f < start + count; ++f) {
                data.append(reinterpret_cast<const char *>(&slot.inputs[f % kHistory]), sizeof(Input));
            }
        }
    }
    peer.lastSent = now;
    peer.dirty = false;
    send_to(peer, data);
}

bool Session::everyone_here() const {
    for (int i = 0; i < mInfo.count; ++i) {
        if (!mSlots[i].online) {
            return false;
        }
    }
    return true;
}

void Session::tick(clock::time_point now) {
    if (mPhase == Phase::Ended) {
        return;
    }
    if (mPhase != Phase::Running && now - mStart > 90s) {
        end("The other players did not make it.");
        return;
    }
    if (is_host() && mPhase == Phase::Connecting && !mSetup.empty() && everyone_here()) {
        for (Peer &peer : mPeers) {
            if (peer.active) {
                send_setup(peer.slot);
            }
        }
        mSetupSent = true;
        mPhase = Phase::Setup;
        mStatus = "Getting ready...";
    }
    if (is_host() && mPhase == Phase::Ready) {
        bool ready = true;
        bool direct = true;
        for (const Peer &peer : mPeers) {
            ready &= !peer.active || peer.ready;
            direct &= !peer.active || peer.direct;
        }
        if (!ready) {
            mAllReady = now;
        } else if (now - mAllReady > (direct || mInfo.relayOnly ? 1500ms : 8000ms)) {
            mDelayTime = {};
            update_delay(now);
            std::string go(1, static_cast<char>(kGo));
            go += static_cast<char>(mDelay);
            for (Slot &slot : mSlots) {
                slot.have = mDelay;
            }
            for (Peer &peer : mPeers) {
                if (peer.active) {
                    relay(peer.slot, go);
                    peer.lastHeard = now;
                }
            }
            mPhase = Phase::Running;
        }
    }
    if (mPhase == Phase::Running && is_host()) {
        update_delay(now);
        extend_absent();
    }
    for (Peer &peer : mPeers) {
        if (!peer.active || !mSlots[peer.slot].here) {
            continue;
        }
        if (mPhase == Phase::Running) {
            const auto silence = now - std::max(peer.lastHeard, mStart);
            if (silence > (mSlots[peer.slot].online ? 20s : 8s)) {
                if (is_host()) {
                    drop_locked(peer.slot);
                } else {
                    end("The connection to the host was lost.");
                    return;
                }
                continue;
            }
        } else if (!mSlots[peer.slot].online) {
            continue;
        }
        // Everything not confirmed yet goes into every packet, so a lost one is made up for by the next.
        bool unconfirmed = false;
        for (int i = 0; i < mInfo.count && mPhase == Phase::Running; ++i) {
            unconfirmed |= (is_host() ? i != peer.slot : i == mInfo.slot) && peer.acked[i] < mSlots[i].have;
        }
        const auto age = now - peer.lastSent;
        const bool direct = peer.direct && now - peer.lastDirect < 2s;
        if (peer.dirty ? age >= (direct ? 4ms : 14ms) : age >= (unconfirmed ? 25ms : 100ms)) {
            send_inputs(peer, now);
        }
    }
}

// The players who left get the host's inputs, so the game never waits for a button nobody can press.
void Session::extend_absent() {
    for (int i = 1; i < mInfo.count; ++i) {
        Slot &slot = mSlots[i];
        while (!slot.here && slot.have < mSlots[0].have) {
            Input input = mSlots[0].inputs[slot.have % kHistory];
            input.button |= kInputTakenOver;
            slot.inputs[slot.have % kHistory] = input;
            ++slot.have;
        }
    }
}

void Session::update_delay(clock::time_point now) {
    if (now - mDelayTime < 500ms) {
        return;
    }
    mDelayTime = now;
    double first = 0, second = 0; // the two slowest ways to the host
    for (const Peer &peer : mPeers) {
        if (peer.active && mSlots[peer.slot].here && peer.rtt >= 0) {
            const double way = peer.rtt / 2 + peer.jitter;
            if (way > first) {
                second = std::exchange(first, way);
            } else {
                second = std::max(second, way);
            }
        }
    }
    const int wanted = std::clamp(static_cast<int>(std::ceil((first + second) / kFrameMs)) + 1, kMinDelay, kMaxDelay);
    if (wanted > mDelay || mPhase != Phase::Running) {
        mDelay = wanted;
        mDelayLower = now;
    } else if (wanted >= mDelay - 1) {
        mDelayLower = now;
    } else if (now - mDelayLower > 15s) { // calm for a while
        --mDelay;
    }
}

void Session::drop_locked(int slot) {
    if (slot <= 0 || slot >= mInfo.count || !mSlots[slot].here) {
        return;
    }
    if (mPhase != Phase::Running) {
        end(mSlots[slot].name + " left.");
        return;
    }
    for (int i = 0; i < 3; ++i) {
        send_to(mPeers[slot], std::string(1, static_cast<char>(kBye)));
    }
    mSlots[slot].here = false;
    extend_absent();
}

void Session::end(const std::string &why) {
    if (mPhase != Phase::Ended) {
        mPhase = Phase::Ended;
        mStatus = why;
    }
}

void Session::check_hash() {
    for (const Peer &peer : mPeers) {
        const auto &mine = mHashes[(peer.hashFrame / 60) % mHashes.size()];
        if (peer.active && peer.hashFrame != 0 && mine.first == peer.hashFrame && mine.second != peer.hash) {
            mDesync = true;
        }
    }
}

// ---- the game's side

void Session::provide_setup(std::string setup) {
    std::lock_guard lock(mMutex);
    mSetup = std::move(setup);
}

std::optional<std::string> Session::take_setup() {
    std::lock_guard lock(mMutex);
    if (is_host() || mPhase != Phase::Setup || mSetupTaken) {
        return {};
    }
    mSetupTaken = true;
    return std::move(mSetup);
}

void Session::setup_done() {
    std::lock_guard lock(mMutex);
    if (mPhase != Phase::Setup) {
        return;
    }
    mPhase = Phase::Ready;
    mAllReady = clock::now();
    if (!is_host()) {
        relay(0, std::string(1, static_cast<char>(kReady)) + '\0');
    }
}

Session::Phase Session::phase() {
    std::lock_guard lock(mMutex);
    return mPhase;
}

std::string Session::status() {
    std::lock_guard lock(mMutex);
    if (mPhase == Phase::Connecting) {
        for (int i = 0; i < mInfo.count; ++i) {
            if (mSlots[mInfo.slot].online && !mSlots[i].online) {
                return "Waiting for " + mSlots[i].name + "...";
            }
        }
    }
    return mStatus;
}

void Session::submit(uint32_t frame, Input input) {
    {
        std::lock_guard lock(mMutex);
        mFrame = frame;
        Slot &slot = mSlots[mInfo.slot];
        input.button = (input.button & (kInputButtons | kInputGames)) | mLateButtons;
        if (slot.have > frame + mDelay) {
            mLateButtons = input.button & kInputButtons; // the delay got shorter, a press during this frame still counts
        } else {
            mLateButtons = 0;
        }
        while (slot.have <= frame + mDelay) {
            slot.inputs[slot.have % kHistory] = input;
            ++slot.have;
        }
        if (is_host()) {
            extend_absent();
        }
        for (Peer &peer : mPeers) {
            peer.dirty = peer.active;
        }
    }
    wake();
}

Session::Wait Session::wait(uint32_t frame, std::array<Input, kMaxPlayers> &inputs, std::chrono::milliseconds timeout) {
    std::unique_lock lock(mMutex);
    const auto known = [&] {
        for (int i = 0; i < mInfo.count; ++i) {
            if (mSlots[i].have <= frame) {
                return false;
            }
        }
        return true;
    };
    mChanged.wait_for(lock, timeout, [&] { return mPhase == Phase::Ended || known(); });
    if (mPhase == Phase::Ended) {
        return Wait::Ended;
    }
    if (!known()) {
        return Wait::Waiting;
    }
    for (int i = 0; i < mInfo.count; ++i) {
        inputs[i] = mSlots[i].inputs[frame % kHistory];
    }
    return Wait::Ready;
}

void Session::report_state(uint32_t frame, uint32_t hash) {
    if (frame % 60 != 0) {
        return;
    }
    std::lock_guard lock(mMutex);
    mHashes[(frame / 60) % mHashes.size()] = {frame, hash};
    mLastHashFrame = frame;
    check_hash();
}

bool Session::take_desync() {
    std::lock_guard lock(mMutex);
    if (!mDesync || mDesyncTold) {
        return false;
    }
    mDesyncTold = true;
    return true;
}

double Session::pace() {
    std::lock_guard lock(mMutex);
    const auto now = clock::now();
    double ahead = 0;
    for (const Peer &peer : mPeers) {
        if (!peer.active || !mSlots[peer.slot].here || peer.frameTime == clock::time_point{}) {
            continue;
        }
        const double since = std::min(to_ms(now - peer.frameTime) + std::max(0.0, peer.rtt) / 2, 300.0);
        ahead = std::max(ahead, mFrame - (peer.frame + since / kFrameMs));
    }
    return 1.0 + std::clamp((ahead - 1.0) * 0.02, 0.0, 0.08);
}

int Session::waiting_slot() {
    std::lock_guard lock(mMutex);
    int slowest = mInfo.slot;
    for (int i = 0; i < mInfo.count; ++i) {
        if (mSlots[i].have < mSlots[slowest].have) {
            slowest = i;
        }
    }
    return slowest;
}

int Session::delay() {
    std::lock_guard lock(mMutex);
    return mDelay;
}

Session::Player Session::player(int slot) {
    std::lock_guard lock(mMutex);
    const Peer &peer = mPeers[slot];
    return {mSlots[slot].name, mSlots[slot].here, peer.active && peer.rtt >= 0 ? static_cast<int>(peer.rtt + 0.5) : -1,
        peer.direct && clock::now() - peer.lastDirect < 2s};
}

void Session::drop(int slot) {
    std::lock_guard lock(mMutex);
    if (is_host()) {
        drop_locked(slot);
    }
}

void Session::send_note(int slot, const nlohmann::json &note) { mLobby->send({{"t", "sig"}, {"to", slot}, {"d", {{"m", note}}}}); }

std::vector<std::pair<int, nlohmann::json>> Session::take_notes() {
    std::lock_guard lock(mMutex);
    return std::exchange(mNotes, {});
}

void Session::leave() {
    {
        std::lock_guard lock(mMutex);
        for (Peer &peer : mPeers) {
            for (int i = 0; i < 3 && peer.active && mSlots[peer.slot].here; ++i) {
                send_to(peer, std::string(1, static_cast<char>(kBye)));
            }
            if (peer.active) {
                relay(peer.slot, std::string(1, static_cast<char>(kBye)) + '\0');
            }
        }
        mLobby->send({{"t", "leave"}});
        end("You left the game.");
    }
    std::this_thread::sleep_for(150ms); // lets the goodbye out
}

}
