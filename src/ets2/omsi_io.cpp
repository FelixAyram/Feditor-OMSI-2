#include "ets2/omsi_io.hpp"

#include "ets2/archive.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2::om {
namespace {

constexpr double kRad = kPi / 180.0;

std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
double num(const std::string& s) {
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    const double v = std::strtod(t.c_str(), nullptr);
    return std::isfinite(v) ? v : 0.0;
}
int whole(const std::string& s) { return static_cast<int>(std::strtol(s.c_str(), nullptr, 10)); }

void put_utf8(std::string& o, u32 c) {
    if (c < 0x80) o += static_cast<char>(c);
    else if (c < 0x800) o += static_cast<char>(0xc0 | c >> 6), o += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000) o += static_cast<char>(0xe0 | c >> 12), o += static_cast<char>(0x80 | (c >> 6 & 63)), o += static_cast<char>(0x80 | (c & 63));
    else o += static_cast<char>(0xf0 | c >> 18), o += static_cast<char>(0x80 | (c >> 12 & 63)), o += static_cast<char>(0x80 | (c >> 6 & 63)), o += static_cast<char>(0x80 | (c & 63));
}
bool is_utf8(const std::string& s) {
    for (std::size_t i = 0; i < s.size();) {
        const u8 c = static_cast<u8>(s[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + static_cast<std::size_t>(n) > s.size()) return false;
        for (int k = 1; k < n; ++k)
            if ((static_cast<u8>(s[i + static_cast<std::size_t>(k)]) & 0xc0) != 0x80) return false;
        i += static_cast<std::size_t>(n);
    }
    return true;
}
std::string to_utf8(const std::string& raw) {
    std::string o;
    if (raw.size() >= 2 && static_cast<u8>(raw[0]) == 0xff && static_cast<u8>(raw[1]) == 0xfe) {
        for (std::size_t i = 2; i + 1 < raw.size(); i += 2) {
            u32 c = static_cast<u8>(raw[i]) | static_cast<u32>(static_cast<u8>(raw[i + 1])) << 8;
            if (c >= 0xd800 && c < 0xdc00 && i + 3 < raw.size()) {
                const u32 d = static_cast<u8>(raw[i + 2]) | static_cast<u32>(static_cast<u8>(raw[i + 3])) << 8;
                c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
                i += 2;
            }
            put_utf8(o, c);
        }
        return o;
    }
    if (raw.rfind("\xEF\xBB\xBF", 0) == 0) return raw.substr(3);
    if (is_utf8(raw)) return raw;
    for (const char c : raw) put_utf8(o, static_cast<u8>(c)); // (Windows-1252, but for its few signs between 80 and 9f)
    return o;
}

std::string fmt(double v) {
    if (std::abs(v) < 5e-7) return "0";
    char b[40];
    std::snprintf(b, sizeof b, "%.6f", v);
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

struct Slope {
    double a = 0, b = 0, c = 0; // z = c s^3 + a s^2 + b s
};
Slope slope_of(const Spline& p) {
    const double len = std::max(p.length, 1e-4), g0 = p.grad0 / 100, g1 = p.grad1 / 100;
    if (!p.has_dz) return {(g1 - g0) / (2 * len), g0, 0};
    const double rest = p.dz - g0 * len;
    return {(3 * rest - (g1 - g0) * len) / (len * len), g0, ((g1 - g0) * len - 2 * rest) / (len * len * len)};
}

} // namespace

V3 Spline::at(double s, double side) const {
    const double h = heading * kRad, e = heading_at(s) * kRad;
    V3 p{x, y, z};
    if (std::abs(radius) < 1e-6) {
        p.x += s * std::sin(h);
        p.y += s * std::cos(h);
    } else {
        const double t = s / radius, u = radius * (1 - std::cos(t)), v = radius * std::sin(t);
        p.x += u * std::cos(h) + v * std::sin(h);
        p.y += v * std::cos(h) - u * std::sin(h);
    }
    p.x += side * std::cos(e);
    p.y -= side * std::sin(e);
    const Slope g = slope_of(*this);
    p.z += s * (g.b + s * (g.a + s * g.c));
    return p;
}
double Spline::heading_at(double s) const { return std::abs(radius) < 1e-6 ? heading : heading + s / radius / kRad; }
double Spline::slope_at(double s) const {
    const Slope g = slope_of(*this);
    return g.b + s * (2 * g.a + s * 3 * g.c);
}

bool Map::ground(double x, double y, double& z) const {
    const auto it = tiles.find(key_at(x, y));
    if (it == tiles.end()) return false;
    z = 0;
    const auto& h = it->second.heights;
    if (h.size() != static_cast<std::size_t>(kSide * kSide)) return true;
    const double u = std::clamp((x / tile_m - it->first.first) * (kSide - 1), 0.0, kSide - 1.0);
    const double v = std::clamp((y / tile_m - it->first.second) * (kSide - 1), 0.0, kSide - 1.0);
    const int i = std::min(static_cast<int>(u), kSide - 2), j = std::min(static_cast<int>(v), kSide - 2);
    const double a = u - i, b = v - j;
    const auto at = [&](int p, int q) { return static_cast<double>(h[static_cast<std::size_t>(q * kSide + p)]); };
    z = (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b;
    return true;
}

std::vector<std::string> lines_of(const fs::path& p, bool& ok) {
    std::string raw;
    ok = read_disk(p, raw);
    std::vector<std::string> out;
    std::istringstream in(to_utf8(raw));
    for (std::string l; std::getline(in, l);) out.push_back(trim(l));
    return out;
}

bool write_utf16(const fs::path& p, const std::string& s) {
    std::string o = "\xFF\xFE";
    for (std::size_t i = 0; i < s.size();) {
        const u8 c = static_cast<u8>(s[i]);
        const int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        u32 v = n == 1 ? c : c & (0x7f >> n);
        for (int k = 1; k < n && i + static_cast<std::size_t>(k) < s.size(); ++k) v = v << 6 | (static_cast<u8>(s[i + static_cast<std::size_t>(k)]) & 63);
        i += static_cast<std::size_t>(n);
        const auto put = [&](u32 w) { o += static_cast<char>(w & 255), o += static_cast<char>(w >> 8); };
        if (v >= 0x10000) put(0xd800 + ((v - 0x10000) >> 10)), put(0xdc00 + ((v - 0x10000) & 1023));
        else put(v);
    }
    return write_disk(p, o);
}

fs::path find_file(const fs::path& root, const std::string& rel) {
    fs::path at = root;
    std::string part;
    std::error_code ec;
    for (std::size_t i = 0; i <= rel.size(); ++i) {
        const char c = i < rel.size() ? rel[i] : '/';
        if (c != '\\' && c != '/') {
            part += c;
            continue;
        }
        if (part.empty() || part == ".") {
            part.clear();
            continue;
        }
        fs::path next = at / text_path(part);
        if (part != ".." && !fs::exists(next, ec)) {
            next.clear();
            const std::string want = lower(part);
            for (const auto& e : fs::directory_iterator(at, ec))
                if (lower(path_utf8(e.path().filename())) == want) {
                    next = e.path();
                    break;
                }
            if (next.empty()) return {};
        }
        at = next;
        part.clear();
    }
    return fs::exists(at, ec) ? at : fs::path{};
}

bool read_map(const fs::path& dir, Map& m, std::string& why) {
    bool ok = false;
    const auto cfg = lines_of(find_file(dir, "global.cfg"), ok);
    if (!ok) {
        why = "No se pudo leer el global.cfg del mapa.";
        return false;
    }
    std::vector<std::pair<Key, std::string>> files;
    struct Raw {
        double v[3], q[4];
        int tile;
        std::string name;
    };
    std::vector<Raw> raw;
    bool world = false;
    const auto line = [&](std::size_t i) { return i < cfg.size() ? cfg[i] : std::string(); };
    for (std::size_t i = 0; i < cfg.size(); ++i) {
        const std::string t = lower(cfg[i]);
        if (t == "[name]" && m.name.empty()) m.name = line(i + 1);
        else if (t == "[friendlyname]" && !line(i + 1).empty()) m.name = line(i + 1);
        else if (t == "[worldcoordinates]") world = true;
        else if (t == "[map]") files.push_back({{whole(line(i + 1)), whole(line(i + 2))}, line(i + 3)});
        else if (t == "[entrypoints]") {
            std::size_t k = i + 1;
            while (k < cfg.size() && cfg[k].empty()) ++k;
            const int n = whole(line(k++));
            for (int e = 0; e < n && k + 11 < cfg.size() + 1 && line(k).rfind('[', 0) != 0; ++e, k += 12) {
                Raw r{};
                for (int q = 0; q < 3; ++q) r.v[q] = num(line(k + 3 + static_cast<std::size_t>(q)));
                for (int q = 0; q < 4; ++q) r.q[q] = num(line(k + 6 + static_cast<std::size_t>(q)));
                r.tile = whole(line(k + 10));
                r.name = line(k + 11);
                raw.push_back(r);
            }
        }
    }
    if (files.empty()) {
        why = "El mapa no tiene tiles.";
        return false;
    }
    if (world) {
        // Web Mercator at zoom 16, rows counted from the equator to the north: as wide as it is at the map's latitude
        std::vector<int> rows;
        for (const auto& f : files) rows.push_back(f.first.second);
        std::nth_element(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(rows.size() / 2), rows.end());
        const double lat = std::atan(std::sinh(2 * kPi * (rows[rows.size() / 2] + 0.5) / 65536.0));
        m.tile_m = 2 * kPi * 6378137.0 / 65536.0 * std::cos(lat);
    }
    for (const auto& [k, file] : files) {
        const fs::path p = find_file(dir, file);
        bool got = false;
        const auto l = lines_of(p, got);
        if (p.empty() || !got) continue;
        Tile& t = m.tiles[k];
        std::string h;
        if (read_disk(fs::path(p).concat(".terrain"), h) && h.size() >= 4 + static_cast<std::size_t>(kSide * kSide) * 4) {
            t.heights.resize(static_cast<std::size_t>(kSide * kSide));
            std::memcpy(t.heights.data(), h.data() + 4, t.heights.size() * 4);
            for (float& f : t.heights)
                if (!std::isfinite(f)) f = 0;
        }
        const double ox = k.first * m.tile_m, oy = k.second * m.tile_m;
        for (std::size_t i = 0; i < l.size(); ++i) {
            const std::string tag = lower(l[i]);
            if (tag == "[object]") {
                std::vector<std::string> v;
                for (std::size_t q = i + 1; q < l.size() && l[q].rfind('[', 0) != 0; ++q) v.push_back(l[q]);
                if (v.size() < 9) continue;
                Object o;
                o.sco = v[1];
                o.id = whole(v[2]);
                o.x = ox + num(v[3]);
                o.y = oy + num(v[4]);
                o.z = num(v[5]);
                o.rot = num(v[6]);
                o.pitch = num(v[7]);
                o.bank = num(v[8]);
                const int n = v.size() > 9 ? whole(v[9]) : 0;
                for (int q = 0; q < n && 10 + static_cast<std::size_t>(q) < v.size(); ++q) o.labels.push_back(v[10 + static_cast<std::size_t>(q)]);
                m.next_id = std::max(m.next_id, o.id + 1);
                t.objects.push_back(std::move(o));
            } else if (tag == "[spline]" || tag == "[spline_h]") {
                std::vector<std::string> v;
                for (std::size_t q = i + 1; q < l.size() && l[q].rfind('[', 0) != 0; ++q)
                    if (!l[q].empty()) v.push_back(l[q]);
                const bool h2 = tag == "[spline_h]";
                if (v.size() < (h2 ? 18u : 17u)) continue;
                Spline s;
                s.sli = v[1];
                s.id = whole(v[2]);
                s.prev = whole(v[3]);
                s.next = whole(v[4]);
                s.x = ox + num(v[5]);
                s.z = num(v[6]);
                s.y = oy + num(v[7]);
                s.heading = num(v[8]);
                s.length = num(v[9]);
                s.radius = num(v[10]);
                s.grad0 = num(v[11]);
                s.grad1 = num(v[12]);
                std::size_t q = 13;
                if (h2) s.has_dz = true, s.dz = num(v[q++]);
                s.cant0 = num(v[q]);
                s.cant1 = num(v[q + 1]);
                for (const auto& e : v) s.mirror = s.mirror || lower(e) == "mirror";
                m.next_id = std::max(m.next_id, s.id + 1);
                if (s.length > 0.01) t.splines.push_back(std::move(s));
            }
        }
    }
    for (const Raw& r : raw) {
        Entry e;
        e.name = r.name;
        e.x = r.v[0], e.z = r.v[1], e.y = r.v[2];
        // (on most maps from the corner of the tile whose number it has)
        if (r.tile >= 0 && static_cast<std::size_t>(r.tile) < files.size() && e.x >= -1 && e.y >= -1 && e.x <= m.tile_m + 1 && e.y <= m.tile_m + 1) {
            e.x += files[static_cast<std::size_t>(r.tile)].first.first * m.tile_m;
            e.y += files[static_cast<std::size_t>(r.tile)].first.second * m.tile_m;
        }
        e.heading = 2 * std::atan2(r.q[1], r.q[3]) / kRad;
        m.entries.push_back(e);
    }
    return true;
}

void write_map(const fs::path& root, const fs::path& dir, const Map& m, const std::string& description) {
    const auto fail = [] { throw std::runtime_error("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."); };
    std::error_code ec;
    const fs::path tmpl = find_file(root, "template/NewMap");
    if (!tmpl.empty()) { // what OMSI puts in every new map: textures of the ground, seasons, groups...
        fs::create_directories(dir, ec);
        for (const auto& e : fs::directory_iterator(tmpl, ec)) {
            const std::string n = lower(path_utf8(e.path().filename()));
            if (n == "global.cfg" || n.rfind("tile_", 0) == 0) continue;
            fs::copy(e.path(), dir / e.path().filename(), fs::copy_options::recursive, ec);
            if (ec) fail();
        }
    }
    bool ok = false;
    std::vector<std::string> in;
    if (const auto g = find_file(tmpl, "global.cfg"); !tmpl.empty() && !g.empty()) in = lines_of(g, ok);
    if (!ok) in = {"[name]", "", "", "[friendlyname]", "", "", "[description]", "[end]", "", "[groundtex]", "Texture\\gras.bmp", "Texture\\gras_det.bmp", "1", "60", "1", ""};
    std::string o;
    bool version = false;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const std::string t = lower(in[i]);
        if (t == "[map]") {
            i += 3;
            continue;
        }
        if (t == "[entrypoints]" || t == "[mapcam]") {
            while (i + 1 < in.size() && in[i + 1].rfind('[', 0) != 0) ++i;
            continue;
        }
        version = version || t == "[version]";
        o += in[i] + "\r\n";
        if (t == "[name]" || t == "[friendlyname]") {
            o += m.name + "\r\n";
            ++i;
        } else if (t == "[description]") {
            o += description + "\r\n";
            while (i + 1 < in.size() && lower(in[i + 1]) != "[end]") ++i;
        }
    }
    if (!version) o += "\r\n[version]\r\n14\r\n";
    std::map<Key, int> index;
    for (const auto& [k, t] : m.tiles) {
        index.emplace(k, static_cast<int>(index.size()));
        o += "\r\n[map]\r\n" + std::to_string(k.first) + "\r\n" + std::to_string(k.second) + "\r\ntile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map\r\n";
    }
    std::vector<const Entry*> entries;
    for (const auto& e : m.entries)
        if (index.count(m.key_at(e.x, e.y))) entries.push_back(&e);
    if (!entries.empty()) {
        o += "\r\n[entrypoints]\r\n" + std::to_string(entries.size()) + "\r\n";
        int n = 0;
        for (const Entry* e : entries) {
            const Key k = m.key_at(e->x, e->y);
            int link = 0; // (the object that marks the place, if one was put)
            for (const auto& ob : m.tiles.at(k).objects)
                if (std::hypot(ob.x - e->x, ob.y - e->y) < 0.01 && lower(ob.sco).find("entrypoint") != std::string::npos) link = ob.id;
            const double a = e->heading * kRad / 2;
            o += std::to_string(n++) + "\r\n" + std::to_string(link) + "\r\n0\r\n";
            for (const double v : {e->x - k.first * m.tile_m, e->z, e->y - k.second * m.tile_m, 0.0, std::sin(a), 0.0, std::cos(a)}) o += fmt(v) + "\r\n";
            o += std::to_string(index[k]) + "\r\n" + e->name + "\r\n";
        }
        const Entry& e = *entries[0];
        const Key k = m.key_at(e.x, e.y);
        o += "\r\n[mapcam]\r\n" + std::to_string(k.first) + "\r\n" + std::to_string(k.second) + "\r\n";
        for (const double v : {e.x - k.first * m.tile_m, e.z, e.y - k.second * m.tile_m, e.heading, -30.0, 60.0}) o += fmt(v) + "\r\n";
    }
    if (!write_utf16(dir / "global.cfg", o)) fail();

    for (const auto& [k, t] : m.tiles) {
        const double ox = k.first * m.tile_m, oy = k.second * m.tile_m;
        std::string s = "File created with Feditor\r\n\r\n[version]\r\n14\r\n\r\n[terrain]\r\n\r\n[variable_terrainlightmap]\r\n\r\n[variable_terrain]\r\n\r\n";
        for (const Spline& p : t.splines) {
            s += p.has_dz ? "[spline_h]\r\n0\r\n" : "[spline]\r\n0\r\n";
            s += p.sli + "\r\n" + std::to_string(p.id) + "\r\n" + std::to_string(p.prev) + "\r\n" + std::to_string(p.next) + "\r\n";
            for (const double v : {p.x - ox, p.z, p.y - oy, p.heading, p.length, p.radius, p.grad0, p.grad1}) s += fmt(v) + "\r\n";
            if (p.has_dz) s += fmt(p.dz) + "\r\n";
            s += fmt(p.cant0) + "\r\n" + fmt(p.cant1) + "\r\n0\r\n0\r\n";
            if (p.mirror) s += "mirror\r\n";
            s += "\r\n";
        }
        for (const Object& b : t.objects) {
            s += "[object]\r\n0\r\n" + b.sco + "\r\n" + std::to_string(b.id) + "\r\n";
            for (const double v : {b.x - ox, b.y - oy, b.z, b.rot, b.pitch, b.bank}) s += fmt(v) + "\r\n";
            s += std::to_string(b.labels.size()) + "\r\n";
            for (const auto& q : b.labels) s += q + "\r\n";
            s += "\r\n";
        }
        const fs::path p = dir / ("tile_" + std::to_string(k.first) + "_" + std::to_string(k.second) + ".map");
        if (!write_utf16(p, s)) fail();
        Writer w;
        w.put(u32(kSide - 1));
        if (t.heights.size() == static_cast<std::size_t>(kSide * kSide)) w.out.append(reinterpret_cast<const char*>(t.heights.data()), t.heights.size() * 4);
        else w.zeros(static_cast<std::size_t>(kSide * kSide) * 4);
        if (!write_disk(fs::path(p).concat(".terrain"), w.out)) fail();
    }
}

bool read_sli(const fs::path& p, Profile& out) {
    bool ok = false;
    const auto l = lines_of(p, ok);
    if (!ok) return false;
    const auto at = [&](std::size_t i) { return i < l.size() ? num(l[i]) : 0.0; };
    bool any = false;
    const auto reach = [&](double x) {
        out.left = any ? std::min(out.left, x) : x;
        out.right = any ? std::max(out.right, x) : x;
        any = true;
    };
    for (std::size_t i = 0; i < l.size(); ++i) {
        const std::string t = lower(l[i]);
        if (t == "[profilepnt]") reach(at(i + 1));
        else if (t == "[onlyeditor]" || t == "[only_editor]") out.hidden = true;
        else if (t == "[path]" || t == "[path_2]") out.lanes.push_back({at(i + 2), at(i + 4), static_cast<int>(at(i + 1)), static_cast<int>(at(i + 5))});
    }
    if (!any)
        for (const auto& k : out.lanes) reach(k.at - k.width / 2), reach(k.at + k.width / 2);
    return true;
}

bool write_bmp(const fs::path& p, int w, int h, const std::vector<u8>& rgb) {
    const int row = (w * 3 + 3) / 4 * 4;
    Writer o;
    o.out = "BM";
    o.put(static_cast<u32>(54 + row * h));
    o.put(u32(0));
    o.put(u32(54));
    o.put(u32(40));
    o.put(w);
    o.put(h);
    o.put(u16(1));
    o.put(u16(24));
    o.put(u32(0));
    o.put(static_cast<u32>(row * h));
    o.zeros(16);
    for (int y = h; y-- > 0;) {
        for (int x = 0; x < w; ++x)
            for (int c = 2; c >= 0; --c) o.put(rgb[static_cast<std::size_t>((y * w + x) * 3 + c)]);
        o.zeros(static_cast<std::size_t>(row - w * 3));
    }
    return write_disk(p, o.out);
}

void write_street(const fs::path& sli, const Profile& p) {
    const auto fail = [] { throw std::runtime_error("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."); };
    const double wide = std::max(p.right - p.left, 1.0), along = 12.0; // a dash of 6 m and a gap of 6
    const int w = wide > 14 ? 512 : 256, h = 256;
    std::vector<u8> px(static_cast<std::size_t>(w * h * 3));
    std::vector<std::pair<double, bool>> lines; // where, and whether it is broken
    std::vector<Lane> cars;
    for (const Lane& l : p.lanes)
        if (l.type == 0) cars.push_back(l);
    std::sort(cars.begin(), cars.end(), [](const Lane& a, const Lane& b) { return a.at < b.at; });
    for (std::size_t i = 0; i < cars.size(); ++i) {
        const double a = cars[i].at - cars[i].width / 2, b = cars[i].at + cars[i].width / 2;
        if (i == 0) lines.emplace_back(a, false);
        if (i + 1 == cars.size()) lines.emplace_back(b, false);
        else lines.emplace_back((b + cars[i + 1].at - cars[i + 1].width / 2) / 2, true);
    }
    u32 r = 12345;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            r = r * 1664525u + 1013904223u;
            int v = 74 + static_cast<int>(r >> 28);
            const double at = p.left + (x + 0.5) / w * wide;
            for (const auto& [l, broken] : lines)
                if (std::abs(at - l) < std::max(0.06, wide / w * 0.6) && (!broken || y < h / 2)) v = 205 + static_cast<int>(r >> 28);
            for (int c = 0; c < 3; ++c) px[static_cast<std::size_t>((y * w + x) * 3 + c)] = static_cast<u8>(v);
        }
    const std::string pic = path_utf8(sli.stem()) + ".bmp";
    if (!write_bmp(sli.parent_path() / "texture" / text_path(pic), w, h, px)) fail();
    std::string o = "Made with Feditor\r\n\r\n[heightprofile]\r\n" + fmt(p.left) + "\r\n" + fmt(p.right) + "\r\n0\r\n0\r\n\r\n[texture]\r\n" + pic + "\r\n\r\n[profile]\r\n0\r\n";
    o += "\r\n[profilepnt]\r\n" + fmt(p.left) + "\r\n0\r\n0\r\n" + fmt(1 / along) + "\r\n\r\n[profilepnt]\r\n" + fmt(p.right) + "\r\n0\r\n1\r\n" + fmt(1 / along) + "\r\n";
    for (const Lane& l : p.lanes) o += "\r\n[path]\r\n" + std::to_string(l.type) + "\r\n" + fmt(l.at) + "\r\n0\r\n" + fmt(l.width) + "\r\n" + std::to_string(l.dir) + "\r\n";
    if (!write_disk(sli, o)) fail();
}

Spline Sco::Path::line() const {
    Spline s;
    s.x = x, s.y = y, s.z = z;
    s.heading = heading, s.length = length, s.radius = radius;
    s.grad0 = grad0, s.grad1 = grad1;
    return s;
}

bool read_sco(const fs::path& p, Sco& o) {
    bool ok = false;
    const auto l = lines_of(p, ok);
    if (p.empty() || !ok) return false;
    int lod = 0;
    bool first = true; // (no mesh yet: the first [LOD] only opens the nearest look)
    for (std::size_t i = 0; i < l.size(); ++i) {
        if (l[i].empty() || l[i][0] != '[') continue;
        const std::string t = lower(l[i]);
        std::vector<std::string> v; // what follows it, up to the next tag
        for (std::size_t q = i + 1; q < l.size() && v.size() < 16; ++q) {
            if (!l[q].empty() && l[q][0] == '[') break;
            v.push_back(l[q]);
        }
        const auto at = [&](std::size_t q) { return q < v.size() ? v[q] : std::string(); };
        if (t == "[lod]") lod = first ? 0 : lod + 1;
        else if (t == "[mesh]") {
            first = false;
            if (lod || at(0).empty()) continue;
            for (const char* d : {"model/", ""})
                if (const auto f = find_file(p.parent_path(), d + at(0)); !f.empty() && lower(at(0)).ends_with(".o3d")) {
                    o.meshes.push_back(f);
                    break;
                }
        } else if (t == "[matl]") {
            for (std::size_t q = i + 1; q < l.size(); ++q) {
                const std::string n = lower(l[q]);
                if (n == "[matl]" || n == "[mesh]") break;
                if (n != "[matl_alpha]") continue;
                if (q + 1 < l.size() && whole(l[q + 1]) > 0) o.clear.push_back(lower(at(0)));
                break;
            }
        } else if (t == "[path]" || t == "[path_2]") {
            std::erase_if(v, [](const std::string& s) { return s.empty(); });
            if (v.size() < 11) continue;
            Sco::Path k;
            double* d[8] = {&k.x, &k.y, &k.z, &k.heading, &k.radius, &k.length, &k.grad0, &k.grad1};
            for (std::size_t q = 0; q < 8; ++q) *d[q] = num(v[q]);
            k.type = whole(v[8]), k.width = num(v[9]), k.dir = whole(v[10]), k.blinker = whole(at(11));
            o.paths.push_back(k);
        } else if (t == "[use_traffic_light]") {
            if (!o.paths.empty()) o.paths.back().light = whole(at(0));
        } else if (t == "[traffic_lights_group]") o.cycle = num(at(0));
        else if (t == "[traffic_light]") o.lights.emplace_back();
        else if (t == "[phase]") {
            if (!o.lights.empty()) o.lights.back().phases.emplace_back(whole(at(0)), num(at(1)));
        } else if (t == "[tree]") o.tree = at(0);
        else if (t == "[absheight]") o.absheight = true;
        else if (t == "[surface]") o.surface = true;
        else if (t == "[maplight]") ++o.lamps;
        else if (t == "[boundingbox]") {
            std::erase_if(v, [](const std::string& s) { return s.empty(); });
            if (v.size() >= 6) o.boxed = true, o.box = {num(v[0]), num(v[1]), num(v[2])}, o.box_at = {num(v[3]), num(v[4]), num(v[5])};
        } else if (t == "[collision_mesh]" || t == "[collisionmesh]") {
            for (const char* d : {"model/", ""})
                if (const auto f = find_file(p.parent_path(), d + at(0)); !at(0).empty() && !f.empty() && lower(at(0)).ends_with(".o3d")) {
                    o.solid.push_back(f);
                    break;
                }
        } else if (t == "[busstop]") o.editor_only = o.stop = true;
        else if (t == "[onlyeditor]" || t == "[only_editor]" || t == "[entrypoint]" || t == "[carpark_p]" || t == "[helparrow]") o.editor_only = true;
    }
    return true;
}

} // namespace omsi::ets2::om
