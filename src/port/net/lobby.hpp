#pragma once

#include <nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ix {
class WebSocket;
}

namespace partyboard::net {

constexpr int kProtocol = 1;

// "myserver.workers.dev" becomes wss://..., an IP address, localhost or a name with a port becomes ws://...
// Empty if it isn't an address.
std::string server_url(const std::string &address);

// What a player sends to friends to let them into the room: a link to the server that says which room, and its password.
//     https://myserver.workers.dev/#0123456789ab.cGFzc3dvcmQ
// Browsers keep what comes after the # to themselves. The page of the server explains what to do with it.
struct Invite {
    std::string server; // as server_url makes it
    std::string id, password;
};
std::string make_invite(const Invite &invite);
std::optional<Invite> find_invite(const std::string &text); // can be in the middle of a message

// The connection to the lobby server. Runs on its own thread, everything it hears waits in a queue.
class LobbySocket {
public:
    struct Event {
        enum Type { Open, Closed, Json, Binary } type;
        std::string data; // Closed: what went wrong
        nlohmann::json json;
    };

    // certificates: the trusted authorities, as PEM. wake is called from the network thread for every event.
    LobbySocket(const std::string &url, const std::string &certificates, bool reconnect, std::function<void()> wake = {});
    ~LobbySocket();

    void send(const nlohmann::json &message);
    void send_binary(const std::string &data);
    std::vector<Event> poll();

private:
    void push(Event event);

    std::unique_ptr<ix::WebSocket> mSocket;
    std::mutex mMutex;
    std::vector<Event> mEvents;
    std::function<void()> mWake;
};

}
