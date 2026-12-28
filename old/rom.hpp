#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace partyboard::n64 {

using Bytes = std::vector<uint8_t>;

inline uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
inline uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float befloat(const uint8_t *p);

// One of the three Mario Party games for the Nintendo 64, from the player's own ROM file. Nothing of these games
// is part of this program: whatever needs one of them only works when its file is there.
class Rom {
public:
    enum class Result { Ok, NoFile, NotMarioParty, OtherRegion, Modified };

    static Result open(const std::filesystem::path &path, std::shared_ptr<const Rom> &rom);
    // Only looks at the first bytes: 1, 2 or 3 for one of the three games, otherwise 0
    static int peek(const std::filesystem::path &path);

    int game() const { return m_game; }
    const Bytes &data() const { return m_data; }
    // A file of the game's own file system, unpacked. Empty if there is none.
    Bytes file(uint32_t directory, uint32_t index) const;
    uint32_t fileCount(uint32_t directory) const;

private:
    int m_game = 0;
    Bytes m_data;
};

// Unpacks one of the games' formats. The data starts with the packed bytes; it may be longer than needed.
Bytes unpack(uint32_t format, const uint8_t *data, size_t available, size_t size);

// A picture that a board is painted on, and the camera it was painted for
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    float fov = 0; // from the bottom to the top of the whole picture, in degrees
    std::array<float, 3> eye{}, target{}, up{};

    bool empty() const { return rgba.empty(); }
};
Picture picture(const Rom &rom, uint32_t index);

} // namespace partyboard::n64
