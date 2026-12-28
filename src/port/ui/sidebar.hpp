#pragma once

#include "../music/music.hpp"
#include "event.hpp"

#include <RmlUi/Core.h>

#include <memory>
#include <string>
#include <vector>

namespace partyboard::ui {

// The queue of songs at the right edge of the window. The picture of the game gets the rest, in its own shape.
class Sidebar {
public:
    static void set_open(bool open); // also saves the setting
    static bool open();
    static void window_restored(); // to its usual size
    static void update(); // for the main thread, with every picture
    static void shutdown();
    ~Sidebar();

private:
    Sidebar();
    void refresh();

    Rml::ElementDocument *mDocument = nullptr;
    std::vector<std::unique_ptr<ScopedEventListener>> mListeners;
    std::vector<std::unique_ptr<ScopedEventListener>> mEntryListeners;
    music::View mView;
    std::string mStatus;
    int mSecond = -1;
    bool mShown = false;
    bool mShared = false;
};

} // namespace partyboard::ui
