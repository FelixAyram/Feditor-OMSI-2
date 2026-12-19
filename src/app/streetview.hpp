#pragma once

// Street View background: finds the panorama nearest to a lat/lon and stitches its tiles into one
// equirectangular image on disk (worker thread). Uses the same keyless endpoints as the public Street View
// downloaders on GitHub; Google can change or block them at any time.

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace omsi::app::streetview {

struct Pano {
    std::string id;
    double lat = 0.0, lon = 0.0;
    double heading_deg = 0.0; // compass heading of the image centre column
    std::filesystem::path image; // stitched equirectangular .bmp
    int width = 0, height = 0;   // useful part of the image (older panos have black padding at the right/bottom)
    int image_w = 0, image_h = 0;
    // neighbouring panoramas (the arrows): the nearest one per direction, 3-40 m away
    struct Link {
        double lat = 0.0, lon = 0.0, bearing_deg = 0.0, dist_m = 0.0;
    };
    std::vector<Link> links;
};

class Loader {
public:
    ~Loader();
    // Starts a lookup near lat/lon (radius in metres); an older request still running is dropped when it ends.
    void request(double lat, double lon, int radius_m = 50);
    [[nodiscard]] bool busy() const { return busy_.load(); }
    // A finished panorama (once), or nothing.
    [[nodiscard]] bool take(Pano& out);
    [[nodiscard]] std::string status() const;

private:
    void run(double lat, double lon, int radius_m, unsigned gen);
    std::thread th_;
    std::atomic<bool> busy_{false};
    std::atomic<unsigned> gen_{0};
    mutable std::mutex mu_;
    bool ready_ = false;
    Pano pano_;
    std::string status_;
};

// Street View coverage (Google's blue lines) of the 3x3 web-mercator tiles around a lat/lon, as one PNG with alpha.
struct Coverage {
    std::filesystem::path image;
    int z = 17, x0 = 0, y0 = 0, n = 3; // top-left tile and tiles per side
};
class CoverageLoader {
public:
    ~CoverageLoader();
    void request(double lat, double lon);
    [[nodiscard]] bool busy() const { return busy_.load(); }
    [[nodiscard]] bool take(Coverage& out);

private:
    std::thread th_;
    std::atomic<bool> busy_{false};
    std::mutex mu_;
    bool ready_ = false;
    Coverage cov_;
};
// web mercator tile coordinates (fractional) <-> lat/lon
void tile_from_latlon(double lat, double lon, int z, double& tx, double& ty);
void latlon_from_tile(double tx, double ty, int z, double& lat, double& lon);

// Opens Google Maps Street View in the default browser at lat/lon looking along heading (degrees, 0 = north).
void open_in_browser(double lat, double lon, double heading_deg, double pitch_deg);

} // namespace omsi::app::streetview
