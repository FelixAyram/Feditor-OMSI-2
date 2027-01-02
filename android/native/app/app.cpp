#include "app/app.hpp"

#include "app/json.hpp"
#include "gfx/common/texture_files.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_types.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <thread>
#include <unistd.h>

namespace feditor {
namespace {
constexpr const char* k_root = "/feditor/omsi";
std::string fail(const std::string& why) { return Json().obj().put("ok", false).put("error", why).end().str(); }
std::string good(bool ok = true) { return Json().obj().put("ok", ok).end().str(); }
std::string process_mb(double& mb) {
    long all = 0, here = 0;
    std::ifstream("/proc/self/statm") >> all >> here;
    mb = static_cast<double>(here) * static_cast<double>(sysconf(_SC_PAGESIZE)) / 1048576.0;
    return {};
}
std::vector<std::string> split(const std::string& s, char c = '|') {
    std::vector<std::string> v;
    std::stringstream in(s);
    for (std::string t; std::getline(in, t, c);) v.push_back(t);
    return v;
}
bool ends(const std::string& s, std::string_view e) { return s.size() >= e.size() && vfs::fold(s.substr(s.size() - e.size())) == e; }
std::size_t count_in(const std::string& dir, std::string_view ext, int deep) {
    std::vector<vfs::Entry> v;
    std::size_t n = 0;
    if (!vfs::list(dir, v)) return 0;
    for (const auto& e : v) {
        if (e.dir && deep > 0) n += count_in(dir + "/" + e.name, ext, deep - 1);
        else if (!e.dir && ends(e.name, ext)) ++n;
    }
    return n;
}
float num(const std::vector<std::string>& v, std::size_t i, float none = 0) { return i < v.size() && !v[i].empty() ? static_cast<float>(std::atof(v[i].c_str())) : none; }
} // namespace

Json& Json::text(std::string_view v) {
    s_ += '"';
    for (std::size_t i = 0; i < v.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(v[i]);
        if (c == '"' || c == '\\') s_ += '\\', s_ += static_cast<char>(c);
        else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof b, "\\u%04x", c);
            s_ += b;
        } else if (c < 0x80) s_ += static_cast<char>(c);
        else { // (a name in an old code page is no UTF-8: Java would stop at it)
            const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
            bool ok = n && c < 0xF5 && i + static_cast<std::size_t>(n) < v.size();
            for (int k = 1; ok && k <= n; ++k) ok = (static_cast<unsigned char>(v[i + static_cast<std::size_t>(k)]) & 0xC0) == 0x80;
            if (ok) s_ += v.substr(i, static_cast<std::size_t>(n) + 1), i += static_cast<std::size_t>(n);
            else s_ += static_cast<char>(0xC0 | (c >> 6)), s_ += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    s_ += '"';
    return *this;
}

App::App(fs::path files, fs::path cache, int threads) : files_(std::move(files)), e_(cache / "textures", threads), ed_(e_) {
    e_.fingers = &ed_;
    vfs::set_cache_dir((cache / "open").string());
    pixels_ = e_.tuning().pixels;
}
App::~App() {
    std::lock_guard lk(mu_);
    (void)drive({"stop"});
    plan_ = nullptr;
    if (e_.opened()) e_.close();
}
fs::path App::draft() const { return files_ / "draft" / map_; }

void App::published(vfs::Found f, double s) {
    std::lock_guard lk(mu_);
    found_ = std::move(f), scan_s_ = s, have_ = true;
}
void App::touch(const Touch& t) {
    std::lock_guard lk(touch_mu_);
    // (only the last place of a finger between two pictures matters)
    if (t.action == Touch::move && !touches_.empty() && touches_.back().action == Touch::move && touches_.back().id == t.id) touches_.back() = t;
    else touches_.push_back(t);
}
bool App::gl_start(std::string& error) {
    std::lock_guard lk(mu_);
    return e_.gl_start(error);
}
void App::gl_stop() {
    std::lock_guard lk(mu_);
#ifdef FEDITOR_SIM
    drive_.gl_lost();
#endif
    e_.gl_stop();
}
void App::lost() {
    std::lock_guard lk(mu_);
#ifdef FEDITOR_SIM
    drive_.gl_lost();
#endif
    e_.gl_lost();
}
void App::size(int w, int h) {
    std::lock_guard lk(mu_);
    e_.size(w, h);
}
void App::frame(float dt, GLuint target) {
    std::vector<Touch> t;
    {
        std::lock_guard lk(touch_mu_);
        t.swap(touches_);
    }
    std::lock_guard lk(mu_);
    const auto t0 = std::chrono::steady_clock::now();
    for (const auto& x : t) e_.touch(x);
    awake_ = t.empty() ? awake_ - dt : 1.5;
    e_.frame(dt, target);
    const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ms_ += (ms - ms_) * 0.1f;
    if (dt > 0.001f) fps_ += (1.f / dt - fps_) * 0.1f;
}

std::string App::cmd(const std::string& name, const std::string& arg) {
    try {
        // (these only look at files: the picture goes on meanwhile)
        if (name == "found") return found();
        if (name == "maps") return maps();
        if (name == "folder") return folder(arg);
        if (name == "check") return check(arg);
        if (name == "buses") return buses();
        if (name == "bytes") { // a picture, as it is
            std::ifstream in(omsi::text_path(arg), std::ios::binary);
            std::string b{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
            return b.size() > (16u << 20) ? std::string() : b;
        }
        if (name == "thumb") { // a small picture of a .sco or .sli, 128 x 128 x RGBA (not JSON); nothing: there is none
            for (int i = 0; i < 400; ++i) {
                const auto a = ask(name, arg);
                if (a != "wait") return a;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            return {};
        }
        if (name == "search") {
            const auto v = split(arg);
            return v.size() < 2 ? good(false) : search(v[0], v[1]);
        }
    } catch (const std::exception& e) {
        omsi::log::error("command " + name + ": " + e.what());
        return fail(e.what());
    }
    return ask(name, arg);
}
std::string App::ask(const std::string& name, const std::string& arg) {
    {
        std::unique_lock lk(job_mu_);
        if (serving_) {
            Job j{&name, &arg, {}, false};
            queue_.push_back(&j);
            if (wake_) wake_();
            job_cv_.wait(lk, [&] { return j.done; });
            return j.answer;
        }
    }
    return now(name, arg);
}
std::string App::now(const std::string& name, const std::string& arg) {
    std::lock_guard lk(mu_);
    if (name != "state" && name != "thumb") awake_ = 1.5;
    try {
        return run(name, arg);
    } catch (const std::exception& e) {
        omsi::log::error("command " + name + ": " + e.what());
        return fail(e.what());
    }
}
void App::serve(bool on, std::function<void()> wake) {
    {
        std::lock_guard lk(job_mu_);
        serving_ = on, wake_ = std::move(wake);
    }
    if (!on) work();
}
void App::work() {
    for (;;) {
        Job* j = nullptr;
        {
            std::lock_guard lk(job_mu_);
            if (queue_.empty()) return;
            j = queue_.front();
            queue_.erase(queue_.begin());
        }
        auto a = now(*j->name, *j->arg);
        std::lock_guard lk(job_mu_);
        j->answer = std::move(a), j->done = true;
        job_cv_.notify_all();
    }
}
bool App::busy() {
    {
        std::lock_guard lk(touch_mu_);
        if (!touches_.empty()) return true;
    }
    std::lock_guard lk(mu_);
#ifdef FEDITOR_SIM
    if (drive_.on()) return true;
#endif
    return e_.opened() && (awake_ > 0 || !e_.ready());
}

std::string App::run(const std::string& name, const std::string& arg) {
    if (name == "state") return state();
    if (name == "open") return open(arg);
    if (name == "profile") {
        e_.profile(std::atoi(arg.c_str()));
        pixels_ = e_.tuning().pixels;
        return good();
    }
    if (name == "fps") return want_fps_ = std::clamp(std::atoi(arg.c_str()), 20, 120), good();
    if (name == "image") { // view in metres|share of the pixels %|scripts of the map 0 / 1; 0 or nothing: as the quality says
        // |shadows 0..3|PBR 0 / 1|relief|reflections|samples for smooth edges; -1: as the quality says
        const auto v = split(arg);
        e_.profile(e_.profile());
        if (const float m = num(v, 0); m > 0) e_.tuning().view = std::clamp(m, 150.f, 2000.f);
        pixels_ = num(v, 1) > 0 ? std::clamp(num(v, 1) / 100.f, 0.3f, 1.f) : e_.tuning().pixels;
        e_.scripts_on = num(v, 2, 1) != 0;
        auto& t = e_.tuning();
        if (const int k = static_cast<int>(num(v, 3, -1)); k >= 0) t.shadows = std::min(k, 3);
        if (const int k = static_cast<int>(num(v, 4, -1)); k >= 0) t.rich = k != 0;
        if (const int k = static_cast<int>(num(v, 5, -1)); k >= 0) t.relief = k != 0;
        if (const int k = static_cast<int>(num(v, 6, -1)); k >= 0) t.mirror = k != 0;
        if (const int k = static_cast<int>(num(v, 7, -1)); k >= 0) t.smooth = std::min(k, 8);
        t.relief = t.relief && t.rich, t.mirror = t.mirror && t.rich;
        return good();
    }
    if (name == "memory") { // the system asks for some
        if (e_.opened() && !draft_waits_) (void)ed_.keep_draft(draft());
        e_.free_memory(arg == "all");
        return good();
    }
    if (!e_.opened()) return fail("no map");
    if (name == "thumb") {
        std::vector<std::uint8_t> px;
        const auto r = e_.thumb(arg, 128, px);
        return r == Engine::Thumb::wait ? "wait" : r == Engine::Thumb::none ? "" : std::string(px.begin(), px.end());
    }
    if (name == "drive") return drive(split(arg));
    if (name == "plan") return plan().picture(); // (not JSON: see Plan)
    if (name == "trip_way") { // of one of `places`, before it is chosen
        const auto r = plan().route(std::atoi(arg.c_str()));
        return way(r ? &*r : nullptr);
    }
    if (name == "departures") { // of that trip of `places`: minutes of the day, line, tour, days (bits)
        Json j;
        j.obj().arr("list");
        for (const auto& d : plan().departures(std::atoi(arg.c_str()))) j.obj().put("at", d.at).put("line", d.line).put("tour", d.tour).put("days", d.days).end();
        return j.end(']').end().str();
    }
    if (name == "places") { // where one can start: entry points, and the trips of the timetable
        auto& p = plan();
        Json j;
        j.obj().put("ok", true).put("ready", p.timetable_read()).put("percent", p.percent()).arr("entries");
        for (std::size_t i = 0; i < e_.scene().global().entrypoints.size(); ++i) {
            const auto at = e_.scene().entry(i);
            j.obj().put("name", e_.scene().global().entrypoints[i].name).put("x", at.x).put("y", at.y).end();
        }
        j.end(']').arr("trips");
        for (const auto& t : p.trips()) j.obj().put("line", t.line).put("terminus", t.terminus).put("first", t.first).put("last", t.last).put("name", t.name).put("stops", t.stops).put("tours", t.tours).end();
        return j.end(']').end().str();
    }
    if (name == "close") {
        (void)drive({"stop"});
        if (!draft_waits_) (void)ed_.keep_draft(draft());
        ed_.clear();
        plan_ = nullptr;
        e_.close();
        {
            const auto make = ed_.make_crossing;
            const auto note = ed_.crossing_note;
            ed_.~Editor(), new (&ed_) Editor(e_);
            ed_.make_crossing = make, ed_.crossing_note = note;
        } // (nothing of this map stays: undo, ids)
        e_.fingers = &ed_;
        map_.clear();
        return good();
    }
    if (name == "pause") {
        (void)drive({"pause", "1"});
        if (draft_waits_ && !ed_.changed()) return good();
        if (kept_ == ed_.edits()) return good();
        if (!ed_.keep_draft(draft())) return fail("draft");
        draft_waits_ = false, kept_ = ed_.edits();
        return good();
    }
    if (name == "draft") {
        draft_waits_ = false;
        if (arg == "yes") return good(ed_.load_draft(draft()));
        std::error_code ec;
        fs::remove_all(draft(), ec);
        return good();
    }
    if (name == "save") {
        std::string error, backup;
        const bool ok = ed_.save(error, backup);
        if (ok) {
            std::error_code ec;
            fs::remove_all(draft(), ec);
            kept_ = ed_.edits();
        }
        return Json().obj().put("ok", ok).put("error", error).put("backup", vfs::real_location(backup)).end().str();
    }
    if (name == "tool") {
        static constexpr const char* const k[] = {"look", "place", "street", "join", "cross", "raise", "lower", "smooth", "level"};
        for (int i = 0; i < 8; ++i)
            if (arg == k[i]) ed_.tool = static_cast<Tool>(i);
        ed_.crossing.there = false;
        return good();
    }
    if (name == "file") return ed_.place_file = arg, good();
    if (name == "brush") return ed_.brush = std::clamp(num({arg}, 0, 12), 2.f, 120.f), good();
    if (name == "strength") return ed_.strength = std::clamp(num({arg}, 0, 1), 0.05f, 10.f), good();
    if (name == "turning") return ed_.turning = arg != "0", good();
    if (name == "snap") return ed_.snap = arg != "0", good();
    if (name == "undo") return good(ed_.undo());
    if (name == "redo") return good(ed_.redo());
    if (name == "erase") return good(ed_.erase());
    if (name == "duplicate") return good(ed_.duplicate());
    if (name == "fill") return good(ed_.fill());
    if (name == "join") return ed_.tool = Tool::join, ed_.join_from_selected(), good(ed_.join.from);
    if (name == "cross") return ed_.cross_options(arg), good(ed_.crossing.ok);
    if (name == "clear") return ed_.clear(), good();
    const auto v = split(arg);
    if (name == "move") { // as seen from the camera: right, ahead, up
        const float y = e_.orbit.yaw * k_deg, r = num(v, 0), f = num(v, 1);
        return good(ed_.move_by(std::cos(y) * r + std::sin(y) * f, -std::sin(y) * r + std::cos(y) * f, num(v, 2)));
    }
    if (name == "turn") return good(ed_.turn_by(num(v, 0), num(v, 1), num(v, 2)));
    if (name == "street") return good(ed_.set_street(num(v, 0), num(v, 1), num(v, 2), num(v, 3)));
    if (name == "align") return good(ed_.align_ground(arg != "0"));
    if (name == "labels") return good(ed_.set_labels(split(arg, '\n')));
    if (name == "look_at") {
        const auto& s = ed_.selected();
        if (s.kind != Kind::none) e_.look_at(s.at, std::min(e_.orbit.dist, 60.f));
        return good();
    }
    if (name == "view") { // tilt and north again
        e_.orbit.tilt = num(v, 0, 45);
        if (v.size() > 1) e_.orbit.yaw = num(v, 1);
        return good();
    }
    if (name == "go") { // a place of the map, as a share of its width and height
        const auto keys = e_.scene().tiles();
        if (keys.empty()) return good(false);
        float x, y, size;
        const auto k = keys[static_cast<std::size_t>(std::clamp(std::atoi(arg.c_str()), 0, static_cast<int>(keys.size()) - 1))];
        e_.scene().corner(k, x, y, size);
        e_.look_at({x + size / 2, y + size / 2, 0}, 200);
        return good();
    }
    if (name == "tiles") { // for the little map
        Json j;
        j.obj().arr("tiles");
        for (const auto& k : e_.scene().tiles()) j.arr().put(nullptr, k.x).put(nullptr, k.y).end(']');
        return j.end(']').end().str();
    }
    return fail("unknown command " + name);
}

std::string App::open(const std::string& map) {
    std::string error;
    if (e_.opened()) run("close", "");
    const fs::path cfg = fs::path(k_root) / "maps" / omsi::text_path(map) / "global.cfg";
    if (!e_.open(k_root, cfg, error)) return fail(error);
    map_ = map, kept_ = 0;
    const int d = ed_.draft_state(draft());
    draft_waits_ = d != 0;
    const auto& g = e_.scene().global();
    return Json().obj().put("ok", true).put("name", g.friendly_name.empty() ? map : g.friendly_name).put("tiles", e_.scene().tiles().size()).put("draft", d).end().str();
}

void App::axes(float steer, float throttle, float brake) {
#ifdef FEDITOR_SIM
    drive_.axes(steer, throttle, brake);
#else
    (void)steer, (void)throttle, (void)brake;
#endif
}
void App::key(const std::string& action, bool down) {
#ifdef FEDITOR_SIM
    drive_.key(action, down);
#else
    (void)action, (void)down;
#endif
}
// start|<.bus> [|entry|i or |trip|i], stop, state [|metres], camera|0 (the next kind) or 1 / -1, ahead, sight|angle %|speed %|home, pause|0 / 1, hour|h, traffic|cars|people, bump|0 / 1,
// date|y|m|d, go|entry|i, go|trip|i[|departure], go|at|x|y, trip|i[|departure] (-1: none), way, sky|0 / 1, road, repair, has|action..., keys, signs, sign|i|line, paints, paint|name
Plan& App::plan() {
    if (drive_off() && plan_ && plan_edits_ != ed_.edits()) plan_ = nullptr; // (the map was changed since)
    if (!plan_) plan_ = std::make_unique<Plan>(e_.scene(), e_.orbit.at), plan_edits_ = ed_.edits();
    return *plan_;
}
// A trip's way on the map, and its stops
std::string App::way(const Route* r) {
    Json j;
    j.obj().put("ok", r != nullptr);
    if (r) {
        j.put("line", r->line).put("terminus", r->terminus).put("length", r->length).arr("way");
        for (const auto& p : r->way) j.put(nullptr, static_cast<double>(std::round(p.x * 10)) / 10).put(nullptr, static_cast<double>(std::round(p.y * 10)) / 10);
        j.end(']').arr("stops");
        for (const auto& s : r->stops) j.obj().put("name", s.name).put("x", s.x).put("y", s.y).put("along", s.along).put("due", s.due).end();
        j.end(']');
    }
    return j.end().str();
}
std::string App::drive(const std::vector<std::string>& v) {
#ifdef FEDITOR_SIM
    const std::string what = v.empty() ? "state" : v[0];
    if (what == "start") {
        std::string error;
        (void)plan();
        ed_.clear();
        const auto bus = std::string(k_root) + "/" + (v.size() > 1 ? v[1] : std::string());
        if (!drive_.start(bus, fs::path(k_root) / "maps" / omsi::text_path(map_), error)) return fail(error);
        e_.fingers = &drive_;
        if (v.size() > 3 && v[2] == "entry") drive_.go_entry(static_cast<int>(num(v, 3)));
        else if (v.size() > 3 && v[2] == "trip") drive_.go_trip(plan(), static_cast<int>(num(v, 3)), true, static_cast<int>(num(v, 4, -1)));
    } else if (what == "stop") {
        drive_.stop();
        e_.fingers = &ed_;
    } else if (what == "camera") drive_.camera(static_cast<int>(num(v, 1)));
    else if (what == "ahead") drive_.look_ahead();
    else if (what == "look") drive_.look_side(static_cast<int>(num(v, 1)));
    else if (what == "sight") drive_.sight({std::clamp(num(v, 1, 100), 60.f, 150.f) / 100.f, std::clamp(num(v, 2, 100), 20.f, 300.f) / 100.f, num(v, 3, 1) != 0});
    else if (what == "bump") drive_.bump(num(v, 1, 1) != 0);
    else if (what == "repair") drive_.repair();
    else if (what == "sign") {
        if (!drive_.sign(static_cast<int>(num(v, 1)), v.size() > 2 ? v[2] : std::string())) return fail("sign");
    } else if (what == "paint") {
        if (v.size() < 2 || !drive_.paint(v[1])) return fail("paint");
    } else if (what == "has") { // has|action|action...: those of them that this bus answers
        Json j;
        j.obj().put("ok", true).arr("has");
        for (std::size_t k = 1; k < v.size(); ++k)
            if (drive_.has_key(v[k])) j.put(nullptr, v[k]);
        return j.end(']').end().str();
    } else if (what == "keys" || what == "signs" || what == "paints") {
        std::string now;
        const auto list = what == "keys" ? drive_.keys() : what == "signs" ? drive_.signs() : drive_.paints(now);
        Json j;
        j.obj().put("ok", true).put("now", now).arr("list");
        for (const auto& s : list) j.put(nullptr, s);
        return j.end(']').end().str();
    } else if (what == "way") return way(drive_.route());
    else if (what == "go") {
        const int i = static_cast<int>(num(v, 2, -1));
        if (v.size() > 3 && v[1] == "at") drive_.go_at(num(v, 2), num(v, 3)); // the street nearest to there
        else if (v.size() < 3 || !(v[1] == "entry" ? drive_.go_entry(i) : drive_.go_trip(plan(), i, true, static_cast<int>(num(v, 3, -1))))) return fail("place");
    } else if (what == "trip") drive_.go_trip(plan(), static_cast<int>(num(v, 1, -1)), false, static_cast<int>(num(v, 2, -1))); // (only shown, and followed from here)
    else if (what == "date") drive_.set_date(static_cast<int>(num(v, 1)), static_cast<int>(num(v, 2, 1)), static_cast<int>(num(v, 3, 1)));
    else if (what == "sky") drive_.set_sky(num(v, 1, 1) != 0);
    else if (what == "pause") drive_.set_paused(num(v, 1) != 0);
    else if (what == "hour") drive_.set_hour(std::clamp(num(v, 1, 10), 0.f, 23.99f));
    else if (what == "traffic") drive_.set_traffic(std::clamp(static_cast<int>(num(v, 1)), 0, 60), num(v, 2, 1) != 0);
    else if (what == "road") drive_.back_on_road();
    else if (what == "at") drive_.put(num(v, 1), num(v, 2), num(v, 3));
    const auto r = drive_.report();
    static constexpr const char* const k[] = {"off", "roads", "bus", "driving", "failed"};
    Json j;
    j.obj().put("ok", true).put("state", k[static_cast<int>(drive_.state())]).put("kmh", r.kmh).put("rpm", r.rpm).put("engine", r.engine).put("power", r.power).put("starting", r.starting);
    j.put("sound", r.sound).put("cars", r.cars).put("people", r.people).put("riders", r.riders).put("getting_off", r.getting_off).put("lanes", r.lanes).put("view", r.view);
    j.put("step_ms", r.step_ms).put("fps", fps_).put("ms", ms_).put("x", r.x).put("y", r.y).put("z", r.z).put("heading", r.heading).put("hour", r.hour).put("stop", r.stop).put("stop_m", r.stop_m);
    j.put("blink", r.blink).put("gear", r.gear ? std::string(1, r.gear) : std::string()).put("hand_brake", r.hand_brake).put("side", r.side).put("dipped", r.dipped).put("high", r.high);
    j.put("next", r.next).put("off_m", r.off_m).put("timed", r.timed).put("late", r.late).put("done_m", r.done_m).put("trip", drive_.route() ? drive_.route()->line + "|" + drive_.route()->terminus : std::string());
    if (plan_) j.put("plan", plan_->version()).put("percent", plan_->percent());
    if (v.size() > 1 && what == "state") { // state|metres: and the cars round the bus
        j.arr("round");
        for (const float q : drive_.round(num(v, 1))) j.put(nullptr, static_cast<double>(std::round(q)));
        j.end(']');
    }
    j.put("cabin", r.cabin).put("doors", static_cast<int>(r.doors));
    return j.end().str();
#else
    (void)v;
    return fail("no simulation");
#endif
}
std::string App::buses() const {
    Json j;
    j.obj().arr("buses");
    std::vector<vfs::Entry> dirs, files;
    const std::string at = std::string(k_root) + "/Vehicles";
    vfs::list(at, dirs);
    for (const auto& d : dirs) {
        if (!d.dir || !vfs::list(at + "/" + d.name, files)) continue;
        for (const auto& f : files) {
            if (f.dir || !ends(f.name, ".bus")) continue;
            // (its [friendlyname]: maker, type and colours, three lines)
            std::ifstream in(at + "/" + d.name + "/" + f.name);
            std::string line, name;
            for (int n = 0; n < 400 && std::getline(in, line); ++n) {
                if (line.rfind("[friendlyname]", 0) != 0) continue;
                for (int k = 0; k < 2 && std::getline(in, line); ++k) {
                    while (!line.empty() && static_cast<unsigned char>(line.back()) <= ' ') line.pop_back();
                    if (!line.empty()) name += (name.empty() ? "" : " ") + line;
                }
                break;
            }
            j.obj().put("file", "Vehicles/" + d.name + "/" + f.name).put("name", name.empty() ? f.name : name).end();
        }
    }
    return j.end(']').end().str();
}

std::string App::found() const {
    Json j;
    j.obj().put("ok", have_).put("files", found_.files).put("folders", found_.folders).put("seconds", scan_s_);
    const std::string omsi = k_root;
    j.put("maps", count_in(omsi + "/maps", "global.cfg", 1)).put("buses", count_in(omsi + "/Vehicles", ".bus", 1));
    j.put("objects", count_in(omsi + "/Sceneryobjects", ".sco", 4)).put("streets", count_in(omsi + "/Splines", ".sli", 4));
    j.put("omsi", !found_.roots.empty());
    j.arr("missing");
    for (const char* d : {"maps", "Sceneryobjects", "Splines", "Vehicles", "Texture", "Fonts"}) {
        std::vector<vfs::Entry> v;
        if (!vfs::list(omsi + "/" + d, v) || v.empty()) j.put(nullptr, d);
    }
    j.end(']');
    const auto list = [&](const char* k, const std::vector<std::string>& v, bool where) {
        j.arr(k);
        for (std::size_t i = 0; i < v.size() && i < 300; ++i) j.put(nullptr, where ? vfs::real_location(v[i]) : v[i]);
        j.end(']');
    };
    j.arr("roots");
    for (const auto& r : found_.roots) j.obj().put("path", vfs::real_location(r.path)).put("game", r.game).end();
    j.end(']');
    list("zips", found_.zips_opened, true), list("bad", found_.zips_bad, true), list("archives", found_.other_archives, true);
    list("proton_maps", found_.proton_maps, true), list("proton_buses", found_.proton_buses, true);
    return j.end().str();
}
std::string App::maps() const {
    Json j;
    j.obj().arr("maps");
    auto v = om::list_omsi_maps(k_root);
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return vfs::fold(a.friendly) < vfs::fold(b.friendly); });
    for (const auto& m : v) {
        std::error_code ec;
        j.obj().put("folder", m.folder).put("name", m.friendly).put("tiles", m.tiles).put("draft", fs::exists(files_ / "draft" / m.folder / "list.txt", ec));
        j.put("picture", omsi::path_utf8(m.picture)).put("zip", vfs::read_only(omsi::path_utf8(m.dir) + "/global.cfg")).end();
    }
    return j.end(']').end().str();
}
std::string App::folder(const std::string& rel) const {
    std::vector<vfs::Entry> v;
    const std::string dir = std::string(k_root) + "/" + rel;
    vfs::list(dir, v);
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.dir != b.dir ? a.dir : vfs::fold(a.name) < vfs::fold(b.name); });
    Json j;
    j.obj().arr("dirs");
    for (const auto& e : v)
        if (e.dir && (count_in(dir + "/" + e.name, ".sco", 3) || count_in(dir + "/" + e.name, ".sli", 3))) j.put(nullptr, e.name);
    j.end(']').arr("files");
    for (const auto& e : v)
        if (!e.dir && (ends(e.name, ".sco") || ends(e.name, ".sli"))) j.put(nullptr, e.name);
    return j.end(']').end().str();
}
std::string App::search(const std::string& kind, const std::string& words) const {
    const bool street = kind == "street";
    std::vector<std::string> want, out;
    std::stringstream in(vfs::fold(words));
    for (std::string w; in >> w;) want.push_back(w);
    const auto walk = [&](const auto& self, const std::string& rel, int deep) -> void {
        std::vector<vfs::Entry> v;
        if (out.size() >= 2000 || !vfs::list(std::string(k_root) + "/" + rel, v)) return;
        for (const auto& e : v) {
            const std::string p = rel + "/" + e.name;
            if (e.dir) {
                if (deep > 0) self(self, p, deep - 1);
            } else if (ends(e.name, street ? ".sli" : ".sco") && out.size() < 2000) {
                const auto f = vfs::fold(p);
                if (std::all_of(want.begin(), want.end(), [&](const auto& w) { return f.find(w) != std::string::npos; })) out.push_back(p);
            }
        }
    };
    walk(walk, street ? "Splines" : "Sceneryobjects", 5);
    // what the last word may go on as: the words of what was found, the commonest first
    std::map<std::string, int> as;
    if (!want.empty())
        for (const auto& f : out) {
            std::set<std::string> once;
            std::string w;
            const auto low = vfs::fold(f.substr(f.find('/') + 1, f.size() - 4 - f.find('/') - 1)) + " ";
            for (const char c : low) {
                if (std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80) w += c;
                else {
                    if (w.size() > want.back().size() && w.starts_with(want.back())) once.insert(w);
                    w.clear();
                }
            }
            for (const auto& x : once) ++as[x];
        }
    std::vector<std::pair<int, std::string>> best;
    for (const auto& [w, n] : as) best.push_back({-n, w});
    std::sort(best.begin(), best.end());
    // those whose own name begins so come first
    if (!want.empty())
        std::stable_partition(out.begin(), out.end(), [&](const auto& f) { return vfs::fold(f.substr(f.rfind('/') + 1)).starts_with(want[0]); });
    Json j;
    j.obj().arr("files");
    for (std::size_t i = 0; i < out.size() && i < 200; ++i) j.put(nullptr, out[i]);
    j.end(']').arr("words");
    for (std::size_t i = 0; i < best.size() && i < 8; ++i) j.put(nullptr, best[i].second);
    return j.end(']').put("more", out.size() > 200).end().str();
}
// What the map asks for and the folder does not have
std::string App::check(const std::string& map) const {
    const auto g = om::load_global_map(fs::path(k_root) / "maps" / omsi::text_path(map) / "global.cfg");
    if (!g) return fail("global.cfg");
    std::map<std::string, int> missing;
    std::set<std::string> seen;
    int tiles = 0;
    const auto need = [&](const fs::path& p) {
        if (p.empty()) return;
        auto s = omsi::path_utf8(p);
        if (const auto it = missing.find(s); it != missing.end()) return void(++it->second);
        if (!seen.insert(s).second) return;
        vfs::Entry e;
        if (!vfs::stat(s, e)) missing[s] = 1;
    };
    for (const auto& t : g->tiles) {
        vfs::Entry e;
        if (!vfs::stat(omsi::path_utf8(t.tile_path), e)) {
            ++missing[omsi::path_utf8(t.tile_path)];
            continue;
        }
        const auto d = om::load_map_tile(t.tile_path, k_root);
        om::invalidate_map_tile_cache(t.tile_path); // (a big map whole does not fit in a phone)
        if (!d) continue;
        ++tiles;
        for (const auto& o : d->objects) need(o.sco_path);
        for (const auto& o : d->attachments) need(o.sco_path);
        for (const auto& o : d->spline_attachments) need(o.sco_path);
        for (const auto& s : d->splines) {
            if (!seen.count(omsi::path_utf8(s.sli_path))) // (and its pictures)
                if (const auto def = omsi::spline::load_sli_shared(s.sli_path))
                    for (const auto& t : def->textures)
                        if (!t.empty() && !omsi::gfx::dx12::resolve_texture_path(s.sli_path, t, k_root)) ++missing[omsi::path_utf8(s.sli_path.parent_path()) + "/texture/" + t];
            need(s.sli_path);
        }
    }
    std::vector<std::pair<std::string, int>> v(missing.begin(), missing.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    Json j;
    j.obj().put("ok", true).put("tiles", tiles).put("used", seen.size()).put("missing", v.size()).arr("files");
    for (std::size_t i = 0; i < v.size() && i < 400; ++i) j.put(nullptr, v[i].first.substr(std::min(v[i].first.size(), std::string_view(k_root).size() + 1)));
    return j.end(']').end().str();
}
std::string App::state() {
    Json j;
    double mb = 0;
    process_mb(mb);
    j.obj().put("open", e_.opened()).put("map", map_).put("fps", fps_).put("ms", ms_).put("mb", mb).put("profile", e_.profile()).put("old_card", caps.es2);
    j.put("gl_mb", static_cast<double>(e_.memory_used()) / 1048576.0);
    if (e_.opened()) {
#ifdef FEDITOR_SIM
        j.put("driving", drive_.state() != Drive::State::off && drive_.state() != Drive::State::failed);
#endif
        const auto& s = e_.renderer().stats();
        j.put("ready", e_.ready()).put("tiles", s.tiles).put("triangles", s.triangles).put("tool", static_cast<int>(ed_.tool)).put("file", ed_.place_file);
        j.put("undo", ed_.can_undo()).put("redo", ed_.can_redo()).put("changed", ed_.changed()).put("yaw", e_.orbit.yaw).put("draft_waits", draft_waits_);
        const auto k = e_.scene().tile_at(e_.orbit.at.x, e_.orbit.at.y);
        j.put("tx", k.x).put("ty", k.y);
        if (ed_.tool == Tool::join) j.obj("join").put("from", ed_.join.from).put("n", ed_.join.n).put("why", ed_.join.why).end();
        if (const auto& x = ed_.crossing; x.n)
            j.obj("cross").put("n", x.n).put("there", x.there).put("ok", x.ok).put("why", x.why).put("options", x.options).put("arms", x.arms).put("lanes", x.lanes).put("walks", x.walks).put("posts", x.posts).end();
        const auto& q = ed_.selected();
        if (q.kind != Kind::none) {
            j.obj("sel").put("id", q.id).put("street", q.kind == Kind::spline).put("movable", q.movable).put("name", q.name).put("file", q.file);
            j.put("yaw", q.yaw).put("pitch", q.pitch).put("bank", q.bank).put("z", q.at.z).put("length", q.length).put("radius", q.radius).end();
        }
    }
    return j.end().str();
}
} // namespace feditor
