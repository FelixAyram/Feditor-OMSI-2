#pragma once
// Marks painted on the ground and the faces of signs: each a picture with see-through edges on a plane.
#include <filesystem>
#include <string>

namespace omsi::routegen {
enum Mark : int {
    mark_text, // capitals and numbers, "/" begins a line; < ^ > are arrows
    mark_limit, // a number in its ring
    mark_ahead,
    mark_left,
    mark_right,
    mark_ahead_left,
    mark_ahead_right,
    mark_triangle, // before a hump
    mark_hatch,    // where nobody drives
    mark_count,
    board_limit = 20, // a red ring
    board_plate,      // the limit as North America has it
    board_keep_left,
    board_keep_right,
    board_hump,
    board_people,
    board_give_way,
    board_stop,
    board_no_entry,
    board_places, // where it goes: a green plate with text
    board_last,
    rail_panel = 40,
    board_walk = 50,      // people cross here: a blue square, its white triangle
    board_walk_diamond,   // the same as the Americas and Oceania have it, yellow on its point
    board_walk_house,     // as Japan and Korea have it
    board_way_up,         // a street of one way begins: blue, its arrow ahead
    board_way_disc,       // the same in Brazil: a red ring
    board_way_across,     // its arrow along the street that is crossed: black, text on the arrow; "<" first: to the left
    board_way_across_white,
    board_ring,           // a roundabout, anticlockwise
    board_no_entry_plate, // as North America has it, with its words
    board_no_entry_arrow, // as Brazil has it
    board_stop_point,     // Japan's: red, on its point
    board_give_yellow,    // give way, yellow inside
    board_keep_plate,     // North America's keep right
    board_chevrons        // round a roundabout's island: to the right; text: K white on black, B on blue, R red on white
};
struct Image;
// The same picture straight into an image, over what it has there. wide, tall: its size in metres; mirror: left and right changed.
bool paint_board(Image& im, int x, int y, int w, int h, int what, const std::string& text, double wide, double tall, bool mirror = false);
// a .tga of it; back: its outline alone, grey. False when it cannot be written.
bool write_mark(const std::filesystem::path& file, int what, const std::string& text, double wide, double tall, bool back = false);
// "" when nothing in it can be drawn; the file name a mark goes by
[[nodiscard]] std::string mark_file(int what, const std::string& text, double wide, double tall);
// a flat object with that mark, read by who drives towards +y
bool write_mark_sco(const std::filesystem::path& dir, const std::string& stem, int what, const std::string& text, double wide, double tall);
} // namespace omsi::routegen
