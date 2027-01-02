#pragma once

#include <algorithm>
#include <cmath>

// How long a map takes to make, said before it begins: what has to come down at the speed this internet connection gave,
// what has to be worked out, and what has to be written at the speed of the disk the game is on.
namespace omsi {

struct GenWork {
    int tiles = 0, crossings = 0;
    int photos = 0;     // aerials that are not on this disk yet
    bool data = true;   // the streets and the heights are still to come down
};

struct GenSpeed {
    double net = 0;     // bytes a second (0: not measured yet)
    double disk = 0;    // bytes a second written (0: not measured yet)
    double file_ms = 0; // to open, write and close a small file
    int cores = 8;
    double learned = 1; // how much longer than said the last maps took on this PC
};

struct GenTime {
    double net = 0, work = 0, disk = 0; // seconds
    [[nodiscard]] double total() const { return net + work + disk; }
};

// (measured on ten maps of 180 to 1080 crossings, on 8 cores: 6 s and 0.155 s a crossing once the data is in)
[[nodiscard]] inline GenTime gen_time(const GenWork& w, const GenSpeed& s) {
    constexpr double kMb = 1048576.0;
    GenTime t;
    if (w.tiles <= 0) return t;
    const double net = s.net > 0 ? s.net : 2.5 * kMb, disk = s.disk > 0 ? s.disk : 120 * kMb, file = s.file_ms > 0 ? s.file_ms : 2.0;
    const double bytes = w.photos * 1.1 * kMb + (w.data ? w.tiles * 0.25 * kMb + 3 * kMb : 0.0);
    t.net = bytes / net + (w.data ? 6.0 : 1.0); // (the servers of the streets take their time, however fast the line is)
    t.work = (6.0 + 0.155 * w.crossings + 0.05 * w.tiles) * 8.0 / (std::clamp)(s.cores, 2, 24);
    t.disk = (w.tiles * 3.0 + w.crossings * 0.12) * kMb / disk + (w.tiles * 8.0 + w.crossings * 3.0) * file / 1000.0;
    const double k = (std::clamp)(s.learned, 0.3, 4.0);
    t.net *= k, t.work *= k, t.disk *= k;
    return t;
}

// What a line would take before its streets are known, from its length alone: the tiles a way 90 m wide goes over, and
// some nine crossings on each (33 to 119 tiles on four maps made: within a fifth of their tiles, a third of their crossings).
// km: the longest way there is of each line; more_km: its others, which share most of its tiles.
[[nodiscard]] inline GenWork rough_work(double km, double more_km, double lat, int most, bool photos) {
    GenWork w;
    if (km <= 0) return w;
    const double side = 0.6115 * (std::max)(0.2, std::cos(lat * 3.14159265358979 / 180)); // (a tile, in km)
    w.tiles = static_cast<int>(std::ceil((1.46 * km + 0.18 * more_km) / side));
    if (most > 0) w.tiles = (std::min)(w.tiles, most);
    w.crossings = static_cast<int>(w.tiles * 9.4);
    w.photos = photos ? w.tiles : 0;
    return w;
}

// The factor after a map that was said to take `said` seconds (with the old factor in it) and took `took`.
[[nodiscard]] inline double gen_learn(double learned, double said, double took) {
    if (said < 1 || took < 1) return learned;
    return (std::clamp)(learned * std::pow((std::clamp)(took / said, 0.2, 5.0), 0.6), 0.3, 4.0);
}

} // namespace omsi
