#include "omsi/vfs_overlay.hpp"
#include "omsi/sco_types.hpp"

#include <atomic>
#include "omsi/path_utf8.hpp"

#include "omsi/cfg_document.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/logger.hpp"
#include "omsi/utf8_win32.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <execution>
#include "omsi/quiet_parallel.hpp"
#include <cstdint>
#include <cstring>
#include <cctype>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace omsi::sco {
namespace {

float parse_f(const std::string& s, float fallback) {
    try {
        return std::stof(s);
    } catch (...) {
        return fallback;
    }
}

int parse_i(const std::string& s, int fallback) {
    try {
        return std::stoi(s);
    } catch (...) {
        return fallback;
    }
}

std::string texture_key(std::string_view name) {
    std::string out(name);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(std::string_view s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(a, b - a + 1));
}

bool ieq(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

} // namespace

namespace {
std::mutex g_sco_mu;
std::unordered_map<std::string, std::unique_ptr<SceneryObject>> g_sco_cache;
// the same objects by the path just as it is written: the key above (normalised, lower case) took longer to make than
// everything else around a lookup, and the map's objects are looked up by the ten thousand
std::unordered_map<std::filesystem::path::string_type, const SceneryObject*> g_sco_by_raw;
// Those taken out of it. load_sco gives a bare pointer, and another thread (a tile being read, the traffic, a map being
// generated) may be half way through the object when its file is rewritten: they stay in memory until the program ends.
std::vector<std::unique_ptr<SceneryObject>> g_sco_retired;

std::string sco_key(const std::filesystem::path& p) {
    auto s = omsi::path_utf8(p.lexically_normal());
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
} // namespace

namespace {
// rewrites of a .sco file in this run (see sco_file_generation)
std::mutex g_sco_gen_mu;
std::unordered_map<std::string, std::uint32_t> g_sco_gen;
std::atomic<std::uint32_t> g_sco_epoch{0};
std::atomic<bool> g_sco_gen_any{false};
} // namespace

static std::atomic<std::uint64_t> g_sco_cache_version{0};
std::uint64_t sco_cache_version() { return g_sco_cache_version.load(); }

void invalidate_sco_cache(const std::filesystem::path& sco_path) {
    g_sco_cache_version.fetch_add(1);
    {
        std::lock_guard glock(g_sco_gen_mu);
        if (sco_path.empty())
            g_sco_epoch.fetch_add(1);
        else
            ++g_sco_gen[sco_key(sco_path)];
        g_sco_gen_any = true;
    }
    std::lock_guard lock(g_sco_mu);
    g_sco_by_raw.clear();
    if (sco_path.empty()) {
        for (auto& [key, obj] : g_sco_cache) g_sco_retired.push_back(std::move(obj));
        g_sco_cache.clear();
        return;
    }
    if (const auto it = g_sco_cache.find(sco_key(sco_path)); it != g_sco_cache.end()) {
        g_sco_retired.push_back(std::move(it->second));
        g_sco_cache.erase(it);
    }
}

std::uint32_t sco_file_generation(const std::filesystem::path& sco_path) {
    if (!g_sco_gen_any.load(std::memory_order_relaxed)) return 0;
    const std::uint32_t epoch = g_sco_epoch.load(std::memory_order_relaxed) << 20;
    const auto key = sco_key(sco_path);
    std::lock_guard glock(g_sco_gen_mu);
    const auto it = g_sco_gen.find(key);
    return epoch + (it != g_sco_gen.end() ? it->second : 0u);
}

std::size_t sco_cache_size() {
    std::lock_guard lock(g_sco_mu);
    return g_sco_cache.size();
}

bool rewrite_sco_paths(const std::filesystem::path& sco_path, const std::vector<ScoPath>& paths) {
    return rewrite_sco_paths_and_traffic(sco_path, paths, std::nullopt);
}

// A .sco's lines (UTF-8 in memory) back to its file as the file was: ANSI, which is what OMSI reads, unless it came in
// UTF-8 or UTF-16, and with its line breaks. Written as they were in memory, a texture or a name with an accent stopped
// being found by OMSI, and every CRLF became a LF.
static bool write_sco_lines(const std::filesystem::path& sco_path, const std::vector<std::string>& lines) {
    std::string old;
    {
        std::ifstream in(sco_path, std::ios::binary);
        if (in) old.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const auto starts = [&](std::string_view s) { return std::string_view(old).substr(0, s.size()) == s; };
    const bool utf16 = starts("\xFF\xFE"), bom8 = starts("\xEF\xBB\xBF");
    const bool ascii = std::none_of(old.begin(), old.end(), [](char ch) { return static_cast<unsigned char>(ch) >= 0x80; });
    const bool utf8 = bom8 || (!ascii && !utf16 && omsi::is_valid_utf8(old));
    const std::string_view lf = utf16 ? std::string_view("\n\0", 2) : std::string_view("\n");
    const std::string_view cr = utf16 ? std::string_view("\r\0\n\0", 4) : std::string_view("\r\n");
    const std::string eol = old.find(cr) != std::string::npos || old.find(lf) == std::string::npos ? "\r\n" : "\n";
    std::string bytes = utf16 ? "\xFF\xFE" : bom8 ? "\xEF\xBB\xBF" : "";
    for (const auto& l : lines) {
        if (utf16) {
            bytes += omsi::utf16le_bytes(l + eol);
            continue;
        }
        // (path_text: ANSI when every character fits, else the UTF-8 it had)
        const bool plain = std::none_of(l.begin(), l.end(), [](char ch) { return static_cast<unsigned char>(ch) >= 0x80; });
        bytes += (plain || utf8 ? l : omsi::path_text(std::filesystem::path(omsi::utf8_to_wide(l)))) + eol;
    }
    std::ofstream f(sco_path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    f.close();
    return f.good();
}

bool rewrite_sco_paths_and_traffic(const std::filesystem::path& sco_path, const std::vector<ScoPath>& paths,
                                   const std::optional<ScoTrafficLightsGroup>& group) {
    auto ieq2 = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                return false;
        }
        return true;
    };
    auto trim2 = [](std::string s) {
        const auto a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return std::string{};
        const auto b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    };
    auto fmt = [](float v) {
        std::ostringstream o;
        o.setf(std::ios::fmtflags(0), std::ios::floatfield);
        o << v;
        return o.str();
    };
    auto is_tl_inner = [&](std::string_view t) {
        return ieq2(t, "[traffic_light]") || ieq2(t, "[phase]") || ieq2(t, "[approachdist]") || ieq2(t, "[stop]") ||
               ieq2(t, "[traffic_light_stop]") || ieq2(t, "[traffic_light_jump]");
    };
    auto lines = cfg::read_cfg_lines(sco_path);
    if (lines.empty() && !omsi::vfs::exists(sco_path)) return false;
    if (!lines.empty() && lines.back().empty()) lines.pop_back(); // (what is after the last line break: every save added an empty line)
    std::vector<std::string> out;
    out.reserve(lines.size() + paths.size() * 20);
    bool inserted_paths = false;
    bool inserted_tl = !group.has_value();
    const bool had_tl = group.has_value() || std::any_of(lines.begin(), lines.end(), [&](const std::string& l) {
                            return ieq2(trim2(l), "[traffic_lights_group]");
                        });
    auto emit_paths = [&]() {
        for (const auto& p : paths) {
            out.emplace_back(p.secondary ? "[path_2]" : "[path]");
            out.push_back(fmt(p.x));
            out.push_back(fmt(p.y));
            out.push_back(fmt(p.z));
            out.push_back(fmt(p.heading_deg));
            out.push_back(fmt(p.radius));
            out.push_back(fmt(p.length));
            out.push_back(fmt(p.grad_start));
            out.push_back(fmt(p.grad_end));
            out.push_back(std::to_string(p.type));
            out.push_back(fmt(p.width));
            out.push_back(std::to_string(p.direction));
            out.push_back(std::to_string(p.blinker));
            if (p.secondary) {
                out.push_back(fmt(p.p2_a));
                out.push_back(fmt(p.p2_b));
            } else if (p.height_deformed) {
                out.push_back(fmt(p.height_delta));
            }
            if (p.has_use_traffic_light && p.use_traffic_light >= 0) {
                out.emplace_back("[use_traffic_light]");
                out.push_back(std::to_string(p.use_traffic_light));
            }
            if (p.has_switch_dir) {
                out.emplace_back("[switchdir]");
                out.push_back(std::to_string(p.switch_dir));
            }
            if (p.crossing_problem) out.emplace_back("[crossingproblem]");
            if (p.block_path) out.emplace_back("[blockpath]");
            out.emplace_back();
        }
        inserted_paths = true;
    };
    auto emit_tl = [&]() {
        if (!group) return;
        out.emplace_back("[traffic_lights_group]");
        out.push_back(fmt(group->cycle));
        for (const auto& L : group->lights) {
            out.emplace_back("[traffic_light]");
            out.push_back(L.name);
            for (const auto& ph : L.phases) {
                out.emplace_back("[phase]");
                out.push_back(std::to_string(ph.phase));
                out.push_back(fmt(ph.duration));
            }
            if (std::fabs(L.approach_dist - 10.f) > 1e-4f) { // (10 m is OMSI's own when there is none)
                out.emplace_back("[approachdist]");
                out.push_back(fmt(L.approach_dist));
            }
        }
        for (const auto& st : group->stops) {
            out.emplace_back(st.jump_to >= 0.f ? "[traffic_light_jump]" : "[traffic_light_stop]");
            out.push_back(std::to_string(st.light));
            out.push_back(fmt(st.time));
            out.emplace_back(st.on_request ? "1" : "0");
            if (st.jump_to >= 0.f) out.push_back(fmt(st.jump_to));
        }
        out.emplace_back();
        inserted_tl = true;
    };
    for (std::size_t i = 0; i < lines.size();) {
        const auto t = trim2(lines[i]);
        if (ieq2(t, "[path]") || ieq2(t, "[path_2]")) {
            if (!inserted_paths) emit_paths();
            ++i;
            while (i < lines.size()) {
                const auto t2 = trim2(lines[i]);
                if (t2.empty()) {
                    ++i;
                    break;
                }
                if (t2.front() == '[') {
                    if (ieq2(t2, "[use_traffic_light]") || ieq2(t2, "[switchdir]")) {
                        i += (i + 1 < lines.size()) ? 2 : 1;
                        continue;
                    }
                    if (ieq2(t2, "[crossingproblem]") || ieq2(t2, "[blockpath]")) {
                        ++i;
                        continue;
                    }
                    break;
                }
                char* end = nullptr;
                (void)std::strtof(t2.c_str(), &end);
                if (end == t2.c_str() || std::isalpha(static_cast<unsigned char>(t2.front()))) out.push_back(lines[i]); // (a note, no value of the path)
                ++i;
            }
            continue;
        }
        // a path's own tags written apart from it (after a blank line - OMSI gives them to the last path read):
        // the paths were written again with theirs above, a copy left here went to the last path (all of them:
        // the crossing's lights ended on one path in the middle)
        if (ieq2(t, "[use_traffic_light]") || ieq2(t, "[switchdir]")) {
            i += (i + 1 < lines.size()) ? 2 : 1;
            continue;
        }
        if (ieq2(t, "[crossingproblem]") || ieq2(t, "[blockpath]")) {
            ++i;
            continue;
        }
        // (written again with the group, or gone with it: by themselves they would name lights that moved)
        if (had_tl && (ieq2(t, "[traffic_light_stop]") || ieq2(t, "[traffic_light_jump]"))) {
            i += ieq2(t, "[traffic_light_jump]") ? 5 : 4;
            if (i > lines.size()) i = lines.size();
            continue;
        }
        if (ieq2(t, "[traffic_lights_group]")) {
            if (!inserted_tl) emit_tl();
            // (only the values of its tags are the group's: notes among them stay, below it; those after it, where they are)
            const auto values = [&](std::string_view tag) {
                return ieq2(tag, "[phase]") ? 2 : ieq2(tag, "[traffic_light_stop]") ? 3 : ieq2(tag, "[traffic_light_jump]") ? 4 : 1;
            };
            const auto skip_tag = [&] {
                int n = values(trim2(lines[i++]));
                for (; n > 0 && i < lines.size(); --n, ++i)
                    if (const auto v = trim2(lines[i]); !v.empty() && v.front() == '[') break;
            };
            skip_tag();
            while (i < lines.size()) {
                std::size_t j = i; // the next tag
                for (; j < lines.size(); ++j)
                    if (const auto v = trim2(lines[j]); !v.empty() && v.front() == '[') break;
                if (j >= lines.size() || !is_tl_inner(trim2(lines[j]))) {
                    while (i < j && trim2(lines[i]).empty()) ++i;
                    break;
                }
                for (; i < j; ++i)
                    if (!trim2(lines[i]).empty()) out.push_back(lines[i]);
                skip_tag();
            }
            continue;
        }
        out.push_back(lines[i]);
        ++i;
    }
    if (!inserted_paths) emit_paths();
    if (!inserted_tl) emit_tl();
    if (!write_sco_lines(sco_path, out)) return false;
    invalidate_sco_cache(sco_path);
    return true;
}

const char* sco_rendertype_tag(ScoRenderPriority p) {
    switch (p) {
    case ScoRenderPriority::Presurface: return "presurface";
    case ScoRenderPriority::Surface: return "surface";
    case ScoRenderPriority::OnSurface: return "on_surface";
    case ScoRenderPriority::Layer1: return "1";
    case ScoRenderPriority::Layer3: return "3";
    case ScoRenderPriority::Layer4: return "4";
    default: return "";
    }
}

// The file's lines in two: the header props (tags and values) and the rest. False when there is no file.
static bool split_sco_header(const std::filesystem::path& sco_path, std::vector<std::string>& header, std::vector<std::string>& out) {
    auto trim3 = [](std::string s) {
        const auto a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return std::string{};
        const auto b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    };
    auto is_header_flag = [&](const std::string& t) {
        return t == "[absheight]" || t == "[onlyeditor]" || t == "[nocollision]" || t == "[fixed]" ||
               t == "[LightMapMapping]" || t == "[lightmapmapping]";
    };
    auto is_header_kv = [&](const std::string& t) {
        return t == "[friendlyname]" || t == "[complexity]" || t == "[rendertype]";
    };
    auto lines = cfg::read_cfg_lines(sco_path);
    if (lines.empty() && !omsi::vfs::exists(sco_path)) return false;
    if (!lines.empty() && lines.back().empty()) lines.pop_back(); // (what is after the last line break: every save added an empty line)
    out.reserve(lines.size() + 12);
    for (std::size_t i = 0; i < lines.size();) {
        const auto t = trim3(lines[i]);
        if (is_header_flag(t)) {
            header.push_back(lines[i++]);
            continue;
        }
        if (is_header_kv(t)) {
            header.push_back(lines[i++]);
            if (i < lines.size()) {
                const auto v = trim3(lines[i]);
                if (!v.empty() && v.front() != '[') header.push_back(lines[i++]); // its value
            }
            continue;
        }
        out.push_back(lines[i]);
        ++i;
    }
    return true;
}

std::optional<std::vector<std::string>> read_sco_header(const std::filesystem::path& sco_path) {
    std::vector<std::string> header, rest;
    if (!split_sco_header(sco_path, header, rest)) return std::nullopt;
    return header;
}

bool rewrite_sco_header(const std::filesystem::path& sco_path, const std::string& friendly_name, int complexity,
                        ScoRenderPriority rendertype, bool absheight, bool onlyeditor, bool nocollision, bool fixed,
                        bool lightmap) {
    std::vector<std::string> hdr;
    if (!friendly_name.empty()) {
        hdr.emplace_back("[friendlyname]");
        hdr.push_back(friendly_name);
    }
    if (complexity != 0) {
        hdr.emplace_back("[complexity]");
        hdr.push_back(std::to_string(complexity));
    }
    const char* rt = sco_rendertype_tag(rendertype);
    if (rt && rt[0]) {
        hdr.emplace_back("[rendertype]");
        hdr.push_back(rt);
    }
    if (absheight) hdr.emplace_back("[absheight]");
    if (onlyeditor) hdr.emplace_back("[onlyeditor]");
    if (nocollision) hdr.emplace_back("[nocollision]");
    if (fixed) hdr.emplace_back("[fixed]");
    if (lightmap) hdr.emplace_back("[LightMapMapping]");
    return write_sco_header(sco_path, hdr);
}

bool write_sco_header(const std::filesystem::path& sco_path, const std::vector<std::string>& hdr) {
    std::vector<std::string> old, out;
    if (!split_sco_header(sco_path, old, out)) return false;
    std::vector<std::string> result;
    result.reserve(out.size() + hdr.size());
    // (below the first line, a note as a rule; above it when it is a tag: in between, the tag lost its values)
    const std::size_t at = out.empty() ? std::string::npos : out.front().find_first_not_of(" \t\r\n");
    const std::ptrdiff_t above = !out.empty() && (at == std::string::npos || out.front()[at] != '[') ? 1 : 0;
    result.insert(result.end(), out.begin(), out.begin() + above);
    result.insert(result.end(), hdr.begin(), hdr.end());
    result.insert(result.end(), out.begin() + above, out.end());
    if (!write_sco_lines(sco_path, result)) return false;
    invalidate_sco_cache(sco_path);
    return true;
}

const SceneryObject* peek_sco(const std::filesystem::path& sco_path) {
    {
        std::lock_guard lock(g_sco_mu);
        if (const auto it = g_sco_by_raw.find(sco_path.native()); it != g_sco_by_raw.end()) return it->second;
    }
    const auto key = sco_key(sco_path);
    std::lock_guard lock(g_sco_mu);
    const auto it = g_sco_cache.find(key);
    return it != g_sco_cache.end() ? it->second.get() : nullptr;
}

const SceneryObject* load_sco(const std::filesystem::path& sco_path) {
    {
        std::lock_guard lock(g_sco_mu);
        if (const auto it = g_sco_by_raw.find(sco_path.native()); it != g_sco_by_raw.end()) return it->second;
    }
    const auto key = sco_key(sco_path);
    {
        std::lock_guard lock(g_sco_mu);
        if (const auto it = g_sco_cache.find(key); it != g_sco_cache.end()) {
            g_sco_by_raw.emplace(sco_path.native(), it->second.get());
            return it->second.get();
        }
    }

    // (read once: the document and the line passes below use the same text)
    std::vector<std::string> src_lines = cfg::read_cfg_lines(sco_path);
    const auto doc = cfg::parse_cfg_lines(src_lines);
    if (!doc) return nullptr;

    SceneryObject obj{};
    obj.sco_path = sco_path;
    const auto base = sco_path.parent_path();
    // The .sco's lines, and after them those of its [model] cfg: a vehicle's parked .sco keeps its
    // [mesh]/[matl]/lights there (Vehicles\X\X_Parked.sco -> model\X_Parked.cfg; mesh paths are
    // relative to that cfg's folder, textures to the vehicle's texture folder as for a .sco)
    std::filesystem::path model_cfg_dir;
    {
        const std::size_t n0 = src_lines.size();
        for (std::size_t i = 0; i < n0; ++i) {
            if (!ieq(trim(src_lines[i]), "[model]")) continue;
            for (std::size_t j = i + 1; j < n0; ++j) {
                const auto n = trim(src_lines[j]);
                if (n.empty()) continue;
                if (n.front() == '[') break;
                const auto mp = base / omsi::text_path(n);
                if (omsi::vfs::exists(mp)) {
                    model_cfg_dir = mp.parent_path();
                    auto more = cfg::read_cfg_lines(mp);
                    src_lines.push_back("");
                    src_lines.insert(src_lines.end(), more.begin(), more.end());
                }
                break;
            }
            break;
        }
    }

    // Omsi.exe compares whole lines: a keyword with leading blanks ("\t[mesh]") is a comment, not a tag. Read
    // as tags (every pass below trims), 2_ampel_bus_T_ohneM's commented yellow / pedestrian lenses were loaded as
    // meshes and lit with the bus light's own phase - two lamps on at once.
    for (auto& ln : src_lines) {
        std::size_t k = 0;
        while (k < ln.size() && (ln[k] == ' ' || ln[k] == '\t')) ++k;
        if (k > 0 && k < ln.size() && ln[k] == '[') ln.insert(ln.begin(), '#');
    }

    if (doc->contains("[friendlyname]") && !cfg::cfg_section(*doc, "[friendlyname]").empty())
        obj.friendly_name = cfg::cfg_section(*doc, "[friendlyname]")[0][0];

    if (doc->contains("[crossing_heightdeformation]") &&
        !cfg::cfg_section(*doc, "[crossing_heightdeformation]").empty() &&
        !cfg::cfg_section(*doc, "[crossing_heightdeformation]")[0].empty())
        obj.crossing_height_deformation_mesh = cfg::cfg_section(*doc, "[crossing_heightdeformation]")[0][0];

    if (doc->contains("[collision_mesh]") && !cfg::cfg_section(*doc, "[collision_mesh]").empty() &&
        !cfg::cfg_section(*doc, "[collision_mesh]")[0].empty())
        obj.collision_mesh = cfg::cfg_section(*doc, "[collision_mesh]")[0][0];
    else if (doc->contains("[collisionmesh]") && !cfg::cfg_section(*doc, "[collisionmesh]").empty() &&
             !cfg::cfg_section(*doc, "[collisionmesh]")[0].empty())
        obj.collision_mesh = cfg::cfg_section(*doc, "[collisionmesh]")[0][0];

    if (doc->contains("[terrainhole]") && !cfg::cfg_section(*doc, "[terrainhole]").empty() &&
        !cfg::cfg_section(*doc, "[terrainhole]")[0].empty())
        obj.terrain_hole_mesh = cfg::cfg_section(*doc, "[terrainhole]")[0][0];

    if (doc->contains("[onlyeditor]")) {
        obj.only_editor_mesh = true;
        obj.no_collision = true;
    }
    if (doc->contains("[nocollision]")) obj.no_collision = true;
    if (doc->contains("[fixed]") || doc->contains("[crashmode_pole]")) obj.fixed = true;
    if (doc->contains("[crashmode_pole]")) {
        obj.crash_pole = true;
        const auto& sec = cfg::cfg_section(*doc, "[crashmode_pole]");
        if (!sec.empty()) {
            const auto& lines = sec[0];
            if (lines.size() >= 1) obj.crash_pole_mass_t = std::strtof(lines[0].c_str(), nullptr);
            if (lines.size() >= 2) obj.crash_pole_load_kn = std::strtof(lines[1].c_str(), nullptr);
        }
        if (obj.crash_pole_mass_t <= 0.f) obj.crash_pole_mass_t = 0.1f;
    }
    if (doc->contains("[surface]")) {
        obj.fixed = true;
        obj.surface = true;
        obj.active = false;
        // OMSI drive-on ground: same draw pass as [rendertype] surface when tag omitted.
        if (obj.render_priority == ScoRenderPriority::Normal)
            obj.render_priority = ScoRenderPriority::Surface;
    }
    if (doc->contains("[boundingbox]")) {
        const auto& bb = cfg::cfg_section(*doc, "[boundingbox]");
        std::vector<float> nums;
        for (const auto& inst : bb) {
            for (const auto& tok : inst) nums.push_back(parse_f(tok, 0.f));
        }
        if (nums.size() >= 6) {
            obj.has_boundingbox = true;
            obj.bbox_w = nums[0];
            obj.bbox_l = nums[1];
            obj.bbox_h = nums[2];
            obj.bbox_off_x = nums[3];
            obj.bbox_off_y = nums[4];
            obj.bbox_off_z = nums[5];
        }
    }
    if (doc->contains("[absheight]")) obj.abs_height = true;
    if (doc->contains("[complexity]") && !cfg::cfg_section(*doc, "[complexity]").empty() &&
        !cfg::cfg_section(*doc, "[complexity]")[0].empty())
        obj.complexity = static_cast<int>(parse_f(cfg::cfg_section(*doc, "[complexity]")[0][0], 0.f));
    if (doc->contains("[LightMapMapping]")) obj.lightmap = true;
    if (doc->contains("[path]")) obj.has_path = true;
    if (doc->contains("[rendertype]") && !cfg::cfg_section(*doc, "[rendertype]").empty() &&
        !cfg::cfg_section(*doc, "[rendertype]")[0].empty()) {
        const auto rt = trim(cfg::cfg_section(*doc, "[rendertype]")[0][0]);
        if (ieq(rt, "presurface")) obj.render_priority = ScoRenderPriority::Presurface;
        else if (ieq(rt, "surface")) obj.render_priority = ScoRenderPriority::Surface;
        else if (ieq(rt, "on_surface")) obj.render_priority = ScoRenderPriority::OnSurface;
        else if (rt == "1") obj.render_priority = ScoRenderPriority::Layer1;
        else if (rt == "3") obj.render_priority = ScoRenderPriority::Layer3;
        else if (rt == "4") obj.render_priority = ScoRenderPriority::Layer4;
        else obj.render_priority = ScoRenderPriority::Normal;
    }
    // Unit128 special kinds (+0x1c4). Order matches decompilation tag checks.
    // OMSI tags are case-insensitive: real busstop .sco files exist as [Busstop] / [BUSSTOP] too.
    auto has_tag_ci = [&](const char* tag) {
        if (doc->contains(tag)) return true;
        for (const auto& kv : *doc)
            if (ieq(kv.first, tag)) return true;
        return false;
    };
    if (has_tag_ci("[busstop]")) obj.special = ScoSpecial::Busstop;
    else if (has_tag_ci("[entrypoint]")) obj.special = ScoSpecial::EntryPoint;
    else if (has_tag_ci("[carpark_p]")) obj.special = ScoSpecial::Carpark;
    else if (has_tag_ci("[trafficlight]")) obj.special = ScoSpecial::TrafficLight;
    else if (has_tag_ci("[signal]")) obj.special = ScoSpecial::Signal;
    else if (has_tag_ci("[helparrow]")) obj.special = ScoSpecial::HelpArrow;
    else if (has_tag_ci("[switch]")) obj.special = ScoSpecial::Switch;

    // Sequential [LOD] + [mesh] (OMSI screensize bands). Flattened list keeps lod_screensize per mesh.
    {
        const auto& lines = src_lines;
        float cur_lod_ss = 1.f;
        int cur_lod_i = 0;
        bool saw_lod_tag = false;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            auto t = trim(lines[i]);
            if (t.empty() || t.front() != '[') continue;
            if (ieq(t, "[LOD]") || ieq(t, "[lod]")) {
                float v = 0.f;
                for (std::size_t j = i + 1; j < lines.size(); ++j) {
                    auto n = trim(lines[j]);
                    if (n.empty()) continue;
                    if (n.front() == '[') break;
                    try {
                        v = std::stof(n);
                    } catch (...) {
                        v = 0.f;
                    }
                    break;
                }
                if (saw_lod_tag) ++cur_lod_i;
                saw_lod_tag = true;
                cur_lod_ss = v;
                continue;
            }
            if (!ieq(t, "[mesh]")) continue;
            std::string rel;
            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                auto n = trim(lines[j]);
                if (n.empty()) continue;
                if (n.front() == '[') break;
                rel = n;
                break;
            }
            if (rel.empty()) continue;
            SceneryMeshRef ref{};
            const auto named = omsi::text_path(rel);
            ref.mesh_file = base / named;
            if (!omsi::vfs::exists(ref.mesh_file)) {
                const auto model_path = base / "model" / named;
                if (omsi::vfs::exists(model_path)) ref.mesh_file = model_path;
                else if (!model_cfg_dir.empty() && omsi::vfs::exists(model_cfg_dir / named))
                    ref.mesh_file = model_cfg_dir / named;
            }
            const auto ext = omsi::path_utf8(ref.mesh_file.extension());
            ref.is_o3d = (ext == ".o3d" || ext == ".O3D");
            ref.lod_screensize = cur_lod_ss;
            ref.lod_index = cur_lod_i;
            obj.meshes.push_back(std::move(ref));
        }
    }

    // Sequential [matl] + modifiers (same order as model.cfg / DecalF01.sco).
    {
        const auto& lines = src_lines;
        std::string tag;
        model_cfg::ModelCfgMaterial* cur = nullptr;
        int mesh_i = -1;
        // after [matl_item] the modifiers belong to the next item of the [matl_change] (its variant), not
        // to the base: only a "NightlightA" item's light map is kept (the night look the renderer lays on)
        bool in_item = false;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto& raw = lines[i];
            if (raw.empty()) continue;
            if (raw.front() == '[') {
                const auto line = trim(raw);
                if (line.empty() || line.back() != ']') continue;
                tag = line;
                if (ieq(tag, "[mesh]")) {
                    ++mesh_i;
                    cur = nullptr;
                    in_item = false;
                }
                if (ieq(tag, "[matl_item]")) in_item = cur != nullptr;
                // [matl_transmap] with no file (3_ggr_7): the texture's own alpha masks the envmap
                if (cur && !in_item && ieq(tag, "[matl_transmap]") && !cur->transmap_texture)
                    cur->transmap_texture = std::string{};
                continue;
            }
            const auto line = trim(raw);
            if (line.empty()) continue;
            if (in_item && !(ieq(tag, "[matl]") || ieq(tag, "[matl_change]"))) {
                if (cur && ieq(tag, "[matl_lightmap]")) {
                    std::string cv;
                    for (char c : cur->change_var)
                        if (c != ' ' && c != '\t') cv.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                    if (cv == "nightlighta" && !cur->lightmap_texture) cur->lightmap_texture = std::string(line);
                }
                tag.clear();
                continue;
            }
            if (ieq(tag, "[matl]") || ieq(tag, "[matl_change]")) {
                in_item = false;
                model_cfg::ModelCfgMaterial mat{};
                mat.is_matl_change = ieq(tag, "[matl_change]");
                mat.diffuse_texture = line;
                mat.texture_key = texture_key(line);
                mat.mesh_index = mesh_i;
                if (i + 1 < lines.size()) {
                    const auto id_line = trim(lines[i + 1]);
                    if (!id_line.empty() && id_line.front() != '[') {
                        mat.mat_id = parse_i(id_line, -1);
                        ++i;
                    }
                }
                // [matl_change] tex / mat_id / change_var (OSC; swap albedo if var > 0.5).
                if (mat.is_matl_change && i + 1 < lines.size()) {
                    const auto var_line = trim(lines[i + 1]);
                    if (!var_line.empty() && var_line.front() != '[') {
                        mat.change_var = var_line;
                        ++i;
                    }
                }
                obj.materials.push_back(std::move(mat));
                cur = &obj.materials.back();
                obj.material_textures.push_back(cur->diffuse_texture);
                tag.clear();
            } else if (cur && ieq(tag, "[matl_alpha]")) {
                cur->alpha_mode = static_cast<model_cfg::MatlAlphaMode>(
                    (std::min)(2, (std::max)(0, parse_i(line, 0))));
                tag.clear();
            } else if (cur && ieq(tag, "[matl_nozwrite]")) {
                cur->no_zwrite = true;
                tag.clear();
            } else if (cur && (ieq(tag, "[matl_nozcheck]") || ieq(tag, "[matl_nozread]"))) {
                cur->no_zcheck = true;
                tag.clear();
            } else if (cur && ieq(tag, "[matl_freetex]")) {
                if (i + 1 < lines.size()) {
                    const auto friendly = trim(lines[i + 1]);
                    if (!friendly.empty() && friendly.front() != '[') {
                        cur->freetex_label = friendly;
                        ++i;
                    }
                }
                tag.clear();
            } else if (cur && ieq(tag, "[matl_transmap]")) {
                cur->transmap_texture = line;
                tag.clear();
            } else if (cur && ieq(tag, "[matl_envmap_mask]")) {
                cur->envmap_mask_texture = std::string(line);
                tag.clear();
            } else if (cur && ieq(tag, "[matl_nightmap]")) {
                cur->nightmap_texture = std::string(line);
                tag.clear();
            } else if (cur && ieq(tag, "[matl_lightmap]")) {
                cur->lightmap_texture = std::string(line);
                tag.clear();
            } else if (cur && (ieq(tag, "[texcoordtransy]") || ieq(tag, "[texcoordtransY]"))) {
                cur->texcoord_trans_y_var = line;
                tag.clear();
            } else if (cur && (ieq(tag, "[texcoordtransx]") || ieq(tag, "[texcoordtransX]"))) {
                cur->texcoord_trans_x_var = line;
                tag.clear();
            } else if (cur && ieq(tag, "[usetexttexture]")) {
                cur->use_text_texture = parse_i(line, 0);
                tag.clear();
            } else if (cur && (ieq(tag, "[matl_envmap]") || ieq(tag, "[matl_envmaprealtime]"))) {
                cur->envmap_texture = line;
                cur->envmap_realtime = ieq(tag, "[matl_envmaprealtime]");
                if (i + 1 < lines.size()) {
                    const auto strength_line = trim(lines[i + 1]);
                    if (!strength_line.empty() && strength_line.front() != '[') {
                        cur->envmap_strength = parse_f(strength_line, 1.f);
                        ++i;
                    }
                }
                tag.clear();
            }
        }
    }

    // [CTC] var / folder / default and [CTCTexture] name / texture (openOMSI open.rs ctc_schemes)
    {
        const auto& lines = src_lines;
        auto next_val = [&](std::size_t& j) -> std::string {
            for (++j; j < lines.size(); ++j) {
                const auto n = trim(lines[j]);
                if (n.empty()) continue;
                if (n.front() == '[') {
                    --j;
                    return {};
                }
                return std::string(n);
            }
            return {};
        };
        std::vector<std::pair<std::string, std::string>> packs; // var, folder
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto t = trim(lines[i]);
            if (ieq(t, "[CTC]")) {
                const auto var = next_val(i);
                const auto folder = next_val(i);
                if (!var.empty() && !folder.empty()) packs.emplace_back(var, folder);
            } else if (ieq(t, "[CTCTexture]")) {
                const auto name = next_val(i);
                const auto tex = next_val(i);
                if (!name.empty() && !tex.empty()) obj.ctc_textures.emplace_back(name, tex);
            }
        }
        for (const auto& [var, folder] : packs) {
            ScoCtc c{};
            c.var = var;
            const auto dir = base / omsi::text_path(folder);
            std::error_code ec;
            std::vector<std::filesystem::path> ctis;
            for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                auto ext = omsi::path_utf8(e.path().extension());
                for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (ext == ".cti") ctis.push_back(e.path());
            }
            std::sort(ctis.begin(), ctis.end());
            for (const auto& f : ctis) {
                const auto cl = cfg::read_cfg_lines(f);
                for (std::size_t i = 0; i < cl.size(); ++i) {
                    if (!ieq(trim(cl[i]), "[item]")) continue;
                    std::string vals[3];
                    std::size_t got = 0;
                    for (std::size_t j = i + 1; j < cl.size() && got < 3; ++j) {
                        const auto n = trim(cl[j]);
                        if (n.empty()) continue;
                        if (n.front() == '[') break;
                        vals[got++] = std::string(n);
                    }
                    if (got < 3) continue;
                    ScoCtcScheme* sc = nullptr;
                    for (auto& x : c.schemes)
                        if (ieq(x.name, vals[0])) sc = &x;
                    if (!sc) {
                        c.schemes.push_back({vals[0], f.parent_path(), {}});
                        sc = &c.schemes.back();
                    }
                    sc->textures.emplace_back(vals[1], vals[2]);
                }
            }
            if (!c.schemes.empty()) obj.ctc.push_back(std::move(c));
        }
    }

    // MergeMapTrees parse_sco [tree]: texture, height, [width|ratio…]
    if (doc->contains("[tree]") && !cfg::cfg_section(*doc, "[tree]").empty()) {
        for (const auto& vals : cfg::cfg_section(*doc, "[tree]")) {
            if (vals.empty() || vals[0].empty() || vals[0][0] == '{') continue;
            obj.tree.valid = true;
            obj.tree.texture = vals[0];
            if (vals.size() > 1) obj.tree.height = parse_f(vals[1], obj.tree.height);
            if (vals.size() >= 4) {
                const float third = parse_f(vals[2], 0.f);
                const float fourth = parse_f(vals[3], 0.f);
                if (fourth > 0.f && fourth <= 2.f) {
                    obj.tree.ratio = fourth;
                    obj.tree.width = 0.f;
                } else if (third > 0.01f) {
                    obj.tree.width = third;
                }
            } else if (vals.size() > 2) {
                obj.tree.width = parse_f(vals[2], obj.tree.width);
            }
            if (vals.size() >= 5) {
                obj.tree.height_min = parse_f(vals[1], 0.f);
                obj.tree.height_max = parse_f(vals[2], 0.f);
                obj.tree.ratio_min = parse_f(vals[3], 0.f);
                obj.tree.ratio_max = parse_f(vals[4], 0.f);
            }
        }
        if (obj.tree.valid) obj.special = ScoSpecial::Tree;
    }

    // [new_attachment] points (openOMSI omsi-scenery ATTACH_TOKENS / attachment_matrix): the
    // attach_trans / attach_rot_x|y|z lines are matched as whole lines, case as written, and apply to
    // the last [new_attachment] wherever they stand after it (the stock Timetable_Terminus_Pole_S lifts
    // its point with an attach_trans after [complexity]); each one is a matrix applied after the ones
    // before it, so a rotation after a translation turns the point's place as well.
    {
        const auto& lines = src_lines;
        auto rstrip = [](std::string v) {
            while (!v.empty() && (v.back() == '\r' || v.back() == ' ' || v.back() == '\t')) v.pop_back();
            return v;
        };
        auto mul = [](const float* a, const float* b, float* out) { // out = a * b (row-major 4x4)
            float r[16];
            for (int rr = 0; rr < 4; ++rr)
                for (int c = 0; c < 4; ++c) {
                    float acc = 0.f;
                    for (int k = 0; k < 4; ++k) acc += a[rr * 4 + k] * b[k * 4 + c];
                    r[rr * 4 + c] = acc;
                }
            std::memcpy(out, r, sizeof(r));
        };
        auto next_num = [&](std::size_t& j) -> float {
            for (++j; j < lines.size(); ++j) {
                const auto n = trim(lines[j]);
                if (n.empty()) continue;
                return parse_f(n, 0.f);
            }
            return 0.f;
        };
        bool disabled = false;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const std::string raw = rstrip(lines[i]);
            if (raw == "-<DISABLED>-") {
                disabled = true;
                continue;
            }
            if (raw == "-<ENABLED>-") {
                disabled = false;
                continue;
            }
            if (disabled) continue;
            if (ieq(trim(raw), "[new_attachment]")) {
                obj.attachment_points.push_back(AttachmentPoint{});
                continue;
            }
            if (obj.attachment_points.empty()) continue;
            auto& pt = obj.attachment_points.back();
            float op[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            constexpr float kDeg = 3.14159265358979f / 180.f;
            if (raw == "attach_trans") {
                op[12] = next_num(i);
                op[13] = next_num(i);
                op[14] = next_num(i);
            } else if (raw == "attach_rot_x" || raw == "attach_rot_y" || raw == "attach_rot_z") {
                const float deg = next_num(i);
                const float a = -deg * kDeg, c = std::cos(a), sn = std::sin(a);
                if (raw == "attach_rot_x") {
                    op[5] = c; op[6] = sn; op[9] = -sn; op[10] = c;
                    pt.rot_x += deg;
                } else if (raw == "attach_rot_y") {
                    op[0] = c; op[2] = -sn; op[8] = sn; op[10] = c;
                    pt.rot_y += deg;
                } else {
                    op[0] = c; op[1] = sn; op[4] = -sn; op[5] = c;
                    pt.rot_z += deg;
                }
            } else {
                continue;
            }
            mul(pt.m, op, pt.m);
            pt.local_pos.x = pt.m[12];
            pt.local_pos.y = pt.m[13];
            pt.local_pos.z = pt.m[14];
        }
    }

    // [path] blocks — 12 floats (+ optional 13th: delta_h from f4 bake).
    {
        const auto& lines = src_lines;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (!ieq(trim(lines[i]), "[path]") && !ieq(trim(lines[i]), "[path_2]")) continue;
            // OMSI (Unit128) reads 12 lines for [path], 14 for [path_2]. A 13th number (an f4 bake's delta h) only
            // when it follows on the very next line: a comment or junk after a blank line is no value.
            const bool sec = ieq(trim(lines[i]), "[path_2]");
            const std::size_t need = sec ? 14 : 12;
            std::vector<float> vals;
            std::size_t j = i + 1;
            for (; j < lines.size() && vals.size() < need; ++j) {
                const auto tok = trim(lines[j]);
                if (tok.empty()) continue;
                if (tok.front() == '[') break;
                vals.push_back(parse_f(tok, 0.f));
                i = j;
            }
            bool extra = false;
            float extra_v = 0.f;
            if (!sec && vals.size() == 12 && j < lines.size()) {
                const auto tok = trim(lines[j]);
                char* endp = nullptr;
                const std::string ts(tok);
                if (!ts.empty() && ts.front() != '[') {
                    const double dv = std::strtod(ts.c_str(), &endp);
                    if (endp && *endp == '\0') {
                        extra = true;
                        extra_v = static_cast<float>(dv);
                        i = j;
                    }
                }
            }
            if (vals.size() < need) continue;
            ScoPath path{};
            path.x = vals[0];
            path.y = vals[1];
            path.z = vals[2];
            path.heading_deg = vals[3];
            path.radius = vals[4];
            path.length = vals[5];
            path.grad_start = vals[6];
            path.grad_end = vals[7];
            path.type = static_cast<int>(vals[8]);
            path.width = vals[9];
            path.direction = static_cast<int>(vals[10]);
            path.blinker = static_cast<int>(vals[11]);
            if (sec) {
                path.secondary = true;
                path.p2_a = vals[12];
                path.p2_b = vals[13];
            } else if (extra) {
                path.height_delta = extra_v;
                path.height_deformed = true;
            }

            // Optional tags after path floats.
            for (std::size_t j = i + 1; j < lines.size(); ++j) {
                const auto tj = trim(lines[j]);
                if (tj.empty()) continue;
                if (tj.front() != '[') break;
                if (ieq(tj, "[use_traffic_light]") && j + 1 < lines.size()) {
                    path.has_use_traffic_light = true;
                    path.use_traffic_light = static_cast<int>(parse_f(trim(lines[j + 1]), -1.f));
                    i = j + 1;
                    continue;
                }
                if (ieq(tj, "[crossingproblem]")) {
                    path.crossing_problem = true;
                    i = j;
                    continue;
                }
                if (ieq(tj, "[switchdir]") && j + 1 < lines.size()) {
                    path.has_switch_dir = true;
                    path.switch_dir = static_cast<int>(parse_f(trim(lines[j + 1]), 0.f));
                    i = j + 1;
                    continue;
                }
                if (ieq(tj, "[blockpath]")) {
                    path.block_path = true;
                    i = j;
                    continue;
                }
                break;
            }
            obj.paths.push_back(path);
            obj.has_path = true;
        }
    }

    auto parse_numbered_files = [&](const char* tag, std::vector<std::filesystem::path>& out) {
        if (!doc->contains(tag)) return;
        for (const auto& inst : cfg::cfg_section(*doc, tag)) {
            if (inst.empty()) continue;
            int count = 0;
            try {
                count = std::stoi(inst[0]);
            } catch (...) {
                continue;
            }
            for (int k = 1; k <= count && static_cast<std::size_t>(k) < inst.size(); ++k)
                if (!inst[static_cast<std::size_t>(k)].empty())
                    out.emplace_back(omsi::text_path(inst[static_cast<std::size_t>(k)]));
        }
    };
    // Drop [crossing_heightdeformation] base .o3d from drawable meshes (Unity ModelReferences filter).
    if (!obj.crossing_height_deformation_mesh.empty()) {
        const auto base_stem = omsi::path_utf8(omsi::text_path(obj.crossing_height_deformation_mesh).stem());
        obj.meshes.erase(
            std::remove_if(obj.meshes.begin(), obj.meshes.end(),
                           [&](const SceneryMeshRef& ref) {
                               return ieq(omsi::path_utf8(ref.mesh_file.stem()), base_stem) ||
                                      ieq(omsi::path_utf8(ref.mesh_file.filename()), obj.crossing_height_deformation_mesh);
                           }),
            obj.meshes.end());
    }

    parse_numbered_files("[script]", obj.script_files);
    // [sound] <cfg> : the object's sound definitions (world sound; see omsi/sound/world_sound_cfg.hpp).
    if (doc->contains("[sound]")) {
        for (const auto& blk : cfg::cfg_section(*doc, "[sound]")) {
            if (blk.empty() || blk[0].empty()) continue;
            std::string rel = blk[0];
            std::replace(rel.begin(), rel.end(), '\\', '/');
            obj.sound_cfgs.push_back(base / omsi::text_path(rel));
        }
    }
    parse_numbered_files("[varnamelist]", obj.varnamelist_files);
    parse_numbered_files("[stringvarnamelist]", obj.stringvarnamelist_files);

    // [stringvarnamelist] .txt — OMSI Svarstrings labels for map object strings.
    for (const auto& rel : obj.stringvarnamelist_files) {
        const auto list_path = base / rel;
        if (!omsi::vfs::exists(list_path)) continue;
        for (const auto& raw : cfg::read_cfg_lines(list_path)) {
            std::string line = raw;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.empty() || line[0] == '-' || line[0] == '[') continue;
            obj.string_var_names.push_back(line);
        }
    }

    // Sequential pass: [visible], [light_enh]/[light_enh_2], [traffic_lights_group].
    {
        const auto& lines = src_lines;
        int mesh_i = -1;
        std::vector<ScoTrafficStop> early_stops; // written before their group
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto& raw = lines[i];
            if (raw.empty()) continue;
            // OMSI: a command must start the line. Tab-indented [texttexture] in SDK comments
            // (routearrow_L.sco) is documentation, not a real block.
            if (raw.front() != '[') continue;
            const auto tok = trim(raw);
            if (ieq(tok, "[mesh]")) {
                ++mesh_i;
                continue;
            }
            if (ieq(tok, "[texttexture]") || ieq(tok, "[texttexture_enh]")) {
                ScoTextTexture tt{};
                auto read_next = [&]() -> std::string {
                    for (++i; i < lines.size(); ++i) {
                        const auto& r = lines[i];
                        if (!r.empty() && r.front() == '[') {
                            --i;
                            return {};
                        }
                        const auto t = trim(r);
                        if (!t.empty()) return t;
                    }
                    return {};
                };
                const auto src = read_next();
                bool as_index = !src.empty();
                for (std::size_t k = 0; k < src.size(); ++k) {
                    const unsigned char c = static_cast<unsigned char>(src[k]);
                    if (k == 0 && (src[k] == '-' || src[k] == '+')) continue;
                    if (c < '0' || c > '9') {
                        as_index = false;
                        break;
                    }
                }
                if (as_index) tt.source_index = parse_i(src, 0);
                else {
                    tt.string_var = src;
                    tt.source_index = -1;
                }
                tt.font_name = read_next();
                tt.width = parse_i(read_next(), 128);
                tt.height = parse_i(read_next(), 128);
                tt.color_mode = parse_i(read_next(), 0);
                tt.r = parse_i(read_next(), 255);
                tt.g = parse_i(read_next(), 0);
                tt.b = parse_i(read_next(), 0);
                if (ieq(tok, "[texttexture_enh]")) {
                    tt.align = parse_i(read_next(), 1);
                    tt.letter_spacing = parse_i(read_next(), 0);
                }
                obj.text_textures.push_back(std::move(tt));
                continue;
            }
            if (ieq(tok, "[newanim]") && mesh_i >= 0 &&
                static_cast<std::size_t>(mesh_i) < obj.meshes.size()) {
                model_cfg::MeshAnimLayer layer{};
                for (++i; i < lines.size(); ++i) {
                    const auto t = trim(lines[i]);
                    if (t.empty()) continue;
                    if (t.front() == '[') {
                        --i;
                        break;
                    }
                    if (ieq(t, "origin_from_mesh")) {
                        layer.origin_from_mesh = true;
                    } else if (ieq(t, "origin_trans") && i + 3 < lines.size()) {
                        layer.has_origin_trans = true;
                        layer.origin_trans[0] = parse_f(trim(lines[++i]), 0.f);
                        layer.origin_trans[1] = parse_f(trim(lines[++i]), 0.f);
                        layer.origin_trans[2] = parse_f(trim(lines[++i]), 0.f);
                    } else if (ieq(t, "origin_rot_x") && i + 1 < lines.size()) {
                        layer.origin_rot_deg[0] = parse_f(trim(lines[++i]), 0.f);
                    } else if (ieq(t, "origin_rot_y") && i + 1 < lines.size()) {
                        layer.origin_rot_deg[1] = parse_f(trim(lines[++i]), 0.f);
                    } else if (ieq(t, "origin_rot_z") && i + 1 < lines.size()) {
                        layer.origin_rot_deg[2] = parse_f(trim(lines[++i]), 0.f);
                    } else if (ieq(t, "anim_rot") && i + 2 < lines.size()) {
                        model_cfg::MeshAnimBinding b{};
                        b.type = model_cfg::MeshAnimBindingType::rotation;
                        b.var_name = trim(lines[++i]);
                        b.scale = parse_f(trim(lines[++i]), 1.f);
                        layer.bindings.push_back(std::move(b));
                    } else if (ieq(t, "anim_trans") && i + 2 < lines.size()) {
                        model_cfg::MeshAnimBinding b{};
                        b.type = model_cfg::MeshAnimBindingType::translation;
                        b.var_name = trim(lines[++i]);
                        b.scale = parse_f(trim(lines[++i]), 1.f);
                        layer.bindings.push_back(std::move(b));
                    } else if ((ieq(t, "maxspeed") || ieq(t, "delay") || ieq(t, "offset")) &&
                               i + 1 < lines.size() && !layer.bindings.empty()) {
                        const float value = parse_f(trim(lines[++i]), 0.f);
                        auto& b = layer.bindings.back();
                        if (ieq(t, "maxspeed")) b.maxspeed = value;
                        else if (ieq(t, "delay")) b.delay = value;
                        else b.offset = value;
                    }
                }
                obj.meshes[static_cast<std::size_t>(mesh_i)].animations.push_back(std::move(layer));
                continue;
            }
            if (ieq(tok, "[mouseevent]") && i + 1 < lines.size()) {
                if (mesh_i >= 0 && static_cast<std::size_t>(mesh_i) < obj.meshes.size())
                    obj.meshes[static_cast<std::size_t>(mesh_i)].mouse_event = trim(lines[++i]);
                continue;
            }
            if (ieq(tok, "[visible]") && i + 2 < lines.size()) {
                ScoVisibleLink v{};
                v.var_name = trim(lines[i + 1]);
                v.value = parse_f(trim(lines[i + 2]), 1.f);
                v.mesh_index = mesh_i;
                obj.visible_links.push_back(std::move(v));
                i += 2;
                continue;
            }
            if (ieq(tok, "[maplight]") && i + 7 < lines.size()) {
                // x y z  r g b  radius  — wiki: RGB 0..255 or 0..1; radius metres
                ScoMapLight ml{};
                ml.position.x = parse_f(trim(lines[i + 1]), 0.f);
                ml.position.y = parse_f(trim(lines[i + 2]), 0.f);
                ml.position.z = parse_f(trim(lines[i + 3]), 0.f);
                float r = parse_f(trim(lines[i + 4]), 255.f);
                float g = parse_f(trim(lines[i + 5]), 255.f);
                float b = parse_f(trim(lines[i + 6]), 255.f);
                if (r > 1.f || g > 1.f || b > 1.f) {
                    r /= 255.f; g /= 255.f; b /= 255.f;
                }
                ml.color.x = r; ml.color.y = g; ml.color.z = b;
                ml.radius = parse_f(trim(lines[i + 7]), 10.f);
                obj.maplights.push_back(ml);
                i += 7;
                continue;
            }
            if (ieq(tok, "[light_enh]") || ieq(tok, "[light_enh_2]")) {
                ScoLightEnh L{};
                L.enh2 = ieq(tok, "[light_enh_2]");
                std::vector<std::string> vals;
                for (std::size_t j = i + 1; j < lines.size() && vals.size() < 24; ++j) {
                    const auto t = trim(lines[j]);
                    if (t.empty()) continue;
                    if (!t.empty() && t.front() == '[') break;
                    vals.push_back(t);
                    i = j;
                }
                auto fv = [&](std::size_t k, float def) { return k < vals.size() ? parse_f(vals[k], def) : def; };
                auto col = [&](float r, float g, float b) {
                    if (r > 1.f || g > 1.f || b > 1.f) {
                        r /= 255.f;
                        g /= 255.f;
                        b /= 255.f;
                    }
                    L.color.x = (std::clamp)(r, 0.f, 1.f);
                    L.color.y = (std::clamp)(g, 0.f, 1.f);
                    L.color.z = (std::clamp)(b, 0.f, 1.f);
                };
                L.position.x = fv(0, 0.f);
                L.position.y = fv(1, 0.f);
                L.position.z = fv(2, 0.f);
                if (L.enh2) {
                    // pos, dir, up, omni, rotating, colour, size, cone inner, cone outer, variable, ...
                    L.direction.x = fv(3, 0.f);
                    L.direction.y = fv(4, 0.f);
                    L.direction.z = fv(5, -1.f);
                    L.omni = fv(9, 1.f) >= 0.5f;
                    col(fv(11, 255.f), fv(12, 255.f), fv(13, 255.f));
                    L.size = fv(14, 0.2f);
                    L.inner_cone = fv(15, 0.f);
                    L.outer_cone = fv(16, 0.f);
                    if (vals.size() > 17) L.variable = vals[17];
                } else {
                    // pos, colour, size, variable, 4 values, [texture]
                    col(fv(3, 1.f), fv(4, 1.f), fv(5, 1.f));
                    L.size = fv(6, 0.2f);
                    if (vals.size() > 7) L.variable = vals[7];
                }
                L.range = (std::max)(0.3f, L.size * 2.f);
                for (const auto& v : vals) {
                    if (v.size() > 4 && (v.find(".bmp") != std::string::npos || v.find(".BMP") != std::string::npos))
                        L.bitmap = v;
                }
                if (!vals.empty()) obj.lights.push_back(std::move(L));
                continue;
            }
            // a stop or jump of the lights' cycle, wherever it is in the file; `at`: its line, moved to its last value
            const auto read_stop = [&](std::size_t& at) -> std::optional<ScoTrafficStop> {
                const auto k = trim(lines[at]);
                const bool jump = ieq(k, "[traffic_light_jump]");
                if (!jump && !ieq(k, "[traffic_light_stop]")) return std::nullopt;
                if (at + (jump ? 4 : 3) >= lines.size()) return std::nullopt;
                ScoTrafficStop st{};
                st.light = parse_i(trim(lines[at + 1]), 0);
                st.time = parse_f(trim(lines[at + 2]), 0.f);
                st.on_request = trim(lines[at + 3]) != "0"; // (OMSI: anything but "0")
                if (jump) st.jump_to = (std::max)(0.f, parse_f(trim(lines[at + 4]), 0.f));
                at += jump ? 4 : 3;
                return st;
            };
            if (const auto st = tok.size() == 20 ? read_stop(i) : std::nullopt) {
                if (obj.traffic_lights_group) obj.traffic_lights_group->stops.push_back(*st);
                else early_stops.push_back(*st);
                continue;
            }
            if (ieq(tok, "[traffic_lights_group]")) {
                ScoTrafficLightsGroup grp{};
                if (i + 1 < lines.size()) grp.cycle = parse_f(trim(lines[++i]), 0.f);
                ScoTrafficLight* cur = nullptr;
                for (std::size_t j = i + 1; j < lines.size(); ++j) {
                    const auto t = trim(lines[j]);
                    if (t.empty()) continue;
                    if (t.front() == '[' && !ieq(t, "[traffic_light]") && !ieq(t, "[phase]") &&
                        !ieq(t, "[approachdist]") && !ieq(t, "[stop]") && !ieq(t, "[traffic_light_stop]") &&
                        !ieq(t, "[traffic_light_jump]")) {
                        i = j - 1;
                        break;
                    }
                    if (ieq(t, "[traffic_light]") && j + 1 < lines.size()) {
                        ScoTrafficLight tl{};
                        tl.name = trim(lines[++j]);
                        grp.lights.push_back(std::move(tl));
                        cur = &grp.lights.back();
                        i = j;
                        continue;
                    }
                    if (ieq(t, "[phase]") && cur && j + 2 < lines.size()) {
                        ScoTrafficPhase ph{};
                        ph.phase = parse_i(trim(lines[j + 1]), 0);
                        ph.duration = parse_f(trim(lines[j + 2]), 1.f);
                        cur->phases.push_back(ph);
                        j += 2;
                        i = j;
                        continue;
                    }
                    if (ieq(t, "[approachdist]") && cur && j + 1 < lines.size()) {
                        cur->approach_dist = parse_f(trim(lines[j + 1]), 10.f);
                        ++j;
                        i = j;
                        continue;
                    }
                    if (const auto st = read_stop(j)) {
                        grp.stops.push_back(*st);
                        i = j;
                        continue;
                    }
                    i = j;
                }
                grp.stops.insert(grp.stops.begin(), early_stops.begin(), early_stops.end());
                early_stops.clear();
                if (!grp.lights.empty() || grp.cycle > 0.f) obj.traffic_lights_group = std::move(grp);
                continue;
            }
        }
    }

    log::info("sco load " + omsi::path_utf8(sco_path.filename()) + " paths=" + std::to_string(obj.paths.size()) +
              " meshes=" + std::to_string(obj.meshes.size()) +
              " strings=" + std::to_string(obj.string_var_names.size()) +
              " scripts=" + std::to_string(obj.script_files.size()) +
              " lights=" + std::to_string(obj.lights.size()) +
              " texttex=" + std::to_string(obj.text_textures.size()) +
              (obj.has_mesh_anims() ? " newanim" : "") +
              (obj.special == ScoSpecial::HelpArrow ? " helparrow" : "") +
              (obj.traffic_lights_group ? " tl_group" : "") +
              (!obj.crossing_height_deformation_mesh.empty()
                   ? (" crossing_h=" + obj.crossing_height_deformation_mesh)
                   : ""));
    obj.paths_raw = obj.paths;
    apply_crossing_height_to_sco(obj);
    auto stored = std::make_unique<SceneryObject>(std::move(obj));
    const SceneryObject* ptr = stored.get();
    {
        std::lock_guard lock(g_sco_mu);
        const auto [it, inserted] = g_sco_cache.emplace(key, std::move(stored));
        if (!inserted) return it->second.get();
    }
    return ptr;
}


void preload_scos(const std::vector<std::filesystem::path>& paths, const bool hdd_mode) {
    std::vector<std::filesystem::path> unique;
    unique.reserve(paths.size());
    std::unordered_set<std::string> seen;
    seen.reserve(paths.size() * 2);
    for (const auto& p : paths) {
        if (p.empty()) continue;
        // lexically_normal is pure string work (no disk) — avoid weakly_canonical/resolve.
        const auto k = sco_key(p);
        if (!seen.insert(k).second) continue;
        unique.push_back(p);
    }
    // Alphabetical order ≈ directory locality on HDD (same folder runs together).
    std::sort(unique.begin(), unique.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return sco_key(a) < sco_key(b);
    });
    if (unique.empty()) return;
    if (hdd_mode || unique.size() == 1) {
        for (const auto& p : unique) (void)load_sco(p);
        return;
    }
    // SSD / many cores: still sorted so cache lines of the same folder warm together.
    omsi::for_each_quiet(unique.begin(), unique.end(), [](const std::filesystem::path& p) {
        try {
            (void)load_sco(p);
        } catch (...) {
        }
    });
}

} // namespace omsi::sco
