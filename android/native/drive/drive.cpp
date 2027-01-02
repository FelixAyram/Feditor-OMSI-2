#include "drive/drive.hpp"

#include "engine/words.hpp"
#include "gfx/common/texture_files.hpp"

#include "omsi/bus.hpp"
#include "omsi/logger.hpp"
#include "omsi/model_cfg.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <chrono>

namespace feditor {
namespace osco = omsi::sco;
namespace {
std::string folded(std::string s) {
    for (char& c : s) c = c == '\\' ? '/' : (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    return s;
}
template <class F> std::string text_of(F&& f) { // (the C functions write into a buffer and say how long it is)
    // (some say how much was written, not how much there is: full means there may be more)
    for (std::size_t room = 1024;; room *= 4) {
        std::string s(room, '\0');
        const std::size_t n = f(s.data(), s.size());
        if (n == SIZE_MAX) return {};
        if (n + 1 >= room && room < (1u << 22)) continue;
        s.resize(std::min(n, s.size()));
        while (!s.empty() && !s.back()) s.pop_back();
        return s;
    }
}
std::vector<std::string> lines_of(const std::string& s) {
    std::vector<std::string> v;
    std::stringstream in(s);
    for (std::string l; std::getline(in, l);) v.push_back(l);
    return v;
}
Mat mat_of(const float* f) {
    Mat m;
    std::memcpy(&m, f, sizeof(float) * 16);
    return m;
}
constexpr int k_script = 500; // the first number of a script's picture among a vehicle's texts
void log_line(std::int32_t level, const char* s) {
    if (level >= 2) omsi::log::error(s);
    else if (level == 1) omsi::log::warn(s);
    else omsi::log::info(s);
}
} // namespace

// ---- the thread of the steps ----
void Drive::run(std::function<void()> f) {
    {
        std::lock_guard lk(job_mu_);
        job_ = std::move(f), busy_ = true;
    }
    job_cv_.notify_all();
}
void Drive::settle() {
    std::unique_lock lk(job_mu_);
    job_cv_.wait(lk, [&] { return !busy_; });
}

bool Drive::start(const std::string& file, const fs::path& map_dir, std::string& error) {
    stop();
    if (!e_.opened()) return error = "no map", false;
    if (!oo_init(omsi::path_utf8(e_.scene().omsi()).c_str(), log_line)) return error = "simulation", false;
    file_ = file, map_ = omsi::path_utf8(map_dir);
    const auto doc = omsi::bus::load_bus(omsi::text_path(file));
    if (!doc) return error = "bus", false;
    doc_ = *doc;
    quit_ = busy_ = false;
    worker_ = std::thread([this] {
        for (;;) {
            std::function<void()> f;
            {
                std::unique_lock lk(job_mu_);
                job_cv_.wait(lk, [&] { return quit_ || job_; });
                if (!job_) return;
                f = std::move(job_), job_ = nullptr;
            }
            try {
                f();
            } catch (const std::exception& e) {
                omsi::log::error(std::string("driving: ") + e.what());
            }
            {
                std::lock_guard lk(job_mu_);
                busy_ = false;
            }
            job_cv_.notify_all();
        }
    });
    start_ = e_.orbit.at, start_heading_ = e_.orbit.yaw, start_known_ = start_exact_ = false;
    route_.reset(), plan_ = nullptr, trip_ = -1;
    state_ = State::roads, waited_ = 0, bus_ready_ = false, camera_new_ = true, paused_ = hushed_ = false;
    steer_ = 0, throttle_ = 0, brake_ = 0;
    r_ = {}, n_ = 0, view_ = 1, which_ = 0;
    e_.renderer().helpers = false;
    e_.focus = start_;
    e_.actors.clear();
    return true;
}
void Drive::stop() {
    if (state_ == State::off) return;
    settle();
    {
        std::lock_guard lk(job_mu_);
        quit_ = true;
    }
    job_cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    e_.jobs().wait(); // (looks and tiles being made speak to this)
    if (people_making_.joinable()) people_making_.join();
    if (auto* p = people_made_.exchange(nullptr)) people_ = p;
    if (bus_) oo_meet_traffic(bus_, nullptr, 0);
    if (traffic_) oo_people_leave_traffic(traffic_), oo_traffic_set_bus(traffic_, nullptr);
    if (people_) oo_people_destroy(people_);
    if (traffic_) oo_traffic_destroy(traffic_);
    if (bus_) oo_despawn(bus_);
    bus_ = nullptr, traffic_ = nullptr, people_ = nullptr, people_asked_ = false;
    gl_lost();
    world_ = step_world_ = std::make_shared<Tiles>();
    made_.clear(), asked_.clear(), fed_.clear(), half_fed_.clear(), persons_.clear(), keys_.clear(), f_.clear();
    e_.renderer().helpers = true;
    e_.lamps.clear();
    e_.hour = -1, e_.renderer().light = {};
    if (e_.free_camera) {
        const V3 p = origin_of(body_);
        e_.free_camera = false;
        if (state_ == State::driving) e_.look_at(p, 80);
    }
    route_.reset(), plan_ = nullptr;
    state_ = State::off;
}
void Drive::gl_lost() {
    settle();
    e_.jobs().wait();
    e_.actors.clear();
    const auto off = [&](std::shared_ptr<Model>& m) {
        if (m) e_.renderer().delete_model(*m);
        m = nullptr;
    };
    if (mine_) off(mine_->model);
    for (auto& [k, l] : looks_) off(l->model);
    for (auto& [k, f] : figures_) off(f.model);
    for (auto& m : old_) off(m);
    mine_ = nullptr, my_signs_ = {}, places_.clear(), looks_.clear(), cars_.clear(), figures_.clear(), old_.clear();
}
void Drive::key(const std::string& action, bool down) {
    std::lock_guard lk(key_mu_);
    if (keys_.size() < 64) keys_.emplace_back(action, down);
}
void Drive::set_paused(bool p) { paused_ = p, hushed_ = false; }

// ---- the ground ----
int32_t Drive::ground_bus(void* self, double x, double y, double* z) {
    // (under a bridge the street below counts: what is at the height of the bus's floor, on the plane it stands on)
    const auto& d = *static_cast<Drive*>(self);
    const auto& m = d.body_.m;
    double plane = m[3][2];
    if (std::fabs(m[2][2]) > 0.5f) plane = std::clamp(m[3][2] - (m[2][0] * (x - m[3][0]) + m[2][1] * (y - m[3][1])) / m[2][2], m[3][2] - 3.0, m[3][2] + 3.0);
    *z = 0;
    return ground(*d.step_world_, x, y, plane + 0.9, *z) ? 1 : 0;
}
int32_t Drive::ground_street(void* self, double x, double y, double* z) {
    const auto& t = *static_cast<Drive*>(self)->step_world_;
    *z = 0;
    return ground(t, x, y, street_top(t, x, y), *z) ? 1 : 0;
}

// The tiles on the screen, as the simulation wants them
void Drive::gather_world() {
    std::vector<std::pair<TileKey, std::shared_ptr<const TileWorld>>> fresh;
    {
        std::lock_guard lk(made_mu_);
        fresh.swap(made_);
    }
    const auto& shown = e_.renderer().tiles();
    bool gone = false;
    for (const auto& [k, w] : *world_) gone |= !shown.count(k);
    if (!fresh.empty() || gone) {
        auto n = std::make_shared<Tiles>();
        for (const auto& [k, w] : *world_)
            if (shown.count(k)) (*n)[k] = w;
        for (auto& [k, w] : fresh) (*n)[k] = w;
        world_ = std::move(n);
        people_map_due_ = true;
        for (auto it = asked_.begin(); it != asked_.end();) it = shown.count(it->first) ? std::next(it) : asked_.erase(it);
    }
    int most = 1;
    for (const auto& [k, g] : shown) {
        const auto it = asked_.find(k);
        if (it != asked_.end() && it->second == g.b->version) continue;
        asked_[k] = g.b->version;
        e_.jobs().add(0.1f, [this, k = k, b = g.b] {
            auto w = make_world(e_.scene(), *b);
            std::lock_guard lk(made_mu_);
            made_.emplace_back(k, std::move(w));
        });
        if (--most == 0) break;
    }
}
void Drive::feed(const TileWorld& w, bool& all) {
    std::map<std::int64_t, std::int32_t> program;
    for (const auto& l : w.lights) {
        const auto r = oo_traffic_light_program(traffic_, l.object, l.sco.c_str());
        if (r == -2) return void(all = false); // (its file is still being read)
        program[l.object] = r;
    }
    auto lanes = w.lanes;
    for (auto& l : lanes) {
        const auto it = program.find(l.light_object);
        if (l.light_object >= 0 && (it == program.end() || it->second < 0)) l.light_object = l.light_index = -1;
    }
    if (!lanes.empty()) oo_traffic_add_lanes(traffic_, lanes.data(), lanes.size(), w.points.data(), w.groups.data());
}
void Drive::feed_people() {
    std::vector<OoPeopleStop> stops;
    std::vector<OoPeopleObject> things;
    for (const auto& [k, w] : *world_)
        for (const auto& s : w->stops) {
            stops.push_back(s.s), stops.back().name = s.name.c_str();
            double z = 0;
            if (ground(*world_, s.s.x, s.s.y, s.s.z + 1.0, z) && s.s.z - z > 0.5 && s.s.z - z < 6.0) stops.back().z = z; // (a sign up on its pole)
            // (they get on where a bus going its way stands within two metres of the stop: one put on the pavement, or that
            //  faces the street, counts as in the lane beside it; and nobody on a phone stops to the metre)
            auto& q = stops.back();
            q.length = std::max(q.length, 25.f);
            const auto x = static_cast<float>(q.x), y = static_cast<float>(q.y);
            V3 at;
            float h = 0;
            if (!lane_along(*world_, x, y, 9.f, static_cast<float>(q.heading), at, h)) {
                if (!nearest_lane(*world_, x, y, 9.f, at, h)) continue;
                q.heading = h;
            }
            const double sx = std::cos(h * k_deg), sy = -std::sin(h * k_deg), off = (at.x - q.x) * sx + (at.y - q.y) * sy;
            if (std::fabs(off) > 1.2 && std::fabs(off) < 8.0) q.x += sx * off, q.y += sy * off;
        }
    for (const auto& [k, w] : *world_)
        for (const auto& o : w->things)
            if (std::any_of(stops.begin(), stops.end(), [&](const auto& s) { return std::hypot(s.x - o.o.x, s.y - o.o.y) < 30.0; })) things.push_back(o.o), things.back().sco = o.sco.c_str();
    oo_people_set_map(people_, stops.data(), stops.size(), things.data(), things.size());
    people_map_due_ = false;
}
void Drive::obstacles() {
    std::vector<OoBox> near;
    const V3 p = origin_of(body_);
    for (const auto& [k, w] : *world_)
        for (const auto& b : w->boxes)
            if (std::hypot(b.cx - p.x, b.cy - p.y) < 45.0 + std::max(b.half_x, b.half_y)) near.push_back(b);
    omsi::vehicle::Obb round;
    round.center = {p.x, p.y}, round.half = {11, 11}, round.z0 = p.z - 2, round.z1 = p.z + 5;
    std::vector<omsi::vehicle::Obb> parts;
    for (const auto& [k, w] : *world_)
        for (const auto& m : w->walls) m.parts_near(round, parts);
    for (const auto& b : parts) near.push_back({b.center.x, b.center.y, b.half.x, b.half.y, b.heading, b.z0, b.z1, b.id, 0.f, 0.f});
    oo_set_obstacles(bus_, near.data(), near.size());
}
void Drive::put(float x, float y, float h) {
    if (!bus_ || state_ != State::driving) return;
    settle();
    const V3 p = origin_of(body_);
    double z = p.z;
    (void)ground(*world_, x, y, p.z + 30.0, z);
    body_ = object_rotation(h, 0, 0);
    set_origin(body_, {x, y, static_cast<float>(z)});
    step_world_ = world_;
    oo_teleport(bus_, x, y, z, h);
    camera_new_ = clear_due_ = true;
}
void Drive::back_on_road() {
    if (!bus_ || state_ != State::driving) return;
    settle();
    const V3 p = origin_of(body_);
    V3 at;
    float h = 0;
    if (!nearest_lane(*world_, p.x, p.y, 300.f, at, h)) return;
    body_ = object_rotation(h, 0, 0);
    set_origin(body_, at);
    step_world_ = world_;
    oo_teleport(bus_, at.x, at.y, at.z, h);
    camera_new_ = clear_due_ = true;
}
void Drive::go_at(float x, float y) {
    if (state_ != State::off && state_ != State::bus) travel({x, y, 0}, e_.orbit.yaw, false, false);
}
void Drive::travel(V3 to, float h, bool exact, bool known) {
    settle();
    start_ = to, start_heading_ = h, start_known_ = known, start_exact_ = exact;
    state_ = State::roads, waited_ = 0;
    if (bus_) oo_tick(bus_, 0.001f, to.x + 2e5f, to.y, to.z, 0, 1, 0); // (heard from far away: nothing)
    e_.actors.clear(), e_.lamps.clear();
    e_.free_camera = false; // (meanwhile the place is seen from above)
    e_.look_at(to, 90);
    e_.orbit.yaw = h, e_.orbit.tilt = 40;
    e_.focus = to;
}
bool Drive::go_entry(int i) {
    const auto& g = e_.scene().global();
    if (state_ == State::off || state_ == State::bus || i < 0 || static_cast<std::size_t>(i) >= g.entrypoints.size()) return false;
    const auto& p = g.entrypoints[static_cast<std::size_t>(i)];
    travel(e_.scene().entry(static_cast<std::size_t>(i)), 2.f * std::atan2(p.rotation_quat.y, p.rotation_quat.w) / k_deg, true);
    return true;
}
bool Drive::go_trip(const Plan& plan, int i, bool go, int departure) {
    departure_ = departure;
    if (state_ == State::off) return false;
    route_.reset(), trip_ = i, trip_travel_ = go, r_.next = -1, r_.timed = false;
    plan_ = i < 0 ? nullptr : &plan;
    if (go && i >= 0 && state_ == State::roads) start_ = e_.orbit.at, waited_ = 0;
    return true;
}
// The trip: its way when the plan has it, and the next stop
void Drive::follow() {
    if (plan_ && state_ != State::bus) {
        if (auto r = plan_->route(trip_, departure_)) {
            plan_ = nullptr;
            route_ = std::move(*r), next_ = 0, along_ = 0, been_ = false;
            if (route_->way.size() > 1 && trip_travel_ && !route_->stops.empty()) {
                const auto& s = route_->stops[0];
                float at = 0, h = 0;
                V3 p = route_->way[0];
                for (std::size_t k = 1; k < route_->way.size(); ++k) { // (where the way passes the stop, and the way it goes)
                    const V3 d = route_->way[k] - route_->way[k - 1];
                    const float l = std::hypot(d.x, d.y);
                    h = std::atan2(d.x, d.y) / k_deg, p = route_->way[k - 1] + d * std::clamp((s.along - at) / std::max(0.1f, l), 0.f, 1.f);
                    if ((at += l) >= s.along) break;
                }
                travel(p, h, false);
            }
            if (bus_) {
                // the trip's name on the signs, if its depot file knows it
                const auto list = signs_now();
                const auto want = folded(route_->terminus);
                int best = -1;
                for (std::size_t k = 0; k < list.size() && !want.empty(); ++k) {
                    const auto have = folded(list[k]);
                    if (have == want) best = static_cast<int>(k);
                    else if (best < 0 && (have.find(want) != std::string::npos || (have.size() > 3 && want.find(have) != std::string::npos))) best = static_cast<int>(k);
                }
                if (best >= 0) (void)oo_bus_set_terminus(bus_, best, route_->line.c_str());
            }
        }
    }
    if (!route_ || state_ != State::driving || route_->way.size() < 2) return;
    const V3 b = origin_of(body_);
    float at = 0, best = 1e9f, where = along_;
    for (std::size_t k = 1; k < route_->way.size(); ++k) {
        const V3 &a = route_->way[k - 1], d = route_->way[k] - a;
        const float l = std::hypot(d.x, d.y), u = std::clamp(((b.x - a.x) * d.x + (b.y - a.y) * d.y) / std::max(0.01f, l * l), 0.f, 1.f), here = at + l * u;
        // (a way may pass the same street twice: what is far along from here counts as far off)
        const float off = std::hypot(a.x + d.x * u - b.x, a.y + d.y * u - b.y), g = off + std::max(0.f, std::fabs(here - along_) - 150.f) * 0.2f;
        if (g < best) best = g, where = here, r_.off_m = off;
        at += l;
    }
    along_ = where, r_.done_m = along_;
    const int n = static_cast<int>(route_->stops.size());
    while (next_ < n) {
        const auto& s = route_->stops[static_cast<std::size_t>(next_)];
        const float near = std::hypot(s.x - b.x, s.y - b.y);
        been_ |= near < 30.f && std::fabs(r_.kmh) < 2.f;
        if (!(along_ > s.along + 25.f || (been_ && along_ > s.along + 8.f && std::fabs(r_.kmh) > 5.f) || (been_ && next_ + 1 == n))) break;
        ++next_, been_ = false;
    }
    r_.next = next_;
    if (next_ < n) {
        const auto& s = route_->stops[static_cast<std::size_t>(next_)];
        r_.stop = s.name, r_.stop_m = std::max(0.f, s.along - along_);
        if ((r_.timed = s.due >= 0)) r_.late = static_cast<float>(std::remainder(day_s_ + std::max(0.f, r_.stop_m - 15.f) / 9.0 - s.due * 60.0, 86400.0));
    } else r_.stop.clear(), r_.stop_m = -1;
}
std::vector<std::string> Drive::signs_now() {
    return lines_of(text_of([&](char* b, std::size_t c) { return oo_bus_termini(bus_, b, c); }));
}
std::vector<float> Drive::round(float reach) const {
    std::vector<float> v;
    const V3 p = origin_of(body_);
    for (const auto& [id, c] : cars_) {
        const V3 q = origin_of(c.at);
        if (c.look && std::hypot(q.x - p.x, q.y - p.y) < reach) v.push_back(q.x), v.push_back(q.y);
    }
    return v;
}
void Drive::set_date(int y, int m, int d) {
    static constexpr int before[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    m = std::clamp(m, 1, 12), d = std::clamp(d, 1, 31);
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    date_[0] = y, date_[1] = m, date_[2] = d, date_due_ = true;
    if (e_.scripts()) e_.scripts()->date(y, m, d, before[m - 1] + d + (leap && m > 2 ? 1 : 0));
}
// What is lit of the bus and of the cars: their glows, and the light of the bus's own headlights on the street
void Drive::show_lamps() {
    e_.lamps.clear();
    lamps_f_.resize(200 * 10);
    float* f = lamps_f_.data();
    const auto take = [&](std::size_t n, bool beam) {
        for (std::size_t i = 0; i < n; ++i) {
            const float* q = f + i * 10;
            Lamp l;
            l.at = {q[0], q[1], q[2]}, l.dir = {q[3], q[4], q[5]}, l.rgb = {q[6], q[7], q[8]};
            if (beam) l.reach = r_.high ? 90.f : 55.f, l.rgb = l.rgb * 1.9f;
            else l.glow = std::clamp(q[9], 0.04f, 2.5f);
            e_.lamps.push_back(l);
        }
    };
    take(oo_bus_coronas(bus_, f, 64), false);
    if (const auto n = oo_bus_lamps(bus_, f, 4)) take(n, true);
    else if (r_.dipped || r_.high) { // (its model says nothing of what they light up)
        const V3 p = origin_of(body_) + turn({0, 5.8f, 0.9f}, body_), d = turn({0, 1, -0.09f}, body_);
        const float q[10] = {p.x, p.y, p.z, d.x, d.y, d.z, 1.f, 0.93f, 0.8f, 1.f};
        std::copy(q, q + 10, f);
        take(1, true);
    }
    if (traffic_) {
        const V3 p = e_.camera.eye;
        take(oo_traffic_lamps(traffic_, p.x, p.y, 260.0, f, 200), false);
    }
}
void Drive::clear_way() {
    std::vector<std::uint64_t> there;
    float f[16];
    for (int i = 0, n = oo_traffic_car_count(traffic_); i < n; ++i) {
        std::uint64_t id = 0;
        std::int32_t meshes = 0;
        if (!oo_traffic_car(traffic_, i, &id, &meshes) || !oo_traffic_car_body(traffic_, i, f)) continue;
        const V3 p = move_back(origin_of(mat_of(f)), body_);
        if (std::fabs(p.x) < doc_.bbox_half_x + 1.8f && std::fabs(p.y) < doc_.bbox_half_y + 4.f && std::fabs(p.z) < 4.f) there.push_back(id);
    }
    for (const auto id : there) oo_traffic_remove_car(traffic_, id);
}

// ---- its switches ----
void Drive::read_switches() {
    const auto var = [&](const char* name) { return oo_var(bus_, name, std::nanf("")); };
    const auto on = [&](std::initializer_list<const char*> names) {
        return std::any_of(names.begin(), names.end(), [&](const char* n) { return var(n) > 0.5f; });
    };
    const float b = var("lights_sw_blinker");
    r_.blink = on({"lights_sw_warnblinker"}) ? 2 : b > 1.5f ? 1 : b > 0.5f ? -1 : 0;
    r_.hand_brake = on({"bremse_feststell"});
    r_.side = on({"lights_stand"}), r_.dipped = on({"lights_abbl", "AI_Light"}), r_.high = on({"lights_fern"}), r_.cabin = on({"cp_licht_unterdeck_sw"});
    const float gear = var("antrieb_getr_aktugang"), want = var("antrieb_getr_gangvorwahl");
    r_.gear = gear < -0.5f ? 'R' : want >= 3.5f || gear > 0.5f ? 'D' : std::isnan(gear) && std::isnan(want) ? 0 : 'N';
    r_.doors = 0;
    for (std::uint32_t k = 0; k < 4; ++k)
        if (var(("door_" + std::to_string(k * 2)).c_str()) > 0.3f) r_.doors |= 1u << k;
}
bool Drive::has_key(const std::string& action) {
    if (state_ != State::driving) return false;
    settle();
    return oo_bus_has_key(bus_, action.c_str()) != 0;
}
std::vector<std::string> Drive::keys() {
    if (state_ != State::driving) return {};
    settle();
    return lines_of(text_of([&](char* b, std::size_t c) { return oo_bus_keys(bus_, b, c); }));
}
std::vector<std::string> Drive::signs() {
    if (state_ != State::driving) return {};
    settle();
    return signs_now();
}
std::vector<std::string> Drive::paints(std::string& now) {
    if (state_ != State::driving) return {};
    settle();
    std::vector<std::string> v;
    for (int k = 0, n = oo_paint_count(bus_); k < n; ++k) v.push_back(text_of([&](char* b, std::size_t c) { return oo_paint_name(bus_, k, b, c); }));
    now = text_of([&](char* b, std::size_t c) { return oo_paint_name(bus_, -1, b, c); });
    return v;
}
bool Drive::sign(int i, const std::string& line) {
    if (state_ != State::driving) return false;
    settle();
    return oo_bus_set_terminus(bus_, i, line.c_str()) != 0;
}
bool Drive::paint(const std::string& name) {
    if (state_ != State::driving) return false;
    settle();
    if (oo_set_paint(bus_, name.c_str()) < 0) return false;
    e_.actors.clear();
    if (mine_ && mine_->model) old_.push_back(mine_->model);
    my_signs_ = {};
    mine_ = nullptr; // (its shape is made anew with the next picture)
    return true;
}
void Drive::repair() {
    if (state_ != State::driving) return;
    settle();
    (void)oo_repair(bus_);
}

// ---- shapes ----
std::shared_ptr<Drive::Look> Drive::make_look(const std::vector<std::string>& meshes, const std::vector<std::string>& owner, const std::vector<std::string>& paint, bool mine) {
    namespace cfg = omsi::model_cfg;
    auto out = std::make_shared<Look>();
    auto m = std::make_shared<Model>();
    m->key = owner.empty() ? std::string() : owner[0];
    const std::size_t n = meshes.size();
    out->radius.assign(n, 0.f), out->inside.assign(n, 1), out->outside.assign(n, 1);
    std::string now = "?";
    std::optional<cfg::ModelCfgDocument> doc;
    std::vector<bool> taken;
    const cfg::ModelCfgLod* lod = nullptr;
    int base = 0;
    fs::path vehicle;
    for (std::size_t i = 0; i < n; ++i) {
        if (owner[i] != now) { // (each coupled section has a model of its own)
            now = owner[i];
            if (doc) base += static_cast<int>(doc->text_textures.size());
            vehicle = omsi::text_path(now);
            const auto d = omsi::bus::load_bus(vehicle);
            doc = d ? cfg::load_model_cfg(omsi::bus::resolve_model_cfg_path(*d)) : std::nullopt;
            lod = doc ? cfg::primary_lod(*doc) : nullptr;
            taken.assign(lod ? lod->meshes.size() : 0, false);
            if (doc)
                for (const auto& t : doc->text_textures) {
                    Look::Words w;
                    w.field = t.field, w.how.font_name = t.font_name, w.how.width = t.width, w.how.height = t.height, w.how.color_mode = t.color_mode;
                    w.how.r = t.r, w.how.g = t.g, w.how.b = t.b, w.how.align = t.align, w.how.letter_spacing = t.letter_spacing;
                    out->words.push_back(std::move(w));
                }
        }
        const auto file = omsi::text_path(meshes[i]);
        const std::string key = folded(omsi::path_utf8(file.lexically_normal()));
        const cfg::ModelCfgMeshEntry* entry = nullptr;
        for (std::size_t k = 0; lod && k < lod->meshes.size() && !entry; ++k) {
            if (taken[k] || lod->meshes[k].mesh_file.empty()) continue;
            if (folded(omsi::path_utf8((doc->cfg_path.parent_path() / omsi::text_path(lod->meshes[k].mesh_file)).lexically_normal())) == key) taken[k] = true, entry = &lod->meshes[k];
        }
        if (entry) {
            const int v = entry->viewpoint;
            out->inside[i] = v == 0 || (v & 2), out->outside[i] = v == 0 || (v & 1) || (!mine && (v & 4));
            if (entry->is_shadow_mesh) out->inside[i] = out->outside[i] = 0;
            if (mine ? false : !out->outside[i]) continue;
        }
        ModelMaker mk{e_.textures(), *m, {}};
        mk.vehicle = true, mk.text_base = base, mk.script_base = k_script;
        std::stringstream in(i < paint.size() ? paint[i] : std::string());
        for (std::string line; std::getline(in, line);) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            auto to = omsi::text_path(line.substr(tab + 1));
            if (to.is_relative()) to = vehicle.parent_path() / "Texture" / to;
            auto from = folded(line.substr(0, tab));
            if (const auto cut = from.find_last_of('/'); cut != std::string::npos) from = from.substr(cut + 1);
            mk.paint[from] = to;
        }
        const auto before = m->mesh.v.size();
        static const std::vector<cfg::ModelCfgMaterial> none;
        (void)mk.add(file, vehicle, entry ? entry->materials : none, 0, static_cast<int>(i), {});
        for (std::size_t k = before; k < m->mesh.v.size(); ++k) {
            const auto* p = m->mesh.v[k].p;
            out->radius[i] = std::max(out->radius[i], std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
        }
    }
    ModelMaker{e_.textures(), *m, {}}.finish();
    for (const auto& p : m->parts)
        if (p.text >= k_script && p.text < 1000) out->drawn.insert(p.text - k_script), out->scripts = k_script;
    m->centre = {0, 0, 0}, m->radius = mine ? 30.f : std::max(8.f, m->radius * 1.5f); // (its meshes move about)
    out->model = std::move(m);
    return out;
}
std::shared_ptr<Model> Drive::make_figure(int look, int pose) {
    std::vector<float> v(oo_people_pose_mesh(people_, look, pose, nullptr, 0));
    std::vector<std::uint32_t> idx(oo_people_look_indices(people_, look, nullptr, 0));
    auto m = std::make_shared<Model>();
    if (v.empty() || idx.empty() || oo_people_pose_mesh(people_, look, pose, v.data(), v.size()) != v.size()) return m;
    (void)oo_people_look_indices(people_, look, idx.data(), idx.size());
    for (std::size_t k = 0; k + 2 < idx.size(); k += 3) std::swap(idx[k + 1], idx[k + 2]);
    for (std::size_t k = 0; k + 7 < v.size(); k += 8)
        m->mesh.v.push_back({{v[k], v[k + 1], v[k + 2]}, {v[k + 6], v[k + 7]}, {n8(v[k + 3]), n8(v[k + 4]), n8(v[k + 5]), 0}});
    for (auto& i : idx)
        if (i >= m->mesh.v.size()) i = 0;
    m->mesh.i = std::move(idx);
    char file[1024];
    std::uint32_t first = 0, count = 0;
    std::int32_t alpha = 0;
    for (int k = 0; oo_people_look_material(people_, look, k, &first, &count, &alpha, file, sizeof file); ++k) {
        if (first + count > m->mesh.i.size()) continue;
        Part p;
        p.first = first, p.count = count, p.alpha = static_cast<std::uint8_t>(std::clamp(alpha, 0, 2));
        if (file[0] == '#') {
            const auto rgb = std::strtoul(file + 1, nullptr, 16);
            for (int c = 0; c < 3; ++c) p.color[c] = static_cast<float>(rgb >> (16 - 8 * c) & 255u) / 255.f;
        } else p.tex = e_.textures().get(omsi::text_path(file), alpha != 0);
        m->parts.push_back(p);
    }
    ModelMaker{e_.textures(), *m, {}}.finish();
    return m;
}

// ---- what is seen ----
template <class Str, class Var, class Pic> void Drive::write_signs(const Look& l, Signs& s, bool words, Str&& str, Var&& var, Pic&& pic) {
    s.vals.resize(l.model->vars.size());
    for (std::size_t k = 0; k < s.vals.size(); ++k) s.vals[k] = var(l.model->vars[k].c_str());
    if (!words) return;
    const auto& named = l.model->named;
    s.texts.resize(!named.empty() ? 1000 + named.size() : l.scripts >= 0 ? static_cast<std::size_t>(l.scripts + *l.drawn.rbegin() + 1) : l.words.size(), nullptr);
    const std::string place = "sign|" + std::to_string(s.place) + "|";
    s.now.resize(l.words.size() + named.size());
    for (std::size_t k = 0; k < l.words.size(); ++k) {
        const auto text = str(l.words[k].field.c_str());
        if (text == s.now[k] && (s.texts[k] || text.empty())) continue;
        if (text.empty()) {
            s.texts[k] = nullptr, s.now[k].clear();
            continue;
        }
        auto im = draw_words(l.words[k].how, text, e_.scene().omsi());
        if (!im) continue; // (its font is being read)
        auto* t = e_.textures().slot(place + std::to_string(k));
        if (e_.textures().renew(t, std::move(im->rgba), static_cast<int>(im->width), static_cast<int>(im->height))) s.texts[k] = t, s.now[k] = text;
    }
    for (const int i : l.drawn) {
        auto& t = s.texts[static_cast<std::size_t>(l.scripts + i)];
        std::uint32_t w = 0, h = 0;
        static std::vector<std::uint8_t> room(1024 * 1024 * 4);
        const auto size = pic(i, s.whole || !t, room.data(), room.size(), &w, &h); // (0: nothing new)
        if (!size) continue;
        std::vector<std::uint8_t> px(room.begin(), room.begin() + static_cast<std::ptrdiff_t>(size));
        auto* to = e_.textures().slot(place + "s" + std::to_string(i));
        if (e_.textures().renew(to, std::move(px), static_cast<int>(w), static_cast<int>(h))) t = to;
    }
    s.whole = false;
    for (std::size_t k = 0; k < named.size(); ++k) { // (a picture by its name: side signs)
        const auto text = str(named[k].first.c_str());
        auto& now = s.now[l.words.size() + k];
        if (text == now) continue;
        now = text;
        const auto owner = omsi::text_path(named[k].second);
        const auto f = text.empty() ? std::nullopt : omsi::gfx::dx12::resolve_object_texture(owner, owner, text);
        s.texts[1000 + k] = f ? e_.textures().get(*f, true) : nullptr;
    }
}
// The lights the drivers see are those of the map's scripts
void Drive::feed_lights() {
    const auto l = e_.scripts() ? e_.scripts()->lights() : nullptr;
    if (!l) return;
    for (std::size_t k = 0; k < l->size(); ++k) (void)oo_traffic_light_set(traffic_, (*l)[k].object, (*l)[k].light, (*l)[k].phase);
}
void Drive::show_bus() {
    float f[16];
    const int n = oo_mesh_count(bus_);
    const V3 eye = origin_of(body_);
    my_meshes_.resize(static_cast<std::size_t>(n)), my_shown_.assign(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (!mine_ || k >= mine_->radius.size() || mine_->radius[k] <= 0.f) continue;
        if (!(view_ == 1 ? mine_->outside[k] : mine_->inside[k]) || !oo_mesh_visible(bus_, i) || !oo_mesh_world(bus_, i, f)) continue;
        my_meshes_[k] = mat_of(f);
        set_origin(my_meshes_[k], origin_of(my_meshes_[k]) - eye);
        my_shown_[k] = 1;
    }
    if (!mine_ || !mine_->model) return;
    if (n_ % 3 == 1)
        write_signs(*mine_, my_signs_, n_ % 15 == 1, [&](const char* f) { return text_of([&](char* b, std::size_t c) { return oo_bus_texttex_string(bus_, f, b, c); }); },
                    [&](const char* v) { return oo_var(bus_, v, 0.f); },
                    [&](int i, bool whole, std::uint8_t* to, std::size_t cap, std::uint32_t* w, std::uint32_t* h) { return oo_bus_script_texture(bus_, i, whole, to, cap, w, h); });
    Mat at = DirectX::XMMatrixIdentity();
    set_origin(at, eye);
    Actor a;
    a.model = mine_->model, a.at = at, a.meshes = &my_meshes_, a.shown = &my_shown_, a.texts = &my_signs_.texts, a.vals = &my_signs_.vals, a.id = -1;
    if (view_ != 1 && e_.renderer().light.night) {
        float q[32 * 8];
        for (std::size_t k = 0, many = oo_bus_interior_lights(bus_, q, 32); k < many; ++k) a.cabin += (q[k * 8 + 4] + q[k * 8 + 5] + q[k * 8 + 6]) * q[k * 8 + 7] * 0.08f;
        a.cabin = std::max(std::min(a.cabin, 0.6f), r_.cabin ? 0.35f : 0.f);
    }
    e_.actors.push_back(a);
}
void Drive::show_traffic() {
    const int n = oo_traffic_car_count(traffic_);
    const V3 eye = e_.camera.eye;
    float f[16];
    int asked = 0;
    for (int i = 0; i < n; ++i) {
        std::uint64_t id = 0;
        std::int32_t meshes = 0;
        if (!oo_traffic_car(traffic_, i, &id, &meshes) || !oo_traffic_car_body(traffic_, i, f)) continue;
        auto& c = cars_[id];
        c.seen = n_;
        const V3 at = origin_of(mat_of(f));
        const float d = (at - eye).len();
        if (d > e_.tuning().view) continue;
        if (!c.look) {
            if (asked >= 2) continue;
            std::vector<std::string> files, owner, paint;
            bool wait = false;
            for (int k = 0; k < meshes && !wait; ++k) {
                files.push_back(text_of([&](char* b, std::size_t cap) { return oo_traffic_car_mesh_file(traffic_, i, k, b, cap); }));
                owner.push_back(text_of([&](char* b, std::size_t cap) { return oo_traffic_car_part_file(traffic_, i, k, b, cap); }));
                const auto need = oo_traffic_car_paint(traffic_, i, k, nullptr, 0);
                if (need == SIZE_MAX) wait = true;
                else paint.push_back(text_of([&](char* b, std::size_t cap) { return oo_traffic_car_paint(traffic_, i, k, b, cap); }));
            }
            if (wait || files.empty()) continue;
            std::string key;
            for (std::size_t k = 0; k < files.size(); ++k)
                if (!k || owner[k] != owner[k - 1]) key += owner[k] + "|" + paint[k] + "|";
            key += std::to_string(files.size());
            std::lock_guard lk(looks_mu_);
            auto& l = looks_[key];
            if (!l) {
                l = std::make_shared<Look>(), l->asked = true, ++asked;
                e_.jobs().add(0.05f + d / 2000.f, [this, l, files, owner, paint] {
                    auto made = make_look(files, owner, paint, false);
                    std::lock_guard lk(looks_mu_);
                    l->words = std::move(made->words), l->scripts = made->scripts, l->drawn = std::move(made->drawn);
                    l->radius = std::move(made->radius), l->inside = std::move(made->inside), l->outside = std::move(made->outside), l->model = std::move(made->model);
                });
            }
            c.look = l;
        }
        {
            std::lock_guard lk(looks_mu_);
            if (!c.look->model) continue;
        }
        c.look->used = n_;
        const auto count = std::min(static_cast<std::size_t>(meshes), c.look->radius.size());
        c.meshes.resize(c.look->radius.size()), c.shown.assign(c.look->radius.size(), 0);
        bool any = false;
        for (std::size_t k = 0; k < count; ++k) {
            const float r = c.look->radius[k];
            if (r <= 0.f || !c.look->outside[k] || r / std::max(1.f, d) < e_.tuning().small * 0.35f) continue;
            if (oo_traffic_car_mesh_world(traffic_, i, static_cast<int>(k), f) != 1) continue;
            c.meshes[k] = mat_of(f), c.shown[k] = 1, any = true;
            set_origin(c.meshes[k], origin_of(c.meshes[k]) - at);
        }
        if (!any) continue;
        if (c.signs.place < 0) // (a free place among the pictures)
            for (c.signs.place = 0; places_.count(c.signs.place); ++c.signs.place) {}
        places_.insert(c.signs.place);
        if ((n_ + id) % 4 == 0 || c.signs.vals.empty())
            write_signs(*c.look, c.signs, d < 90.f && (n_ + id) % 32 == 0, [&](const char* v) { return text_of([&](char* b, std::size_t cap) { return oo_traffic_car_texttex_string(traffic_, i, v, b, cap); }); },
                        [&](const char* v) { return oo_traffic_car_var(traffic_, i, v, 0.f); },
                        [&](int k, bool whole, std::uint8_t* to, std::size_t cap, std::uint32_t* w, std::uint32_t* h) { return oo_traffic_car_script_texture(traffic_, i, k, whole, to, cap, w, h); });
        c.at = DirectX::XMMatrixIdentity();
        set_origin(c.at, at);
        Actor a;
        a.model = c.look->model, a.at = c.at, a.meshes = &c.meshes, a.shown = &c.shown, a.texts = &c.signs.texts, a.vals = &c.signs.vals, a.id = -2;
        e_.actors.push_back(a);
    }
    for (auto it = cars_.begin(); it != cars_.end();) {
        if (it->second.seen == n_) ++it;
        else places_.erase(it->second.signs.place), it = cars_.erase(it);
    }
    if (n_ % 120 == 0) {
        std::lock_guard lk(looks_mu_);
        for (auto it = looks_.begin(); it != looks_.end();) { // (not come by for a minute: off the card)
            if (it->second.use_count() > 1 || !it->second->model || n_ - it->second->used < 1800) {
                ++it;
                continue;
            }
            old_.push_back(it->second->model);
            it = looks_.erase(it);
        }
    }
    r_.cars = n;
}
void Drive::show_people(float dt) {
    persons_.resize(256);
    const std::size_t n = std::min(persons_.size(), oo_people_picture(people_, bus_, dt, persons_.data(), persons_.size()));
    int make = 2;
    const V3 eye = e_.camera.eye;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& q = persons_[i];
        Mat at = mat_of(q.m);
        set_origin(at, origin_of(at) + V3{q.lo[0], q.lo[1], q.lo[2]});
        if ((origin_of(at) - eye).len() > 160.f) continue;
        auto it = figures_.find({q.look, q.pose});
        if (it == figures_.end()) {
            if (make <= 0) continue;
            --make;
            it = figures_.emplace(std::pair{q.look, q.pose}, Figure{make_figure(q.look, q.pose), n_}).first;
        }
        it->second.used = n_;
        if (it->second.model->parts.empty()) continue;
        Actor a;
        a.model = it->second.model, a.at = at, a.id = -3;
        e_.actors.push_back(a);
    }
    if (n_ % 30 == 0 && figures_.size() > 160)
        for (auto it = figures_.begin(); it != figures_.end();) {
            if (n_ - it->second.used < 90) {
                ++it;
                continue;
            }
            old_.push_back(it->second.model);
            it = figures_.erase(it);
        }
    if (n_ % 15 == 0) {
        OoPeopleStats s{};
        if (oo_people_stats(people_, &s)) r_.people = s.people, r_.riders = s.riding_mine, r_.getting_off = s.alighting_mine;
    }
}

// ---- the camera ----
void Drive::camera(int step) {
    if (step == 0) {
        view_ = (view_ + 1) % 3, which_ = 0;
        if (view_ == 2 && doc_.passenger_cameras.empty()) view_ = 0;
        if (view_ == 0 && doc_.driver_cameras.empty()) view_ = 1;
    } else which_ += step;
    look_yaw_ = look_pitch_ = 0, zoom_ = 1, camera_new_ = true;
}
void Drive::look_side(int way) {
    if (way) look_way_ = static_cast<float>(way), look_left_ = 0.25f; // (a short tap is a glance)
    else look_left_ = std::min(look_left_, 0.25f), look_held_ = false;
    if (way) look_held_ = true;
}
void Drive::look_ahead() { look_way_ = 0, look_held_ = false, look_yaw_ = look_pitch_ = 0, zoom_ = 1, round_yaw_ = 0, round_tilt_ = 14, round_far_ = 17; }
void Drive::place_camera(float dt) {
    e_.free_camera = true;
    const V3 p = origin_of(body_), ahead = turn({0, 1, 0}, body_);
    e_.focus = p + ahead * std::min(120.f, std::max(0.f, r_.kmh) * 1.5f);
    const bool tall = e_.renderer().height() > e_.renderer().width();
    if (camera_new_) {
        height_ = p.z, ride_up_ = {body_.m[2][0], body_.m[2][1], body_.m[2][2]};
        if (view_ == 0) which_ = std::clamp(doc_.std_driver_camera_index, 0, std::max(0, static_cast<int>(doc_.driver_cameras.size()) - 1));
        camera_new_ = false;
    }
    height_ += (p.z - height_) * (1.f - std::exp(-dt / 0.08f));
    if (std::fabs(height_ - p.z) > 1.f) height_ = p.z;
    auto& c = e_.camera;
    if (look_way_ != 0) {
        if (view_ == 1) round_yaw_ += look_way_ * dt * 100.f * sight_.speed;
        else look_yaw_ = std::clamp(look_yaw_ + look_way_ * dt * 110.f * sight_.speed, -170.f, 170.f);
        look_left_ -= dt, let_go_ = 0;
        if (!look_held_ && look_left_ <= 0) look_way_ = 0;
    }
    if (view_ == 1) {
        const float yaw = std::atan2(ahead.x, ahead.y) + round_yaw_ * k_deg, t = round_tilt_ * k_deg;
        c.dir = {std::sin(yaw) * std::cos(t), std::cos(yaw) * std::cos(t), -std::sin(t)};
        const V3 mid = V3{p.x, p.y, height_ + 1.6f} + ahead * (doc_.outside_center_y);
        c.eye = mid - c.dir * round_far_;
        double z = 0;
        if (ground(*world_, c.eye.x, c.eye.y, c.eye.z + 2.0, z)) c.eye.z = std::max(c.eye.z, static_cast<float>(z) + 0.6f);
        c.fov = (tall ? 70.f : 50.f) * k_deg, c.roll = 0;
        return;
    }
    let_go_ = f_.empty() ? let_go_ + dt : 0;
    if (sight_.home && view_ == 0 && let_go_ > 1.2f && std::fabs(r_.kmh) > 6.f) {
        const float k = std::exp(-dt / 0.35f);
        look_yaw_ *= k, look_pitch_ *= k;
    }
    const auto& list = view_ == 0 ? doc_.driver_cameras : doc_.passenger_cameras;
    if (list.empty()) return void(view_ = 1);
    const int n = static_cast<int>(list.size());
    which_ = (which_ % n + n) % n;
    const auto& q = list[static_cast<std::size_t>(which_)];
    const float yaw = (q.yaw_deg + look_yaw_) * k_deg, pitch = std::clamp(q.pitch_deg + look_pitch_, -80.f, 80.f) * k_deg;
    c.dir = turn({std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)}, body_).unit();
    c.eye = move({q.pos_x, q.pos_y, q.pos_z}, body_) - c.dir * q.rotation_centre_offset;
    c.fov = std::clamp(std::clamp(q.fov_deg, 35.f, 75.f) * (tall ? 1.25f : 1.f) * sight_.wide * zoom_, 15.f, 110.f) * k_deg, c.roll = 0;
}
bool Drive::touch(const Touch& t) {
    const float per = sight_.speed / static_cast<float>(std::max(1, std::min(e_.renderer().width(), e_.renderer().height())));
    auto it = std::find_if(f_.begin(), f_.end(), [&](const F& f) { return f.id == t.id; });
    if (t.action == Touch::down) {
        if (it == f_.end()) f_.push_back({t.id, t.x, t.y});
        return true;
    }
    if (it == f_.end()) return true;
    if (t.action != Touch::move) return f_.erase(it), true;
    const float dx = (t.x - it->x) * per, dy = (t.y - it->y) * per;
    if (f_.size() == 2) {
        const auto& o = f_[0].id == t.id ? f_[1] : f_[0];
        const float a = std::hypot(it->x - o.x, it->y - o.y), b = std::hypot(t.x - o.x, t.y - o.y);
        if (a > 10 && b > 10) {
            if (view_ == 1) round_far_ = std::clamp(round_far_ * a / b, 6.f, 60.f);
            else zoom_ = std::clamp(zoom_ * a / b, 0.35f, 1.6f);
        }
    } else if (view_ == 1) round_yaw_ += dx * 120.f, round_tilt_ = std::clamp(round_tilt_ + dy * 70.f, -2.f, 80.f);
    else look_yaw_ = std::clamp(look_yaw_ - dx * 80.f, -170.f, 170.f), look_pitch_ = std::clamp(look_pitch_ + dy * 60.f, -60.f, 60.f);
    it->x = t.x, it->y = t.y;
    return true;
}

// ---- once a picture ----
void Drive::before_draw(float dt) {
    if (state_ == State::off || state_ == State::failed) return;
    ++n_;
    dt = std::clamp(dt, 0.f, 0.1f);
    e_.hour = static_cast<float>(day_s_ / 3600.0);
    if (n_ % 30 == 1) e_.renderer().light = light_at(sky_ ? e_.hour : 12.f);
    gather_world();
    if (n_ % 8 == 0 && plan_) follow();
    if (state_ == State::roads) {
        if (plan_ && trip_travel_ && waited_ < 300.0) return void(waited_ += dt);
        // the place to start at, once the streets round it are there
        waited_ += dt;
        const bool here = world_->count(e_.scene().tile_at(start_.x, start_.y)) != 0;
        if (!(here && e_.ready() && made_.empty() && asked_.size() == world_->size()) && waited_ < 40.0) return;
        V3 at = start_;
        if (start_known_) {
            const float want = start_heading_;
            if (start_exact_)
                for (const auto& [k, w] : *world_) // (the object that marks it says it best)
                    for (const auto& s : w->starts)
                        if (std::hypot(s.x - at.x, s.y - at.y) < 3.f) at = {s.x, s.y, s.z}, start_heading_ = s.heading;
            double z = 0;
            if (!start_exact_ && lane_along(*world_, at.x, at.y, 30.f, want, at, start_heading_)) {
            } else if (ground(*world_, at.x, at.y, start_exact_ && at.z != 0 ? at.z + 1.5 : 1e9, z)) at.z = static_cast<float>(z);
        } else if (!nearest_lane(*world_, start_.x, start_.y, 400.f, at, start_heading_)) {
            double z = 0;
            if (ground(*world_, at.x, at.y, 1e9, z)) at.z = static_cast<float>(z);
        }
        start_ = at;
        body_ = object_rotation(start_heading_, 0, 0), set_origin(body_, at);
        step_world_ = world_;
        if (bus_) { // (it was only taken there)
            settle();
            oo_teleport(bus_, at.x, at.y, at.z, start_heading_);
            state_ = State::driving, camera_new_ = clear_due_ = true, hushed_ = false;
            return;
        }
        state_ = State::bus;
        run([this] {
            auto* b = oo_spawn(file_.c_str(), start_.x, start_.y, start_.z, start_heading_);
            if (b) {
                oo_set_ground(b, &Drive::ground_bus, this);
                oo_set_time(b, day_s_);
                oo_bus_set_depot(b, map_.c_str(), "", "");
                std::vector<std::string> files, owner, paint;
                for (int i = 0, n = oo_mesh_count(b); i < n; ++i) {
                    files.push_back(text_of([&](char* t, std::size_t c) { return oo_mesh_file(b, i, t, c); }));
                    paint.push_back(text_of([&](char* t, std::size_t c) { return oo_bus_paint(b, i, t, c); }));
                    owner.push_back(file_);
                }
                for (int s = 0; s < oo_section_count(b); ++s) {
                    char name[1024];
                    std::int32_t first = 0, count = 0;
                    if (!oo_section_info(b, s, name, sizeof name, &first, &count)) continue;
                    for (int i = first; i < first + count && i < static_cast<int>(owner.size()); ++i) owner[static_cast<std::size_t>(i)] = name;
                }
                mine_ = make_look(files, owner, paint, true);
                oo_autostart(b);
            }
            bus_ = b;
            bus_ready_ = true;
        });
        return;
    }
    if (state_ == State::bus) {
        if (!bus_ready_) return;
        settle();
        if (!bus_) {
            state_ = State::failed;
            return;
        }
        state_ = State::driving;
        clear_due_ = true;
        obstacles();
    }
    settle();
    e_.actors.clear();
    for (auto& m : old_) e_.renderer().delete_model(*m);
    old_.clear();
    if (!mine_) { // (the card lost it)
        run([this] {
            std::vector<std::string> files, owner, paint;
            for (int i = 0, n = oo_mesh_count(bus_); i < n; ++i) {
                files.push_back(text_of([&](char* t, std::size_t c) { return oo_mesh_file(bus_, i, t, c); }));
                paint.push_back(text_of([&](char* t, std::size_t c) { return oo_bus_paint(bus_, i, t, c); }));
                owner.push_back(file_);
            }
            for (int s = 0; s < oo_section_count(bus_); ++s) {
                char name[1024];
                std::int32_t first = 0, count = 0;
                if (!oo_section_info(bus_, s, name, sizeof name, &first, &count)) continue;
                for (int i = first; i < first + count && i < static_cast<int>(owner.size()); ++i) owner[static_cast<std::size_t>(i)] = name;
            }
            mine_ = make_look(files, owner, paint, true);
        });
        settle();
    }
    float f[16];
    if (oo_body_matrix(bus_, f)) body_ = mat_of(f);
    OoStatus st{};
    if (oo_status(bus_, &st)) {
        r_.kmh = st.speed_kmh, r_.rpm = st.engine_rpm, r_.engine = st.engine_running != 0, r_.power = st.power_on != 0, r_.starting = st.autostart_running != 0;
        r_.sound = st.audio_ok != 0, r_.throttle = st.throttle, r_.brake = st.brake;
    }
    double pose[6];
    if (oo_pose(bus_, pose)) r_.x = static_cast<float>(pose[0]), r_.y = static_cast<float>(pose[1]), r_.z = static_cast<float>(pose[2]), r_.heading = static_cast<float>(pose[3]);
    r_.step_ms = step_ms_, r_.view = view_, r_.hour = static_cast<float>(day_s_ / 3600.0);

    // the traffic and the people come and go as they are asked for
    if (want_cars_ > 0 && !traffic_) {
        traffic_ = oo_traffic_create(map_.c_str(), want_cars_, std::min(300.f, e_.tuning().view * 0.7f), 0);
        fed_.clear(), half_fed_.clear();
        if (traffic_) oo_traffic_set_ground(traffic_, &Drive::ground_street, this);
        else want_cars_ = 0;
    }
    if (traffic_) {
        oo_traffic_set_target(traffic_, want_cars_, std::min(300.f, e_.tuning().view * 0.7f));
        int most = 1;
        for (const auto& [k, w] : *world_) {
            if (fed_.count(k)) continue;
            bool all = true;
            feed(*w, all);
            if (all) fed_.insert(k);
            if (--most == 0 && all) break;
        }
        // (where the bus is now, for them to keep clear of: a picture of it, not the bus itself)
        oo_traffic_set_bus(traffic_, bus_);
        if (n_ % 30 == 0) oo_traffic_set_night(traffic_, e_.renderer().light.night ? 1 : 0);
        feed_lights();
        if (date_due_) date_due_ = false, oo_bus_set_date(bus_, date_[0], date_[1], date_[2]);
        if (clear_due_) clear_way();
        clear_due_ = false;
        oo_meet_traffic(bus_, traffic_, bump_ ? 1 : 0);
        r_.lanes = oo_traffic_lane_count(traffic_);
    }
    if (want_people_ && !people_asked_) {
        people_asked_ = true;
        people_making_ = std::thread([this] { people_made_ = oo_people_create(map_.c_str(), 60, 0, 1.f); });
    }
    if (!people_ && (people_ = people_made_.exchange(nullptr))) {
        people_making_.join();
        oo_people_set_ground(people_, &Drive::ground_street, this);
        oo_people_set_crowd(people_, 0.6f, 4.f, 16);
        people_map_due_ = true;
    }
    if (n_ % 8 == 4 && route_) follow();
    if (people_ && people_map_due_ && world_->size() > 0) feed_people();
    if (n_ % 4 == 0) read_switches();
    if (n_ % 8 == 0) {
        obstacles();
        if (!route_) r_.stop.clear(), r_.stop_m = -1;
        const V3 p = origin_of(body_), ahead = turn({0, 1, 0}, body_), right = turn({1, 0, 0}, body_);
        for (const auto& [k, w] : route_ ? Tiles{} : *world_)
            for (const auto& s : w->stops) {
                const V3 to{static_cast<float>(s.s.x) - p.x, static_cast<float>(s.s.y) - p.y, 0};
                const float d = to.dot(ahead), side = to.dot(right);
                if (d > -6.f && d < 400.f && side > -4.f && side < 14.f + d * 0.3f && (r_.stop_m < 0 || d < r_.stop_m)) r_.stop = s.name, r_.stop_m = std::max(0.f, d);
            }
    }

    place_camera(dt);
    show_bus();
    if (traffic_) show_traffic();
    show_lamps();
    if (people_) show_people(paused_ ? 0.f : dt);

    // the next step, while this picture is drawn
    std::vector<std::pair<std::string, bool>> keys;
    {
        std::lock_guard lk(key_mu_);
        keys.swap(keys_);
    }
    for (const auto& [k, down] : keys) {
        if (k == "start") {
            if (down) oo_autostart(bus_);
        } else oo_ctl_action(bus_, k.c_str(), down ? 1 : 0, 0);
    }
    if (paused_) {
        if (!hushed_) { // (heard from far away: nothing)
            oo_tick(bus_, 0.001f, e_.camera.eye.x + 2e5f, e_.camera.eye.y, e_.camera.eye.z, 0, 1, 0);
            hushed_ = true;
        }
        return;
    }
    oo_set_analog(bus_, 1, throttle_, brake_, steer_);
    step_world_ = world_;
    const V3 eye = e_.camera.eye, dir = e_.camera.dir;
    if (people_) { // (whom this bus takes where they want to go: they only know it by its trip)
        const int n = route_ ? static_cast<int>(route_->stops.size()) : 0;
        const bool done = n > 0 && next_ >= n;
        oo_people_before(people_, bus_, n > 0 ? route_->trip.c_str() : nullptr, n > 0 ? route_->stops[static_cast<std::size_t>(std::min(next_, n - 1))].station : -1, done ? 1 : 0, r_.timed ? r_.late : 0.f);
    }
    const float fov = e_.camera.fov / k_deg, aspect = static_cast<float>(e_.renderer().width()) / static_cast<float>(std::max(1, e_.renderer().height()));
    run([this, dt, eye, dir, fov, aspect] {
        const auto t0 = std::chrono::steady_clock::now();
        oo_tick(bus_, dt, eye.x, eye.y, eye.z, dir.x, dir.y, dir.z);
        const double day = day_s_ = std::fmod(day_s_ + dt, 86400.0);
        oo_set_time(bus_, day);
        const int steps = std::max(1, static_cast<int>(std::ceil(dt / 0.05f)));
        for (int k = 0; traffic_ && k < steps; ++k) oo_traffic_tick(traffic_, dt / static_cast<float>(steps), eye.x, eye.y, eye.z, dir.x, dir.y, nullptr, static_cast<float>(day / 3600.0));
        const OoPeopleView v{eye.x, eye.y, eye.z, dir.x, dir.y, dir.z, fov, aspect};
        if (people_) oo_people_step(people_, traffic_, dt, day, &v);
        const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
        step_ms_ = step_ms_ + (ms - step_ms_) * 0.1f;
    });
}
} // namespace feditor
