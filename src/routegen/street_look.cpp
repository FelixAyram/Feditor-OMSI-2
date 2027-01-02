#include "routegen/street_look.hpp"
#include "routegen/spline_pack.hpp"

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "routegen/city_look.hpp"
#include "routegen/omsi_textures.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <sstream>
#include <string_view>
#include <tuple>
#include <vector>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

// ---- the tiles of assets/looks/calles (AUTORES.txt there: whose photographs they are) ----

constexpr const char* kShared = "calles";
struct Known {
    const char* name;
    float metres;
    bool round;
};
constexpr Known kTiles[] = {
    {"asfalto", 6, false}, {"asfalto_nuevo", 6, false}, {"asfalto_gastado", 6, false}, {"asfalto_parchado", 6, false}, {"asfalto_viejo", 6, false}, {"hormigon_calle", 6, false},
    {"adoquin_ba", 3, false}, {"pave_paris", 3, false}, {"pave_abanico", 3, false}, {"setts_londres", 3, false}, {"setts_dublin", 2, false}, {"kostka_granitowa", 2, false},
    {"kocie_lby", 3, false}, {"sampietrini", 3, false}, {"ladrillo_calle", 2, false}, {"bloque_hormigon", 3, false}, {"hexagonos", 2, false}, {"canto_rodado", 2, false},
    {"cordon_granito", 4, false}, {"cordon_hormigon", 4, false}, {"cordon_piedra", 4, false},
    {"tapa_ba", 0.66f, true}, {"tapa_paris", 0.8f, false}, {"tapa_londres", 0.68f, false}, {"tapa_pl", 0.66f, true}, {"tapa_it", 0.7f, true}, {"desague", 0.45f, false}, {"desague_us", 0.6f, false},
}; // (any other: a sidewalk, 3.2 m)

const char* const kRoads[kTones] = {"asfalto", "asfalto_nuevo", "asfalto_gastado", "asfalto_parchado", "hormigon_calle", "asfalto_viejo"};

struct Row {
    const char* id;
    const char* side[kWalks]; // the usual one; where the photo has it yellowish, darker, light and plain, reddish, a little lighter
    const char* sett[kSetts];
    const char *kerb, *cover, *drain, *cc;
};
constexpr Row kRows[] = {
    {"ba", {"nueve_panes", "vainilla", "panes_64", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_ba", "desague", "AR"},
    {"ba_palermo", {"vainilla", "vainilla", "nueve_panes", "hormigon_vereda", "ladrillo_vereda", "panes_64"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_ba", "desague", "AR"},
    {"ba_colegiales", {"vainilla", "vainilla", "nueve_panes", "hormigon_vereda", "ladrillo_vereda", "panes_64"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_ba", "desague", "AR"},
    {"ba_solano", {"hormigon_vereda", "vainilla", "nueve_panes", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_ba", "desague", "AR"},
    {"brazil", {"hormigon_vereda", "calcada", "kostka_behaton", "hormigon_vereda", "ladrillo_vereda", "calcada"}, {"adoquin_ba", "hexagonos", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "BR"},
    {"mexico", {"hormigon_vereda", "hormigon_vereda", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "hexagonos", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague_us", "MX"},
    {"usa", {"hormigon_vereda", "hormigon_vereda", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"pave_paris", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague_us", "US"},
    {"london", {"losas_hormigon", "losas_york", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "losas_york"}, {"setts_londres", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_londres", "desague", "GB"},
    {"england", {"losas_hormigon", "losas_york", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "losas_york"}, {"setts_londres", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_londres", "desague", "GB"},
    {"ireland", {"hormigon_vereda", "losas_york", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "granito_paris"}, {"setts_dublin", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_londres", "desague", "IE"},
    {"paris", {"asfalto_vereda", "granito_paris", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "granito_paris"}, {"pave_abanico", "bloque_hormigon", "ladrillo_calle", "pave_paris"}, "cordon_granito", "tapa_paris", "desague", "FR"},
    {"france", {"asfalto_vereda", "hormigon_vereda", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "granito_paris"}, {"pave_paris", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_paris", "desague", "FR"},
    {"netherlands", {"placas_35", "placas_35", "placas_35", "losas_hormigon", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "ladrillo_calle", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "NL"},
    {"poland", {"placas_pl", "kostka_mixta", "placas_50", "hormigon_vereda", "kostka_behaton", "placas_35"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_pl", "desague", "PL"},
    {"germany", {"placas_35", "kostka_mixta", "placas_35", "losas_hormigon", "ladrillo_vereda", "granito_paris"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_pl", "desague", "DE"},
    {"italy", {"asfalto_vereda", "porfido", "asfalto_vereda", "hormigon_vereda", "porfido", "piedra_it"}, {"sampietrini", "bloque_hormigon", "ladrillo_calle", "canto_rodado"}, "cordon_piedra", "tapa_it", "desague", "IT"},
    {"spain", {"nueve_panes", "nueve_panes", "panes_64", "hormigon_vereda", "ladrillo_vereda", "granito_paris"}, {"pave_paris", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_it", "desague", "ES"},
    {"hongkong", {"kostka_behaton", "losas_hormigon", "panes_64", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_londres", "desague", "HK"},
    {"portugal", {"calcada", "calcada", "calcada", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"pave_paris", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_piedra", "tapa_it", "desague", "PT"},
    // (world_looks.inc.cpp's)
    {"china", {"kostka_behaton", "placas_35", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "placas_50"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_pl", "desague", "CN"},
    {"japan", {"placas_35", "losas_hormigon", "asfalto_vereda", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "JP"},
    {"korea", {"kostka_behaton", "ladrillo_vereda", "placas_35", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_it", "desague", "KR"},
    {"seasia", {"losas_hormigon", "kostka_mixta", "placas_35", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "VN"},
    {"south_asia", {"hormigon_vereda", "kostka_behaton", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "IN"},
    {"gulf", {"kostka_behaton", "kostka_mixta", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "AE"},
    {"maghreb", {"nueve_panes", "losas_hormigon", "panes_64", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"pave_paris", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "MA"},
    {"africa", {"hormigon_vereda", "hormigon_vereda", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "KE"},
    {"tropics", {"hormigon_vereda", "hormigon_vereda", "losas_hormigon", "hormigon_vereda", "ladrillo_vereda", "losas_hormigon"}, {"adoquin_ba", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_hormigon", "tapa_it", "desague", "JM"},
    {"alpine", {"asfalto_vereda", "asfalto_vereda", "asfalto_vereda", "losas_hormigon", "ladrillo_vereda", "granito_paris"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_pl", "desague", "AT"},
    {"austria", {"asfalto_vereda", "asfalto_vereda", "asfalto_vereda", "losas_hormigon", "ladrillo_vereda", "granito_paris"}, {"kostka_granitowa", "bloque_hormigon", "ladrillo_calle", "kocie_lby"}, "cordon_granito", "tapa_pl", "desague", "AT"},
};
const Row& row_of(const std::string& look) {
    for (const Row& r : kRows)
        if (look == r.id) return r;
    return kRows[0];
}

#include "routegen/world_streets.inc.cpp"
} // namespace

// The lines. Their periods go into 24 m, the length of a street's picture (12 m of setts: write_road looks after it).
RoadPaint paint_of(const std::string& whose) {
    RoadPaint p;
    const std::string cc = paints_like(whose);
    const auto one = [&](std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; }); };
    if (one({"GB", "IE", "AU", "NZ", "ZA"})) {
        p.dash = 2, p.gap = 4, p.mid_dash = 4, p.mid_gap = 2, p.quiet_mid = 0, p.main_mid = 2, p.edge_rank = 3;
        p.kerb_yellow = one({"GB", "IE"}) ? 1 : 0;
        p.bus_near = "LANE", p.bus_far = "BUS", p.bus_yellow = false, p.bus_red = cc == "GB", p.bike_red = cc == "IE";
    } else if (cc == "HK") { // (Britain's, as they were when it was theirs)
        p.dash = 1, p.gap = 5, p.mid_dash = 4, p.mid_gap = 2, p.quiet_mid = 1, p.main_mid = 2, p.edge_rank = 3, p.kerb_yellow = 2;
        p.bus_near = "LANE", p.bus_far = "BUS", p.bus_yellow = false, p.bus_red = false;
    } else if (one({"FR", "LU", "BE"})) {
        p.dash = 3, p.gap = 9, p.mid_dash = 3, p.mid_gap = 9, p.quiet_mid = 0, p.main_mid = 1, p.edge_rank = 3;
        p.bus_near = "BUS", p.bus_far = "", p.bus_yellow = false, p.bus_red = false, p.bike_red = cc == "BE";
    } else if (one({"IT", "SM", "MT", "GR", "CY", "TR", "HR", "AL", "ME"})) {
        p.dash = 3, p.gap = 3, p.quiet_mid = 0, p.main_mid = 1, p.edge_rank = 1;
        p.bus_near = "BUS", p.bus_far = "", p.bus_red = false, p.bike_red = true;
    } else if (one({"ES", "AD", "PT"})) {
        p.dash = 2, p.gap = 4, p.mid_dash = 2, p.mid_gap = 4, p.quiet_mid = 0, p.main_mid = 1, p.edge_rank = 3;
        p.bus_near = "BUS", p.bus_far = "", p.bus_yellow = false, p.bus_red = false, p.bike_red = cc == "ES";
    } else if (one({"DE", "AT", "CH", "LI", "DK", "SE", "NO", "FI", "NL"})) {
        p.dash = 4, p.gap = 8, p.mid_dash = 4, p.mid_gap = 8, p.quiet_mid = 0, p.main_mid = 2, p.edge_rank = 3;
        p.bus_near = "BUS", p.bus_far = "", p.bus_yellow = cc == "CH", p.bus_red = false, p.bike_red = cc != "DK";
    } else if (one({"PL", "CZ", "SK", "HU", "SI", "RS", "BA", "MK", "RO", "BG", "MD", "UA", "BY", "LT", "LV", "EE", "RU"})) {
        p.dash = 2, p.gap = 4, p.mid_dash = 2, p.mid_gap = 4, p.quiet_mid = 0, p.main_mid = 2, p.edge_rank = 3;
        p.bus_near = "BUS", p.bus_far = "", p.bus_yellow = false, p.bus_red = false, p.bike_red = true;
    } else if (one({"US", "CA"})) {
        p.dash = 3, p.gap = 9, p.bus_near = "BUS", p.bus_far = "ONLY", p.bus_yellow = false;
    } else if (cc == "BR") {
        p.dash = 2, p.gap = 4, p.bus_near = "ONIBUS", p.bus_far = "", p.bus_yellow = false, p.bus_red = false, p.bike_red = true;
    } else if (cc == "MX") {
        p.dash = 3, p.gap = 5;
    } else {
        world_paint(cc, p);
    }
    return p;
}


bool contains_ci(std::string text, std::string_view needle) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::string lower_needle(needle);
    for (char& c : lower_needle) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text.find(lower_needle) != std::string::npos;
}

bool road_spline_name(const fs::path& path) {
    const std::string name = path_utf8(path.stem());
    if (contains_ci(name, "barrier") || contains_ci(name, "fence") || contains_ci(name, "wall") ||
        contains_ci(name, "sidewalk") || contains_ci(name, "pedestrian") || contains_ci(name, "rail")) return false;
    return contains_ci(name, "road") || contains_ci(name, "street") || contains_ci(name, "asphalt") ||
           contains_ci(name, "lane") || contains_ci(name, "highway") || contains_ci(name, "tolo");
}

std::optional<fs::path> hk_texture_path(const fs::path& sli, const std::string& texture, const fs::path& root) {
    std::error_code ec;
    fs::path path = (sli.parent_path() / fs::u8path(texture)).lexically_normal();
    if (!fs::is_regular_file(path, ec)) {
        const auto resolved = gfx::dx12::resolve_texture_path(sli, texture, root);
        if (!resolved) return std::nullopt;
        path = *resolved;
    }
    const fs::path splines = fs::weakly_canonical(root / "Splines", ec);
    if (ec) return std::nullopt;
    path = fs::weakly_canonical(path, ec);
    if (ec) return std::nullopt;
    const fs::path relative = path.lexically_relative(splines);
    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") return std::nullopt;
    return path;
}

std::optional<HkRoadMaterial> hk_material_from_sli(const fs::path& path, const fs::path& root) {
    const auto def = spline::load_sli_shared(path);
    if (!def || def->profiles.empty() || def->textures.empty()) return std::nullopt;

    int lanes = 0;
    for (const auto& p : def->paths)
        if (!p.secondary && p.typ == 0) lanes += (std::max)(1, static_cast<int>(std::lround(p.width / 3.2f)));
    if (lanes == 0 && !road_spline_name(path)) return std::nullopt;

    struct MaterialSpan {
        double width = 0;
        double tiling = 0;
    };
    std::map<int, MaterialSpan> material_spans;
    double total_width = 0, road_width = 0;
    int profile_count = 0;
    for (const auto& profile : def->profiles) {
        if (profile.size() < 2) continue;
        double profile_left = profile.front().x, profile_right = profile.front().x;
        for (const auto& point : profile) {
            profile_left = (std::min)(profile_left, static_cast<double>(point.x));
            profile_right = (std::max)(profile_right, static_cast<double>(point.x));
        }
        road_width += profile_right - profile_left;
        ++profile_count;
        for (std::size_t i = 1; i < profile.size(); ++i) {
            const int material = profile[i].material_id;
            if (material < 0 || static_cast<std::size_t>(material) >= def->textures.size()) continue;
            const double width = std::fabs(profile[i].x - profile[i - 1].x);
            if (width <= 0.001) continue;
            auto& span = material_spans[material];
            span.width += width;
            span.tiling += width * std::fabs(profile[i].y_tiling);
            total_width += width;
        }
    }
    if (material_spans.empty() || total_width <= 0 || profile_count == 0) return std::nullopt;
    const auto main = std::max_element(material_spans.begin(), material_spans.end(), [](const auto& a, const auto& b) {
        return a.second.width < b.second.width;
    });
    if (main->second.width < 3.f || main->second.width > 60.f || main->second.width < total_width * 0.25) return std::nullopt;

    const auto texture = hk_texture_path(path, def->textures[static_cast<std::size_t>(main->first)], root);
    if (!texture) return std::nullopt;
    const double y_tiling = main->second.tiling / main->second.width;
    const float metres = y_tiling > 0.0001 ? static_cast<float>((std::clamp)(1.0 / y_tiling, 0.25, 100.0)) : 6.f;
    return HkRoadMaterial{path, StreetTile{*texture, metres, true, false}, lanes, static_cast<float>(road_width / profile_count)};
}

std::vector<HkRoadMaterial> scan_hk_materials(const fs::path& root, const std::function<bool()>& stop) {
    std::vector<HkRoadMaterial> out;
    const fs::path splines = root / "Splines";
    for (const fs::path& relative : {fs::path("CDLX") / "Misc", fs::path("kelvin1324"), fs::path("STN"),
                                     fs::path("TaiPoProject_Highway"), fs::path("taxidriverhk_nopaths")}) {
        std::error_code ec;
        const fs::path dir = splines / relative;
        if (!fs::is_directory(dir, ec)) continue;
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
        while (!ec && it != end) {
            if (stop && stop()) return out;
            std::error_code file_ec;
            if (it->is_regular_file(file_ec) && contains_ci(path_utf8(it->path().extension()), ".sli"))
                if (auto material = hk_material_from_sli(it->path(), root)) out.push_back(std::move(*material));
            it.increment(ec);
        }
    }
    std::sort(out.begin(), out.end(), [](const HkRoadMaterial& a, const HkRoadMaterial& b) { return a.source_sli < b.source_sli; });
    return out;
}

std::shared_ptr<const std::vector<HkRoadMaterial>> hk_material_catalog(const fs::path& root, const std::function<bool()>& stop) {
    static std::mutex mu;
    static std::map<fs::path, std::shared_ptr<const std::vector<HkRoadMaterial>>> cache;
    const fs::path key = root.lexically_normal();
    {
        std::lock_guard<std::mutex> lk(mu);
        if (const auto it = cache.find(key); it != cache.end()) return it->second;
    }
    auto found = std::make_shared<const std::vector<HkRoadMaterial>>(scan_hk_materials(root, stop));
    if (stop && stop()) return found;
    std::lock_guard<std::mutex> lk(mu);
    return cache.try_emplace(key, found).first->second;
}

bool has_longitudinal_marking(const fs::path& file) {
    static std::mutex mu;
    static std::map<fs::path, bool> cache;
    {
        std::lock_guard<std::mutex> lk(mu);
        if (const auto it = cache.find(file); it != cache.end()) return it->second;
    }
    const Image image = load_image(file);
    bool marked = true;
    if (image.ok() && image.h > 0 && image.bgr.size() >= static_cast<std::size_t>(image.w) * static_cast<std::size_t>(image.h) * 3) {
        marked = false;
        int marked_columns = 0;
        for (int x = 0; x < image.w; ++x) {
            int bright = 0;
            for (int y = 0; y < image.h; ++y) {
                const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.w) + static_cast<std::size_t>(x)) * 3;
                const int b = image.bgr[at], g = image.bgr[at + 1], r = image.bgr[at + 2];
                if ((r > 205 && g > 205 && b > 185) || (r > 165 && g > 125 && b < 115)) ++bright;
            }
            if (bright * 10 >= image.h * 6) ++marked_columns;
        }
        marked = marked_columns >= (std::max)(1, image.w / 256);
    }
    std::lock_guard<std::mutex> lk(mu);
    cache.try_emplace(file, marked);
    return marked;
}


std::span<const BrushStroke> road_strokes(char c) { return c > 0 && c < kBrushes ? kBrush[static_cast<std::size_t>(c)] : std::span<const BrushStroke>{}; }

bool yellow_middle(const std::string& of, double lon) {
    std::string cc = of;
    for (char& c : cc) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    if (among(cc, "JP KR CN KP TW TH VN PH")) return true;
    return lon < -30.0 && !among(cc, "GP MQ GF PM BL MF GL FK PF"); // (the Americas, but where France, Denmark or Britain paints)
}

std::string stop_word(const std::string& of) {
    std::string cc = of;
    for (char& c : cc) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    if (among(cc, "AR BO BR CL CO CU DO EC PE PR PY UY VE")) return "PARE";
    if (among(cc, "MX GT HN SV NI CR PA")) return "ALTO";
    if (cc == "TR") return "DUR";
    if (among(cc, "MY BN")) return "BERHENTI";
    if (cc == "JP") return "\xE6\xAD\xA2\xE3\x81\xBE\xE3\x82\x8C"; // tomare
    if (among(cc, "KR KP")) return "\xEC\xA0\x95\xEC\xA7\x80";    // jeongji
    if (among(cc, "CN TW MO")) return "\xE5\x81\x9C";                // ting
    if (cc == "TH") return "\xE0\xB8\xAB\xE0\xB8\xA2\xE0\xB8\xB8\xE0\xB8\x94"; // yut
    if (among(cc, "SA AE QA KW BH OM YE EG JO SY IQ LY SD")) return "\xD9\x82\xD9\x81"; // qif
    return "STOP";
}

std::string road_word(const std::string& cc) {
    const std::string w = stop_word(cc);
    if (w == stop_word("JP")) return {bTo, bMa, bRe};
    if (w == stop_word("KR")) return {bJeong, bJi};
    if (w == stop_word("CN")) return {bTing};
    return std::all_of(w.begin(), w.end(), [](char c) { return c >= 'A' && c <= 'Z'; }) ? w : "STOP";
}

std::vector<std::vector<V2d>> road_quads(const std::string& word, double lane) {
    std::vector<std::vector<V2d>> out;
    const int n = static_cast<int>(word.size());
    if (!n) return out;
    const bool down = n > 2; // (Japan's three stand one over the other, the first the farthest)
    const double wide = (std::min)(lane * 0.78, n == 2 ? 2.2 : 1.5) / (down ? 1 : n) - (n == 2 ? 0.15 : 0.0), tall = down ? 1.45 : 2.3, pen = 0.085;
    for (int i = 0; i < n; ++i) {
        const double cx = down ? 0.0 : (i - (n - 1) * 0.5) * (wide + 0.15), cy = down ? ((n - 1) * 0.5 - i) * (tall + 0.25) : 0.0;
        for (const BrushStroke& s : road_strokes(word[static_cast<std::size_t>(i)])) {
            const V2d a{cx + (s.x0 / 10 - 0.5) * wide, cy + (0.5 - s.y0 / 10) * tall}, b{cx + (s.x1 / 10 - 0.5) * wide, cy + (0.5 - s.y1 / 10) * tall};
            const V2d u = norm(b - a) * (pen * 0.8), r = right_of(norm(b - a)) * pen;
            out.push_back({a - u + r, b + u + r, b + u - r, a - u - r});
        }
    }
    return out;
}

namespace {


fs::path folder(const std::string& id) {
    CityLook l;
    l.id = id;
    return look_dir(l);
}
StreetTile tile_at(const fs::path& dir, const std::string& name) {
    StreetTile t;
    std::error_code ec;
    const fs::path f = dir.empty() ? fs::path{} : dir / fs::u8path(name + ".jpg");
    if (f.empty() || !fs::is_regular_file(f, ec)) return t;
    t.file = f, t.metres = 3.2f;
    for (const Known& k : kTiles)
        if (name == k.name) t.metres = k.metres, t.round = k.round;
    return t;
}
StreetTile tile_of(const CityLook& l, const std::string& name) { // the look's own, else the one all of them share
    StreetTile t = tile_at(look_dir(l), name);
    return t.ok() ? t : tile_at(folder(kShared), name);
}

// every piece of a style, by the name it has in f4_calles.txt
template <class S, class F> void each_piece(S& s, F&& f) {
    for (int i = 0; i < kTones; ++i) f("calzada", i, s.road[i]);
    for (int i = 0; i < kWalks; ++i) f("vereda", i, s.side[i]);
    for (int i = 0; i < kSetts; ++i) f("adoquin", i, s.sett[i]);
    f("hormigon", 0, s.concrete), f("cordon", 0, s.kerb), f("tapa", 0, s.cover), f("desague", 0, s.drain);
}

constexpr const char* kKept = "f4_calles.txt";

} // namespace

std::shared_ptr<const TilePicture> StreetStyle::picture(const StreetTile& t, double px_per_m) const {
    if (!t.ok()) return nullptr;
    const std::string key = path_utf8(t.file);
    std::lock_guard<std::mutex> lk(mu_);
    auto& full = seen_[{key, 0}];
    if (!full) {
        auto p = std::make_shared<TilePicture>();
        p->im = load_image(t.file);
        double c[3] = {};
        for (std::size_t i = 0; i + 2 < p->im.bgr.size(); i += 3)
            for (std::size_t k = 0; k < 3; ++k) c[k] += p->im.bgr[i + k];
        const double n = (std::max)(1.0, static_cast<double>(p->im.bgr.size() / 3));
        p->mean = {static_cast<float>(c[2] / n), static_cast<float>(c[1] / n), static_cast<float>(c[0] / n)};
        if (!p->im.ok()) log::warn("routegen: cannot read " + key);
        full = p;
    }
    if (!full->im.ok()) return nullptr;
    auto last = full;
    double d = static_cast<double>(full->im.h) / (std::max)(0.05, static_cast<double>(t.metres));
    for (int lv = 1; lv <= 5 && d * 0.5 >= px_per_m * 0.85 && last->im.w >= 16 && last->im.h >= 16; ++lv, d *= 0.5) {
        auto& q = seen_[{key, lv}];
        if (!q) {
            auto p = std::make_shared<TilePicture>();
            p->mean = last->mean, p->im = half_image(last->im, last->im.w / 2);
            q = p;
        }
        last = q;
    }
    return last;
}

std::shared_ptr<const StreetStyle> street_style(const std::string& cc, double lat, double lon, int source, const fs::path& omsi_root, const std::function<bool()>& stop) {
    const CityLook& l = look_of(cc, lat, lon);
    const bool hk = cc == "hk" || cc == "HK"; // (no look of its own: its buildings are another's)
    const Row& r = row_of(hk ? "hongkong" : l.id);
    auto s = std::make_shared<StreetStyle>();
    s->look = l.id, s->cc = cc.size() == 2 ? cc : std::string(r.cc);
    for (char& c : s->cc) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    s->source = (std::clamp)(source, 0, 2), s->root = omsi_root;
    s->paint = paint_of(s->cc);
    for (int i = 0; i < kTones; ++i) s->road[i] = tile_of(l, kRoads[i]);
    for (int i = 0; i < kWalks; ++i) s->side[i] = tile_of(l, r.side[i]);
    for (int i = 0; i < kSetts; ++i) s->sett[i] = tile_of(l, r.sett[i]);
    s->concrete = s->road[4];
    s->kerb = tile_of(l, r.kerb), s->cover = tile_of(l, r.cover), s->drain = tile_of(l, r.drain);
    if (l.id == "italy" && lat > 43.6) // (the north: small cubes of stone; the sampietrini are Rome's)
        if (const StreetTile t = tile_of(l, "kostka_granitowa"); t.ok()) s->sett[0] = t;
    // what the look itself names goes before
    for (const auto& [name, t] : {std::pair{&l.road, &s->road[0]}, std::pair{&l.side, &s->side[0]}, std::pair{&l.cobble, &s->sett[0]}, std::pair{&l.kerb, &s->kerb}})
        if (!name->empty() && !hk)
            if (const StreetTile own = tile_of(l, *name); own.ok()) *t = own;

    int missing = 0, game = 0;
    for (const StreetTile& t : s->road) missing += !t.ok();
    for (const StreetTile& t : s->side) missing += !t.ok();
    for (const StreetTile& t : s->sett) missing += !t.ok();
    if ((s->source != 0 || missing > 0) && !omsi_root.empty()) {
        const auto all = game_textures(omsi_root, stop);
        std::vector<const GameTexture*> taken;
        const Palette usual;
        // all of them, or (both kinds) every other one, where the game has one much like it
        const auto from_game = [&](StreetTile& t, int i, GameTexture::Kind k, Rgb want) {
            if (t.ok() && (s->source == 0 || (s->source == 2 && i % 2 == 0))) return;
            const float most = t.ok() && s->source == 2 ? 45.f : 110.f;
            const GameTexture* g = nearest_game_texture(*all, k, want, taken, most);
            if (!g) g = nearest_game_texture(*all, k, want, {}, most); // (rather the same one twice)
            if (!g) return;
            t = StreetTile{omsi_root / fs::u8path(g->path), g->metres, true, false};
            taken.push_back(g), ++game;
        };
        for (int i = 0; i < kTones; ++i) from_game(s->road[i], i, i == 4 ? GameTexture::concrete : GameTexture::asphalt, usual.road[i]);
        for (int i = 0; i < kWalks; ++i) from_game(s->side[i], i, GameTexture::sidewalk, usual.side[i]);
        for (int i = 0; i < kSetts; ++i) from_game(s->sett[i], i, GameTexture::setts, i == 2 ? Rgb{128, 84, 70} : i == 1 ? Rgb{150, 148, 143} : Rgb{122, 117, 111});
        s->concrete = s->road[4];
        if (s->source == 1) s->cover = s->drain = StreetTile{};
    }
    if (s->cc == "HK") {
        if (!omsi_root.empty()) s->hk_road_materials = *hk_material_catalog(omsi_root, stop);
        if (const StreetTile material = hk_road_material(*s, 2, 7.5f); material.ok()) s->road[0] = material;
        if (s->hk_road_materials.empty()) log::warn("routegen: no usable road materials found in the installed HK spline libraries");
    }
    bool any = false;
    each_piece(*s, [&](const char*, int, const StreetTile& t) { any = any || t.ok(); });
    log::info("routegen: streets like " + s->look + " (" + s->cc + "), textures " + std::to_string(s->source) + ", " + std::to_string(game) + " of the game's" + (any ? "" : ": no tiles, all drawn"));
    return any ? s : nullptr;
}

StreetTile hk_road_material(const StreetStyle& style, int lanes, float width) {
    static std::mutex mu;
    static std::map<std::tuple<fs::path, int, int>, StreetTile> cache;
    const auto key = std::make_tuple(style.root.lexically_normal(), lanes, static_cast<int>(std::lround(width * 10.f)));
    {
        std::lock_guard<std::mutex> lk(mu);
        if (const auto it = cache.find(key); it != cache.end()) return it->second;
    }
    std::vector<const HkRoadMaterial*> candidates;
    candidates.reserve(style.hk_road_materials.size());
    for (const auto& material : style.hk_road_materials)
        if (material.tile.ok()) candidates.push_back(&material);
    std::stable_sort(candidates.begin(), candidates.end(), [&](const HkRoadMaterial* a, const HkRoadMaterial* b) {
        const auto score = [&](const HkRoadMaterial* material) {
            const float lane_gap = material->lanes > 0 ? static_cast<float>(std::abs(material->lanes - lanes)) * 2.f : 3.f;
            return std::fabs(material->width - width) + lane_gap;
        };
        return score(a) < score(b);
    });
    StreetTile selected;
    for (const HkRoadMaterial* material : candidates)
        if (!has_longitudinal_marking(material->tile.file)) {
            selected = material->tile;
            break;
        }
    std::lock_guard<std::mutex> lk(mu);
    return cache.try_emplace(key, selected).first->second;
}

std::shared_ptr<const StreetStyle> with_walk(const std::shared_ptr<const StreetStyle>& s, const fs::path& omsi_root, const fs::path& file, float metres) {
    std::error_code ec;
    if (file.empty() || read_any_picture(file).w < 1) return s;
    fs::path at = file;
    const auto rel = file.lexically_relative(omsi_root);
    if (rel.empty() || *rel.begin() == "..") {
        const auto dir = omsi_root / ".feditor" / "propias";
        fs::create_directories(dir, ec);
        at = dir / file.filename();
        if (!fs::equivalent(file, at, ec)) {
            fs::copy_file(file, at, fs::copy_options::overwrite_existing, ec);
            if (ec) return s;
        }
    }
    auto o = std::make_shared<StreetStyle>();
    if (s) {
        o->look = s->look, o->cc = s->cc, o->source = s->source, o->paint = s->paint;
        std::copy(std::begin(s->road), std::end(s->road), o->road);
        std::copy(std::begin(s->sett), std::end(s->sett), o->sett);
        o->concrete = s->concrete, o->kerb = s->kerb, o->cover = s->cover, o->drain = s->drain;
    }
    o->root = omsi_root, o->own_walk = true;
    for (auto& t : o->side) t = StreetTile{at, (std::clamp)(metres, 0.2f, 20.f), true, false};
    return o;
}

bool keep_style(const fs::path& dir, const StreetStyle& s) {
    std::ofstream o(dir / kKept, std::ios::binary | std::ios::trunc);
    o << "calles 1\naspecto " << s.look << ' ' << s.cc << ' ' << s.source << '\n';
    each_piece(s, [&](const char* what, int i, const StreetTile& t) {
        if (!t.ok()) return;
        // (a look's by its folder, one of the game's by its place in it: the map may be opened on another computer)
        const std::string at = t.game ? "$" + path_utf8(t.file.lexically_relative(s.root)) : "@" + path_utf8(t.file.parent_path().filename()) + "/" + path_utf8(t.file.stem());
        o << "pieza " << what << ' ' << i << ' ' << t.metres << ' ' << (t.round ? 1 : 0) << ' ' << at << '\n';
    });
    if (s.cc == "HK" && !s.hk_road_materials.empty()) {
        std::ofstream credits(dir / "f4_hk_material_credits.txt", std::ios::binary | std::ios::trunc);
        credits << "Attribution for HK spline libraries considered during map generation. Only matching material textures are baked.\n"
                   "CDLX/Misc - CDLX: https://cdlbt.co/\n"
                   "kelvin1324 - kelvin1324: https://www.facebook.com/OMSI2.NTEast/\n"
                   "STN - Tomlee721 Studio; edited by kelvin1324: https://www.facebook.com/OMSI2.NTEast/\n"
                   "TaiPoProject_Highway - ATR7-Hv7287/kelvin1324: https://www.facebook.com/OMSI2.NTEast/\n"
                   "taxidriverhk_nopaths - taxidriverhk (3ASV444): https://taxidriverhk.com/omsi\n";
        if (!credits) log::warn("routegen: could not write HK spline material credits");
    }
    return static_cast<bool>(o);
}

std::shared_ptr<const StreetStyle> kept_style(const fs::path& dir) {
    std::ifstream in(dir / kKept, std::ios::binary);
    std::string l;
    if (!in || !std::getline(in, l) || l.rfind("calles 1", 0) != 0) return nullptr;
    auto s = std::make_shared<StreetStyle>();
    s->root = dir.parent_path().parent_path(); // (<OMSI>\Splines\<library>)
    while (std::getline(in, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        std::istringstream f(l);
        std::string key, what, at;
        f >> key;
        if (key == "aspecto") f >> s->look >> s->cc >> s->source;
        if (key != "pieza") continue;
        int i = 0, round = 0;
        float metres = 0;
        if (!(f >> what >> i >> metres >> round) || !std::getline(f >> std::ws, at) || at.size() < 2 || !(metres > 0.05f)) continue;
        StreetTile t;
        std::error_code ec;
        if (at[0] == '$') {
            t.file = s->root / fs::u8path(at.substr(1)), t.game = true;
            if (at.find("..") != std::string::npos || !fs::is_regular_file(t.file, ec)) continue; // (only what lies in the game's folder)
        } else if (const auto cut = at.find('/'); at[0] == '@' && cut != std::string::npos && at.find("..") == std::string::npos) {
            t = tile_at(folder(at.substr(1, cut - 1)), at.substr(cut + 1));
            if (!t.ok()) continue;
        } else {
            continue;
        }
        t.metres = metres, t.round = round != 0;
        each_piece(*s, [&](const char* name, int k, StreetTile& to) {
            if (k == i && what == name) to = t;
        });
    }
    s->paint = paint_of(s->cc);
    if (s->cc == "HK" && !s->root.empty()) s->hk_road_materials = *hk_material_catalog(s->root, {});
    return s;
}

int paving_tone(const StreetStyle* st, const Tags& t, const RoadClass& c, int seen) {
    if (c.bus_lane || c.bike) return 0;
    if (c.surf == 0) return (std::clamp)(seen, 0, kTones - 1);
    if (c.surf != 1 || !st) return 0;
    const std::string& s = tag(t, "surface");
    const auto starts = [&](const char* k) { return s.rfind(k, 0) == 0; };
    return starts("paving_stones") ? 1 : starts("brick") ? 2 : starts("unhewn_cobblestone") ? 3 : 0;
}

void street_guess(const StreetStyle& st, const Tags& t, const std::string& name, RoadClass& c) {
    if (c.bus_lane || c.bike) return;
    unsigned h = 2166136261u;
    for (const char ch : name) h = (h ^ static_cast<unsigned char>(ch)) * 16777619u;
    const int d = static_cast<int>((h ^ (h >> 15)) % 10);
    // main roads are laid anew more often than side streets
    int tone = c.rank >= 3 ? 1 : c.rank == 2 ? (d < 3 ? 1 : 0) : c.rank == 1 ? (d < 6 ? 0 : 2) : d < 4 ? 0 : d < 7 ? 2 : d < 9 ? 3 : 5;
    if (st.paint.worn > 0) tone = c.rank >= 3 ? 0 : c.rank == 2 ? (d < 6 ? 0 : 2) : c.rank == 1 ? (d < 3 ? 0 : d < 8 ? 2 : 3) : d < 2 ? 0 : d < 5 ? 2 : d < 8 ? 3 : 5;
    if (st.paint.worn < 0) tone = c.rank >= 2 ? 1 : c.rank == 1 ? (d < 5 ? 1 : 0) : d < 6 ? 0 : d < 8 ? 1 : 2;
    const std::string& s = tag(t, "smoothness");
    if (s == "excellent") tone = 1;
    else if (s == "bad" || s == "very_bad" || s == "horrible") tone = 3;
    c.tone = paving_tone(&st, t, c, tone);
    if (c.side_dm() <= 0) {
        c.walk = 0;
        return;
    }
    const int e = static_cast<int>((h ^ (h >> 11)) / 7 % 10);
    c.walk = e < 6 ? 0 : e < 8 ? 5 : e < 9 ? 2 : 3;
    for (const char* key : {"sidewalk:surface", "sidewalk:both:surface", "sidewalk:left:surface", "sidewalk:right:surface"}) {
        const std::string& q = tag(t, key);
        if (q == "concrete" || q == "asphalt") c.walk = 3;
        else if (q == "sett" || q == "bricks" || q == "unhewn_cobblestone") c.walk = 4;
        else if (q == "concrete:plates" || q == "paving_stones") c.walk = 5;
    }
}

std::string street_tile(int surf, int tone) {
    if (surf == 1) return tone > 0 && tone < kSetts ? "f4_adoquin_" + std::to_string(tone) + ".dds" : "f4_adoquin.bmp";
    return surf == 2 ? "f4_calle_hormigon.bmp" : surf == 3 ? "f4_tierra.bmp" : road_tile(tone);
}

} // namespace omsi::routegen
