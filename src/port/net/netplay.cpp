#include "port/netplay.h"
#include "port/n64.h"
#include "port/n64mg.h"
#include "online.hpp"
#include "port/imgui.h"
#include "port/main.h"
#include "../ui/multiplayer.hpp"
#include "../ui/ui.hpp"

#include <SDL3/SDL_events.h>
#include <aurora/aurora.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

extern "C" {
#include "game/gamework_data.h"
#include "game/hu3d.h"
extern u32 boardRandSeed;
extern s32 rnd_seed;
u32 frandSeedGet(void);
}

namespace {

bool sActive = false;
u32 sFrame = 0;      // controller reads so far, the session's clock
u32 sTimeCalls = 0;  // clock reads during this frame
OSTime sTimeBase = 0;
FILE *sHashLog = nullptr;

using partyboard::net::Input;
using partyboard::net::Session;
Session *sSession = nullptr;
std::array<bool, PAD_CHANMAX> sTakenOver{};
std::chrono::steady_clock::time_point sWaitStart{};
bool sWaiting = false;

struct Init {
    Init() {
        // PARTYBOARD_NET_SELFTEST=file: a session without other players, writes the state of every frame to a file
        if (const char *path = std::getenv("PARTYBOARD_NET_SELFTEST")) {
            sActive = true;
            sTimeBase = static_cast<OSTime>(600000000) * OS_TIMER_CLOCK;
            sHashLog = std::fopen(path, "w");
        }
    }
} sInit;

u64 hash_bytes(u64 hash, const void *data, size_t size) {
    const u8 *p = static_cast<const u8 *>(data);
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ p[i]) * 0x100000001B3ull;
    }
    return hash;
}

Input local_input() {
    PADStatus pads[PAD_CHANMAX];
    std::memset(pads, 0, sizeof(pads));
    PADRead(pads);
    // PARTYBOARD_NET_TEST_INPUT=seed: presses random buttons
    static const char *test = std::getenv("PARTYBOARD_NET_TEST_INPUT");
    if (test != nullptr) {
        static std::minstd_rand random(std::atoi(test) + 1);
        static Input input;
        if (sFrame % 6 == 0) {
            input = {};
            const u32 value = random() >> 4;
            input.button = (value & 7) < 3 ? PAD_BUTTON_A : (value & 7) == 3 ? PAD_BUTTON_B : (value >> 12) % 100 == 0 ? PAD_BUTTON_START : 0;
            input.stickX = static_cast<s8>(((value >> 4) % 3 - 1) * 80);
            input.stickY = static_cast<s8>(((value >> 8) % 3 - 1) * 80);
        }
        return input;
    }
    Input input;
    const PADStatus &pad = pads[0];
    if (pad.err == PAD_ERR_NONE) {
        input = {pad.button, pad.stickX, pad.stickY, pad.substickX, pad.substickY, pad.triggerLeft, pad.triggerRight};
    }
    return input;
}

// Someone left. The computer decides for them from now on, and until it does the host's buttons count.
std::array<u8, partyboard::net::kMaxPlayers> sGames{}; // a bit for every Nintendo 64 game

void take_over(int slot) {
    sTakenOver[slot] = true;
    for (int i = 0; i < 4; ++i) {
        if (GWPlayerCfg[i].pad_idx == slot) {
            GWPlayerCfg[i].iscom = 1;
            GWPlayer[i].com = 1;
        }
    }
}

// The boards of the Nintendo 64 games need the player's own files of these. Everyone's input says in turn which ones that
// player has, so all PCs know at the same moment what everyone can play.
uint16_t input_games() {
    static const u8 mine = [] {
        u8 games = 0;
        for (int game = 1; game <= 3; ++game) {
            games |= partyboard_n64_game(game) ? 1 << game : 0;
        }
        return games;
    }();
    static int turn = 0;
    turn = turn % 3 + 1;
    return mine >> turn & 1 ? static_cast<uint16_t>(turn << 13) : 0;
}

void session_pads(PADStatus *status) {
    using namespace std::chrono_literals;
    Input mine = local_input();
    mine.button = static_cast<uint16_t>((mine.button & partyboard::net::kInputButtons) | input_games());
    sSession->submit(sFrame, mine);
    std::array<Input, partyboard::net::kMaxPlayers> inputs{};
    Session::Wait result;
    // Usually nothing to wait for, partyboard_net_frame_ready() has waited already.
    while ((result = sSession->wait(sFrame, inputs, 50ms)) == Session::Wait::Waiting && PartyBoard_IsRunning) {
        SDL_PumpEvents();
    }
    for (int i = 0; i < PAD_CHANMAX; ++i) {
        PADStatus &pad = status[i];
        if (i >= sSession->count()) {
            pad.err = PAD_ERR_NO_CONTROLLER;
            continue;
        }
        const Input &input = inputs[i];
        sGames[i] |= static_cast<u8>(1 << ((input.button & partyboard::net::kInputGames) >> 13) & 0xE);
        pad.button = input.button & partyboard::net::kInputButtons;
        pad.stickX = input.stickX;
        pad.stickY = input.stickY;
        pad.substickX = input.substickX;
        pad.substickY = input.substickY;
        pad.triggerLeft = input.triggerL;
        pad.triggerRight = input.triggerR;
        if ((input.button & partyboard::net::kInputTakenOver) != 0 && !sTakenOver[i]) {
            take_over(i);
        }
    }
}

u64 state_hash(u64 *models) {
    u64 hash = 0xCBF29CE484222325ull;
    hash = hash_bytes(hash, GWPlayer, sizeof(GWPlayer));
    hash = hash_bytes(hash, &GWSystem, sizeof(GWSystem));
    hash ^= partyboard_n64mg_state();
    u64 m = hash;
    for (int i = 0; i < HU3D_MODEL_MAX; ++i) {
        const HU3DMODEL &model = Hu3DData[i];
        if (model.hsf == nullptr) {
            continue;
        }
        m = hash_bytes(m, &model.pos, sizeof(model.pos));
        m = hash_bytes(m, &model.rot, sizeof(model.rot));
        m = hash_bytes(m, &model.scale, sizeof(model.scale));
        m = hash_bytes(m, &model.attr, sizeof(model.attr));
    }
    *models = m;
    return hash;
}

}

extern "C" {

BOOL partyboard_net_active(void) { return sActive; }

BOOL partyboard_net_game(int game) {
    for (int i = 0; sSession != nullptr && i < sSession->count(); ++i) {
        if ((sGames[i] >> game & 1) == 0) {
            return FALSE;
        }
    }
    return sSession != nullptr;
}

BOOL partyboard_net_game_any(int game) {
    for (int i = 0; sSession != nullptr && i < sSession->count(); ++i) {
        if ((sGames[i] >> game & 1) != 0) {
            return TRUE;
        }
    }
    return FALSE;
}

u32 partyboard_net_pad_read(PADStatus *status) {
    if (!sActive) {
        return PADRead(status);
    }
    std::memset(status, 0, sizeof(PADStatus) * PAD_CHANMAX);
    if (sSession != nullptr) {
        session_pads(status);
    }
    partyboard_audio_net_render(sFrame);
    ++sFrame;
    sTimeCalls = 0;
    return 0;
}

void partyboard_net_session_begin(Session *session, OSTime time) {
    sSession = session;
    if (session == nullptr) {
        return; // the process is about to end
    }
    sActive = true;
    sTimeBase = time;
}

void partyboard_net_motor(s32 chan, u32 command) {
    if (sSession == nullptr) {
        PADControlMotor(chan, command);
    } else if (chan == sSession->slot()) {
        PADControlMotor(PAD_CHAN0, command);
    }
}

BOOL partyboard_net_waiting(void) { return sWaiting; }

BOOL partyboard_net_frame_ready(void) {
    using namespace std::chrono_literals;
    if (sSession == nullptr) {
        return TRUE;
    }
    std::array<Input, partyboard::net::kMaxPlayers> inputs{};
    const auto result = sSession->wait(sFrame, inputs, sWaiting ? 16ms : 100ms);
    if (result == Session::Wait::Ready) {
        sWaiting = false;
        return TRUE;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!sWaiting) {
        sWaiting = true;
        sWaitStart = now;
    }
    // The game stands still. After a moment the menu says what it is waiting for.
    if (result == Session::Wait::Ended || now - sWaitStart > 1200ms) {
        if (result == Session::Wait::Waiting && !partyboard::ui::OnlineStatus::is_open()) {
            partyboard::ui::push_document(std::make_unique<partyboard::ui::OnlineStatus>());
        }
        if (aurora_begin_frame()) {
            partyboard::ui::update();
            aurora_end_frame();
        }
        if (result == Session::Wait::Ended) {
            frame_limiter_plain(1.0);
        }
    }
    return FALSE;
}

void partyboard_net_frame_end(void) {
    if (sSession != nullptr && sFrame % 60 == 0) {
        u64 models;
        const u64 hash = state_hash(&models) ^ (static_cast<u64>(frandSeedGet()) * 31 + boardRandSeed) * 31 + static_cast<u32>(rnd_seed);
        sSession->report_state(sFrame, static_cast<u32>(hash ^ (hash >> 32)));
    }
    if (sHashLog != nullptr) {
        u64 models;
        const u64 hash = state_hash(&models);
        std::fprintf(sHashLog, "%u %08x %08x %08x %016llx %016llx\n", sFrame, frandSeedGet(), boardRandSeed, static_cast<u32>(rnd_seed),
            static_cast<unsigned long long>(hash), static_cast<unsigned long long>(models));
        // PARTYBOARD_NET_SELFTEST_DUMP=frame: the complete state after that frame, to find out what is different
        static const char *dump = std::getenv("PARTYBOARD_NET_SELFTEST_DUMP");
        if (dump != nullptr && sFrame == static_cast<u32>(std::atoi(dump))) {
            if (FILE *file = std::fopen((std::string(std::getenv("PARTYBOARD_NET_SELFTEST")) + ".state").c_str(), "wb")) {
                std::fwrite(GWPlayer, sizeof(GWPlayer), 1, file);
                std::fwrite(&GWSystem, sizeof(GWSystem), 1, file);
                std::fclose(file);
            }
        }
        // PARTYBOARD_NET_SELFTEST_MODELS=from,to: every model during these frames
        static int from = -1, to = -1;
        static const bool wanted = std::getenv("PARTYBOARD_NET_SELFTEST_MODELS") != nullptr
            && std::sscanf(std::getenv("PARTYBOARD_NET_SELFTEST_MODELS"), "%d,%d", &from, &to) == 2;
        if (wanted && static_cast<int>(sFrame) >= from && static_cast<int>(sFrame) <= to) {
            static FILE *file = std::fopen((std::string(std::getenv("PARTYBOARD_NET_SELFTEST")) + ".models").c_str(), "w");
            for (int i = 0; file != nullptr && i < HU3D_MODEL_MAX; ++i) {
                const HU3DMODEL &model = Hu3DData[i];
                if (model.hsf != nullptr) {
                    std::fprintf(file, "%u model %d attr %x pos %a %a %a rot %a %a %a scale %a %a %a\n", sFrame, i, static_cast<u32>(model.attr), model.pos.x, model.pos.y,
                        model.pos.z, model.rot.x, model.rot.y, model.rot.z, model.scale.x, model.scale.y, model.scale.z);
                }
            }
            if (file != nullptr) {
                std::fflush(file);
            }
        }
    }
}

OSTime partyboard_game_time(void) {
    if (!sActive) {
        return OSGetTime();
    }
    // Moves a little with every call, so nothing can wait forever within one frame.
    return sTimeBase + static_cast<OSTime>(sFrame) * (OS_TIMER_CLOCK / 60) + static_cast<OSTime>(++sTimeCalls) * (OS_TIMER_CLOCK / 100000);
}

u32 partyboard_game_tick(void) { return static_cast<u32>(partyboard_game_time()); }

void partyboard_net_sound_wait(void) {
    if (sActive) {
        partyboard_audio_net_step();
    }
}

BOOL partyboard_dvd_read_async(DVDFileInfo *fileInfo, void *addr, s32 length, s32 offset, DVDCallback callback, s32 prio) {
    if (!sActive) {
        return DVDReadAsyncPrio(fileInfo, addr, length, offset, callback, prio);
    }
    const s32 result = DVDReadPrio(fileInfo, addr, length, offset, prio);
    fileInfo->cb.state = DVD_STATE_END;
    if (callback != nullptr) {
        callback(result, fileInfo);
    }
    return TRUE;
}

BOOL partyboard_net_frame_limiter(void) {
    if (sSession == nullptr) {
        return FALSE;
    }
    static const bool test = std::getenv("PARTYBOARD_DX_TEST_TURBO") != nullptr;
    if (!test) {
        frame_limiter_paced(sSession->pace());
    }
    return TRUE;
}

}
