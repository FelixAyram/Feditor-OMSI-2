#pragma once

namespace omsi::routegen {
struct Options;
}

namespace omsi::ui {

// The two checkboxes of the generated houses (only the walls that show, and their roofs), with their tooltips.
// Nothing to choose without buildings: they are greyed out. True when something changed.
bool draw_house_options(routegen::Options& opt);

} // namespace omsi::ui
