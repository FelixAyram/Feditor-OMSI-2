#pragma once
// The streets of a spline pack the user has installed (a folder under Splines), as the surface of the map's own: of each
// kind of street the pack's spline with the same lanes the same way round is looked at from above, and what is seen
// between its kerbs (asphalt, lines, arrows) is the picture of ours. Nothing of the pack is copied but into the map's own
// textures, on this disk.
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
    std::vector<Strip> strips;  // from the lowest up
    std::vector<std::filesystem::path> pictures;
};
class SplinePack {
public:
    [[nodiscard]] static std::shared_ptr<const SplinePack> read(const std::filesystem::path& omsi_root, const std::string& folder); // null: nothing of use in it
    // The one for a street with these lanes and this width between its kerbs (null: none). round: it goes the other way;
    // mirror: it is for the other side of the road.
    [[nodiscard]] const PackStreet* like(const std::vector<int>& ways, double width, bool& round, bool& mirror) const;
    // What is seen of it from above, `length` metres that repeat, laid over a picture of w x h. False: its pictures cannot be read.
    [[nodiscard]] static bool draw(const PackStreet& s, bool round, bool mirror, double length, int w, int h, const std::function<void(int, int, Rgb, float)>& put);
    [[nodiscard]] std::size_t size() const { return all_.size(); }

private:
    std::vector<PackStreet> all_;
};
// The folders under Splines that hold a pack (not the ones Feditor writes), for the user to choose from.
[[nodiscard]] std::vector<std::string> spline_packs(const std::filesystem::path& omsi_root);

} // namespace omsi::routegen
