#ifndef PORT_MODS_H
#define PORT_MODS_H

// Optional gameplay changes from the Mods tab. The list is in mods.def.
#define MOD(id, key, section, name, choices, help) id,
enum ModId {
#include "port/mods.def"
    MOD_MAX
};
#undef MOD

#ifdef __cplusplus
namespace partyboard::mods {
struct ModInfo {
    const char *key;
    const char *section;
    const char *name;
    const char *choices;
    const char *help;
};
const ModInfo &info(int id);
int choice_count(int id);
const char *choice_name(int id, int choice, int &length);
int get(int id);
void set(int id, int choice);
void reset_all();
void set_for_session(int id, int choice); // the host's choice, not saved
void register_settings();
}
extern "C" {
#endif

int partyboard_mod(int id); // the chosen option, 0 is always the normal game

#ifdef __cplusplus
}
#endif

#endif
