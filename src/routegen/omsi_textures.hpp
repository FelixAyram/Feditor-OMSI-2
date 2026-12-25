#pragma once
// The game's own pictures of streets, sidewalks, grass, fronts and roofs, in the user's OMSI folder: found by their names, measured once
// and kept in <OMSI>\.feditor\texturas_juego.txt. They are read where they lie: none is copied into Feditor and none is changed.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/city_look.hpp"

namespace omsi::routegen {

struct GameTexture {
    enum Kind : signed char { none = -1, asphalt, setts, concrete, earth, sidewalk, grass, front, roof, kinds };
    std::string path;     // from the game's folder, UTF-8
    Kind kind = none;     // none: it cannot be read
    int w = 0, h = 0;
    std::uint64_t bytes = 0;
    Rgb mean{};
    float rough = 0;      // how much its points differ from the mean, by it
    float metres = 4;     // of ground down its height: a guess, by its stones where it has some
    bool repeats = false; // no seam where it meets itself, no light or dark side that comes back
    bool lines = false;   // paint on it
};
using GameTextures = std::vector<GameTexture>;

// The list. Made the first time (up to two minutes, on a few threads of low priority; what is left over the next time), then read.
[[nodiscard]] std::shared_ptr<const GameTextures> game_textures(const std::filesystem::path& omsi_root, const std::function<bool()>& stop = {});
// The same in the background, once: it is ready when the map is made.
void start_game_textures(const std::filesystem::path& omsi_root);
// The one most like a colour among those that repeat and have no paint on them, other than those taken; null: none closer than `most` (0..441).
[[nodiscard]] const GameTexture* nearest_game_texture(const GameTextures& all, GameTexture::Kind kind, Rgb want, const std::vector<const GameTexture*>& taken = {},
                                                      float most = 1e9f);
// Its roof coverings that repeat, each picture once, as a look has them: `front` is a LookFront::roof of the whole picture (its sheet is
// its place in the list), its metres a guess. No fronts: a file's name does not tell a whole one from a sheet of many.
struct GameRoof {
    std::string path; // from the game's folder, UTF-8
    LookFront front;
};
[[nodiscard]] std::vector<GameRoof> game_roofs(const GameTextures& all);

} // namespace omsi::routegen
