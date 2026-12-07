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
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
