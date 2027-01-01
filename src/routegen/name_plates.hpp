#pragma once
// The plates with the streets' names at the corners, as each country has them: two blades on a post, a low one on two legs, one on a
// house's wall. The names in their own letters, all of a tile's on one sheet. Where they go is in route_signs.hpp (plan_corners).
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"

namespace omsi::routegen {

enum class Letters { plain, bold, din }; // Arial, the same bold, the letters of the German signs

// A line of text in a box of the image, its capitals as high as the box; narrower when it is too long, and then smaller. align: -1 left,
// 0 middle, 1 right. In any alphabet Windows has the letters of (cc: whose Chinese characters). False: it has not, nothing is drawn.
bool fit_text(Image& im, int x, int y, int w, int h, const std::string& utf8, Rgb ink, Letters face, int align = 0, const std::string& cc = {});
[[nodiscard]] double text_wide(const std::string& utf8, double tall, Letters face, const std::string& cc = {}); // of capitals so high; 0: no letters for it
[[nodiscard]] std::string capitals(const std::string& utf8, const std::string& cc = {});

struct PlateLook {
    enum How : signed char { post, low, wall } how = post; // (a wall where a house stands there, else a post)
    Rgb ground{0, 74, 150}, ink{240, 240, 236}, rim{-1, -1, -1}; // rim: a line round it (< 0: none)
    float tall = 0.24f, cap = 0.1f;       // the plate, its capitals, m
    float least = 0.6f, most = 1.15f;     // how wide it may be
    float top = 2.95f;                    // the post's end
    Letters face = Letters::bold;
    bool upper = false;                   // all in capitals
    bool across = false;                  // the blades on the post's top by their middles (else by one end)
    bool brief = false;                   // Street: St
    bool flow = false;                    // an arrow says which way the street is driven
    bool second = false;                  // name:en under it, where the name is not in Latin letters
    std::string cc;
};
[[nodiscard]] PlateLook plate_look(const std::string& cc, double lat, double lon);

// The name as it is on the plate: one line, or two (another language; a long one).
[[nodiscard]] std::vector<std::string> plate_lines(const Tags& t, const std::string& name, const PlateLook& l);

class PlateSheet {
public:
    explicit PlateSheet(PlateLook l) : look_(std::move(l)) {}
    // flow: the way it is driven as one reads it: 1 to the right, -1 to the left, 2 both, 0 nothing said. The plate's number.
    int add(const std::vector<std::string>& lines, int flow = 0);
    int add_way(bool left, const std::string& word, bool white); // the arrow of a street of one way, 0.9 x 0.3 m
    [[nodiscard]] double wide(int i) const { return cells_[static_cast<std::size_t>(i)].wide; }
    [[nodiscard]] double tall(int i) const { return cells_[static_cast<std::size_t>(i)].tall; }
    [[nodiscard]] bool empty() const { return cells_.empty(); }
    [[nodiscard]] const PlateLook& look() const { return look_; }
    bool draw(Image& im); // lays them out: from here on uv() is known
    struct Uv {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    };
    [[nodiscard]] Uv uv(int i) const;
    enum Plain { steel, back, dark, plains }; // plain colours: the post, a plate's back
    [[nodiscard]] Uv plain(Plain p) const;

private:
    struct Cell {
        std::vector<std::string> lines;
        int flow = 0;
        double wide = 0, tall = 0;
        int way = 0; // 1, 2: add_way, to the right, to the left
        bool white = false;
        int x = 0, y = 0, w = 0, h = 0;
    };
    PlateLook look_;
    std::vector<Cell> cells_;
    int w_ = 0, h_ = 0;
};

// The pieces of the plates' mesh (z up, one material).
struct PlateMesh {
    o3d::WritableMesh m;
    const PlateSheet* sheet = nullptr;
    void post(V2d p, double z0, double z1, double r = 0.032);
    // a plate with its middle at c, z, in the upright plane along d; seen from the side of right_of(d) it shows `front`, from the other one
    // `behind` (-1: its bare back)
    void plate(V2d c, double z, V2d d, int front, int behind);
};
// The object of it: with nothing left of it from `metres` on, and nothing to run into.
bool write_plates_sco(const std::filesystem::path& dir, const std::string& stem, const std::string& texture, o3d::WritableMesh m, double metres);

} // namespace omsi::routegen
