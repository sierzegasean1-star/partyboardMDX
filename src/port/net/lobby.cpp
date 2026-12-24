#include "lobby.hpp"

#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>

#include <algorithm>

namespace partyboard::net {

std::string server_url(const std::string &address) {
    std::string text = address;
    std::erase_if(text, [](unsigned char c) { return c <= ' '; });
    while (!text.empty() && text.back() == '/') {
        text.pop_back();
    }
    if (text.empty()) {
        return {};
    }
    const auto starts = [&](const char *prefix) { return text.rfind(prefix, 0) == 0; };
    if (starts("ws://") || starts("wss://")) {
        return text;
    }
    if (starts("http://")) {
        return "ws://" + text.substr(7);
    }
    if (starts("https://")) {
        return "wss://" + text.substr(8);
    }
    const std::string host = text.substr(0, text.find('/'));
    const bool isNumber = host.find_first_not_of("0123456789.:") == std::string::npos;
    const bool isPlain = isNumber || host.find(':') != std::string::npos || host == "localhost" || host.find('.') == std::string::npos;
    return (isPlain ? "ws://" : "wss://") + text;
}

LobbySocket::LobbySocket(const std::string &url, const std::string &certificates, bool reconnect, std::function<void()> wake)
    : mSocket(std::make_unique<ix::WebSocket>()), mWake(std::move(wake)) {
    ix::initNetSystem();
    mSocket->setUrl(url);
    ix::SocketTLSOptions tls;
    tls.tls = url.rfind("wss://", 0) == 0;
    tls.caFile = certificates;
    mSocket->setTLSOptions(tls);
    mSocket->setHandshakeTimeout(10);
    mSocket->setPingInterval(20);
    mSocket->disablePerMessageDeflate();
    mSocket->setMinWaitBetweenReconnectionRetries(500);
    mSocket->setMaxWaitBetweenReconnectionRetries(5000);
    if (!reconnect) {
        mSocket->disableAutomaticReconnection();
    }
    mSocket->setOnMessageCallback([this](const ix::WebSocketMessagePtr &message) {
        switch (message->type) {
            case ix::WebSocketMessageType::Open:
                push({Event::Open, {}, {}});
                break;
            case ix::WebSocketMessageType::Close:
                push({Event::Closed, message->closeInfo.reason, {}});
                break;
            case ix::WebSocketMessageType::Error:
                push({Event::Closed, message->errorInfo.reason, {}});
                break;
            case ix::WebSocketMessageType::Message:
                if (message->binary) {
                    push({Event::Binary, message->str, {}});
                } else {
                    auto json = nlohmann::json::parse(message->str, nullptr, false);
                    if (json.is_object()) {
                        push({Event::Json, {}, std::move(json)});
                    }
                }
                break;
            default:
                break;
        }
    });
    mSocket->start();
}

LobbySocket::~LobbySocket() { mSocket->stop(); }

void LobbySocket::push(Event event) {
    {
        std::lock_guard lock(mMutex);
        mEvents.push_back(std::move(event));
    }
    if (mWake) {
        mWake();
    }
}

void LobbySocket::send(const nlohmann::json &message) {
    mSocket->sendText(message.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

void LobbySocket::send_binary(const std::string &data) { mSocket->sendBinary(data); }

std::vector<LobbySocket::Event> LobbySocket::poll() {
    std::lock_guard lock(mMutex);
    return std::exchange(mEvents, {});
}

}
