#include "port/mods.h"
#include "port/netplay.h"
#include "port/config.hpp"
#include "port/settings.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace partyboard::mods {
namespace {

constexpr ModInfo kInfo[MOD_MAX] = {
#define MOD(id, key, section, name, choices, help) { key, section, name, choices, help },
#include "port/mods.def"
#undef MOD
};

std::array<std::unique_ptr<config::ConfigVar<int>>, MOD_MAX> sVars;

// PARTYBOARD_DX_TEST_MODS="mods.starPrice=1,..." sets options without touching the saved settings.
int test_value(int id) {
    static std::array<int, MOD_MAX> values = [] {
        std::array<int, MOD_MAX> out;
        out.fill(-1);
        const char *env = std::getenv("PARTYBOARD_DX_TEST_MODS");
        for (int i = 0; env != nullptr && i < MOD_MAX; ++i) {
            const size_t length = std::strlen(kInfo[i].key);
            for (const char *at = std::strstr(env, kInfo[i].key); at != nullptr; at = std::strstr(at + 1, kInfo[i].key)) {
                if (at[length] == '=') {
                    out[i] = std::atoi(at + length + 1);
                }
            }
        }
        return out;
    }();
    return values[id];
}

}

const ModInfo &info(int id) { return kInfo[id]; }

int choice_count(int id) {
    int count = 1;
    for (const char *c = kInfo[id].choices; *c != '\0'; ++c) {
        count += *c == '|';
    }
    return count;
}

const char *choice_name(int id, int choice, int &length) {
    const char *start = kInfo[id].choices;
    while (choice-- > 0) {
        const char *next = std::strchr(start, '|');
        if (next == nullptr) {
            break;
        }
        start = next + 1;
    }
    length = static_cast<int>(std::strcspn(start, "|"));
    return start;
}

int get(int id) {
    if (id < 0 || id >= MOD_MAX || !sVars[id]) {
        return 0;
    }
    const int value = sVars[id]->getValue();
    return value >= 0 && value < choice_count(id) ? value : 0;
}

void set(int id, int choice) {
    if (partyboard_net_active()) {
        return; // everyone plays with the host's options
    }
    sVars[id]->setValue(choice);
    config::Save();
}

void reset_all() {
    if (partyboard_net_active()) {
        return;
    }
    for (auto &var : sVars) {
        var->setValue(0);
    }
    config::Save();
}

void set_for_session(int id, int choice) { sVars[id]->setOverrideValue(choice); }

void register_settings() {
    for (int i = 0; i < MOD_MAX; ++i) {
        sVars[i] = std::make_unique<config::ConfigVar<int>>(kInfo[i].key, 0);
        config::Register(*sVars[i]);
    }
}

}

extern "C" int partyboard_mod(int id) {
    const int test = partyboard::mods::test_value(id);
    if (test >= 0) {
        return test;
    }
    if (partyboard::getSettings().game.speedrunMode) {
        return 0;
    }
    return partyboard::mods::get(id);
}
