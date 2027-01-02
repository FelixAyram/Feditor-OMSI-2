#pragma once
// Models of both games: the game's .pmd/.pmg with its .mat and .tobj, and its .ppd crossings, read; its conversion tools' text
// files (.pim, .pit, .pic) written; OMSI's .o3d read and, through Feditor's own writer, written.

#include "ets2/archive.hpp"

#include <filesystem>

namespace omsi::ets2 {

struct Mesh { // in the game's axes: x right, y up, z backwards; metres
    struct Point {
        float p[3]{}, n[3]{}, uv[2]{};
    };
    struct Face {
        u32 a = 0, b = 0, c = 0;
        int mat = 0;
    };
    struct Mat {
        std::string texture; // of the game: the picture's path in its files; of OMSI: its file name
        bool alpha = false;
        float rgb[3]{1, 1, 1};
    };
    std::vector<Point> points; // (its faces are clockwise as seen from outside)
    std::vector<Face> faces;
    std::vector<Mat> mats;
    V3 lo, hi;
    void measure();
};

// Only how big it is (of a model of the game's own, which is not copied)
[[nodiscard]] bool read_size(Files& f, const std::string& pmd, V3& lo, V3& hi);
[[nodiscard]] bool read_model(Files& f, const std::string& pmd, u64 look, Mesh& out);

// The picture a .tobj leads to, as a .dds (or whatever file it is) with its ending. Empty where it cannot be taken.
struct Picture {
    std::string bytes, ending;
    bool game = false;
};
[[nodiscard]] Picture read_picture(Files& f, const std::string& tobj);

struct Crossing { // a .ppd
    struct Arm {
        V3 pos, dir;
    };
    struct Curve {
        V3 a, b;
        Quat ra, rb;
        double length = 0;
        int light = -1;               // the id of its Light
        int from = -1, to = -1;       // (to write one) the arms it starts and ends at
        int blinker = 0;              // (to write one) 8 right, 16 left
        std::vector<int> next, prev;
    };
    struct Light {
        V3 pos;
        Quat rot;
        u32 type = 0, id = 0;
        double times[4]{}; // seconds: green, amber, red, red and amber
        double offset = 0;
    };
    std::vector<Arm> arms;
    std::vector<Curve> curves;
    std::vector<Light> lights;
};
[[nodiscard]] bool read_crossing(const std::string& ppd, Crossing& out);

[[nodiscard]] bool read_o3d(const std::filesystem::path& p, Mesh& out, bool& locked);
[[nodiscard]] bool write_o3d(const std::filesystem::path& p, const Mesh& m); // textures: file names

// .pim, .pit and .pic beside each other. Each material's texture: path of a .tobj without its ending.
enum class Solid { No, Box, Floor }; // Floor: one drives on it
inline constexpr std::size_t kMostSlabs = 600;
[[nodiscard]] bool write_mid(const std::filesystem::path& stem, const Mesh& m, Solid solid);

// The .pip beside them: where streets join it, its lanes, lights and where they meet.
[[nodiscard]] bool write_crossing(const std::filesystem::path& stem, const Crossing& x);

// What stands for a model that is not copied: a grey box, and plain asphalt where a crossing's lanes go
[[nodiscard]] Mesh box_mesh(const V3& lo, const V3& hi);
[[nodiscard]] Mesh asphalt_mesh(const Crossing& x);

} // namespace omsi::ets2
