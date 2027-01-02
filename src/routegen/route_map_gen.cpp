#include "omsi/options.hpp"
#include "omsi/route_map_gen.hpp"

#include "omsi/cfg_document.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "omsi/editor_omsi_tools.hpp"
#include "omsi/fs_cow.hpp"
#include "omsi/gen_speed.hpp"
#include "omsi/http_client.hpp"
#include "omsi/junction_gen.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_elsewhere.hpp"
#include "omsi/map_restore_points.hpp"
#include "omsi/map_tile_editor.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/street_tools.hpp"
#include "omsi/game_text.hpp"
#include "omsi/tt_hof.hpp"
#include "omsi/tt_loader.hpp"
#include "routegen/ai_source.hpp"
#include "routegen/aerial_cross.hpp"
#include "omsi/map_share.hpp"
#include "omsi/map_update.hpp"
#include "routegen/crossing_fit.hpp"
#include "routegen/cross_case.hpp"
#include "routegen/art.hpp"
#include "routegen/house_ground.hpp"
#include "routegen/signs.hpp"
#include "routegen/metro_art.hpp"
#include "routegen/shop_fronts.hpp"
#include "omsi/street_tools.hpp"
#include "routegen/photo_read.hpp"
#include "routegen/city_models.hpp"
#include "routegen/place_data.hpp"
#include "routegen/webp_lossless.hpp"
#include "routegen/spline_pack.hpp"
#include "routegen/lane_check.hpp"
#include "routegen/line_follow.hpp"
#include "routegen/hong_kong.hpp"
#include "routegen/stop_bays.hpp"
#include "routegen/bus_bays.hpp"
#include "routegen/stop_marks.hpp"
#include "routegen/stop_models.hpp"
#include "routegen/bents.hpp"
#include "routegen/rail_decks.hpp"
#include "routegen/extend.hpp"
#include "routegen/resume.hpp"
#include "routegen/decor_shapes.hpp"
#include "routegen/edges.hpp"
#include "routegen/dem_world.hpp"
#include "routegen/ground_art.hpp"
#include "routegen/ground_kinds.hpp"
#include "routegen/land_cover.hpp"
#include "routegen/places.hpp"
#include "routegen/footprints.hpp"
#include "routegen/forest_shape.hpp"
#include "routegen/fronts.hpp"
#include "routegen/tall_fronts.hpp"
#include "routegen/house_shapes.hpp"
#include "routegen/volumes.hpp"
#include "routegen/look_rules.hpp"
#include "routegen/own_line.hpp"
#include "routegen/rooftop.hpp"
#include "routegen/street_look.hpp"
#include "routegen/zone.hpp"
#include "editor/editor_ground.hpp"
#include "routegen/graph.hpp"
#include "routegen/gtfs_times.hpp"
#include "routegen/route_arrows.hpp"
#include "routegen/route_edits.hpp"
#include "routegen/ground_press.hpp"
#include "routegen/hung_rim.hpp"
#include "routegen/isles.hpp"
#include "routegen/rail_level.hpp"
#include "routegen/yard_stops.hpp"
#include "routegen/route_map_gen_wires.hpp"
#include "routegen/seafront.hpp"
#include "routegen/crossing_gear.hpp"
#include "routegen/footways.hpp"
#include "routegen/light_posts.hpp"
#include "routegen/route_signs.hpp"
#include "routegen/station_shapes.hpp"
#include "routegen/fuel_station.hpp"
#include "routegen/signal_models.hpp"
#include "editor/junction_posts.hpp"
#include "routegen/lamp_looks.hpp"
#include "routegen/corner_things.hpp"
#include "routegen/name_plates.hpp"
#include "routegen/street_rules.hpp"
#include "routegen/smooth.hpp"
#include "o3d/o3d_loader.hpp"
#include "ui/i18n.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <climits>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <cwchar>
#include <iomanip>
#include <deque>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <locale>
#include <map>
#include <mutex>
#include <queue>
#include <span>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace omsi::routegen {

namespace fs = std::filesystem;
using omsi::ui::i18n::tr_lit;

namespace {

void clear_hk_api_key(std::string& key) {
#ifdef _WIN32
    if (!key.empty()) SecureZeroMemory(key.data(), key.size());
#else
    for (volatile char* c = key.data(), *e = c + key.size(); c != e; ++c) *c = 0;
#endif
    key.clear();
}

} // namespace

// ---- the job ----

Job& global_job() {
    static Job j;
    return j;
}
Job::~Job() {
    closing_ = running_.load();
    cancel_ = true;
    if (th_.joinable()) th_.join();
}
// Where the downloads are kept: beside OMSI, or in the user's own folder where Windows does not let that one be written to
// (a folder made by a program that ran as administrator): nothing came of the photos and the heights there.
static fs::path usable_cache(const fs::path& usual) {
    const auto writes = [](const fs::path& dir) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        const fs::path f = dir / "feditor_prueba.tmp";
        std::ofstream o(f, std::ios::binary | std::ios::trunc);
        o << 'x';
        o.close();
        const bool ok = static_cast<bool>(o);
        fs::remove(f, ec);
        return ok;
    };
    if (writes(usual) && writes(usual / "dem") && writes(usual / "aerial")) return {};
    wchar_t home[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", home, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    const fs::path other = fs::path(home) / L"Feditor" / L"osm";
    if (!writes(other)) return {};
    log::warn("routegen: the downloads' folder beside OMSI cannot be written to: they are kept in the user's own");
    return other;
}

bool Job::start(const Options& opt) {
    if (running_) return false;
    if (th_.joinable()) th_.join();
    cancel_ = false;
    opt_ = opt;
    {
        std::lock_guard<std::mutex> lk(mu_);
        snap_ = {};
        snap_.running = true;
        ready_.clear();
    }
    running_ = true;
    th_ = std::thread([this] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        try {
            if (opt_.cache_dir.empty()) opt_.cache_dir = usable_cache(opt_.omsi_root / ".feditor" / "osm");
            run_generation(opt_, *this);
            gen_speed::ended(snapshot().done);
        } catch (const std::exception& e) {
            gen_speed::ended(false);
            log::error("routegen: stopped at \"" + snapshot().stage + "\": " + e.what());
            edit([&](Snapshot& s) {
                s.failed = true;
                s.error = e.what();
            });
        }
        clear_hk_api_key(opt_.hk_3d_api_key);
        if (SUCCEEDED(co)) CoUninitialize();
        edit([&](Snapshot& s) {
            s.running = false;
            s.cancelled = cancel_ && !s.done;
        });
        running_ = false;
    });
    return true;
}
Snapshot Job::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    return snap_;
}
std::vector<ReadyTile> Job::take_ready() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<ReadyTile> r;
    r.swap(ready_);
    return r;
}
void Job::set(const std::string& stage) {
    log::info("routegen: " + stage);
    edit([&](Snapshot& s) { s.stage = stage; });
}
void Job::note(const std::string& n) {
    log::info("routegen note: " + n);
    edit([&](Snapshot& s) {
        if (s.notes.size() < 40) s.notes.push_back(n);
    });
}

namespace {

constexpr double kPi = 3.14159265358979323846;

unsigned hash_of(std::int64_t a, std::int64_t b = 0) {
    std::uint64_t x = static_cast<std::uint64_t>(a) * 0x9E3779B97F4A7C15ull ^ (static_cast<std::uint64_t>(b) + 0x7F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31;
    x *= 0x94D049BB133111EBull;
    return static_cast<unsigned>(x ^ (x >> 29));
}

// for the files written byte by byte: Windows' code page, the one the game reads them in
std::string to_ansi(const std::string& u8) {
    std::string o = text::utf8_to_page(u8, text::game_page());
    for (char& c : o)
        if (c == '\r' || c == '\n') c = ' ';
    return o;
}
// a name of the map's (stop, line, destination), in UTF-8 with the letters the game can read: the same in every file
std::string game_name(const std::string& u8) {
    std::string o = text::game_name(u8);
    for (char& c : o)
        if (c == '\r' || c == '\n') c = ' ';
    return o;
}
// a file name out of any text (those of the western alphabet as they always were: the maps already made have them)
std::string file_stem(const std::string& u8, std::size_t max = 40) {
    std::string o;
    for (const unsigned char c : text::fits(u8, 1252) ? text::utf8_to_page(u8, 1252) : text::to_latin(u8)) {
        if (std::isalnum(c) && c < 128) o += static_cast<char>(c);
        else if (!o.empty() && o.back() != '_') o += '_';
        if (o.size() >= max) break;
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    return o.empty() ? "x" : o;
}
// the one of a map's folder. A map of another alphabet made before it was read had "x", or what was left: it keeps it
std::string folder_stem(const std::string& folder, const fs::path& root, std::size_t max = 32) {
    const std::string now = file_stem(folder, max);
    if (text::fits(folder, 1252)) return now;
    std::string was;
    for (const unsigned char c : folder) {
        if (c < 128 && std::isalnum(c)) was += static_cast<char>(c);
        else if (!was.empty() && was.back() != '_') was += '_';
        if (was.size() >= max) break;
    }
    while (!was.empty() && was.back() == '_') was.pop_back();
    if (was.empty()) was = "x";
    std::error_code ec;
    const bool old = fs::exists(root / "maps" / fs::u8path(folder) / "global.cfg", ec) && fs::exists(root / "Splines" / ("feditor_" + was), ec) && !fs::exists(root / "Splines" / ("feditor_" + now), ec);
    return old ? was : now;
}

// A name Windows cannot put in its code page, a file it cannot be asked about: that thing is left out and the log says so,
// the rest of the map goes on.
void left_out(const std::string& what, const std::system_error& e) { log::warn("routegen: left out: " + what + ": " + e.what()); }
template <class F> void alone(const char* what, F&& f) {
    try {
        f();
    } catch (const std::system_error& e) {
        left_out(what, e);
    }
}

template <class F> void parallel(int n, int threads, const Job& job, F&& f) {
    std::atomic<int> next{0};
    std::vector<std::thread> v;
    for (int t = 0; t < (std::min)(n, threads); ++t)
        v.emplace_back([&] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            for (int i; (i = next++) < n && !job.cancelled();) {
                try {
                    f(i);
                } catch (const std::exception& e) {
                    log::warn(std::string("routegen: ") + e.what());
                }
            }
            if (SUCCEEDED(co)) CoUninitialize();
        });
    for (auto& t : v) t.join();
}

// ---- the ground: AWS / Mapzen "terrarium" pictures (free, the whole world), read point by point ----
class Dem {
public:
    // own: with the place's own measurement, where there is one (place_data.hpp)
    // world: which of the whole world's heights (dem_world.hpp): 0 Terrarium, 1 Mapterhorn's, -1 the better one here
    Dem(fs::path cache, bool own, int world = 0) : dir_(std::move(cache)), own_(own), world_(world) {}
    void need(double lat, double lon) {
        double fx = 0, fy = 0;
        here_ = here_ || in_hong_kong(lat, lon);
        want_.insert(key(lat, lon, fx, fy));
        for (const double d : {0.002, 0.008, 0.014}) want_.insert(key(lat + d, lon + d, fx, fy)), want_.insert(key(lat - d, lon - d, fx, fy)); // (prepare_heights looks a kilometre and a half round)
    }
    int load(Job& job) {
        std::vector<std::pair<int, int>> v(want_.begin(), want_.end());
        for (const auto& k : v) img_[k];
        std::atomic<int> ok{0};
        std::error_code ec;
        fs::create_directories(dir_, ec);
        parallel(static_cast<int>(v.size()), 8, job, [&](int i) {
            const auto [x, y] = v[static_cast<std::size_t>(i)];
            const std::string name = std::to_string(kZ) + "_" + std::to_string(x) + "_" + std::to_string(y) + ".png";
            const fs::path f = dir_ / name;
            std::error_code e2;
            Image im;
            if (fs::exists(f, e2)) im = whole(f); // (one cut short by a download that broke off is fetched again)
            if (!im.ok()) im = fetch(kZ, x, y, f);
            if (!im.ok() && !job.cancelled()) im = from_above(x, y);
            if (im.ok()) ++ok;
            img_[{x, y}] = std::move(im); // (the slots exist already: no rehash between threads)
        });
        // (world_ 1: the map being enlarged stands on that one, whatever there is of its own now)
        if (own_ && here_ && world_ != 1 && !job.cancelled()) {
            auto g = std::make_unique<HongKongGround>();
            std::string err;
            if (g->load(dir_, [&job] { return job.cancelled(); }, err)) ground_ = std::move(g);
            else log::warn("routegen: Hong Kong's own ground could not be had (" + err + "): the world's instead");
        }
        if (own_ && world_ != 1 && !ground_ && !v.empty() && !job.cancelled()) load_fine(v, job);
        if (world_ != 0 && fine_.empty() && !ground_ && !v.empty() && !job.cancelled()) load_world(v, job, ok);
        if (fine_.empty() && !ground_ && ok > 0) fill_holes();
        if (!fine_.empty()) ok = (std::max)(ok.load(), 1);
        const int want = static_cast<int>(v.size());
        if (ok < want) log::warn("routegen: " + std::to_string(want - ok) + " of " + std::to_string(want) + " pictures of heights could not be had");
        return ok;
    }
    [[nodiscard]] bool bare() const { return ground_ != nullptr || !fine_.empty(); } // the ground itself, without what stands on it
    [[nodiscard]] bool fine() const { return !fine_.empty(); }
    [[nodiscard]] int world() const { return took_world_ ? 1 : 0; } // (what is added to the map later stands on the same)
    [[nodiscard]] double at(double lat, double lon) const { // (NaN: no data there)
        if (ground_)
            if (const double z = ground_->at(lat, lon); !std::isnan(z)) return z;
        double fx = 0, fy = 0;
        const auto k = key(lat, lon, fx, fy);
        if (!fine_.empty())
            if (const double z = fine_at(k, fx, fy); !std::isnan(z)) return z;
        const double px = fx * 256 - 0.5, py = fy * 256 - 0.5;
        const int x0 = static_cast<int>(std::floor(px)), y0 = static_cast<int>(std::floor(py));
        const double ax = px - x0, ay = py - y0;
        const double a = raw(k, x0, y0), b = raw(k, x0 + 1, y0), c = raw(k, x0, y0 + 1), d = raw(k, x0 + 1, y0 + 1);
        return (a * (1 - ax) + b * ax) * (1 - ay) + (c * (1 - ax) + d * ax) * ay;
    }

private:
    static constexpr int kZ = 14;
    // Mapterhorn (mapterhorn.com): the ground as each country has measured it from the air, put together. Where a picture
    // of this zoom exists there is such a survey; elsewhere it only has the world's 30 m (load_world).
    static constexpr int kFine = 512;
    using Fine = std::vector<float>;
    static bool read_fine(const std::string& t, Fine& o) {
        int w = 0, h = 0;
        std::vector<std::uint32_t> px;
        if (!read_webp_lossless(reinterpret_cast<const std::uint8_t*>(t.data()), t.size(), w, h, px) || w != kFine || h != kFine) return false;
        o.resize(px.size());
        for (std::size_t i = 0; i < px.size(); ++i) o[i] = static_cast<float>(((px[i] >> 16) & 255) * 256.0 + ((px[i] >> 8) & 255) + (px[i] & 255) / 256.0 - 32768.0);
        return true;
    }
    void load_fine(const std::vector<std::pair<int, int>>& v, Job& job) {
        std::vector<Fine> got(v.size());
        std::atomic<int> none{0}, lost{0};
        std::error_code ec;
        fs::create_directories(dir_ / "mapterhorn", ec);
        const auto one = [&](int i) {
            const auto [x, y] = v[static_cast<std::size_t>(i)];
            const std::string name = std::to_string(kZ) + "_" + std::to_string(x) + "_" + std::to_string(y);
            const fs::path f = dir_ / "mapterhorn" / (name + ".webp");
            auto& g = got[static_cast<std::size_t>(i)];
            {
                std::ifstream in(f, std::ios::binary);
                const std::string t{std::istreambuf_iterator<char>(in), {}};
                if (!t.empty() && read_fine(t, g)) return;
            }
            const std::string u = "https://tiles.mapterhorn.com/" + std::to_string(kZ) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".webp";
            for (int k = 0; k < 3 && !job.cancelled(); ++k) {
                if (k) std::this_thread::sleep_for(std::chrono::milliseconds(400 * k));
                const auto r = http::http_get(std::wstring(u.begin(), u.end()), L"User-Agent: Feditor (OMSI map editor)\r\n");
                if (r.status == 404 || r.status == 204) return void(++none);
                const std::string t(r.body.begin(), r.body.end());
                if (r.status != 200 || !read_fine(t, g)) continue;
                std::ofstream(f, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
                return;
            }
            g.clear(), ++lost;
        };
        parallel(static_cast<int>(v.size()), 8, job, one);
        const auto n = static_cast<int>(v.size());
        if (none + lost > 0) log::info("routegen: the country's own heights: " + std::to_string(n - none - lost) + " of " + std::to_string(n) + " pictures (" + std::to_string(lost.load()) + " did not come)");
        if (lost > 0 || (n - none) * 2 < n) return; // (half of a town on one survey and half on another: a step between them)
        for (std::size_t i = 0; i < v.size(); ++i)
            if (!got[i].empty()) fine_[v[i]] = std::move(got[i]);
    }
    // The world's 30 m from the same place, a picture for each 16 of ours: instead of ours, all of them or none. For a map
    // that stands on them already (world_ 1) only where they have none - the open sea - ours stay.
    void load_world(const std::vector<std::pair<int, int>>& v, Job& job, std::atomic<int>& ok) {
        constexpr int kUp = 2;
        std::map<std::pair<int, int>, HeightGrid> above;
        for (const auto& [x, y] : v) above[{x >> kUp, y >> kUp}];
        std::vector<std::pair<const std::pair<int, int>, HeightGrid>*> list;
        for (auto& a : above) list.push_back(&a);
        std::error_code ec;
        fs::create_directories(dir_ / "mapterhorn", ec);
        std::atomic<int> lost{0};
        parallel(static_cast<int>(list.size()), 4, job, [&](int i) {
            auto& [k, g] = *list[static_cast<std::size_t>(i)];
            const std::string at = std::to_string(kZ - kUp) + "/" + std::to_string(k.first) + "/" + std::to_string(k.second);
            const fs::path f = dir_ / "mapterhorn" / (std::to_string(kZ - kUp) + "_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".webp");
            const auto read = [&g = g](const std::string& t) { return !t.empty() && read_fine(t, g.z) && (g.n = kFine) > 0; };
            {
                std::ifstream in(f, std::ios::binary);
                if (read({std::istreambuf_iterator<char>(in), {}})) return;
            }
            const std::string u = "https://tiles.mapterhorn.com/" + at + ".webp";
            for (int n = 0; n < 3 && !job.cancelled(); ++n) {
                if (n) std::this_thread::sleep_for(std::chrono::milliseconds(400 * n));
                const auto r = http::http_get(std::wstring(u.begin(), u.end()), L"User-Agent: Feditor (OMSI map editor)\r\n");
                if (r.status == 404 || r.status == 204) return;
                const std::string t(r.body.begin(), r.body.end());
                if (r.status != 200 || !read(t)) continue;
                std::ofstream(f, std::ios::binary | std::ios::trunc).write(t.data(), static_cast<std::streamsize>(t.size()));
                return;
            }
            ++lost;
        });
        std::map<std::pair<int, int>, HeightGrid> cut;
        HeightScore ours, theirs;
        for (const auto& [x, y] : v) {
            HeightGrid g = part_of(above.at({x >> kUp, y >> kUp}), kUp, x, y, 256);
            look_at(theirs, g);
            if (const auto& im = img_.at({x, y}); im.ok()) {
                HeightGrid o;
                o.n = 256, o.z.resize(256 * 256);
                for (int j = 0; j < 256; ++j)
                    for (int i = 0; i < 256; ++i) o.z[static_cast<std::size_t>(j) * 256 + static_cast<std::size_t>(i)] = static_cast<float>(metres_in(im.at(i, j)));
                look_at(ours, o);
            }
            cut[{x, y}] = std::move(g);
        }
        const int all = static_cast<int>(v.size());
        const bool take = world_ == 1 ? lost == 0 : theirs.n == all && take_theirs(ours, theirs) || (no_height(ours.low) && theirs.n > 0); // (ours with holes: theirs wherever they came)
        char b[220];
        std::snprintf(b, sizeof(b), "routegen: the world's heights: %s (Terrarium %d of %d, lowest %.0f m, %.2f m rough; Mapterhorn %d, %.0f m, %.2f m)", take ? "Mapterhorn" : "Terrarium", ours.n, all, ours.low, ours.rough, theirs.n, theirs.low, theirs.rough);
        log::info(b);
        if (!take) return;
        int have = 0;
        for (auto& [k, g] : cut) { // (as pictures of the other kind: what reads them stays as it is)
            if (!g.ok()) {
                have += img_.at(k).ok();
                continue;
            }
            img_.at(k) = picture_of(g), ++have;
        }
        took_world_ = true, ok = have;
    }
    static Image picture_of(const HeightGrid& g) { // (256 x 256)
        Image im;
        im.w = im.h = 256;
        im.bgr.resize(256 * 256 * 3);
        for (std::size_t i = 0; i < g.z.size(); ++i) {
            const int q = (std::clamp)(static_cast<int>(std::lround((g.z[i] + 32768.0) * 256.0)), 0, 0xFFFFFF);
            im.bgr[i * 3 + 2] = static_cast<std::uint8_t>(q >> 16), im.bgr[i * 3 + 1] = static_cast<std::uint8_t>(q >> 8), im.bgr[i * 3] = static_cast<std::uint8_t>(q);
        }
        return im;
    }
    // What neither source knows, and the pictures that did not come: as high as what is beside it, never a pit.
    void fill_holes() {
        std::map<std::pair<int, int>, HeightGrid> m;
        for (const auto& [k, im] : img_) {
            auto& g = m[k];
            if (!im.ok()) continue;
            g.n = 256, g.z.resize(256 * 256);
            for (int j = 0; j < 256; ++j)
                for (int i = 0; i < 256; ++i) g.z[static_cast<std::size_t>(j) * 256 + static_cast<std::size_t>(i)] = static_cast<float>(metres_in(im.at(i, j)));
        }
        const std::size_t n = fill_nothing(m);
        if (!n) return;
        log::warn("routegen: heights: " + std::to_string(n) + " points nobody has measured, filled from beside them");
        for (const auto& [k, g] : m) img_[k] = picture_of(g);
    }
    [[nodiscard]] double fine_at(std::pair<int, int> k, double fx, double fy) const {
        const auto here = fine_.find(k);
        if (here == fine_.end()) return std::numeric_limits<double>::quiet_NaN();
        const auto raw = [&](int x, int y) {
            auto q = k;
            if (x < 0) --q.first, x += kFine;
            if (y < 0) --q.second, y += kFine;
            if (x >= kFine) ++q.first, x -= kFine;
            if (y >= kFine) ++q.second, y -= kFine;
            const auto it = q == k ? here : fine_.find(q);
            if (it != fine_.end()) return static_cast<double>(it->second[static_cast<std::size_t>(y) * kFine + static_cast<std::size_t>(x)]);
            const int cx = q.first == k.first ? x : q.first < k.first ? 0 : kFine - 1, cy = q.second == k.second ? y : q.second < k.second ? 0 : kFine - 1; // (none beside it: its own edge)
            return static_cast<double>(here->second[static_cast<std::size_t>(cy) * kFine + static_cast<std::size_t>(cx)]);
        };
        const double px = fx * kFine - 0.5, py = fy * kFine - 0.5;
        const int x0 = static_cast<int>(std::floor(px)), y0 = static_cast<int>(std::floor(py));
        const double ax = px - x0, ay = py - y0;
        return (std::max)(-20.0, (raw(x0, y0) * (1 - ax) + raw(x0 + 1, y0) * ax) * (1 - ay) + (raw(x0, y0 + 1) * (1 - ax) + raw(x0 + 1, y0 + 1) * ax) * ay);
    }
    static Image whole(const fs::path& f) {
        Image im = load_image(f);
        return im.w == 256 && im.h == 256 ? im : Image{};
    }
    static Image fetch(int z, int x, int y, const fs::path& f) {
        const std::string at = "/" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".png";
        std::error_code ec;
        for (int k = 0; k < 4; ++k) {
            const std::string u = (k % 2 ? "https://elevation-tiles-prod.s3.amazonaws.com/terrarium" : "https://s3.amazonaws.com/elevation-tiles-prod/terrarium") + at;
            if (k) std::this_thread::sleep_for(std::chrono::milliseconds(400 * k));
            const auto r = http::http_get(std::wstring(u.begin(), u.end()));
            if (r.status != 200 || r.body.empty()) continue;
            // (read from what came, never back from the disk: where the folder could not be written to, not one height was had)
            Image im = load_image(r.body);
            if (im.w != 256 || im.h != 256) continue;
            {
                std::ofstream o(f, std::ios::binary | std::ios::trunc);
                o.write(reinterpret_cast<const char*>(r.body.data()), static_cast<std::streamsize>(r.body.size()));
                o.close();
                if (o) return im;
            }
            fs::remove(f, ec); // (cut short: no disk left)
            return im;
        }
        return {};
    }
    static double metres_in(const Rgb& c) { return c.r * 256.0 + c.g + c.b / 256.0 - 32768.0; }
    // One that does not come, out of the coarser picture it is a part of: hills a little rounder, never a table at 0.
    Image from_above(int x, int y) const {
        for (int up = 1; up <= 3; ++up) {
            const int z = kZ - up, px = x >> up, py = y >> up;
            const fs::path f = dir_ / (std::to_string(z) + "_" + std::to_string(px) + "_" + std::to_string(py) + "." + std::to_string(x) + "_" + std::to_string(y) + ".png");
            const Image a = fetch(z, px, py, f);
            std::error_code ec;
            fs::remove(f, ec);
            if (!a.ok()) continue;
            Image im;
            im.w = im.h = 256;
            im.bgr.resize(256 * 256 * 3);
            const double part = 1.0 / (1 << up), x0 = (x - (px << up)) * 256.0 * part, y0 = (y - (py << up)) * 256.0 * part;
            for (int j = 0; j < 256; ++j)
                for (int i = 0; i < 256; ++i) {
                    const double qx = x0 + (i + 0.5) * part - 0.5, qy = y0 + (j + 0.5) * part - 0.5;
                    const int ix = static_cast<int>(std::floor(qx)), iy = static_cast<int>(std::floor(qy));
                    const double ax = qx - ix, ay = qy - iy;
                    const double q4[4]{metres_in(a.at(ix, iy)), metres_in(a.at(ix + 1, iy)), metres_in(a.at(ix, iy + 1)), metres_in(a.at(ix + 1, iy + 1))};
                    // (beside a point nobody has measured there is none either: no slope down into it)
                    const double h = std::any_of(q4, q4 + 4, no_height) ? -32768.0 : (q4[0] * (1 - ax) + q4[1] * ax) * (1 - ay) + (q4[2] * (1 - ax) + q4[3] * ax) * ay;
                    const int v = (std::clamp)(static_cast<int>(std::lround((h + 32768.0) * 256.0)), 0, 0xFFFFFF);
                    auto* q = &im.bgr[(static_cast<std::size_t>(j) * 256 + static_cast<std::size_t>(i)) * 3];
                    q[2] = static_cast<std::uint8_t>(v >> 16), q[1] = static_cast<std::uint8_t>(v >> 8), q[0] = static_cast<std::uint8_t>(v);
                }
            return im;
        }
        return {};
    }
    static std::pair<int, int> key(double lat, double lon, double& fx, double& fy) {
        const double n = 1 << kZ, r = lat * kPi / 180.0;
        const double x = (lon + 180.0) / 360.0 * n, y = (1.0 - std::asinh(std::tan(r)) / kPi) / 2.0 * n;
        fx = x - std::floor(x);
        fy = y - std::floor(y);
        return {static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y))};
    }
    [[nodiscard]] double raw(std::pair<int, int> k, int x, int y) const {
        if (x < 0) --k.first, x += 256;
        if (y < 0) --k.second, y += 256;
        if (x > 255) ++k.first, x -= 256;
        if (y > 255) ++k.second, y -= 256;
        const auto it = img_.find(k);
        if (it == img_.end() || !it->second.ok()) return std::numeric_limits<double>::quiet_NaN();
        const Rgb c = it->second.at(x, y);
        return (std::max)(-20.0, metres_in(c));
    }
    fs::path dir_;
    bool own_ = false, here_ = false, took_world_ = false;
    int world_ = 0;
    std::unique_ptr<HongKongGround> ground_;
    std::map<std::pair<int, int>, Fine> fine_;
    std::set<std::pair<int, int>> want_;
    std::map<std::pair<int, int>, Image> img_;
};

using TileKey = std::pair<std::int32_t, std::int32_t>;

int workers() { return (std::max)(2, static_cast<int>(std::thread::hardware_concurrency())); }

// a crossing's car paths, kept to find the way through it
struct Hop {
    std::int32_t from_spline = 0, to_spline = 0;
    int from_sli = -1, to_sli = -1;
    bool first = false;
    float len = 0;
    V2d a, b; // its ends
    int index = 0; // of the .sco's [path]s
};
struct Made {
    std::int32_t object = 0;
    TileKey tile{};
    std::vector<Hop> hops;
    std::vector<std::vector<V2d>> islands; // the raised ones, on the plane
};

struct Stop {
    std::string name;
    V2d p;
    int edge = -1;
    bool fwd = true;
    double s = 0;            // along the driving direction, on the laid part of the edge
    std::int32_t id = 0;     // the bus_stop object
    bool bare = false;       // no sign nor shelter: where a line that only crosses begins or ends
    int begins = 0, ends = 0, passes = 0; // how many of the lines begin, end and go on here
    bool depot = false;      // the depot: nobody gets on or off
    bool start_only = false; // not a stop: where a map without a line puts the player's bus
    bool station = false;    // in a bus station (Gen::find_stations)
    TileKey tile{};
    double room = 99; // metres free each way along the kerb: the next bay (part_bays)
    int plat = 0, plat_len = 0; // a Metrobus' station: its platform's width (dm) and length (m); 0: no room for one
};

struct Route {
    LineVariant v;
    std::vector<std::int64_t> nodes;
    std::vector<std::pair<std::string, V2d>> raw_stops;
    std::vector<std::string> raw_bays; // each one's bay, where the timetable says it (stop_bays.hpp)
    std::vector<int> stops_raw; // which of raw_stops each of `stops` is; -1 none
    std::vector<int> raw_at; // when it is at each, seconds since the first (the agency's timetable; empty: not known)
    std::vector<Step> steps;
    std::vector<std::pair<int, int>> stops; // (step, index into Gen::stops)
    std::vector<int> stops_at; // as raw_at, of each of `stops`; -1 not known
    double before = 0, whole = 0; // metres of its real way before what the map has of it, and of all of it (0 not known)
    bool nearby = false;
    bool rail = false;     // it runs on rails (route_map_gen_rail.inc.cpp): no steps, no `stops`, but these
    std::vector<std::vector<V2d>> raw_plats;           // its platforms
    std::vector<std::pair<int, bool>> chain;           // the stretches of its track, and whether along each
    std::vector<std::pair<std::size_t, bool>> rail_way; // the same over Gen::tracks
    std::vector<int> rail_at;                          // its stations, in Gen::rail_stops
    int depot = 0;         // an empty way: 1 from the depot to where a line begins, 2 from where it ends back to it
    int yard = 0;          // which depot its buses are of (Gen::add_depot): 0 that of the lines without one of their own
    bool crossing = false; // (a line that only crosses the streets there are)
};

struct Recipe; // (route_map_gen_extend.inc.cpp)

struct Gen {
    Options opt; // (its own: sane_photo puts it right)
    Job& job;
    Frame fr;
    OsmData osm;
    Network net;
    Palette pal;
    bool left_hand = false;
    bool hong_kong = false;  // (british too, but for what route_map_gen_hongkong.inc.cpp has of its own)
    bool british = false;    // Britain's marks at the crossings, the zebras and the stops
    bool far_lights = false; // the Americas: traffic lights past the crossing too
    std::string land;        // the country it is in, "AR": as the map service says, else the nearest place's we know
    double land_up = std::numeric_limits<double>::quiet_NaN(); // how high it lies, m (NaN: not known)
    std::vector<Route> routes;
    std::vector<TileKey> tiles; // in the route's order
    std::map<TileKey, int> tile_order;
    bool part = false; // a zone of a map there is already (zone.hpp): nobody opens this one
    std::map<TileKey, fs::path> own_photos; // aerials the map has, used instead of fetching them
    struct HkSheet {
        std::string id;
        double south = 0, west = 0, north = 0, east = 0;
    };
    struct HkBuilding {
        std::string sheet_id;
        fs::path sheet_dir;
        fs::path obj_path;
        double lat = 0, lon = 0;
    };
    std::vector<HkSheet> hk_sheets;
    std::vector<HkBuilding> hk_buildings;
    fs::path hk_cache_root;
    void load_hk_buildings(const std::vector<Box>& boxes, bool allow_auto_prepare = true);
    [[nodiscard]] bool prepare_hk_buildings(const std::vector<Box>& boxes);
    void add_hk_buildings(map::MapTileData& t);
    [[nodiscard]] bool hk_buildings_cover(V2d p) const;
    std::set<TileKey> ctx; // enlarging a map: its tiles beside the new ones (never written)
    // the map's tile a place belongs to: the one it is on or, just past the map's edge, the one beside it
    [[nodiscard]] bool tile_near(V2d p, TileKey* k = nullptr, double past = 30) const {
        TileKey q;
        for (const V2d o : {V2d{0, 0}, V2d{past, 0}, V2d{-past, 0}, V2d{0, past}, V2d{0, -past}}) {
            fr.tile_of(p + o, q.first, q.second);
            if (!tile_order.count(q)) continue;
            if (k) *k = q;
            return true;
        }
        return false;
    }
    // The tiles' photos as they were downloaded, the last few used kept in memory: a crossing at a tile's edge needs its
    // neighbour's too.
    using Photo = std::shared_ptr<const Image>;
    std::function<fs::path(TileKey)> photo_file;
    std::mutex photo_mu;
    std::map<TileKey, std::pair<std::shared_future<Photo>, std::uint64_t>> photo_kept;
    std::uint64_t photo_use = 0;
    Photo close_photo(TileKey k) {
        if (!photo_file || (!tile_order.count(k) && !ctx.count(k))) return {};
        std::promise<Photo> made;
        std::shared_future<Photo> f;
        bool mine = false;
        {
            std::lock_guard<std::mutex> lk(photo_mu);
            const auto it = photo_kept.find(k);
            mine = it == photo_kept.end();
            auto& v = mine ? photo_kept[k] : it->second;
            if (mine) v.first = made.get_future().share();
            v.second = ++photo_use;
            f = v.first;
            while (photo_kept.size() > static_cast<std::size_t>((std::min)(workers(), 8)) + 6) { // byte budget, not just count: each can be ~12 MB
                auto old = photo_kept.begin();
                for (auto q = photo_kept.begin(); q != photo_kept.end(); ++q)
                    if (q->second.second < old->second.second) old = q;
                photo_kept.erase(old);
            }
        }
        if (mine) {
            auto im = std::make_shared<Image>();
            try {
                *im = half_image(load_image(photo_file(k)), 4096);
            } catch (...) { // (no memory for it: the small one does)
            }
            made.set_value(std::move(im));
        }
        return f.get();
    }
    void trim_to_map();
    void note_bus_roads();
    map::GlobalMap global;
    std::map<TileKey, Image> aerial;
    std::unique_ptr<Dem> dem;
    std::map<TileKey, std::vector<float>> ground; // final heights, 61 x 61, row 0 the south
    std::atomic<std::int32_t> next_id{1};
    std::vector<Made> made; // by cluster
    std::vector<Stop> stops;
    struct YardStop { // a bus station's, on no street of its own (yard_stops.hpp)
        yards::Stand at;
        std::string name;
        const Tags* tags = nullptr;
        TileKey tile;
        std::int32_t id = 0;
    };
    std::vector<YardStop> yard_stops;
    fs::path lib_dir, map_dir; // Splines\feditor_<map>, maps\<map>
    fs::path sco_dir;          // Sceneryobjects\feditor_<map>
    std::map<std::string, bool> sco_abs; // .sco -> its height is absolute
    std::mutex abs_mu;
    struct TreeKind {
        fs::path sco;
        std::string tex;
    };
    std::vector<TreeKind> trees, firs;
    // the streets as points: for levelling the ground and keeping houses off them
    struct Rs {
        V2d p;
        double z, half;
        int edge; // (-1: a crossing, a bike path, a track; -2: a street without cars)
        int lv = 0; // 0: the ground follows it, 1: up on a bridge or a ramp, -1: sunk
        V2d d{};    // along the street
        double road = 0, wl = 0, wr = 0; // half its asphalt, its sidewalks to the left and right of d
    };
    struct Plate { // a crossing on the ground: its middle, how far out its streets begin
        V2d c;
        double r = 0;
        std::vector<std::pair<V2d, V2d>> mouths; // each street's carriageway where it meets it, side to side
        double island = 0;                       // a roundabout's
        bool flat = false; // its mouths are on one plane: z at c, rising by g
        double z = 0;
        V2d g{};
    };
    std::vector<Plate> plates;
    std::map<std::pair<int, int>, std::vector<int>> plate_grid; // by 40 m
    template <class Ends> void add_plate(V2d c, double r, const Ends& ends) { // ends: their p and z
        Plate q;
        q.c = c, q.r = r;
        double x = 0, y = 0, z = 0, xx = 1, yy = 1, xy = 0, xz = 0, yz = 0;
        const double n = static_cast<double>(ends.size());
        for (const auto& e : ends) x += e.p.x / n, y += e.p.y / n, z += e.z / n;
        for (const auto& e : ends) {
            const double dx = e.p.x - x, dy = e.p.y - y, dz = e.z - z;
            xx += dx * dx, yy += dy * dy, xy += dx * dy, xz += dx * dz, yz += dy * dz;
        }
        const double det = xx * yy - xy * xy;
        q.g = {(xz * yy - yz * xy) / det, (yz * xx - xz * xy) / det};
        q.z = z + dot(q.g, c - V2d{x, y});
        q.flat = ends.size() >= 2 && len(q.g) < 0.12;
        for (const auto& e : ends) q.flat = q.flat && std::fabs(q.z + dot(q.g, e.p - c) - e.z) < 0.25;
        const auto lo = cell(c - V2d{r + 4, r + 4}), hi = cell(c + V2d{r + 4, r + 4});
        for (int a = lo.first; a <= hi.first; ++a)
            for (int b = lo.second; b <= hi.second; ++b) plate_grid[{a, b}].push_back(static_cast<int>(plates.size()));
        plates.push_back(q);
    }
    // Is p on the asphalt of a crossing? It is wider than its streets' middle lines tell: what lies between any two mouths.
    [[nodiscard]] bool on_crossing(V2d p) const {
        const auto it = plate_grid.find(cell(p));
        if (it == plate_grid.end()) return false;
        const auto within = [&](V2d a, V2d b, V2d c) {
            const double u = cross(b - a, p - a), v = cross(c - b, p - b), w = cross(a - c, p - c);
            return (u >= 0 && v >= 0 && w >= 0) || (u <= 0 && v <= 0 && w <= 0);
        };
        for (const int i : it->second) {
            const auto& q = plates[static_cast<std::size_t>(i)];
            if (len(p - q.c) > q.r + 6 || len(p - q.c) < q.island) continue;
            for (std::size_t a = 0; a < q.mouths.size(); ++a)
                for (std::size_t b = a + 1; b < q.mouths.size(); ++b) {
                    const auto &m = q.mouths[a], &n = q.mouths[b];
                    if (within(m.first, m.second, n.first) || within(m.first, m.second, n.second) || within(m.first, n.first, n.second) || within(m.second, n.first, n.second)) return true;
                }
        }
        return false;
    }
    // The streets' height at p, on a crossing its plane: between its mouths a mean of their middle lines is not on it,
    // and grass came through the asphalt there.
    [[nodiscard]] double on_plate(V2d p, double z) const {
        const auto it = plate_grid.find(cell(p));
        if (it == plate_grid.end()) return z;
        double best = 0, at = z;
        for (const int i : it->second) {
            const auto& q = plates[static_cast<std::size_t>(i)];
            if (!q.flat) continue;
            if (const double w = (std::clamp)((q.r + 4 - len(p - q.c)) / 6, 0.0, 1.0); w > best) best = w, at = q.z + dot(q.g, p - q.c);
        }
        return z + (at - z) * best;
    }
    std::vector<Rs> rs;
    std::map<std::pair<int, int>, std::vector<int>> rs_grid;
    enum class Use { none, park, plaza, playground, pitch, cemetery, school, parking, beach, resort, sand, rock, camp };
    struct Area {
        std::vector<V2d> p;
        V2d lo, hi;
        int kind; // 0 building, 1 water, 2 park / plaza / cemetery..., 3 field, 4 wood, 5 car park, 6 school, 7 a building there is no room for, 8 sand or rock
        const Tags* tags;
        std::int64_t id;
        Use use = Use::none;
        std::vector<std::vector<V2d>> holes; // (relations only)
    };
    struct Walk { // a footway, every 2 m
        V2d p, d;
        int n;
    };
    std::vector<Walk> walks;
    std::map<std::pair<int, int>, std::vector<int>> walk_grid; // by 10 m
    std::vector<Area> areas;
    std::map<std::pair<int, int>, std::vector<int>> area_grid;
    std::map<std::size_t, std::vector<std::pair<double, double>>> gtfs_shapes; // route -> its line, until it is matched
    std::atomic<int> bad_crossings{0};
    std::atomic<int> n_station{0}; // a Metrobus' stops
    std::atomic<int> n_parked{0};
    std::map<int, std::set<std::pair<std::int32_t, std::int32_t>>> needs; // crossing -> (spline in, spline out) a line drives
    std::atomic<long long> t_cross{0}, t_house{0}, t_green{0}, t_write{0}; // ms, all threads together
    static constexpr std::int32_t id_ceiling = 5000000; // the editor numbers its own objects from here on meanwhile

    Gen(const Options& o, Job& j) : opt(o), job(j) { sane_photo(); }
    ~Gen();
    void sane_photo() { // a server that still answers, and no more pixels than it has
        opt.satellite = map::aerial_or_default(opt.satellite);
        opt.aerial_px = map::aerial_fit_px(opt.satellite, opt.aerial_px);
        photo_key = map::aerial_key_saved(opt.satellite);
    }
    std::string photo_key; // (never written to the map's files)

    [[nodiscard]] double raw_height(V2d p) const {
        double la = 0, lo = 0;
        fr.to_latlon(p, la, lo);
        return dem->at(la, lo);
    }
    // the smoothed ground on a grid of 14 m, in blocks of 32 x 32: worked out once, read everywhere
    static constexpr double kHs = 14.0;
    static constexpr int kHb = 32;
    std::unordered_map<std::int64_t, std::vector<float>> hblocks;
    static std::int64_t hkey(int bx, int by) { return (static_cast<std::int64_t>(bx) << 32) ^ static_cast<std::uint32_t>(by); }
    static int down(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    // Where no picture came: as the nearest there is in the square (n x n cells from gx, gy on); in one without any, as the
    // nearest within some 6 km. At 0 it was a table far below or above its neighbours, with cliffs round it.
    void fill_gaps(std::vector<double>& z, int n, int gx, int gy) const {
        if (std::none_of(z.begin(), z.end(), [](double v) { return std::isnan(v); })) return;
        for (const bool rows : {true, false})
            for (int a = 0; a < n; ++a) {
                const auto cell_at = [&](int b) -> double& { return z[static_cast<std::size_t>(rows ? a * n + b : b * n + a)]; };
                for (int b = 1; b < n; ++b)
                    if (std::isnan(cell_at(b))) cell_at(b) = cell_at(b - 1);
                for (int b = n - 2; b >= 0; --b)
                    if (std::isnan(cell_at(b))) cell_at(b) = cell_at(b + 1);
            }
        if (!std::isnan(z.front())) return; // (one height anywhere has filled them all)
        const V2d c{(gx + n * 0.5) * kHs, (gy + n * 0.5) * kHs};
        double near_ = std::numeric_limits<double>::quiet_NaN();
        for (double r = 250; r <= 6000 && std::isnan(near_); r += 250)
            for (int k = 0; k < 16 && std::isnan(near_); ++k) near_ = raw_height({c.x + r * std::cos(k * kPi / 8), c.y + r * std::sin(k * kPi / 8)});
        std::fill(z.begin(), z.end(), std::isnan(near_) ? 0.0 : near_);
    }
    void prepare_heights() {
        std::set<std::pair<int, int>> want;
        std::vector<TileKey> all = tiles;
        all.insert(all.end(), ctx.begin(), ctx.end());
        for (const auto& k : all) {
            const V2d o = fr.tile_origin(k.first, k.second);
            const double m = 60;
            const int x0 = down(static_cast<int>(std::floor((o.x - m) / kHs)), kHb), x1 = down(static_cast<int>(std::ceil((o.x + fr.tile_span() + m) / kHs)) + 1, kHb);
            const int y0 = down(static_cast<int>(std::floor((o.y - m) / kHs)), kHb), y1 = down(static_cast<int>(std::ceil((o.y + fr.tile_span() + m) / kHs)) + 1, kHb);
            for (int x = x0; x <= x1; ++x)
                for (int y = y0; y <= y1; ++y) want.insert({x, y});
        }
        const std::vector<std::pair<int, int>> v(want.begin(), want.end());
        std::vector<std::vector<float>*> slot;
        for (const auto& b : v) slot.push_back(&hblocks[hkey(b.first, b.second)]);
        double kern[7], ks = 0, wide[13], wsum = 0;
        for (int i = 0; i < 7; ++i) kern[i] = std::exp(-0.16 * (i - 3) * (i - 3)), ks += kern[i];
        for (int i = 0; i < 13; ++i) wide[i] = std::exp(-0.08 * (i - 6) * (i - 6)), wsum += wide[i];
        // The bare ground, measured every 5 m in whole metres: nothing to be taken off it. Each point is what lies within
        // some 25 m of it, so that its steps of a metre are slopes again.
        if (dem->bare()) {
            parallel(static_cast<int>(v.size()), workers(), job, [&](int i) {
                constexpr int R = 3, W = kHb + 2 * R, S = 3;
                std::vector<double> raw(W * W), mid(W * W);
                const int gx = v[static_cast<std::size_t>(i)].first * kHb - R, gy = v[static_cast<std::size_t>(i)].second * kHb - R;
                for (int y = 0; y < W; ++y)
                    for (int x = 0; x < W; ++x) {
                        double s = 0;
                        int n = 0;
                        for (int b = 0; b < S; ++b)
                            for (int a = 0; a < S; ++a)
                                if (const double z = raw_height({(gx + x + (a - 1) / 3.0) * kHs, (gy + y + (b - 1) / 3.0) * kHs}); !std::isnan(z)) s += z, ++n;
                        raw[static_cast<std::size_t>(y * W + x)] = n ? s / n : std::numeric_limits<double>::quiet_NaN();
                    }
                fill_gaps(raw, W, gx, gy);
                double g[2 * R + 1], gs = 0;
                for (int q = -R; q <= R; ++q) g[q + R] = std::exp(-0.35 * q * q), gs += g[q + R];
                for (int y = 0; y < W; ++y)
                    for (int x = R; x < W - R; ++x) {
                        double s = 0;
                        for (int q = -R; q <= R; ++q) s += g[q + R] * raw[static_cast<std::size_t>(y * W + x + q)];
                        mid[static_cast<std::size_t>(y * W + x)] = s / gs;
                    }
                std::vector<float> out(kHb * kHb);
                for (int y = 0; y < kHb; ++y)
                    for (int x = 0; x < kHb; ++x) {
                        double s = 0;
                        for (int q = -R; q <= R; ++q) s += g[q + R] * mid[static_cast<std::size_t>((y + R + q) * W + x + R)];
                        out[static_cast<std::size_t>(y * kHb + x)] = static_cast<float>(s / gs);
                    }
                *slot[static_cast<std::size_t>(i)] = std::move(out);
            });
            return;
        }
        parallel(static_cast<int>(v.size()), workers(), job, [&](int i) {
            constexpr int R = 4, P = 2, F = 6, B = 24, E = 8, T = 4, C = B + T + E, M = C + 2 * R + 2 * P + F + B, W = kHb + 2 * M; // (what each step below reaches)
            constexpr int O = 28, N = W + 2 * O; // (what finding the holes reaches)
            std::vector<double> raw(W * W), mid(W * W), read(N * N);
            const int gx = v[static_cast<std::size_t>(i)].first * kHb - M - O, gy = v[static_cast<std::size_t>(i)].second * kHb - M - O;
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x) read[static_cast<std::size_t>(y * N + x)] = raw_height({(gx + x) * kHs, (gy + y) * kHs});
            // one step along the rows and one along the columns; from: how many cells at the edge are no good any more
            const auto pass = [&](int from, const auto& at) {
                for (int y = 0; y < W; ++y)
                    for (int x = from; x < W - from; ++x) mid[static_cast<std::size_t>(y * W + x)] = at(raw, y * W + x, 1);
                for (int y = from; y < W - from; ++y)
                    for (int x = from; x < W - from; ++x) raw[static_cast<std::size_t>(y * W + x)] = at(mid, y * W + x, W);
            };
            fill_gaps(read, N, gx, gy);
            // A hole of the measurement: in flat land, more than 10 m below nearly all there is within some 280 m (Liniers
            // has one down to -19 m in a city at 20). It and its slopes are put at the height of the low ground around.
            // Looked at by squares of 4 x 4 that are the same for every block, so that the blocks meet.
            {
                std::vector<double> low(N * N, -1e9); // (-1e9: not flat, or too near the edge to know)
                std::vector<char> hole(N * N, 0);
                bool any = false;
                for (int y0 = ((-gy) % 4 + 4) % 4; y0 + 20 < N; y0 += 4)
                    for (int x0 = ((-gx) % 4 + 4) % 4; x0 + 20 < N; x0 += 4) {
                        if (x0 < 20 || y0 < 20) continue;
                        std::array<double, 121> h;
                        std::size_t k = 0;
                        for (int y = y0 - 20; y <= y0 + 20; y += 4)
                            for (int x = x0 - 20; x <= x0 + 20; x += 4) h[k++] = read[static_cast<std::size_t>(y * N + x)];
                        std::nth_element(h.begin(), h.begin() + 60, h.end());
                        const double half = h[60];
                        std::nth_element(h.begin(), h.begin() + 12, h.begin() + 60);
                        if (half - h[12] >= 10) continue;
                        for (int y = y0; y < y0 + 4; ++y)
                            for (int x = x0; x < x0 + 4; ++x) {
                                const auto at = static_cast<std::size_t>(y * N + x);
                                low[at] = h[12];
                                if (read[at] < h[12] - 10) hole[at] = 1, any = true;
                            }
                    }
                for (int y = 0; y < W; ++y)
                    for (int x = 0; x < W; ++x) {
                        const auto at = static_cast<std::size_t>((y + O) * N + x + O);
                        double z = read[at];
                        if (any && z < low[at]) {
                            bool by = false;
                            for (int q = -4; q <= 4 && !by; ++q)
                                for (int p = -4; p <= 4 && !by; ++p) by = hole[static_cast<std::size_t>((y + O + q) * N + x + O + p)] != 0;
                            if (by) z = low[at];
                        }
                        raw[static_cast<std::size_t>(y * W + x)] = z;
                    }
            }
            const auto broad = [&](const std::vector<double>& v, int at, int step) {
                double s = 0;
                for (int q = 0; q < 13; ++q) s += wide[q] * v[static_cast<std::size_t>(at + (q - 6) * 4 * step)];
                return s / wsum;
            };
            // A shopping centre, a station, a whole block of towers is a table with steep edges, too large for what
            // follows: nothing rises from what is around it much faster than the land does there.
            {
                const std::vector<double> was = raw;
                pass(B, broad);
                std::vector<double> steep(W * W, 0.05);
                for (int y = B + T; y < W - B - T; ++y)
                    for (int x = B + T; x < W - B - T; ++x) {
                        const auto at = static_cast<std::size_t>(y * W + x);
                        steep[at] += std::hypot(raw[at + T] - raw[at - T], raw[at + T * W] - raw[at - T * W]) / (2 * T * kHs);
                    }
                raw = was;
                double far_[E + 1]; // (past some 60 m it counts less and less: a real scarp stays)
                for (int q = 0; q <= E; ++q) far_[q] = 40.0 * std::pow(static_cast<double>(q) / E, 4.0);
                pass(C, [&](const std::vector<double>& v, int at, int step) {
                    double z = v[static_cast<std::size_t>(at)];
                    for (int q = -E; q <= E; ++q) z = (std::min)(z, v[static_cast<std::size_t>(at + q * step)] + steep[static_cast<std::size_t>(at)] * std::abs(q) * kHs + far_[std::abs(q)]);
                    return z;
                });
            }
            // The heights are of what stands there: blocks of houses and trees are hills in them. What rises and falls
            // again within some 110 m goes (the lowest around, then the highest of those: a slope stays as it is).
            const auto least = [](int r) {
                return [r](const std::vector<double>& v, int at, int step) {
                    double z = v[static_cast<std::size_t>(at)];
                    for (int q = -r; q <= r; ++q) z = (std::min)(z, v[static_cast<std::size_t>(at + q * step)]);
                    return z;
                };
            };
            const auto most = [](int r) {
                return [r](const std::vector<double>& v, int at, int step) {
                    double z = v[static_cast<std::size_t>(at)];
                    for (int q = -r; q <= r; ++q) z = (std::max)(z, v[static_cast<std::size_t>(at + q * step)]);
                    return z;
                };
            };
            pass(C + R, least(R));
            pass(C + 2 * R, most(R));
            // (and the holes of the measurement, a few points wide)
            pass(C + 2 * R + P, most(P));
            pass(C + 2 * R + 2 * P, least(P));
            pass(C + 2 * R + 2 * P + F, [&](const std::vector<double>& v, int at, int step) {
                double s = 0;
                for (int q = 0; q < 7; ++q) s += kern[q] * v[static_cast<std::size_t>(at + (q - 3) * 2 * step)];
                return s / ks;
            });
            const std::vector<double> fine = raw;
            pass(M, broad);
            // Few metres off the lie of the land around (some 140 m) are what is left of the houses, many are a real hill.
            std::vector<float> out(kHb * kHb);
            for (int y = 0; y < kHb; ++y)
                for (int x = 0; x < kHb; ++x) {
                    const auto at = static_cast<std::size_t>((y + M) * W + x + M);
                    const double d = fine[at] - raw[at];
                    out[static_cast<std::size_t>(y * kHb + x)] = static_cast<float>(raw[at] + d * d * d / (d * d + 16.0));
                }
            *slot[static_cast<std::size_t>(i)] = std::move(out);
        });
    }
    // the ground without its bumps (30 m data: roofs and trees are in it)
    [[nodiscard]] double height(V2d p) const {
        const double fx = p.x / kHs, fy = p.y / kHs;
        const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        double g[4];
        bool ok = !hblocks.empty();
        const std::vector<float>* b = nullptr;
        std::int64_t bk = 0;
        for (int i = 0; i < 4 && ok; ++i) {
            const int x = ix + (i & 1), y = iy + (i >> 1), bx = down(x, kHb), by = down(y, kHb);
            if (const auto k = hkey(bx, by); !b || k != bk) {
                const auto it = hblocks.find(k);
                b = it == hblocks.end() || it->second.empty() ? nullptr : &it->second;
                bk = k;
            }
            if (!b) ok = false;
            else g[i] = (*b)[static_cast<std::size_t>((y - by * kHb) * kHb + x - bx * kHb)];
        }
        if (ok) {
            const double ax = fx - ix, ay = fy - iy;
            return (g[0] * (1 - ax) + g[1] * ax) * (1 - ay) + (g[2] * (1 - ax) + g[3] * ax) * ay;
        }
        double s = 0, w = 0;
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x) {
                const double k = std::exp(-0.16 * (x * x + y * y));
                if (const double z = raw_height({p.x + x * 28.0, p.y + y * 28.0}); !std::isnan(z)) s += k * z, w += k;
            }
        return w > 0 ? s / w : 0.0;
    }
    [[nodiscard]] Rgb color(V2d p, int r = 1) const {
        TileKey k;
        double lx = 0, ly = 0;
        fr.tile_of(p, k.first, k.second, &lx, &ly);
        const auto it = aerial.find(k);
        if (it == aerial.end() || !it->second.ok()) return {0, 0, 0};
        const Image& im = it->second;
        const double sz = fr.tile_span();
        const int x = static_cast<int>(lx / sz * im.w), y = static_cast<int>((1.0 - ly / sz) * im.h);
        Rgb c;
        for (int a = -r; a <= r; ++a)
            for (int b = -r; b <= r; ++b) {
                const Rgb q = im.at(x + a, y + b);
                c.r += q.r;
                c.g += q.g;
                c.b += q.b;
            }
        const float n = static_cast<float>((2 * r + 1) * (2 * r + 1));
        return {c.r / n, c.g / n, c.b / n};
    }
    static bool green(Rgb c) { return c.g > c.r * 1.04f && c.g > c.b * 1.08f && c.r < 150.f; }
    [[nodiscard]] bool has_aerial(V2d p) const {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        const auto it = aerial.find(k);
        return it != aerial.end() && it->second.ok();
    }

    static std::pair<int, int> cell(V2d p, double s = 40) {
        // NaN/inf/huge coordinates cast to int are UB; clamp to a far cell
        // that simply finds nothing, like the DEM tile keys already do.
        const auto one = [s](double v) {
            if (!std::isfinite(v) || !(s > 0)) return 1 << 28;
            return static_cast<int>(std::clamp(std::floor(v / s), -268435456.0, 268435456.0));
        };
        return {one(p.x), one(p.y)};
    }
    // nearest street edge: how far outside its sidewalk (negative: on it)
    // level: only the streets the ground follows. sunk: the gap to one in a cutting, and its height
    double road_gap(V2d p, int skip = -1, double* zr = nullptr, double* wsum = nullptr, bool level = false, double* sunk = nullptr, double* zsunk = nullptr) const {
        double best = 1e9, zs = 0, ws = 0;
        if (sunk) *sunk = 1e9;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) {
                const auto it = rs_grid.find({c.first + a, c.second + b});
                if (it == rs_grid.end()) continue;
                for (const int i : it->second) {
                    const auto& r = rs[static_cast<std::size_t>(i)];
                    if (r.edge == skip && skip >= 0) continue;
                    const double d = len(p - r.p);
                    if (sunk && r.lv < 0 && d - r.half < *sunk) *sunk = d - r.half, *zsunk = r.z;
                    if (level && r.lv != 0) continue;
                    best = (std::min)(best, d - r.half);
                    if (zr) {
                        const double w = 1.0 / (d * d * d + 0.5);
                        zs += w * r.z;
                        ws += w;
                    }
                }
            }
        if (zr) *zr = ws > 0 ? zs / ws : 0;
        if (wsum) *wsum = ws;
        return best;
    }
    // The nearest street the ground follows, as it is right beside p (between its points too): z is its splines' own
    // height. Over that the asphalt is 0.10 and every sidewalk 0.25 (write_road; the crossings take it from there).
    struct Beside {
        double gap = 1e9;  // outside its paving on this side (negative: on it)
        double side = 1e9; // outside its asphalt
        double z = 0;
        bool walk = false; // it has a sidewalk on this side
        int edge = -1;     // (-1: a crossing)
    };
    [[nodiscard]] Beside beside(V2d p) const {
        Beside o;
        int at = -1;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b) {
                const auto it = rs_grid.find({c.first + a, c.second + b});
                if (it == rs_grid.end()) continue;
                for (const int i : it->second) {
                    const auto& r = rs[static_cast<std::size_t>(i)];
                    if (r.lv != 0) continue;
                    const double w = dot(p - r.p, right_of(r.d)) < 0 ? r.wl : r.wr;
                    if (const double g = len(p - r.p) - r.road - w; g < o.gap) o.gap = g, at = i;
                }
            }
        if (at < 0) return o;
        const Rs& r = rs[static_cast<std::size_t>(at)];
        const auto same = [&](int i) {
            return i >= 0 && i < static_cast<int>(rs.size()) && rs[static_cast<std::size_t>(i)].edge == r.edge && rs[static_cast<std::size_t>(i)].lv == 0;
        };
        double dist = len(p - r.p);
        o.z = r.z;
        for (int step = -1; step <= 1; step += 2) { // towards its neighbours: they are up to 8 m apart
            int j = at + step;
            if (same(j) && len(rs[static_cast<std::size_t>(j)].p - r.p) < 0.05) j += step; // (where two splines meet)
            if (!same(j)) continue;
            const Rs& n = rs[static_cast<std::size_t>(j)];
            const V2d v = n.p - r.p;
            const double l = len(v);
            if (l < 0.05 || l > 12) continue;
            const double t = (std::clamp)(dot(p - r.p, v) / (l * l), 0.0, 1.0), d = len(p - (r.p + v * t));
            if (d < dist) dist = d, o.z = r.z + (n.z - r.z) * t;
        }
        const double w = dot(p - r.p, right_of(r.d)) < 0 ? r.wl : r.wr;
        o.side = dist - r.road;
        o.gap = o.side - w;
        o.walk = w > 0;
        o.edge = r.edge;
        return o;
    }
    // the ground as the streets shape it, before it is pressed under them or cut away beside a sunken one
    [[nodiscard]] double natural(V2d p) const {
        double zr = 0, ws = 0;
        const double z = height(p), g = road_gap(p, -1, &zr, &ws, true);
        if (ws <= 0 || g >= 22) return z;
        double t = (std::clamp)((g - 5.0) / 17.0, 0.0, 1.0);
        t = t * t * (3 - 2 * t);
        return on_plate(p, zr) * (1 - t) + z * t;
    }
    // The height a house's door is at: the sidewalk's where its front is by a street, farther back its ground's.
    [[nodiscard]] double door_level(const std::vector<V2d>& poly) const {
        struct At {
            double g, z;
        };
        std::vector<At> v;
        double ground_z = 0, least = 1e9;
        int all = 0;
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const V2d a = poly[i], b = poly[(i + 1) % poly.size()];
            const int n = (std::max)(1, static_cast<int>(len(b - a) / 6.0));
            for (int k = 0; k < n; ++k) {
                const V2d p = a + (b - a) * (static_cast<double>(k) / n);
                ground_z += natural(p) + 0.15; // (a doorstep)
                ++all;
                const Beside by = beside(p);
                if (by.gap > 30) continue;
                v.push_back({by.gap, by.z + (by.walk ? 0.25 : 0.05)});
                least = (std::min)(least, by.gap);
            }
        }
        if (all > 0) ground_z /= all;
        if (v.empty()) return ground_z;
        double z = 0, n = 0, top = -1e9;
        for (const auto& q : v) {
            if (q.g < least + 1.5) z += q.z, n += 1; // (its front; on a slope the middle of it)
            if (q.g < least + 2.5) top = (std::max)(top, q.z);
        }
        z = (std::max)(z / n, top - 0.6); // (a long one: no door deep under the sidewalk at its upper end)
        double t = (std::clamp)((least - 4.0) / 14.0, 0.0, 1.0);
        t = t * t * (3 - 2 * t);
        return z * (1 - t) + ground_z * t;
    }
    void make_ground(TileKey k) {
        std::vector<float> h(61 * 61);
        const V2d o = fr.tile_origin(k.first, k.second);
        const double st = fr.tile_span() / 60.0;
        std::vector<Plate> by_here;
        for (const auto& q : plates)
            if (q.c.x > o.x - q.r - 5 && q.c.y > o.y - q.r - 5 && q.c.x < o.x + 60 * st + q.r + 5 && q.c.y < o.y + 60 * st + q.r + 5) by_here.push_back(q);
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 61; ++x) {
                const V2d p{o.x + x * st, o.y + y * st};
                double z = height(p), zr = 0, ws = 0, gs = 0, zs = 0;
                const double g = road_gap(p, -1, &zr, &ws, true, &gs, &zs);
                if (ws > 0 && g < 22) {
                    double t = (std::clamp)((g - 5.0) / 17.0, 0.0, 1.0);
                    t = t * t * (3 - 2 * t);
                    // up to the sidewalk's edge (0.25) beside a street, a little under what is paved
                    const Beside by = beside(p);
                    double up = by.gap >= 0 ? (by.walk ? 0.2 : 0.0) : by.walk && by.side > 0 && by.edge >= 0 ? 0.1 : -0.05;
                    if (up > 0)
                        for (const auto& q : by_here) up *= (std::clamp)((len(p - q.c) - q.r + 2) / 5, 0.0, 1.0); // (asphalt may be anywhere on a crossing)
                    z = (on_plate(p, zr) + up) * (1 - t) + z * t;
                }
                if (gs < 5.2) z = (std::min)(z, zs - 0.15); // (a grid step off the street: its walls and paving cover the rest)
                h[static_cast<std::size_t>(y * 61 + x)] = static_cast<float>(z);
            }
        ground.find(k)->second = std::move(h); // (the slots exist already)
    }
    void lower_ground(TileKey k, int x, int y, float by) { // (a point on a tile's edge is in its neighbours too)
        const auto at = [&](std::int32_t gx, std::int32_t gy, int px, int py) -> float* {
            const auto it = ground.find({gx, gy});
            return it == ground.end() || it->second.empty() ? nullptr : &it->second[static_cast<std::size_t>(py * 61 + px)];
        };
        if (!ctx.empty()) // (what the map has already stays as it is)
            for (int a = x == 0 ? -1 : 0; a <= (x == 60 ? 1 : 0); ++a)
                for (int b = y == 0 ? -1 : 0; b <= (y == 60 ? 1 : 0); ++b)
                    if (ctx.count({k.first + a, k.second + b})) return;
        for (int a = x == 0 ? -1 : 0; a <= (x == 60 ? 1 : 0); ++a)
            for (int b = y == 0 ? -1 : 0; b <= (y == 60 ? 1 : 0); ++b)
                if (float* h = at(k.first + a, k.second + b, x - a * 60, y - b * 60)) *h -= by;
    }
    void press_crossings(); // (route_map_gen_press.inc.cpp) the same under the crossings as they will be
    // No grass over the asphalt: wherever the ground between its points still comes through a street or a crossing,
    // those points go down as much as it takes.
    void press_ground() {
        const double st = fr.tile_span() / 60.0;
        for (int pass = 0; pass < 6; ++pass) {
            int hit = 0;
            for (std::size_t i = 0; i < rs.size() * 2; ++i) { // (each, and halfway to the next of its street: the ground's ridges pass between two)
                Rs r = rs[i / 2];
                if (i & 1) {
                    if (i / 2 + 1 >= rs.size() || r.edge < 0) continue;
                    const auto& q = rs[i / 2 + 1];
                    if (const double l = len(q.p - r.p); q.edge != r.edge || q.lv != r.lv || l < 1.5 || l > 6) continue;
                    r.p = (r.p + q.p) * 0.5, r.z = (r.z + q.z) * 0.5, r.d = norm(r.d + q.d);
                }
                const V2d side = right_of(r.d);
                const double lo = -r.road - r.wl, wide = 2 * r.road + r.wl + r.wr;
                const int n = (std::max)(2, static_cast<int>(std::ceil(wide / 2.5)));
                for (int q = 0; q <= n + 2; ++q) { // (across it, and both edges of the asphalt)
                    const double x_at = q <= n ? lo + wide * q / n : q == n + 1 ? -r.road : r.road;
                    // how far its surface is kept clear: 0.10 under the asphalt, 0.08 under a sidewalk
                    const double m = r.edge < 0 ? 0.12 : std::fabs(x_at) > r.road + 0.05 ? -0.17 : 0.0;
                    const V2d p = r.p + side * x_at;
                    TileKey k;
                    fr.tile_of(p, k.first, k.second);
                    const auto it = ground.find(k);
                    if (it == ground.end() || it->second.empty()) continue;
                    const V2d o = fr.tile_origin(k.first, k.second);
                    const double fx = (std::clamp)((p.x - o.x) / st, 0.0, 59.999), fy = (std::clamp)((p.y - o.y) / st, 0.0, 59.999);
                    const int x = static_cast<int>(fx), y = static_cast<int>(fy);
                    const double u = fx - x, v = fy - y;
                    const auto& h = it->second;
                    const double a = h[static_cast<std::size_t>(y * 61 + x)], b = h[static_cast<std::size_t>(y * 61 + x + 1)];
                    const double c = h[static_cast<std::size_t>(y * 61 + 61 + x)], d = h[static_cast<std::size_t>(y * 61 + 62 + x)];
                    // (whichever way the square is cut into two triangles)
                    const double t1 = u >= v ? a + (b - a) * u + (d - b) * v : a + (d - c) * u + (c - a) * v;
                    const double t2 = u + v <= 1 ? a + (b - a) * u + (c - a) * v : d + (c - d) * (1 - u) + (b - d) * (1 - v);
                    const double over = (std::max)(t1, t2) - (r.z - m);
                    if (over <= 0) continue;
                    ++hit;
                    const double w[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
                    for (int i = 0; i < 4; ++i)
                        if (w[i] > 0.02) lower_ground(k, x + (i & 1), y + (i >> 1), static_cast<float>(over * (std::min)(1.0, w[i] * 2.2)));
                }
            }
            if (!hit) break;
            if (pass == 0) log::info("routegen: ground pressed under " + std::to_string(hit) + " street points");
        }
    }
    [[nodiscard]] double terrain(V2d p) const {
        TileKey k;
        fr.tile_of(p, k.first, k.second);
        const auto it = ground.find(k);
        if (it == ground.end() || it->second.empty()) return height(p);
        const V2d o = fr.tile_origin(k.first, k.second);
        const double st = fr.tile_span() / 60.0;
        const double fx = (std::clamp)((p.x - o.x) / st, 0.0, 59.999), fy = (std::clamp)((p.y - o.y) / st, 0.0, 59.999);
        const int x = static_cast<int>(fx), y = static_cast<int>(fy);
        const double ax = fx - x, ay = fy - y;
        const auto& h = it->second;
        auto g = [&](int a, int b) { return static_cast<double>(h[static_cast<std::size_t>(b * 61 + a)]); };
        return (g(x, y) * (1 - ax) + g(x + 1, y) * ax) * (1 - ay) + (g(x, y + 1) * (1 - ax) + g(x + 1, y + 1) * ax) * ay;
    }

    // ---- placing ----
    bool is_abs(const fs::path& sco) {
        const auto k = path_utf8(sco);
        std::lock_guard<std::mutex> lk(abs_mu);
        const auto it = sco_abs.find(k);
        if (it != sco_abs.end()) return it->second;
        const auto d = sco::load_sco(sco);
        return sco_abs[k] = d && sco::skip_terrain_add(*d);
    }
    // z: height over the ground (or the world height with abs_z)
    std::int32_t put(map::MapTileData& t, const fs::path& sco, V2d p, double z, double heading, std::vector<std::string> strings = {},
                     std::int32_t parent = 0, bool abs_z = false, std::int32_t id = 0) {
        map::MapObjectInst o{};
        o.id = id ? id : next_id++;
        o.sco_path = sco;
        const V2d at = fr.to_file(p, t.grid_x, t.grid_y);
        o.position.x = static_cast<float>(at.x);
        o.position.y = static_cast<float>(at.y);
        const bool file_abs = is_abs(sco);
        o.position.z = static_cast<float>(file_abs == abs_z ? z : abs_z ? z - terrain(p) : z + terrain(p));
        double h = std::fmod(heading, 360.0);
        if (h < 0) h += 360.0;
        o.rotation_deg.x = static_cast<float>(h);
        o.strings = std::move(strings);
        o.varparent_id = parent;
        t.objects.push_back(std::move(o));
        return t.objects.back().id;
    }

    // One of the user's list (h: which of them); its heading's difference to the usual ones' in `turn`.
    [[nodiscard]] fs::path listed(ObjectKind kind, unsigned h, double& turn) const {
        const auto& v = mine[static_cast<std::size_t>(kind)];
        turn = 0;
        if (v.empty()) return {};
        const auto& o = v[h % v.size()];
        static constexpr double kTurn[4] = {90, 0, 270, 180}; // (clockwise from +y)
        if (o.face >= 0) turn = kTurn[usual_face(kind)] - kTurn[o.face];
        return opt.omsi_root / fs::u8path(o.path);
    }
    std::array<std::vector<ListedObject>, kObjectKinds> mine; // of opt.objects, what is installed
    bool mine_read = false;
    void read_listed();

    void put_tree(map::MapTileData& t, V2d p, double height_m, unsigned h, bool pine = false) {
        if (trees.empty()) return;
        const auto& k = pine && !firs.empty() ? firs[h % firs.size()] : trees[(h ^ (h >> 11)) % trees.size()];
        const Beside by = beside(p); // (on a sidewalk it stands on that, not on the ground pressed down under it)
        if (by.gap < 0) put(t, k.sco, p, by.z + (by.walk && by.side > 0 ? 0.25 : 0.1), h % 360, {}, 0, true);
        else put(t, k.sco, p, held_up(p, {t.grid_x, t.grid_y}), h % 360);
        if (k.tex.empty()) return; // (a tree with a model of its own)
        auto& o = t.objects.back();
        const double ratio = 1.0 + 0.01 * ((h >> 9) % 25);
        char a[32], b[32];
        std::snprintf(a, sizeof(a), "%.3f", height_m);
        std::snprintf(b, sizeof(b), "%.3f", ratio);
        o.strings = {k.tex, a, b};
        o.obj_type = 4;
        o.tree_texture = k.tex;
        o.tree_height = static_cast<float>(height_m);
        o.tree_aspect = static_cast<float>(ratio);
    }

    // the place q metres along an edge: its direction, the surface's height, the kind of piece
    struct Spot {
        V2d p, d;
        double z = 0;
        int kind = 0;
    };
    [[nodiscard]] static Spot spot(const Edge& e, double q) {
        // (the last one that begins before it; a railway has hundreds, and is gone over every few metres)
        const Piece* pc = &*(std::upper_bound(e.pieces.begin() + 1, e.pieces.end(), q, [](double v, const Piece& k) { return v < k.s0; }) - 1);
        Spot o;
        const double x = q - pc->s0, L = pc->length, t = L > 0 ? (std::clamp)(x / L, 0.0, 1.0) : 0.0;
        o.d = dir_of_heading(pc->heading);
        o.p = pc->p + o.d * x;
        if (pc->radius != 0) {
            const V2d c = pc->p + right_of(o.d) * pc->radius, u = pc->p - c;
            const double a = -x / pc->radius, ca = std::cos(a), sa = std::sin(a);
            o.p = c + V2d{u.x * ca - u.y * sa, u.x * sa + u.y * ca};
            o.d = {o.d.x * ca - o.d.y * sa, o.d.x * sa + o.d.y * ca};
        }
        const double m0 = pc->g0 * L, m1 = pc->g1 * L, dz = pc->z1 - pc->z;
        o.z = pc->z + m0 * t + (3 * dz - 2 * m0 - m1) * t * t + (m0 + m1 - 2 * dz) * t * t * t;
        o.kind = pc->kind;
        return o;
    }

    // What one may drive there, as OpenStreetMap has it: as its sign says it, and in km/h (0: not known)
    struct Limit {
        int says = 0;
        double kmh = 0;
        bool mph = false;
    };
    static Limit limit_of(const Edge& e) {
        const std::string& v = tag(e.tags, "maxspeed");
        if (v.empty() || v[0] < '0' || v[0] > '9') return {}; // ("none", "signals")
        Limit l;
        l.says = std::atoi(v.c_str());
        l.mph = v.find("mph") != std::string::npos;
        if (l.says < 5 || l.says > 130) return {};
        l.kmh = l.says * (l.mph ? 1.609344 : 1.0);
        return l;
    }

    // piece i of e with `at` as its place, its lengths k times those on the plane
    map::SplineInst inst(const Edge& e, std::size_t i, V2d at, double k) const {
        const Piece& pc = e.pieces[i];
        map::SplineInst s{};
        s.sli_path = lib_dir / (e.cls.stem() + kind_suffix(pc.form()) + ".sli");
        s.id = pc.id;
        s.prev_id = i > 0 ? e.pieces[i - 1].id : 0;
        s.next_id = i + 1 < e.pieces.size() ? e.pieces[i + 1].id : 0;
        s.position.x = static_cast<float>(at.x);
        s.position.y = static_cast<float>(at.y);
        s.position.z = static_cast<float>(pc.z);
        double h = std::fmod(pc.heading, 360.0);
        if (h < 0) h += 360.0;
        s.heading_deg = static_cast<float>(h);
        s.length = static_cast<float>(pc.length * k);
        s.radius = static_cast<float>(pc.radius * k);
        s.is_spline_h = true;
        s.use_delta_height = true;
        s.start_grad = static_cast<float>(pc.g0 * 100.0);
        s.end_grad = static_cast<float>(pc.g1 * 100.0);
        s.delta_height = static_cast<float>(pc.z1 - pc.z);
        s.local_length = static_cast<float>(pc.s0 * k);
        // buses only: no cars there; and a side street carries less than an avenue
        const auto ln = lanes_of(e.cls, left_hand);
        const auto bus = bus_paths(e.cls, left_hand);
        for (std::size_t q = 0; q < ln.size(); ++q) {
            if (ln[q].typ != 0) continue;
            const float d = bus[q] ? 0.f : e.cls.rank == 0 ? 0.25f : e.cls.rank == 1 ? 0.6f : 1.f;
            if (d < 1.f) s.path_rules.push_back({static_cast<std::int32_t>(q), false, "trafficdensity", d, 0});
            if (const Limit l = limit_of(e); l.kmh > 0) s.path_rules.push_back({static_cast<std::int32_t>(q), false, "speedlimit", static_cast<float>(l.kmh), 0});
        }
        return s;
    }

    map::SplineInst inst_in(const Edge& e, std::size_t i, TileKey t) const { // as the tile's .map has it
        return inst(e, i, fr.to_file(e.pieces[i].p, t.first, t.second), fr.scale(t.second));
    }

    // What stands on the ground must lie in its own tile (OMSI looks for the ground in that tile only, and does not
    // show it otherwise): a crossing's lamps, trees and masts just over the edge go to the tile they are on.
    std::mutex stray_mu;
    std::map<TileKey, std::vector<map::MapObjectInst>> strays;
    std::map<std::int32_t, TileKey> id_tile; // the tile each spline and object was written in (stray_mu)
    void note_tile(const map::MapTileData& t) {
        std::lock_guard<std::mutex> lk(stray_mu);
        for (const auto& s : t.splines) id_tile[s.id] = {t.grid_x, t.grid_y};
        for (const auto& o : t.objects) id_tile[o.id] = {t.grid_x, t.grid_y};
    }
    // its place in the global.cfg's list, as the timetables name it (-1: not on the map). Not tile_order's: the tiles are
    // made several at a time and listed as each one begins, so a few stand in another order there
    std::map<TileKey, int> cfg_place;
    int tile_index_of(std::int32_t id) const {
        const auto i = id_tile.find(id);
        if (i == id_tile.end()) return -1;
        const auto o = cfg_place.find(i->second);
        return o == cfg_place.end() ? -1 : o->second;
    }
    void close_bus_ways(int ci, map::MapObjectInst& o) const;
    void send_strays(map::MapTileData& t);
    void place_strays(const fs::path& dir);
    bool load_routes();
    bool match_gtfs();
    std::vector<const Hop*> through(int cluster, std::int32_t from, int lane, std::int32_t to, int* to_lane) const;
    void find_country();
    void city_lights(const fs::path& cache);
    std::vector<std::vector<SignalAxis>> axes; // per crossing: the stages of its lights, where it does not have its own
    void plan_tiles();
    // (route_map_gen_edits.inc.cpp) what was changed in the preview
    struct Under { // a street that is not generated, where an added bridge passes over it
        std::int64_t a = 0, b = 0;
        std::vector<V2d> line;
    };
    std::vector<Under> unders;
    void find_under();
    [[nodiscard]] std::function<double(V2d)> at_the_rails(const std::vector<std::vector<V2d>>& rails) const;
    [[nodiscard]] std::vector<std::vector<V2d>> to_pass_over(const std::vector<std::vector<V2d>>& rails) const;
    Network bikes; // the bike paths of their own: only edges, their pieces on the map's tiles
    void lay_bikes();
    std::vector<fs::path> write_bike_road() const; // its spline, where the map has none yet: the files made
    void put_bikes(map::MapTileData& t) const;
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, V2d>>> bare_at, lived_at; // stretches without / with houses, by 60 m
    void index_bare();
    [[nodiscard]] bool may_build(const std::vector<V2d>& poly) const;
    [[nodiscard]] static std::string line_number(std::string ref) { // "124B" is a branch of the 124
        while (ref.size() > 1 && !std::isdigit(static_cast<unsigned char>(ref.back())) && std::isdigit(static_cast<unsigned char>(ref[0]))) ref.pop_back();
        return ref;
    }
    struct Depot { // a group of ailists.cfg
        std::string name, bus;
        int yard = 0; // Route::yard: each depot's buses are a group of their own
    };
    [[nodiscard]] std::string bus_of(const std::string& ref) const;
    [[nodiscard]] std::vector<Depot> depots() const; // the first one: the line's own
    [[nodiscard]] std::string depot_of(const std::string& ref, int yard = 0) const;
    void write_picture() const; // (route_map_gen_picture.inc.cpp) maps\<map>\picture.jpg
    void draw_picture() const;
    void load_areas();
    [[nodiscard]] int area_at(V2d p, unsigned kinds) const; // kinds: bits of Area::kind
    [[nodiscard]] static bool in_area(const Area& a, V2d p);
    [[nodiscard]] static int kind_of(const Tags& t, Use& use);
    void load_multi_areas();
    void load_walks();
    [[nodiscard]] const Walk* walk_near(V2d p, double within) const;
    [[nodiscard]] bool near_street(V2d p, double within) const;
    void index_roads();
    [[nodiscard]] bool is_hung(const Cluster& c) const;
    // (route_map_gen_real.inc.cpp) what the map says is there: zebras, water, piers, rails, the lines' arrows
    struct Zebra {
        V2d p;
        bool painted = true;
        bool lights = false; // (those who cross have lights)
        bool lone = false; // (put on its street already)
    };
    std::vector<Zebra> zebras;
    std::map<std::pair<int, int>, std::vector<int>> zebra_grid; // by 40 m
    void load_zebras();
    [[nodiscard]] bool zebra_on(int cluster, int edge) const;
    void add_towers(map::MapTileData& t);        // (route_map_gen_sights.inc.cpp)
    void add_illuminations(map::MapTileData& t);
    // (route_map_gen_places.inc.cpp) stations, and Blackpool's and Asturias' own things
    struct GreatPlace {
        std::string stem;
        V2d p;
        double z = 0;
    };
    std::map<TileKey, std::vector<GreatPlace>> great_places;
    std::vector<std::vector<V2d>> small_stations; // no house on them
    std::mutex place_mu;
    std::set<std::string> place_done;
    template <class F> fs::path own_place(const std::string& stem, F&& build);
    [[nodiscard]] places::Site site_of(const std::vector<V2d>& ring, V2d c, double k) const;
    bool keep_place(const std::string& stem, places::Model&& m, V2d c, const std::vector<V2d>& ring);
    bool make_place(std::size_t ai, bool open);
    void make_small_stations();
    void add_great_places(map::MapTileData& t);
    bool add_bays(map::MapTileData& t, V2d at_kerb, V2d d, V2d out, double z, double room);
    std::pair<fs::path, fs::path> red_stops();
    void add_promenade(map::MapTileData& t);
    void add_zebras(map::MapTileData& t); // the ones between two crossings
    void clip_water();
    void load_coast();
    std::map<TileKey, std::array<double, 4>> water; // by tile: its corners' heights, SW SE NW NE
    void sink_water();
    bool bend_water(const std::map<TileKey, std::vector<char>>& is, const std::map<TileKey, std::vector<float>>& was, const std::set<std::pair<int, int>>& theirs);
    bool lower_water(std::map<TileKey, std::vector<char>>& is, const std::map<TileKey, std::vector<float>>& was, const std::set<std::pair<int, int>>& theirs);
    struct Shore { // a place on the water's edge
        V2d p, in;          // in: towards the water
        float wide = 0;     // how wide the water is there, up to 16 m
        bool paved = false; // a quay
    };
    std::vector<Shore> shore;
    std::map<std::pair<int, int>, std::vector<int>> shore_grid; // by 8 m
    void find_shore();
    [[nodiscard]] double shore_gap(V2d p, double most, const Shore** at = nullptr) const; // 1e9: none within `most`
    [[nodiscard]] bool water_level(V2d p, double& z) const;
    void write_water(const fs::path& tile, TileKey k);
    void add_piers(map::MapTileData& t);
    struct Rail {
        Edge e;
        std::vector<char> in_road; // by piece: 0 on its bed, 1 in a street's asphalt, 2 on a deck over a sunken one
        int chain = -1;            // a line's own track: which stretch of it
        bool deep = false;         // in a tunnel of its own (route_map_gen_metro.inc.cpp): all its in_road are 4
        std::size_t edge = 0;      // of the network lay_rails made, and where on it this begins
        double from = 0;
        std::vector<metro::Section> sections; // (deep) by piece
        std::vector<char> rim;     // by piece, of those on a deck: its edges with a parapet (rail_deck_file)
    };
    std::vector<Rail> tracks;    // the deep ones last
    std::size_t open_tracks = 0; // how many are not
    [[nodiscard]] std::span<const Rail> surface() const { return {tracks.data(), open_tracks}; }
    // (route_map_gen_metro.inc.cpp) the railways under the ground
    struct MetroPoint { // their tracks, every 2 m
        V2d p, d;
        double z, s;
        int edge;
    };
    struct MetroMouth {
        V2d p, u; // where one comes out, going u
        int door = -1;
    };
    struct MetroHall {
        struct Track {
            std::size_t edge;
            double a, b; // where its platform begins and ends on it
            bool along;
        };
        struct Row { // across it, s metres from its middle; x: its tracks from the left to the right
            double s = 0;
            Spot at;
            std::vector<double> x;
        };
        std::string name;
        double z = 0, top = 0;
        bool mono = false;
        std::vector<Track> tracks;
        std::vector<Row> rows;
        std::vector<MetroMouth> mouths;
        std::vector<std::pair<V2d, double>> people;
    };
    struct MetroStop { // where the front of a train halts
        std::size_t edge = 0;
        double s = 0;
        bool fwd = true;
        std::string name;
        Spot at;
        std::int32_t id = 0;
    };
    struct MetroThing {
        std::string stem;
        V2d p;
        double z = 0, heading = 0;
        bool cuts = false; // a hole in the ground
    };
    struct MetroCall {
        std::size_t stop;
        int entry;
        double in, total;
    };
    using MetroKeep = std::function<void(const std::string&, V2d, double, double, bool)>;
    using MetroMoving = std::function<void(V2d, V2d, double, double, bool)>;
    using MetroWalk = std::function<void(V2d, V2d, double, double)>;
    using MetroSteps = std::function<void(metro::Mesher&, V2d, V2d, double, double, double, double)>;
    bool metro_on = false; // (a map being made: what is added to one has none)
    std::vector<MetroPoint> metro_pts;
    std::map<std::pair<int, int>, std::vector<int>> metro_at;
    std::vector<MetroHall> metro_halls;
    std::vector<MetroStop> metro_stops;
    std::map<TileKey, std::vector<MetroThing>> metro_things;
    std::vector<Edge> metro_walks;
    std::vector<Edge> metro_paths();
    void sink_metro(Network& n, const std::vector<char>& deep, std::size_t own);
    [[nodiscard]] metro::Section metro_section(std::size_t edge, double s, const Spot& at, bool mono) const;
    [[nodiscard]] bool metro_open(const Spot& at) const;
    void find_metro_mouths(std::vector<Rs>& keep);
    void write_metro_splines();
    void plan_metro();
    void build_metro_hall(MetroHall& H, std::size_t number, const MetroKeep& keep, const MetroMoving& moving, const MetroWalk& walk);
    void build_metro_way(const std::vector<V2d>& w, const MetroMouth& M, double z, double rise, const std::string& stem, const std::string& name, const MetroMoving& moving, const MetroSteps& steps, const MetroKeep& keep);
    void add_metro(map::MapTileData& t);
    [[nodiscard]] double metro_halt(const Rail& r, bool fwd, double q) const;
    [[nodiscard]] std::vector<MetroCall> metro_calls(const std::vector<std::pair<std::size_t, bool>>& way) const;
    // (route_map_gen_rail.inc.cpp) the lines that run on rails
    struct RailZ { // their tracks, every 5 m: how high, over a bridge or not, how much over the ground
        V2d p;
        double z = 0, up = 0;
        bool deck = false;
        int next = -1;
    };
    std::vector<RailZ> rail_z;
    std::map<std::pair<int, int>, std::vector<int>> rail_z_at;
    std::set<EditSeg> own_rails;
    std::set<EditSeg> high_rails; // those, and the railways that go over a street by a bridge
    std::size_t own_chains = 0;   // of rail_chains(): how many are a line's own, the first ones
    struct RailStop {
        std::string name;
        Spot at, wait;         // where the train's front halts, facing its way; the middle of its platform
        double s = 0, in = 0;  // along the line's way, and along its stretch `leg` (Route::rail_way)
        std::size_t leg = 0;
        double side = 0;       // where people wait: that far to the right of the track
        bool plat = false;
        bool deep = false;     // in a station under the ground
        TileKey tile;
        std::int32_t id = 0;
    };
    std::vector<RailStop> rail_stops;
    std::vector<Edge> rail_chains();
    // (route_map_gen_monorail.inc.cpp)
    std::vector<std::pair<V2d, V2d>> passages; // where one goes through a building
    void tidy_monorails();
    void find_passages();
    [[nodiscard]] bool passage_at(V2d p) const;
    struct MonoRun {
        const std::vector<RailZ>* v;
        std::vector<double>* z;
        double step;
    };
    void monorail_profiles(std::vector<MonoRun>& runs) const;
    bool add_pierced(o3d::WritableMesh& m, const House& h, V2d c, double z0, double k) const;
    [[nodiscard]] static std::string track_file(const Rail& r, std::size_t i);
    // The street up on a bridge that runs along d right there, no further than `reach` from its paving: its height, and how
    // far outside its asphalt p is. A tramway over a bridge of a street's has no other deck than that.
    bool deck_along(V2d p, V2d d, double reach, double& z, double& gap) const;
    [[nodiscard]] bool on_street_bridge(const OWay& w) const;
    const RailZ* rail_height(V2d p, double reach, double& z) const;
    void place_rail_stops();
    void add_rail_stops(map::MapTileData& t);
    void add_tram_stops(map::MapTileData& t);
    // (route_map_gen_catenary.inc.cpp) switches, wires, signals and crossing signs, by tile
    struct RailThing {
        std::string stem;
        V2d p;
        double z = 0;
    };
    std::map<TileKey, std::vector<RailThing>> rail_things;
    void plan_rail_things();
    void add_rail_things(map::MapTileData& t);
    // (route_map_gen_wires.inc.cpp) the wires of the trams and the trolleybuses, and what they hang from
    std::once_flag wires_once, seafront_once;
    std::map<TileKey, std::pair<std::string, double>> seafront_things; // (route_map_gen_seafront.inc.cpp) each tile's: its stem, its height
    void plan_seafront();
    void add_seafront(map::MapTileData& t);
    std::map<TileKey, std::vector<RailThing>> wire_things;
    void plan_wires();
    void add_wires(map::MapTileData& t); // (after add_houses: they are tied to the fronts)
    void write_rail_lines(tt::TimeTableData& d, std::set<std::string>& names, const std::unordered_map<std::int32_t, int>& first_path);
    void write_rail_rules(bool add = false) const; // add: to the map's own, what it does not list yet
    void lay_rails();
    std::vector<fs::path> write_rail_road() const;
    void put_rails(map::MapTileData& t) const;
    // (route_map_gen_trains.inc.cpp) what runs on them
    double rail_speed(const Rail& r, std::size_t i) const;
    void write_trains(tt::TimeTableData& d, std::set<std::string>& names, const std::unordered_map<std::int32_t, int>& first_path);
    void write_train_groups() const;
    void add_arrows(map::MapTileData& t);
    double measure(const Edge& e) const;
    void sample_palette();
    // (route_map_gen_tones.inc.cpp) the asphalt and the sidewalk each street has on the photo
    void tone_streets();
    void write_tones(std::ostream& o) const;
    [[nodiscard]] std::pair<int, int> cross_look(int ci) const; // a crossing's: what most of its streets have
    [[nodiscard]] std::string road_tex(int edge) const { return road_tile(net.edges[static_cast<std::size_t>(edge)].cls.tone); }
    [[nodiscard]] std::string side_tex(int edge) const { return side_tile(net.edges[static_cast<std::size_t>(edge)].cls.walk); }
    // (route_map_gen_marks.inc.cpp) what the map or the photo shows painted on the streets
    [[nodiscard]] bool yellow_box(int ci) const;
    void add_marks(map::MapTileData& t);
    void add_hong_kong(map::MapTileData& t);
    void put_look(map::MapTileData& t, V2d p, double z, double heading, double slope, bool right);
    struct RoadNote { // a sign or a hump on a street: 0 stop, 1 give way, 2 hump, 3 cushions
        V2d p;
        int what;
        bool all = false; // (a stop) every street that comes there has one
    };
    std::vector<RoadNote> road_notes;
    std::once_flag notes_once;
    void load_notes();
    // (route_map_gen_signs.inc.cpp) the signs at the streets' sides, their names at the corners, their lamps
    struct RoadSigns;
    std::shared_ptr<RoadSigns> road_signs;
    std::once_flag signs_once, lamps_once;
    std::vector<std::vector<LampSpot>> lamps_there; // by street: the mapped ones
    [[nodiscard]] std::string sign_country() const;
    // (route_map_gen_lamps.inc.cpp) every street's, by street; what is said of the mapped ones; the country they are of
    std::vector<std::vector<LampSpot>> lamps_plan;
    std::vector<LampTold> lamp_notes;
    std::map<std::pair<int, int>, std::vector<LampKeep>> lamps_keep; // by cell: what they keep off
    std::string lamp_cc;
    bool own_lamps = false;
    std::mutex lamp_mu;
    std::map<std::string, bool> lamp_done; // the models written
    void plan_streets_lamps();
    [[nodiscard]] const std::vector<LampSpot>& lamps_of(const Edge& e);
    fs::path own_lamp(const LampLook& l);
    bool put_lamp(map::MapTileData& t, const Edge& e, const LampSpot& l, V2d q, double z, V2d to_road);
    [[nodiscard]] fs::path place_lamp(bool plaza);
    [[nodiscard]] double off_asphalt(V2d p) const; // how far p is from any street's asphalt (< 0: on it)
    [[nodiscard]] std::vector<V2d> plate_feet(const TileKey& k) const;
    void add_signs(map::MapTileData& t);
    // (route_map_gen_steps.inc.cpp) crossings of a railway, paths, streets without cars, ways under and over
    struct FootWork;
    std::shared_ptr<const FootWork> foot_work;
    std::once_flag steps_once, malls_once;
    std::mutex foot_mu;
    std::map<TileKey, std::vector<std::pair<V2d, double>>> foot_took; // what they stand on, for what is put there later
    std::vector<std::pair<V2d, Tags>> crossing_notes;                // railway=level_crossing
    std::vector<V2d> ways_down;                                      // railway=subway_entrance: another draws what is there
    std::map<std::pair<int, int>, std::vector<V2d>> malls;           // by 20 m: the streets without cars, every 3 m
    void plan_steps();
    void add_steps(map::MapTileData& t);
    std::vector<std::vector<std::array<V2d, 3>>> plate_tri; // each crossing as it will be, from above
    std::once_flag isles_once;
    std::map<TileKey, std::vector<isles::Plate>> isles_on;
    void plan_isles();
    void add_isles(map::MapTileData& t);
    [[nodiscard]] double track_off(V2d p) const;
    [[nodiscard]] double cars_gap(V2d p, bool asphalt = false) const;
    [[nodiscard]] bool on_promenade(V2d p, double within);
    [[nodiscard]] double plat_off(V2d p) const; // to the nearest platform's edge (negative: on it)
    [[nodiscard]] double feet_z(V2d p) const;   // what one stands on off the streets: a platform, the ground
    [[nodiscard]] bool in_hall(V2d p) const;    // in a station somebody draws as one
    [[nodiscard]] std::vector<std::pair<V2d, double>> foot_taken(const map::MapTileData& t);
    // (route_map_gen_corners.inc.cpp) what stands on the sidewalks and at the corners besides
    struct Corners;
    struct Seen { // something mapped
        std::int64_t id = 0;
        V2d p;
        Tags tags;
    };
    std::shared_ptr<Corners> corners_;
    std::once_flag corners_once;
    std::vector<Seen> corner_told; // the ones plan_decor came upon
    void fetch_things();
    Corners& corners_of();
    [[nodiscard]] int street_life(const Corners& c, const Edge& e, V2d p) const;
    std::vector<V2d> pole_feet(const TileKey& k);
    void add_corner_things(map::MapTileData& t);
    void find_squares(); // (route_map_gen_green.inc.cpp) the green blocks nobody has mapped
    void write_library();
    void look_at_lanes(const fs::path& map_dir) const; // does every lane laid run on into the next (lane_check.hpp): told in the log
    std::vector<fs::path> check_splines() const; // every .sli the streets name is there: the missing ones made, the log told
    void number_all();
    void list_needs();
    void turn_rounds();
    void drop_stubs(std::vector<Step>& steps) const;
    void need_ways(std::vector<Step>& steps);
    struct Deck { V2d p, d; double half = 0, len = 0, z = 0; };
    std::vector<Deck> decks; // the stretches of road on a bridge or a ramp
    [[nodiscard]] bool below_deck(V2d p, double z) const { // something this high would stick through a bridge
        for (const auto& k : decks)
            if (k.z > z + 1.5 && k.z < z + 11 && std::fabs(cross(k.d, p - k.p)) < k.half + 1 && std::fabs(dot(k.d, p - k.p)) < k.len) return true;
        return false;
    }
    [[nodiscard]] std::vector<std::pair<std::int32_t, std::int32_t>> missing_ways(int cluster) const;
    TurnRules turns;
    std::vector<std::vector<int>> inner; // by crossing: the streets inside it
    std::set<std::pair<std::int64_t, std::int64_t>> apart;
    std::atomic<int> n_cut{0}, n_added{0}, n_lost{0}, n_off{0}, n_taper{0}, n_round{0};
    struct Plan {
        bool ok = false;
        std::vector<editor::JunctionLaneRule> rules;
        std::vector<editor::JunctionLinkPick> picks;
        int off = 0, cut = 0, added = 0, lost = 0; // lanes over a kerb, ways taken out, put in, not possible
        float radius = 0;                          // the corners that left the fewest lanes over a kerb
        std::vector<std::int32_t> ids;             // the streets' splines it speaks of
        std::vector<editor::JunctionArmInfo> arms; // its mouths
    };
    std::map<std::uint64_t, Plan> plans; // the crossings already judged, by what they are made of
    std::mutex plans_mu;
    [[nodiscard]] Plan plan_of(int ci, const std::vector<map::SplineInst>& arms, const editor::JunctionParams& p);
    [[nodiscard]] std::vector<map::SplineInst> arms_of(int ci) const;
    [[nodiscard]] Plan plan_crossing(int ci, const std::vector<map::SplineInst>& arms, editor::JunctionParams p) const;
    void split_crossings(const std::function<void()>& make);
    // (route_map_gen_mouths.inc.cpp) crossings with room for their turns
    std::map<std::pair<std::int64_t, std::int64_t>, double> mouths; // a street's end (its node, the one after it) -> metres it stops further out (less than 0: further in)
    std::map<std::int64_t, float> corner_r;                         // a crossing's lowest node -> its corners' radius, where not the usual one
    struct MouthCase;
    static void shorten(Edge& e, bool b, double d);
    static void stretch(Edge& e, bool b, double d);
    [[nodiscard]] static std::pair<std::int64_t, std::int64_t> mouth_key(const Edge& e, bool b);
    [[nodiscard]] SeenAt photo_at(V2d mid);
    void set_mouths();
    std::once_flag bus_light_once; // (its files are written: by one thread)
    fs::path bus_light;
    std::once_flag lights_once;
    SignalLook lights_look; // (signals_here)
    void mouth_case(int ci, MouthCase& m);
    [[nodiscard]] double lie_over(const MouthCase& m, const Network& n) const;
    [[nodiscard]] double judge_mouths(const MouthCase& m, const std::vector<double>& out, float round, double* lost = nullptr) const;
    [[nodiscard]] int ways_short(const std::vector<map::SplineInst>& arms, editor::JunctionParams p, const editor::JunctionResult& r, const std::vector<std::pair<std::int32_t, std::int32_t>>& must) const;
    void open_mouths(const std::function<void()>& make);
    std::atomic<int> n_corner{0}, n_seen{0};
    // (route_map_gen_fit.inc.cpp) each crossing as its photo shows it
    std::vector<CrossHint> hints; // (on the map's plane)
    std::map<std::pair<int, int>, std::vector<int>> hint_grid; // by 40 m
    std::once_flag hints_once;
    void load_hints();
    [[nodiscard]] std::vector<CrossHint> hints_at(V2d c, double r);
    [[nodiscard]] std::vector<editor::RealIsland> mapped_islands(int ci);
    std::vector<Island> isles; // (hints_once)
    [[nodiscard]] bool photo_crossing(int ci) const;
    bool fit_photo(int ci, const std::vector<map::SplineInst>& arms, editor::JunctionParams& p, editor::JunctionResult& r, const SeenAt& photo);
    std::atomic<int> n_compared{0}, n_better{0}, n_known{0};
    // (route_map_gen_kept.inc.cpp) what was worked out before
    struct Kept;
    std::shared_ptr<Kept> kept_;
    std::once_flag kept_once;
    Kept& kept();
    [[nodiscard]] std::uint64_t fit_key(const std::vector<map::SplineInst>& arms, const editor::JunctionResult& r, const CrossSeen& seen) const;
    int fit_before(int ci, std::uint64_t key, const std::vector<map::SplineInst>& arms, editor::JunctionParams& p, editor::JunctionResult& r);
    void keep_fit(int ci, std::uint64_t key, const std::vector<map::SplineInst>& arms, const CrossFit& f);
    [[nodiscard]] std::uint64_t net_key() const;
    bool net_before(std::uint64_t key);
    void keep_net(std::uint64_t key);
    // (route_map_gen_update.inc.cpp) a map made again beside the one there is: its folder and its library's name
    fs::path aside_root;
    std::atomic<int> n_unwritten{0};   // files of the map that could not be written
    std::string why_unwritten;         // the first one's reason
    std::mutex unwritten_mu;
    void not_written(const std::string& name);
    std::string aside_lib;
    std::atomic<long long> like_was{0}, like_now{0}; // (sums, in 1/10000)
    void add_crossing(map::MapTileData& t, int ci);
    const SignalLook& signals_here();
    bool add_lights(map::MapTileData& t, int ci, const editor::JunctionResult& r, std::int32_t object);
    bool build_crossing(int ci, editor::JunctionResult& r, V2d& at, bool* fitted = nullptr); // fitted: is it one of its own, off its photo?
    void read_hops(int ci, const editor::JunctionResult& r, V2d& at);
    // crossings that are alike (route_map_gen_share.inc.cpp)
    struct Group {
        int lead = -1;  // the crossing it is made from
        int users = 1;
        std::vector<std::pair<int, bool>> ends; // its streets (edge, at its end b), clockwise
        std::once_flag once;
        bool ok = false;
        editor::JunctionResult r;
        V2d at;
        fs::path sco;
    };
    struct Share {
        int group = -1;
        double rot = 0; // anticlockwise from the lead's
        V2d t;          // its middle's place from the cluster's
        double dz = 0;
        std::vector<std::pair<int, bool>> ends; // in the lead's order; empty: it is the lead
    };
    std::deque<Group> groups;
    std::vector<Share> share; // by cluster
    std::atomic<int> n_reused{0};
    bool move_end(Edge& e, bool b, V2d p, V2d dir, double z, double slope);
    void share_crossings();
    [[nodiscard]] editor::JunctionResult as_member(const Group& g, const Share& s) const;
    [[nodiscard]] std::vector<editor::JunctionWay> streets_beside(int ci, bool own = false, bool inside = false) const; // inside: and through the crossings next to it
    fs::path case_dir;       // (tests: OMSI_CROSS_DUMP, where each crossing's case goes)
    bool cross_only = false; // (tests: OMSI_CROSS_ONLY, the crossings and nothing else, no map written)
    void add_houses(map::MapTileData& t);
    // (route_map_gen_houses.inc.cpp)
    struct Stock { // one of the game's own buildings
        fs::path sco;
        int front = 0;                          // 0: its front looks along its own +x, 1: +y, 2: -x, 3: -y
        double width = 0, depth = 0, height = 0; // along the street, away from it, up
        V2d mid;                                // the middle of its outline, in its own frame
    };
    std::vector<Stock> stock;
    struct ShopAt { // a shop's front on a wall of a house, on the plane
        ShopFront f;
        V2d a, b;                             // that wall
        double high = 0, floor = 0, low = 0;  // how much of it is free, its floor (absolute), from there to the lowest ground
        double room = 0, above = 0;           // to the kerb (0: nothing stands out), the wall over its board
        bool back = false;                    // it stands back from the sidewalk: no garden before it
        std::vector<std::pair<ShopThing, double>> things; // what stands before it, how high the ground is there
    };
    struct Lot { // a house nobody has drawn on the map
        House h;
        V2d c, out;     // its middle, the way from the street to its back
        int stock = -1; // this building instead; h is the slab it stands on then
        bool may_sell = false; // a house as far as anybody has said: it may have a shop
        double yard = 0;       // the garden or yard before it, m (0: on the sidewalk's edge)
        HouseShape shape;      // its roof (house_shapes.hpp)
        std::vector<std::shared_ptr<const Skin>> skins; // as it was photographed: drawn instead of h
        std::vector<House> more; // (route_map_gen_volumes.inc.cpp) what stands on h or is the building instead of it: on the plane, their bases over its door
        bool bare = false;       // h itself is not built, only they are
        bool counted = false;  // somebody has counted its storeys, or measured it
        int kin = -1;          // which series of like houses it is of (look_rules.hpp)
        std::vector<ShopAt> shops; // on its ground floor
    };
    // (route_map_gen_shops.inc.cpp) the shops along the streets
    struct Shopping {
        std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
        std::future<std::vector<PlaceSeen>> f;
        ~Shopping() { *stop = true; }
    } shopping;
    ShopStyle shop_look; // what they are like in this country
    std::once_flag shops_once;
    std::vector<ShopSeen> shops_all;
    void fetch_shops(const std::vector<Box>& boxes);
    const std::vector<ShopSeen>& shops_known();
    void plan_shops();
    [[nodiscard]] std::vector<std::pair<V2d, double>> shop_feet(const TileKey& k) const; // (after add_houses)
    void add_shops(o3d::WritableMesh& m, const Lot& l, V2d c, double k, double z0) const;
    [[nodiscard]] static bool shop_over(const Lot& l, std::size_t wall, double s0, double s1, double k);
    std::map<std::string, std::string> pictures; // of the skins: where each is on this computer
    void fetch_skins();
    void add_skins(map::MapTileData& t, const std::vector<const Lot*>& v, V2d c, double z0, double k, const std::string& stem);
    std::map<TileKey, std::vector<Lot>> lots;
    std::vector<char> area_out; // by area: a building left out (on a street, out of sight)
    // (route_map_gen_prints.inc.cpp) the houses OpenStreetMap has not got, how high they are, each brought to its street
    struct Asked { // what the servers answered
        std::vector<Footprint> prints, volumes; // (volumes: what buildings are made of, only for their heights)
        std::size_t surveyed = 0;               // of prints, the first ones: drawn to the metre
        RoofHeights roofs;
        bool ok = false, high = false;
        std::string why, why_low; // what went wrong
        std::set<std::string> who; // whose measurements the houses' are, beyond Overture's
        std::vector<Footprint> parts; // of Overture's buildings
    };
    struct Asking {
        std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
        std::future<Asked> f; // (waited for when it goes: told to stop first)
        ~Asking() { *stop = true; }
    } asked;
    struct Told { // of a building's height: measured, guessed from space (m), its floors; 0 not known
        double height = 0, estimate = 0;
        int floors = 0;
        bool placed = false; // it has been cut back from the streets already
        double yard = 0;     // it has been put so far behind the sidewalk's edge
        bool exact = false;  // a survey's outline: it stands where it is
        std::vector<std::shared_ptr<const Skin>> skins;
        double skinned = 0;  // m2 of them
        std::vector<MappedPart> parts; // what it is mapped as made of
    };
    std::vector<Told> told;     // by area
    std::deque<Tags> print_tags; // (areas point at them)
    std::size_t rs_streets = 0; // of rs, the streets and crossings (the bike paths come after them)
    bool prints_ok = false;     // the outlines are whole: where there is none, nothing is built
    [[nodiscard]] int city_at(V2d p) const; // whose look the houses there have (all_looks())
    [[nodiscard]] double yard_of(int edge, bool left, int city) const; // how far back the houses of a side of a street stand
    std::set<int> faced;        // the looks whose pictures the map has: photographed fronts
    bool looks_asked = false;
    std::future<std::set<int>> looks_made; // (start_looks: faced, as soon as their pictures are in the map's folder)
    void start_looks();
    std::map<std::pair<int, int>, std::vector<const Lot*>> lot_at; // by 40 m: the houses as they are built
    [[nodiscard]] Around around_of(const Lot& l, V2d c, double k, double z0) const;
    [[nodiscard]] bool latin() const;
    void fetch_houses();
    void real_houses();
    std::once_flag lots_once;
    void load_stock();
    void plan_houses();
    void settle_houses(); // all of them, once: it moves walls back, which others read (area_at)
    bool high_front(House& h, const Tags* t, double area, bool photos, bool part = false) const; // (route_map_gen_tall.inc.cpp)
    std::future<bool> settle_high();
    void dress_houses(); // their street sides, their corners, their fronts
    // (route_map_gen_series.inc.cpp) houses built all alike
    void find_series(const std::vector<Lot*>& all) const;
    static int join_series(const std::vector<Lot*>& all, std::vector<std::vector<V2d>>& poly, std::vector<std::vector<Wall>>& sides);
    void hide_walls(); // (route_map_gen_walls.inc.cpp)
    void join_parts(const std::vector<Footprint>& parts); // (route_map_gen_volumes.inc.cpp)
    void compose(Lot& l, std::size_t ai);
    void add_pieces(o3d::WritableMesh& m, const Lot& l, const House& h, V2d c, double k) const;
    void volume_pictures() const;
    std::vector<char> area_spired; // by area: a church with its tower in its own model
    mutable bool volumes_drawn = false;
    [[nodiscard]] double street_within(V2d p, double most) const;
    [[nodiscard]] bool house_shows(const std::vector<V2d>& poly, int floors) const;
    struct Look { // what the photo shows on a lot: shares of its points, and how much its lightness varies
        double green = 0, street = 0, dark = 0, light = 0, red = 0, spread = 0, edges = 0;
    };
    [[nodiscard]] Look look_at(const std::vector<V2d>& lot, Rgb street) const;
    [[nodiscard]] bool roofs_there(const std::vector<V2d>& lot, Rgb street) const;
    [[nodiscard]] Rgb street_tone(const Edge& e) const;
    void add_green(map::MapTileData& t);
    // (route_map_gen_outdoors.inc.cpp) beaches, their tents and umbrellas, what lies in a wood, tables in the squares
    std::vector<std::pair<V2d, double>> add_outdoors(map::MapTileData& t);
    [[nodiscard]] static bool sand_pit(const Area& a);
    [[nodiscard]] bool in_sand_pit(V2d p) const;
    void add_places(map::MapTileData& t); // (add_green's first step: trees keep off them)
    // what grows on each tile's photo (photo_read.hpp), read once
    std::mutex grown_mu;
    std::map<TileKey, std::shared_ptr<const Greenery>> grown_kept;
    std::shared_ptr<const Greenery> grown_on(TileKey k); // (nullptr: no photo)
    [[nodiscard]] int grows(V2d p);                      // Greenery's kinds; -1: no photo
    [[nodiscard]] Rgb clear_color(V2d p, int r = 1);     // color() without the photo's haze and cast
    void sort_greens();                                  // which greens are squares somebody goes to
    // (route_map_gen_forest.inc.cpp) the leaves' measured heights, and the closed woods
    CanopyHeights leaves;
    void fetch_leaves(const std::vector<Box>& boxes, const fs::path& cache);
    [[nodiscard]] std::vector<float> leaves_on(TileKey k) const; // 512 x 512, the first row the south; empty: not known
    [[nodiscard]] double way_within(V2d p, double most) const;
    [[nodiscard]] double tree_most(V2d p, double r) const;
    std::vector<float> wood_on(TileKey k, const std::vector<float>& leaf, int n);
    void add_forest(map::MapTileData& t, std::vector<float> cells, int n, const std::vector<float>& away, double from, const std::vector<Crown>& alone);
    int far_woods(o3d::WritableMesh& mesh, const CanopyHeights& all, TileKey k, V2d mid, double m, int away, const std::function<bool(V2d)>& wet, const std::function<double(V2d)>& real,
                  const std::function<double(V2d)>& drawn) const;
    void add_lamps(map::MapTileData& t);
    std::atomic<bool> lamps_told{false};
    void add_parked(map::MapTileData& t);
    // (route_map_gen_decor.inc.cpp) the lorries of the yards
    std::once_flag truck_once;
    bool truck_there = false;
    fs::path own_truck(const decor::Mark& m);
    // (route_map_gen_bins.inc.cpp) containers and wheelie bins
    std::once_flag bins_once, real_bins_once;
    bool bins_there = false;
    std::vector<V2d> real_bins_at;
    std::mutex car_bins_mu;
    std::map<TileKey, std::vector<std::pair<V2d, V2d>>> car_bins; // where they are by tile, and which way they look
    [[nodiscard]] bool buenos_aires(V2d p) const;
    fs::path own_bin(const char* name);
    const std::vector<V2d>& real_bins();
    bool bin_for_car(map::MapTileData& t, V2d p, double z, V2d in, unsigned h);
    void add_bins(map::MapTileData& t);
    // (route_map_gen_decks.inc.cpp) the parapets of the railways' decks, the piers under all there is up in the air
    void plan_rims();
    struct Carrying {
        std::vector<Bent> bents;
        std::vector<DeckWall> walls;
        std::vector<std::pair<V2d, std::pair<V2d, double>>> posts; // where a parapet ends: along, how high
    };
    std::once_flag bents_once;
    std::map<TileKey, Carrying> carried;
    std::map<TileKey, std::vector<std::pair<V2d, double>>> deck_keep; // where no tree may grow for them, how far round
    std::map<std::pair<int, int>, std::vector<const std::vector<V2d>*>> house_at; // by 20 m: the outlines
    [[nodiscard]] bool in_house(V2d p) const;
    void plan_bents();
    void add_pillars(map::MapTileData& t);
    // (route_map_gen_edges.inc.cpp) medians, retaining walls and slopes, fences, walls round the plots, outdoor stairs
    struct PlotWall { // told by add_houses: along the street side of a yard, or between two
        V2d a, b;     // the yard to its left
        double za = 0, zb = 0;
        std::vector<std::pair<double, double>> open; // metres from a: a drive, a path
        unsigned seed = 0;
    };
    struct Stairs {
        edges::Way way; // from its foot up
        edges::Flight flight;
        unsigned seed = 0;
    };
    struct Mapped { // a wall, fence or hedge of OpenStreetMap
        std::vector<V2d> p;
        edges::Barrier b;
        V2d lo, hi;
        std::vector<std::pair<V2d, double>> open; // its gates: where, half as wide as they are
        unsigned seed = 0;
    };
    OsmData edge_osm; // (what fetch_decor asked for them; empty once they are planned)
    std::vector<Mapped> mapped;
    std::map<std::pair<int, int>, std::vector<V2d>> mapped_at, median_at; // by 10 m, a place every 2 m; every 4 m
    std::map<TileKey, std::vector<std::pair<V2d, double>>> yard_open;     // where a drive or a path comes out of a yard they go round
    using EdgeDraw = std::function<void(V2d, const std::function<void(edges::Pen&, edges::Pen&)>&)>; // where; what, into its cell's meshes
    std::once_flag edges_once;
    std::vector<edges::Strip> strips; // by edge
    std::vector<V2d> stop_way;        // by stop: along its kerb
    std::vector<edges::MedianRun> medians;
    std::vector<Stairs> flights;
    std::map<std::pair<int, int>, std::vector<int>> stop_at, flight_at; // by 40 m
    std::map<std::pair<int, int>, std::vector<V2d>> way_in;             // by 10 m: driven on, and none of the streets there are
    std::map<std::pair<int, int>, std::vector<V2d>> way_down;           // by 10 m: stairs to a way under or over, which somebody else draws
    std::mutex edges_mu;
    std::map<TileKey, std::vector<PlotWall>> plot_walls;
    std::map<TileKey, std::vector<std::pair<edges::Side, edges::Side>>> held; // the slopes behind walls
    [[nodiscard]] edges::Habits habits_here() const;
    [[nodiscard]] bool walled_plot(const Lot& l) const;
    [[nodiscard]] edges::Lie edge_lie();
    [[nodiscard]] bool edge_free(V2d p, double r, bool ways = true) const;
    void plan_edges();
    void add_edges(map::MapTileData& t);
    void add_fences(const map::MapTileData& t, const EdgeDraw& draw);
    void add_plot_walls(const map::MapTileData& t, const EdgeDraw& draw);
    [[nodiscard]] double held_up(V2d p, TileKey k);
    [[nodiscard]] std::function<void(V2d, V2d, double, double, const std::vector<std::pair<double, double>>&)> yard_wall(const Lot& l, TileKey tk, V2d c, double k, double z0);
    [[nodiscard]] bool some_at(const std::map<std::pair<int, int>, std::vector<V2d>>& grid, V2d p, double r) const;
    [[nodiscard]] V2d off_paving(V2d p) const;
    [[nodiscard]] double edge_foot(V2d p) const;
    [[nodiscard]] std::vector<std::string> barrier_questions() const;
    static void fetch_barriers(const std::vector<std::string>& ask, const fs::path& cache, Job& job, const std::atomic<bool>& stop, bool dead, OsmData& into);
    void plan_barriers(const edges::Habits& habit);
    void add_barriers(const map::MapTileData& t, const EdgeDraw& draw, const std::function<double(V2d)>& up);
    void add_tunnels(map::MapTileData& t); // (route_map_gen_tunnels.inc.cpp) the hill over them, their mouths
    std::string hill_texture();
    std::once_flag hill_once;
    std::string hill_tex;
    // (route_map_gen_decor.inc.cpp) great bridges, stations, landmarks, and what lies past the map's edge
    struct Far { // what the servers told of it
        OsmData osm;
        std::vector<Footprint> prints;
        bool lacking = false;
        CanopyHeights leaves; // coarse
        OsmData edges; // barrier=*, asked for on its own
        LandCover land;
    };
    struct DecorMark {
        decor::Mark m;
        V2d p;
        double heading = 0;
        int area = -1;
    };
    std::shared_ptr<std::atomic<bool>> far_stop = std::make_shared<std::atomic<bool>>(false);
    struct StopFar { // (before the future is waited for)
        std::shared_ptr<std::atomic<bool>> s;
        ~StopFar() { *s = true; }
    };
    std::future<std::unique_ptr<Far>> far_;
    std::future<std::unique_ptr<OsmData>> things_; // (route_map_gen_corners.inc.cpp)
    StopFar far_end{far_stop};
    std::map<TileKey, std::vector<std::string>> decor_whole; // models at a tile's middle, their heights the world's
    std::map<TileKey, std::vector<DecorMark>> decor_marks;
    std::set<int> no_pillars; // edges on a bridge with towers of its own
    bool far_lacking = true; // the decoration has nothing to go by
    LandCover land_cover; // what the world's map of it says the ground is, once plan_decor() has it
    [[nodiscard]] Land land_at(V2d p) const {
        if (land_cover.empty()) return Land::none;
        double la = 0, lo = 0;
        fr.to_latlon(p, la, lo);
        return land_cover.at(la, lo);
    }
    bool adding = false; // tiles to a map that is there already
    [[nodiscard]] int far_rings() const;
    void fetch_decor();
    void plan_decor();
    void add_decor(map::MapTileData& t);
    // (route_map_gen_station.inc.cpp) platforms, the roofs over them, stations
    struct StationAt {
        V2d p;
        std::int64_t id = 0;
        Tags tags;
        bool stop = false, small_ = false, under = false; // only where its trains halt; a halt; below ground or no railway's
        int year = 0;
    };
    struct StationPlat {
        std::vector<station::Cut> cuts; // on the plane; their heights once `set`
        std::string stem;
        std::int64_t id = 0;
        TileKey tile;
        V2d mid, lo, hi;
        bool low = false, set = false;
        int told = 0, of = -1; // (of: which of `stations`)
        std::vector<station::Span> mapped, houses[2];
        std::vector<station::Span> full; // where along it something stands (plan_stations)
    };
    struct StationHall {
        station::Hall h;
        std::int64_t id = 0;
        int plat = -1, of = -1;
        bool near_ = false;
    };
    std::unique_ptr<Far> far_got;
    station::Look station_look;
    station::Tracks rail_lines; // and which of `tracks` each is
    std::vector<std::size_t> rail_of;
    std::vector<StationAt> stations;
    std::vector<StationPlat> plats;
    std::vector<StationHall> station_halls;
    std::set<std::int64_t> of_station; // the outlines drawn as a part of one: no houses
    std::map<TileKey, std::vector<GreatPlace>> station_things;
    bool plats_planned = false;
    [[nodiscard]] const Far* far_data();
    [[nodiscard]] double street_gap(V2d p, bool low) const;
    [[nodiscard]] double plat_gap(V2d p) const; // to the nearest platform's edge, up to some 30 m (negative: on it)
    [[nodiscard]] double stand_z(V2d p) const;
    [[nodiscard]] V2d wait_at(V2d on, V2d d, double side) const;
    [[nodiscard]] bool rail_by(V2d p, double reach, double& z) const;
    void plan_platforms(bool late = false);
    void plan_stations();
    void add_stations(map::MapTileData& t);
    static void clear_far(const fs::path& scos, const std::vector<TileKey>& on);
    // (route_map_gen_fuel.inc.cpp) the filling stations
    std::map<TileKey, std::vector<MetroThing>> fuel_things;
    std::vector<std::vector<V2d>> fuel_rings;          // the ground they take, until claim_fuel gives it to `areas`
    std::vector<std::pair<V2d, double>> fuel_gates;    // where one drives in over the sidewalk, how far round
    void plan_fuel(const OsmData* far_osm);
    void claim_fuel();
    [[nodiscard]] bool at_fuel_gate(V2d p, double more) const;
    void add_fuel(map::MapTileData& t);
    void place_stops();
    static std::pair<double, double> beside_street(const Edge& e, V2d p);
    void mapped_stops(); // (route_map_gen_mapped_stops.inc.cpp) those of the map no line of ours calls at
    [[nodiscard]] std::string line_bay(const Route& r, std::size_t i, bool& own) const;
    void part_bays();
    // (bus_bays.hpp) the bays in the street: `road` is what the streets are made with from cut_street_bays() on, opt.edits
    // stays what was asked for
    RouteEdits road;
    void cut_street_bays(std::vector<std::vector<std::int64_t>>& lines);
    // from p to the nearest other street: its asphalt, or its sidewalk where that is one (the strip of a metre at most
    // that an avenue has beside a bus road is the ground its platforms stand on)
    [[nodiscard]] double asphalt_gap(V2d p, int skip) const {
        double best = 1e9;
        const auto c = cell(p);
        for (int a = -1; a <= 1; ++a)
            for (int b = -1; b <= 1; ++b)
                if (const auto it = rs_grid.find({c.first + a, c.second + b}); it != rs_grid.end())
                    for (const int i : it->second) {
                        const auto& r = rs[static_cast<std::size_t>(i)];
                        if (r.edge == skip) continue;
                        const double w = dot(p - r.p, right_of(r.d)) < 0 ? r.wl : r.wr;
                        best = (std::min)(best, len(p - r.p) - r.road - (w > 1.2 ? w : 0.0));
                    }
        return best;
    }
    // A Metrobus' stop goes to where its platform fits, on the kerb side between the bus road and what runs beside it: the
    // widest and longest there is room for, up to 24 m from where the stop is mapped.
    void seat_station(Stop& s) const {
        const auto& e = net.edges[static_cast<std::size_t>(s.edge)];
        const double way = s.fwd ? 1.0 : -1.0, kerb = left_hand ? -1.0 : 1.0, was = s.s;
        double best = 0;
        for (const int L : kStationLens)
            for (int k = -6; k <= 6; ++k) {
                const double at = was + k * 4.0, q = s.fwd ? at : e.length - at;
                if (q < L * 0.5 || q > e.length - L * 0.5) continue;
                const Spot m = spot(e, q);
                const V2d d = m.d * way, out = right_of(d) * kerb;
                const double rise = (spot(e, q + L * 0.5 * way).z - spot(e, q - L * 0.5 * way).z) / L;
                bool ok = std::fabs(rise) < 0.06;
                for (double y = -L * 0.5; y <= L * 0.5 && ok; y += 4) { // (it is straight, tilted as the street is)
                    const Spot o = spot(e, q + y * way);
                    ok = o.kind == 0 && std::fabs(dot(o.p - m.p, out)) < 0.2 && std::fabs(o.z - m.z - rise * y) < 0.15;
                }
                for (const int dm : kStationWide) {
                    if (!ok) break;
                    const double worth = dm * 0.1 + L * 0.04 - std::abs(k) * 0.1;
                    if (worth <= best) continue;
                    bool room = true;
                    for (double y = -L * 0.5; y <= L * 0.5 && room; y += 4)
                        room = asphalt_gap(m.p + out * (e.cls.road_half() + 0.02 + dm * 0.05) + d * y, s.edge) > dm * 0.05 + 0.1;
                    if (room) best = worth, s.plat = dm, s.plat_len = L, s.s = at;
                }
            }
    }
    void log_levels() const { // how well the streets' heights came out
        const auto r = level_report(net);
        const auto where = [&](V2d p) {
            double la = 0, lo = 0;
            fr.to_latlon(p, la, lo);
            char b[64];
            std::snprintf(b, sizeof(b), " at %.6f,%.6f", la, lo);
            return std::string(b);
        };
        char b[256];
        std::snprintf(b, sizeof(b), "routegen: heights: worst step beside each other %.2f m (%d of %d places over 0.3 m): ", r.step, r.steps, r.beside);
        log::info(b + (r.beside ? r.step_of + where(r.step_at) : std::string("-")));
        std::snprintf(b, sizeof(b), "routegen: heights: worst slope %.1f %% (%.0f m steeper than their kind of street; %.0f m of ramps between walls): ", r.slope * 100, r.steep, r.walled);
        log::info(b + r.slope_of + where(r.slope_at));
        std::snprintf(b, sizeof(b), "routegen: heights: worst mouth %.2f m off its crossing's plane (%d of %d crossings over 0.15 m): ", r.mouth, r.jumps, r.crossings);
        log::info(b + (r.mouth > 0 ? r.mouth_of + where(r.mouth_at) : std::string("-")));
    }
    void add_stops(map::MapTileData& t);
    // (route_map_gen_stops.inc.cpp) what stands at the stops, as the country has it (stop_looks.hpp)
    struct StopNotes;
    struct StopKit;
    std::shared_ptr<const StopNotes> stop_notes;
    std::once_flag stop_notes_once;
    const StopNotes& notes_of_stops();
    std::shared_ptr<StopKit> stop_kit(const map::MapTileData& t, bool others);
    void dress_stop(map::MapTileData& t, StopKit& kit, const Stop& s, double top, double walk, bool shed);
    void lone_shed(StopKit& kit, const Stop& s, V2d p, double z, double heading, double walk);
    void dress_station(StopKit& kit, const Stop& s, V2d p, double z, double heading, double lean);
    void lone_post(StopKit& kit, const std::string& name, const Tags& tags, V2d p, double z, double heading);
    void finish_stops(map::MapTileData& t, StopKit& kit, const std::string& mark = {}); // mark: of a second picture of the tile's
    void find_stations(); // which of the stops are
    void nearby_lines();
    void mend_ways(Route& r) const; // where a crossing has no way for it: a short way round, by streets that have
    void write_timetable();
    // (route_map_gen_depot.inc.cpp)
    struct DepotSite { // one of several: the days that begin near it are its own
        V2d p;
        std::string name;
        std::vector<std::int64_t> by_hand;
        std::set<int> here;   // stops that are the depot itself, as the line's timetable has it
        std::set<int> starts; // the first stops (Gen::stops) it is the nearest to
        bool quiet = false;   // none is known there: any quiet street near those
    };
    // the streets as a bus drives them: (edge, along or against it) -> the ones it may go on into, the ones it may come from
    std::vector<std::vector<int>> road_next, road_prev;
    struct Reach {
        std::vector<double> d; // metres to the middle of nothing: as far as the end of the state's street
        std::vector<int> via;
    };
    [[nodiscard]] bool road_open(int e, bool fwd) const;
    void join_roads();
    [[nodiscard]] Reach road_reach(int from, const std::vector<std::vector<int>>& go, double most) const;
    void add_depot(); // that of all the lines, and those some have of their own (RouteEdits::line_depot)
    void add_depot(int yard, const std::set<std::string>& refs, const std::vector<std::int64_t>& by_hand, const DepotSite* site = nullptr);
    void add_near_depots(int yard, const std::set<std::string>& refs); // RouteEdits::more_depots, near_depots
    struct YardAt { // a depot that has been made
        V2d p;
        std::string name;
        std::set<std::string> refs; // its lines
        bool close_by = false;          // it takes the days that begin near it
        int state = -1;                 // its street, and the way out of it
        std::set<std::int32_t> here;    // the stops' objects that are the depot itself
    };
    std::map<std::pair<std::int32_t, int>, double> yard_way; // (a first stop's object, a depot of several) -> metres by the streets
    std::map<int, YardAt> yards; // by Route::yard
    [[nodiscard]] int yard_near(std::int32_t first_stop, const std::function<bool(int)>& may) const; // -1: none
    struct DepotTrips { // of a stop's object: the trip that comes to it from the depot, that goes home from it
        std::map<std::int32_t, int> out, home;
    };
    void from_depot(tt::TimeTableData& d, tt::Tour& t, const DepotTrips& way) const;
    void write_ai();
    void patch_global();
    // the ground's textures beyond the grass (route_map_gen_ground.inc.cpp): their numbers in global.cfg, < 1: none
    enum : std::size_t { kLayEarth, kLayPiso, kLayDry, kLayPark, kLayBed, kLayPath, kLayLeaves, kLayStones, kLaySand, kLayWet, kLayBrush, kLayers };
    using Layers = std::array<int, kLayers>;
    Layers layers{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}, layer_px{512, 512, 512, 512, 512, 512, 512, 512, 512, 512, 512}; // and how many points a side their masks have
    [[nodiscard]] bool wants_layer(std::size_t l) const; // (sand only where there is a beach, and so on)
    void ground_layers(std::string& global_cfg);  // finds them in the file's bytes, or adds them
    void paint_ground(map::MapTileData& t);       // the masks of a tile whose file is written
    void real_grass(std::string& global_cfg);
    std::once_flag greens_once;
    soil::Greens greens_; // how the plants look on this map's photos
    const soil::Greens& greens();
    void colour_paths() const; // the squares' paths in the colour the photo has them
    void note_streets();
    std::once_flag streets_once;
    std::map<std::pair<int, int>, float> street_m; // metres of street by cells of 50 m
    [[nodiscard]] static fs::path ground_mask(const fs::path& tile, int layer);
    static bool write_mask(const fs::path& f, const std::vector<char>& a, int n); // n x n points of 8 bits
    bool run();
    // the recipe a map keeps, and making it larger with that (route_map_gen_extend.inc.cpp)
    bool write_recipe() const;
    void put_network(std::ostream& o, int first) const;
    std::vector<Edge> old_edges; // its streets near the new tiles, as they lie
    std::vector<Cluster> old_clusters;
    std::vector<char> old_made;
    std::unordered_set<std::int64_t> old_nodes; // of the crossings it has
    std::unordered_map<std::int64_t, std::set<int>> old_at;
    std::map<std::pair<std::int64_t, std::int64_t>, std::set<int>> old_seg;
    struct Fit {
        int joined = 0, loose = 0, over = 0; // ends put to old streets, not possible, old streets that run into a new crossing
    } fit;
    void read_old(const std::vector<Edge>& edges, const std::map<TileKey, map::MapTileData>& from);
    bool pin_end(Edge& e, bool b, V2d p, V2d dir, double z, double slope);
    void fit_to_old();
    void meet_ground();
    bool extend(const ExtendRequest& req, const Recipe& rec);
    // a line more on it (route_map_gen_addline.inc.cpp)
    bool placed = false;  // the map's origin is its own: no line moves it
    bool joining = false; // the enlargement is for a line: with its stops, and not the end of the job
    std::vector<std::vector<V2d>> line_ways; // as they are drawn, one for each of `routes`
    [[nodiscard]] std::vector<V2d> drawn_way(std::size_t r) const;
    [[nodiscard]] std::vector<TileKey> line_lacks(const map::GlobalMap& have, int most) const;
    void line_streets(std::vector<std::vector<std::int64_t>>& lines, const std::function<bool(V2d)>& here);
    void line_stops();
    std::string tie_line(const Recipe& rec, std::vector<std::string>& wrote);
    bool add_line(const ExtendRequest& req, const Recipe& rec);
};

namespace {
bool is_monorail(const Tags& t); // (route_map_gen_monorail.inc.cpp)
bool under_ground(const Tags& t); // (route_map_gen_metro.inc.cpp)
} // namespace
#include "routegen/route_map_gen_share.inc.cpp"
#include "routegen/route_map_gen_tones.inc.cpp"
#include "routegen/route_map_gen_green.inc.cpp"
#include "routegen/route_map_gen_forest.inc.cpp"
#include "routegen/route_map_gen_real.inc.cpp"
#include "routegen/route_map_gen_marks.inc.cpp"
#include "routegen/route_map_gen_signs.inc.cpp"
#include "routegen/route_map_gen_lights.inc.cpp"
#include "routegen/route_map_gen_lamps.inc.cpp"
#include "routegen/route_map_gen_corners.inc.cpp"
#include "routegen/route_map_gen_hongkong.inc.cpp"
#include "routegen/route_map_gen_bays.inc.cpp"
#include "routegen/route_map_gen_sights.inc.cpp"
#include "routegen/route_map_gen_monorail.inc.cpp"
#include "routegen/route_map_gen_metro.inc.cpp"
#include "routegen/route_map_gen_water.inc.cpp"
#include "routegen/route_map_gen_outdoors.inc.cpp"
#include "routegen/route_map_gen_edges.inc.cpp"
#include "routegen/route_map_gen_ground.inc.cpp"
#include "routegen/route_map_gen_tunnels.inc.cpp"
#include "routegen/route_map_gen_prints.inc.cpp"
#include "routegen/route_map_gen_volumes.inc.cpp"
#include "routegen/route_map_gen_mapped_stops.inc.cpp"
#include "routegen/route_map_gen_houses.inc.cpp"
#include "routegen/route_map_gen_shops.inc.cpp"
#include "routegen/route_map_gen_tall.inc.cpp"
#include "routegen/route_map_gen_series.inc.cpp"
#include "routegen/route_map_gen_walls.inc.cpp"
#include "routegen/route_map_gen_skins.inc.cpp"
#include "routegen/route_map_gen_decor.inc.cpp"
#include "routegen/route_map_gen_station.inc.cpp"
#include "routegen/route_map_gen_fuel.inc.cpp"
#include "routegen/route_map_gen_places.inc.cpp"
#include "routegen/route_map_gen_stops.inc.cpp"
#include "routegen/route_map_gen_bins.inc.cpp"
#include "routegen/route_map_gen_edits.inc.cpp"
#include "routegen/route_map_gen_picture.inc.cpp"
#include "routegen/route_map_gen_kept.inc.cpp"
#include "routegen/route_map_gen_fit.inc.cpp"
#include "routegen/route_map_gen_mouths.inc.cpp"
#include "routegen/route_map_gen_depot.inc.cpp"
#include "routegen/route_map_gen_trains.inc.cpp"
#include "routegen/route_map_gen_rail.inc.cpp"
#include "routegen/route_map_gen_catenary.inc.cpp"
#include "routegen/route_map_gen_steps.inc.cpp"
#include "routegen/route_map_gen_decks.inc.cpp"
#include "routegen/route_map_gen_wires.inc.cpp"
#include "routegen/route_map_gen_seafront.inc.cpp"
#include "routegen/route_map_gen_press.inc.cpp"
#include "routegen/route_map_gen_isles.inc.cpp"
#include "routegen/route_map_gen_build.inc.cpp"

