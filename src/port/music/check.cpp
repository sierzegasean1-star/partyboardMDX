// Tests the parts that need Windows or the internet, without Spotify and without the game. Used by the Windows build.
// PARTYBOARD_SPOTIFY_CHECK=page:<id> looks up a song, media shows a song in the media controls of Windows and reads it back
#include "player.hpp"
#include "queue.hpp"

#include <cstdio>
#include <thread>

#ifdef _WIN32
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Playback.h>
#undef min
#undef max
#endif

namespace partyboard::music {

static int fail(const char *what) {
    std::printf("CHECK FAILED: %s\n", what);
    return 1;
}

#ifdef _WIN32
static int check_media() {
    using namespace std::chrono_literals;
    using namespace winrt::Windows::Media;
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    try {
        Playback::MediaPlayer player;
        player.CommandManager().IsEnabled(false);
        const auto controls = player.SystemMediaTransportControls();
        controls.IsEnabled(true);
        controls.IsPlayEnabled(true);
        controls.IsPauseEnabled(true);
        controls.ButtonPressed([&](const auto &sender, const auto &event) {
            const bool play = event.Button() == SystemMediaTransportControlsButton::Play;
            std::printf("button: %s\n", play ? "play" : event.Button() == SystemMediaTransportControlsButton::Pause ? "pause" : "another one");
            sender.PlaybackStatus(play ? MediaPlaybackStatus::Playing : MediaPlaybackStatus::Paused);
        });
        const auto display = controls.DisplayUpdater();
        display.Type(MediaPlaybackType::Music);
        display.MusicProperties().Title(L"T\u00EFtle");
        display.MusicProperties().Artist(L"Artist");
        display.Update();
        controls.PlaybackStatus(MediaPlaybackStatus::Playing);
        SystemMediaTransportControlsTimelineProperties time;
        time.StartTime(0s);
        time.EndTime(180s);
        time.Position(60s);
        controls.UpdateTimelineProperties(time);
        const auto reader = create_system_player("");
        const auto show = [&](const char *when) {
            const Playing playing = reader->poll();
            std::printf("%s: known %d app %d playing %d title \"%s\" artist \"%s\" %d of %d ms\n", when, playing.known, playing.app, playing.playing,
                playing.title.c_str(), playing.artist.c_str(), playing.position, playing.duration);
            return playing;
        };
        Playing playing;
        for (int i = 0; i < 20 && playing.title.empty(); ++i) {
            std::this_thread::sleep_for(500ms);
            playing = show("playing");
        }
        if (!playing.app || !playing.playing || playing.title != "T\xC3\xAFtle" || playing.artist != "Artist") {
            return fail("the song is not there");
        }
        if (playing.duration != 180000 || playing.position < 60000 || playing.position > 75000) {
            return fail("wrong time");
        }
        reader->pause();
        std::this_thread::sleep_for(1500ms);
        if (show("paused").playing) {
            return fail("pause does nothing");
        }
        reader->play();
        std::this_thread::sleep_for(1500ms);
        if (!show("goes on").playing) {
            return fail("play does nothing");
        }
    } catch (const winrt::hresult_error &error) {
        std::printf("%s\n", winrt::to_string(error.message()).c_str());
        return fail("Windows has no media controls here");
    }
    std::printf("The media controls work.\n");
    return 0;
}
#endif

int run_check(const char *what, const std::string &certificates) {
    const std::string text = what;
    if (text.starts_with("page:")) {
        SongInfo info;
        if (!valid_id(text.substr(5)) || !look_up(text.substr(5), certificates, info)) {
            std::printf("%s\n", info.problem.c_str());
            return fail("no page");
        }
        if (!info.problem.empty()) {
            std::printf("only the title: %s\n", info.problem.c_str());
        }
        std::printf("title \"%s\" artist \"%s\" %d ms\n", info.title.c_str(), info.artist.c_str(), info.duration);
        return info.artist.empty() ? fail("no artist") : 0;
    }
#ifdef _WIN32
    if (text == "media") {
        return check_media();
    }
#endif
    return fail("unknown check");
}

}
