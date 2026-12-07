// Junction generator check (not shipped): builds a 4-way crossing, a T of two road widths and a roundabout
// from real .sli files and verifies the [path] network: every link starts on an incoming lane's mouth (or the
// end of another junction path), ends on an outgoing lane's mouth (or the start of another), never on its own
// arm, and the .sco it writes reads back with the same paths.
#include "omsi/junction_gen.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/spline_types.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <filesystem>
#include <string>
#include <vector>

using namespace omsi;

namespace {

map::SplineInst road(const std::filesystem::path& sli, float x, float y, float heading_deg, float len, bool mirror,
                     std::int32_t id) {
    map::SplineInst s{};
    s.sli_path = sli;
    s.id = id;
    s.position = {x, y, 0.f, 0.f};
    s.heading_deg = heading_deg;
    s.length = len;
    s.mirror = mirror;
    return s;
}

struct End {
    float x, y, z;
};

End path_end(const editor::JunctionPath& p, float cx, float cy, float cz) {
    sco::ScoPath sp{};
    sp.x = p.x;
    sp.y = p.y;
    sp.z = p.z;
    sp.heading_deg = p.heading_deg;
    sp.radius = p.radius;
    sp.length = p.length;
    sp.grad_start = p.grad_start;
    sp.grad_end = p.grad_end;
    auto mini = sco::sco_path_to_spline_inst(sp);
    const auto e = spline::evaluate_spline(mini, mini.length);
    return {e.x + cx, e.y + cy, e.z + cz};
}

// lane mouths of the arms: (x, y, z, spline id)
struct Mouth {
    float x, y, z;
    std::int32_t id;
    int typ;
};

std::vector<Mouth> mouths(const std::vector<map::SplineInst>& sps) {
    std::vector<Mouth> out;
    for (const auto& s : sps) {
        const auto def = spline::load_sli_shared(s.sli_path);
        if (!def) continue;
        for (float along : {0.f, s.length})
            for (const auto& p : def->paths) {
                const auto e = spline::evaluate_spline(s, along, p.lateral, p.height);
                out.push_back({e.x, e.y, e.z, s.id, p.typ});
            }
    }
    return out;
}

int check(const char* name, const std::vector<map::SplineInst>& sps, const std::filesystem::path& root,
          editor::JunctionParams prm, const std::filesystem::path& out_dir) {
    const auto r = editor::build_junction(sps, root, prm);
    std::printf("== %s\n", name);
    if (!r.error.empty()) {
        std::printf("  ERROR %s\n", r.error.c_str());
        return 1;
    }
    for (const auto& w : r.warnings) std::printf("  warn: %s\n", w.c_str());
    std::printf("  arms %zu  car links %d  ped corners %d  paths %zu  tris %zu  rh=%d  Rcorner %.2f  Rring %.2f\n",
                r.arms.size(), r.car_links, r.ped_links, r.paths.size(), r.mesh.triangles.size(), r.right_hand ? 1 : 0,
                r.corner_radius_used, r.ring_radius_used);
    for (const auto& a : r.arms)
        std::printf("    arm %d %s in %d out %d ped %d road %.2f sw %.2f/%.2f\n", a.spline_id, a.sli_name.c_str(), a.lanes_in,
                    a.lanes_out, a.peds, a.road_width, a.sidewalk_left, a.sidewalk_right);
    const auto ms = mouths(sps);
    int bad = 0;
    auto near_pt = [](float ax, float ay, float az, float bx, float by, float bz, float tol) {
        return std::fabs(ax - bx) < tol && std::fabs(ay - by) < tol && std::fabs(az - bz) < 0.05f;
    };
    const float tol = 0.03f;
    for (std::size_t i = 0; i < r.paths.size(); ++i) {
        const auto& p = r.paths[i];
        const float sx = p.x + r.cx, sy = p.y + r.cy, sz = p.z + r.cz;
        const End e = path_end(p, r.cx, r.cy, r.cz);
        int start_mouth = -1, end_mouth = -1;
        for (const auto& m : ms) {
            if (m.typ != p.typ) continue;
            if (near_pt(sx, sy, sz, m.x, m.y, m.z, tol)) start_mouth = m.id;
            if (near_pt(e.x, e.y, e.z, m.x, m.y, m.z, tol)) end_mouth = m.id;
        }
        bool start_chain = false, end_chain = false;
        for (std::size_t j = 0; j < r.paths.size(); ++j) {
            if (j == i) continue;
            const auto& q = r.paths[j];
            const End qe = path_end(q, r.cx, r.cy, r.cz);
            if (near_pt(sx, sy, sz, qe.x, qe.y, qe.z, tol)) start_chain = true;
            if (near_pt(e.x, e.y, e.z, q.x + r.cx, q.y + r.cy, q.z + r.cz, tol)) end_chain = true;
        }
        const bool ok_s = start_mouth >= 0 || start_chain;
        const bool ok_e = end_mouth >= 0 || end_chain;
        const bool same_arm = start_mouth >= 0 && end_mouth >= 0 && start_mouth == end_mouth && p.typ == 0;
        if (!ok_s || !ok_e || same_arm || !std::isfinite(p.length) || p.length <= 0.f) {
            ++bad;
            std::printf("  BAD path %zu typ %d start(%.2f,%.2f,%.2f)%s end(%.2f,%.2f,%.2f)%s%s R %.2f L %.2f\n", i, p.typ, sx, sy, sz,
                        ok_s ? "" : " [loose]", e.x, e.y, e.z, ok_e ? "" : " [loose]", same_arm ? " SAME ARM" : "", p.radius,
                        p.length);
        }
    }
    std::printf("  off-road car links %d\n", r.off_road_paths);
    for (std::size_t i = 0; i < r.materials.size(); ++i)
        std::printf("    mat %zu: %s %s\n", i, r.materials[i].file.empty() ? r.materials[i].token.c_str() : r.materials[i].file.string().c_str(),
                    r.materials[i].generated.c_str());
    for (const auto& a : r.arms)
        if (!a.moves.empty()) {
            std::printf("    arm %d moves (kerb side first):", a.spline_id);
            for (auto m : a.moves) std::printf(" %s%s%s", (m & editor::kMoveKerb) ? "K" : "", (m & editor::kMoveStraight) ? "S" : "",
                                               (m & editor::kMoveAcross) ? "A" : "");
            std::printf("\n");
        }
    if (r.off_road_paths > 0) ++bad;
    if (prm.kind == 1) {
        // round the ring: from every entry, every other road's exit comes before its own (no lap for a turn)
        const std::size_t np = r.paths.size();
        std::vector<End> ends(np);
        for (std::size_t i = 0; i < np; ++i) ends[i] = path_end(r.paths[i], r.cx, r.cy, r.cz);
        auto mouth_at = [&](float x, float y, float z) {
            for (const auto& m : ms)
                if (m.typ == 0 && near_pt(x, y, z, m.x, m.y, m.z, tol)) return m.id;
            return -1;
        };
        std::vector<std::vector<std::size_t>> next(np);
        for (std::size_t i = 0; i < np; ++i)
            for (std::size_t j = 0; j < np; ++j)
                if (i != j && r.paths[i].typ == 0 && r.paths[j].typ == 0 &&
                    near_pt(ends[i].x, ends[i].y, ends[i].z, r.paths[j].x + r.cx, r.paths[j].y + r.cy, r.paths[j].z + r.cz, tol))
                    next[i].push_back(j);
        int laps = 0;
        for (std::size_t i = 0; i < np; ++i) {
            const auto& p = r.paths[i];
            if (p.typ != 0) continue;
            const int sm = mouth_at(p.x + r.cx, p.y + r.cy, p.z + r.cz);
            if (sm < 0) continue;
            std::vector<float> dist(np, 1e30f);
            std::vector<char> done(np, 0);
            dist[i] = p.length;
            for (;;) {
                std::size_t u = np;
                for (std::size_t k = 0; k < np; ++k)
                    if (!done[k] && dist[k] < 1e29f && (u == np || dist[k] < dist[u])) u = k;
                if (u == np) break;
                done[u] = 1;
                for (auto v : next[u])
                    if (dist[u] + r.paths[v].length < dist[v]) dist[v] = dist[u] + r.paths[v].length;
            }
            std::map<int, float> best;
            for (std::size_t k = 0; k < np; ++k) {
                if (dist[k] > 1e29f) continue;
                const int em = mouth_at(ends[k].x, ends[k].y, ends[k].z);
                if (em < 0) continue;
                auto it = best.find(em);
                if (it == best.end() || dist[k] < it->second) best[em] = dist[k];
            }
            const float own = best.count(sm) ? best[sm] : 1e30f;
            for (const auto& [arm, d] : best)
                if (arm != sm && d >= own) {
                    ++laps;
                    std::printf("  LAP: from road %d to road %d takes %.1f m, its own U-turn %.1f m\n", sm, arm, d, own);
                }
        }
        if (laps) bad += laps;
    }
    {
        // top-view dump for a plot: triangles (material, 3 x/y) and path polylines
        std::filesystem::create_directories(out_dir);
        FILE* f = std::fopen((out_dir / (std::string(name) + "_dump.txt")).string().c_str(), "w");
        if (f) {
            for (const auto& t : r.mesh.triangles) {
                const auto& a = r.mesh.vertices[t.i0];
                const auto& b = r.mesh.vertices[t.i1];
                const auto& c = r.mesh.vertices[t.i2];
                std::fprintf(f, "T %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", t.material, a.position[0], a.position[1],
                             b.position[0], b.position[1], c.position[0], c.position[1], a.normal[2], a.position[2], b.position[2],
                             c.position[2]);
            }
            // the splines' own profile lines (lateral offsets of each profile point), raised ones marked
            for (const auto& s : sps) {
                const auto def = spline::load_sli_shared(s.sli_path);
                if (!def) continue;
                for (const auto& prof : def->profiles)
                    for (const auto& pp : prof) {
                        std::fprintf(f, "G %d", pp.z > 0.05f ? 1 : 0);
                        for (int k = 0; k <= 16; ++k) {
                            const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / 16.f, pp.x);
                            std::fprintf(f, " %.3f %.3f", e.x - r.cx, e.y - r.cy);
                        }
                        std::fprintf(f, "\n");
                    }
            }
            for (const auto& p : r.paths) {
                sco::ScoPath sp{};
                sp.x = p.x;
                sp.y = p.y;
                sp.z = p.z;
                sp.heading_deg = p.heading_deg;
                sp.radius = p.radius;
                sp.length = p.length;
                auto mini = sco::sco_path_to_spline_inst(sp);
                std::fprintf(f, "P %d %d", p.typ, p.blinker);
                for (int k = 0; k <= 12; ++k) {
                    const auto e = spline::evaluate_spline(mini, mini.length * static_cast<float>(k) / 12.f);
                    std::fprintf(f, " %.3f %.3f", e.x, e.y);
                }
                std::fprintf(f, "\n");
            }
            for (const auto& s : sps) {
                std::fprintf(f, "S");
                for (int k = 0; k <= 12; ++k) {
                    const auto e = spline::evaluate_spline(s, s.length * static_cast<float>(k) / 12.f);
                    std::fprintf(f, " %.3f %.3f", e.x - r.cx, e.y - r.cy);
                }
                std::fprintf(f, "\n");
            }
            std::fclose(f);
        }
    }
    std::string err;
    const auto sco_path = editor::write_junction_sco(r, out_dir, name, root, err);
    if (sco_path.empty()) {
        std::printf("  write failed: %s\n", err.c_str());
        return 1;
    }
    sco::invalidate_sco_cache(sco_path);
    const auto* sco = sco::load_sco(sco_path);
    const std::size_t nread = sco ? sco->paths.size() : 0;
    std::printf("  wrote %s (%zu paths read back)  bad %d\n", sco_path.string().c_str(), nread, bad);
    return (bad == 0 && nread == r.paths.size()) ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path root = argc > 1 ? argv[1] : "F:/SteamLibrary/steamapps/common/OMSI 2";
    const std::filesystem::path out = argc > 2 ? argv[2] : std::filesystem::temp_directory_path() / "f4_junction_test";
    const auto ss = root / "Splines" / "ADDON_SimpleStreets";
    const auto narrow = ss / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto wide = ss / "RQ_20_4_spur_15m_Sidewalk.sli";
    int fails = 0;
    editor::JunctionParams prm{};
    // 4-way: east and north start at the gap, west ends there (reversed), south is mirrored
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(narrow, 12.f, 0.f, 90.f, 40.f, false, 1));
        s.push_back(road(narrow, 0.f, 12.f, 0.f, 40.f, false, 2));
        s.push_back(road(narrow, -52.f, 0.f, 90.f, 40.f, false, 3));
        s.push_back(road(narrow, 0.f, -12.f, 180.f, 40.f, true, 4));
        fails += check("cross4", s, root, prm, out);
    }
    // T: a wide avenue through, a narrow road from the south
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(wide, 16.f, 0.f, 90.f, 40.f, false, 11));
        s.push_back(road(wide, -16.f, 0.f, 270.f, 40.f, false, 12));
        s.push_back(road(narrow, 0.f, -14.f, 180.f, 40.f, false, 13));
        fails += check("tee", s, root, prm, out);
    }
    // roundabout, 4 arms at 30 m
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(narrow, 30.f, 0.f, 90.f, 40.f, false, 21));
        s.push_back(road(narrow, 0.f, 30.f, 0.f, 40.f, false, 22));
        s.push_back(road(narrow, -30.f, 0.f, 270.f, 40.f, false, 23));
        s.push_back(road(narrow, 0.f, -70.f, 0.f, 40.f, false, 24));
        editor::JunctionParams rp = prm;
        rp.kind = 1;
        rp.ring_radius = 18.f;
        fails += check("ring4", s, root, rp, out);
    }
    // the editor's own case: Hamburg-style roads with sidewalks, a 3-arm roundabout and a 4-way crossing
    {
        const auto seeb = root / "Splines" / "Marcel" / "str_2spur_11m_SeeburgerStr1.sli";
        const auto alt = root / "Splines" / "Marcel" / "str_2spur_8m_altonaer1.sli";
        if (std::filesystem::exists(seeb) && std::filesystem::exists(alt)) {
            std::vector<map::SplineInst> s;
            s.push_back(road(seeb, 32.f, 0.f, 90.f, 40.f, false, 31));
            s.push_back(road(seeb, -16.f, 28.f, -30.f, 40.f, false, 32));
            s.push_back(road(seeb, -16.f, -28.f, 210.f, 40.f, false, 33));
            editor::JunctionParams rp = prm;
            rp.kind = 1;
            rp.ring_radius = 16.f;
            fails += check("ring3", s, root, rp, out);
            std::vector<map::SplineInst> c;
            c.push_back(road(seeb, 14.f, 0.f, 90.f, 40.f, false, 41));
            c.push_back(road(alt, 0.f, 13.f, 0.f, 40.f, false, 42));
            c.push_back(road(seeb, -14.f, 0.f, 270.f, 40.f, false, 43));
            c.push_back(road(alt, 0.f, -13.f, 180.f, 40.f, false, 44));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            fails += check("cross4h", c, root, cp, out);
            rp.crossings = true;
            fails += check("ring3z", s, root, rp, out);
        }
    }
    // wide roads close together (the editor case that needed a whole lap for the first exit), 1 and 2 ring lanes
    {
        std::vector<map::SplineInst> s;
        s.push_back(road(wide, 34.f, 0.f, 90.f, 40.f, false, 51));
        s.push_back(road(wide, -17.f, 30.f, -30.f, 40.f, false, 52));
        s.push_back(road(wide, -17.f, -30.f, 210.f, 40.f, false, 53));
        editor::JunctionParams rp = prm;
        rp.kind = 1;
        rp.ring_radius = 45.f;
        rp.ring_width = 14.f;
        fails += check("ringwide", s, root, rp, out);
        rp.ring_lanes = 2;
        fails += check("ringwide2", s, root, rp, out);
        rp.ring_lanes = 3;
        rp.crossings = true;
        fails += check("ringwide3", s, root, rp, out);
        // a T of wide roads round a tight ring: entry and the next exit used to swap places on the ring
        std::vector<map::SplineInst> t;
        t.push_back(road(wide, 30.f, 0.f, 90.f, 40.f, false, 61));
        t.push_back(road(wide, 0.f, 30.f, 0.f, 40.f, false, 62));
        t.push_back(road(wide, -30.f, 0.f, 270.f, 40.f, false, 63));
        editor::JunctionParams tp = prm;
        tp.kind = 1;
        tp.ring_radius = 16.f;
        tp.ring_width = 12.f;
        fails += check("ringtee", t, root, tp, out);
        tp.ring_lanes = 2;
        fails += check("ringtee2", t, root, tp, out);
        // the same roads as a crossing: every right turn round its kerb, rules per lane
        editor::JunctionParams cp = prm;
        cp.crossings = true;
        fails += check("crosswide", s, root, cp, out);
        cp.lane_rules.push_back({51, {editor::kMoveKerb, editor::kMoveKerb | editor::kMoveAcross, editor::kMoveAcross}});
        fails += check("crosswide_rule", s, root, cp, out);
    }
    // the user's own road (25 m, 3 + 3 lanes, sidewalks): a T round a ring of 3 lanes, and a Y crossing
    {
        const auto riv = root / "Splines" / "Felix linea 53" / "RIVADAVIA.sli";
        if (std::filesystem::exists(riv)) {
            std::vector<map::SplineInst> t;
            t.push_back(road(riv, 40.f, 0.f, 90.f, 60.f, false, 71));
            t.push_back(road(riv, 0.f, 26.f, 0.f, 60.f, false, 72));
            t.push_back(road(riv, -40.f, 0.f, 270.f, 60.f, false, 73));
            editor::JunctionParams tp = prm;
            tp.kind = 1;
            tp.ring_radius = 45.f;
            tp.ring_width = 14.f;
            tp.flare = 6.3f;
            tp.crossings = true;
            fails += check("riv_ring1", t, root, tp, out);
            tp.ring_lanes = 3;
            fails += check("riv_ring3", t, root, tp, out);
            std::vector<map::SplineInst> y;
            y.push_back(road(riv, 36.f, 0.f, 90.f, 60.f, false, 81));
            y.push_back(road(riv, -18.f, 31.f, -30.f, 60.f, false, 82));
            y.push_back(road(riv, -18.f, -31.f, 210.f, 60.f, false, 83));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            cp.corner_radius = 16.5f;
            fails += check("riv_y", y, root, cp, out);
        }
    }
    // two roads, a wide one-way avenue into a narrow street (the user's case): curved kerbs, not straight edges
    {
        const auto nueve = root / "Splines" / "Felix linea 53" / "calles 9 de julio.sli";
        const auto sanm = root / "Splines" / "Felix linea 53" / "calle san martin.sli";
        if (std::filesystem::exists(nueve) && std::filesystem::exists(sanm)) {
            std::vector<map::SplineInst> s;
            s.push_back(road(nueve, 0.f, 28.f, 0.f, 60.f, false, 91));
            s.push_back(road(sanm, 12.f, -26.f, 160.f, 60.f, false, 92));
            editor::JunctionParams cp = prm;
            cp.crossings = true;
            cp.corner_radius = 30.f;
            fails += check("two_roads", s, root, cp, out);
            std::vector<map::SplineInst> b;
            b.push_back(road(nueve, 0.f, 28.f, 0.f, 60.f, false, 93));
            b.push_back(road(sanm, 30.f, -10.f, 90.f, 60.f, false, 94));
            fails += check("two_bend", b, root, cp, out);
        }
    }
    // the user's map: Solano, tile -11/-11, the 4-way round spline 3661 (real splines read from the .map)
    {
        const auto tile = root / "maps" / "Solano pruebas" / "tile_-11_-11.map";
        if (std::filesystem::exists(tile)) {
            if (const auto td = map::load_map_tile(tile, root)) {
                std::vector<map::SplineInst> s;
                for (const auto& sp : td->splines)
                    if (sp.id == 3661 || sp.id == 980 || sp.id == 1575 || sp.id == 3469) s.push_back(sp);
                std::printf("solano splines %zu\n", s.size());
                for (const auto& sp : s)
                    std::printf("  spline %d skew %.2f/%.2f mirror %d len %.2f\n", sp.id, sp.skew_start, sp.skew_end, sp.mirror ? 1 : 0,
                                sp.length);
                editor::JunctionParams cp = prm;
                cp.crossings = true;
                cp.corner_radius = 8.f;
                if (s.size() == 4) fails += check("solano4", s, root, cp, out);
            }
        }
    }
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
