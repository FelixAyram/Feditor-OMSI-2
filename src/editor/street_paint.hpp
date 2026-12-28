#pragma once
// The street tools' own textures (f4c_*.tga), drawn once into a texture folder.
#include <filesystem>
#include <string>

namespace omsi::street {
enum Paint : int {
    paint_line,     // a broken white line, 6 m
    paint_kerb,     // yellow and grey blocks
    paint_bus,      // "SOLO BUS" every 24 m
    paint_bus_back, // the same for the lane that comes the other way
    paint_concrete,
    paint_brick,
    paint_tiles,
    paint_light, // a tunnel's lamps
    paint_rail,
    paint_truss,
    paint_white,
    paint_bump,
    paint_table,
    paint_slab,
    paint_colours, // bands: 0 grey steel, 1 dark, 2 wood, 3 white, 4 yellow, 5 blue, 6 red, 7 green
    paint_sign,    // 4 x 4 cells: the stop's sign, a plan, glass, seats...
    paint_barrier,
    paint_asphalt,
    paint_ramp, // where a kerb comes down: two plates with their relief, its foot at v 1
    paint_worn, // white paint, worn: with alpha
    paint_count
};
struct PaintFile {
    const char* name;
    bool alpha;
};
extern const PaintFile kPaint[paint_count];
bool write_paint(const std::filesystem::path& texture_dir); // those that are not there yet
[[nodiscard]] bool is_paint(const std::string& file);
} // namespace omsi::street
