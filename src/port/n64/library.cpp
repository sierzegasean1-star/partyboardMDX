#include "library.hpp"

#include "port/config.hpp"
#include "port/n64.h"
#include "port/settings.h"

#include <SDL3/SDL_filesystem.h>
#include <aurora/lib/logging.hpp>

#include <algorithm>
#include <cstdlib>

namespace partyboard::n64 {

namespace {

aurora::Module Log("partyboard::n64");

struct Entry {
    std::filesystem::path path;
    std::shared_ptr<const Rom> rom;
    bool tried = false;
};
std::array<Entry, 3> sGames;
bool sLooked = false;

config::ConfigVar<std::string> &setting(int game)
{
    auto &n64 = getSettings().n64;
    return game == 1 ? n64.rom1 : game == 2 ? n64.rom2 : n64.rom3;
}

std::filesystem::path path_of(const std::string &text) { return std::filesystem::path(reinterpret_cast<const char8_t *>(text.c_str())); }
std::string text_of(const std::filesystem::path &path)
{
    const auto t = path.u8string();
    return std::string(reinterpret_cast<const char *>(t.c_str()), t.size());
}

const char *reason(Rom::Result result)
{
    switch (result) {
        case Rom::Result::Ok: return "";
        case Rom::Result::NoFile: return "The file can't be read.";
        case Rom::Result::NotMarioParty: return "That isn't Mario Party, Mario Party 2 or Mario Party 3 for the Nintendo 64.";
        case Rom::Result::OtherRegion: return "That is the game from another region. The North American one (USA) is needed.";
        case Rom::Result::Modified: return "That copy was changed or is damaged. An unchanged copy of the North American game (USA) is needed.";
    }
    return "";
}

void look_in(const std::filesystem::path &folder)
{
    std::error_code error;
    if (folder.empty() || !std::filesystem::is_directory(folder, error)) return;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::string ext = text_of(it->path().extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; });
        if (ext == ".z64" || ext == ".n64" || ext == ".v64") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    for (const auto &file : files) {
        const int game = Rom::peek(file);
        if (game && sGames[game - 1].path.empty()) sGames[game - 1].path = file;
    }
}

} // namespace

const char *game_name(int game) { return game == 1 ? "Mario Party" : game == 2 ? "Mario Party 2" : "Mario Party 3"; }

void find_roms()
{
    sLooked = true;
    if (std::getenv("PARTYBOARD_N64_TEST_NONE")) return; // as if there were no files
    for (int game = 1; game <= 3; game++) {
        const std::string &known = setting(game).getValue();
        sGames[game - 1] = {};
        if (!known.empty() && Rom::peek(path_of(known)) == game) sGames[game - 1].path = path_of(known);
    }
    std::vector<std::filesystem::path> folders;
    if (const std::string &disc = getSettings().backend.isoPath.getValue(); !disc.empty()) folders.push_back(path_of(disc).parent_path());
    if (const char *base = SDL_GetBasePath()) folders.push_back(path_of(base));
    for (const auto &folder : folders) {
        look_in(folder);
        look_in(folder / "n64");
        look_in(folder / "roms");
    }
    for (int game = 1; game <= 3; game++) {
        // PARTYBOARD_N64_TEST_ONLY=2: as if only the file of the second game was there
        static const char *only = std::getenv("PARTYBOARD_N64_TEST_ONLY");
        if (only != nullptr && std::atoi(only) != game) sGames[game - 1] = {};
        Log.info("{}: {}", game_name(game), sGames[game - 1].path.empty() ? "no file" : text_of(sGames[game - 1].path));
    }
}

std::shared_ptr<const Rom> rom(int game)
{
    if (game < 1 || game > 3) return nullptr;
    if (!sLooked) find_roms();
    Entry &e = sGames[game - 1];
    if (!e.tried && !e.path.empty()) {
        e.tried = true;
        const auto result = Rom::open(e.path, e.rom);
        if (result != Rom::Result::Ok) Log.error("{}: {}", text_of(e.path), reason(result));
    }
    return e.rom;
}

std::string rom_path(int game)
{
    if (!sLooked) find_roms();
    return text_of(sGames[game - 1].path);
}

int choose_rom(const std::string &path, std::string &error)
{
    std::shared_ptr<const Rom> r;
    const auto result = Rom::open(path_of(path), r);
    if (result != Rom::Result::Ok) {
        error = reason(result);
        return 0;
    }
    if (!sLooked) find_roms();
    setting(r->game()).setValue(path);
    config::Save();
    sGames[r->game() - 1] = { path_of(path), r, true };
    return r->game();
}

} // namespace partyboard::n64

extern "C" BOOL partyboard_n64_game(int game)
{
    return partyboard::n64::rom(game) != nullptr;
}
