#pragma once

#include <nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace ix {
class WebSocket;
}

namespace partyboard::net {

constexpr int kProtocol = 1;

// "myserver.workers.dev" becomes wss://..., an IP address, localhost or a name with a port becomes ws://...
std::string server_url(const std::string &address);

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
