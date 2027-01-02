#include "omsi/map_restore_points.hpp"

#include "omsi/logger.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace omsi::map {

namespace fs = std::filesystem;

namespace {

std::string u8(const fs::path& p) {
    const auto s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

fs::path from_u8(const std::string& s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string lower_ascii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

struct Entry {
    std::string rel;  // generic UTF-8 path relative to the live map
    std::string hash; // object id, "-" = file absent
};
using Manifest = std::map<std::string, Entry>; // lower-case rel -> entry

struct PointFile {
    RestorePoint info;
    Manifest entries;
};

// FNV-1a 64 + size: enough to tell versions of the same few files apart.
bool hash_file(const fs::path& p, std::string& out) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    std::uint64_t h = 1469598103934665603ull;
    std::uint64_t size = 0;
    std::vector<char> buf(1 << 20);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = static_cast<std::size_t>(in.gcount());
        for (std::size_t i = 0; i < n; ++i) {
            h ^= static_cast<unsigned char>(buf[i]);
            h *= 1099511628211ull;
        }
        size += n;
    }
    char tmp[48];
    std::snprintf(tmp, sizeof(tmp), "%016llx-%llx", static_cast<unsigned long long>(h),
                  static_cast<unsigned long long>(size));
    out = tmp;
    return true;
}

bool copy_plain(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
#ifdef _WIN32
    SetFileAttributesW(dst.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(dst.wstring().c_str()); // never write through a hard link
    return CopyFileW(src.wstring().c_str(), dst.wstring().c_str(), FALSE) != 0;
#else
    fs::remove(dst, ec);
    return fs::copy_file(src, dst, ec);
#endif
}

fs::path objects_dir(const fs::path& store) { return store / "objects"; }
fs::path points_dir(const fs::path& store) { return store / "points"; }
fs::path baseline_path(const fs::path& store) { return store / "baseline.txt"; }

// Store the file's bytes once (by content). Returns the object id, "-" when the file does not exist.
std::string store_object(const fs::path& store, const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return "-";
    std::string h;
    if (!hash_file(file, h)) return "";
    const auto obj = objects_dir(store) / (h + ".bin");
    if (!fs::exists(obj, ec) && !copy_plain(file, obj)) {
        log::warn("restore: object copy failed " + u8(file));
        return "";
    }
    return h;
}

bool read_entries(std::istream& in, Manifest& out, RestorePoint* info) {
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (!info) continue;
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const auto k = line.substr(1, eq - 1);
            const auto v = line.substr(eq + 1);
            if (k == "time") {
                try {
                    info->time = std::stoll(v);
                } catch (...) {
                }
            } else if (k == "label") {
                info->label = v;
            } else if (k == "key") {
                info->key = (v == "1");
            }
            continue;
        }
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        Entry e{line.substr(0, tab), line.substr(tab + 1)};
        out[lower_ascii(e.rel)] = std::move(e);
    }
    return true;
}

Manifest load_baseline(const fs::path& store) {
    Manifest m;
    std::ifstream in(baseline_path(store), std::ios::binary);
    if (in) read_entries(in, m, nullptr);
    return m;
}

bool load_point(const fs::path& store, const std::string& id, PointFile& out) {
    std::ifstream in(points_dir(store) / (id + ".txt"), std::ios::binary);
    if (!in) return false;
    out.info = {};
    out.info.id = id;
    out.entries.clear();
    read_entries(in, out.entries, &out.info);
    out.info.files = out.entries.size();
    return true;
}

std::vector<PointFile> load_all_points(const fs::path& store) {
    std::vector<PointFile> pts;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(points_dir(store), ec)) {
        if (ec) break;
        if (!e.is_regular_file(ec) || e.path().extension() != ".txt") continue;
        PointFile p;
        if (load_point(store, u8(e.path().stem()), p)) pts.push_back(std::move(p));
    }
    std::sort(pts.begin(), pts.end(), [](const PointFile& a, const PointFile& b) {
        if (a.info.time != b.info.time) return a.info.time > b.info.time;
        return a.info.id > b.info.id;
    });
    return pts;
}

std::string clean_label(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

std::string new_point_id(const fs::path& store, std::int64_t now) {
    const std::time_t t = static_cast<std::time_t>(now);
    std::tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char base[32];
    std::snprintf(base, sizeof(base), "%04d%02d%02d-%02d%02d%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
                  lt.tm_hour, lt.tm_min, lt.tm_sec);
    std::string id = base;
    std::error_code ec;
    for (int n = 2; fs::exists(points_dir(store) / (id + ".txt"), ec); ++n) id = std::string(base) + "-" + std::to_string(n);
    return id;
}

void collect_garbage(const fs::path& store) {
    std::set<std::string> used;
    for (const auto& [k, e] : load_baseline(store)) used.insert(e.hash);
    for (const auto& p : load_all_points(store))
        for (const auto& [k, e] : p.entries) used.insert(e.hash);
    std::error_code ec;
    std::vector<fs::path> drop;
    for (const auto& e : fs::directory_iterator(objects_dir(store), ec)) {
        if (ec) break;
        if (!used.count(u8(e.path().stem()))) drop.push_back(e.path());
    }
    for (const auto& p : drop) fs::remove(p, ec);
}

void prune_auto_points(const fs::path& store) {
    std::size_t autos = 0;
    std::error_code ec;
    for (const auto& p : load_all_points(store)) {
        if (p.info.key) continue;
        if (++autos > kMaxAutoPoints) fs::remove(points_dir(store) / (p.info.id + ".txt"), ec);
    }
}

} // namespace

fs::path feditor_data_dir(const fs::path& omsi_root) {
    const auto dir = omsi_root / ".feditor";
#ifdef _WIN32
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        fs::create_directories(dir, ec);
        SetFileAttributesW(dir.wstring().c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_DIRECTORY);
    }
#endif
    return dir;
}

fs::path restore_store_dir(const fs::path& live_map_dir) {
    // maps/<Name> -> <OMSI>/.feditor/restore/<Name>
    const auto omsi_root = live_map_dir.parent_path().parent_path();
    return feditor_data_dir(omsi_root) / "restore" / live_map_dir.filename();
}

bool restore_track_before_write(const fs::path& live_map_dir, const fs::path& rel) {
    if (live_map_dir.empty() || rel.empty()) return false;
    const auto store = restore_store_dir(live_map_dir);
    auto base = load_baseline(store);
    const std::string rel_s = u8(rel);
    if (base.count(lower_ascii(rel_s))) return true;
    const std::string h = store_object(store, live_map_dir / rel);
    if (h.empty()) return false;
    std::error_code ec;
    fs::create_directories(store, ec);
    std::ofstream out(baseline_path(store), std::ios::binary | std::ios::app);
    if (!out) return false;
    out << rel_s << '\t' << h << "\n";
    return true;
}

fs::path restore_baseline_file(const fs::path& live_map_dir, const fs::path& rel) {
    if (live_map_dir.empty() || rel.empty()) return {};
    const auto store = restore_store_dir(live_map_dir);
    const auto base = load_baseline(store);
    const auto it = base.find(lower_ascii(u8(rel)));
    if (it == base.end() || it->second.hash.size() < 2) return {};
    const auto f = objects_dir(store) / (it->second.hash + ".bin");
    std::error_code ec;
    return fs::exists(f, ec) ? f : fs::path{};
}

bool restore_put_baseline(const fs::path& live_map_dir, const fs::path& rel, const fs::path& file) {
    if (live_map_dir.empty() || rel.empty()) return false;
    const auto store = restore_store_dir(live_map_dir);
    if (load_baseline(store).count(lower_ascii(u8(rel)))) return false;
    std::error_code ec;
    fs::create_directories(objects_dir(store), ec);
    const std::string h = store_object(store, file);
    if (h.size() < 2) return false;
    std::ofstream out(baseline_path(store), std::ios::binary | std::ios::app);
    out << u8(rel) << '\t' << h << "\n";
    return static_cast<bool>(out);
}

std::string restore_create_point(const fs::path& live_map_dir, const std::string& label, bool key) {
    if (live_map_dir.empty()) return {};
    const auto store = restore_store_dir(live_map_dir);
    const auto base = load_baseline(store);
    std::error_code ec;
    fs::create_directories(points_dir(store), ec);
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const auto id = new_point_id(store, now);
    std::ostringstream body;
    body << "#time=" << now << "\n#label=" << clean_label(label) << "\n#key=" << (key ? 1 : 0) << "\n";
    for (const auto& [k, e] : base) {
        const std::string h = store_object(store, live_map_dir / from_u8(e.rel));
        if (h.empty()) return {};
        body << e.rel << '\t' << h << "\n";
    }
    {
        std::ofstream out(points_dir(store) / (id + ".txt"), std::ios::binary | std::ios::trunc);
        if (!out) return {};
        out << body.str();
    }
    prune_auto_points(store);
    collect_garbage(store);
    log::info("restore point " + id + " \"" + label + "\" files=" + std::to_string(base.size()) +
              (key ? " [clave]" : ""));
    return id;
}

std::vector<RestorePoint> restore_list_points(const fs::path& live_map_dir) {
    std::vector<RestorePoint> out;
    if (live_map_dir.empty()) return out;
    const auto store = restore_store_dir(live_map_dir);
    for (auto& p : load_all_points(store)) out.push_back(p.info);
    const auto base = load_baseline(store);
    if (!base.empty()) {
        RestorePoint b;
        b.id = kBaselinePointId;
        b.label = "Mapa original (antes de Feditor)";
        b.key = true;
        b.files = base.size();
        std::error_code ec;
        const auto wt = fs::last_write_time(baseline_path(store), ec);
        if (!ec) {
#ifdef _WIN32
            const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(wt);
#else // (the NDK's library has no clock_cast)
            const auto sys = std::chrono::file_clock::to_sys(wt);
#endif
            b.time = std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
        }
        out.push_back(b);
    }
    return out;
}

bool restore_apply_point(const fs::path& live_map_dir, const std::string& id, std::size_t* changed_out,
                         std::string* error_out) {
    if (changed_out) *changed_out = 0;
    const auto store = restore_store_dir(live_map_dir);
    const auto base = load_baseline(store);
    Manifest target;
    if (id == kBaselinePointId) {
        target = base;
    } else {
        PointFile p;
        if (!load_point(store, id, p)) {
            if (error_out) *error_out = "punto no encontrado";
            return false;
        }
        target = std::move(p.entries);
    }
    // the state being left behind becomes a point of its own: restoring is undoable
    if (restore_create_point(live_map_dir, "Antes de restaurar", false).empty()) {
        if (error_out) *error_out = "no se pudo guardar el estado actual";
        return false;
    }
    std::size_t changed = 0;
    bool ok = true;
    for (const auto& [k, b] : base) {
        const auto it = target.find(k);
        const std::string want = it != target.end() ? it->second.hash : b.hash; // tracked later: was the baseline
        const auto live = live_map_dir / from_u8(b.rel);
        std::error_code ec;
        const bool exists = fs::is_regular_file(live, ec);
        if (want == "-") {
            if (exists) {
#ifdef _WIN32
                SetFileAttributesW(live.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
#endif
                fs::remove(live, ec);
                ++changed;
            }
            continue;
        }
        std::string have;
        if (exists && hash_file(live, have) && have == want) continue;
        const auto obj = objects_dir(store) / (want + ".bin");
        if (!fs::exists(obj, ec) || !copy_plain(obj, live)) {
            log::warn("restore: missing object for " + b.rel);
            ok = false;
            continue;
        }
        ++changed;
    }
    if (changed_out) *changed_out = changed;
    if (!ok && error_out) *error_out = "faltan archivos en el almacen de puntos";
    log::info("restore apply " + id + " changed=" + std::to_string(changed) + (ok ? "" : " (incomplete)"));
    return ok;
}

bool restore_delete_point(const fs::path& live_map_dir, const std::string& id) {
    if (id.empty() || id == kBaselinePointId) return false;
    const auto store = restore_store_dir(live_map_dir);
    std::error_code ec;
    const bool ok = fs::remove(points_dir(store) / (id + ".txt"), ec);
    collect_garbage(store);
    return ok;
}

std::uint64_t restore_store_bytes(const fs::path& live_map_dir) {
    std::uint64_t total = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(objects_dir(restore_store_dir(live_map_dir)), ec)) {
        if (ec) break;
        total += e.file_size(ec);
    }
    return total;
}

} // namespace omsi::map
