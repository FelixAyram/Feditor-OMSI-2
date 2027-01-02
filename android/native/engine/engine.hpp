#pragma once
// The map on the screen: what is read and when, the camera and the fingers that move it. One thread draws (frame());
// the rest of the app speaks to it between two pictures.
#include "engine/scripts.hpp"
#include "engine/renderer.hpp"

#include <atomic>
#include <deque>
#include <set>

namespace feditor {
struct Touch {
    enum Action { down, move, up, cancel };
    Action action = down;
    int id = 0;
    float x = 0, y = 0;
    double t = 0; // seconds
};
// Who gets the fingers before the camera does (the editor, the driving)
struct Fingers {
    virtual ~Fingers() = default;
    virtual bool touch(const Touch&) { return false; } // true: mine, until this finger leaves
    virtual void tap(float, float) {}
    virtual void hold(float, float) {}
    virtual void before_draw(float) {}
};
struct Orbit { // the camera that looks at a point of the ground
    V3 at;
    float yaw = 20, tilt = 45, dist = 120;
};
class Engine {
public:
    Engine(fs::path cache_dir, int threads);
    ~Engine();
    bool open(const fs::path& omsi, const fs::path& global_cfg, std::string& error);
    void close();
    bool opened() const { return scene_ != nullptr; }
    Scene& scene() { return *scene_; }
    Renderer& renderer() { return *draw_; }
    Textures& textures() { return *tex_; }
    Jobs& jobs() { return *jobs_; }

    // the drawing thread, with its context current
    bool gl_start(std::string& error);
    void gl_stop();   // the context is still there
    void gl_lost();   // it is not
    void size(int w, int h) { draw_->size(w, h); }
    void frame(float dt, GLuint target);
    void touch(const Touch& t);

    void profile(int i);
    int profile() const { return prof_i_; }
    Profile& tuning() { return prof_; }
    void free_memory(bool all); // the system asks

    Scripts* scripts() { return scripts_.get(); } // (null: no map)
    float hour = -1;      // what the clocks of the map show; < 0: the phone's
    bool scripts_on = true;

    Camera camera;
    Orbit orbit;
    bool free_camera = false; // camera is set by somebody else (driving)
    V3 focus;                 // where tiles are wanted when free_camera
    std::vector<Lamp> lamps; // of the vehicles, as Renderer::lamps
    std::vector<Actor> actors;
    Fingers* fingers = nullptr;
    void look_at(const V3& p, float dist);
    Hit pick(float x, float y) { return draw_->pick(camera, prof_, actors, x, y); }
    enum class Thumb { wait, done, none };
    Thumb thumb(const std::string& file, int edge, std::vector<std::uint8_t>& rgba); // of a .sco or .sli; wait: ask again. Drawing thread
    bool on_ground(float x, float y, V3& p); // where that point of the screen meets the ground
    bool ready(); // nothing left to read for this view
    std::size_t memory_used() const;
    std::shared_ptr<TileBuild> built(TileKey k) const;

private:
    struct Sitter {
        std::string file;
        std::atomic<bool> read{false};
        std::shared_ptr<Model> model;
        Mat at = DirectX::XMMatrixIdentity();
        bool street = false;
        int tries = 0;
    };
    std::shared_ptr<Sitter> sitter_;
    void stream();
    void move_camera(float dt);
    std::unique_ptr<Jobs> jobs_;
    std::unique_ptr<Textures> tex_;
    std::unique_ptr<Renderer> draw_;
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Scripts> scripts_;
    bool tiles_new_ = false;
    Profile prof_ = k_profiles[1];
    int prof_i_ = 1;
    bool gl_ = false;
    std::mutex done_mu_;
    std::vector<std::shared_ptr<TileBuild>> done_;
    std::set<TileKey> asked_, empty_;
    std::uint64_t n_ = 0;
    // fingers of the camera
    struct F {
        int id;
        float x, y, x0, y0;
        double t0;
        bool moved;
        bool theirs;
    };
    std::vector<F> f_;
    V3 grab_;
    bool grabbed_ = false, held_ = false, many_ = false;
    float glide_x_ = 0, glide_y_ = 0;
    double now_ = 0;
};
} // namespace feditor
