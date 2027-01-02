#pragma once
// What the screens ask for, by name: App::cmd("open", "maps/Berlin") -> JSON. Without anything of Android, so that the
// tests can use it as the screens do. cmd() may take long (opening a map): the screens call it from a thread of theirs.
#include "engine/editor.hpp"
#include "engine/plan.hpp"
#include "vfs/vfs.hpp"
#ifdef FEDITOR_SIM
#include "drive/drive.hpp"
#endif

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>

namespace feditor {
class App {
public:
    App(fs::path files, fs::path cache, int threads);
    ~App();
    std::string cmd(const std::string& name, const std::string& arg);
    void touch(const Touch& t);

    // the drawing thread
    bool gl_start(std::string& error);
    void gl_stop();
    void lost(); // the card's memory is gone
    void size(int w, int h);
    void frame(float dt, GLuint target);
    bool busy(); // something moves, or is being read: worth drawing again
    // Commands that change the map or the card's memory are run by the drawing thread once it serves them (between two
    // pictures, or without any when there is no screen); before that, by whoever asks.
    void serve(bool on, std::function<void()> wake = {});
    void work();
    int fps_wanted() const { return want_fps_; }
    float pixels() const { return pixels_; } // share of the screen's pixels to draw
    Engine& engine() { return e_; }
    Editor& editor() { return ed_; }
#ifdef FEDITOR_SIM
    Drive& drive() { return drive_; }
#endif
    // driving, from any thread and without waiting: wheel -1 left .. 1 right, pedals 0..1; a button by its action
    void axes(float steer, float throttle, float brake);
    void key(const std::string& action, bool down);

    void published(vfs::Found f, double seconds); // the chosen folder has been read

private:
    std::string ask(const std::string& name, const std::string& arg); // by the drawing thread, if it serves
    std::string now(const std::string& name, const std::string& arg);
    std::string run(const std::string& name, const std::string& arg);
    std::string found() const;
    std::string maps() const;
    std::string state();
    std::string folder(const std::string& rel) const;
    std::string search(const std::string& kind, const std::string& words) const;
    std::string check(const std::string& map) const;
    std::string open(const std::string& map);
    std::string drive(const std::vector<std::string>& v);
    static std::string way(const Route* r);
    std::string buses() const;
    fs::path draft() const;
    struct Job {
        const std::string *name, *arg;
        std::string answer;
        bool done = false;
    };
    std::mutex mu_, touch_mu_, job_mu_;
    std::condition_variable job_cv_;
    std::vector<Job*> queue_;
    bool serving_ = false;
    std::function<void()> wake_;
    double awake_ = 0; // seconds still to draw at the full rate
    std::vector<Touch> touches_;
    fs::path files_;
    Engine e_;
    Editor ed_;
#ifdef FEDITOR_SIM
    Drive drive_{e_};
#endif
    std::unique_ptr<Plan> plan_;
    Plan& plan();
    bool drive_off() const {
#ifdef FEDITOR_SIM
        return drive_.state() == Drive::State::off;
#else
        return true;
#endif
    }
    std::uint64_t plan_edits_ = 0;
    std::atomic<int> want_fps_{30};
    std::string map_; // its folder's name
    vfs::Found found_;
    double scan_s_ = 0;
    bool have_ = false, draft_waits_ = false;
    std::uint64_t kept_ = 0; // edits already in the draft
    std::atomic<float> pixels_{0.8f};
    float ms_ = 0, fps_ = 0;
};
} // namespace feditor
