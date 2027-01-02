#pragma once
// The scripts (.osc) of the map's objects - traffic lights, clocks, signs, barriers - run by the PC editor's own machine
// on a thread of their own; the picture takes the last thing they showed.
#include "engine/renderer.hpp"

#include "omsi/map_scenery_script.hpp"
#include "omsi/model/mesh_animator.hpp"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace feditor {
class Scripts {
public:
    Scripts(Textures& tex, fs::path omsi);
    ~Scripts();
    void tiles(std::vector<std::shared_ptr<TileBuild>> t);   // those on the screen, when they change
    void step(const V3& eye, float hour, bool night);                    // once a picture: they go on only while somebody looks
    std::shared_ptr<const LiveMap> live() const;
    struct Light {
        std::int64_t object;
        std::int32_t light, phase;
    };
    std::shared_ptr<const std::vector<Light>> lights() const; // what each traffic light of the map shows
    std::shared_ptr<const std::vector<Lamp>> lit() const; // the lamps of the map that are on, near the eye
    void date(int y, int m, int d, int of_year);
    struct Count {
        int objects = 0, scripts = 0, seen = 0;
        float ms = 0;
    };
    Count count() const;

private:
    struct Moves { // an object with [newanim]
        omsi::model_cfg::ModelCfgDocument how;
        omsi::model_cfg::MeshAnimator now;
        std::uint64_t used = 0;
    };
    void run();
    void turn(float dt, const V3& eye);
    void show(const om::MapObjectInst& o, const Model& m, float dt, Live& l);
    Texture* words(const omsi::sco::ScoTextTexture& how, const std::string& s);
    Texture* file(const fs::path& owner, const std::string& name, bool alpha);
    Textures& tex_;
    fs::path omsi_;
    omsi::map_script::MapSceneryScriptHost host_;
    std::vector<om::MapObjectInst> all_;
    std::vector<std::shared_ptr<Model>> models_;
    std::map<std::int32_t, std::unique_ptr<Moves>> moves_;
    std::unordered_map<std::int32_t, std::vector<std::string>> written_;
    std::unordered_map<std::string, Texture*> made_;
    std::uint64_t n_ = 0;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool stop_ = false, fresh_ = false, wanted_ = false;
    std::vector<std::shared_ptr<TileBuild>> tiles_;
    V3 eye_;
    float hour_ = -1;
    std::atomic<bool> night_{false};
    std::shared_ptr<const LiveMap> live_;
    std::shared_ptr<const std::vector<Light>> lights_;
    std::vector<Lamp> lamps_;
    std::shared_ptr<const std::vector<Lamp>> lit_;
    int date_[4] = {0, 0, 0, 0};
    Count count_;
    std::thread t_;
};
} // namespace feditor
