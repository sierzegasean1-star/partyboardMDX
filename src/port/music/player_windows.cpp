#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "player.hpp"

#include <aurora/lib/logging.hpp>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>

#undef min
#undef max

#pragma comment(lib, "windowsapp")
#pragma comment(lib, "shell32")
#pragma comment(lib, "user32")

namespace partyboard::music {
namespace {

using namespace std::chrono_literals;
using namespace winrt::Windows::Media::Control;
using clock = std::chrono::steady_clock;

aurora::Module Log("partyboard::music");

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Waits for an answer, but not forever
template <typename T> bool finish(const T &operation) {
    return operation.wait_for(3s) == winrt::Windows::Foundation::AsyncStatus::Completed;
}

bool is_spotify(DWORD process) {
    bool result = false;
    if (HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process)) {
        wchar_t path[MAX_PATH * 2];
        DWORD size = MAX_PATH * 2;
        if (QueryFullProcessImageNameW(handle, 0, path, &size)) {
            const std::wstring name(path, size);
            const size_t slash = name.find_last_of(L'\\');
            result = lower(winrt::to_string(name.substr(slash == std::wstring::npos ? 0 : slash + 1))) == "spotify.exe";
        }
        CloseHandle(handle);
    }
    return result;
}

// Spotify's main window
HWND find_window() {
    HWND found = nullptr;
    EnumWindows(
        [](HWND window, LPARAM result) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (GetWindow(window, GW_OWNER) == nullptr && IsWindowVisible(window) && GetWindowTextLengthW(window) > 0 && is_spotify(process)) {
                *reinterpret_cast<HWND *>(result) = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}

class WindowsPlayer : public Player {
public:
    explicit WindowsPlayer(std::string app) : mApp(lower(std::move(app))) {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (const winrt::hresult_error &) {
            // it has been started already
        }
    }

    Playing poll() override {
        keep_focus();
        Playing result;
        try {
            if (mManager == nullptr) {
                const auto request = GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
                if (!finish(request)) {
                    return result;
                }
                mManager = request.GetResults();
            }
            result.known = mManager != nullptr;
            mSession = nullptr;
            for (const auto &session : mManager.GetSessions()) {
                if (lower(winrt::to_string(session.SourceAppUserModelId())).find(mApp) != std::string::npos) {
                    mSession = session;
                    break;
                }
            }
            if (mSession == nullptr) {
                return result;
            }
            result.app = true;
            if (const auto info = mSession.GetPlaybackInfo()) {
                result.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            }
            const auto request = mSession.TryGetMediaPropertiesAsync();
            if (finish(request)) {
                if (const auto media = request.GetResults()) {
                    result.title = winrt::to_string(media.Title());
                    result.artist = winrt::to_string(media.Artist());
                }
            }
            if (const auto time = mSession.GetTimelineProperties()) {
                using std::chrono::duration_cast;
                using std::chrono::milliseconds;
                const auto length = duration_cast<milliseconds>(time.EndTime() - time.StartTime()).count();
                const auto age = duration_cast<milliseconds>(winrt::clock::now() - time.LastUpdatedTime()).count();
                if (length > 0 && age < 6 * 3600 * 1000) { // otherwise it has never been written down
                    auto position = duration_cast<milliseconds>(time.Position() - time.StartTime()).count();
                    if (result.playing) { // it is only written down now and then
                        position += std::max<long long>(0, age);
                    }
                    result.duration = static_cast<int>(length);
                    result.position = static_cast<int>(std::clamp<long long>(position, 0, length));
                }
            }
        } catch (const winrt::hresult_error &error) {
            if (!mTold) {
                mTold = true;
                Log.warn("The media controls of Windows don't answer: {}", winrt::to_string(error.message()));
            }
            mManager = nullptr;
            mSession = nullptr;
        }
        return result;
    }

    bool open(const std::string &id, int form) override {
        const std::string uri = song_uri(id, form);
        Log.info("Spotify: {}", uri);
        // The game stays in front
        const HWND front = GetForegroundWindow();
        DWORD process = 0;
        GetWindowThreadProcessId(front, &process);
        mFront = process == GetCurrentProcessId() ? front : nullptr;
        const HWND window = find_window();
        mMinimized = window != nullptr && IsIconic(window) ? window : nullptr;
        mGuardUntil = clock::now() + 5s;
        if (mFront != nullptr && !mLocked) {
            mLocked = LockSetForegroundWindow(LSFW_LOCK) != FALSE;
        }
        return start(winrt::to_hstring(uri).c_str());
    }

    void open_app() override { start(L"spotify:"); }

    void play() override { control([](const auto &session) { return session.TryPlayAsync(); }); }
    void pause() override { control([](const auto &session) { return session.TryPauseAsync(); }); }
    void seek(int position) override {
        control([position](const auto &session) { return session.TryChangePlaybackPositionAsync(static_cast<int64_t>(position) * 10000); });
    }

private:
    static bool start(const wchar_t *uri) {
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"open";
        info.lpFile = uri;
        info.nShow = SW_SHOWMINNOACTIVE;
        return ShellExecuteExW(&info) != FALSE;
    }

    template <typename F> void control(F request) {
        if (mSession == nullptr) {
            return;
        }
        try {
            finish(request(mSession));
        } catch (const winrt::hresult_error &) {
            // the app is gone
        }
    }

    // A song that starts can bring Spotify's window to the front. Then it goes back to where it was.
    void keep_focus() {
        if (mGuardUntil == clock::time_point{}) {
            return;
        }
        const HWND front = GetForegroundWindow();
        DWORD process = 0;
        GetWindowThreadProcessId(front, &process);
        if (mFront != nullptr && front != mFront && is_spotify(process)) {
            if (front == mMinimized) {
                ShowWindowAsync(front, SW_SHOWMINNOACTIVE);
            }
            const DWORD thread = GetWindowThreadProcessId(front, nullptr);
            const DWORD own = GetCurrentThreadId();
            const bool attached = AttachThreadInput(own, thread, TRUE) != FALSE;
            SetForegroundWindow(mFront);
            if (attached) {
                AttachThreadInput(own, thread, FALSE);
            }
        } else if (mMinimized != nullptr && front != mMinimized && !IsIconic(mMinimized)) {
            ShowWindowAsync(mMinimized, SW_SHOWMINNOACTIVE);
        }
        if (clock::now() > mGuardUntil) {
            mGuardUntil = {};
            mMinimized = nullptr;
            if (mLocked) {
                LockSetForegroundWindow(LSFW_UNLOCK);
                mLocked = false;
            }
        }
    }

    std::string mApp;
    GlobalSystemMediaTransportControlsSessionManager mManager{nullptr};
    GlobalSystemMediaTransportControlsSession mSession{nullptr};
    bool mTold = false;
    HWND mFront = nullptr, mMinimized = nullptr;
    bool mLocked = false;
    clock::time_point mGuardUntil{};
};

}

std::unique_ptr<Player> create_system_player(const std::string &app) { return std::make_unique<WindowsPlayer>(app); }

}

#endif
