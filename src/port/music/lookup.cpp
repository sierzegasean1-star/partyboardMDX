#include "player.hpp"

#include <ixwebsocket/IXHttpClient.h>
#include <ixwebsocket/IXNetSystem.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>

namespace partyboard::music {
namespace {

void append_utf8(std::string &out, unsigned long c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 63));
        out += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x110000) {
        out += static_cast<char>(0xF0 | c >> 18);
        out += static_cast<char>(0x80 | (c >> 12 & 63));
        out += static_cast<char>(0x80 | (c >> 6 & 63));
        out += static_cast<char>(0x80 | (c & 63));
    }
}

std::string unescape(const std::string &text) {
    static constexpr std::pair<const char *, char> kNames[] = {{"amp", '&'}, {"quot", '"'}, {"apos", '\''}, {"lt", '<'}, {"gt", '>'}, {"nbsp", ' '}};
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const size_t end = text[i] == '&' ? text.find(';', i) : std::string::npos;
        if (end == std::string::npos || end - i > 10) {
            out += text[i];
            continue;
        }
        const std::string name = text.substr(i + 1, end - i - 1);
        bool found = false;
        if (name.size() > 1 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            append_utf8(out, std::strtoul(name.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10));
            found = true;
        }
        for (const auto &[known, character] : kNames) {
            if (name == known) {
                out += character;
                found = true;
            }
        }
        if (found) {
            i = end;
        } else {
            out += text[i];
        }
    }
    return out;
}

// The content of <meta property="name" content="..."/>, whatever the order of the two
std::string meta(const std::string &page, const std::string &name) {
    for (const char quote : {'"', '\''}) {
        const size_t at = page.find(quote + name + quote);
        if (at == std::string::npos) {
            continue;
        }
        const size_t start = page.rfind('<', at);
        const size_t end = page.find('>', at);
        if (start == std::string::npos || end == std::string::npos) {
            continue;
        }
        const std::string tag = page.substr(start, end - start);
        const size_t content = tag.find("content=");
        if (content == std::string::npos || content + 9 > tag.size()) {
            continue;
        }
        const char close = tag[content + 8];
        const size_t last = tag.find(close, content + 9);
        if ((close == '"' || close == '\'') && last != std::string::npos) {
            return unescape(tag.substr(content + 9, last - content - 9));
        }
    }
    return {};
}

ix::HttpResponsePtr get(const std::string &url, const std::string &certificates, size_t most) {
    ix::initNetSystem();
    ix::HttpClient client;
    ix::SocketTLSOptions tls;
    tls.tls = true;
    tls.caFile = certificates;
    client.setTLSOptions(tls);
    const auto args = client.createRequest(url);
    args->connectTimeout = 8;
    args->transferTimeout = 12;
    args->maxRedirects = 3;
    args->compress = false;
    args->extraHeaders["User-Agent"] = "Mozilla/5.0 (compatible; PartyBoard; link preview)";
    args->extraHeaders["Accept-Language"] = "en";
    args->onProgressCallback = [most](int current, int) { return current <= static_cast<int>(most); };
    return client.get(url, args);
}

}

bool read_page(const std::string &page, SongInfo &info) {
    info.title = meta(page, "og:title");
    info.artist = meta(page, "music:musician_description");
    info.duration = std::atoi(meta(page, "music:duration").c_str()) * 1000;
    if (info.artist.empty()) { // "Artist · Album · Song · 2020"
        const std::string description = meta(page, "og:description");
        info.artist = description.substr(0, description.find(" \xC2\xB7 "));
    }
    return !info.title.empty();
}

bool look_up(const std::string &id, const std::string &certificates, SongInfo &info) {
    if (const char *test = std::getenv("PARTYBOARD_SPOTIFY_TEST")) {
        std::ifstream stream(test);
        const auto json = nlohmann::json::parse(stream, nullptr, false);
        if (!json.is_object() || !json.contains("songs") || !json["songs"].contains(id)) {
            return false;
        }
        const auto &song = json["songs"][id];
        info = {song.value("title", ""), song.value("artist", ""), song.value("seconds", 20) * 1000};
        return true;
    }
    const std::string link = "https://open.spotify.com/track/" + id;
    const auto page = get(link, certificates, 4 * 1024 * 1024);
    if (page->statusCode == 200 && read_page(page->body, info)) {
        return true;
    }
    info.problem = std::to_string(page->statusCode) + " " + page->errorMsg + ", " + std::to_string(page->body.size()) + " bytes";
    // At least the title
    const auto preview = get("https://open.spotify.com/oembed?url=" + link, certificates, 256 * 1024);
    if (preview->statusCode == 200) {
        const auto json = nlohmann::json::parse(preview->body, nullptr, false);
        if (json.is_object()) {
            info.title = json.value("title", "");
            return !info.title.empty();
        }
    }
    return false;
}

}
