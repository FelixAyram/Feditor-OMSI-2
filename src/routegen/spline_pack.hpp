#pragma once
// The streets of a spline pack the user has installed (a folder under Splines), as the surface of the map's own: of each
// kind of street the pack's spline with the same lanes the same way round is looked at from above, and what is seen
// between its kerbs (asphalt, lines, arrows) is the picture of ours. Nothing of the pack is copied but into the map's own
// textures, on this disk.
//
// Ours keeps its shape: a pack's lanes are laid over ours one by one, so the widths and the heights where two streets meet
// are the same with a pack, without one, or where the pack has nothing for one of the two.
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

struct PackPicture {
    int w = 0, h = 0;
    std::vector<std::uint8_t> bgra;
};
struct PackStreet {
    struct Strip { // between two of its points across: where they are, and what of which picture lies there
        double x0 = 0, x1 = 0, z = 0, u0 = 0, u1 = 0, along = 0; // along: its picture's repeats a metre
        int picture = 0;
        bool clear = false; // its picture's alpha counts
    };
    std::filesystem::path file;
    std::vector<int> ways; // its lanes from left to right: 0 with it, 1 against it
    double left = 0, right = 0; // its kerbs
    std::vector<double> edges;  // where its lanes begin and end, one more than they are
    std::vector<Strip> strips;  // from the lowest up
    std::vector<std::filesystem::path> pictures;
};
// What a street of ours is, for a pack to be asked for one like it.
struct PackWant {
    std::vector<int> ways;       // its lanes from left to right: 0 along, 1 against
    double lane = 3;             // each one's width
    double before = 0, after = 0; // what lies between the first / the last one and its kerb (parked cars, bikes)
    int rank = 0;                // RoadClass::rank
    bool bus = false;            // one of its lanes is for buses
    [[nodiscard]] double width() const { return before + after + lane * static_cast<double>(ways.size()); }
};
struct PackFit {
    struct Part { // so many of our lanes from one spline of the pack
        const PackStreet* s = nullptr;
        bool round = false, mirror = false; // it goes the other way; it is for the other side of the road
        int first = 0;                      // the first of our lanes
        std::vector<int> lanes;             // which of its own each of them is, both counted from our left
    };
    std::vector<Part> parts; // empty: the pack has none
    bool bus = false;        // with the bus lane painted already
    [[nodiscard]] bool ok() const { return !parts.empty(); }
};
class SplinePack {
public:
    // folder: one, or several with a | between them, the one that goes first first: a street none of its own is like is asked of the next.
    [[nodiscard]] static std::shared_ptr<const SplinePack> read(const std::filesystem::path& omsi_root, const std::string& folder); // null: nothing of use in it
    // The one for a street like that: the same lanes the same way round; else one of the same lanes with more or fewer in its
    // middle; else a spline for each way (packs of dual carriageways have only halves).
    [[nodiscard]] PackFit like(const PackWant& want) const;
    // What is seen of it from above, `length` metres that repeat, laid over a picture of w x h. False: its pictures cannot be read.
    [[nodiscard]] static bool draw(const PackFit& f, const PackWant& want, double length, int w, int h, const std::function<void(int, int, Rgb, float)>& put);
    // Its usual sidewalk, `metres` x `metres` that repeat both ways, on a picture of px x px. False: it has none.
    [[nodiscard]] bool draw_walk(double metres, int px, const std::function<void(int, int, Rgb)>& put) const;
    [[nodiscard]] std::size_t size() const { return all_.size(); }

private:
    [[nodiscard]] PackFit like_own(const PackWant& want) const;
    std::shared_ptr<const SplinePack> next_; // asked where this one has nothing
    std::vector<PackStreet> all_;
    struct Walk { // a sidewalk's picture: metres of each repeat across and along
        std::filesystem::path picture;
        double across = 0, along = 0;
        int times = 0;
    } walk_;
};
// A picture of the user's own (.tga, .png, .jpg, .bmp, .dds), from its top row. w = 0: it cannot be read.
[[nodiscard]] PackPicture read_any_picture(const std::filesystem::path& file);
// The user's railing (Options::rail_picture), left beside the textures of what is being made: what draws railings looks for it there.
void lay_rail_picture(const std::filesystem::path& texture_dir, const std::filesystem::path& file);
[[nodiscard]] PackPicture own_rail(const std::filesystem::path& texture_dir); // w = 0: there is none
// The folders under Splines that hold a pack (not the ones Feditor writes), for the user to choose from.
[[nodiscard]] std::vector<std::string> spline_packs(const std::filesystem::path& omsi_root);

} // namespace omsi::routegen
