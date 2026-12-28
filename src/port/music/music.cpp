#include "music.hpp"

#include "player.hpp"
#include "queue.hpp"

#include "../net/online.hpp"
#include "../ui/ui.hpp"
#include "port/audio.h"
#include "port/config.hpp"
#include "port/main.h"
#include "port/settings.h"

#include <SDL3/SDL_clipboard.h>
#include <aurora/lib/logging.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>

#undef min
#undef max

namespace partyboard::music {
namespace {

using namespace std::chrono_literals;

aurora::Module Log("partyboard::music");

enum class Role { Pending, Solo, Host, Guest };
// What the app on this PC does with the current song of the queue
enum class Stage { Off, Opening, On, Away };

struct Follower {
    Stage stage = Stage::Off;
    std::string queue;
    int key = 0;
    std::string id;
    std::string title;  // as it should be
    std::string played; // as the app says it
    std::string before; // what was there when the song was opened
    clock::time_point opened{}, lastPlay{}, lastDone{}, pausedSince{}, awaySince{}, ending{};
    int attempt = 0;
    bool failed = false;
    bool paused = false;
    int heard = 0;
};

struct Act { // for the player, done without holding the lock
    enum Kind { Open, Play, Pause, Seek, App } kind;
    std::string id;
    int value = 0;
};
struct Mail {
    int slot;
    nlohmann::json message;
};
struct Lookup {
    std::string id;
};

std::mutex sMutex;
std::condition_variable sWake, sLookupWake;
std::thread sThread, sLookupThread;
bool sStop = false;
bool sStarted = false;
bool sPossible = false;
bool sOn = false;

Role sRole = Role::Pending;
clock::time_point sRoleSince{};
int sSlot = 0, sCount = 1;
std::array<std::string, 4> sNames;
std::string sOwner;

Queue sLocal, sRemote;
bool sHaveRemote = false;
int sRemoteMore = 0;
bool sDirty = false; // the others have to hear about the queue
std::array<clock::time_point, 4> sListening{}; // when each of the others last said so
bool sTellListening = true;

Playing sPlaying;
Follower sFollower;
int sForm = 0; // the way of writing a link that has started a song by itself
std::atomic<bool> sSilent{false};
std::vector<Act> sActs;
std::vector<Mail> sOutbox;
std::deque<Lookup> sLookups;
struct Message {
    std::string text;
    bool always; // also while the queue is on the screen
};
std::vector<Message> sMessages;

// only for the main thread
float sMusic = 1.0f;
clock::time_point sLastUpdate{}, sLastTold{}, sLastState{};

std::filesystem::path queue_file() { return PartyBoard_ConfigPath / "music_queue.json"; }

void say(std::string text, bool always = true) { sMessages.push_back({std::move(text), always}); }

// Titles are compared without everything that can be written in more than one way
std::string essence(const std::string &title) {
    std::string out;
    for (const unsigned char c : title) {
        if (c >= 0x80 || std::isalnum(c)) {
            out += c < 0x80 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c);
        }
    }
    return out;
}

bool same_title(const std::string &a, const std::string &b) {
    const std::string x = essence(a), y = essence(b);
    if (x.empty() || y.empty()) {
        return a == b;
    }
    return x == y || (std::min(x.size(), y.size()) >= 6 && (x.starts_with(y) || y.starts_with(x)));
}

bool is_advertising(const Playing &playing) {
    return playing.title == "Advertisement" || playing.artist == "Spotify" || (playing.artist.empty() && playing.title.starts_with("Spotify"));
}

int ms(clock::duration duration) { return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count()); }

// The queue that counts, or nullptr if it is not here yet
const Queue *queue(clock::time_point now) {
    if (sRole == Role::Pending) {
        return nullptr;
    }
    if (sRole != Role::Guest) {
        return &sLocal;
    }
    if (sHaveRemote) {
        return &sRemote;
    }
    static const Queue kNothing;
    return now - sRoleSince > 15s ? &kNothing : nullptr;
}

bool others_listen(clock::time_point now) {
    for (int slot = 0; slot < 4; ++slot) {
        if (sRole == Role::Host && slot != sSlot && sListening[slot] != clock::time_point{} && now - sListening[slot] < 13s) {
            return true;
        }
    }
    return false;
}

void go_on(clock::time_point now) {
    sLocal.advance(now);
    sDirty = true;
    if (sLocal.current) {
        Log.info("Song: {} - {}, added by {}", sLocal.current->artist, sLocal.current->title, sLocal.current->by);
    } else {
        Log.info("The queue is over");
    }
}

// Somebody heard the end of a song
void finished(int key, clock::time_point now) {
    if (sRole == Role::Guest) {
        sOutbox.push_back({0, {{"q", "done"}, {"k", key}}});
        return;
    }
    if (sLocal.current && sLocal.current->key == key) {
        const int elapsed = sLocal.elapsed(now);
        if (sLocal.current->duration > 0 ? elapsed > sLocal.current->duration - 12000 : elapsed > 20000) {
            go_on(now);
        }
    }
}

// The app knows more about a song than its page
void learn(int key, const std::string &title, const std::string &artist, int duration) {
    if (sRole == Role::Guest) {
        sOutbox.push_back({0, {{"q", "info"}, {"k", key}, {"t", title}, {"a", artist}, {"ms", duration}}});
        return;
    }
    if (Entry *entry = sLocal.find(key)) {
        if (entry->title.empty()) {
            entry->title = clean_text(title, 80);
            entry->artist = clean_text(artist, 80);
            sDirty = true;
        }
        if (entry->duration == 0 && duration > 0) {
            entry->duration = duration;
            sDirty = true;
        }
    }
}

void insert(Entry entry) {
    if (static_cast<int>(sLocal.next.size()) >= kMaxSongs) {
        say("The queue is full.");
        return;
    }
    entry.key = sLocal.nextKey++;
    sLocal.next.push_back(std::move(entry));
    sDirty = true;
}

// ---- the queue, on the PC that keeps it

void tick_queue(clock::time_point now, clock::duration step) {
    if (sRole != Role::Solo && sRole != Role::Host) {
        return;
    }
    const bool others = others_listen(now);
    const bool own = sOn && sPossible;
    if (!own && !others) {
        sLocal.since += step;
        return;
    }
    if (!sLocal.current) {
        if (!sLocal.next.empty()) {
            go_on(now);
        }
        return;
    }
    const bool following = own && sFollower.queue == sLocal.name && sFollower.key == sLocal.current->key;
    const bool waiting = own && !others && (!following || sFollower.stage != Stage::On || sFollower.paused);
    if (waiting) { // only this PC listens, so the song is where it is there
        sLocal.since += step;
        return;
    }
    const int elapsed = sLocal.elapsed(now);
    const int duration = sLocal.current->duration;
    if (duration > 0 ? elapsed > duration + (following ? 8000 : 3000) : elapsed > 12 * 60 * 1000) {
        go_on(now);
    }
}

// ---- the app on this PC

void open_song(const Entry &song, const std::string &queueName, clock::time_point now) {
    sFollower = {};
    sFollower.stage = Stage::Opening;
    sFollower.queue = queueName;
    sFollower.key = song.key;
    sFollower.id = song.id;
    sFollower.title = song.title;
    sFollower.before = sPlaying.title;
    sFollower.opened = now;
    sActs.push_back({Act::Open, song.id, sForm});
}

void tick_opening(const Queue &from, clock::time_point now) {
    Follower &f = sFollower;
    const Playing &p = sPlaying;
    const Entry &song = *from.current;
    const auto age = now - f.opened;
    if (is_advertising(p)) {
        return;
    }
    const bool changed = !p.title.empty() && !same_title(p.title, f.before);
    bool right = !f.title.empty() && same_title(p.title, f.title);
    if (!right && changed) { // a title can be another one in another country
        right = f.title.empty() || f.failed || (!song.artist.empty() && same_title(p.artist, song.artist))
            || (p.duration > 0 && std::abs(p.duration - song.duration) < 2500);
    }
    if (right && !changed && age < 4s && p.position > 10000) {
        right = false; // the same song again, and this is still the end of the first time
    }
    if (right && p.playing) {
        if (!f.failed) {
            sForm = (sForm + f.attempt) % Player::kForms;
        }
        f.stage = Stage::On;
        f.played = p.title;
        f.heard = 0;
        f.failed = false;
        if (sRole == Role::Solo || (sRole == Role::Host && !others_listen(now))) {
            sLocal.since = now - std::chrono::milliseconds(std::max(p.position, 0));
        } else if (const int elapsed = from.elapsed(now); elapsed > std::max(p.position, 0) + 8000) {
            sActs.push_back({Act::Seek, {}, elapsed + 500}); // the others are further already
        }
        if (song.title.empty() || song.duration == 0) {
            learn(song.key, p.title, p.artist, p.duration);
        }
    } else if (right && !p.playing) {
        if (age > 1s && now - f.lastPlay > 2s && !f.failed) {
            if (f.lastPlay != clock::time_point{} && age > 9s) {
                f.failed = true;
                return;
            }
            f.lastPlay = now;
            sActs.push_back({Act::Play, {}, 0});
        }
    } else if (!f.failed && age > (p.app ? 5s : 25s)) {
        f.opened = now;
        if (++f.attempt < Player::kForms) {
            sActs.push_back({Act::Open, song.id, (sForm + f.attempt) % Player::kForms});
        } else {
            f.failed = true;
        }
    }
}

void tick_on(const Queue &from, clock::time_point now, clock::duration step) {
    Follower &f = sFollower;
    const Playing &p = sPlaying;
    const Entry &song = *from.current;
    const int duration = p.duration > 0 && same_title(p.title, f.played) ? p.duration : song.duration;
    const auto over = [&] {
        if (now - f.lastDone > 2s) {
            f.lastDone = now;
            finished(f.key, now);
        }
    };
    const bool enough = duration > 0 ? std::max(f.heard, from.elapsed(now)) > duration - 12000 : f.heard > 20000;
    if (p.title.empty() || is_advertising(p) || same_title(p.title, f.played)) {
        f.awaySince = {};
        const bool closing = duration > 0 && enough && p.position >= duration - (p.playing ? 1200 : 2500);
        if (p.playing) {
            f.heard += ms(step);
            f.paused = false;
        } else if (!f.paused) {
            f.paused = true;
            f.pausedSince = now;
        }
        if (closing) {
            over();
        }
    } else if (enough) { // the app went on by itself
        over();
    } else if (f.awaySince == clock::time_point{}) {
        f.awaySince = now;
    } else if (now - f.awaySince > 2500ms) {
        f.stage = Stage::Away;
    }
}

void tick_follower(clock::time_point now, clock::duration step) {
    Follower &f = sFollower;
    const Playing &p = sPlaying;
    const Queue *from = queue(now);
    if (!sOn || !sPossible || from == nullptr) {
        return;
    }
    if (!from->current) {
        if (f.stage == Stage::Off) {
            return;
        }
        if (f.ending == clock::time_point{}) {
            f.ending = now;
        }
        const int left = p.duration > 0 && p.position >= 0 ? p.duration - p.position : -1;
        const bool mine = same_title(p.title, f.played) || f.stage == Stage::Opening;
        if (f.stage == Stage::Away || !p.playing) {
            f = {};
        } else if (!mine || left > 3500 || (left >= 0 && left < 450) || now - f.ending > 3s) {
            sActs.push_back({Act::Pause, {}, 0});
            f = {};
        }
        return;
    }
    f.ending = {};
    if (f.stage == Stage::Off || f.queue != from->name || f.key != from->current->key) {
        const bool held = f.stage == Stage::On && f.paused && !p.playing && now - f.pausedSince > 3s;
        if (f.stage != Stage::Away && !held) { // whoever has stopped the music or chosen something else gets no new song
            open_song(*from->current, from->name, now);
        }
        return;
    }
    if (f.title.empty()) {
        f.title = from->current->title;
    }
    switch (f.stage) {
        case Stage::Opening: tick_opening(*from, now); break;
        case Stage::On: tick_on(*from, now, step); break;
        case Stage::Away:
            if (p.playing && same_title(p.title, f.title)) {
                f.stage = Stage::On;
                f.awaySince = {};
            }
            break;
        default: break;
    }
}

// ---- threads

void run() {
    std::unique_ptr<Player> player = create_player();
    {
        std::lock_guard lock(sMutex);
        sPossible = player != nullptr;
    }
    auto last = clock::now();
    auto lastPoll = clock::time_point{};
    while (true) {
        bool poll;
        std::vector<Act> acts;
        {
            std::unique_lock lock(sMutex);
            sWake.wait_for(lock, 100ms, [] { return sStop || !sActs.empty(); });
            if (sStop) {
                return;
            }
            poll = player != nullptr && sOn && clock::now() - lastPoll > 350ms;
            acts = std::exchange(sActs, {});
        }
        for (const Act &act : acts) {
            if (player == nullptr) {
                break;
            }
            switch (act.kind) {
                case Act::Open:
                    if (!player->open(act.id, act.value)) {
                        std::lock_guard lock(sMutex);
                        sFollower.failed = true;
                    }
                    break;
                case Act::Play: player->play(); break;
                case Act::Pause: player->pause(); break;
                case Act::Seek: player->seek(act.value); break;
                case Act::App: player->open_app(); break;
            }
        }
        Playing playing;
        if (poll) {
            playing = player->poll();
            lastPoll = clock::now();
        }
        std::lock_guard lock(sMutex);
        const auto now = clock::now();
        const auto step = now - std::exchange(last, now);
        if (poll) {
            sPlaying = std::move(playing);
        } else if (!sOn) {
            sPlaying = {};
        }
        tick_queue(now, step);
        if (poll) {
            static auto lastFollow = now;
            const auto followStep = now - std::exchange(lastFollow, now);
            tick_follower(now, std::min<clock::duration>(followStep, 2s));
        }
        const bool between = sFollower.stage == Stage::Opening && !sFollower.failed && now - sFollower.opened < 15s && sSilent;
        sSilent = sOn && (sPlaying.playing || between);
    }
}

void run_lookups() {
    while (true) {
        Lookup job;
        std::string certificates;
        {
            std::unique_lock lock(sMutex);
            sLookupWake.wait(lock, [] { return sStop || !sLookups.empty(); });
            if (sStop) {
                return;
            }
            job = sLookups.front();
        }
        SongInfo info;
        const bool found = look_up(job.id, net::certificates(), info);
        std::lock_guard lock(sMutex);
        if (sStop) {
            return;
        }
        sLookups.pop_front();
        if (!found || !info.problem.empty()) {
            Log.warn("The page of {} has not been read: {}", job.id, info.problem);
        }
        Entry entry;
        entry.id = job.id;
        entry.title = clean_text(info.title, 80);
        entry.artist = clean_text(info.artist, 80);
        entry.duration = info.duration;
        entry.by = net::player_name();
        entry.owner = sOwner;
        say(entry.title.empty() ? "Added to the queue." : fmt::format("Added: {}", entry.title), false);
        if (sRole == Role::Guest) {
            sOutbox.push_back({0, {{"q", "add"}, {"id", entry.id}, {"t", entry.title}, {"a", entry.artist}, {"ms", entry.duration}, {"o", entry.owner}}});
        } else {
            insert(std::move(entry));
        }
    }
}

// ---- main thread

// Whoever leaves the others goes on alone with the songs there are. Own songs from before come after them.
void take_over() {
    if (!sHaveRemote || !sRemote.current) {
        return;
    }
    Queue own = std::exchange(sLocal, sRemote);
    sLocal.name = random_name();
    if (sFollower.queue == sRemote.name) {
        sFollower.queue = sLocal.name;
    }
    for (Entry &entry : own.next) {
        if (static_cast<int>(sLocal.next.size()) < kMaxSongs && std::none_of(sLocal.next.begin(), sLocal.next.end(), [&](const Entry &other) { return other.id == entry.id; })) {
            entry.key = sLocal.nextKey++;
            sLocal.next.push_back(std::move(entry));
        }
    }
}

void find_role() {
    Role role = Role::Solo;
    int slot = 0, count = 1;
    std::array<std::string, 4> names;
    if (auto *session = net::session()) {
        if (session->phase() == net::Session::Phase::Ended) {
            role = sRole == Role::Host ? Role::Host : Role::Solo;
        } else {
            role = session->is_host() ? Role::Host : Role::Guest;
            slot = session->slot();
            count = session->count();
            for (int i = 0; i < count; ++i) {
                const auto player = session->player(i);
                names[i] = player.name;
            }
        }
    } else if (net::session_requested()) {
        role = Role::Pending;
    } else if (const auto *room = net::room()) {
        role = room->you == 0 ? Role::Host : Role::Guest;
        slot = room->you;
        count = std::min<int>(4, static_cast<int>(room->members.size()));
        for (int i = 0; i < count; ++i) {
            names[i] = room->members[i].name;
        }
    }
    if (role != sRole) {
        if (sRole == Role::Guest && role == Role::Solo) {
            take_over();
        }
        sRole = role;
        sRoleSince = clock::now();
        sHaveRemote = false;
        sListening = {};
        sTellListening = true;
        sDirty = true;
    }
    if (count != sCount || names != sNames || slot != sSlot) {
        sCount = count;
        sNames = names;
        sSlot = slot;
        sDirty = true;
        sTellListening = true;
    }
}

Song as_song(const Entry &entry) { return {entry.key, entry.id, entry.title, entry.artist, entry.duration, entry.by, entry.owner == sOwner,
    sRole != Role::Guest || entry.owner == sOwner}; }

void load() {
    std::ifstream file(queue_file());
    const auto json = nlohmann::json::parse(file, nullptr, false);
    file.close();
    std::error_code ec;
    std::filesystem::remove(queue_file(), ec);
    if (!json.is_object()) {
        return;
    }
    const auto age = std::chrono::system_clock::now().time_since_epoch() - std::chrono::seconds(json.value("time", 0ll));
    if (age < -5s || age > 3min) {
        return; // that was another day
    }
    const auto now = clock::now() - std::chrono::duration_cast<clock::duration>(age);
    if (const std::string owner = json.value("owner", ""); !owner.empty()) {
        sOwner = owner.substr(0, 16); // the songs of before are still this player's
    }
    if (json.contains("queue")) {
        sLocal.read(json["queue"], now);
    }
    if (json.contains("following") && json["following"].is_object()) {
        const auto &f = json["following"];
        sFollower.stage = Stage::On;
        sFollower.queue = f.value("n", "");
        sFollower.key = f.value("k", 0);
        sFollower.id = f.value("id", "");
        sFollower.title = f.value("t", "");
        sFollower.played = f.value("p", "");
        sFollower.heard = f.value("ms", 0) + ms(age);
    }
}

void save() {
    nlohmann::json json = {{"time", std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count()}};
    json["owner"] = sOwner;
    json["queue"] = sLocal.write(clock::now(), 1024 * 1024);
    if (sFollower.stage == Stage::On) {
        json["following"] = {{"n", sFollower.queue}, {"k", sFollower.key}, {"id", sFollower.id}, {"t", sFollower.title}, {"p", sFollower.played},
            {"ms", sFollower.heard}};
    }
    std::ofstream file(queue_file());
    file << json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}

void start() {
    if (sStarted) {
        return;
    }
    sStarted = true;
    sStop = false;
    sOwner = random_name();
    sLocal.name = random_name();
    try {
        load();
    } catch (const nlohmann::json::exception &) {
        // then without
    }
    sOn = getSettings().audio.spotify.getValue();
    sThread = std::thread(run);
    sLookupThread = std::thread(run_lookups);
}

void shutdown() {
    if (!sStarted) {
        return;
    }
    sStarted = false;
    {
        std::lock_guard lock(sMutex);
        sStop = true;
        save();
    }
    sWake.notify_all();
    sLookupWake.notify_all();
    sThread.join();
    sLookupThread.join();
}

bool possible() {
    std::lock_guard lock(sMutex);
    return sPossible;
}

bool enabled() { return getSettings().audio.spotify.getValue(); }

void set_enabled(bool value) {
    if (getSettings().audio.spotify.getValue() != value) {
        getSettings().audio.spotify.setValue(value);
        config::Save();
    }
    std::lock_guard lock(sMutex);
    if (sOn == value) {
        return;
    }
    sOn = value;
    if (!value) {
        if ((sFollower.stage == Stage::On || sFollower.stage == Stage::Opening) && sPlaying.playing) {
            sActs.push_back({Act::Pause, {}, 0});
        }
        sFollower = {};
        sPlaying = {};
        sSilent = false;
    }
    sTellListening = true;
}

void update() {
    if (!sStarted) {
        return;
    }
    const auto now = clock::now();
    std::vector<Mail> outbox;
    std::vector<Message> messages;
    {
        std::lock_guard lock(sMutex);
        find_role();
        if (sRole == Role::Host && sCount > 1 && (sDirty || now - sLastState > 5s)) {
            sLastState = now;
            nlohmann::json state = sLocal.write(now, 14000);
            state["q"] = "state";
            for (int slot = 0; slot < sCount; ++slot) {
                if (slot != sSlot) {
                    sOutbox.push_back({slot, state});
                }
            }
        }
        sDirty = false;
        if (sRole == Role::Guest && (sTellListening || now - sLastTold > 5s)) {
            sLastTold = now;
            sOutbox.push_back({0, {{"q", "on"}, {"v", sOn && sPossible}}});
        }
        sTellListening = false;
        outbox = std::exchange(sOutbox, {});
        messages = std::exchange(sMessages, {});
    }
    for (const Mail &mail : outbox) {
        net::send_note(mail.slot, mail.message);
    }
    for (const Message &message : messages) {
        ui::prepare_text(message.text);
        if (message.always || !getSettings().audio.queueSidebar.getValue()) {
            ui::push_toast({.title = "Spotify Queue", .content = ui::escape(message.text), .duration = 3s});
        }
    }

    const float seconds = sLastUpdate == clock::time_point{} ? 0.0f : std::chrono::duration<float>(now - sLastUpdate).count();
    sLastUpdate = now;
    const float music = sSilent ? std::max(0.0f, sMusic - seconds / 0.5f) : std::min(1.0f, sMusic + seconds / 1.2f);
    if (music != sMusic) {
        sMusic = music;
        partyboard_audio_volume_update();
    }
}

View view() {
    std::lock_guard lock(sMutex);
    View view;
    const auto now = clock::now();
    if (const Queue *from = queue(now)) {
        if (from->current) {
            view.current = as_song(*from->current);
            view.elapsed = std::max(0, from->elapsed(now));
            if (from->current->duration > 0) {
                view.elapsed = std::min(view.elapsed, from->current->duration);
            }
        }
        for (const Entry &entry : from->next) {
            view.next.push_back(as_song(entry));
        }
    }
    if (!view.current && sPlaying.playing) {
        view.otherTitle = sPlaying.title;
        view.otherArtist = sPlaying.artist;
    }
    return view;
}

std::string status() {
    std::lock_guard lock(sMutex);
    if (!sPossible) {
        return "This only works in the Windows version of the game.";
    }
    if (!sOn) {
        return "Off. The game plays its own music.";
    }
    if (!sLookups.empty()) {
        return "Looking up the song...";
    }
    switch (sFollower.stage) {
        case Stage::Opening:
            if (sFollower.failed) {
                return "Spotify didn't start the song by itself. Press play in Spotify once.";
            }
            return "Spotify is starting the song...";
        case Stage::Away: return "You are listening to something else in Spotify.";
        case Stage::On:
            return sFollower.paused ? "Paused in Spotify." : "Playing from the queue.";
        default: break;
    }
    if (sPlaying.playing) {
        return "Playing what you have chosen in Spotify.";
    }
    return "Add a song to start.";
}

bool shared() {
    std::lock_guard lock(sMutex);
    return sRole == Role::Host || sRole == Role::Guest;
}

bool away() {
    std::lock_guard lock(sMutex);
    return sOn && (sFollower.stage == Stage::Away || (sFollower.stage == Stage::On && sFollower.paused));
}

bool is_link(const std::string &text) { return text.find("spotify:") != std::string::npos || text.find("open.spotify.com") != std::string::npos; }

void add(const std::string &text) {
    const auto songs = find_songs(text);
    std::lock_guard lock(sMutex);
    if (songs.empty()) {
        if (is_link(text)) {
            say("That is the link of an album, a playlist or something else. Copy the link of a song.");
        } else {
            say("There is no copied song. In Spotify, right-click a song and choose Share, then Copy Song Link.");
        }
        return;
    }
    for (const std::string &id : songs) {
        if (sLookups.size() < static_cast<size_t>(kMaxSongs)) {
            sLookups.push_back({id});
        }
    }
    sLookupWake.notify_all();
}

void add_copied() {
    char *text = SDL_GetClipboardText();
    add(text != nullptr ? text : "");
    SDL_free(text);
}

void remove(int key) {
    std::lock_guard lock(sMutex);
    if (sRole == Role::Guest) {
        sOutbox.push_back({0, {{"q", "remove"}, {"k", key}, {"o", sOwner}}});
        return;
    }
    std::erase_if(sLocal.next, [key](const Entry &entry) { return entry.key == key; });
    sDirty = true;
}

void skip() {
    std::lock_guard lock(sMutex);
    sFollower.paused = false;
    if (sRole == Role::Guest) {
        if (sRemote.current) {
            sOutbox.push_back({0, {{"q", "skip"}, {"k", sRemote.current->key}}});
        }
    } else if (sLocal.current) {
        go_on(clock::now());
    }
}

void rejoin() {
    std::lock_guard lock(sMutex);
    sFollower = {};
}

void open_app() {
    std::lock_guard lock(sMutex);
    sActs.push_back({Act::App, {}, 0});
    sWake.notify_all();
}

bool silences_game() { return sSilent; }
float game_music() { return sMusic; }

void receive(int slot, const nlohmann::json &message) {
    if (!message.is_object() || slot < 0 || slot >= 4) {
        return;
    }
    std::lock_guard lock(sMutex);
    const auto now = clock::now();
    try {
        const std::string what = message.value("q", "");
        if (sRole == Role::Guest && slot == 0) {
            if (what == "state") {
                Queue old = std::move(sRemote);
                const bool had = sHaveRemote;
                sRemote = {};
                sHaveRemote = sRemote.read(message, now);
                sRemoteMore = message.value("more", 0);
                for (const Entry &entry : sRemote.next) {
                    if (had && old.name == sRemote.name && entry.key >= old.nextKey && entry.owner != sOwner) {
                        say(fmt::format("{} added {}", entry.by, entry.title.empty() ? "a song" : entry.title), false);
                    }
                }
            } else if (what == "note") {
                say(clean_text(message.value("text", ""), 120));
            }
            return;
        }
        if (sRole != Role::Host || slot == sSlot || slot >= sCount) {
            return;
        }
        const int key = message.value("k", 0);
        if (what == "on") {
            const bool was = sListening[slot] != clock::time_point{};
            sListening[slot] = message.value("v", false) ? now : clock::time_point{};
            if (!was) {
                sDirty = true;
            }
        } else if (what == "add") {
            Entry entry;
            entry.id = message.value("id", "");
            entry.title = clean_text(message.value("t", ""), 80);
            entry.artist = clean_text(message.value("a", ""), 80);
            entry.duration = std::clamp(message.value("ms", 0), 0, 6 * 3600 * 1000);
            entry.owner = message.value("o", "").substr(0, 16);
            entry.by = clean_text(sNames[slot], 16);
            if (!valid_id(entry.id)) {
                return;
            }
            if (static_cast<int>(sLocal.next.size()) >= kMaxSongs) {
                sOutbox.push_back({slot, {{"q", "note"}, {"text", "The queue is full."}}});
                return;
            }
            say(fmt::format("{} added {}", entry.by, entry.title.empty() ? "a song" : entry.title), false);
            insert(std::move(entry));
        } else if (what == "remove") {
            const std::string owner = message.value("o", "");
            std::erase_if(sLocal.next, [&](const Entry &entry) { return entry.key == key && entry.owner == owner; });
            sDirty = true;
        } else if (what == "skip") {
            if (sLocal.current && sLocal.current->key == key) {
                say(fmt::format("{} skipped the song", clean_text(sNames[slot], 16)), false);
                sFollower.paused = false;
                go_on(now);
            }
        } else if (what == "done") {
            finished(key, now);
        } else if (what == "info") {
            learn(key, message.value("t", ""), message.value("a", ""), std::clamp(message.value("ms", 0), 0, 6 * 3600 * 1000));
        }
    } catch (const nlohmann::json::exception &) {
        // not from this version of the game
    }
}

}
