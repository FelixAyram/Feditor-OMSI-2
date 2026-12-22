#pragma once

// Modern material maps out of the textures of a .sco / .sli: normal, height (bump / parallax), displacement, ambient
// occlusion, roughness, metalness, base colour (the shading taken out) and the packed ORM. Worked out on background
// threads into a temporary folder; nothing is written beside the game's textures until save().
//
// The names are the ones openOMSI looks for beside a texture (its docs/PBR.md): <texture>_nn (Direct3D green),
// _rr, _mm, _aa, _orm. Height, displacement and base colour (_height, _disp, _albedo) are for Blender and other
// programs: openOMSI does not read them. Omsi.exe ignores all of them.

#include <array>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace omsi::material {

enum Map { kNormal, kHeight, kDisplacement, kOcclusion, kRoughness, kMetallic, kAlbedo, kOrm, kMapCount };
[[nodiscard]] const char* map_suffix(int m); // "_nn"...

struct Params {
    float relief = 3.f;     // 0..7
    float roughness = 0.8f; // 0..1, the middle of the map
    float metal = 0.f;      // 0..1
    float occlusion = 0.6f; // 0..1
    bool invert = false;    // dark stands out
};
// A first guess from the texture's name (glass, metal, asphalt, brick...).
[[nodiscard]] Params guess(const std::filesystem::path& texture);

struct Item {
    std::filesystem::path texture;
    Params prm;
    bool on = true;
    // results
    bool done = false, failed = false;
    std::array<std::filesystem::path, kMapCount> temp{};
};

class PbrJob {
public:
    ~PbrJob();
    // Works the items out (maps: which ones). Any earlier result not saved is thrown away.
    void start(std::vector<Item> items, std::array<bool, kMapCount> maps, const std::filesystem::path& temp_dir);
    void cancel();
    [[nodiscard]] bool running() const { return running_; }
    [[nodiscard]] float progress() const { return total_ ? static_cast<float>(done_) / static_cast<float>(total_) : 0.f; }
    [[nodiscard]] std::vector<Item> items() const;
    // Finished and not saved or thrown away yet.
    [[nodiscard]] bool pending() const { return pending_ && !running_; }
    [[nodiscard]] int file_count() const;
    // Files save() would replace (dir empty: beside each texture).
    [[nodiscard]] int existing(const std::filesystem::path& dir) const;
    // Copies the maps beside their textures (or into dir). Returns the files written; failed: the rest.
    int save(const std::filesystem::path& dir, bool replace, int& failed);
    void discard();

private:
    std::thread th_;
    std::atomic<bool> running_{false}, stop_{false}, pending_{false};
    std::atomic<int> done_{0}, total_{0};
    mutable std::mutex mu_;
    std::vector<Item> items_;
    std::filesystem::path tmp_;
};

} // namespace omsi::material
