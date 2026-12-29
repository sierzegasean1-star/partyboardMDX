#pragma once

#include "pane.hpp"
#include "window.hpp"

#include <chrono>
#include <functional>
#include <string>

namespace partyboard::ui {

// The content of the Multiplayer tab. Keeps both panes up to date with the lobby or the running game.
class Multiplayer : public Component {
public:
    Multiplayer(Pane &left, Pane &right);
    ~Multiplayer() override;

    void update() override;
    bool focus() override
    {
        return false;
    }
    bool disabled() const override
    {
        return true;
    }

private:
    enum class Side { Nothing, Create, Search, Password, Help, Other };

    // For what needs the text fields: one that is still being typed in hands over its text a moment after the click on something else.
    void soon(std::function<void()> action);

    void build_left();
    void build_lobby();
    void build_room();
    void build_session();
    void show_create(Pane &pane);
    void show_help(Pane &pane);
    void show_rooms(Pane &pane);
    void show_password(Pane &pane);
    std::string left_key() const;
    std::string status_text() const;

    Pane &mLeft;
    Pane &mRight;
    Side mSide = Side::Nothing;
    std::string mLeftKey;
    std::string mStatusShown;
    Rml::Element *mStatus = nullptr;
    Button *mStart = nullptr;
    unsigned mRevision = 0;
    std::chrono::steady_clock::time_point mLastRefresh {};
    std::function<void()> mSoon;
    int mSoonIn = 0;
    std::string mJoinId, mJoinName; // the room whose password is being asked for
};

// Shown while the game cannot go on: before an online game starts, and when another player is not there in time.
class OnlineStatus : public WindowSmall {
public:
    OnlineStatus();
    ~OnlineStatus() override;

    void update() override;
    bool focus() override;
    static bool is_open();

protected:
    bool handle_nav_command(Rml::Event &event, NavCommand cmd) override;

private:
    Rml::Element *mBody = nullptr;
    std::string mText;
    std::unique_ptr<Button> mLeave;
    std::unique_ptr<Button> mContinue;
};

} // namespace partyboard::ui
