#include "omsi/object_lists.hpp"

#include "omsi/map_types.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace omsi::routegen {
namespace {

constexpr const char* kWords[kObjectKinds] = {"farol", "arbol", "casa", "refugio", "parada", "banco", "tacho"};

std::string utf8(const fs::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

// Beside OMSI; and the user's own folder, for when Windows does not let the first one be written to.
fs::path folder(const fs::path& root) { return root / ".feditor" / "objetos"; }
fs::path spare_folder() {
    const wchar_t* home = _wgetenv(L"LOCALAPPDATA");
    return home && *home ? fs::path(home) / L"Feditor" / L"objetos" : fs::path{};
}

std::string low(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string file_name(std::string s) {
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 32 || std::string("\\/:*?\"<>|").find(c) != std::string::npos) c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

bool any(const std::string& s, std::initializer_list<const char*> w) {
    return std::any_of(w.begin(), w.end(), [&](const char* k) { return s.find(k) != std::string::npos; });
}

// What an object is, by its file and its folder (-1: none of these).
int kind_of(const std::string& path, bool tree) {
    const std::string p = low(path), f = p.substr(p.find_last_of("\\/") + 1);
    if (any(p, {"\\generic\\", "/generic/", "feditor_", "helper", "invis", "trafficlight", "ampel", "signal", "marking", "clearway", "decal"})) return -1;
    if (tree && any(f, {"grass", "bush", "hedge", "flower", "fern", "shrub", "gras_", "hecke", "busch", "weed", "reed", "ivy"})) return -1;
    if (tree) return static_cast<int>(ObjectKind::tree);
    if (any(f, {"wartehaus", "wartehaeus", "shelter", "haltestellenhaus", "przystanek_wiata", "wiata", "refugio", "abribus"})) return static_cast<int>(ObjectKind::shelter);
    if (any(f, {"busstop", "bus_stop", "hst_", "haltestelle", "h-schild", "stop_flag", "busflag", "bus_flag"})) return static_cast<int>(ObjectKind::stop_sign);
    if (any(f, {"strlt", "streetlight", "street_light", "streetlamp", "street_lamp", "lamppost", "lamp_post", "laterne", "latarnia", "lampadaire", "farol", "lampione"})) return static_cast<int>(ObjectKind::lamp);
    if (any(f, {"bench", "parkbank", "sitzbank", "lawka"})) return static_cast<int>(ObjectKind::bench);
    if (any(f, {"litter", "muelleimer", "mulleimer", "trashcan", "trash_can", "wastebin", "waste_bin", "papierkorb", "dustbin"})) return static_cast<int>(ObjectKind::bin);
    if (any(p, {"building", "gebaeude", "gebaude", "houses", "haeuser", "budynki", "edificios", "batiment"}) || any(f, {"house", "haus_", "terrace", "semi_", "flats", "casa_"})) return static_cast<int>(ObjectKind::house);
    return -1;
}

} // namespace

bool ObjectList::empty() const {
    return std::all_of(of.begin(), of.end(), [](const auto& v) { return v.empty(); });
}

int object_kind(const std::string& path, bool tree) { return kind_of(path, tree); }

int usual_face(ObjectKind k) {
    switch (k) {
    case ObjectKind::house: return 0;
    case ObjectKind::shelter: return 2; // (the street on its left)
    default: return 1;
    }
}

std::vector<std::string> object_lists(const fs::path& root) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const fs::path& dir : {folder(root), spare_folder()}) {
        if (dir.empty()) continue;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".txt") v.push_back(utf8(it->path().stem()));
    }
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return low(a) < low(b); });
    v.erase(std::unique(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return low(a) == low(b); }), v.end());
    return v;
}

void write_object_list(std::ostream& f, const ObjectList& l) {
    if (l.name.empty()) return;
    f << "ob nombre " << l.name << '\n';
    if (l.only_these_houses) f << "ob solo_estas 1\n";
    for (int k = 0; k < kObjectKinds; ++k)
        for (const auto& o : l.of[static_cast<std::size_t>(k)]) f << "ob " << kWords[k] << ' ' << o.face << ' ' << o.path << '\n';
}

bool read_object_line(const std::string& line, ObjectList& l) {
    if (line.compare(0, 3, "ob ") != 0) return false;
    std::string t = line.substr(3);
    while (!t.empty() && (t.back() == '\r' || t.back() == ' ')) t.pop_back();
    const auto sp = t.find(' ');
    if (sp == std::string::npos) return true;
    const std::string k = t.substr(0, sp), rest = t.substr(sp + 1);
    if (k == "nombre") l.name = rest;
    else if (k == "solo_estas") l.only_these_houses = rest == "1";
    else
        for (int i = 0; i < kObjectKinds; ++i)
            if (k == kWords[i]) {
                std::istringstream s(rest);
                ListedObject o;
                if (!(s >> o.face)) break;
                std::getline(s >> std::ws, o.path);
                // (a list may come from somebody else: only the game's own objects)
                if (o.path.empty() || o.path.find("..") != std::string::npos || low(o.path).compare(0, 14, "sceneryobjects") != 0) break;
                o.face = o.face < 0 || o.face > 3 ? -1 : o.face;
                l.of[static_cast<std::size_t>(i)].push_back(std::move(o));
                break;
            }
    return true;
}

ObjectList load_object_list(const fs::path& root, const std::string& name) {
    ObjectList l;
    const fs::path file = fs::u8path(file_name(name) + ".txt"), spare = spare_folder();
    std::error_code ec;
    // (in both: the spare one is newer, it is only written to when the other cannot be)
    std::ifstream f(!spare.empty() && fs::exists(spare / file, ec) ? spare / file : folder(root) / file, std::ios::binary);
    for (std::string line; std::getline(f, line);) (void)read_object_line(line, l);
    l.name = name;
    return l;
}

bool save_object_list(const fs::path& root, const ObjectList& l) {
    const std::string n = file_name(l.name);
    if (n.empty()) return false;
    const auto write = [&](const fs::path& dir) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        std::ofstream f(dir / fs::u8path(n + ".txt"), std::ios::binary | std::ios::trunc);
        write_object_list(f, l);
        f.flush();
        return static_cast<bool>(f);
    };
    const fs::path spare = spare_folder();
    if (write(folder(root))) {
        std::error_code ec;
        if (!spare.empty()) fs::remove(spare / fs::u8path(n + ".txt"), ec);
        return true;
    }
    return !spare.empty() && write(spare);
}

bool delete_object_list(const fs::path& root, const std::string& name) {
    std::error_code ec;
    const std::string n = file_name(name);
    if (n.empty()) return false;
    const fs::path spare = spare_folder();
    const bool there = !spare.empty() && fs::remove(spare / fs::u8path(n + ".txt"), ec);
    return fs::remove(folder(root) / fs::u8path(n + ".txt"), ec) || there;
}

std::string object_path(const fs::path& root, const fs::path& sco) {
    std::string p = utf8(sco.lexically_normal()), r = utf8(root.lexically_normal());
    while (!r.empty() && (r.back() == '\\' || r.back() == '/')) r.pop_back();
    if (p.size() > r.size() + 1 && (p[r.size()] == '\\' || p[r.size()] == '/') && low(p.substr(0, r.size())) == low(r)) return p.substr(r.size() + 1);
    const auto at = low(p).rfind("\\sceneryobjects\\"); // (the same folder by another name: a link, a mapped drive)
    return at == std::string::npos ? std::string() : p.substr(at + 1);
}

ObjectList objects_of_map(const fs::path& root, const std::string& map, int most) {
    struct Seen {
        int n = 0;
        int face[4] = {};
    };
    std::map<std::string, Seen> seen[kObjectKinds];
    std::vector<fs::path> tiles;
    std::error_code ec;
    for (fs::directory_iterator it(root / "maps" / fs::u8path(map), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".map" && low(utf8(it->path().filename())).compare(0, 5, "tile_") == 0) tiles.push_back(it->path());
    std::sort(tiles.begin(), tiles.end());
    const std::size_t step = (std::max)(std::size_t{1}, tiles.size() / static_cast<std::size_t>((std::max)(1, most)));
    std::vector<std::size_t> order; // (all over the map from the start: a slow one is left off after a while)
    for (std::size_t n = 0; n < 8; ++n)
        for (std::size_t i = n * step; i < tiles.size(); i += step * 8) order.push_back(i);
    const auto t0 = std::chrono::steady_clock::now();
    for (const std::size_t i : order) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(20)) break;
        const auto t = map::load_map_tile(tiles[i], root);
        map::invalidate_map_tile_cache(tiles[i]);
        if (!t) continue;
        std::vector<std::pair<float, float>> road; // its streets, a point every few metres
        for (const auto& s : t->splines) {
            const double h = s.heading_deg * 0.017453292519943295;
            for (double q = 0; q <= s.length; q += 5) {
                const double a = std::fabs(s.radius) > 1 ? q / s.radius : 0.0;
                const double fwd = a != 0 ? s.radius * std::sin(a) : q, side = a != 0 ? s.radius * (1 - std::cos(a)) : 0.0;
                road.push_back({static_cast<float>(s.position.x + std::sin(h) * fwd + std::cos(h) * side), static_cast<float>(s.position.y + std::cos(h) * fwd - std::sin(h) * side)});
            }
        }
        for (const auto& o : t->objects) {
            const std::string rel = utf8(o.sco_path.lexically_relative(root));
            if (rel.empty() || rel.compare(0, 2, "..") == 0) continue;
            const int k = kind_of(rel, !o.tree_texture.empty());
            if (k < 0) continue;
            if (k == static_cast<int>(ObjectKind::tree) && o.tree_height < 3.5f) continue; // (undergrowth)
            auto& e = seen[k][rel];
            ++e.n;
            float best = 60.f * 60.f, dx = 0, dy = 0;
            for (const auto& [x, y] : road)
                if (const float a = x - o.position.x, b = y - o.position.y; a * a + b * b < best) best = a * a + b * b, dx = a, dy = b;
            if (best >= 60.f * 60.f) continue;
            const double h = o.rotation_deg.x * 0.017453292519943295; // (into its own frame)
            const double lx = dx * std::cos(h) - dy * std::sin(h), ly = dx * std::sin(h) + dy * std::cos(h);
            ++e.face[std::fabs(lx) > std::fabs(ly) ? (lx > 0 ? 0 : 2) : (ly > 0 ? 1 : 3)];
        }
    }
    ObjectList l;
    for (int k = 0; k < kObjectKinds; ++k) {
        std::vector<std::pair<int, std::string>> v;
        for (const auto& [p, e] : seen[k]) {
            std::error_code e2;
            if (fs::is_regular_file(root / fs::u8path(p), e2)) v.push_back({-e.n, p});
        }
        std::sort(v.begin(), v.end());
        const std::size_t top = k == static_cast<int>(ObjectKind::house) ? 80 : k == static_cast<int>(ObjectKind::tree) ? 24 : 8;
        if (v.size() > top) v.resize(top);
        const auto kind = static_cast<ObjectKind>(k);
        for (const auto& [n, p] : v) {
            const auto& e = seen[k][p];
            const int* m = std::max_element(e.face, e.face + 4);
            const bool turns = kind == ObjectKind::house || kind == ObjectKind::lamp || kind == ObjectKind::shelter;
            l[kind].push_back({p, turns && *m > 0 ? static_cast<int>(m - e.face) : -1});
        }
    }
    return l;
}

} // namespace omsi::routegen
