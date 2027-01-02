#pragma once
// Driving: the bus, the traffic and the people of the simulation (oo_vehicle.h), stepped on a thread of their own while
// the picture before is drawn, and shown as actors of the engine. Whatever does the simulating is behind this class.
#include "drive/world.hpp"
#include "engine/engine.hpp"
#include "engine/plan.hpp"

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
    void look_side(int way);  // -1 left, 1 right, as long as it is not 0
    void look_ahead();       // the camera as it was before it was turned
    struct Sight {           // how the camera behaves
        float wide = 1, speed = 1; // the driver's angle of view over the bus's own; how far it turns with a finger
        bool home = true;          // inside, it looks ahead again by itself when nobody holds it
    };
    void sight(const Sight& s) { sight_ = s; }
    void bump(bool on) { bump_ = on; } // whether the bus and the cars run into each other
    // what this bus has, once it drives: "" else
    bool has_key(const std::string& action);
    std::vector<std::string> keys(), signs(), paints(std::string& now);
    bool sign(int i, const std::string& line);
    bool paint(const std::string& name);
    void repair();
    void set_paused(bool p); // (silent too)
    // where it starts, or is taken to: an entry point of the map (by its number), or the beginning of a trip of the plan
    bool go_entry(int i);
    void go_at(float x, float y);
    bool go_trip(const Plan& plan, int i, bool travel, int departure = -1); // travel: taken to its first stop; i < 0: no trip any more
    const Route* route() const { return route_ ? &*route_ : nullptr; }
    void set_sky(bool on) { sky_ = on; } // whether the light goes with the hour
    void set_date(int y, int m, int d); // (for the scripts of the bus and the map)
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
        int next = -1; // of the trip's stops; the trip is done when it is past the last one
        float late = 0; // seconds after the timetable
        bool timed = false;
        float off_m = 0, done_m = 0; // from the trip's way, and how much of it is driven
        // of its switches: indicators -1 left, 1 right, 2 both; 'D', 'N', 'R' or 0 when it does not say
        int blink = 0;
        char gear = 0;
        bool hand_brake = false, dipped = false, high = false, side = false, cabin = false;
        std::uint32_t doors = 0; // a bit each
    };
    Report report() const { return r_; }
    std::vector<float> round(float reach) const; // the cars near the bus: x, y each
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
        int scripts = -1;        // where the pictures its script draws begin in `texts` (-1: it draws none)
        std::set<int> drawn;     // which of them it shows
        std::uint64_t used = 0;
        bool asked = false;
    };
    struct Signs { // what one vehicle shows now of its texts, its script's pictures and its variables
        std::vector<Texture*> texts;
        std::vector<std::string> now;
        std::vector<float> vals;
        int place = -1; // whose pictures on the card it uses
        bool whole = true;
    };
    struct Shown {
        Signs signs;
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
    void read_switches();
    std::vector<std::string> signs_now();
    void travel(V3 to, float heading, bool exact, bool known = true);
    void follow();
    template <class Str, class Var, class Pic> void write_signs(const Look& l, Signs& s, bool words, Str&& str, Var&& var, Pic&& pic);
    void feed_lights();
    void clear_way(); // the cars standing where the bus was just put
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
    bool start_known_ = false, start_exact_ = false; // whether it is known which way it faces there; exactly there, or on the lane beside
    std::optional<Route> route_;
    const Plan* plan_ = nullptr; // while the trip's way is waited for
    int trip_ = -1, next_ = 0, departure_ = -1;
    int date_[3] = {0, 0, 0};
    bool date_due_ = false;
    void show_lamps();
    std::vector<float> lamps_f_;
    bool trip_travel_ = false, been_ = false;
    float along_ = 0;
    float start_heading_ = 0;
    double waited_ = 0;

    std::shared_ptr<Look> mine_;
    Signs my_signs_;
    std::set<int> places_; // taken by the cars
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
    Sight sight_;
    bool sky_ = true, bump_ = true, clear_due_ = false;
    float let_go_ = 0, zoom_ = 1;
    int want_cars_ = 12;
    bool want_people_ = true, paused_ = false, hushed_ = false;
    std::atomic<float> step_ms_{0};
    Report r_;
    // the camera: 0 the driver's, 1 round the bus, 2 a passenger's
    int view_ = 1, which_ = 0;
    float look_way_ = 0, look_left_ = 0; // turning by a button, and for how long at least
    bool look_held_ = false;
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
