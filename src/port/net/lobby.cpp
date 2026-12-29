#include "lobby.hpp"

#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>

#include <algorithm>
#include <cctype>
#include <string_view>

namespace partyboard::net {

namespace {

constexpr size_t kIdLength = 12;
constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

std::string to_letters(const std::string &data) {
    std::string text;
    unsigned bits = 0;
    int count = 0;
    for (const unsigned char c : data) {
        bits = bits << 8 | c;
        for (count += 8; count >= 6; count -= 6) {
            text += kLetters[bits >> (count - 6) & 63];
        }
    }
    if (count > 0) {
        text += kLetters[bits << (6 - count) & 63];
    }
    return text;
}

// Stops at the first letter that can't be part of it.
std::string from_letters(std::string_view text) {
    std::string data;
    unsigned bits = 0;
    int count = 0;
    for (const char c : text) {
        const size_t value = kLetters.find(c);
        if (value == std::string_view::npos) {
            break;
        }
        bits = bits << 6 | static_cast<unsigned>(value);
        if ((count += 6) >= 8) {
            count -= 8;
            data += static_cast<char>(bits >> count & 255);
        }
    }
    return data;
}

}

std::string server_url(const std::string &address) {
    const auto space = [](unsigned char c) { return c <= ' '; };
    std::string text(std::find_if_not(address.begin(), address.end(), space), address.end());
    text.erase(std::find_if(text.begin(), text.end(), [](char c) { return c == '#' || c == '?'; }), text.end());
    while (!text.empty() && (text.back() == '/' || space(text.back()))) {
        text.pop_back();
    }
    const size_t scheme = text.find("://");
    std::string name = scheme == std::string::npos ? "" : text.substr(0, scheme);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::string rest = scheme == std::string::npos ? text : text.substr(scheme + 3);
    const std::string host = rest.substr(0, rest.find('/'));
    const bool isAddress = !host.empty() && std::all_of(rest.begin(), rest.end(), [](unsigned char c) {
        return c > ' ' && c < 127 && std::string_view("\"'<>\\^`{|}@,;()").find(static_cast<char>(c)) == std::string_view::npos;
    });
    if (!isAddress) {
        return {};
    }
    if (name == "ws" || name == "http") {
        return "ws://" + rest;
    }
    if (name == "wss" || name == "https") {
        return "wss://" + rest;
    }
    if (!name.empty()) {
        return {};
    }
    const bool isNumber = host.find_first_not_of("0123456789.:") == std::string::npos;
    const bool isPlain = isNumber || host.find(':') != std::string::npos || host == "localhost" || host.find('.') == std::string::npos;
    return (isPlain ? "ws://" : "wss://") + rest;
}

std::string make_invite(const Invite &invite) {
    const std::string url = server_url(invite.server);
    if (url.empty() || invite.id.empty()) {
        return {};
    }
    // ws://... is http://... for a browser, and wss://... is https://...
    return "http" + url.substr(2) + "/#" + invite.id + (invite.password.empty() ? "" : "." + to_letters(invite.password));
}

std::optional<Invite> find_invite(const std::string &text) {
    for (size_t mark = text.find('#'); mark != std::string::npos; mark = text.find('#', mark + 1)) {
        const std::string id = text.substr(mark + 1, kIdLength);
        const size_t after = mark + 1 + kIdLength;
        if (id.size() != kIdLength || id.find_first_not_of("0123456789abcdef") != std::string::npos
            || (after < text.size() && std::isalnum(static_cast<unsigned char>(text[after])))) {
            continue;
        }
        size_t start = mark;
        while (start > 0 && static_cast<unsigned char>(text[start - 1]) > ' ' && std::string_view("<>()[]\"'`*").find(text[start - 1]) == std::string_view::npos) {
            --start;
        }
        Invite invite{server_url(text.substr(start, mark - start)), id, ""};
        if (invite.server.empty()) {
            continue;
        }
        if (after < text.size() && text[after] == '.') {
            invite.password = from_letters(std::string_view(text).substr(after + 1));
        }
        return invite;
    }
    return std::nullopt;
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
