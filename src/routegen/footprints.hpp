#pragma once
// Buildings that open data has beyond OpenStreetMap: their outlines from the Overture Maps Foundation (OpenStreetMap's,
// Google Open Buildings', Microsoft's and Esri's joined into one set, ODbL) and how high they are where nobody measured
// them, from Google's Open Buildings 2.5D Temporal data (Africa, Asia, Latin America; CC BY 4.0 or ODbL). No account, no
// key; what is read stays on disk. Ported from OpenAgus (src/zone/overture.rs, pmtiles.rs, mvt.rs, heights.rs, AGPL-3.0;
// see NOTICE.md).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "routegen/osm_data.hpp"

namespace omsi::routegen {

using LatLon = std::pair<double, double>;

// A building as it was photographed from the air: its faces with the piece of a picture each has (city_models.hpp).
struct Skin {
    struct Point {
        float la, lo, z, u, v; // from the origin, degrees and metres; the picture's from its upper left corner
    };
    struct Face {
        int image = -1; // -1: no picture has it
        std::vector<Point> p; // counter-clockwise from outside
    };
    LatLon origin;
    std::vector<std::string> images; // where each is: an address, a file, or "<file.zip>|<name in it>"
    std::vector<Face> faces; // (their heights from its lowest point)
};

struct Footprint {
    std::uint64_t key = 0;     // a number of its own, the same every time
    std::vector<LatLon> outer; // (its courtyards are left out: a house here is one ring)
    double height = 0;         // m, 0: nobody measured it
    double guess = 0;          // m, as the world's atlas guesses it from satellite pictures; 0: not known
    int floors = 0;            // 0: nobody counted them
    std::string kind;          // as OpenStreetMap's building=* ("house", "retail"...; "": not known)
    std::string group;         // broader: "residential", "commercial", "industrial"...
    std::shared_ptr<const Skin> skin; // with pictures of its own; null: none
    bool surveyed = false;     // the place's own measurement
    bool part = false;         // one of the pieces a building is measured in, each with its height: no building by itself
    // (of Overture's own parts, OpenStreetMap's building:part)
    std::uint64_t parent = 0;  // the building's key
    double low = 0;            // where it begins, m over the ground
    int low_floors = 0;        // the same in storeys
    std::string roof, wall_of, roof_of, wall_colour, roof_colour; // its roof's shape; materials and colours, as they are written there
    double roof_high = 0, roof_way = -1; // of its height, the roof's; where that falls to, degrees from north
    bool roof_across = false;  // its ridge runs across it
    Tags roof_tags;            // what is known of its roof, as OpenStreetMap's tags
};
// Every building reaching into the boxes' map tiles (of some two kilometres a side). False: none could be had (err says
// why); true with an err: some of them. Blocking; stop() is asked often. parts: what buildings are mapped as made of (null: left out).
[[nodiscard]] bool load_footprints(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::function<bool()>& stop,
                                   std::vector<Footprint>& out, std::string& err, std::vector<Footprint>* parts = nullptr);
// The same out of one tile's bytes (unpacked), x and y of zoom 14
void footprints_of_tile(const std::vector<std::uint8_t>& tile, int x, int y, std::vector<Footprint>& out, std::vector<Footprint>& parts);

// Every building of the world with a height guessed from satellite pictures (`guess`): the GlobalBuildingAtlas of the
// Technical University of Munich (world_atlas.inc.cpp). As load_footprints.
[[nodiscard]] bool load_atlas(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::function<bool()>& stop,
                              std::vector<Footprint>& out, std::string& err);
// Its heights go to the buildings there are, and the ones only it has are added: how many of the first had none, of the second.
std::pair<int, int> add_atlas(std::vector<Footprint>& prints, std::vector<Footprint>&& atlas);

// How high the buildings are, as guessed from the pictures of a satellite: good to a metre and a half.
class RoofHeights {
public:
    RoofHeights();
    ~RoofHeights();
    RoofHeights(RoofHeights&&) noexcept;
    RoofHeights& operator=(RoofHeights&&) noexcept;
    // What lies round these places. False: nothing there (err says why). Blocking.
    [[nodiscard]] bool load(const std::vector<LatLon>& places, const std::filesystem::path& cache, const std::function<bool()>& stop, std::string& err);
    // A building's height from places inside it: the upper part of what is seen there, as its edges blur down into the
    // street. 0 where too little is seen.
    [[nodiscard]] double of(const std::vector<LatLon>& inside) const;

private:
    struct File;
    [[nodiscard]] double at(const LatLon& p) const; // (0: no building seen there)
    std::vector<std::unique_ptr<File>> files_;
    std::map<std::tuple<int, int, int>, std::vector<std::uint16_t>> tiles_; // by file and place: decimetres, one a metre
};

// How high the leaves are over the ground, for the whole world but the poles: a value every metre, or every five (canopy.inc.cpp).
class CanopyHeights {
public:
    // What lies in the boxes; coarse: the picture of a value every five metres. False: nothing to be had (err says why);
    // true with an err: some of it. Blocking; when stop() says so it ends with what it has.
    [[nodiscard]] bool load(const std::vector<Box>& boxes, bool coarse, const std::filesystem::path& cache, const std::function<bool()>& stop, std::string& err);
    [[nodiscard]] bool empty() const { return packed_.empty(); }
    [[nodiscard]] int zoom() const { return zoom_; } // each of its squares is a map tile of this zoom
    // 512 x 512 values, the first row the north: whole metres, 255 not known. Empty: not had.
    [[nodiscard]] std::vector<std::uint8_t> square(int x, int y) const;
    // The square a place is in, the first row the south, -1 where it is not known. Empty: not had.
    [[nodiscard]] std::vector<float> over(double lat, double lon) const;
    [[nodiscard]] static std::string file_of(int x, int y, int zoom); // (the quadkey of the file a map tile is in)

private:
    int zoom_ = 16;
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> packed_; // as they came: 10 to 60 kB each
};
// One thread's look at it: what it has read once stays open.
class CanopyView {
public:
    explicit CanopyView(const CanopyHeights& all) : all_(all) {}
    [[nodiscard]] int at(double lat, double lon); // m, -1: not known

private:
    const CanopyHeights& all_;
    std::map<std::pair<int, int>, std::vector<std::uint8_t>> open_;
};

} // namespace omsi::routegen
