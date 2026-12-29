#pragma once
#include <filesystem>

namespace omsi::routegen {
struct Options;
}
namespace omsi::ui {
// Which objects the generator uses: the usual ones or one of the user's lists, with the window to make them. True when changed.
bool draw_object_list(routegen::Options& opt, const std::filesystem::path& omsi_root);
}
