#pragma once
// What the streets of a place are made of: its carriageways, sidewalks, kerbs and covers as photographed tiles (assets/looks/calles, or
// assets/looks/<id> where a look has one of that name), or the game's own textures (omsi_textures.hpp), and how its lines are painted.
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

struct StreetTile { // a picture that repeats
    std::filesystem::path file; // empty: the drawn one
    float metres = 6.f;         // of ground down its height
    bool game = false;          // one of the game's own
    bool round = false;         // (a cover)
    [[nodiscard]] bool ok() const { return !file.empty(); }
};
struct HkRoadMaterial {
    std::filesystem::path source_sli;
    StreetTile tile;
    int lanes = 0;
    float width = 0.f;
};
struct TilePicture {
    Image im;
    Rgb mean{};
};

// How a country paints its streets. As it stands: Argentina's.
struct RoadPaint {
    float dash = 3, gap = 3;         // between the lanes, m
    float mid_dash = 3, mid_gap = 3; // between the two ways, where that is broken
    signed char quiet_mid = -1;      // the middle of a small street: 0 no line, 1 broken, -1 broken, or none where it would be yellow
    signed char main_mid = 0;        // of a bigger one: 0 a double line, 1 a single one, 2 broken (with more than two lanes: double)
    signed char edge_rank = 2;       // white lines along the kerbs from this kind of street on (RoadClass::rank)
    signed char kerb_yellow = 0;     // Britain, Ireland: yellow lines at the kerb of the busier streets; 2: Hong Kong, of all of them
    const char *bus_near = "SOLO", *bus_far = "BUS"; // on a bus lane, as the driver comes to them ("" none)
    bool bus_yellow = true;          // its line (else white)
    bool bus_red = true;             // reddish asphalt
    bool bike_red = false;           // (else green)
    signed char worn = 0;            // its asphalt where no photo tells: 1 older and patched more than elsewhere, -1 newer
};

constexpr int kSetts = 4;
struct StreetStyle {
    std::string look, cc;            // whose it is ("london", "GB")
    int source = 0;                  // Options::textures
    std::filesystem::path root;      // the game's folder
    StreetTile road[kTones], side[kWalks]; // as art.hpp counts them
    StreetTile sett[kSetts];               // 0 the city's own, 1 blocks of concrete, 2 bricks, 3 rough stones
    StreetTile concrete, kerb, cover, drain;
    bool own_walk = false;                 // the sidewalks are the user's picture (Options::walk_picture): no pack's goes before it
    RoadPaint paint;
    std::vector<HkRoadMaterial> hk_road_materials;

    // Its picture, no finer than needed. Null: it cannot be read.
    [[nodiscard]] std::shared_ptr<const TilePicture> picture(const StreetTile& t, double px_per_m) const;

private:
    mutable std::mutex mu_;
    mutable std::map<std::pair<std::string, int>, std::shared_ptr<const TilePicture>> seen_;
};

// The streets of a place. source: 0 the city's tiles, 1 the game's textures, 2 both. Null: there are no tiles, all is drawn.
[[nodiscard]] std::shared_ptr<const StreetStyle> street_style(const std::string& cc, double lat, double lon, int source,
                                                              const std::filesystem::path& omsi_root, const std::function<bool()>& stop = {});
[[nodiscard]] StreetTile hk_road_material(const StreetStyle& style, int lanes, float width);
// <dir>\f4_calles.txt: a map keeps its style, for what is added to it later. Null: a map made before there were any.
bool keep_style(const std::filesystem::path& dir, const StreetStyle& s);
// The same style with the sidewalks of one picture, `metres` of ground down its height. file: in the game's folder, or anywhere (it is
// copied to <game>/.feditor/propias then, for the map to be added to later). s itself: it cannot be read.
[[nodiscard]] std::shared_ptr<const StreetStyle> with_walk(const std::shared_ptr<const StreetStyle>& s, const std::filesystem::path& omsi_root, const std::filesystem::path& file, float metres);
[[nodiscard]] std::shared_ptr<const StreetStyle> kept_style(const std::filesystem::path& dir);

// RoadClass::tone of a street: the asphalt seen on the photo; of setts, which ones (kSetts), as its `surface` says.
[[nodiscard]] int paving_tone(const StreetStyle* st, const Tags& t, const RoadClass& c, int seen);
// Its tone and its sidewalk where there is no photo to tell: by what kind of street it is, the same all along it.
void street_guess(const StreetStyle& st, const Tags& t, const std::string& name, RoadClass& c);
// The picture of a crossing paved like that, 6 x 6 m, in the library's texture folder.
[[nodiscard]] std::string street_tile(int surf, int tone);
// The word on a stop sign there ("AR": PARE), UTF-8. "": STOP.
std::string stop_word(const std::string& cc);

// How a country paints its streets ("AR")
[[nodiscard]] RoadPaint paint_of(const std::string& cc);
// Is the line between its two ways yellow? lon: where it is, for a country nobody told (cc "")
[[nodiscard]] bool yellow_middle(const std::string& cc, double lon);
// The word of a stop sign (stop_word) as it is painted on the asphalt: capitals word_ink() has, or strokes (its first character under ' ': road_quads)
[[nodiscard]] std::string road_word(const std::string& cc);
struct BrushStroke { // of a brush, in a box of 10 x 10: y down
    float x0, y0, x1, y1;
};
[[nodiscard]] std::span<const BrushStroke> road_strokes(char c); // of the letters under ' ' (none: it is not one)
// Such a word laid flat before who drives towards +y, in a lane so wide, m: about 0, 0
[[nodiscard]] std::vector<std::vector<V2d>> road_quads(const std::string& word, double lane);

} // namespace omsi::routegen
