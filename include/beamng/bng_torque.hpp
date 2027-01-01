#pragma once
// Levels of BeamNG's old format (until about 2018): the scene in <level>.mis, materials and forest kinds in *.cs
// (TorqueScript) and the trees in a *.forest. They are turned into the rows that the new format's reader takes.
#include "beamng/bng_level.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace bng {

class Vfs;

struct TorqueObject {
    std::string cls, name;
    JsonValue fields = JsonValue::make_object(); // every value as its text; a name given again and again becomes a list
    std::vector<TorqueObject> kids;
};
// Every "new / singleton / datablock Class(name) { ... };" of a script, outermost first. What it cannot follow is skipped.
std::vector<TorqueObject> parse_torque(std::string_view text);

// "rotation" of a script, "x y z degrees": Torque turns CLOCKWISE seen from the axis' tip, the other way than usual.
// (Real data: the slabs and pipes of a community level follow their own slope only like this.)
Mat3 mat3_from_torque_rotation(float ax, float ay, float az, float degrees);

// The .mis of a level's folder; empty when there is none.
std::string old_scene_file(const Vfs& vfs, const std::string& level_dir);
// Its objects as rows of an items.level.json.
std::vector<JsonValue> old_scene_rows(std::string_view text);
// The materials of a .cs as the object of a materials.json.
JsonValue old_materials(std::string_view text);
// art/forest/managedItemData.cs and the *.forest that the scene names.
void load_old_forest(const Vfs& vfs, Level& lvl);

} // namespace bng
