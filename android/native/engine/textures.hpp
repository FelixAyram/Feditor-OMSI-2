#pragma once
// The pictures on the graphics card: read, made smaller and compressed (ETC2) on the worker threads, kept on disk for the
// next time, and thrown out by age when they take more than their share of memory.
#include "engine/jobs.hpp"

#include <GLES3/gl3.h>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

namespace feditor {
struct Texture {
    enum class State { none, asked, ready, failed };
    std::string key;
    std::filesystem::path file, mask;
    bool alpha = false;
    State state = State::none;
    GLuint gl = 0;
    std::size_t bytes = 0;
    std::uint64_t used = 0;     // the last picture it was drawn in
    std::shared_ptr<std::vector<std::uint8_t>> own; // made by the app (texts): w*h*4, kept to come back to it
    int own_w = 0, own_h = 0;
};
class Textures {
public:
    Textures(Jobs& jobs, std::filesystem::path cache_dir) : jobs_(jobs), cache_(std::move(cache_dir)) {}
    void set_limits(int max_edge, std::size_t max_bytes) { max_edge_ = max_edge, max_bytes_ = max_bytes; }
    void set_aniso(float a) { aniso_ = a; } // (of what comes from now on)
    // From any thread. alpha: its transparency matters (else it is left out, and half the memory with it).
    // mask: a picture whose transparency takes the place of its own ([matl_transmap])
    Texture* get(const std::filesystem::path& file, bool alpha, const std::filesystem::path& mask = {});
    Texture* get_own(const std::string& key, std::shared_ptr<std::vector<std::uint8_t>> rgba, int w, int h);
    // A picture the app draws anew now and then, on the drawing thread. False: not now, try again with the next one.
    Texture* slot(const std::string& key);
    bool renew(Texture* t, std::vector<std::uint8_t> rgba, int w, int h);
    // On the drawing thread, once a picture: binds it, or the stand-in while it is not there. False: nothing to show yet.
    bool bind(Texture* t, float urgency = 1.f);
    void upload(std::size_t budget_bytes); // what the workers finished
    void begin_frame() { ++frame_; }
    void trim(std::size_t to_bytes); // oldest first, never one of the current picture
    void forget_gl(); // the context is gone with everything in it
    void release_all();
    std::size_t bytes() const { return bytes_; }
    std::size_t waiting();
    std::size_t count() const { return live_; }

private:
    struct Level {
        int w, h;
        std::vector<std::uint8_t> data;
    };
    struct Done {
        Texture* t;
        bool alpha;
        std::vector<Level> levels; // empty: could not be read
    };
    void ask(Texture* t, float urgency);
    void make(Texture* t, int edge);
    Jobs& jobs_;
    std::filesystem::path cache_;
    std::mutex mu_;
    std::unordered_map<std::string, std::unique_ptr<Texture>> all_;
    std::deque<Done> done_;
    std::size_t asked_ = 0;
    GLuint white_ = 0;
    std::uint64_t frame_ = 1;
    std::size_t bytes_ = 0, live_ = 0, max_bytes_ = 180u << 20;
    int max_edge_ = 256;
    float aniso_ = 1;
};
} // namespace feditor
