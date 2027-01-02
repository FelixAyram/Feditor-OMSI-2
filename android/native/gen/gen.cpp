// The commands of the "new map" screen: gen_cities, gen_lines, gen_start, gen_state, gen_stop
#include "gen/gen.hpp"

#include "app/json.hpp"
#include "omsi/logger.hpp"
#include "omsi/route_map_gen.hpp"
#include "routegen/osm_data.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;
namespace rg = omsi::routegen;
namespace feditor::gen {
namespace {
std::mutex g_mu;
std::vector<rg::CityHit> g_cities;
std::vector<rg::LineVariant> g_lines;
int g_asked = 0; // (numbers the lists, so that an old one is never chosen from)

std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> v;
    std::stringstream in(s);
    for (std::string x; std::getline(in, x, by);) v.push_back(x);
    return v;
}
std::string failed(const std::string& why) {
    Json j;
    j.obj().put("ok", false).put("error", why);
    return j.end().str();
}
// A folder's name out of the map's: letters, digits and _ (the game wants no more)
std::string folder_of(const std::string& name) {
    std::string o;
    for (const char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c))) o += c;
        else if (!o.empty() && o.back() != '_') o += '_';
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    return o.empty() ? "Mapa" : o.substr(0, 48);
}
std::string cities(const std::string& q) {
    std::string err;
    auto v = rg::find_cities(q, err);
    if (v.empty()) return failed(err);
    if (v.size() > 12) v.resize(12);
    Json j;
    std::lock_guard lk(g_mu);
    g_cities = std::move(v);
    j.obj().put("ok", true).put("list", ++g_asked).arr("cities");
    for (const auto& c : g_cities) j.obj().put("name", c.name).put("lat", c.lat).put("lon", c.lon).end();
    return j.end(']').end().str();
}
std::string lines(const std::string& city, const std::string& line) { // city: its place in the last list, or "" with a link to a relation
    std::string err;
    std::vector<rg::LineVariant> v;
    if (city.empty()) v = rg::search_lines(line, "", err);
    else {
        rg::CityHit c;
        {
            std::lock_guard lk(g_mu);
            const auto k = static_cast<std::size_t>(std::atoi(city.c_str()));
            if (k >= g_cities.size()) return failed("city");
            c = g_cities[k];
        }
        v = rg::search_lines(c, line, err);
    }
    if (v.empty()) return failed(err);
    if (v.size() > 60) v.resize(60);
    Json j;
    std::lock_guard lk(g_mu);
    g_lines = std::move(v);
    j.obj().put("ok", true).arr("lines");
    for (const auto& l : g_lines) j.obj().put("ref", l.ref).put("name", l.name).put("from", l.from).put("to", l.to).put("op", l.op).put("stops", l.stops).put("km", l.km).end();
    return j.end(']').end().str();
}
// name | line i,j | tiles | pictures 0/1 | houses 0/1   or   name | place lat,lon,metres | ...
std::string start(const std::string& arg, const fs::path& root) {
    const auto a = split(arg, '|');
    if (a.size() < 5) return failed("arguments");
    auto& job = rg::global_job();
    if (job.running()) return failed("busy");
    rg::Options o;
    o.omsi_root = root, o.friendly = a[0], o.folder = folder_of(a[0]);
    std::error_code ec;
    for (int n = 2; fs::exists(root / "maps" / o.folder, ec) && n < 100; ++n) o.folder = folder_of(a[0]) + "_" + std::to_string(n); // (never over a map that is there)
    if (a[1].rfind("line ", 0) == 0) {
        std::lock_guard lk(g_mu);
        for (const auto& s : split(a[1].substr(5), ','))
            if (const auto k = static_cast<std::size_t>(std::atoi(s.c_str())); k < g_lines.size()) o.lines.push_back(g_lines[k]);
    } else if (a[1].rfind("place ", 0) == 0) {
        const auto p = split(a[1].substr(6), ',');
        if (p.size() < 3) return failed("place");
        rg::LineVariant v;
        v.lat = std::atof(p[0].c_str()), v.lon = std::atof(p[1].c_str()), v.around = std::clamp(std::atof(p[2].c_str()), 100.0, 1500.0), v.name = a[0];
        o.lines.push_back(v);
    }
    if (o.lines.empty()) return failed("line");
    o.max_tiles = std::max(0, std::atoi(a[2].c_str()));
    // (what a phone can hold: smaller aerials, fewer of the heavy models)
    o.satellite = omsi::map::SatelliteProvider::EsriWorldImagery; // (Google's unofficial pictures, the PC's usual ones, turn other programs away)
    o.aerial_px = 1024, o.aerials = a[3] == "1", o.aerial_crossings = o.aerials;
    o.buildings = o.fill_houses = a[4] == "1", o.slim_houses = true, o.real_skins = false, o.decor = 0, o.nearby_lines = true, o.max_nearby = 60;
    omsi::log::info("new map: " + o.folder);
    need_template(root);
    if (!job.start(o)) return failed(job.snapshot().error);
    Json j;
    j.obj().put("ok", true).put("folder", o.folder);
    return j.end().str();
}
std::string state() {
    auto& job = rg::global_job();
    const auto s = job.snapshot();
    Json j;
    j.obj().put("ok", true).put("running", s.running).put("done", s.done).put("failed", s.failed).put("cancelled", s.cancelled).put("stage", s.stage).put("error", s.error);
    j.put("tiles", s.tiles_done).put("of", s.tiles_total).put("streets", s.streets).put("houses", s.houses).put("trees", s.trees).put("stops", s.stops).put("km", s.route_km);
    j.put("folder", job.options().folder).arr("notes");
    for (const auto& n : s.notes) j.put(nullptr, n);
    return j.end(']').end().str();
}
} // namespace
void need_template(const fs::path& omsi) {
    const auto dir = omsi / "template" / "NewMap";
    std::error_code ec;
    if (fs::exists(dir / "global.cfg", ec)) return;
    fs::create_directories(dir, ec);
    std::ofstream(dir / "global.cfg", std::ios::binary) << "[name]\r\n-\r\n\r\n[friendlyname]\r\n-\r\n\r\n[description]\r\n[end]\r\n\r\n[version]\r\n14\r\n\r\n[NextIDCode]\r\n1\r\n\r\n"
        "[mapcam]\r\n0\r\n0\r\n150\r\n150\r\n0\r\n0\r\n-30\r\n200\r\n\r\n[groundtex]\r\nTexture\\gras_sw.bmp\r\nTexture\\gras_sw.bmp\r\n0\r\n60\r\n60\r\n\r\n[map]\r\n0\r\n0\r\ntile_0_0.map\r\n\r\n";
    std::ofstream(dir / "tile_0_0.map", std::ios::binary) << "[version]\r\n14\r\n\r\n";
    omsi::log::info("new map: no template of OMSI, one of our own written");
}
std::string cmd(const std::string& name, const std::string& arg, const fs::path& root) {
    if (name == "gen_home") { // folder | language
        const auto a = split(arg, '|');
        if (!a.empty()) set_home(a[0]);
        omsi::ui::i18n::set_language(a.size() > 1 && a[1] == "es" ? omsi::ui::i18n::Lang::Es : omsi::ui::i18n::Lang::En);
        return state();
    }
    if (name == "gen_cities") return cities(arg);
    if (name == "gen_lines") {
        const auto k = arg.find('|');
        return k == std::string::npos ? failed("arguments") : lines(arg.substr(0, k), arg.substr(k + 1));
    }
    if (name == "gen_start") return start(arg, root);
    if (name == "gen_stop") return rg::global_job().cancel(), state();
    return state();
}
} // namespace feditor::gen
