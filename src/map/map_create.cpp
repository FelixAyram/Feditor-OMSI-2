#include "omsi/path_utf8.hpp"
#include "omsi/utf8_win32.hpp"
#include "omsi/map_create.hpp"
#include "omsi/map_elsewhere.hpp"

#include "omsi/logger.hpp"
#include "omsi/editor_map_workspace.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace omsi::map {

namespace fs = std::filesystem;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kEarthR = 6378137.0;
constexpr int kZoom = 16; // OMSI [worldcoordinates] grid == Web Mercator z16 (see latlon_from_world_grid)

fs::path from_u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

// numbers in text order: "-34.60" "58" "22.5" ...
std::vector<double> numbers_in(const std::string& s) {
    std::vector<double> out;
    for (std::size_t i = 0; i < s.size();) {
        const bool sign = (s[i] == '-' || s[i] == '+') && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]));
        if (sign || std::isdigit(static_cast<unsigned char>(s[i]))) {
            char* end = nullptr;
            const double v = std::strtod(s.c_str() + i, &end);
            const std::size_t used = static_cast<std::size_t>(end - (s.c_str() + i));
            if (used == 0) {
                ++i;
                continue;
            }
            out.push_back(v);
            i += used;
        } else {
            ++i;
        }
    }
    return out;
}

bool in_range(double lat, double lon) {
    return std::isfinite(lat) && std::isfinite(lon) && lat >= -85.05 && lat <= 85.05 && lon >= -180.0 && lon <= 180.0;
}

// one DMS coordinate: up to three numbers + optional hemisphere letter
bool dms_value(const std::string& part, double& out, char& hemi) {
    hemi = 0;
    for (char c : part) {
        const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (u == 'N' || u == 'S' || u == 'E' || u == 'W' || u == 'O') hemi = u;
    }
    const auto n = numbers_in(part);
    if (n.empty()) return false;
    const bool neg = n[0] < 0;
    double v = std::fabs(n[0]);
    if (n.size() > 1) v += std::fabs(n[1]) / 60.0;
    if (n.size() > 2) v += std::fabs(n[2]) / 3600.0;
    if (neg || hemi == 'S' || hemi == 'W' || hemi == 'O') v = -v;
    out = v;
    return true;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\t')) s.pop_back();
    std::size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) ++a;
    return s.substr(a);
}

bool read_text_file(const fs::path& p, std::string& text, bool& utf16) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    utf16 = raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF && static_cast<unsigned char>(raw[1]) == 0xFE;
    if (!utf16) {
        text = raw;
#ifdef _WIN32
        // ANSI (Windows-1252) names would show as garbage in the UI: turn them into UTF-8
        if (!raw.empty() && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(), static_cast<int>(raw.size()),
                                                nullptr, 0) == 0) {
            const int wn = MultiByteToWideChar(omsi::text_page(), 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
            std::wstring w(static_cast<std::size_t>(wn), L'\0');
            MultiByteToWideChar(omsi::text_page(), 0, raw.data(), static_cast<int>(raw.size()), w.data(), wn);
            const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), wn, nullptr, 0, nullptr, nullptr);
            text.assign(static_cast<std::size_t>(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, w.data(), wn, text.data(), n, nullptr, nullptr);
        }
#endif
        return true;
    }
#ifdef _WIN32
    const auto* w = reinterpret_cast<const wchar_t*>(raw.data() + 2);
    const int wn = static_cast<int>((raw.size() - 2) / 2);
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, wn, nullptr, 0, nullptr, nullptr);
    text.assign(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, wn, text.data(), n, nullptr, nullptr);
    return true;
#else // (Android: wchar_t has four bytes there)
    text.clear();
    for (std::size_t i = 2; i + 1 < raw.size(); i += 2) {
        const auto unit = [&raw](std::size_t at) { return static_cast<std::uint32_t>(static_cast<unsigned char>(raw[at]) | static_cast<unsigned char>(raw[at + 1]) << 8); };
        std::uint32_t c = unit(i);
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < raw.size()) c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 2) - 0xDC00), i += 2;
        if (c < 0x80) text += static_cast<char>(c);
        else if (c < 0x800) text += static_cast<char>(0xC0 | c >> 6), text += static_cast<char>(0x80 | (c & 63));
        else if (c < 0x10000) text += static_cast<char>(0xE0 | c >> 12), text += static_cast<char>(0x80 | (c >> 6 & 63)), text += static_cast<char>(0x80 | (c & 63));
        else text += static_cast<char>(0xF0 | c >> 18), text += static_cast<char>(0x80 | (c >> 12 & 63)), text += static_cast<char>(0x80 | (c >> 6 & 63)), text += static_cast<char>(0x80 | (c & 63));
    }
    return true;
#endif
}

bool write_text_file(const fs::path& p, const std::string& text_utf8) {
    bool ascii = true;
    for (unsigned char c : text_utf8)
        if (c >= 0x80) ascii = false;
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    if (ascii) {
        out << text_utf8;
        return static_cast<bool>(out);
    }
#ifdef _WIN32
    // OMSI reads UTF-16 LE global.cfg: keeps accents in the map name
    const int n = MultiByteToWideChar(CP_UTF8, 0, text_utf8.data(), static_cast<int>(text_utf8.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text_utf8.data(), static_cast<int>(text_utf8.size()), w.data(), n);
    out.put(static_cast<char>(0xFF));
    out.put(static_cast<char>(0xFE));
    out.write(reinterpret_cast<const char*>(w.data()), static_cast<std::streamsize>(w.size() * 2));
#else
    out << text_utf8;
#endif
    return static_cast<bool>(out);
}

} // namespace

bool parse_lat_lon(const std::string& text_in, double& lat, double& lon) {
    std::string text = trim(text_in);
    if (text.empty()) return false;
    // Google Maps link: .../@lat,lon,17z  or ?q=lat,lon / ll=lat,lon
    for (const char* key : {"@", "q=", "ll=", "query="}) {
        const auto at = text.find(key);
        if (at == std::string::npos) continue;
        const auto n = numbers_in(text.substr(at + std::string(key).size()));
        if (n.size() >= 2 && in_range(n[0], n[1])) {
            lat = n[0];
            lon = n[1];
            return true;
        }
    }
    // degrees / minutes / seconds, or decimal with hemisphere letters
    const bool has_deg = text.find("\xC2\xB0") != std::string::npos || text.find("\xC2\xBA") != std::string::npos ||
                         text.find('\'') != std::string::npos || text.find('"') != std::string::npos;
    std::size_t split = std::string::npos;
    for (std::size_t i = 1; i < text.size(); ++i) {
        const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
        if ((u == 'N' || u == 'S') && std::isdigit(static_cast<unsigned char>(text[i - 1])) == 0 &&
            text.find_first_of("0123456789") < i) {
            split = i + 1;
            break;
        }
    }
    if (has_deg || split != std::string::npos) {
        std::string a, b;
        if (split != std::string::npos) {
            a = text.substr(0, split);
            b = text.substr(split);
        } else if (const auto comma = text.find(','); comma != std::string::npos) {
            a = text.substr(0, comma);
            b = text.substr(comma + 1);
        }
        double va = 0, vb = 0;
        char ha = 0, hb = 0;
        if (!a.empty() && dms_value(a, va, ha) && dms_value(b, vb, hb)) {
            // the hemisphere letters say which one is the latitude
            if (ha == 'E' || ha == 'W' || ha == 'O' || hb == 'N' || hb == 'S') std::swap(va, vb);
            if (in_range(va, vb)) {
                lat = va;
                lon = vb;
                return true;
            }
        }
    }
    const auto n = numbers_in(text);
    if (n.size() >= 2 && in_range(n[0], n[1])) {
        lat = n[0];
        lon = n[1];
        return true;
    }
    return false;
}

WorldTilePos world_tile_from_lat_lon(double lat, double lon) {
    WorldTilePos p{};
    const double n = static_cast<double>(1 << kZoom);
    const double xt = (lon + 180.0) / 360.0 * n;
    const double lat_r = lat * kPi / 180.0;
    const double yt = (1.0 - std::asinh(std::tan(lat_r)) / kPi) / 2.0 * n;
    const double tx = std::floor(xt);
    const double ty = std::floor(yt);
    p.url_x = static_cast<int>(tx);
    p.url_y = static_cast<int>(ty);
    p.grid_x = static_cast<std::int32_t>(p.url_x - 32768);
    p.grid_y = static_cast<std::int32_t>(32767 - p.url_y);
    const auto lat_at = [&](double tile_y) { return std::atan(std::sinh(kPi * (1.0 - 2.0 * tile_y / n))) * 180.0 / kPi; };
    const double north = lat_at(ty), south = lat_at(ty + 1.0);
    const double west = tx / n * 360.0 - 180.0, east = (tx + 1.0) / n * 360.0 - 180.0;
    p.center_lat = (north + south) * 0.5;
    p.center_lon = (west + east) * 0.5;
    p.tile_size_m = 2.0 * kPi * kEarthR / n * std::cos(p.center_lat * kPi / 180.0);
    p.local_x = (xt - tx) * p.tile_size_m;
    p.local_y = (1.0 - (yt - ty)) * p.tile_size_m;
    return p;
}

fs::path omsi_new_map_template(const fs::path& omsi_root) { return omsi_root / "template" / "NewMap"; }

static std::string bad_folder_name(const fs::path& maps, const std::string& folder) {
    const auto f = trim(folder);
    if (f.empty()) return "Poné un nombre para la carpeta del mapa";
    if (f.find_first_of("\\/:*?\"<>|") != std::string::npos) return "El nombre no puede tener \\ / : * ? \" < > |";
    if (f.back() == '.' || f.back() == ' ') return "El nombre no puede terminar en punto o espacio";
    std::error_code ec;
    if (fs::exists(maps / from_u8(f), ec)) return "Ya existe un mapa con ese nombre de carpeta";
    return {};
}
std::string invalid_map_folder_reason(const fs::path& omsi_root, const std::string& folder) { return bad_folder_name(omsi_root / "maps", folder); }

fs::path create_map_from_template(const fs::path& omsi_root, const NewMapOptions& opt, std::string* error_out) {
    fs::path linked; // the map, when it is on another disk: nothing half made stays there
    auto fail = [&](const std::string& e) {
        if (error_out) *error_out = e;
        log::warn("new map: " + e);
        std::error_code e2;
        if (!linked.empty()) (void)elsewhere::remove_tree(omsi_root, linked, e2);
        return fs::path{};
    };
    const auto tmpl = omsi_new_map_template(omsi_root);
    std::error_code ec;
    if (!fs::exists(tmpl / "global.cfg", ec)) return fail("No encontré la plantilla de OMSI (template\\NewMap)");
    const auto maps = opt.into.empty() ? omsi_root / "maps" : opt.into;
    if (const auto why = bad_folder_name(maps, opt.folder); !why.empty()) return fail(why);
    const auto dest = maps / from_u8(trim(opt.folder));
    fs::create_directories(maps, ec);
    if (std::string why; opt.into.empty() && !opt.here && !elsewhere::prepare(omsi_root, dest, why)) return fail(why);
    if (elsewhere::is_link(dest)) linked = dest;
    fs::copy(tmpl, dest, fs::copy_options::recursive, ec);
    if (ec) return fail("No se pudo copiar la plantilla: " + ec.message());

    std::int32_t gx = 0, gy = 0;
    if (opt.world_coordinates) {
        const auto t = world_tile_from_lat_lon(opt.lat, opt.lon);
        gx = t.grid_x;
        gy = t.grid_y;
    }
    const std::string tile_name = "tile_" + std::to_string(gx) + "_" + std::to_string(gy) + ".map";
    if (gx != 0 || gy != 0) {
        for (const char* suffix : {"", ".terrain", ".LM.bmp"}) {
            const auto from = dest / (std::string("tile_0_0.map") + suffix);
            if (fs::exists(from, ec)) fs::rename(from, dest / (tile_name + suffix), ec);
        }
    }

    std::string text;
    bool utf16 = false;
    const auto cfg = dest / "global.cfg";
    if (!read_text_file(cfg, text, utf16)) return fail("No se pudo leer global.cfg de la plantilla");
    std::vector<std::string> lines;
    {
        std::istringstream in(text);
        std::string l;
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
        }
    }
    const std::string friendly = trim(opt.friendly).empty() ? trim(opt.folder) : trim(opt.friendly);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto tag = trim(lines[i]);
        out.push_back(lines[i]);
        if ((tag == "[name]" || tag == "[friendlyname]") && i + 1 < lines.size()) {
            out.push_back(friendly);
            ++i;
        } else if (tag == "[description]") {
            std::size_t j = i + 1;
            while (j < lines.size() && trim(lines[j]) != "[end]") ++j;
            if (!trim(opt.description).empty()) {
                std::istringstream d(opt.description);
                std::string dl;
                while (std::getline(d, dl)) out.push_back(trim(dl));
            } else {
                for (std::size_t k = i + 1; k < j; ++k) out.push_back(lines[k]);
            }
            i = j - 1; // [end] is copied by the next round
        } else if (tag == "[map]" && i + 3 < lines.size()) {
            out.push_back(std::to_string(gx));
            out.push_back(std::to_string(gy));
            out.push_back(tile_name);
            i += 3;
        }
    }
    // OMSI takes a map without a version for one of an old release: it loads every tile at once and leaves out half of
    // what the timetables say
    if (std::find(out.begin(), out.end(), "[version]") == out.end()) {
        out.emplace_back("");
        out.emplace_back("[version]");
        out.emplace_back("14");
        out.emplace_back("");
    }
    if (opt.world_coordinates) {
        out.emplace_back("");
        out.emplace_back("[worldcoordinates]");
        out.emplace_back("");
    }
    std::string joined;
    for (const auto& l : out) joined += l + "\r\n";
    if (!write_text_file(cfg, joined)) return fail("No se pudo escribir global.cfg");
    (void)ensure_global_cfg_utf16(dest); // the template's tile is UTF-16: OMSI wants global.cfg the same
    log::info("new map from OMSI template: " + omsi::path_utf8(cfg) + (opt.world_coordinates ? " [worldcoordinates] " : " ") +
              tile_name);
    return cfg;
}

std::vector<MapSummary> list_omsi_maps(const fs::path& omsi_root, const bool with_missing) {
    std::vector<MapSummary> out;
    std::error_code ec;
    elsewhere::recover(omsi_root);
    for (const auto& e : fs::directory_iterator(omsi_root / "maps", ec)) {
        if (ec) break;
        const auto real = elsewhere::target_of(e.path());
        const bool there = fs::is_directory(fs::status(e.path(), ec));
        if (!there && !(real && with_missing)) continue;
        const auto u = e.path().filename().u8string();
        const std::string folder(u.begin(), u.end());
        std::string low = folder;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto ends = [&](const std::string& suf) {
            return low.size() >= suf.size() && low.compare(low.size() - suf.size(), suf.size(), suf) == 0;
        };
        if (low == "aerials" || ends("_actual") || ends("_original") || ends(" cambios")) continue;
        const auto cfg = e.path() / "global.cfg";
        if (there && !fs::exists(cfg, ec)) continue;
        MapSummary m;
        if (real) m.real = *real;
        m.missing = !there;
        m.dir = e.path();
        m.folder = folder;
        std::string text;
        bool utf16 = false;
        if (read_text_file(cfg, text, utf16)) {
            std::istringstream in(text);
            std::string l, want, name, friendly;
            bool in_map = false;
            int map_line = 0;
            while (std::getline(in, l)) {
                const auto t = trim(l);
                if (!want.empty()) {
                    if (want == "[name]" && name.empty()) name = t;
                    if (want == "[friendlyname]" && friendly.empty()) friendly = t;
                    want.clear();
                    continue;
                }
                if (t == "[name]" || t == "[friendlyname]") want = t;
                if (t == "[worldcoordinates]") m.world_coordinates = true;
                if (t == "[map]") {
                    in_map = true;
                    map_line = 0;
                    ++m.tiles;
                    continue;
                }
                if (in_map && ++map_line >= 3) in_map = false;
            }
            m.friendly = !friendly.empty() ? friendly : (!name.empty() ? name : folder);
        } else {
            m.friendly = folder;
        }
        for (const char* pic : {"picture.jpg", "picture.png", "picture.bmp"})
            if (fs::exists(e.path() / pic, ec)) {
                m.picture = e.path() / pic;
                break;
            }
        out.push_back(std::move(m));
    }
    std::sort(out.begin(), out.end(), [](const MapSummary& a, const MapSummary& b) {
        return _stricmp(a.friendly.c_str(), b.friendly.c_str()) < 0;
    });
    return out;
}

} // namespace omsi::map
