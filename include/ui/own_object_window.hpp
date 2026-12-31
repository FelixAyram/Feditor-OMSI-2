#pragma once
// «Crear un objeto con tus fotos»: a building or a panel the size the user says, with their own pictures on it, written
// as .sco + .o3d under Sceneryobjects\Feditor_propios. The pictures are the user's files: nothing is downloaded.
#include <filesystem>
#include <string>

namespace omsi::ui::own_object {

struct Spec {
    std::string name;
    int shape = 0;                      // 0 a building, 1 a panel on two posts, 2 a panel without posts
    float w = 10.f, d = 8.f, h = 7.f;   // width of the front, depth, height of the walls (m)
    int roof = 1;                       // 0 flat, 1 two slopes
    float roof_h = 2.5f;
    std::filesystem::path front, back, sides, top; // pictures; empty: the front's (the roof: plain tiles)
};
// The .sco written, or empty with what went wrong in `why`.
std::filesystem::path write(const std::filesystem::path& omsi_root, const Spec& s, std::string& why);

bool& window_open();
// True once when the object is ready to be put on the map (`sco`).
bool draw(const std::filesystem::path& omsi_root, std::filesystem::path& sco);

} // namespace omsi::ui::own_object
