#pragma once
// Google 3D of the tile to disk: .obj + .mtl + the .jpg photos, from the parts already in the scene (nothing is
// downloaded). Google's imagery and 3D belong to Google: personal / educational reference only, not for published maps.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace omsi::app::earth3d {

// One part as shown: metres from the anchor (x east, y north, z up over the reference height), v down as Direct3D.
struct ExportPart {
    std::vector<float> xyz, uv;
    std::vector<std::uint32_t> tris;
    std::filesystem::path texture;
};

struct ExportJob {
    std::vector<std::shared_ptr<const ExportPart>> parts;
    std::filesystem::path folder;
    std::string name;             // file name without extension (export_name)
    double rot_deg = 0.0;         // about the anchor
    double dx = 0.0, dy = 0.0;    // manual shift
    double dz = 0.0;              // reference height + offsets: z comes out as the map's height
    double anchor_x = 0.0, anchor_y = 0.0, lat = 0.0, lon = 0.0; // only written down in the header
};

struct ExportState {
    enum class Kind { Idle, Running, Done, Cancelled, Failed };
    Kind kind = Kind::Idle;
    float progress = 0.f;
    std::size_t parts = 0, no_photo = 0; // no_photo: parts whose .jpg was gone from the cache
    std::filesystem::path folder;
    std::string detail; // Failed: the file or the system's message
};

class Exporter {
public:
    Exporter() = default;
    ~Exporter();
    Exporter(const Exporter&) = delete;
    Exporter& operator=(const Exporter&) = delete;
    bool start(ExportJob job); // false = one is running
    void cancel() { stop_ = true; }
    [[nodiscard]] ExportState state() const;

private:
    void run(const ExportJob& job);
    std::thread th_;
    std::atomic<bool> stop_{false};
    mutable std::mutex mu_;
    ExportState st_;
};

// Plain ASCII from a folder name (the .obj names its .mtl and photos: many programs fail with spaces or accents).
[[nodiscard]] std::string export_name(const std::string& map_folder);
[[nodiscard]] bool export_exists(const std::filesystem::path& folder, const std::string& name, std::size_t parts);
[[nodiscard]] bool path_inside(const std::filesystem::path& p, const std::filesystem::path& dir);
// The Windows folder dialog, opened in Documents\Feditor Google 3D (removed again when it stays empty).
[[nodiscard]] std::optional<std::filesystem::path> pick_export_folder(void* owner_hwnd);

// The star is asked for once ever on this PC, at the first export.
[[nodiscard]] bool star_asked();
void set_star_asked();

// Stars of the project from GitHub's public API, on a worker. Only a GET: no token, no user data.
class StarCount {
public:
    // above >= 0: when the answer is not higher (or there is none) it is read once more 5 s later.
    void start(int above = -1);
    [[nodiscard]] bool busy() const { return s_ && s_->busy; }
    [[nodiscard]] int value() const { return s_ ? s_->value.load() : -1; } // -1 = unknown

private:
    struct S {
        std::atomic<bool> busy{true};
        std::atomic<int> value{-1};
    };
    std::shared_ptr<S> s_; // (shared with the worker: nobody waits for the network when the editor closes)
};

} // namespace omsi::app::earth3d
