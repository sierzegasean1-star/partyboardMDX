#include "port/audio.h"
#include "port/netplay.h"
#include "music/music.hpp"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>
#include <aurora/lib/logging.hpp>
#include <dolphin/ai.h>
#include <musyx/musyx.h>
#include <musyx/pc.h>
#include <port/settings.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace {

aurora::Module Log("partyboard::audio");

std::recursive_mutex sAudioMutex;

AIDCallback sDmaCallback = nullptr;
std::atomic<s32> sMasterVolume{100};

bool sDeviceOpened = false;
bool sDeviceStarted = false;

std::thread sSilentThread;
std::atomic<bool> sSilentRunning{false};

struct StreamRead {
    DVDFileInfo *fileInfo;
    void *addr;
    s32 length;
    s32 offset;
    DVDCallback callback;
};

std::mutex sReadMutex;
std::condition_variable sReadCond;
std::deque<StreamRead> sReadQueue;
std::thread sReadThread;
bool sReadStop = false;

// Netplay: the main loop renders, always in the same format, and SDL converts it for the device.
constexpr u32 kNetRate = 48000;
constexpr u32 kNetFrameSamples = kNetRate / 60;
SDL_AudioStream *sNetStream = nullptr;

void output_callback(s16 *output, size_t frames, u32 rate, u32 channels) {
    (void)rate;

    // 5 ms MusyX cycle
    if (sDmaCallback != nullptr) {
        sDmaCallback();
    }

    const s32 volume = sMasterVolume.load(std::memory_order_relaxed);
    if (volume < 100) {
        const s32 gain = volume * 32768 / 100;
        for (size_t i = 0; i < frames * channels; ++i) {
            output[i] = static_cast<s16>((output[i] * gain) >> 15);
        }
    }
}

void silent_render_loop() {
    using namespace std::chrono;

    const SND_PC_RENDER_INFO info = sndPCGetRenderInfo();
    const u64 cycleFrames = (info.mixRate + 199) / 200;
    std::vector<s16> buffer(cycleFrames * info.channels);
    const auto start = steady_clock::now();
    u64 rendered = 0;

    while (sSilentRunning.load(std::memory_order_relaxed)) {
        const u64 elapsedUs = duration_cast<microseconds>(steady_clock::now() - start).count();
        const u64 due = elapsedUs * info.mixRate / 1000000;
        // don't try to catch up on more than a second
        if (due > rendered + info.mixRate) {
            rendered = due - info.mixRate;
        }
        while (rendered < due) {
            const u64 frames = std::min(cycleFrames, due - rendered);
            sndPCRender(buffer.data(), frames);
            rendered += frames;
        }
        std::this_thread::sleep_for(milliseconds(5));
    }
}

void stream_read_loop() {
    std::unique_lock lock(sReadMutex);
    while (true) {
        sReadCond.wait(lock, [] { return sReadStop || !sReadQueue.empty(); });
        if (sReadStop) {
            break;
        }
        const StreamRead request = sReadQueue.front();
        sReadQueue.pop_front();
        lock.unlock();

        const s32 result = DVDReadPrio(request.fileInfo, request.addr, request.length, request.offset, 2);
        {
            std::lock_guard audioLock(sAudioMutex);
            if (request.callback != nullptr) {
                request.callback(result, request.fileInfo);
            }
        }

        lock.lock();
    }
}

}

extern "C" {

void partyboard_audio_lock(void) { sAudioMutex.lock(); }

void partyboard_audio_unlock(void) { sAudioMutex.unlock(); }

// Applies the volume settings, also while the game is running.
void partyboard_audio_volume_update(void) {
    const auto &audio = partyboard::getSettings().audio;
    sMasterVolume = std::clamp(audio.masterVolume.getValue(), 0, 100);
    const int music = std::clamp(audio.mainMusicVolume.getValue(), 0, 100);
    // Spotify plays instead of it
    partyboard_msm_volume_set(static_cast<int>(static_cast<float>(music) * partyboard::music::game_music()), std::clamp(audio.soundEffectsVolume.getValue(), 0, 100));
}

void partyboard_audio_pre_init(void) {
    partyboard_audio_volume_update();
    sndPCSetSynchronization(partyboard_audio_lock, partyboard_audio_unlock);

    if (partyboard_net_active()) {
        const SND_PC_CONFIG config{kNetRate, 2};
        sndPCConfigure(&config);
        return;
    }

    SND_PC_CONFIG obtained{};
    sDeviceOpened = sndPCOpenAudio(nullptr, &obtained);
    if (sDeviceOpened) {
        Log.info("Audio output: {} Hz, {} channels", obtained.mixRate, obtained.channels);
    } else {
        Log.warn("Unable to open an audio device, sound will be muted: {}", SDL_GetError());
    }
}

void partyboard_audio_start(void) {
    sndPCSetOutputCallback(output_callback);

    if (partyboard_net_active()) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, static_cast<int>(kNetRate)};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            sNetStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        }
        if (sNetStream != nullptr) {
            SDL_ResumeAudioStreamDevice(sNetStream);
        } else {
            Log.warn("Unable to open an audio device, sound will be muted: {}", SDL_GetError());
        }
        return;
    }

    {
        std::lock_guard lock(sReadMutex);
        sReadStop = false;
    }
    sReadThread = std::thread(stream_read_loop);

    if (sDeviceOpened) {
        sDeviceStarted = sndPCStartAudio();
        if (sDeviceStarted) {
            return;
        }
        Log.warn("Unable to start audio playback, sound will be muted: {}", SDL_GetError());
    }
    sSilentRunning.store(true);
    sSilentThread = std::thread(silent_render_loop);
}

void partyboard_audio_shutdown(void) {
    if (sNetStream != nullptr) {
        SDL_DestroyAudioStream(sNetStream);
        sNetStream = nullptr;
    }
    // stop rendering first
    if (sDeviceOpened) {
        sndPCStopAudio();
        sDeviceOpened = sDeviceStarted = false;
    }
    if (sSilentThread.joinable()) {
        sSilentRunning.store(false);
        sSilentThread.join();
    }
    if (sReadThread.joinable()) {
        {
            std::lock_guard lock(sReadMutex);
            sReadStop = true;
            sReadQueue.clear();
        }
        sReadCond.notify_one();
        sReadThread.join();
    }
}

BOOL partyboard_audio_read_async(DVDFileInfo *fileInfo, void *addr, s32 length, s32 offset, DVDCallback callback) {
    // DVDGetCommandBlockStatus
    fileInfo->cb.state = DVD_STATE_BUSY;
    {
        std::lock_guard lock(sReadMutex);
        sReadQueue.push_back({fileInfo, addr, length, offset, callback});
    }
    sReadCond.notify_one();
    return TRUE;
}

static void net_render(u32 frames) {
    s16 buffer[kNetFrameSamples * 2];
    const int bytes = static_cast<int>(frames * 2 * sizeof(s16));

    if (sndPCRender(buffer, frames) && sNetStream != nullptr) {
        // Too much waiting means this PC was behind for a moment. Dropping some keeps the sound close to the picture.
        if (SDL_GetAudioStreamQueued(sNetStream) < static_cast<int>(kNetFrameSamples * 2 * sizeof(s16)) * 8) {
            SDL_PutAudioStreamData(sNetStream, buffer, bytes);
        }
    }
    // Music streams from the disc: every read that was asked for finishes here.
    while (!sReadQueue.empty()) {
        const StreamRead request = sReadQueue.front();
        sReadQueue.pop_front();
        const s32 result = DVDReadPrio(request.fileInfo, request.addr, request.length, request.offset, 2);
        if (request.callback != nullptr) {
            request.callback(result, request.fileInfo);
        }
    }
}

void partyboard_audio_net_render(u32 frame) {
    (void)frame;
    net_render(kNetFrameSamples);
}

void partyboard_audio_net_step(void) { net_render(kNetRate / 200); }

void partyboard_audio_guest_volumes(f32 *songs, f32 *sounds) {
    const auto &audio = partyboard::getSettings().audio;
    *songs = std::clamp(audio.mainMusicVolume.getValue(), 0, 100) / 100.0f * partyboard::music::game_music();
    *sounds = std::clamp(audio.soundEffectsVolume.getValue(), 0, 100) / 100.0f;
}

void partyboard_audio_guest(const s16 *samples, u32 frames, u32 rate) {
    static SDL_AudioStream *stream;
    static u32 streamRate;
    static bool failed;
    if (rate == 0) {
        if (stream != nullptr) {
            SDL_DestroyAudioStream(stream);
        }
        stream = nullptr;
        return;
    }
    if (stream != nullptr && rate != streamRate) {
        SDL_DestroyAudioStream(stream);
        stream = nullptr;
    }
    if (stream == nullptr && !failed) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, static_cast<int>(rate)};
        streamRate = rate;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        }
        if (stream == nullptr) {
            Log.warn("Unable to open an audio device for the old game: {}", SDL_GetError());
            failed = true;
            return;
        }
        SDL_ResumeAudioStreamDevice(stream);
    }
    if (stream == nullptr || frames == 0) {
        return;
    }
    SDL_SetAudioStreamGain(stream, std::clamp(partyboard::getSettings().audio.masterVolume.getValue(), 0, 100) / 100.0f);
    // It makes its sound in time with the pictures, which are a little faster or slower than the sound device
    const float ahead = static_cast<float>(SDL_GetAudioStreamQueued(stream)) / (4.0f * static_cast<float>(rate)); // seconds
    if (ahead > 0.25f) {
        SDL_ClearAudioStream(stream);
    }
    if (ahead < 0.005f) { // some time in hand
        const std::vector<s16> silence(rate / 25 * 2);
        SDL_PutAudioStreamData(stream, silence.data(), static_cast<int>(silence.size() * sizeof(s16)));
    }
    SDL_SetAudioStreamFrequencyRatio(stream, std::clamp(1.0f + (ahead - 0.06f) * 0.2f, 0.99f, 1.01f));
    SDL_PutAudioStreamData(stream, samples, static_cast<int>(frames * 4));
}

void AIInit(u8 *stack) { (void)stack; }

AIDCallback AIRegisterDMACallback(AIDCallback callback) {
    std::lock_guard lock(sAudioMutex);
    const AIDCallback old = sDmaCallback;
    sDmaCallback = callback;
    return old;
}

void AISetStreamPlayState(u32 state) { (void)state; }
void AISetStreamVolLeft(u8 vol) { (void)vol; }
void AISetStreamVolRight(u8 vol) { (void)vol; }

}
