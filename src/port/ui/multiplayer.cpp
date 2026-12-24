#include "multiplayer.hpp"

#include "../net/online.hpp"
#include "port/config.hpp"
#include "port/main.h"
#include "port/netplay.h"
#include "port/settings.h"
#include "string_button.hpp"
#include "ui.hpp"

#include <SDL3/SDL_clipboard.h>
#include <fmt/format.h>

namespace partyboard::ui {
namespace {

    using namespace std::chrono_literals;

    // What was typed stays while the menu is closed.
    std::string sRoomName;
    std::string sRoomPassword;
    int sRoomPlayers = net::kMaxPlayers;
    std::string sJoinPassword;

    int sStatusCount = 0;

    class PasswordButton : public BaseStringButton {
    public:
        PasswordButton(Rml::Element *parent, Rml::String key, std::string &value)
            : BaseStringButton(parent, { .key = std::move(key), .type = "password", .maxLength = 64 })
            , mValue(value)
        {
        }

    protected:
        Rml::String format_value() override
        {
            return mValue.empty() ? "None" : Rml::String(std::min<size_t>(mValue.size(), 16), '*');
        }
        Rml::String input_value() override
        {
            return mValue;
        }
        void set_value(Rml::String value) override
        {
            mValue = std::move(value);
        }

    private:
        std::string &mValue;
    };

    std::string room_name()
    {
        return sRoomName.empty() ? net::player_name() + "'s Room" : sRoomName;
    }

    constexpr const char *kHowItWorks = "Every player needs this same version of the game, the same MP4DX disc image and the same server address."
                                        "<br/><br/>Every player uses the controller of <b>port 1</b> on their own PC."
                                        "<br/><br/>Everyone plays with the host's mods, cheats and save file. Your own save file is not touched."
                                        "<br/><br/>Players in a room connect to each other directly, so they can find out each other's IP address. "
                                        "Only play with people you trust.";

} // namespace

Multiplayer::Multiplayer(Pane &left, Pane &right)
    : mLeft(left)
    , mRight(right)
{
    net::clear_lobby_error();
    mRevision = net::lobby_revision();
    build_left();
}

// The list is only kept open while someone looks at it.
Multiplayer::~Multiplayer()
{
    if (net::room() == nullptr) {
        net::disconnect_lobby();
    }
}

// Changes when the left side needs other buttons.
std::string Multiplayer::left_key() const
{
    if (auto *session = net::session()) {
        std::string key = "session";
        for (int i = 0; i < session->count(); ++i) {
            key += session->player(i).here ? '1' : '0';
        }
        return key;
    }
    if (const auto *room = net::room()) {
        std::string key = "room" + room->id;
        for (const auto &member : room->members) {
            key += '\n' + member.name;
        }
        return key;
    }
    return "lobby";
}

std::string Multiplayer::status_text() const
{
    if (net::session() != nullptr) {
        return "You are playing online.";
    }
    if (!net::lobby_error().empty()) {
        return net::lobby_error();
    }
    if (const auto *room = net::room()) {
        if (room->you != 0) {
            return "Waiting for the host to start the game.";
        }
        return room->members.size() < 2 ? "Waiting for players to join." : "Everyone here? Then start the game.";
    }
    if (!net::has_server()) {
        return "Enter the address of your server to play online.";
    }
    return net::lobby_state() == net::LobbyState::Connecting ? "Connecting..." : "Create a room, or search for one.";
}

void Multiplayer::build_left()
{
    mLeftKey = left_key();
    mLeft.clear();
    mRight.clear();
    mSide = Side::Nothing;
    mStart = nullptr;
    mStatus = mLeft.add_rml(escape(status_text()));
    mStatusShown = status_text();
    if (net::session() != nullptr) {
        build_session();
    }
    else if (net::room() != nullptr) {
        build_room();
    }
    else {
        build_lobby();
    }
}

void Multiplayer::build_lobby()
{
    mRight.add_rml(kHowItWorks);

    mLeft.add_section("Play Online");
    mLeft.register_control(mLeft.add_select_button({
                               .key = "Create Room",
                               .getValue = [] { return Rml::String(); },
                               .isDisabled = [] { return !net::has_server(); },
                           }),
        mRight, [this](Pane &pane) { show_create(pane); });
    mLeft.register_control(mLeft.add_select_button({
                               .key = "Search for Rooms",
                               .getValue = [] { return Rml::String(); },
                               .isDisabled = [] { return !net::has_server(); },
                           }),
        mRight, [this](Pane &pane) {
            if (mSide != Side::Search) {
                mLastRefresh = std::chrono::steady_clock::now();
                net::refresh_rooms();
            }
            show_rooms(pane);
        });

    mLeft.add_section("Setup");
    auto &name = mLeft.add_child<StringButton>(StringButton::Props {
        .key = "Your Name",
        .getValue = [] { return net::player_name(); },
        .setValue =
            [](Rml::String value) {
                getSettings().online.playerName.setValue(value);
                config::Save();
                net::disconnect_lobby(); // the server learns the name when connecting
            },
        .maxLength = 16,
    });
    mLeft.register_control(name, mRight, [this](Pane &pane) {
        mSide = Side::Other;
        pane.add_text("The name other players see.");
    });
    auto &server = mLeft.add_child<StringButton>(StringButton::Props {
        .key = "Server",
        .getValue = [] { return getSettings().online.server.getValue(); },
        .setValue =
            [](Rml::String value) {
                getSettings().online.server.setValue(value);
                config::Save();
                net::disconnect_lobby();
                net::clear_lobby_error();
            },
        .maxLength = 200,
    });
    mLeft.register_control(server, mRight, [this](Pane &pane) {
        mSide = Side::Other;
        pane.add_button("Paste").on_pressed([] {
            if (char *text = SDL_GetClipboardText()) {
                if (!net::server_url(text).empty()) {
                    getSettings().online.server.setValue(net::server_url(text));
                    config::Save();
                    net::disconnect_lobby();
                    net::clear_lobby_error();
                }
                SDL_free(text);
            }
        });
        pane.add_rml("<br/>The address of the server that keeps the list of rooms. Everyone who wants to play together enters the same one."
                     "<br/><br/>You can have your own for free, MP4DX.md in the project on GitHub says how.");
    });
}

void Multiplayer::show_create(Pane &pane)
{
    mSide = Side::Create;
    pane.clear();
    pane.add_section("Create Room");
    pane.add_child<StringButton>(StringButton::Props {
        .key = "Room Name",
        .getValue = [] { return room_name(); },
        .setValue = [](Rml::String value) { sRoomName = std::move(value); },
        .maxLength = 32,
    });
    pane.add_child<PasswordButton>("Password", sRoomPassword);
    pane.add_section("Players");
    for (int players = 2; players <= net::kMaxPlayers; ++players) {
        pane.add_button({
                            .text = fmt::format("Up to {}", players),
                            .isSelected = [players] { return sRoomPlayers == players; },
                        })
            .on_pressed([players] { sRoomPlayers = players; });
    }
    pane.add_rml("<br/>");
    pane.add_button("Open the Room").on_pressed([] { net::create_room(room_name(), sRoomPassword, sRoomPlayers); });
    pane.add_rml("<br/>Without a password everyone who uses this server can join.");
}

void Multiplayer::show_rooms(Pane &pane)
{
    mSide = Side::Search;
    pane.clear();
    pane.add_section("Rooms");
    if (!net::rooms_known()) {
        pane.add_text(net::lobby_error().empty() ? "Searching..." : net::lobby_error());
    }
    else if (net::rooms().empty()) {
        pane.add_text("There are no rooms right now. Create one!");
    }
    for (const auto &room : net::rooms()) {
        std::string state = fmt::format("{}/{}", room.players, room.max);
        if (room.playing) {
            state += ", playing";
        }
        else if (!room.same) {
            state += ", other version";
        }
        else if (room.players >= room.max) {
            state += ", full";
        }
        else if (room.locked) {
            state += ", password";
        }
        const bool open = !room.playing && room.same && room.players < room.max;
        auto &button = pane.add_select_button({
            .key = room.name,
            .getValue = [text = fmt::format("{}  ({})", room.host, state)] { return Rml::String(text); },
            .isDisabled = [open] { return !open; },
        });
        button.on_pressed([this, room] {
            if (room.locked) {
                mJoinId = room.id;
                mJoinName = room.name;
                sJoinPassword.clear();
                net::clear_lobby_error();
                mSide = Side::Password;
                mRevision = net::lobby_revision() - 1; // shown with the next update, this button is still in use
            }
            else {
                net::join_room(room.id, "");
            }
        });
    }
    pane.add_rml("<br/>");
    pane.add_button("Refresh").on_pressed([this] {
        mLastRefresh = std::chrono::steady_clock::now();
        net::refresh_rooms();
    });
}

void Multiplayer::show_password(Pane &pane)
{
    pane.clear();
    pane.add_section(mJoinName);
    pane.add_child<PasswordButton>("Password", sJoinPassword);
    pane.add_button("Join").on_pressed([this] { net::join_room(mJoinId, sJoinPassword); });
    pane.add_button("Back to the List").on_pressed([this] {
        mSide = Side::Search;
        mRevision = net::lobby_revision() - 1;
    });
}

void Multiplayer::build_room()
{
    const net::Room &room = *net::room();
    const bool host = room.you == 0;

    const auto showOptions = [this](Pane &pane) {
        mSide = Side::Other;
        const auto *room = net::room();
        if (room == nullptr) {
            return;
        }
        pane.add_rml("The game restarts for everyone when the host starts, so save first if you are in the middle of something.<br/>");
        pane.add_section("The Host's Mods");
        std::string mods;
        for (const auto &mod : room->mods) {
            mods += escape(mod) + "<br/>";
        }
        pane.add_rml(mods.empty() ? "None, this is Mario Party 4 DX as it was made.<br/>" : mods);
        pane.add_rml(std::string("<br/>") + kHowItWorks);
    };

    mLeft.add_section(room.name);
    for (int slot = 0; slot < static_cast<int>(room.members.size()); ++slot) {
        const std::string name = room.members[slot].name;
        const std::string role = slot == 0 && host ? "You, Host" : slot == 0 ? "Host" : slot == room.you ? "You" : "";
        mLeft.register_control(mLeft.add_select_button({
                                   .key = fmt::format("{}. {}", slot + 1, name),
                                   .getValue = [role] { return Rml::String(role); },
                               }),
            mRight, [this, slot, name, showOptions, canKick = host && slot != 0](Pane &pane) {
                mSide = Side::Other;
                pane.add_section(name);
                if (canKick) {
                    pane.add_button("Remove from the Room").on_pressed([slot] { net::kick_player(slot); });
                }
                pane.add_text(fmt::format("Plays as controller {}.", slot + 1));
                showOptions(pane);
            });
    }

    mLeft.add_section("Room");
    if (host) {
        mStart = &mLeft.add_button("Start the Game");
        mStart->on_pressed([] { net::start_room(); });
        mLeft.register_control(*mStart, mRight, showOptions);
    }
    mLeft.register_control(mLeft.add_select_button({
                               .key = "Players",
                               .getValue =
                                   [] {
                                       const auto *room = net::room();
                                       return room == nullptr ? Rml::String() : fmt::format("{} of {}", room->members.size(), room->max);
                                   },
                           }),
        mRight, showOptions);
    mLeft.register_control(
        mLeft.add_button(host ? "Close the Room" : "Leave the Room").on_pressed([] { net::leave_room(); }), mRight, showOptions);
    showOptions(mRight);
}

void Multiplayer::build_session()
{
    auto *session = net::session();
    mLeft.add_section("Players");
    for (int slot = 0; slot < session->count(); ++slot) {
        mLeft.add_select_button({
            .key = fmt::format("{}. {}", slot + 1, session->player(slot).name),
            .getValue =
                [slot] {
                    auto *session = net::session();
                    if (session == nullptr) {
                        return Rml::String();
                    }
                    const auto player = session->player(slot);
                    if (!player.here) {
                        return Rml::String("Left");
                    }
                    if (slot == session->slot()) {
                        return Rml::String("You");
                    }
                    return player.ping < 0 ? Rml::String() : fmt::format("{} ms{}", player.ping, player.direct ? "" : ", through the server");
                },
        });
    }
    mLeft.add_select_button({
        .key = "Input Delay",
        .getValue =
            [] {
                auto *session = net::session();
                return session == nullptr ? Rml::String() : fmt::format("{} frames", session->delay());
            },
    });
    mLeft.add_section("Game");
    mLeft.add_button("Leave the Game").on_pressed([] { net::leave_session(); });
    mRight.add_rml("When you leave, the computer takes over for you. When the host leaves, the game ends for everyone."
                   "<br/><br/>The input delay follows the connection. The better it is, the shorter the delay."
                   "<br/><br/>Mods and cheats are the host's and cannot be changed during the game.");
}

void Multiplayer::update()
{
    if (left_key() != mLeftKey) {
        const auto *focused = mLeft.root()->GetOwnerDocument()->GetContext()->GetFocusElement();
        const bool hadFocus = mLeft.contains(const_cast<Rml::Element *>(focused)) || mRight.contains(const_cast<Rml::Element *>(focused));
        build_left();
        if (hadFocus) {
            mLeft.focus();
        }
        mRevision = net::lobby_revision();
    }
    if (mRevision != net::lobby_revision()) {
        mRevision = net::lobby_revision();
        const bool hadFocus = mRight.contains(mRight.root()->GetOwnerDocument()->GetContext()->GetFocusElement());
        if (mSide == Side::Search) {
            show_rooms(mRight);
        }
        else if (mSide == Side::Password && net::lobby_error().empty()) {
            show_password(mRight);
        }
        if (hadFocus) {
            mRight.focus();
        }
    }
    const auto now = std::chrono::steady_clock::now();
    if (mSide == Side::Search && net::lobby_state() == net::LobbyState::Connected && now - mLastRefresh > 4s) {
        mLastRefresh = now;
        net::refresh_rooms();
    }
    if (mStart != nullptr) {
        mStart->set_disabled(net::room() == nullptr || net::room()->members.size() < 2);
    }
    if (const std::string status = status_text(); status != mStatusShown && mStatus != nullptr) {
        mStatus->SetInnerRML(escape(status));
        mStatusShown = status;
    }
}

OnlineStatus::OnlineStatus()
    : WindowSmall("modal", "modal-dialog")
{
    ++sStatusCount;
    auto *header = append(mDialog, "div");
    header->SetClass("modal-header", true);
    auto *title = append(header, "div");
    title->SetClass("modal-title", true);
    title->SetInnerRML("Online Game");
    mBody = append(mDialog, "div");
    mBody->SetClass("modal-body", true);
    auto *actions = append(mDialog, "div");
    actions->SetClass("modal-actions", true);
    mContinue = std::make_unique<Button>(actions, "Go On Without Them");
    mContinue->root()->SetClass("modal-btn", true);
    mContinue->on_pressed([] {
        if (auto *session = net::session()) {
            session->drop(session->waiting_slot());
        }
    });
    mLeave = std::make_unique<Button>(actions, "Leave");
    mLeave->root()->SetClass("modal-btn", true);
    mLeave->on_pressed([] { net::leave_session(); });
    mContinue->root()->SetProperty("display", "none");
}

OnlineStatus::~OnlineStatus()
{
    --sStatusCount;
}

bool OnlineStatus::is_open()
{
    return sStatusCount > 0;
}

bool OnlineStatus::focus()
{
    return mLeave->focus();
}

bool OnlineStatus::handle_nav_command(Rml::Event &event, NavCommand cmd)
{
    auto *target = event.GetTargetElement();
    if (cmd == NavCommand::Left && mLeave->contains(target)) {
        return mContinue->focus();
    }
    if (cmd == NavCommand::Right && mContinue->contains(target)) {
        return mLeave->focus();
    }
    return true;
}

void OnlineStatus::update()
{
    auto *session = net::session();
    const bool waiting = partyboard_net_waiting();
    if (session == nullptr || session->phase() == net::Session::Phase::Ended || (session->phase() == net::Session::Phase::Running && !waiting)) {
        if (!pending_close()) {
            hide(true);
        }
        WindowSmall::update();
        return;
    }
    const std::string text = waiting ? fmt::format("Waiting for {}...", session->waiting_for()) : session->status();
    if (text != mText) {
        mText = text;
        mBody->SetInnerRML(escape(text));
    }
    mContinue->root()->SetProperty("display", waiting && session->is_host() ? "block" : "none");
    WindowSmall::update();
}

} // namespace partyboard::ui
