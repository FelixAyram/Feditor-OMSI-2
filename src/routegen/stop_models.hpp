#pragma once
// The models of the bus stops, all drawn here (stop_looks.hpp says which): the post with the stop's own name and its lines, in their own
// letters, all of a tile's on one picture (f4_paradas_<tile>.dds); the shelters, off one picture of materials for every map
// (f4_paradas.dds, f4_paradas_n.dds the same lit); a Metrobus' station.
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/stop_looks.hpp"

namespace omsi::routegen {

class Brush; // (stop_models.cpp)

// A tile's picture: faces, each so many metres wide and high; the same one (its key) is there once.
class StopSheet {
public:
    using Draw = std::function<void(Brush&)>;
    int add(const std::string& key, double wide, double tall, Draw draw, bool glow = false); // glow: it is lit at night
    int plain(Rgb c, bool glow = false);
    [[nodiscard]] bool empty() const { return faces_.empty(); }
    [[nodiscard]] bool lit() const;
    bool draw(Image& day, Image& night); // night: half as large; from here on uv() is known
    void uv(int face, float u, float v, float out[2]) const; // u, v: 0..1 in the face, from its upper left corner

private:
    struct Face {
        std::string key;
        double wide = 0, tall = 0;
        Draw draw;
        bool glow = false, plain = false;
        int x = 0, y = 0, w = 0, h = 0;
    };
    std::vector<Face> faces_;
    int w_ = 0, h_ = 0;
};

struct StopText {
    std::string name, second; // the second one in Latin letters, where the first one is not
    std::vector<StopLine> lines;
};

struct P3m { // metres: x away from the street, y the way one drives, z up
    double x = 0, y = 0, z = 0;
};
// One object: z up, about its own foot. left: the kerb is on the other side (the model is turned over, never its letters).
struct StopBody {
    o3d::WritableMesh m; // the triangles' materials: 0 f4_paradas.dds, 1 the tile's sheet, 2 glass
    std::vector<std::pair<std::uint32_t, int>> on_sheet; // the vertices of a face, their uv within it
    std::vector<std::pair<P3m, P3m>> solid;              // boxes a bus runs into
    bool left = false;
};

struct StopGround { // round the foot of the post
    // the sidewalk's surface so far along the way one drives from the head of the stop, so far from the kerb: from the post's foot
    std::function<P3m(double along, double off)> at;
    double walk = 0;
    double bench = 0, bin = 0; // where along it (0: nowhere)
};
[[nodiscard]] double pole_reach(Pole p); // how far it stands out to the street from its foot, m
[[nodiscard]] StopBody stop_post(StopSheet& sheet, const StopForms& f, const StopLook& l, const StopText& t, const StopGround& g, bool left);
// A shelter about the middle of its floor, open to the street.
[[nodiscard]] StopBody stop_shed(StopSheet& sheet, const StopForms& f, const StopLook& l, const StopText& t, bool left);
// A Metrobus' station: x 0 its edge, y its middle; `wide` and `metres` as write_station_sco's.
[[nodiscard]] StopBody stop_station(StopSheet& sheet, const StopForms& f, const StopText& t, double wide, double metres, unsigned seed, bool left);

bool write_stop_kit(const std::filesystem::path& texture_dir); // the pictures every map shares
// The sheet has been drawn, to texture\<sheet_file>. It is seen up to `metres` away.
bool write_stop_sco(const std::filesystem::path& dir, const std::string& stem, StopBody&& b, const StopSheet& sheet, const std::string& sheet_file, double metres);

} // namespace omsi::routegen
