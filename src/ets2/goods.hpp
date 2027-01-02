#pragma once
// OMSI's objects as models for the game. They are written as the game's free Conversion Tools take them (.pim, .pit, .pic, .pip,
// pictures as .tga), since only those make the files the game loads; their names go in the mod's definitions.

#include "ets2/job.hpp"
#include "ets2/model.hpp"
#include "ets2/omsi_io.hpp"

namespace omsi::ets2 {

struct Good {
    enum Kind { None, Model, Tree, Crossing } kind = None; // Crossing: cars go over it, by its .sco
    u64 token = 0;
    om::Sco sco;
    V3 lo, hi;
    Mesh mesh;                    // kept where the ground has to keep under it
    bool floor = false, copied = false, missing = false, locked = false;
};

class Goods {
public:
    // others: also what Feditor did not make (its authors have to agree); else a box or plain asphalt as big
    Goods(Job& j, const std::filesystem::path& root, const std::filesystem::path& dir, const std::string& map, bool others);
    Good& object(const std::string& sco);
    u64 stop(); // a post that says where a bus stops
    u64 tree(double height, double aspect, bool needles);
    u64 floor(Good& g); // a crossing no street reaches: its shape to drive on; 0 without one
    u64 crossing(const ets2::Crossing& x, const Mesh* own); // a prefab of its own for each
    [[nodiscard]] std::string models_sii() const;
    [[nodiscard]] std::string prefabs_sii() const;
    [[nodiscard]] bool wrote() const { return wrote_; }

private:
    std::string next_name(char kind);
    void save(const std::string& name, Mesh m, Solid solid);
    std::string texture(const std::filesystem::path& o3d, const std::string& name, bool& alpha);
    Job& job_;
    std::filesystem::path root_, dir_;
    std::string map_;
    bool others_, wrote_ = false;
    std::map<std::string, Good> made_;
    std::map<std::string, std::string> pictures_;
    std::map<std::string, u64> trees_;
    std::vector<std::string> models_, prefabs_;
    int n_ = 0;
    u64 stop_ = 0;
};

} // namespace omsi::ets2
