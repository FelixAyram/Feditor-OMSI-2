#pragma once
// The map's models, signs and crossings as OMSI objects of their own (.sco, .o3d and pictures in one folder). A mod's own are
// carried over; of the game's only the size is looked at, and a plain box, tree or piece of asphalt stands there.

#include "ets2/job.hpp"
#include "ets2/model.hpp"
#include "ets2/omsi_io.hpp"
#include "ets2/sector.hpp"
#include "ets2/sii.hpp"

#include <set>

namespace omsi::ets2 {

struct Thing {
    enum Kind { None, Own, Box, Tree } kind = None; // Own: the mod's model
    std::string sco;        // in Sceneryobjects\...
    V3 lo, hi;              // in the game's axes, of the model as it was
};

struct Place { // a prefab: its crossing, and how its own axes lie on the map
    std::string sco;
    Crossing x;
    V3 at;
    Quat rot;
    [[nodiscard]] V3 to_map(const V3& p) const { return at + rot.rotate(p); }
    int kind = 0; // 0 nothing there, 1 the mod's own model, 2 plain asphalt, 3 a box, 4 made between its streets, for want of its file
};

class Things {
public:
    Things(Files& f, Job& j, const std::filesystem::path& root, const std::string& stem);
    const Thing& model(const Item& it); // kModel, kSign
    [[nodiscard]] std::optional<Place> prefab(const Item& it, const std::unordered_map<u64, Node>& nodes);
    // A tree of OMSI's own that high, with the lines its object needs in the map. false: it has none.
    bool omsi_tree(const Thing& t, u64 seed, om::Object& o) const;
    void undo() const;

private:
    struct Def {
        std::string pmd, ppd;
        bool plant = false;
    };
    std::string save(const std::string& name, Mesh m, const std::string& more, bool surface);
    std::string texture(const std::string& tobj);
    std::optional<Place> simple(const Item& it, const std::unordered_map<u64, Node>& nodes);
    Files& files_;
    Job& job_;
    std::filesystem::path root_, dir_;
    std::string rel_;
    std::map<std::string, Def> defs_; // model.x, sign.x, prefab.x
    std::map<std::string, Thing> made_;
    std::map<std::string, std::pair<std::string, int>> crossings_;
    std::map<std::string, Crossing> shapes_;
    std::map<std::string, std::string> pictures_;
    std::vector<std::pair<std::string, std::string>> trees_[2]; // .sco and picture: leaves, needles
    mutable bool wrote_ = false;
    int plain_ = 0, simple_ = 0;
};

// Arcs along a way, from its start to its end, as OMSI's splines need it (heading, radius and slopes; no numbers, no .sli)
[[nodiscard]] std::vector<om::Spline> arcs_of(const Way& w, double most = 0.08);
inline V3 to_omsi(const V3& p) { return {p.x, -p.z, p.y}; }
void place(om::Object& o, const V3& at, const Quat& rot); // where a model of the game is, for an [absheight] object

} // namespace omsi::ets2
