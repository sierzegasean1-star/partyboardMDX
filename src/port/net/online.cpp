#include "online.hpp"

#include "port/config.hpp"
#include "port/main.h"
#include "port/mods.h"
#include "port/netplay.h"
#include "port/port_version.h"
#include "port/settings.h"

#include "../iso_validate.hpp"
#include "../music/music.hpp"
#include "../ui/modal.hpp"
#include "../ui/multiplayer.hpp"
#include "../ui/ui.hpp"

#include <aurora/lib/logging.hpp>
#include <dolphin/card.h>
#include <fmt/format.h>
#include <partyboard_version.h>
#include <zstd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>


namespace partyboard::net {
void start_again(int argc, char **argv); // relaunch.cpp
}

extern "C" void partyboard_net_session_begin(partyboard::net::Session *session, OSTime time);

namespace partyboard::net {
namespace {

aurora::Module Log("partyboard::net");

constexpr const char *kSessionVariable = "PARTYBOARD_NET_SESSION";
constexpr const char *kMessageVariable = "PARTYBOARD_NET_MESSAGE";

std::unique_ptr<LobbySocket> sLobby;
LobbyState sState = LobbyState::Off;
std::string sLobbyUrl;
std::string sInviteUrl; // the server of the invite that was used, if it isn't the one in the settings
std::string sAnsweredUrl; // the last server that answered
std::string sPassword; // of the room that this player opened or joined
std::string sError;
std::vector<RoomEntry> sRooms;
bool sRoomsKnown = false;
std::optional<Room> sRoom;
unsigned sRevision = 0;
std::vector<nlohmann::json> sWaiting; // goes out as soon as the server answers
nlohmann::json sSentInfo;

nlohmann::json sRequest; // the session this process was started for
std::unique_ptr<Session> sSession;
OSTime sSessionTime = 0;
bool sRelaunch = false;
std::string sRelaunchSession;
std::string sRelaunchMessage;
bool sEndShown = false;
std::array<bool, kMaxPlayers> sLeftShown{};

std::string variable(const char *name) {
    const char *value = std::getenv(name);
    return value != nullptr ? value : "";
}

void set_variable(const char *name, const std::string &value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

std::string read_file(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Players need the very same game. Windows and Linux calculate a few things differently.
std::string build_id() {
#ifdef _WIN32
    return PARTY_BOARD_WC_REVISION "-windows-" PARTY_BOARD_ARCH;
#elif defined(__APPLE__)
    return PARTY_BOARD_WC_REVISION "-mac-" PARTY_BOARD_ARCH;
#else
    return PARTY_BOARD_WC_REVISION "-linux-" PARTY_BOARD_ARCH;
#endif
}

std::string disc_id() {
    static std::string path, id;
    const std::string &current = getSettings().backend.isoPath.getValue();
    if (current != path || id.empty()) {
        path = current;
        const uint64_t print = current.empty() ? 0 : iso::fingerprint(current.c_str());
        id = print != 0 ? fmt::format("{:016x}", print) : "";
    }
    return id;
}

void changed() { ++sRevision; }

void problem(std::string text) {
    sError = std::move(text);
    changed();
}

void close_lobby() {
    sLobby.reset();
    sState = LobbyState::Off;
    sRooms.clear();
    sRoomsKnown = false;
    sRoom.reset();
    sWaiting.clear();
    sSentInfo = nullptr;
    sPassword.clear();
    changed();
}

std::string chosen_server() { return sInviteUrl.empty() ? server_url(getSettings().online.server.getValue()) : sInviteUrl; }

bool open_lobby() {
    const std::string url = chosen_server();
    if (url.empty()) {
        problem("Enter the address of your server first.");
        return false;
    }
    if (sLobby != nullptr && url == sLobbyUrl) {
        return true;
    }
    close_lobby();
    if (disc_id().empty()) {
        problem("Select your disc image first.");
        return false;
    }
    sLobbyUrl = url;
    sState = LobbyState::Connecting;
    sLobby = std::make_unique<LobbySocket>(url, certificates(), false);
    return true;
}

void request(nlohmann::json message) {
    sError.clear();
    changed();
    if (!open_lobby()) {
        return;
    }
    if (sState == LobbyState::Connected) {
        sLobby->send(message);
    } else {
        sWaiting.push_back(std::move(message));
    }
}

nlohmann::json chosen_mods() {
    auto list = nlohmann::json::array();
    for (int id = 0; id < MOD_MAX; ++id) {
        if (const int choice = partyboard_mod(id); choice != 0) {
            int length = 0;
            const char *text = mods::choice_name(id, choice, length);
            list.push_back(fmt::format("{}: {}", mods::info(id).name, std::string_view(text, length)));
        }
    }
    return list;
}

void handle(const nlohmann::json &json) {
    const std::string type = json.value("t", "");
    if (type == "hello") {
        sState = LobbyState::Connected;
        sAnsweredUrl = sLobbyUrl;
        for (const auto &message : std::exchange(sWaiting, {})) {
            sLobby->send(message);
        }
        changed();
    } else if (type == "rooms") {
        std::vector<RoomEntry> rooms;
        for (const auto &room : json["rooms"]) {
            rooms.push_back({room.value("id", ""), room.value("name", ""), room.value("host", ""), room.value("players", 0), room.value("max", 0),
                room.value("locked", false), room.value("playing", false), room.value("same", false)});
        }
        if (!sRoomsKnown || rooms != sRooms) {
            sRooms = std::move(rooms);
            sRoomsKnown = true;
            changed();
        }
    } else if (type == "room") {
        Room room;
        room.id = json.value("id", "");
        room.name = json.value("name", "");
        room.locked = json.value("locked", false);
        room.max = json.value("max", 0);
        room.you = json.value("you", 0);
        for (const auto &member : json["members"]) {
            room.members.push_back({member.value("name", "")});
        }
        if (json.contains("info") && json["info"].is_object() && json["info"].contains("mods") && json["info"]["mods"].is_array()) {
            for (const auto &mod : json["info"]["mods"]) {
                if (mod.is_string() && room.mods.size() < 100) {
                    room.mods.push_back(mod.get<std::string>());
                }
            }
        }
        if (!sRoom) {
            sSentInfo = nullptr;
        }
        if (!sRoom || !(*sRoom == room)) {
            if (sRoom && room.members.size() > sRoom->members.size()) {
                ui::push_toast({.title = "Multiplayer", .content = ui::escape(room.members.back().name + " joined the room."),
                    .duration = std::chrono::seconds(4)});
            }
            sRoom = std::move(room);
            changed();
        }
    } else if (type == "sig") {
        if (sRoom && json.contains("d") && json["d"].is_object() && json["d"].contains("m")) {
            music::receive(json.value("from", -1), json["d"]["m"]);
        }
    } else if (type == "closed") {
        sRoom.reset();
        sSentInfo = nullptr;
        problem(json.value("text", "The room was closed."));
        ui::push_toast({.title = "Multiplayer", .content = ui::escape(sError), .duration = std::chrono::seconds(5)});
    } else if (type == "error") {
        const std::string code = json.value("code", "");
        if (code == "build") {
            problem("You and the host have different versions of the game. Close it on both PCs and start it again with Play MP4DX.bat, which gets the newest one.");
        } else if (code == "disc") {
            problem("You and the host have different disc images. Everyone needs the same one of Mario Party 4 DX.");
        } else if (code == "gone") {
            problem("That room is not there anymore. Ask your friend for a new invite.");
        } else {
            problem(json.value("text", "The server reported a problem."));
        }
        if (code == "protocol") {
            const std::string text = sError;
            close_lobby();
            problem(text);
        }
    } else if (type == "start") {
        const nlohmann::json request = {{"url", sLobbyUrl}, {"id", json.value("id", "")}, {"token", json.value("token", "")},
            {"slot", json.value("slot", 0)}, {"count", json.value("count", 0)}};
        sRelaunchSession = request.dump();
        sRelaunch = true;
        PartyBoard_IsRunning = false;
    }
}

void update_lobby() {
    if (sLobby == nullptr) {
        return;
    }
    for (auto &event : sLobby->poll()) {
        switch (event.type) {
            case LobbySocket::Event::Open:
                sLobby->send({{"t", "hello"}, {"v", kProtocol}, {"name", player_name()}, {"build", build_id()}, {"disc", disc_id()}});
                break;
            case LobbySocket::Event::Closed: {
                const bool was = sState == LobbyState::Connected;
                const bool invited = !sInviteUrl.empty();
                Log.warn("Lobby connection closed: {}", event.data);
                close_lobby();
                sInviteUrl.clear();
                problem(was          ? "The connection to the server was lost."
                        : invited    ? "The server of this invite cannot be reached. Check your internet connection, or ask your friend for a new invite."
                                     : "The server cannot be reached. Check the address and your internet connection.");
                return;
            }
            case LobbySocket::Event::Json:
                try {
                    handle(event.json);
                } catch (const nlohmann::json::exception &e) {
                    Log.warn("The server sent something strange: {}", e.what());
                }
                if (sLobby == nullptr || sRelaunch) {
                    return;
                }
                break;
            default:
                break;
        }
    }
    if (sRoom && sRoom->you == 0) {
        nlohmann::json info = {{"mods", chosen_mods()}};
        if (info != sSentInfo) {
            sSentInfo = info;
            sLobby->send({{"t", "info"}, {"info", info}});
        }
    }
}

// ---- what everyone gets from the host

const char *card_region() { return version::isRegionPal() ? "EUR" : "USA"; }

std::string make_setup() {
    nlohmann::json json;
    const auto &settings = getSettings();
    sSessionTime = OSGetTime();
    if (const std::string test = variable("PARTYBOARD_NET_TEST_TIME"); !test.empty()) {
        sSessionTime = static_cast<OSTime>(std::atoll(test.c_str())) * OS_TIMER_CLOCK; // the same game again
    }
    json["time"] = sSessionTime;
    json["language"] = static_cast<int>(settings.game.language.getValue());
    json["speedrun"] = settings.game.speedrunMode.getValue();
    json["minigames"] = settings.game.unlockAllMinigames.getValue();
    json["gnarly"] = settings.game.unlockBowsersGnarlyParty.getValue();
    json["skipBoot"] = settings.backend.skipBootSequence.getValue();
    json["mods"] = nlohmann::json::object();
    for (int id = 0; id < MOD_MAX; ++id) {
        json["mods"][mods::info(id).key] = mods::get(id);
    }
    std::string data;
    json["cards"] = nlohmann::json::array();
    for (const char *slot : {"A", "B"}) {
        const std::string name = fmt::format("MemoryCard{}.{}.raw", slot, card_region());
        const std::string card = read_file(PartyBoard_ConfigPath / name);
        json["cards"].push_back({{"name", name}, {"size", card.size()}});
        data += card;
    }
    const std::string head = json.dump();
    std::string all = std::to_string(head.size()) + "\n" + head + data;
    std::string packed(ZSTD_compressBound(all.size()), '\0');
    packed.resize(ZSTD_compress(packed.data(), packed.size(), all.data(), all.size(), 9));
    Log.info("Setup for the other players: {} bytes", packed.size());
    return packed;
}

std::filesystem::path online_folder() { return PartyBoard_ConfigPath / "online"; }

bool use_setup(const std::string &packed) {
    const auto size = ZSTD_getFrameContentSize(packed.data(), packed.size());
    if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN || size > 64u * 1024 * 1024) {
        return false;
    }
    std::string all(size, '\0');
    if (ZSTD_decompress(all.data(), all.size(), packed.data(), packed.size()) != size) {
        return false;
    }
    const size_t line = all.find('\n');
    if (line == std::string::npos || line > 8) {
        return false;
    }
    const size_t length = std::strtoul(all.c_str(), nullptr, 10);
    if (line + 1 + length > all.size()) {
        return false;
    }
    const auto json = nlohmann::json::parse(all.begin() + line + 1, all.begin() + line + 1 + length, nullptr, false);
    if (!json.is_object()) {
        return false;
    }
    try {
        auto &settings = getSettings();
        sSessionTime = json.at("time").get<OSTime>();
        settings.game.language.setOverrideValue(static_cast<GameLanguage>(std::clamp(json.at("language").get<int>(), 0, 4)));
        settings.game.speedrunMode.setOverrideValue(json.at("speedrun").get<bool>());
        settings.game.unlockAllMinigames.setOverrideValue(json.at("minigames").get<bool>());
        settings.game.unlockBowsersGnarlyParty.setOverrideValue(json.at("gnarly").get<bool>());
        settings.backend.skipBootSequence.setOverrideValue(json.at("skipBoot").get<bool>());
        for (int id = 0; id < MOD_MAX; ++id) {
            mods::set_for_session(id, json.at("mods").at(mods::info(id).key).get<int>());
        }
        // The host's save goes into a folder of its own, this player's save stays as it is.
        std::error_code ec;
        std::filesystem::remove_all(online_folder(), ec);
        std::filesystem::create_directories(online_folder(), ec);
        size_t at = line + 1 + length;
        for (const auto &card : json.at("cards")) {
            const std::string name = card.at("name").get<std::string>();
            const size_t bytes = card.at("size").get<size_t>();
            const bool known = name == fmt::format("MemoryCardA.{}.raw", card_region()) || name == fmt::format("MemoryCardB.{}.raw", card_region());
            if (!known || bytes > all.size() - at) {
                return false;
            }
            if (bytes != 0) {
                std::ofstream file(online_folder() / name, std::ios::binary);
                file.write(all.data() + at, static_cast<std::streamsize>(bytes));
                if (!file) {
                    return false;
                }
            }
            at += bytes;
        }
    } catch (const nlohmann::json::exception &) {
        return false;
    }
    return true;
}

void back_to_normal(const std::string &message) {
    sRelaunchSession.clear();
    sRelaunchMessage = message;
    sRelaunch = true;
    PartyBoard_IsRunning = false;
}

void update_session() {
    if (sSession == nullptr || sRelaunch) {
        return;
    }
    for (const auto &[from, note] : sSession->take_notes()) {
        music::receive(from, note);
    }
    for (int i = 0; i < sSession->count(); ++i) {
        const auto player = sSession->player(i);
        if (!player.here && !sLeftShown[i]) {
            sLeftShown[i] = true;
            ui::push_toast({.title = "Multiplayer", .content = ui::escape(player.name + " left. The computer takes over."),
                .duration = std::chrono::seconds(6)});
        }
    }
    if (sSession->take_desync()) {
        Log.error("The games are not the same anymore");
        ui::push_toast({.type = "controller", .title = "Out of sync",
            .content = "The game is not the same for everyone anymore. Leave and start a new room.", .duration = std::chrono::seconds(20)});
    }
    if (sSession->phase() == Session::Phase::Ended && !sEndShown) {
        sEndShown = true;
        const std::string why = sSession->status();
        const auto leave = [why](ui::Modal &) { back_to_normal(""); };
        if (!PartyBoard_IsGameLaunched) {
            back_to_normal(why);
            return;
        }
        ui::push_document(std::make_unique<ui::Modal>(ui::Modal::Props{
            .title = "Online Game Over",
            .bodyRml = ui::escape(why),
            .actions = {{.label = "OK", .onPressed = leave}},
            .onDismiss = leave,
        }));
    }
}

}

std::string certificates() {
    static const std::string text = [] {
        const std::string file = read_file(ui::resource_path("cacert.pem"));
        // The library knows it by its first line.
        const size_t start = file.find("-----BEGIN CERTIFICATE-----");
        return start == std::string::npos ? std::string() : file.substr(start);
    }();
    return text;
}

std::string player_name() {
    const std::string &name = getSettings().online.playerName.getValue();
    return name.empty() ? "Player" : name;
}

bool has_server() { return !chosen_server().empty(); }
LobbyState lobby_state() { return sState; }
const std::string &lobby_error() { return sError; }
void clear_lobby_error() {
    if (!sError.empty()) {
        problem("");
    }
}
const std::vector<RoomEntry> &rooms() { return sRooms; }
bool rooms_known() { return sRoomsKnown; }
const Room *room() { return sRoom ? &*sRoom : nullptr; }
unsigned lobby_revision() { return sRevision; }

void refresh_rooms() { request({{"t", "list"}}); }
void create_room(const std::string &name, const std::string &password, int max) {
    request({{"t", "create"}, {"name", name}, {"password", password}, {"max", max}});
    sPassword = password;
}
void join_room(const std::string &id, const std::string &password) {
    request({{"t", "join"}, {"id", id}, {"password", password}});
    sPassword = password;
}
void check_server() { refresh_rooms(); }
bool connected_once() { return !sAnsweredUrl.empty() && sAnsweredUrl == chosen_server(); }
std::string room_invite() {
    return sRoom ? make_invite({sLobbyUrl, sRoom->id, sRoom->locked ? sPassword : ""}) : "";
}
bool invite_is_local() {
    const std::string host = sLobbyUrl.substr((std::min)(sLobbyUrl.size(), sLobbyUrl.find("://") + 3));
    return host.rfind("localhost", 0) == 0 || host.rfind("127.", 0) == 0;
}
bool join_with_invite(const std::string &text) {
    const auto invite = find_invite(text);
    if (!invite) {
        return false;
    }
    sInviteUrl.clear();
    auto &setting = getSettings().online.server;
    if (server_url(setting.getValue()).empty()) {
        setting.setValue(invite->server); // so the player can open rooms, too
        config::Save();
    } else if (server_url(setting.getValue()) != invite->server) {
        sInviteUrl = invite->server; // the player's own server stays
    }
    join_room(invite->id, invite->password);
    return true;
}
void leave_room() {
    if (sRoom) {
        sLobby->send({{"t", "leave"}});
        sRoom.reset();
        sSentInfo = nullptr;
        changed();
    }
}
void kick_player(int slot) {
    if (sRoom) {
        sLobby->send({{"t", "kick"}, {"slot", slot}});
    }
}
void send_note(int slot, const nlohmann::json &note) {
    if (sSession != nullptr) {
        sSession->send_note(slot, note);
    } else if (sRoom && sLobby != nullptr) {
        sLobby->send({{"t", "sig"}, {"to", slot}, {"d", {{"m", note}}}});
    }
}
void start_room() {
    if (sRoom) {
        sLobby->send({{"t", "start"}});
    }
}
void disconnect_lobby() {
    if (sLobby != nullptr) {
        close_lobby();
    }
    sInviteUrl.clear();
}

Session *session() { return sSession.get(); }
void leave_session() { back_to_normal(""); }

void update() {
    update_lobby();
    update_session();
}

bool session_requested() {
    static const bool requested = [] {
        const std::string text = variable(kSessionVariable);
        set_variable(kSessionVariable, "");
        sRequest = nlohmann::json::parse(text, nullptr, false);
        return sRequest.is_object();
    }();
    return requested;
}

void apply_early_settings() {
    auto &settings = getSettings();
    settings.game.pauseOnFocusLost.setOverrideValue(false); // everyone else would have to wait
    settings.backend.skipPreLaunchUI.setOverrideValue(true);
    settings.backend.cardFileType.setOverrideValue(static_cast<int>(CARD_RAWIMAGE));
}

void open_session() {
    SessionInfo info;
    info.url = sRequest.value("url", "");
    info.id = sRequest.value("id", "");
    info.token = sRequest.value("token", "");
    info.slot = std::clamp(sRequest.value("slot", 0), 0, kMaxPlayers - 1);
    info.count = std::clamp(sRequest.value("count", 2), 2, kMaxPlayers);
    info.build = build_id();
    info.disc = disc_id();
    info.certificates = certificates();
    info.relayOnly = !variable("PARTYBOARD_NET_TEST_RELAY").empty();
    info.testLoss = std::atoi(variable("PARTYBOARD_NET_TEST_LOSS").c_str());
    info.testLag = std::atoi(variable("PARTYBOARD_NET_TEST_LAG").c_str());
    sSession = std::make_unique<Session>(info);
    if (sSession->is_host()) {
        sSession->provide_setup(make_setup());
    }
    ui::push_document(std::make_unique<ui::OnlineStatus>());
}

bool session_starting() {
    if (sSession == nullptr) {
        return false;
    }
    if (sSession->phase() == Session::Phase::Setup) {
        if (!sSession->is_host()) {
            const auto setup = sSession->take_setup();
            if (!setup || !use_setup(*setup)) {
                back_to_normal("The host's settings did not arrive.");
                return false;
            }
        }
        sSession->setup_done();
    }
    if (sSession->phase() == Session::Phase::Running) {
        partyboard_net_session_begin(sSession.get(), sSessionTime);
        return false;
    }
    return true;
}

void session_first_message() {
    const std::string message = variable(kMessageVariable);
    set_variable(kMessageVariable, "");
    if (!message.empty()) {
        ui::push_toast({.title = "Multiplayer", .content = ui::escape(message), .duration = std::chrono::seconds(8)});
    }
}

void shutdown() {
    close_lobby();
    if (sSession != nullptr) {
        partyboard_net_session_begin(nullptr, 0);
        sSession->leave();
        sSession.reset();
    }
}

void relaunch(int argc, char **argv) {
    if (!sRelaunch && !PartyBoard_RestartRequested) {
        return;
    }
    set_variable(kSessionVariable, sRelaunchSession);
    set_variable(kMessageVariable, sRelaunchMessage);
    std::fflush(nullptr);
    start_again(argc, argv);
}

}

extern "C" void partyboard_net_card_setup(void) {
    const auto *session = partyboard::net::session();
    if (session != nullptr && !session->is_host()) {
        const auto folder = (partyboard::net::online_folder() / "").u8string();
        CARDSetBasePath(reinterpret_cast<const char *>(folder.c_str()), 2);
    }
}
