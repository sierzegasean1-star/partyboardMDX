#include "sidebar.hpp"

#include "port/config.hpp"
#include "port/settings.h"
#include "port/widescreen.h"
#include "ui.hpp"

#include <SDL3/SDL_video.h>
#include <aurora/lib/window.hpp>
#include <aurora/rmlui.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <cmath>

#undef min
#undef max

namespace partyboard::ui {
namespace {

    constexpr float kLogicalWidth = 300.0f;

    std::unique_ptr<Sidebar> sSidebar;
    bool sApplied = false; // the window has its part at the edge
    int sGrown = 0;        // so much wider the window has become for it

    const Rml::String kDocumentSource = R"RML(
<rml>
<head>
    <link type="text/rcss" href="res/rml/sidebar.rcss" />
</head>
<body>
    <top>
        <icon class="note" />
        <title>Spotify Queue</title>
        <button id="close"><icon class="close" /></button>
    </top>
    <now id="now" />
    <heading id="next-heading">Up Next</heading>
    <list id="list" />
    <bottom>
        <button id="add">Add Copied Song  (F2)</button>
        <button id="skip">Skip</button>
        <hint>F3 hides this.</hint>
    </bottom>
</body>
</rml>
)RML";

    bool is_window_free(SDL_Window *window)
    {
        return (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) == 0;
    }

    // As wide as a third of the height, which is what a 16:9 screen has too much for a 4:3 picture
    int wanted_width(int height, int width)
    {
        const int side = static_cast<int>(std::lround(static_cast<float>(height) * 0.36f));
        return std::clamp(side, std::min(220, width / 3), std::max(1, width * 2 / 5));
    }

    float pixels(const AuroraWindowSize &size)
    {
        return size.width > 0 ? static_cast<float>(size.native_fb_width) / static_cast<float>(size.width) : 1.0f;
    }

    // A window grows for it, so that the picture stays as large as it was, if there is room on the screen
    void grow_window(bool open)
    {
        SDL_Window *window = aurora::window::get_sdl_window();
        if (window == nullptr || !is_window_free(window)) {
            sGrown = 0;
            return;
        }
        int width = 0, height = 0, x = 0, y = 0;
        SDL_GetWindowSize(window, &width, &height);
        SDL_GetWindowPosition(window, &x, &y);
        if (!open) {
            if (sGrown > 0 && width - sGrown >= 640) {
                SDL_SetWindowSize(window, width - sGrown, height);
            }
            sGrown = 0;
            return;
        }
        SDL_Rect usable {};
        if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &usable)) {
            return;
        }
        const int more = std::min(static_cast<int>(std::lround(static_cast<float>(height) * 0.36f)), usable.w - width);
        if (more <= 0) {
            return;
        }
        if (x + width + more > usable.x + usable.w) {
            SDL_SetWindowPosition(window, std::max(usable.x, usable.x + usable.w - width - more), y);
        }
        SDL_SetWindowSize(window, width + more, height);
        sGrown = more;
    }

    Rml::String time_text(int milliseconds)
    {
        const int seconds = milliseconds / 1000;
        return fmt::format("{}:{:02}", seconds / 60, seconds % 60);
    }

    Rml::String title_of(const music::Song &song)
    {
        return song.title.empty() ? "A song" : escape(song.title);
    }

    Rml::String added_by(const music::Song &song, bool shared)
    {
        return "Added by " + (shared || !song.mine ? escape(song.by) : Rml::String("you"));
    }

} // namespace

Sidebar::Sidebar()
{
    auto *context = aurora::rmlui::get_side_context();
    if (context == nullptr) {
        return;
    }
    mDocument = context->LoadDocumentFromMemory(kDocumentSource);
    if (mDocument == nullptr) {
        return;
    }
    mDocument->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    const auto press = [this](const char *id, void (*action)()) {
        mListeners.push_back(std::make_unique<ScopedEventListener>(
            mDocument->GetElementById(id), Rml::EventId::Click, [action](Rml::Event &) { action(); }, false));
    };
    press("close", [] { set_open(false); });
    press("add", [] { music::add_copied(); });
    press("skip", [] { music::skip(); });
}

Sidebar::~Sidebar()
{
    mEntryListeners.clear();
    mListeners.clear();
    if (mDocument != nullptr) {
        mDocument->Close();
    }
}

void Sidebar::refresh()
{
    if (mDocument == nullptr) {
        return;
    }
    auto view = music::view();
    auto status = music::status();
    const bool shared = music::shared();
    const int second = view.elapsed / 1000;
    const int elapsed = view.elapsed;
    view.elapsed = 0;
    if (mShown && view == mView && status == mStatus && shared == mShared && second == mSecond) {
        return;
    }
    const bool list = !mShown || view.next != mView.next || shared != mShared;
    mShown = true;
    mView = view;
    mStatus = status;
    mShared = shared;
    mSecond = second;

    const auto prepare = [](const music::Song &song) { prepare_text(song.title + song.artist + song.by); };
    prepare_text(view.otherTitle + view.otherArtist);
    std::ranges::for_each(view.next, prepare);
    if (view.current) {
        prepare(*view.current);
    }

    Rml::String now;
    if (view.current) {
        const auto &song = *view.current;
        now = "<label>Now Playing</label><song>" + title_of(song) + "</song><artist>" + escape(song.artist) + "</artist><by>" + added_by(song, shared)
            + "</by>";
        if (song.duration > 0) {
            now += fmt::format("<line><done style=\"width: {:.1f}%;\"/></line><times><span>{}</span><span>{}</span></times>",
                100.0f * static_cast<float>(elapsed) / static_cast<float>(song.duration), time_text(elapsed), time_text(song.duration));
        }
        if (status != "Playing from the queue.") {
            now += "<state>" + escape(status) + "</state>";
        }
    }
    else if (!view.otherTitle.empty()) {
        now = "<label>Now Playing</label><song>" + escape(view.otherTitle) + "</song><artist>" + escape(view.otherArtist)
            + "</artist><by>From your own Spotify</by>";
    }
    else {
        now = "<label>Now Playing</label><empty>Nothing yet.</empty><state>" + escape(status) + "</state>";
    }
    mDocument->GetElementById("now")->SetInnerRML(now);
    mDocument->GetElementById("skip")->SetProperty("display", view.current ? "block" : "none");

    if (list) {
        mEntryListeners.clear();
        auto *element = mDocument->GetElementById("list");
        if (view.next.empty()) {
            element->SetInnerRML("<empty>No more songs.<br/><br/>In Spotify, right-click a song and choose Share, then Copy Song Link. "
                                 "Press F2 here to add it, or drag the song into this window.</empty>");
        }
        else {
            Rml::String text;
            int number = 0;
            for (const auto &song : view.next) {
                text += fmt::format("<entry><number>{}</number><words><song>{}</song><artist>{}</artist><by>{}</by></words>{}</entry>", ++number,
                    title_of(song), escape(song.artist), added_by(song, shared),
                    song.removable ? fmt::format("<button id=\"song{}\"><icon class=\"close\" /></button>", song.key) : "");
            }
            element->SetInnerRML(text);
            for (const auto &song : view.next) {
                if (auto *button = mDocument->GetElementById(fmt::format("song{}", song.key))) {
                    mEntryListeners.push_back(std::make_unique<ScopedEventListener>(
                        button, Rml::EventId::Click, [key = song.key](Rml::Event &) { music::remove(key); }, false));
                }
            }
        }
        mDocument->GetElementById("next-heading")->SetInnerRML(view.next.empty() ? Rml::String("Up Next") : fmt::format("Up Next ({})", view.next.size()));
    }
    aurora::rmlui::redraw_side();
}

bool Sidebar::open()
{
    return getSettings().audio.queueSidebar.getValue();
}

void Sidebar::set_open(bool open)
{
    if (getSettings().audio.queueSidebar.getValue() != open) {
        getSettings().audio.queueSidebar.setValue(open);
        config::Save();
    }
}

void Sidebar::window_restored()
{
    sGrown = 0;
    if (sApplied) {
        grow_window(true);
    }
}

void Sidebar::update()
{
    if (open() != sApplied) {
        sApplied = open();
        grow_window(sApplied);
        widescreen::apply();
        if (!sApplied) {
            aurora::rmlui::set_side(0, kLogicalWidth);
            sSidebar.reset();
        }
    }
    if (!sApplied) {
        return;
    }
    const auto size = aurora::window::get_window_size();
    const int width = wanted_width(static_cast<int>(size.native_fb_height), static_cast<int>(size.native_fb_width));
    aurora::rmlui::set_side(static_cast<uint32_t>(width), std::max(kLogicalWidth, static_cast<float>(width) / (1.6f * std::max(1.0f, pixels(size)))));
    if (sSidebar == nullptr) {
        sSidebar = std::unique_ptr<Sidebar>(new Sidebar);
    }
    sSidebar->refresh();
}

void Sidebar::shutdown()
{
    sSidebar.reset();
}

} // namespace partyboard::ui
