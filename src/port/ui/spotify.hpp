#pragma once

#include "../music/music.hpp"
#include "pane.hpp"

#include <string>

namespace partyboard::ui {

// The Spotify part of the Audio tab. Keeps the queue up to date while it is on the screen.
class SpotifySettings : public Component {
public:
    SpotifySettings(Pane &left, Pane &right);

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
    enum class Side { Other, Queue };

    void show_queue(Pane &pane);
    std::string queue_key() const;

    Pane &mLeft;
    Pane &mRight;
    Side mSide = Side::Other;
    std::string mShown;
    Rml::Element *mStatus = nullptr;
    std::string mStatusShown;
};

} // namespace partyboard::ui
