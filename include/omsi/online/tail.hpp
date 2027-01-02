#pragma once
// What comes behind another player's vehicle: the rear part of an articulated bus, a trailer. Nobody sends how it is bent;
// it is worked out here from how the front part moved, as a trailer follows its hitch. And which files those parts are.
#include <filesystem>
#include <vector>

namespace omsi::online {

struct Coupled {
    std::filesystem::path file;  // the .bus / .ovh behind
    bool reversed = false;       // it is coupled by its other end
    double lead_y = 0, lead_z = 0; // the hitch on the part before, in its frame (y ahead, z up)
    double own_y = 0, own_z = 0;   // and on this one, in its own
};
// Read from the files ([couple_back], [coupling_front], [coupling_back]); at most three, none that is not beside them.
[[nodiscard]] std::vector<Coupled> coupled_behind(const std::filesystem::path& bus);

struct Stand {
    double x = 0, y = 0, z = 0, heading = 0, pitch = 0; // degrees, clockwise from north
};
class Tail {
public:
    // lead: where the part before stands now. wheels: metres from its hitch back to its rear axle.
    Stand follow(const Coupled& c, const Stand& lead, double wheels);
    void clear() { any_ = false; }
    static constexpr double kMost = 55.0; // degrees it may be bent

private:
    bool any_ = false;
    double ax_ = 0, ay_ = 0; // where its axle was
};

} // namespace omsi::online
