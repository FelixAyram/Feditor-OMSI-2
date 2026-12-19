#pragma once

// Google 3D (the photogrammetry mesh of Google Earth's 3D mode) around a lat/lon: buildings, trees and ground with
// their photo texture, downloaded on a worker thread. Uses the same keyless "rocktree" endpoints as the public
// Google Earth reverse-engineering projects on GitHub (kh.google.com/rt/earth); Google can change or block them.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace omsi::app::earth3d {

// One octree node's mesh, positions already in WGS84 (lat, lon in degrees, height in metres over the ellipsoid).
struct NodeMesh {
    std::string path;                 // octree path ("30210...")
    std::vector<double> llh;          // lat, lon, h per vertex
    std::vector<float> uv;            // u, v per vertex
    std::vector<std::uint32_t> tris;  // triangle list
    std::filesystem::path texture;    // .jpg on disk
};

struct Request {
    double lat = 0.0, lon = 0.0;
    double radius_m = 200.0; // nodes whose box reaches this far from the point
    int level = 19;          // octree depth wanted (deeper = finer; 18 ~ 75 m nodes, 20 ~ 20 m)
};

class Loader {
public:
    Loader() = default;
    ~Loader();
    Loader(const Loader&) = delete;
    Loader& operator=(const Loader&) = delete;

    void request(const Request& r);           // cancels the one running
    [[nodiscard]] bool take(std::vector<NodeMesh>& out); // meshes finished since the last take
    [[nodiscard]] bool busy() const { return busy_.load(); }
    [[nodiscard]] std::string status() const;
    void cancel() { ++gen_; }

private:
    void run(Request r, unsigned gen);
    void set_status(const std::string& s);
    std::thread th_;
    std::atomic<unsigned> gen_{0};
    std::atomic<bool> busy_{false};
    mutable std::mutex mu_;
    std::vector<NodeMesh> ready_;
    std::string status_;
};

// WGS84 earth-centred coordinates to latitude, longitude (degrees) and ellipsoid height (metres).
void ecef_to_llh(double x, double y, double z, double& lat, double& lon, double& h);

} // namespace omsi::app::earth3d
