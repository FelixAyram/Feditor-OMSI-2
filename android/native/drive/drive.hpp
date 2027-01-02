#pragma once
// Driving: the bus, the traffic and the people of the simulation (oo_vehicle.h), stepped on a thread of their own while
// the picture before is drawn, and shown as actors of the engine. Whatever does the simulating is behind this class.
#include "drive/world.hpp"
#include "engine/engine.hpp"

#include "omsi/bus_types.hpp"

#include <atomic>
#include <set>

namespace feditor {
class Drive : public Fingers {
public:
    explicit Drive(Engine& e) : e_(e) {}
    ~Drive() override { stop(); }
    enum class State { off, roads, bus, driving, failed };
    bool start(const std::string& bus_file, const fs::path& map_dir, std::string& error);
    void stop();
    State state() const { return state_; }
    bool on() const { return state_ != State::off; }

    // from any thread
    void axes(float steer, float throttle, float brake) { steer_ = steer, throttle_ = throttle, brake_ = brake; }
    void key(const std::string& action, bool down);

    void camera(int step);   // 0: the next kind; else the next / the one before of this kind
    void set_paused(bool p); // (silent too)
    void set_hour(float h) { day_s_ = h * 3600.0; }
    void set_traffic(int cars, bool people) { want_cars_ = cars, want_people_ = people; }
    void put(float x, float y, float heading); // the bus, anywhere
    void back_on_road(); // put back on the nearest street
    void gl_lost();      // the models went with the card's memory
    struct Report {
        float kmh = 0, rpm = 0, throttle = 0, brake = 0;
        bool engine = false, power = false, starting = false, sound = false;
        int cars = 0, people = 0, riders = 0, getting_off = 0, lanes = 0, view = 0;
        float step_ms = 0, x = 0, y = 0, z = 0, heading = 0, hour = 0;
        std::string stop; // the nearest one ahead
        float stop_m = -1;
    };
    Report report() const { return r_; }
    bool touch(const Touch& t) override;
    void before_draw(float dt) override;

private:
    struct Look { // the shapes of one vehicle
        std::shared_ptr<Model> model;
        std::vector<float> radius;          // of each mesh, for leaving out what is too small to see
        std::vector<std::uint8_t> inside, outside;
        struct Words {
            omsi::sco::ScoTextTexture how;
            std::string field, now;
        };
        std::vector<Words> words;
        std::vector<Texture*> texts;
        std::uint64_t used = 0;
        bool asked = false;
    };
    struct Shown {
        std::shared_ptr<Look> look;
        Mat at;
        std::vector<Mat> meshes;
        std::vector<std::uint8_t> shown;
        int still = 0;
        std::uint64_t seen = 0;
    };
    struct Figure { // somebody in one of their poses
        std::shared_ptr<Model> model;
        std::uint64_t used = 0;
    };
    std::shared_ptr<Look> make_look(const std::vector<std::string>& meshes, const std::vector<std::string>& owner, const std::vector<std::string>& paint, bool mine);
    std::shared_ptr<Model> make_figure(int look, int pose);
    void gather_world();
    void feed(const TileWorld& w, bool& all);
    void feed_people();
    void obstacles();
    void show_bus();
    void show_traffic();
    void show_people(float dt);
    void place_camera(float dt);
    void settle(); // waits for the step under way
    void run(std::function<void()> f);
    static int32_t ground_bus(void* self, double x, double y, double* z);
    static int32_t ground_street(void* self, double x, double y, double* z);

    Engine& e_;
    State state_ = State::off;
    std::string file_, map_;
    // the thread of the steps
    std::thread worker_;
    std::mutex job_mu_;
    std::condition_variable job_cv_;
    std::function<void()> job_;
    bool busy_ = false, quit_ = false;
    std::atomic<bool> bus_ready_{false};

    OoBus* bus_ = nullptr;
    OoTraffic* traffic_ = nullptr;
    OoPeople* people_ = nullptr;
    std::thread people_making_;
    std::atomic<OoPeople*> people_made_{nullptr};
    bool people_asked_ = false, people_map_due_ = false;
    std::shared_ptr<const Tiles> world_ = std::make_shared<Tiles>(), step_world_ = world_;
    std::mutex made_mu_;
    std::vector<std::pair<TileKey, std::shared_ptr<const TileWorld>>> made_;
    std::map<TileKey, std::uint32_t> asked_;
    std::set<TileKey> fed_, half_fed_;
    V3 start_;
    float start_heading_ = 0;
    double waited_ = 0;

    std::shared_ptr<Look> mine_;
    std::vector<Mat> my_meshes_;
    std::vector<std::uint8_t> my_shown_;
    Mat body_ = DirectX::XMMatrixIdentity();
    omsi::bus::BusDocument doc_;
    std::map<std::uint64_t, Shown> cars_;
    std::mutex looks_mu_;
    std::map<std::string, std::shared_ptr<Look>> looks_;
    std::map<std::pair<int, int>, Figure> figures_;
    std::vector<OoPerson> persons_;
    std::uint64_t n_ = 0;
    std::vector<std::shared_ptr<Model>> old_; // to be taken off the card

    std::atomic<float> steer_{0}, throttle_{0}, brake_{0};
    std::mutex key_mu_;
    std::vector<std::pair<std::string, bool>> keys_;
    std::atomic<double> day_s_{36000.0};
    int want_cars_ = 12;
    bool want_people_ = true, paused_ = false, hushed_ = false;
    std::atomic<float> step_ms_{0};
    Report r_;
    // the camera: 0 the driver's, 1 round the bus, 2 a passenger's
    int view_ = 1, which_ = 0;
    float look_yaw_ = 0, look_pitch_ = 0, round_yaw_ = 25, round_tilt_ = 14, round_far_ = 17, height_ = 0;
    bool camera_new_ = true;
    V3 ride_up_{0, 0, 1};
    struct F {
        int id;
        float x, y;
    };
    std::vector<F> f_;
};
} // namespace feditor
