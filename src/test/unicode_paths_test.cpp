// A game folder, a map and its files with names Windows' code page does not have. Exit code 0: all good.
//   unicode_paths_test <an empty folder to work in>
#include "editor/editor_ground.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/cfg_document.hpp"
#include "omsi/junction_gen.hpp"
#include "omsi/map_geo_tools.hpp"
#include "omsi/map_types.hpp"
#include "omsi/o3d_writer.hpp"
#include "omsi/options.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"
#include "omsi/utf8_win32.hpp"

#include <cstdio>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;
using namespace omsi;
namespace {
int bad = 0, done = 0;
void step(const std::string& of, const char* what, const std::function<bool()>& f) {
    ++done;
    try {
        if (f()) return;
        std::printf("MAL  %s: %s\n", of.c_str(), what);
    } catch (const std::exception& e) {
        std::printf("MAL  %s: %s: %s\n", of.c_str(), what, e.what());
    }
    ++bad;
}
void put(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
std::string u8(const std::u8string& s) { return {s.begin(), s.end()}; }

void game(const fs::path& base, const std::u8string& name) {
    const std::string n = u8(name);
    const fs::path omsi = base / (u8"OMSI " + name), map = omsi / "maps" / name, cfg = map / "global.cfg", tile = map / "tile_0_0.map";
    const fs::path pic = name + u8".bmp", sli = omsi / "Splines" / name / (name + u8".sli"), sco = omsi / "Sceneryobjects" / name / (name + u8".sco");
    put(omsi / "options.cfg", "[language]\r\nENG\r\n");
    put(cfg, "[name]\r\nx\r\n\r\n[friendlyname]\r\n" + n + "\r\n\r\n[groundtex]\r\ntexture\\gras.bmp\r\n\r\n\r\n10\r\n\r\n[map]\r\n0\r\n0\r\ntile_0_0.map\r\n");
    put(tile, "[version]\r\n14\r\n");
    put(sli.parent_path() / "texture" / pic, "BM");
    put(sco.parent_path() / "texture" / pic, "BM");
    put(omsi / "Texture" / pic, "BM");

    step(n, "text and back", [&] { return text_path(path_utf8(omsi)) == omsi && text_path(path_text(pic)) == pic; });
    step(n, "last map", [&] {
        options::save_editor_session(omsi, cfg, 3);
        const auto o = options::load_options(omsi);
        return fs::equivalent(o.last_map_cfg, cfg) && o.last_entrypoint_index == 3;
    });
    step(n, "open the map", [&] {
        const auto g = map::load_global_map(cfg);
        return g && g->tiles.size() == 1 && g->friendly_name == n;
    });
    step(n, "heights", [&] {
        const std::vector<float> h(61 * 61, 7.f);
        const auto got = map::write_terrain_heights(tile, h) ? editor::load_terrain_heights(tile) : std::nullopt;
        return fs::exists(map / "tile_0_0.map.terrain") && got && *got == h;
    });
    step(n, "aerial photo", [&] {
        const auto p = map::tile_aerial_jpg_path(omsi, map, tile);
        put(p, "x");
        const auto work = omsi / ".feditor" / (name + u8"_actual");
        const auto of_copy = map::find_tile_aerial_jpg(omsi, work, work / "tile_0_0.map");
        return p == omsi / "maps" / "aerials" / name / "tile_0_0.aerial.jpg" && of_copy && fs::equivalent(*of_copy, p);
    });
    step(n, "ground mask", [&] { return editor::ground_layer_mask_path(tile, 2) == map / "texture" / "map" / "tile_0_0.map.2.dds"; });
    step(n, "a texture by its name", [&] {
        const auto a = gfx::dx12::resolve_texture_path(sli, n + ".bmp", omsi), b = gfx::dx12::resolve_texture_path(omsi / "x" / "a.sco", n + ".bmp", omsi);
        return a && fs::equivalent(*a, sli.parent_path() / "texture" / pic) && b && fs::equivalent(*b, omsi / "Texture" / pic);
    });
    step(n, "a spline, saved and opened twice", [&] {
        spline::SplineDefinition d;
        spline::ProfilePoint a, b;
        a.x = -3.f, b.x = 3.f, b.uv_x = 1.f, a.y_tiling = b.y_tiling = 1.f;
        d.profiles.push_back({a, b});
        d.textures.push_back(n + ".bmp");
        d.texture_alpha.push_back(0);
        if (!spline::write_sli(d, sli)) return false;
        for (int k = 0; k < 2; ++k) {
            const auto r = spline::load_sli_shared(sli);
            if (!r || r->textures.size() != 1 || text_path(r->textures[0]) != pic || !fs::equivalent(r->sli_path, sli)) return false;
            spline::invalidate_sli_cache(sli);
        }
        return true;
    });
    step(n, "a crossing, written and opened", [&] {
        editor::JunctionResult r;
        r.mesh.vertices.resize(3);
        r.mesh.vertices[1].position[0] = 1.f, r.mesh.vertices[2].position[1] = 1.f;
        r.mesh.triangles.push_back({0, 1, 2, 0});
        editor::JunctionMaterial m;
        m.sli = sli, m.token = n + ".bmp";
        r.materials.push_back(m);
        std::string err;
        const auto made = editor::write_junction_sco(r, sco.parent_path(), n, omsi, err);
        if (made != sco || !fs::exists(sco.parent_path() / "model" / (name + u8".o3d"))) return std::printf("     %s\n", err.c_str()), false;
        const auto* s = sco::load_sco(made);
        return s && !s->meshes.empty() && fs::exists(s->meshes[0].mesh_file);
    });
}
} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) return std::printf("unicode_paths_test <empty folder>\n"), 2;
    std::printf("Windows code page %u\n", GetACP());
    const fs::path base = fs::absolute(argv[1]) / "unicode_paths";
    for (const auto* n : {u8"九龍城碼頭", u8"广州大道", u8"Σύνταγμα", u8"Централна гара", u8"Straße über", u8"新宿駅 €", u8"plain"}) {
        step(u8(n), "everything", [&] { return game(base, n), true; });
    }
    // The names as the West wrote them, byte by byte: an .o3d's goes as it is, a .sco's through the reader. In a western
    // Windows, a Chinese one (950) and one set to UTF-8 (65001) the file is the same.
    for (const bool signs : {false, true}) step("1252", signs ? "a name that is two Chinese signs too" : "textures of an .o3d and of a .sco", [&] {
        const fs::path omsi = base / u8"OMSI 九龍", sco = omsi / "Sceneryobjects" / (signs ? "b" : "a") / "a.sco", pic = signs ? L"Stra\u00DFe.bmp" : L"Stra\u00DFe \u00FCber \u00C4.bmp";
        const std::string bytes = signs ? "Stra\xDF" "e.bmp" : "Stra\xDF" "e \xFC" "ber \xC4.bmp";
        put(sco.parent_path() / "texture" / pic, "BM");
        put(sco, "[matl]\r\n" + bytes + "\r\n0\r\n");
        const auto lines = cfg::read_cfg_lines(sco);
        const auto a = gfx::dx12::resolve_texture_path(sco, bytes, omsi), b = gfx::dx12::resolve_texture_path(sco, lines.size() > 1 ? lines[1] : "", omsi);
        if (!a) std::printf("     .o3d: not found\n");
        if (!b) std::printf("     .sco: not found\n");
        return a && b && fs::equivalent(*a, sco.parent_path() / "texture" / pic) && fs::equivalent(*b, *a);
    });
    std::error_code ec;
    fs::remove_all(base, ec);
    if (bad) std::printf("%d MAL\n", bad);
    else std::printf("TODO BIEN (%d)\n", done);
    return bad ? 1 : 0;
}
