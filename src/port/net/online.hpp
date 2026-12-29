#pragma once

#include "session.hpp"

#include <string>
#include <vector>

// The lobby as the menu sees it, and the change from the lobby into a game and back. All of this is for the main thread.
namespace partyboard::net {

struct RoomEntry {
    std::string id, name, host;
    int players = 0, max = 0;
    bool locked = false, playing = false, same = false;
    bool operator==(const RoomEntry &) const = default;
};
struct RoomMember {
    std::string name;
    bool operator==(const RoomMember &) const = default;
};
struct Room {
    std::string id, name;
    bool locked = false;
    int max = 0;
    int you = 0;
    std::vector<RoomMember> members;
    std::vector<std::string> mods; // what the host has turned on
    bool operator==(const Room &) const = default;
};
enum class LobbyState { Off, Connecting, Connected };

std::string player_name();
bool has_server();
LobbyState lobby_state();
const std::string &lobby_error(); // the last problem, empty if there is none
void clear_lobby_error();
const std::vector<RoomEntry> &rooms();
bool rooms_known();
const Room *room();
unsigned lobby_revision(); // changes whenever any of the above does

void refresh_rooms(); // connects first if needed, like the next two
void create_room(const std::string &name, const std::string &password, int max);
void join_room(const std::string &id, const std::string &password);
void leave_room();
void check_server(); // connects, so that the state or the error says whether the address is right
bool connected_once(); // the server that is set has answered since the game was started
std::string room_invite(); // for the room this player is in, empty without one
bool invite_is_local(); // it only works on this PC, as the server's address does
bool join_with_invite(const std::string &text); // false if there is none in the text
void kick_player(int slot);
void send_note(int slot, const nlohmann::json &note); // to another player in the room or in the running game
void start_room();
void disconnect_lobby();

// ---- a running session

Session *session();
void leave_session(); // back to the normal game

void update(); // every time the menu updates

// ---- for portmain.cpp

std::string certificates();
bool session_requested();  // this process was started to play online
void apply_early_settings();
void open_session();       // after the disc was opened
bool session_starting();   // still connecting, the menu shows how it goes
void session_first_message(); // tells the player why the last session ended
void shutdown();
void relaunch(int argc, char **argv); // the last thing the process does, if anything asked for it

}
