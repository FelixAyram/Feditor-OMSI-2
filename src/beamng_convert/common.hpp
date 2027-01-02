#pragma once
// What both directions of the BeamNG conversion use: pictures, the .zip, .dae files, vectors and lines.
// Both games have x to the east, y to the north and z up, in metres: nothing is ever turned over between them.
#include "beamng/bng_level.hpp"
#include "omsi/beamng_map.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace omsi::beamng_map {

inline constexpr double kPi = 3.14159265358979323846;

struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(const V3& a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double length(const V3& a);
double flat(const V3& a, const V3& b);
double heading(const V3& a, const V3& b); // degrees, clockwise from north
double wrap(double deg);                  // -180..180

std::string lower(std::string s);
std::string number(double v, int decimals = 4); // never in another country's commas
bool has_any(const std::string& lower_text, std::initializer_list<const char*> words);

struct Stopped {}; // thrown when the user cancels

struct Report { // Progress from inside
    Progress& pr;
    std::map<std::array<std::string, 3>, int> counted;
    void stage(const std::string& s, float f);
    void note(const std::string& s);
    void lost(const std::string& what, const std::string& name, const std::string& why, int n = 1);
    void part(float from, float to, std::size_t i, std::size_t n); // progress within a stage; throws Stopped
    void check() const {
        if (pr.cancel) throw Stopped{};
    }
    void finish(); // what was lost, into pr
};

// ---- pictures ----
struct Picture {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;
    [[nodiscard]] bool ok() const { return w > 0 && h > 0 && rgba.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4; }
    [[nodiscard]] bool clear() const; // something of it can be seen through
};
Picture plain(int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255, int grain = 0);
Picture read_picture(const std::filesystem::path& p);
Picture read_picture(const std::vector<std::uint8_t>& bytes, const std::string& name); // name: for its ending
Picture scaled(const Picture& p, int w, int h);
int power_of_two(int n, int most); // the nearest one, 4..most
Picture drawn_tree(bool fir); // for where a tree's own picture cannot go along
std::vector<std::uint8_t> png_bytes(const Picture& p);
bool write_dds(const std::filesystem::path& p, const Picture& pic); // DXT1, or DXT5 when it is clear; with its mipmaps
bool write_mask(const std::filesystem::path& p, int side, const std::vector<std::uint8_t>& a8_from_north);

// ---- models ----
struct Part { // what one material covers; its faces are seen from where their corners run against the clock
    std::string material;
    std::vector<std::array<float, 3>> v, n;
    std::vector<std::array<float, 2>> uv; // v downwards, as both games' textures have it
    std::vector<std::array<std::uint32_t, 3>> t;
};
std::string dae_text(const std::string& name, const std::vector<Part>& parts);

// ---- the .zip ----
class Zip {
public:
    explicit Zip(const std::filesystem::path& to); // throws std::runtime_error
    ~Zip();                                        // not finished: the file is removed
    void add(const std::string& name, const void* data, std::size_t size, bool pack = true);
    void add(const std::string& name, const std::string& text) { add(name, text.data(), text.size()); }
    void finish();
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

// ---- lines ----
struct Node { // of a road: its middle, how wide, and (mesh roads) how deep and which way is up
    V3 p;
    double w = 0, depth = 0;
    V3 up{0, 0, 1};
};
std::vector<Node> read_nodes(const bng::JsonValue& nodes, bool mesh_road);
// As the game bends a road through its nodes.
std::vector<Node> bend(const std::vector<Node>& in, bool loop, double step);

// Arcs and straights that follow a line, each leaving the way the one before came in.
struct Arc {
    V3 a;                 // where it starts
    double h = 0, l = 0, r = 0; // heading there (degrees), length, radius (0 straight, > 0 to the right)
    double s0 = 0, s1 = 0;      // of the line: metres along it where it starts and ends
};
std::vector<Arc> fit_arcs(const std::vector<V3>& line, double off, double longest);

[[nodiscard]] bool made_by_feditor(const std::filesystem::path& p);
const char* cannot_write();

} // namespace omsi::beamng_map
