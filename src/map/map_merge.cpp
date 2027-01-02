#include "omsi/game_text.hpp"
#include "omsi/map_merge.hpp"
#include "omsi/map_elsewhere.hpp"

#include "omsi/fs_cow.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_tile_layout.hpp"
#include "omsi/map_types.hpp"
#include "omsi/tt_loader.hpp"
#include "omsi/utf8_win32.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace omsi::map::merge {

namespace fs = std::filesystem;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kDim = 61;      // terrain samples per tile side
constexpr int kMaskPx = 256;  // OMSI ground layer mask (Berlin size)

using WLines = std::vector<std::wstring>;

// ── text files ───────────────────────────────────────────────────────────────

bool read_wlines(const fs::path& p, WLines& out, bool* utf16 = nullptr) {
    out.clear();
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::wstring w;
    const bool u16 = b.size() >= 2 && static_cast<unsigned char>(b[0]) == 0xFF && static_cast<unsigned char>(b[1]) == 0xFE;
    if (utf16) *utf16 = u16;
    if (u16) {
        w.resize((b.size() - 2) / 2);
        if (!w.empty()) std::memcpy(w.data(), b.data() + 2, w.size() * 2);
    } else {
        std::size_t off = 0;
        UINT cp = CP_ACP; // (as the game reads it)
        if (b.size() >= 3 && static_cast<unsigned char>(b[0]) == 0xEF && static_cast<unsigned char>(b[1]) == 0xBB &&
            static_cast<unsigned char>(b[2]) == 0xBF) {
            off = 3;
            cp = CP_UTF8;
        }
        const int n = MultiByteToWideChar(cp, 0, b.data() + off, static_cast<int>(b.size() - off), nullptr, 0);
        w.resize(static_cast<std::size_t>((std::max)(0, n)));
        if (n > 0) MultiByteToWideChar(cp, 0, b.data() + off, static_cast<int>(b.size() - off), w.data(), n);
    }
    std::size_t s = 0;
    for (std::size_t i = 0; i <= w.size(); ++i) {
        if (i == w.size() || w[i] == L'\n') {
            std::wstring line = w.substr(s, i - s);
            if (!line.empty() && line.back() == L'\r') line.pop_back();
            if (i < w.size() || !line.empty()) out.push_back(std::move(line));
            s = i + 1;
        }
    }
    return true;
}

bool write_wlines(const fs::path& p, const WLines& lines, bool utf16) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::wstring all;
    for (const auto& l : lines) {
        all += l;
        all += L"\r\n";
    }
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    if (utf16) {
        f.put(static_cast<char>(0xFF));
        f.put(static_cast<char>(0xFE));
        f.write(reinterpret_cast<const char*>(all.data()), static_cast<std::streamsize>(all.size() * 2));
    } else {
        const std::string b = text::utf8_to_page(wide_to_utf8(all), text::game_page());
        f.write(b.data(), static_cast<std::streamsize>(b.size()));
    }
    return static_cast<bool>(f);
}

std::wstring trimw(const std::wstring& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r')) --b;
    return s.substr(a, b - a);
}
std::wstring lowerw(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
bool is_tag(const std::wstring& t) { return t.size() >= 3 && t.front() == L'[' && t.back() == L']'; }

std::string narrow_num(const std::wstring& w) {
    std::string n;
    for (wchar_t c : trimw(w))
        if (c < 128) n.push_back(c == L',' ? '.' : static_cast<char>(c));
    return n;
}
double pd(const std::wstring& w) {
    const std::string n = narrow_num(w);
    double v = 0.0;
    const char* b = n.data();
    if (!n.empty() && n[0] == '+') ++b;
    std::from_chars(b, n.data() + n.size(), v);
    return v;
}
std::int64_t pi(const std::wstring& w) {
    const std::string n = narrow_num(w);
    std::int64_t v = 0;
    const auto r = std::from_chars(n.data(), n.data() + n.size(), v);
    if (r.ec != std::errc{}) return static_cast<std::int64_t>(std::llround(pd(w)));
    return v;
}
std::wstring fmtd(double v) {
    if (!std::isfinite(v) || std::fabs(v) < 5e-13) return L"0";
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 12);
    std::string s(buf, r.ptr);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return std::wstring(s.begin(), s.end());
}
std::wstring fmti(std::int64_t v) { return std::to_wstring(v); }
std::string u8(const std::wstring& w) { return omsi::wide_to_utf8(w); }

double wrap360(double h) {
    h = std::fmod(h, 360.0);
    if (h < 0.0) h += 360.0;
    return h;
}

std::int64_t key2(std::int32_t x, std::int32_t y) {
    return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::uint32_t>(y);
}

// ── tile .map blocks ─────────────────────────────────────────────────────────

enum class GK { Spline, Object, Attach, SA, SAR, SelObj, SelSpline };

struct Group {
    GK kind = GK::Object;
    WLines lines; // lines[0] = tag; trailing "Object Nr." labels removed
    std::int32_t id = 0;   // object / spline / attachment / selection target
    std::int32_t ref = 0;  // attachObj parent
    int sidx = -1;         // [splineAttachement] spline index
    double x = 0.0, y = 0.0, h = 0.0, heading = 0.0, length = 0.0, radius = 0.0;
    std::wstring path;     // .sco / .sli as written
    int order = 0;
};

// line index of the k-th non-empty value line after the tag (npos past the first inner tag)
std::size_t field_line(const WLines& lines, int k) {
    int n = 0;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const auto t = trimw(lines[i]);
        if (t.empty()) continue;
        if (is_tag(t)) return std::wstring::npos;
        if (n == k) return i;
        ++n;
    }
    return std::wstring::npos;
}
std::wstring field(const WLines& lines, int k) {
    const auto i = field_line(lines, k);
    return i == std::wstring::npos ? std::wstring{} : trimw(lines[i]);
}
bool set_field(WLines& lines, int k, const std::wstring& v) {
    const auto i = field_line(lines, k);
    if (i == std::wstring::npos) return false;
    lines[i] = v;
    return true;
}

bool is_object_nr(const std::wstring& t) {
    return t.size() >= 9 && _wcsnicmp(t.c_str(), L"object nr", 9) == 0;
}

struct ParsedTile {
    std::vector<Group> groups;
    std::vector<std::int32_t> spline_ids; // file order
    bool water_tag = false;
};

ParsedTile parse_tile_lines(const WLines& lines) {
    ParsedTile pt;
    Group* cur = nullptr;
    int order = 0;
    auto start = [&](GK k, const std::wstring& tag) {
        pt.groups.push_back(Group{});
        cur = &pt.groups.back();
        cur->kind = k;
        cur->lines.push_back(tag);
        cur->order = order++;
    };
    for (const auto& raw : lines) {
        const auto t = trimw(raw);
        if (is_tag(t)) {
            const auto lt = lowerw(t);
            if (lt == L"[object]") { start(GK::Object, raw); continue; }
            if (lt == L"[spline]" || lt == L"[spline_h]") { start(GK::Spline, raw); continue; }
            if (lt == L"[attachobj]") { start(GK::Attach, raw); continue; }
            if (lt == L"[splineattachement]" || lt == L"[splineattachment]") { start(GK::SA, raw); continue; }
            if (lt == L"[splineattachement_repeater]" || lt == L"[splineattachment_repeater]") { start(GK::SAR, raw); continue; }
            if (lt == L"[selobject]") { start(GK::SelObj, raw); continue; }
            if (lt == L"[selspline]") { start(GK::SelSpline, raw); continue; }
            if (!cur) {
                if (lt == L"[water]") pt.water_tag = true;
                continue; // header ([version] [terrain] [water] [variable_terrain...]): rewritten
            }
        }
        if (!cur) continue;
        if (is_object_nr(t)) continue;
        cur->lines.push_back(raw);
    }
    for (auto& g : pt.groups) {
        const auto& L = g.lines;
        switch (g.kind) {
        case GK::Object:
            g.path = field(L, 1);
            g.id = static_cast<std::int32_t>(pi(field(L, 2)));
            g.x = pd(field(L, 3));
            g.y = pd(field(L, 4));
            g.h = pd(field(L, 5));
            g.heading = pd(field(L, 6));
            break;
        case GK::Spline:
            g.path = field(L, 1);
            g.id = static_cast<std::int32_t>(pi(field(L, 2)));
            g.x = pd(field(L, 5));
            g.h = pd(field(L, 6));
            g.y = pd(field(L, 7));
            g.heading = pd(field(L, 8));
            g.length = pd(field(L, 9));
            g.radius = pd(field(L, 10));
            pt.spline_ids.push_back(g.id);
            break;
        case GK::Attach:
            g.path = field(L, 1);
            g.id = static_cast<std::int32_t>(pi(field(L, 2)));
            g.ref = static_cast<std::int32_t>(pi(field(L, 3)));
            break;
        case GK::SA:
            g.path = field(L, 1);
            g.id = static_cast<std::int32_t>(pi(field(L, 2)));
            g.sidx = static_cast<int>(pi(field(L, 3)));
            break;
        case GK::SAR:
            g.path = field(L, 3);
            g.id = static_cast<std::int32_t>(pi(field(L, 4)));
            g.sidx = static_cast<int>(pi(field(L, 5)));
            break;
        case GK::SelObj:
        case GK::SelSpline:
            g.id = static_cast<std::int32_t>(pi(field(L, 0)));
            break;
        }
    }
    return pt;
}

// ── terrain / masks ─────────────────────────────────────────────────────────

bool load_heights(const fs::path& tile_map, std::vector<float>& h) {
    h.clear();
    std::ifstream in(fs::path(tile_map.wstring() + L".terrain"), std::ios::binary);
    if (!in) return false;
    std::uint32_t hdr = 0;
    in.read(reinterpret_cast<char*>(&hdr), 4);
    h.resize(static_cast<std::size_t>(kDim * kDim));
    in.read(reinterpret_cast<char*>(h.data()), static_cast<std::streamsize>(h.size() * sizeof(float)));
    if (!in) {
        h.clear();
        return false;
    }
    return true;
}
bool write_heights(const fs::path& tile_map, const std::vector<float>& h) {
    std::ofstream out(fs::path(tile_map.wstring() + L".terrain"), std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::uint32_t hdr = 60; // cells a side (0: openOMSI takes the tile as flat)
    out.write(reinterpret_cast<const char*>(&hdr), 4);
    out.write(reinterpret_cast<const char*>(h.data()), static_cast<std::streamsize>(h.size() * sizeof(float)));
    return static_cast<bool>(out);
}
float sample_heights(const std::vector<float>& h, double size, double x, double y) {
    const double gx = std::clamp(x / size * (kDim - 1), 0.0, static_cast<double>(kDim - 1));
    const double gy = std::clamp(y / size * (kDim - 1), 0.0, static_cast<double>(kDim - 1));
    const int x0 = static_cast<int>(std::floor(gx)), y0 = static_cast<int>(std::floor(gy));
    const int x1 = (std::min)(x0 + 1, kDim - 1), y1 = (std::min)(y0 + 1, kDim - 1);
    const double fx = gx - x0, fy = gy - y0;
    auto at = [&](int xi, int yi) { return static_cast<double>(h[static_cast<std::size_t>(yi * kDim + xi)]); };
    const double a = at(x0, y0) * (1 - fx) + at(x1, y0) * fx;
    const double b = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
    return static_cast<float>(a * (1 - fy) + b * fy);
}

struct Mask {
    int w = 0, h = 0;
    std::vector<std::uint8_t> a;
};
bool load_mask(const fs::path& p, Mask& m) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    char magic[4]{};
    in.read(magic, 4);
    if (std::memcmp(magic, "DDS ", 4) != 0) return false;
    std::uint32_t hdr[31]{};
    in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (!in) return false;
    m.h = static_cast<int>(hdr[2]);
    m.w = static_cast<int>(hdr[3]);
    if (m.w <= 0 || m.h <= 0 || m.w > 8192 || m.h > 8192) return false;
    const std::uint32_t pf = hdr[19], bits = hdr[21];
    m.a.resize(static_cast<std::size_t>(m.w) * static_cast<std::size_t>(m.h));
    if (((pf & 0x2u) || (pf & 0x20000u)) && bits == 8) {
        in.read(reinterpret_cast<char*>(m.a.data()), static_cast<std::streamsize>(m.a.size()));
        return static_cast<bool>(in);
    }
    if ((pf & 0x40u) && bits == 32) {
        std::vector<std::uint8_t> bgra(m.a.size() * 4);
        in.read(reinterpret_cast<char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
        if (!in) return false;
        for (std::size_t i = 0; i < m.a.size(); ++i) m.a[i] = bgra[i * 4 + 3];
        return true;
    }
    return false;
}
bool write_mask(const fs::path& p, int w, int h, const std::vector<std::uint8_t>& a) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write("DDS ", 4);
    std::uint32_t hdr[31]{};
    hdr[0] = 124;
    hdr[1] = 0x100F; // CAPS|HEIGHT|WIDTH|PITCH|PIXELFORMAT
    hdr[2] = static_cast<std::uint32_t>(h);
    hdr[3] = static_cast<std::uint32_t>(w);
    hdr[4] = static_cast<std::uint32_t>(w);
    hdr[18] = 32;      // ddspf.dwSize
    hdr[19] = 0x2;     // DDPF_ALPHA
    hdr[21] = 8;       // bit count
    hdr[25] = 0xFF;    // alpha mask
    hdr[26] = 0x1000;  // DDSCAPS_TEXTURE
    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    out.write(reinterpret_cast<const char*>(a.data()), static_cast<std::streamsize>(static_cast<std::size_t>(w) * h));
    return static_cast<bool>(out);
}

// ── one source map ──────────────────────────────────────────────────────────

struct SrcTile {
    std::int32_t gx = 0, gy = 0;
    int map_index = 0; // position in global.cfg [map] order (entrypoint category)
    double ox = 0.0, oy = 0.0, size = kCell;
    fs::path path;
    std::wstring file; // tile_x_y.map
    ParsedTile pt;
    std::vector<float> heights;
    std::map<int, Mask> masks; // layer -> mask
    std::vector<char> water;
};

struct SrcMap {
    fs::path dir;
    std::wstring folder;
    WLines gcfg;
    bool world_coordinates = false;
    std::vector<SrcTile> tiles;
    std::int32_t next_id = 0, max_id = 0;
    double min_x = 0, min_y = 0, max_x = 0, max_y = 0, pivot_x = 0, pivot_y = 0;
    // 300 m buckets -> tiles (point lookup)
    std::int32_t bx0 = 0, by0 = 0, bnx = 0, bny = 0;
    std::vector<std::vector<int>> buckets;

    void build_buckets() {
        bx0 = static_cast<std::int32_t>(std::floor(min_x / kCell)) - 1;
        by0 = static_cast<std::int32_t>(std::floor(min_y / kCell)) - 1;
        bnx = static_cast<std::int32_t>(std::floor(max_x / kCell)) + 2 - bx0;
        bny = static_cast<std::int32_t>(std::floor(max_y / kCell)) + 2 - by0;
        buckets.assign(static_cast<std::size_t>(bnx) * bny, {});
        for (int i = 0; i < static_cast<int>(tiles.size()); ++i) {
            const auto& t = tiles[static_cast<std::size_t>(i)];
            const int x0 = static_cast<int>(std::floor(t.ox / kCell)) - bx0, x1 = static_cast<int>(std::floor((t.ox + t.size) / kCell)) - bx0;
            const int y0 = static_cast<int>(std::floor(t.oy / kCell)) - by0, y1 = static_cast<int>(std::floor((t.oy + t.size) / kCell)) - by0;
            for (int y = (std::max)(0, y0); y <= (std::min)(bny - 1, y1); ++y)
                for (int x = (std::max)(0, x0); x <= (std::min)(bnx - 1, x1); ++x)
                    buckets[static_cast<std::size_t>(y) * bnx + x].push_back(i);
        }
    }
    int find_tile(double x, double y) const {
        const int bx = static_cast<int>(std::floor(x / kCell)) - bx0, by = static_cast<int>(std::floor(y / kCell)) - by0;
        if (bx < 0 || by < 0 || bx >= bnx || by >= bny) return -1;
        for (int i : buckets[static_cast<std::size_t>(by) * bnx + bx]) {
            const auto& t = tiles[static_cast<std::size_t>(i)];
            if (x >= t.ox && y >= t.oy && x < t.ox + t.size && y < t.oy + t.size) return i;
        }
        return -1;
    }
};

std::wstring cfg_value_after(const WLines& g, const wchar_t* tag) {
    for (std::size_t i = 0; i < g.size(); ++i)
        if (_wcsicmp(trimw(g[i]).c_str(), tag) == 0)
            for (std::size_t j = i + 1; j < g.size(); ++j) {
                const auto t = trimw(g[j]);
                if (t.empty()) continue;
                if (is_tag(t)) return {};
                return t;
            }
    return {};
}

// [map] blocks in file order: grid x, grid y, file
struct MapEntry {
    std::int32_t gx = 0, gy = 0;
    std::wstring file;
    int index = 0;
};
std::vector<MapEntry> map_entries(const WLines& g) {
    std::vector<MapEntry> out;
    for (std::size_t i = 0; i < g.size(); ++i) {
        if (_wcsicmp(trimw(g[i]).c_str(), L"[map]") != 0) continue;
        std::vector<std::wstring> v;
        for (std::size_t j = i + 1; j < g.size() && v.size() < 3; ++j) {
            const auto t = trimw(g[j]);
            if (t.empty()) continue;
            if (is_tag(t)) break;
            v.push_back(t);
        }
        if (v.size() == 3)
            out.push_back({static_cast<std::int32_t>(pi(v[0])), static_cast<std::int32_t>(pi(v[1])), v[2],
                           static_cast<int>(out.size())});
    }
    return out;
}

// Reads the map. full = groups + terrain + masks + water (merge); else groups + terrain (preview).
bool load_src(const fs::path& map_dir, SrcMap& m, bool full, std::string* err, Progress* prog = nullptr,
              float f0 = 0.f, float f1 = 0.f) {
    m = {};
    m.dir = map_dir;
    m.folder = map_dir.filename().wstring();
    const fs::path gcfg = map_dir / "global.cfg";
    if (!read_wlines(gcfg, m.gcfg)) {
        if (err) *err = "no se pudo leer " + u8(gcfg.wstring());
        return false;
    }
    for (const auto& l : m.gcfg)
        if (_wcsicmp(trimw(l).c_str(), L"[worldcoordinates]") == 0) m.world_coordinates = true;
    m.next_id = static_cast<std::int32_t>(pi(cfg_value_after(m.gcfg, L"[NextIDCode]")));
    auto gm = load_global_map(gcfg);
    if (!gm) {
        if (err) *err = "global.cfg inválido: " + u8(gcfg.wstring());
        return false;
    }
    // [map] entries whose file is missing are not part of the map (OMSI shows nothing there)
    std::vector<MapEntry> entries;
    for (const auto& e : map_entries(m.gcfg)) {
        std::error_code fe;
        if (fs::is_regular_file(map_dir / e.file, fe)) entries.push_back(e);
    }
    gm->wc_own_rows = true; // (the groups are read, moved and written in the files' own metres)
    if (m.world_coordinates && !entries.empty()) {
        // [worldcoordinates] rows differ in width (2.8 cm per row at 52°): the flat layout is exact on its
        // anchor column and drifts further away, so anchor it in the middle of the map
        std::int32_t x0 = INT32_MAX, x1 = INT32_MIN, y0 = INT32_MAX, y1 = INT32_MIN;
        for (const auto& e : entries) {
            x0 = (std::min)(x0, e.gx);
            x1 = (std::max)(x1, e.gx);
            y0 = (std::min)(y0, e.gy);
            y1 = (std::max)(y1, e.gy);
        }
        const double cx = (x0 + x1) * 0.5, cy = (y0 + y1) * 0.5;
        const MapEntry* best = &entries.front();
        for (const auto& e : entries)
            if (std::hypot(e.gx - cx, e.gy - cy) < std::hypot(best->gx - cx, best->gy - cy)) best = &e;
        set_world_grid_anchor(*gm, best->gx, best->gy);
    }
    const auto lay = build_map_tile_layout(*gm);
    if (entries.empty()) {
        if (err) *err = "el mapa no tiene tiles";
        return false;
    }
    m.min_x = m.min_y = 1e30;
    m.max_x = m.max_y = -1e30;
    m.tiles.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        SrcTile t;
        t.gx = e.gx;
        t.gy = e.gy;
        t.map_index = e.index;
        t.file = e.file;
        t.path = map_dir / e.file;
        if (const auto* c = lay.find_grid(e.gx, e.gy)) {
            t.ox = c->origin_x;
            t.oy = c->origin_y;
            t.size = c->size_meters;
        } else {
            t.ox = (e.gx - lay.min_grid_x) * kCell;
            t.oy = (e.gy - lay.min_grid_y) * kCell;
        }
        WLines lines;
        if (read_wlines(t.path, lines)) t.pt = parse_tile_lines(lines);
        load_heights(t.path, t.heights);
        if (full) {
            for (int li = 1; li <= 48; ++li) {
                const fs::path mp = map_dir / L"texture" / L"map" / (e.file + L"." + std::to_wstring(li) + L".dds");
                std::error_code ec;
                if (!fs::exists(mp, ec)) continue;
                Mask mk;
                if (load_mask(mp, mk)) t.masks[li] = std::move(mk);
            }
            if (t.pt.water_tag) {
                std::ifstream wf(fs::path(t.path.wstring() + L".water"), std::ios::binary);
                if (wf) t.water.assign(std::istreambuf_iterator<char>(wf), std::istreambuf_iterator<char>());
            }
        }
        for (const auto& g : t.pt.groups) m.max_id = (std::max)(m.max_id, g.id);
        m.min_x = (std::min)(m.min_x, t.ox);
        m.min_y = (std::min)(m.min_y, t.oy);
        m.max_x = (std::max)(m.max_x, t.ox + t.size);
        m.max_y = (std::max)(m.max_y, t.oy + t.size);
        m.tiles.push_back(std::move(t));
        if (prog && (i % 8) == 0)
            prog->frac = f0 + (f1 - f0) * static_cast<float>(i + 1) / static_cast<float>(entries.size());
    }
    m.pivot_x = (m.min_x + m.max_x) * 0.5;
    m.pivot_y = (m.min_y + m.max_y) * 0.5;
    m.build_buckets();
    return true;
}

// spline centre line, OMSI heading (clockwise from north), positive radius turns right
void spline_points(double x, double y, double heading_deg, double length, double radius, std::vector<float>& out) {
    const int n = std::clamp(static_cast<int>(length / 8.0), 1, 24);
    const double h0 = heading_deg * kPi / 180.0;
    for (int i = 0; i <= n; ++i) {
        const double t = length * i / n;
        double px, py;
        if (std::fabs(radius) < 1e-3) {
            px = x + t * std::sin(h0);
            py = y + t * std::cos(h0);
        } else {
            const double turn = t / radius, chord = 2.0 * radius * std::sin(turn / 2.0), hm = h0 + turn / 2.0;
            px = x + chord * std::sin(hm);
            py = y + chord * std::cos(hm);
        }
        out.push_back(static_cast<float>(px));
        out.push_back(static_cast<float>(py));
    }
}

bool is_rail_path(const std::wstring& p) {
    const auto l = lowerw(p);
    return l.find(L"rail") != std::wstring::npos || l.find(L"gleis") != std::wstring::npos ||
           l.find(L"tram") != std::wstring::npos || l.find(L"oberleitung") != std::wstring::npos;
}

// ── geometry for the planner ────────────────────────────────────────────────

struct Quad {
    double x[4], y[4];
};
Quad tile_quad(const PreviewTile& t, const Xf& xf) {
    Quad q;
    const double cx[4] = {t.ox, t.ox + t.size, t.ox + t.size, t.ox};
    const double cy[4] = {t.oy, t.oy, t.oy + t.size, t.oy + t.size};
    for (int i = 0; i < 4; ++i) xf.fwd(cx[i], cy[i], q.x[i], q.y[i]);
    return q;
}
// separating axis test between two convex quads; tol > 0 lets touching edges count as separate
bool quads_overlap(const Quad& a, const Quad& b, double tol) {
    for (int pass = 0; pass < 2; ++pass) {
        const Quad& p = pass == 0 ? a : b;
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) % 4;
            const double nx = -(p.y[j] - p.y[i]), ny = p.x[j] - p.x[i];
            const double len = std::hypot(nx, ny);
            if (len < 1e-9) continue;
            double amin = 1e30, amax = -1e30, bmin = 1e30, bmax = -1e30;
            for (int k = 0; k < 4; ++k) {
                const double pa = (a.x[k] * nx + a.y[k] * ny) / len, pb = (b.x[k] * nx + b.y[k] * ny) / len;
                amin = (std::min)(amin, pa);
                amax = (std::max)(amax, pa);
                bmin = (std::min)(bmin, pb);
                bmax = (std::max)(bmax, pb);
            }
            if (amax <= bmin + tol || bmax <= amin + tol) return false;
        }
    }
    return true;
}
double seg_point(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / l2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}
double quad_gap(const Quad& a, const Quad& b) {
    if (quads_overlap(a, b, -1e-6)) return 0.0;
    double d = 1e30;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            const int j2 = (j + 1) % 4;
            d = (std::min)(d, seg_point(a.x[i], a.y[i], b.x[j], b.y[j], b.x[j2], b.y[j2]));
            d = (std::min)(d, seg_point(b.x[i], b.y[i], a.x[j], a.y[j], a.x[j2], a.y[j2]));
        }
    return d;
}

std::vector<PreviewTile> preview_tiles_of(const SrcMap& m) {
    std::vector<PreviewTile> v;
    for (const auto& t : m.tiles) {
        PreviewTile p;
        p.gx = t.gx;
        p.gy = t.gy;
        p.ox = t.ox;
        p.oy = t.oy;
        p.size = t.size;
        v.push_back(p);
    }
    return v;
}

} // namespace

// ── public: planner helpers ─────────────────────────────────────────────────

Xf make_xf(double pivot_x, double pivot_y, const Placement& p) {
    Xf x;
    const double r = p.rot_deg * kPi / 180.0;
    x.c = std::cos(r);
    x.s = std::sin(r);
    x.px = pivot_x;
    x.py = pivot_y;
    x.tx = p.tx;
    x.ty = p.ty;
    x.dz = p.dz;
    x.rot = p.rot_deg;
    return x;
}

std::shared_ptr<MapPreview> load_preview(const fs::path& omsi_root, const fs::path& map_dir) {
    (void)omsi_root;
    auto out = std::make_shared<MapPreview>();
    out->dir = map_dir;
    out->folder = u8(map_dir.filename().wstring());
    SrcMap m;
    std::string err;
    if (!load_src(map_dir, m, false, &err)) {
        out->error = err;
        return out;
    }
    out->world_coordinates = m.world_coordinates;
    std::wstring fr = cfg_value_after(m.gcfg, L"[friendlyname]");
    if (fr.empty()) fr = cfg_value_after(m.gcfg, L"[name]");
    out->friendly = fr.empty() ? out->folder : u8(fr);
    for (const auto& t : m.tiles) {
        PreviewTile p;
        p.gx = t.gx;
        p.gy = t.gy;
        p.ox = t.ox;
        p.oy = t.oy;
        p.size = t.size;
        if (t.heights.size() == static_cast<std::size_t>(kDim * kDim)) {
            p.has_terrain = true;
            double s = 0;
            float lo = 1e9f, hi = -1e9f;
            for (float h : t.heights) {
                s += h;
                lo = (std::min)(lo, h);
                hi = (std::max)(hi, h);
            }
            p.avg_h = static_cast<float>(s / t.heights.size());
            p.min_h = lo;
            p.max_h = hi;
        }
        out->tiles.push_back(p);
        for (const auto& g : t.pt.groups) {
            if (g.kind == GK::Spline) {
                ++out->splines;
                if (lowerw(g.path).find(L"invis") != std::wstring::npos) continue; // AI / airway helper paths
                std::vector<float> pts;
                spline_points(t.ox + g.x, t.oy + g.y, g.heading, g.length, g.radius, pts);
                (is_rail_path(g.path) ? out->rails : out->roads).push_back(std::move(pts));
            } else if (g.kind == GK::Object) {
                ++out->objects;
            }
        }
    }
    out->pivot_x = m.pivot_x;
    out->pivot_y = m.pivot_y;
    out->min_x = m.min_x;
    out->min_y = m.min_y;
    out->max_x = m.max_x;
    out->max_y = m.max_y;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(map_dir / "TTData", ec))
        if (_wcsicmp(e.path().extension().c_str(), L".ttl") == 0) ++out->lines;
    for (std::size_t i = 0; i < m.gcfg.size(); ++i)
        if (_wcsicmp(trimw(m.gcfg[i]).c_str(), L"[entrypoints]") == 0 && i + 1 < m.gcfg.size())
            out->entrypoints = static_cast<int>(pi(m.gcfg[i + 1]));
    return out;
}

std::vector<Cell> covered_cells(const MapPreview& m, const Placement& p) {
    const Xf xf = make_xf(m.pivot_x, m.pivot_y, p);
    std::set<Cell> cells;
    for (const auto& t : m.tiles) {
        const Quad q = tile_quad(t, xf);
        double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
        for (int i = 0; i < 4; ++i) {
            x0 = (std::min)(x0, q.x[i]);
            x1 = (std::max)(x1, q.x[i]);
            y0 = (std::min)(y0, q.y[i]);
            y1 = (std::max)(y1, q.y[i]);
        }
        for (int cy = static_cast<int>(std::floor(y0 / kCell)); cy <= static_cast<int>(std::floor(y1 / kCell)); ++cy)
            for (int cx = static_cast<int>(std::floor(x0 / kCell)); cx <= static_cast<int>(std::floor(x1 / kCell)); ++cx) {
                Quad c;
                const double ax = cx * kCell, ay = cy * kCell;
                c.x[0] = ax; c.y[0] = ay;
                c.x[1] = ax + kCell; c.y[1] = ay;
                c.x[2] = ax + kCell; c.y[2] = ay + kCell;
                c.x[3] = ax; c.y[3] = ay + kCell;
                if (quads_overlap(q, c, 0.05)) cells.insert({cx, cy});
            }
    }
    return {cells.begin(), cells.end()};
}

double footprint_gap(const MapPreview& a, const Placement& pa, const MapPreview& b, const Placement& pb) {
    const Xf xa = make_xf(a.pivot_x, a.pivot_y, pa), xb = make_xf(b.pivot_x, b.pivot_y, pb);
    std::vector<Quad> qa, qb;
    for (const auto& t : a.tiles) qa.push_back(tile_quad(t, xa));
    for (const auto& t : b.tiles) qb.push_back(tile_quad(t, xb));
    auto box = [](const Quad& q, double& x0, double& y0, double& x1, double& y1) {
        x0 = (std::min)({q.x[0], q.x[1], q.x[2], q.x[3]});
        x1 = (std::max)({q.x[0], q.x[1], q.x[2], q.x[3]});
        y0 = (std::min)({q.y[0], q.y[1], q.y[2], q.y[3]});
        y1 = (std::max)({q.y[0], q.y[1], q.y[2], q.y[3]});
    };
    double best = 1e30;
    for (const auto& A : qa) {
        double ax0, ay0, ax1, ay1;
        box(A, ax0, ay0, ax1, ay1);
        for (const auto& B : qb) {
            double bx0, by0, bx1, by1;
            box(B, bx0, by0, bx1, by1);
            const double dx = (std::max)({0.0, bx0 - ax1, ax0 - bx1}), dy = (std::max)({0.0, by0 - ay1, ay0 - by1});
            if (std::hypot(dx, dy) >= best) continue;
            best = (std::min)(best, quad_gap(A, B));
            if (best <= 0.0) return 0.0;
        }
    }
    return best;
}

namespace {
std::unordered_set<std::int64_t> cellset(const std::vector<Cell>& v) {
    std::unordered_set<std::int64_t> s;
    for (const auto& c : v) s.insert(key2(c.first, c.second));
    return s;
}
constexpr int kDx[4] = {1, -1, 0, 0}, kDy[4] = {0, 0, 1, -1};
} // namespace

std::vector<Cell> auto_bridge(const std::vector<Cell>& a, const std::vector<Cell>& b) {
    if (a.empty() || b.empty()) return {};
    const auto sa = cellset(a), sb = cellset(b);
    for (const auto& c : a) {
        if (sb.count(key2(c.first, c.second))) return {};
        for (int d = 0; d < 4; ++d)
            if (sb.count(key2(c.first + kDx[d], c.second + kDy[d]))) return {};
    }
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (const auto* v : {&a, &b})
        for (const auto& c : *v) {
            x0 = (std::min)(x0, c.first);
            y0 = (std::min)(y0, c.second);
            x1 = (std::max)(x1, c.first);
            y1 = (std::max)(y1, c.second);
        }
    x0 -= 2; y0 -= 2; x1 += 2; y1 += 2;
    if (static_cast<std::int64_t>(x1 - x0 + 1) * (y1 - y0 + 1) > 4'000'000) return {};
    std::unordered_map<std::int64_t, std::int64_t> prev;
    std::deque<Cell> q;
    for (const auto& c : a) {
        prev[key2(c.first, c.second)] = INT64_MIN;
        q.push_back(c);
    }
    while (!q.empty()) {
        const Cell c = q.front();
        q.pop_front();
        for (int d = 0; d < 4; ++d) {
            const Cell n{c.first + kDx[d], c.second + kDy[d]};
            if (n.first < x0 || n.first > x1 || n.second < y0 || n.second > y1) continue;
            const auto k = key2(n.first, n.second);
            if (prev.count(k) || sa.count(k)) continue;
            prev[k] = key2(c.first, c.second);
            // reached a cell beside b?
            bool touch = false;
            for (int e = 0; e < 4 && !touch; ++e) touch = sb.count(key2(n.first + kDx[e], n.second + kDy[e])) != 0;
            if (touch) {
                std::vector<Cell> path;
                std::int64_t cur = k;
                while (cur != INT64_MIN && !sa.count(cur)) {
                    path.push_back({static_cast<std::int32_t>(cur >> 32), static_cast<std::int32_t>(static_cast<std::uint32_t>(cur))});
                    cur = prev[cur];
                }
                return path;
            }
            q.push_back(n);
        }
    }
    return {};
}

bool cells_connected(const std::vector<Cell>& a, const std::vector<Cell>& b, const std::vector<Cell>& bridge) {
    if (a.empty() || b.empty()) return false;
    const auto sb = cellset(b);
    auto all = cellset(a);
    for (const auto& c : b) all.insert(key2(c.first, c.second));
    for (const auto& c : bridge) all.insert(key2(c.first, c.second));
    std::unordered_set<std::int64_t> seen;
    std::deque<Cell> q;
    for (const auto& c : a) {
        const auto k = key2(c.first, c.second);
        if (sb.count(k)) return true;
        seen.insert(k);
        q.push_back(c);
    }
    while (!q.empty()) {
        const Cell c = q.front();
        q.pop_front();
        for (int d = 0; d < 4; ++d) {
            const Cell n{c.first + kDx[d], c.second + kDy[d]};
            const auto k = key2(n.first, n.second);
            if (!all.count(k) || seen.count(k)) continue;
            if (sb.count(k)) return true;
            seen.insert(k);
            q.push_back(n);
        }
    }
    return false;
}

double matching_dz(const MapPreview& a, const Placement& pa, const MapPreview& b, const Placement& pb) {
    // tiles of each map closest to the other map's centre
    const Xf xa = make_xf(a.pivot_x, a.pivot_y, pa), xb = make_xf(b.pivot_x, b.pivot_y, pb);
    double acx, acy, bcx, bcy;
    xa.fwd(a.pivot_x, a.pivot_y, acx, acy);
    xb.fwd(b.pivot_x, b.pivot_y, bcx, bcy);
    auto near_avg = [](const MapPreview& m, const Xf& xf, double tx, double ty, double dz) {
        std::vector<std::pair<double, float>> d;
        for (const auto& t : m.tiles) {
            if (!t.has_terrain) continue;
            double cx, cy;
            xf.fwd(t.ox + t.size * 0.5, t.oy + t.size * 0.5, cx, cy);
            d.push_back({std::hypot(cx - tx, cy - ty), t.avg_h});
        }
        if (d.empty()) return dz;
        std::sort(d.begin(), d.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        const std::size_t n = (std::min)(static_cast<std::size_t>(3), d.size());
        double s = 0;
        for (std::size_t i = 0; i < n; ++i) s += d[i].second;
        return s / static_cast<double>(n) + dz;
    };
    const double ha = near_avg(a, xa, bcx, bcy, pa.dz);
    const double hb = near_avg(b, xb, acx, acy, 0.0);
    return ha - hb;
}

// ── merge ───────────────────────────────────────────────────────────────────

namespace {

struct ItemRef {
    int m = 0, t = 0, g = 0;
    double lx = 0.0, ly = 0.0; // new tile-local position (objects / splines)
};

struct DestTile {
    std::int32_t gx = 0, gy = 0;
    std::vector<ItemRef> splines, items;
    int index = 0;
};

// .sco with [absheight] or a [path]: its map height is absolute (not added to the terrain)
struct ScoAbs {
    fs::path root;
    std::unordered_map<std::wstring, bool> cache;
    bool abs(const std::wstring& rel) {
        auto key = lowerw(rel);
        if (auto it = cache.find(key); it != cache.end()) return it->second;
        bool a = false;
        WLines l;
        if (read_wlines(root / rel, l))
            for (const auto& x : l) {
                const auto t = lowerw(trimw(x));
                if (t == L"[absheight]" || t == L"[path]") {
                    a = true;
                    break;
                }
            }
        cache[key] = a;
        return a;
    }
};

struct GroundTex {
    std::wstring v[5];
};
std::vector<GroundTex> groundtex_of(const WLines& g) {
    std::vector<GroundTex> out;
    for (std::size_t i = 0; i < g.size(); ++i) {
        if (_wcsicmp(trimw(g[i]).c_str(), L"[groundtex]") != 0) continue;
        GroundTex t;
        for (int k = 0; k < 5 && i + 1 + k < g.size(); ++k) t.v[k] = g[i + 1 + k];
        out.push_back(t);
    }
    return out;
}

bool same_bytes(const fs::path& a, const fs::path& b) {
    std::error_code e1, e2;
    if (fs::file_size(a, e1) != fs::file_size(b, e2) || e1 || e2) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    std::vector<char> ba(1 << 16), bb(1 << 16);
    while (fa && fb) {
        fa.read(ba.data(), ba.size());
        fb.read(bb.data(), bb.size());
        if (fa.gcount() != fb.gcount() || std::memcmp(ba.data(), bb.data(), static_cast<std::size_t>(fa.gcount())) != 0)
            return false;
    }
    return true;
}

void copy_tree(const fs::path& src, const fs::path& dst, const std::vector<std::wstring>& skip_lower) {
    std::error_code ec;
    fs::create_directories(dst, ec);
    for (const auto& e : fs::directory_iterator(src, ec)) {
        const auto name = lowerw(e.path().filename().wstring());
        if (std::find(skip_lower.begin(), skip_lower.end(), name) != skip_lower.end()) continue;
        if (e.is_directory()) copy_tree(e.path(), dst / e.path().filename(), {});
        else if (e.is_regular_file()) omsi::fsutil::link_or_copy(e.path(), dst / e.path().filename());
    }
}

std::string safe_suffix(const std::wstring& folder) {
    std::string s;
    for (wchar_t c : folder)
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) s.push_back(static_cast<char>(c));
    return s.empty() ? std::string("B") : s;
}

bool ieq(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }

} // namespace

void run_merge(const Plan& plan, Progress& pr) {
    auto fail = [&](const std::string& e) {
        log::warn("map merge failed: " + e);
        std::lock_guard lk(pr.mu);
        pr.error = e;
        pr.ok = false;
        pr.done = true;
    };
    auto rep = [&](const std::string& s) {
        log::info("map merge: " + s);
        std::lock_guard lk(pr.mu);
        pr.report.push_back(s);
    };
    try {
        const fs::path maps = plan.omsi_root / "maps";
        const std::wstring folder_w = omsi::utf8_to_wide(plan.folder);
        const fs::path out = maps / folder_w;
        std::error_code ec;
        if (plan.folder.empty() || fs::exists(out, ec)) return fail("ya existe una carpeta maps\\" + plan.folder);

        SrcMap S[2];
        std::string err;
        pr.set_stage("Leyendo " + u8(plan.a_dir.filename().wstring()), 0.01f);
        if (!load_src(plan.a_dir, S[0], true, &err, &pr, 0.01f, 0.22f)) return fail(err);
        pr.set_stage("Leyendo " + u8(plan.b_dir.filename().wstring()), 0.22f);
        if (!load_src(plan.b_dir, S[1], true, &err, &pr, 0.22f, 0.30f)) return fail(err);

        const Xf X[2] = {make_xf(S[0].pivot_x, S[0].pivot_y, plan.pa), make_xf(S[1].pivot_x, S[1].pivot_y, plan.pb)};
        const std::int64_t off_b64 = (std::max<std::int64_t>)(S[0].next_id, static_cast<std::int64_t>(S[0].max_id) + 1);
        if (off_b64 + S[1].max_id > INT32_MAX - 16) return fail("demasiados ids para unir");
        const std::int32_t off[2] = {0, static_cast<std::int32_t>(off_b64)};
        auto rid = [&](int m, std::int64_t id) -> std::int32_t {
            return id > 0 ? static_cast<std::int32_t>(id + off[m]) : static_cast<std::int32_t>(id);
        };
        const std::int64_t next_id =
            (std::max<std::int64_t>)({static_cast<std::int64_t>(S[0].next_id), static_cast<std::int64_t>(S[0].max_id) + 1,
                                     off_b64 + (std::max)(S[1].next_id, S[1].max_id + 1)});

        // ── 1. every object / spline into its new 300 m tile ──
        pr.set_stage("Ubicando objetos y splines", 0.30f);
        std::map<std::int64_t, DestTile> dest;
        auto tile_at = [&](std::int32_t cx, std::int32_t cy) -> DestTile& {
            auto& d = dest[key2(cx, cy)];
            d.gx = cx;
            d.gy = cy;
            return d;
        };
        std::unordered_map<std::int32_t, std::int64_t> id_cell; // new id -> dest cell
        // Something put by mistake kilometres away from its own tile stays on that tile, as far from it as it was: with a
        // tile of its own out there the new map was as wide as the way to it, and the ground could not be joined.
        std::unordered_set<std::int64_t> own;
        for (int m = 0; m < 2; ++m) {
            MapPreview pv;
            pv.tiles = preview_tiles_of(S[m]);
            pv.pivot_x = S[m].pivot_x;
            pv.pivot_y = S[m].pivot_y;
            for (const auto& c : covered_cells(pv, m == 0 ? plan.pa : plan.pb))
                for (int a = -1; a <= 1; ++a)
                    for (int b = -1; b <= 1; ++b) own.insert(key2(c.first + a, c.second + b));
        }
        int strays = 0;
        int dropped = 0, orphans = 0;
        for (int m = 0; m < 2; ++m)
            for (int t = 0; t < static_cast<int>(S[m].tiles.size()); ++t) {
                const auto& st = S[m].tiles[static_cast<std::size_t>(t)];
                for (int g = 0; g < static_cast<int>(st.pt.groups.size()); ++g) {
                    const auto& gr = st.pt.groups[static_cast<std::size_t>(g)];
                    if (gr.kind != GK::Spline && gr.kind != GK::Object) continue;
                    double wx, wy;
                    X[m].fwd(st.ox + gr.x, st.oy + gr.y, wx, wy);
                    auto cx = static_cast<std::int32_t>(std::floor(wx / kCell)), cy = static_cast<std::int32_t>(std::floor(wy / kCell));
                    if (!own.count(key2(cx, cy))) {
                        double hx, hy;
                        X[m].fwd(st.ox + st.size / 2, st.oy + st.size / 2, hx, hy);
                        cx = static_cast<std::int32_t>(std::floor(hx / kCell)), cy = static_cast<std::int32_t>(std::floor(hy / kCell));
                        ++strays;
                    }
                    ItemRef r{m, t, g, wx - cx * kCell, wy - cy * kCell};
                    auto& d = tile_at(cx, cy);
                    (gr.kind == GK::Spline ? d.splines : d.items).push_back(r);
                    id_cell[rid(m, gr.id)] = key2(cx, cy);
                }
            }
        // attachments follow their spline / parent (chains of attachObj resolved over a few passes)
        struct Pending {
            int m, t, g;
        };
        std::vector<Pending> pend;
        for (int m = 0; m < 2; ++m)
            for (int t = 0; t < static_cast<int>(S[m].tiles.size()); ++t) {
                const auto& st = S[m].tiles[static_cast<std::size_t>(t)];
                for (int g = 0; g < static_cast<int>(st.pt.groups.size()); ++g) {
                    const auto k = st.pt.groups[static_cast<std::size_t>(g)].kind;
                    if (k != GK::Spline && k != GK::Object) pend.push_back({m, t, g});
                }
            }
        for (int pass = 0; pass < 8 && !pend.empty(); ++pass) {
            std::vector<Pending> next;
            for (const auto& p : pend) {
                const auto& st = S[p.m].tiles[static_cast<std::size_t>(p.t)];
                const auto& gr = st.pt.groups[static_cast<std::size_t>(p.g)];
                std::int32_t target = 0;
                if (gr.kind == GK::SA || gr.kind == GK::SAR) {
                    if (gr.sidx < 0 || gr.sidx >= static_cast<int>(st.pt.spline_ids.size())) {
                        ++dropped;
                        continue;
                    }
                    target = rid(p.m, st.pt.spline_ids[static_cast<std::size_t>(gr.sidx)]);
                } else if (gr.kind == GK::Attach) {
                    target = rid(p.m, gr.ref);
                } else {
                    target = rid(p.m, gr.id);
                }
                const auto it = id_cell.find(target);
                if (it == id_cell.end()) {
                    next.push_back(p);
                    continue;
                }
                const std::int64_t cell = it->second;
                auto& d = tile_at(static_cast<std::int32_t>(cell >> 32), static_cast<std::int32_t>(static_cast<std::uint32_t>(cell)));
                d.items.push_back({p.m, p.t, p.g, 0.0, 0.0});
                if (gr.kind == GK::Attach || gr.kind == GK::SA || gr.kind == GK::SAR) id_cell[rid(p.m, gr.id)] = cell;
            }
            if (next.size() == pend.size()) {
                orphans += static_cast<int>(next.size());
                break;
            }
            pend.swap(next);
        }

        // ── 2. the tiles of the new map ──
        pr.set_stage("Armando la grilla de 300 m", 0.38f);
        auto add_cells = [&](int m) {
            MapPreview pv;
            pv.tiles = preview_tiles_of(S[m]);
            pv.pivot_x = S[m].pivot_x;
            pv.pivot_y = S[m].pivot_y;
            return covered_cells(pv, m == 0 ? plan.pa : plan.pb);
        };
        const auto cells_a = add_cells(0), cells_b = add_cells(1);
        std::unordered_set<std::int64_t> bridge_set;
        for (const auto& c : cells_a) tile_at(c.first, c.second);
        for (const auto& c : cells_b) tile_at(c.first, c.second);
        for (const auto& c : plan.bridge) {
            bridge_set.insert(key2(c.first, c.second));
            tile_at(c.first, c.second);
        }
        if (!cells_connected(cells_a, cells_b, plan.bridge))
            rep("Aviso: los dos mapas no quedan unidos por tiles (se crea igual).");
        std::vector<DestTile*> order;
        for (auto& [k, d] : dest) order.push_back(&d);
        std::sort(order.begin(), order.end(), [](const DestTile* a, const DestTile* b) {
            return a->gx != b->gx ? a->gx < b->gx : a->gy < b->gy;
        });
        for (int i = 0; i < static_cast<int>(order.size()); ++i) order[static_cast<std::size_t>(i)]->index = i;
        auto tile_index_of_id = [&](std::int32_t nid) -> int {
            const auto it = id_cell.find(nid);
            if (it == id_cell.end()) return -1;
            const auto d = dest.find(it->second);
            return d == dest.end() ? -1 : d->second.index;
        };
        rep(std::to_string(order.size()) + " tiles de 300 m (" + std::to_string(cells_a.size()) + " del primer mapa, " +
            std::to_string(cells_b.size()) + " del segundo, " + std::to_string(plan.bridge.size()) + " de unión)");
        if (order.size() > 4000 && !plan.huge) return fail("el mapa unido tendría demasiados tiles");

        if (std::string why; !elsewhere::prepare(plan.omsi_root, out, why)) return fail(why);
        fs::create_directories(out, ec);
        if (ec) return fail("no se pudo crear " + u8(out.wstring()));

        // ── 3. tile files ──
        pr.set_stage("Escribiendo tiles", 0.42f);
        ScoAbs sco{plan.omsi_root, {}};
        std::unordered_map<std::int32_t, std::pair<int, int>> obj_slot; // new id -> (tile index, objectsFromFile index)
        std::int64_t n_obj = 0, n_spl = 0;
        for (std::size_t ti = 0; ti < order.size(); ++ti) {
            DestTile& d = *order[ti];
            auto by_src = [](const ItemRef& a, const ItemRef& b) {
                if (a.m != b.m) return a.m < b.m;
                if (a.t != b.t) return a.t < b.t;
                return a.g < b.g;
            };
            std::sort(d.splines.begin(), d.splines.end(), by_src);
            std::sort(d.items.begin(), d.items.end(), by_src);
            std::unordered_map<std::int32_t, int> spline_slot;
            for (int i = 0; i < static_cast<int>(d.splines.size()); ++i) {
                const auto& r = d.splines[static_cast<std::size_t>(i)];
                spline_slot[rid(r.m, S[r.m].tiles[static_cast<std::size_t>(r.t)].pt.groups[static_cast<std::size_t>(r.g)].id)] = i;
            }
            WLines L;
            L.push_back(L"File created with Feditor (map union)");
            L.push_back(L"");
            L.push_back(L"[version]");
            L.push_back(L"14");
            L.push_back(L"");
            L.push_back(L"[terrain]");
            L.push_back(L"");
            // water: from the source tile under the tile's centre
            std::vector<char> water;
            {
                const double cx = d.gx * kCell + kCell * 0.5, cy = d.gy * kCell + kCell * 0.5;
                for (int m = 0; m < 2 && water.empty(); ++m) {
                    double mx, my;
                    X[m].inv(cx, cy, mx, my);
                    const int t = S[m].find_tile(mx, my);
                    if (t < 0) continue;
                    const auto& w = S[m].tiles[static_cast<std::size_t>(t)].water;
                    if (w.size() >= 20) {
                        water = w;
                        for (int k = 0; k < 4; ++k) {
                            float f;
                            std::memcpy(&f, water.data() + 4 + k * 4, 4);
                            f += static_cast<float>(X[m].dz);
                            std::memcpy(water.data() + 4 + k * 4, &f, 4);
                        }
                    }
                    break; // the map that owns the ground here decides
                }
            }
            if (!water.empty()) {
                L.push_back(L"[water]");
                L.push_back(L"");
            }
            L.push_back(L"[variable_terrainlightmap]");
            L.push_back(L"");
            L.push_back(L"[variable_terrain]");
            L.push_back(L"");

            auto remap_common = [&](int m, WLines& gl) {
                if (m == 0) return;
                // [varparent] id after the block
                for (std::size_t i = 1; i < gl.size(); ++i)
                    if (_wcsicmp(trimw(gl[i]).c_str(), L"[varparent]") == 0)
                        for (std::size_t j = i + 1; j < gl.size(); ++j) {
                            const auto t = trimw(gl[j]);
                            if (t.empty()) continue;
                            if (!is_tag(t)) gl[j] = fmti(rid(m, pi(t)));
                            break;
                        }
            };
            auto emit = [&](WLines& gl) {
                for (auto& l : gl) L.push_back(std::move(l));
                if (L.empty() || !trimw(L.back()).empty()) L.push_back(L"");
            };
            for (const auto& r : d.splines) {
                const auto& gr = S[r.m].tiles[static_cast<std::size_t>(r.t)].pt.groups[static_cast<std::size_t>(r.g)];
                WLines gl = gr.lines;
                set_field(gl, 5, fmtd(r.lx));
                set_field(gl, 7, fmtd(r.ly));
                if (X[r.m].dz != 0.0) set_field(gl, 6, fmtd(gr.h + X[r.m].dz));
                if (X[r.m].rot != 0.0) set_field(gl, 8, fmtd(wrap360(gr.heading + X[r.m].rot)));
                if (r.m == 1) {
                    set_field(gl, 2, fmti(rid(1, gr.id)));
                    set_field(gl, 3, fmti(rid(1, pi(field(gr.lines, 3)))));
                    set_field(gl, 4, fmti(rid(1, pi(field(gr.lines, 4)))));
                }
                remap_common(r.m, gl);
                emit(gl);
                ++n_spl;
            }
            int slot = 0;
            for (const auto& r : d.items) {
                const auto& st = S[r.m].tiles[static_cast<std::size_t>(r.t)];
                const auto& gr = st.pt.groups[static_cast<std::size_t>(r.g)];
                WLines gl = gr.lines;
                switch (gr.kind) {
                case GK::Object:
                    set_field(gl, 3, fmtd(r.lx));
                    set_field(gl, 4, fmtd(r.ly));
                    if (X[r.m].dz != 0.0 && sco.abs(gr.path)) set_field(gl, 5, fmtd(gr.h + X[r.m].dz));
                    if (X[r.m].rot != 0.0) set_field(gl, 6, fmtd(wrap360(gr.heading + X[r.m].rot)));
                    if (r.m == 1) set_field(gl, 2, fmti(rid(1, gr.id)));
                    break;
                case GK::Attach:
                    if (r.m == 1) {
                        set_field(gl, 2, fmti(rid(1, gr.id)));
                        set_field(gl, 3, fmti(rid(1, gr.ref)));
                    }
                    break;
                case GK::SA:
                case GK::SAR: {
                    const int fi = gr.kind == GK::SA ? 2 : 4;
                    const auto sid = rid(r.m, st.pt.spline_ids[static_cast<std::size_t>(gr.sidx)]);
                    const auto it = spline_slot.find(sid);
                    if (it == spline_slot.end()) {
                        ++dropped;
                        continue;
                    }
                    if (r.m == 1) set_field(gl, fi, fmti(rid(1, gr.id)));
                    set_field(gl, fi + 1, fmti(it->second));
                    break;
                }
                case GK::SelObj:
                case GK::SelSpline:
                    if (r.m == 1) set_field(gl, 0, fmti(rid(1, gr.id)));
                    break;
                default:
                    break;
                }
                remap_common(r.m, gl);
                if (gr.kind == GK::Object || gr.kind == GK::Attach || gr.kind == GK::SA || gr.kind == GK::SAR) {
                    obj_slot[rid(r.m, gr.id)] = {d.index, slot};
                    L.push_back(L"Object Nr. " + std::to_wstring(slot));
                    ++slot;
                    ++n_obj;
                }
                emit(gl);
            }
            const fs::path tp = out / (L"tile_" + std::to_wstring(d.gx) + L"_" + std::to_wstring(d.gy) + L".map");
            if (!write_wlines(tp, L, true)) return fail("no se pudo escribir " + u8(tp.wstring()));
            if (!water.empty()) {
                std::ofstream wf(fs::path(tp.wstring() + L".water"), std::ios::binary | std::ios::trunc);
                wf.write(water.data(), static_cast<std::streamsize>(water.size()));
            }
            if ((ti % 16) == 0) pr.frac = 0.42f + 0.16f * static_cast<float>(ti) / static_cast<float>(order.size());
        }
        rep(std::to_string(n_spl) + " splines y " + std::to_string(n_obj) + " objetos ubicados");
        if (strays) rep("Aviso: " + std::to_string(strays) + " objetos estaban muy lejos de su tile: siguen en el suyo");
        if (dropped) rep("Aviso: " + std::to_string(dropped) + " adjuntos de spline sin spline válida (omitidos)");
        if (orphans) rep("Aviso: " + std::to_string(orphans) + " adjuntos sin objeto padre (omitidos)");

        // ── 4. terrain: resample both maps, blend the gaps ──
        pr.set_stage("Terreno: remuestreando y uniendo alturas", 0.58f);
        {
            std::int32_t gx0 = INT32_MAX, gy0 = INT32_MAX, gx1 = INT32_MIN, gy1 = INT32_MIN;
            for (auto* d : order) {
                gx0 = (std::min)(gx0, d->gx);
                gy0 = (std::min)(gy0, d->gy);
                gx1 = (std::max)(gx1, d->gx);
                gy1 = (std::max)(gy1, d->gy);
            }
            const std::int64_t W = static_cast<std::int64_t>(gx1 - gx0 + 1) * (kDim - 1) + 1;
            const std::int64_t H = static_cast<std::int64_t>(gy1 - gy0 + 1) * (kDim - 1) + 1;
            // Only the ground there is, by blocks of a tile: two maps may lie as far from each other as one likes.
            constexpr std::int64_t kB = kDim - 1;
            struct Block {
                std::int64_t bx, by;
                std::vector<float> h;
                std::vector<std::uint8_t> s; // 0 outside, 1 unknown, 2 known
            };
            std::vector<Block> blocks;
            std::unordered_map<std::int64_t, std::size_t> block_at;
            for (auto* d : order)
                for (int a = 0; a <= 1; ++a)
                    for (int b = 0; b <= 1; ++b) { // (its last row and column are the next ones' first)
                        const std::int64_t bx = d->gx - gx0 + a, by = d->gy - gy0 + b;
                        if (block_at.try_emplace(key2(static_cast<std::int32_t>(bx), static_cast<std::int32_t>(by)), blocks.size()).second) blocks.push_back({bx, by, {}, {}});
                    }
            std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.by != b.by ? a.by < b.by : a.bx < b.bx; });
            for (std::size_t i = 0; i < blocks.size(); ++i) {
                blocks[i].h.assign(static_cast<std::size_t>(kB * kB), 0.f);
                blocks[i].s.assign(static_cast<std::size_t>(kB * kB), 0);
                block_at[key2(static_cast<std::int32_t>(blocks[i].bx), static_cast<std::int32_t>(blocks[i].by))] = i;
            }
            const auto cell_of = [&](std::int64_t x, std::int64_t y, std::size_t& k) -> Block* {
                const auto it = block_at.find(key2(static_cast<std::int32_t>(x / kB), static_cast<std::int32_t>(y / kB)));
                k = static_cast<std::size_t>(y % kB * kB + x % kB);
                return it == block_at.end() ? nullptr : &blocks[it->second];
            };
            const double step = kCell / (kDim - 1);
            for (auto* d : order) {
                for (int j = 0; j < kDim; ++j)
                    for (int i = 0; i < kDim; ++i) {
                        const std::int64_t lx = static_cast<std::int64_t>(d->gx - gx0) * (kDim - 1) + i;
                        const std::int64_t ly = static_cast<std::int64_t>(d->gy - gy0) * (kDim - 1) + j;
                        std::size_t k = 0;
                        Block& bl = *cell_of(lx, ly, k);
                        if (bl.s[k]) continue;
                        bl.s[k] = 1;
                        const double wx = d->gx * kCell + i * step, wy = d->gy * kCell + j * step;
                        for (int m = 0; m < 2; ++m) {
                            double mx, my;
                            X[m].inv(wx, wy, mx, my);
                            const int t = S[m].find_tile(mx, my);
                            if (t < 0) continue;
                            const auto& st = S[m].tiles[static_cast<std::size_t>(t)];
                            if (st.heights.size() != static_cast<std::size_t>(kDim * kDim)) continue;
                            bl.h[k] = sample_heights(st.heights, st.size, mx - st.ox, my - st.oy) + static_cast<float>(X[m].dz);
                            bl.s[k] = 2;
                            break;
                        }
                    }
            }
            // boundary of the known ground next to the gaps
            struct Edge {
                std::int64_t x, y;
                float h;
            };
            std::vector<Edge> bnd;
            std::int64_t unknown = 0;
            for (const Block& bl : blocks)
                for (std::int64_t i = 0; i < kB * kB; ++i) {
                    const auto k = static_cast<std::size_t>(i);
                    const std::int64_t x = bl.bx * kB + i % kB, y = bl.by * kB + i / kB;
                    if (bl.s[k] == 1) {
                        ++unknown;
                        continue;
                    }
                    if (bl.s[k] != 2) continue;
                    bool edge = false;
                    for (int dd = 0; dd < 4 && !edge; ++dd) {
                        const std::int64_t nx = x + kDx[dd], ny = y + kDy[dd];
                        if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
                        std::size_t q = 0;
                        const Block* o = cell_of(nx, ny, q);
                        edge = o && o->s[q] == 1;
                    }
                    if (edge) bnd.push_back({x, y, bl.h[k]});
                }
            if (unknown > 0) {
                const std::size_t cap = 4000;
                std::sort(bnd.begin(), bnd.end(), [](const Edge& a, const Edge& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
                const std::size_t stride = (std::max<std::size_t>)(1, bnd.size() / cap);
                std::vector<float> px, py, ph;
                for (std::size_t i = 0; i < bnd.size(); i += stride) {
                    px.push_back(static_cast<float>(bnd[i].x));
                    py.push_back(static_cast<float>(bnd[i].y));
                    ph.push_back(bnd[i].h);
                }
                std::int64_t done = 0;
                for (Block& bl : blocks)
                    for (std::int64_t c = 0; c < kB * kB; ++c) {
                        const auto k = static_cast<std::size_t>(c);
                        if (bl.s[k] != 1) continue;
                        const double x = static_cast<double>(bl.bx * kB + c % kB), y = static_cast<double>(bl.by * kB + c / kB);
                        double sw = 0.0, sh = 0.0;
                        for (std::size_t i = 0; i < px.size(); ++i) {
                            const double dx = px[i] - x, dy = py[i] - y;
                            const double d2 = dx * dx + dy * dy + 1e-3;
                            const double w = 1.0 / (d2 * std::sqrt(d2));
                            sw += w;
                            sh += w * ph[i];
                        }
                        bl.h[k] = sw > 0.0 ? static_cast<float>(sh / sw) : static_cast<float>(X[0].dz);
                        if ((++done % 20000) == 0) pr.frac = 0.58f + 0.12f * static_cast<float>(done) / static_cast<float>(unknown);
                    }
                rep(std::to_string(unknown) + " puntos de terreno nuevos fundidos entre los dos mapas");
            }
            for (auto* d : order) {
                std::vector<float> h(static_cast<std::size_t>(kDim * kDim));
                for (int j = 0; j < kDim; ++j)
                    for (int i = 0; i < kDim; ++i) {
                        const std::int64_t lx = static_cast<std::int64_t>(d->gx - gx0) * (kDim - 1) + i;
                        const std::int64_t ly = static_cast<std::int64_t>(d->gy - gy0) * (kDim - 1) + j;
                        std::size_t k = 0;
                        const Block* bl = cell_of(lx, ly, k);
                        h[static_cast<std::size_t>(j * kDim + i)] = bl->h[k];
                    }
                const fs::path tp = out / (L"tile_" + std::to_wstring(d->gx) + L"_" + std::to_wstring(d->gy) + L".map");
                if (!write_heights(tp, h)) return fail("no se pudo escribir el terreno de " + u8(tp.filename().wstring()));
            }
        }

        // ── 5. ground textures: one list, masks resampled ──
        pr.set_stage("Texturas del suelo", 0.70f);
        fs::create_directories(out / "texture" / "map", ec);
        copy_tree(plan.a_dir / "texture", out / "texture", {L"map"});
        std::vector<GroundTex> gt = groundtex_of(S[0].gcfg);
        std::vector<int> map_b;
        {
            const auto gb = groundtex_of(S[1].gcfg);
            auto local_of = [&](const fs::path& dir, const std::wstring& rel) -> fs::path {
                const auto r = trimw(rel);
                if (r.empty()) return {};
                std::error_code e2;
                const fs::path p = dir / r;
                return fs::is_regular_file(p, e2) ? p : fs::path{};
            };
            for (const auto& b : gb) {
                int found = -1;
                for (int i = 0; i < static_cast<int>(gt.size()) && found < 0; ++i) {
                    bool same = true;
                    for (int k = 0; k < 5 && same; ++k) same = lowerw(trimw(gt[i].v[k])) == lowerw(trimw(b.v[k]));
                    for (int k = 0; k < 2 && same; ++k) {
                        const auto pa = local_of(out, gt[i].v[k]), pb = local_of(plan.b_dir, b.v[k]);
                        if (!pa.empty() && !pb.empty()) same = same_bytes(pa, pb);
                        else same = pa.empty() == pb.empty();
                    }
                    if (same) found = i;
                }
                if (found >= 0) {
                    map_b.push_back(found);
                    continue;
                }
                GroundTex nb = b;
                for (int k = 0; k < 2; ++k) {
                    const auto src = local_of(plan.b_dir, b.v[k]);
                    if (src.empty()) continue;
                    std::wstring rel = trimw(b.v[k]);
                    const fs::path dst = out / rel;
                    if (fs::exists(dst, ec) && !same_bytes(src, dst)) {
                        rel = L"texture\\" + omsi::utf8_to_wide(safe_suffix(S[1].folder)) + L"\\" + src.filename().wstring();
                        nb.v[k] = rel;
                    }
                    if (!fs::exists(out / rel, ec)) {
                        fs::create_directories((out / rel).parent_path(), ec);
                        omsi::fsutil::link_or_copy(src, out / rel);
                    }
                }
                map_b.push_back(static_cast<int>(gt.size()));
                gt.push_back(nb);
            }
        }
        {
            std::int64_t written = 0;
            for (std::size_t ti = 0; ti < order.size(); ++ti) {
                const DestTile& d = *order[ti];
                std::map<int, std::vector<std::uint8_t>> layers;
                // quick reject: no source tile with masks (or a moved base layer) under this tile
                bool any = false;
                for (int m = 0; m < 2 && !any; ++m)
                    for (int c = 0; c < 9 && !any; ++c) {
                        double mx, my;
                        X[m].inv(d.gx * kCell + (c % 3) * kCell * 0.5, d.gy * kCell + (c / 3) * kCell * 0.5, mx, my);
                        const int t = S[m].find_tile(mx, my);
                        if (t < 0) continue;
                        any = !S[m].tiles[static_cast<std::size_t>(t)].masks.empty() || (m == 1 && !map_b.empty() && map_b[0] != 0);
                    }
                if (!any) continue;
                for (int v = 0; v < kMaskPx; ++v)
                    for (int u = 0; u < kMaskPx; ++u) {
                        const double lx = (u + 0.5) / kMaskPx * kCell, ly = kCell - (v + 0.5) / kMaskPx * kCell;
                        const double wx = d.gx * kCell + lx, wy = d.gy * kCell + ly;
                        for (int m = 0; m < 2; ++m) {
                            double mx, my;
                            X[m].inv(wx, wy, mx, my);
                            const int t = S[m].find_tile(mx, my);
                            if (t < 0) continue;
                            const auto& st = S[m].tiles[static_cast<std::size_t>(t)];
                            const double sx = mx - st.ox, sy = my - st.oy;
                            const std::size_t px = static_cast<std::size_t>(v) * kMaskPx + u;
                            if (m == 1 && !map_b.empty() && map_b[0] != 0) {
                                auto& a = layers[map_b[0]];
                                if (a.empty()) a.assign(kMaskPx * kMaskPx, 0);
                                a[px] = 255;
                            }
                            for (const auto& [li, mk] : st.masks) {
                                const int dl = m == 0 ? li : (li < static_cast<int>(map_b.size()) ? map_b[static_cast<std::size_t>(li)] : -1);
                                if (dl <= 0) continue;
                                const int su = std::clamp(static_cast<int>(sx / st.size * mk.w), 0, mk.w - 1);
                                const int sv = std::clamp(static_cast<int>((st.size - sy) / st.size * mk.h), 0, mk.h - 1);
                                const std::uint8_t val = mk.a[static_cast<std::size_t>(sv) * mk.w + su];
                                if (!val) continue;
                                auto& a = layers[dl];
                                if (a.empty()) a.assign(kMaskPx * kMaskPx, 0);
                                a[px] = (std::max)(a[px], val);
                            }
                            break; // the first map owns the ground where both overlap
                        }
                    }
                const std::wstring tf = L"tile_" + std::to_wstring(d.gx) + L"_" + std::to_wstring(d.gy) + L".map";
                for (const auto& [li, a] : layers) {
                    if (!write_mask(out / L"texture" / L"map" / (tf + L"." + std::to_wstring(li) + L".dds"), kMaskPx, kMaskPx, a))
                        return fail("no se pudo escribir una máscara de suelo");
                    ++written;
                }
                if ((ti % 8) == 0) pr.frac = 0.70f + 0.12f * static_cast<float>(ti) / static_cast<float>(order.size());
            }
            rep(std::to_string(gt.size()) + " capas de suelo, " + std::to_string(written) + " máscaras pintadas");
        }

        // ── 6. other files of the first map ──
        pr.set_stage("Copiando archivos del mapa", 0.82f);
        for (const auto& e : fs::directory_iterator(plan.a_dir, ec)) {
            const auto name = lowerw(e.path().filename().wstring());
            if (e.is_directory()) {
                if (name == L"texture" || name == L"ttdata" || name == L"chrono") continue;
                copy_tree(e.path(), out / e.path().filename(), {});
                continue;
            }
            if (name.rfind(L"tile_", 0) == 0 || name == L"global.cfg" || name == L"signalroutes.cfg" ||
                name.rfind(L"laststn", 0) == 0 || name.find(L".bak") != std::wstring::npos)
                continue;
            omsi::fsutil::link_or_copy(e.path(), out / e.path().filename());
        }
        if (fs::exists(plan.a_dir / "Chrono", ec))
            rep("Aviso: las carpetas Chrono no se copian (sus tiles cambiaron de nombre)");

        // ── 7. global.cfg ──
        pr.set_stage("global.cfg", 0.85f);
        {
            struct Entry {
                std::vector<std::wstring> f; // 12 values
            };
            auto entries_of = [&](int m) {
                std::vector<Entry> v;
                const auto& g = S[m].gcfg;
                for (std::size_t i = 0; i < g.size(); ++i) {
                    if (_wcsicmp(trimw(g[i]).c_str(), L"[entrypoints]") != 0) continue;
                    const int n = static_cast<int>(pi(g[i + 1]));
                    std::size_t k = i + 2;
                    for (int e = 0; e < n && k + 12 <= g.size(); ++e, k += 12) {
                        Entry en;
                        en.f.assign(g.begin() + static_cast<std::ptrdiff_t>(k), g.begin() + static_cast<std::ptrdiff_t>(k + 12));
                        v.push_back(en);
                    }
                    break;
                }
                return v;
            };
            const auto ents = map_entries(S[0].gcfg); // only for sizes
            (void)ents;
            std::vector<std::wstring> ep;
            int n_ep = 0, lost_ep = 0;
            for (int m = 0; m < 2; ++m) {
                const auto me = map_entries(S[m].gcfg);
                for (auto en : entries_of(m)) {
                    auto& f = en.f;
                    const int cat = static_cast<int>(pi(f[10]));
                    const SrcTile* stp = nullptr;
                    for (const auto& x : S[m].tiles)
                        if (x.map_index == cat) stp = &x;
                    if (!stp) {
                        ++lost_ep;
                        continue;
                    }
                    const auto& st = *stp;
                    double wx, wy;
                    X[m].fwd(st.ox + pd(f[3]), st.oy + pd(f[5]), wx, wy);
                    const auto cx = static_cast<std::int32_t>(std::floor(wx / kCell)), cy = static_cast<std::int32_t>(std::floor(wy / kCell));
                    const auto nid = rid(m, pi(f[1]));
                    int ti = -1, slot = static_cast<int>(pi(f[0]));
                    if (const auto it = obj_slot.find(nid); it != obj_slot.end()) {
                        ti = it->second.first;
                        slot = it->second.second;
                    } else if (const auto d = dest.find(key2(cx, cy)); d != dest.end()) {
                        ti = d->second.index;
                    }
                    if (ti < 0) {
                        ++lost_ep;
                        continue;
                    }
                    const DestTile& dt = *order[static_cast<std::size_t>(ti)];
                    f[0] = fmti(slot);
                    f[1] = fmti(nid);
                    f[2] = fmti(rid(m, pi(f[2])));
                    f[3] = fmtd(wx - dt.gx * kCell);
                    f[4] = fmtd(pd(f[4]) + X[m].dz);
                    f[5] = fmtd(wy - dt.gy * kCell);
                    if (X[m].rot != 0.0) {
                        const double hr = X[m].rot * kPi / 360.0, s = std::sin(hr), c = std::cos(hr);
                        const double qx = pd(f[6]), qy = pd(f[7]), qz = pd(f[8]), qw = pd(f[9]);
                        f[6] = fmtd(c * qx + s * qz);
                        f[7] = fmtd(c * qy + s * qw);
                        f[8] = fmtd(c * qz - s * qx);
                        f[9] = fmtd(c * qw - s * qy);
                    }
                    f[10] = fmti(ti);
                    for (auto& x : f) ep.push_back(x);
                    ++n_ep;
                }
            }
            WLines g;
            const auto& A = S[0].gcfg;
            bool gt_done = false;
            const std::wstring friendly = omsi::utf8_to_wide(plan.friendly.empty() ? plan.folder : plan.friendly);
            for (std::size_t i = 0; i < A.size();) {
                const auto t = trimw(A[i]);
                const auto lt = lowerw(t);
                auto skip_section = [&]() {
                    std::size_t j = i + 1;
                    while (j < A.size() && !is_tag(trimw(A[j]))) ++j;
                    i = j;
                };
                if (!is_tag(t)) {
                    g.push_back(A[i++]);
                    continue;
                }
                if (lt == L"[worldcoordinates]" || lt == L"[map]" || lt == L"[entrypoints]") {
                    skip_section();
                    continue;
                }
                if (lt == L"[groundtex]") {
                    if (!gt_done) {
                        for (const auto& x : gt) {
                            g.push_back(L"[groundtex]");
                            for (const auto& v : x.v) g.push_back(v);
                            g.push_back(L"");
                        }
                        gt_done = true;
                    }
                    skip_section();
                    continue;
                }
                if (lt == L"[name]" || lt == L"[friendlyname]") {
                    g.push_back(A[i]);
                    g.push_back(friendly);
                    g.push_back(L"");
                    skip_section();
                    continue;
                }
                if (lt == L"[description]") {
                    g.push_back(A[i]);
                    g.push_back(friendly);
                    g.push_back(L"");
                    g.push_back(L"Unión de " + cfg_value_after(S[0].gcfg, L"[friendlyname]") + L" y " +
                                cfg_value_after(S[1].gcfg, L"[friendlyname]") + L" (Feditor).");
                    std::size_t j = i + 1;
                    while (j < A.size() && _wcsicmp(trimw(A[j]).c_str(), L"[end]") != 0) ++j;
                    i = j; // [end] is copied next
                    continue;
                }
                if (lt == L"[nextidcode]") {
                    g.push_back(A[i]);
                    g.push_back(fmti(next_id));
                    g.push_back(L"");
                    skip_section();
                    continue;
                }
                if (lt == L"[mapcam]") {
                    std::vector<std::wstring> v;
                    std::size_t j = i + 1;
                    while (j < A.size() && !is_tag(trimw(A[j]))) v.push_back(A[j++]);
                    std::vector<std::size_t> nz;
                    for (std::size_t k = 0; k < v.size(); ++k)
                        if (!trimw(v[k]).empty()) nz.push_back(k);
                    if (nz.size() >= 5) {
                        const auto gx = static_cast<std::int32_t>(pi(v[nz[0]])), gy = static_cast<std::int32_t>(pi(v[nz[1]]));
                        for (const auto& st : S[0].tiles)
                            if (st.gx == gx && st.gy == gy) {
                                double wx, wy;
                                X[0].fwd(st.ox + pd(v[nz[2]]), st.oy + pd(v[nz[4]]), wx, wy);
                                const auto cx = static_cast<std::int32_t>(std::floor(wx / kCell)), cy = static_cast<std::int32_t>(std::floor(wy / kCell));
                                v[nz[0]] = fmti(cx);
                                v[nz[1]] = fmti(cy);
                                v[nz[2]] = fmtd(wx - cx * kCell);
                                v[nz[3]] = fmtd(pd(v[nz[3]]) + X[0].dz);
                                v[nz[4]] = fmtd(wy - cy * kCell);
                                break;
                            }
                    }
                    g.push_back(A[i]);
                    for (auto& x : v) g.push_back(x);
                    i = j;
                    continue;
                }
                g.push_back(A[i++]);
            }
            if (!gt_done)
                for (const auto& x : gt) {
                    g.push_back(L"[groundtex]");
                    for (const auto& v : x.v) g.push_back(v);
                    g.push_back(L"");
                }
            g.push_back(L"[entrypoints]");
            g.push_back(fmti(n_ep));
            for (auto& x : ep) g.push_back(x);
            g.push_back(L"");
            for (auto* d : order) {
                g.push_back(L"[map]");
                g.push_back(fmti(d->gx));
                g.push_back(fmti(d->gy));
                g.push_back(L"tile_" + std::to_wstring(d->gx) + L"_" + std::to_wstring(d->gy) + L".map");
                g.push_back(L"");
            }
            if (!write_wlines(out / "global.cfg", g, true)) return fail("no se pudo escribir global.cfg");
            rep(std::to_string(n_ep) + " puntos de inicio (entrypoints)" +
                (lost_ep ? ", " + std::to_string(lost_ep) + " sin tile omitidos" : std::string{}));
        }

        // ── 8. timetables: ids moved, tile caches reset, names kept apart ──
        pr.set_stage("Recorridos y horarios (TTData)", 0.90f);
        {
            tt::TimeTableData M;
            M.root = out / "TTData";
            M.map_version = 14;
            int moved_lines = 0, renamed = 0;
            for (int m = 0; m < 2; ++m) {
                tt::TimeTableData D;
                if (!tt::load_ttdata(S[m].dir / "TTData", D, 14)) continue;
                for (auto& b : D.busstops) {
                    b.object_id = rid(m, b.object_id);
                    b.tile_index = tile_index_of_id(b.object_id);
                }
                for (auto& l : D.stn_links) {
                    l.from_id = rid(m, l.from_id);
                    l.to_id = rid(m, l.to_id);
                    for (auto& e : l.entries) {
                        e.id = rid(m, e.id);
                        e.tile_index = tile_index_of_id(e.id);
                    }
                }
                for (auto& t : D.tracks)
                    for (auto& e : t.entries) {
                        e.id = rid(m, e.id);
                        e.tile_index = tile_index_of_id(e.id);
                        e.internal_path_no = -1;
                    }
                for (auto& t : D.trips)
                    for (auto& s : t.stations) {
                        s.object_id = rid(m, s.object_id);
                        if (!s.typ2) s.tile_index = tile_index_of_id(s.object_id);
                    }
                // B names that already exist in A get the B folder as suffix (trips / lines refer to them by name)
                if (m == 1) {
                    const std::string suf = "_" + safe_suffix(S[1].folder);
                    auto taken = [&](const auto& list, const std::string& n) {
                        for (const auto& x : list)
                            if (ieq(x.name, n)) return true;
                        return false;
                    };
                    for (auto& t : D.tracks)
                        if (taken(M.tracks, t.name)) {
                            const std::string nn = t.name + suf;
                            for (auto& p : D.trips)
                                if (ieq(p.track_name, t.name)) p.track_name = nn;
                            t.name = nn;
                            ++renamed;
                        }
                    for (auto& p : D.trips)
                        if (taken(M.trips, p.name)) {
                            const std::string nn = p.name + suf;
                            for (auto& l : D.lines)
                                for (auto& tour : l.tours)
                                    for (auto& tt : tour.trips)
                                        if (ieq(tt.trip_name, p.name)) tt.trip_name = nn;
                            p.name = nn;
                            ++renamed;
                        }
                    for (auto& l : D.lines)
                        if (taken(M.lines, l.name)) {
                            l.name += suf;
                            ++renamed;
                        }
                }
                moved_lines += static_cast<int>(D.lines.size());
                for (auto& t : D.tracks) { t.path = M.root / tt::ttdata_file(t.name, ".ttr"); M.tracks.push_back(std::move(t)); }
                for (auto& t : D.trips) { t.path = M.root / tt::ttdata_file(t.name, ".ttp"); M.trips.push_back(std::move(t)); }
                for (auto& l : D.lines) { l.path = M.root / tt::ttdata_file(l.name, ".ttl"); M.lines.push_back(std::move(l)); }
                for (auto& b : D.busstops) M.busstops.push_back(std::move(b));
                for (auto& l : D.stn_links) M.stn_links.push_back(std::move(l));
            }
            if (!M.tracks.empty()) { // each entry's number in its (new) tile
                std::vector<fs::path> tile_files;
                for (const auto* d : order) tile_files.push_back(out / (L"tile_" + std::to_wstring(d->gx) + L"_" + std::to_wstring(d->gy) + L".map"));
                const auto first = tt::first_path_numbers(plan.omsi_root, tile_files);
                for (auto& t : M.tracks)
                    for (auto& e : t.entries)
                        if (const auto it = first.find(e.id); it != first.end()) e.internal_path_no = it->second + e.path_index;
            }
            if (!tt::save_ttdata(M)) rep("Aviso: no se pudo escribir todo TTData");
            rep(std::to_string(moved_lines) + " líneas, " + std::to_string(M.tracks.size()) + " recorridos, " +
                std::to_string(M.trips.size()) + " viajes y " + std::to_string(M.busstops.size()) + " paradas" +
                (renamed ? " (" + std::to_string(renamed) + " renombrados para no chocar)" : std::string{}));
        }

        // ── 9. signal routes ──
        pr.set_stage("Rutas de señales", 0.96f);
        {
            WLines outl;
            bool any = false, utf16 = false;
            for (int m = 0; m < 2; ++m) {
                WLines l;
                bool u = false;
                if (!read_wlines(S[m].dir / "signalroutes.cfg", l, &u)) continue;
                if (m == 0) utf16 = u;
                std::wstring cur;
                int val = 0;
                bool started = false;
                for (auto& raw : l) {
                    const auto t = trimw(raw);
                    if (is_tag(t)) {
                        cur = lowerw(t);
                        val = 0;
                        if (cur == L"[signalroute]") started = true;
                        if (started || m == 0) outl.push_back(raw);
                        continue;
                    }
                    if (!started) {
                        if (m == 0) outl.push_back(raw);
                        continue;
                    }
                    if (!t.empty() && !(t.size() > 1 && t.back() == L':')) {
                        const bool id_line = ((cur == L"[signal]" || cur == L"[distsignal]" || cur == L"[nextsignal]") && val == 0) ||
                                             (cur == L"[entry]" && val == 0);
                        if (id_line) raw = fmti(rid(m, pi(t)));
                        else if (cur == L"[entry]" && (val == 2 || val == 3)) raw = L"-1";
                        ++val;
                    }
                    outl.push_back(raw);
                    any = true;
                }
            }
            if (any) write_wlines(out / "signalroutes.cfg", outl, utf16);
        }

        rep("Listo: maps\\" + plan.folder);
        std::lock_guard lk(pr.mu);
        pr.global_cfg = out / "global.cfg";
        pr.ok = true;
        pr.frac = 1.f;
        pr.stage = "Listo";
        pr.done = true;
    } catch (const std::exception& e) {
        fail(std::string("error: ") + e.what());
    } catch (...) {
        fail("error inesperado");
    }
}

} // namespace omsi::map::merge
