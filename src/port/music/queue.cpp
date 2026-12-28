#include "queue.hpp"

#include <algorithm>
#include <random>

namespace partyboard::music {
namespace {

nlohmann::json write_entry(const Entry &entry) {
    return {{"k", entry.key}, {"id", entry.id}, {"t", entry.title}, {"a", entry.artist}, {"ms", entry.duration}, {"by", entry.by}, {"o", entry.owner}};
}

bool read_entry(const nlohmann::json &json, Entry &entry) {
    if (!json.is_object()) {
        return false;
    }
    entry.key = json.value("k", 0);
    entry.id = json.value("id", "");
    entry.title = clean_text(json.value("t", ""), 80);
    entry.artist = clean_text(json.value("a", ""), 80);
    entry.duration = std::clamp(json.value("ms", 0), 0, 6 * 3600 * 1000);
    entry.by = clean_text(json.value("by", ""), 16);
    entry.owner = json.value("o", "").substr(0, 16);
    return entry.key > 0 && valid_id(entry.id); // ids become links, so nothing else may be in them
}

}

bool valid_id(const std::string &id) {
    return id.size() == 22 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return c < 0x80 && std::isalnum(c); });
}

// Without control characters, and never cut in the middle of a character
std::string clean_text(const std::string &text, size_t most) {
    std::string out;
    size_t count = 0;
    for (size_t i = 0; i < text.size() && count < most; ++count) {
        const auto c = static_cast<unsigned char>(text[i]);
        size_t length = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
        if (length == 0 || i + length > text.size()) {
            ++i;
            continue;
        }
        if (c >= 0x20 && c != 0x7F) {
            out.append(text, i, length);
        } else {
            out += ' ';
        }
        i += length;
    }
    const size_t start = out.find_first_not_of(' ');
    return start == std::string::npos ? std::string() : out.substr(start, out.find_last_not_of(' ') - start + 1);
}

std::string random_name() {
    std::random_device random;
    std::string name;
    for (int i = 0; i < 12; ++i) {
        name += "0123456789abcdef"[random() % 16];
    }
    return name;
}

// https://open.spotify.com/track/<id>?si=.., https://open.spotify.com/intl-de/track/<id>, spotify:track:<id>
std::vector<std::string> find_songs(const std::string &text) {
    std::vector<std::string> songs;
    if (text.find("spotify") == std::string::npos) {
        return songs;
    }
    for (const std::string mark : {"track/", "track:"}) {
        for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + 1)) {
            const std::string id = text.substr(at + mark.size(), 22);
            const char after = at + mark.size() + 22 < text.size() ? text[at + mark.size() + 22] : ' ';
            if (valid_id(id) && !std::isalnum(static_cast<unsigned char>(after)) && std::find(songs.begin(), songs.end(), id) == songs.end()) {
                songs.push_back(id);
            }
        }
    }
    return songs;
}

int Queue::elapsed(clock::time_point now) const {
    return current ? static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - since).count()) : 0;
}

void Queue::advance(clock::time_point now) {
    current.reset();
    since = now;
    if (!next.empty()) {
        current = std::move(next.front());
        next.erase(next.begin());
    }
}

Entry *Queue::find(int key) {
    if (current && current->key == key) {
        return &*current;
    }
    const auto found = std::find_if(next.begin(), next.end(), [key](const Entry &entry) { return entry.key == key; });
    return found == next.end() ? nullptr : &*found;
}

nlohmann::json Queue::write(clock::time_point now, size_t most) const {
    nlohmann::json json = {{"n", name}, {"nk", nextKey}, {"at", elapsed(now)}, {"cur", current ? write_entry(*current) : nlohmann::json()}};
    auto list = nlohmann::json::array();
    size_t size = json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size();
    for (const Entry &entry : next) {
        auto item = write_entry(entry);
        size += item.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size() + 1;
        if (size > most) {
            break;
        }
        list.push_back(std::move(item));
    }
    json["more"] = next.size() - list.size();
    json["next"] = std::move(list);
    return json;
}

bool Queue::read(const nlohmann::json &json, clock::time_point now) {
    Queue result;
    result.name = json.value("n", "").substr(0, 16);
    result.nextKey = json.value("nk", 1);
    result.since = now - std::chrono::milliseconds(std::clamp(json.value("at", 0), 0, 24 * 3600 * 1000));
    Entry entry;
    if (json.contains("cur") && read_entry(json["cur"], entry)) {
        result.current = entry;
    }
    if (json.contains("next") && json["next"].is_array()) {
        for (const auto &item : json["next"]) {
            if (result.next.size() < static_cast<size_t>(kMaxSongs) && read_entry(item, entry)) {
                result.next.push_back(entry);
            }
        }
    }
    if (result.name.empty()) {
        return false;
    }
    *this = std::move(result);
    return true;
}

}
