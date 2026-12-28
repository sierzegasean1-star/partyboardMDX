#include "spotify.hpp"

#include "bool_button.hpp"
#include "port/config.hpp"
#include "port/settings.h"
#include "sidebar.hpp"
#include "ui.hpp"

#include <fmt/format.h>

namespace partyboard::ui {
namespace {

    constexpr const char *kHowToAdd = "In Spotify, right-click a song and choose <b>Share</b> and <b>Copy Song Link</b> there. Then press this button, or "
                                      "<b>F2</b> at any time during the game.";

    Rml::String line_of(const music::Song &song)
    {
        prepare_text(song.title + song.artist + song.by);
        const Rml::String title = song.title.empty() ? "A song" : song.title;
        return song.artist.empty() ? title : title + " - " + song.artist;
    }

} // namespace

SpotifySettings::SpotifySettings(Pane &left, Pane &right)
    : mLeft(left)
    , mRight(right)
{
    const auto other = [this](Rml::String text) {
        return [this, text = std::move(text)](Pane &pane) {
            mSide = Side::Other;
            pane.clear();
            pane.add_rml(text);
        };
    };

    mLeft.add_section("Spotify");
    auto &enabled = mLeft.add_child<BoolButton>(BoolButton::Props {
        .key = "Use Spotify as Game Music",
        .getValue = [] { return music::enabled(); },
        .setValue = [](bool value) { music::set_enabled(value); },
        .isDisabled = [] { return !music::possible() && !music::enabled(); },
        .isModified = [] { return music::enabled(); },
    });
    mLeft.register_control(enabled, mRight,
        other("While Spotify plays, the game's own music is silent. Sound effects and voices stay."
              "<br/><br/>The songs come from the <b>Spotify app on your PC</b> and your own account. Install it and sign in first."
              "<br/><br/>In a room, everybody shares one queue: every song starts for everyone at the same time, in everyone's own Spotify. Players "
              "without Spotify can still add songs, and hear the game's music."
              "<br/><br/>How loud Spotify is, you set in Spotify."));

    auto &queue = mLeft.add_select_button({
        .key = "Song Queue",
        .getValue =
            [] {
                const auto view = music::view();
                const size_t count = view.next.size() + (view.current ? 1 : 0);
                return count == 0 ? Rml::String("Empty") : fmt::format("{} {}", count, count == 1 ? "song" : "songs");
            },
    });
    mLeft.register_control(queue, mRight, [this](Pane &pane) { show_queue(pane); });

    mLeft.register_control(mLeft.add_button("Add Copied Song").on_pressed([] { music::add_copied(); }), mRight, other(kHowToAdd));

    auto &sidebar = mLeft.add_child<BoolButton>(BoolButton::Props {
        .key = "Spotify Queue Sidebar",
        .getValue = [] { return Sidebar::open(); },
        .setValue = [](bool value) { Sidebar::set_open(value); },
        .isModified = [] { return Sidebar::open(); },
    });
    mLeft.register_control(sidebar, mRight,
        other("Shows the queue next to the game: the title of every song, who made it, and who added it."
              "<br/><br/>The picture of the game makes room for it and keeps its shape, 16:9 or 4:3. A window gets wider instead if there is room on the "
              "screen."
              "<br/><br/><b>F3</b> shows and hides it at any time."));

    mLeft.register_control(mLeft.add_button("Open Spotify").on_pressed([] { music::open_app(); }), mRight, other("Opens the Spotify app on this PC."));
    mStatusShown = music::status();
    mStatus = mLeft.add_rml(escape(mStatusShown));
}

std::string SpotifySettings::queue_key() const
{
    const auto view = music::view();
    std::string key = music::shared() ? "s" : "";
    const auto add = [&key](const music::Song &song) { key += fmt::format("|{} {} {}", song.key, song.title, song.by); };
    if (view.current) {
        add(*view.current);
    }
    key += "/";
    for (const auto &song : view.next) {
        add(song);
    }
    return key + "/" + view.otherTitle + (music::away() ? "a" : "");
}

void SpotifySettings::show_queue(Pane &pane)
{
    mSide = Side::Queue;
    mShown = queue_key();
    pane.clear();
    const auto view = music::view();
    pane.add_section("Now Playing");
    if (view.current) {
        pane.add_rml(escape(line_of(*view.current)) + "<br/>Added by " + escape(view.current->by) + "<br/><br/>");
        pane.add_button("Skip This Song").on_pressed([] { music::skip(); });
        if (music::away()) {
            pane.add_button("Go On with the Queue").on_pressed([] { music::rejoin(); });
        }
    }
    else if (!view.otherTitle.empty()) {
        pane.add_rml(escape(view.otherTitle + (view.otherArtist.empty() ? "" : " - " + view.otherArtist)) + "<br/>From your own Spotify");
    }
    else {
        pane.add_text("Nothing yet.");
    }
    pane.add_section("Up Next");
    if (view.next.empty()) {
        pane.add_text("There are no more songs in the queue.");
    }
    for (const auto &song : view.next) {
        auto &button = pane.add_select_button({
            .key = line_of(song),
            .getValue = [by = song.by] { return Rml::String(by); },
        });
        button.on_pressed([key = song.key] { music::remove(key); });
        for (int i = 0; i < button.root()->GetNumChildren(); ++i) { // the title as it is written
            button.root()->GetChild(i)->SetProperty(Rml::PropertyId::TextTransform, Rml::Property(Rml::Style::TextTransform::None));
        }
    }
    if (!view.next.empty()) {
        pane.add_rml(music::shared() ? "<br/>Select one of your songs to take it out again. The host can take out every song."
                                     : "<br/>Select a song to take it out again.");
    }
    pane.add_rml("<br/>");
    pane.add_button("Add Copied Song").on_pressed([] { music::add_copied(); });
}

void SpotifySettings::update()
{
    if (mSide == Side::Queue && queue_key() != mShown) {
        const bool hadFocus = mRight.contains(mRight.root()->GetOwnerDocument()->GetContext()->GetFocusElement());
        show_queue(mRight);
        if (hadFocus) {
            mRight.focus();
        }
    }
    if (const std::string status = music::status(); status != mStatusShown && mStatus != nullptr) {
        mStatusShown = status;
        mStatus->SetInnerRML(escape(status));
    }
}

} // namespace partyboard::ui
