// Offline check of the "lay a spline over the road under it" solver (spline_conform): roads with radius,
// gradients, delta H and cant, a line laid on them in several ways, and how far the line's body stays from
// the deck (it must never dip in, and stay within the tolerance above the clearance).
#include "omsi/spline_conform.hpp"
#include "omsi/spline_types.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

using namespace omsi;

namespace {

struct World {
    std::vector<editor::ConformBase> bases;
    editor::ConformWorld w() const {
        editor::ConformWorld cw;
        cw.nearby = [this](float, float, std::vector<const editor::ConformBase*>& out) {
            for (const auto& b : bases) out.push_back(&b);
        };
        cw.by_id = [this](std::int32_t id) -> const editor::ConformBase* {
            for (const auto& b : bases)
                if (b.sp.id == id) return &b;
            return nullptr;
        };
        return cw;
    }
};

// a chain: each spline starts where the one before ends, along its heading
void chain(std::vector<map::SplineInst>& v) {
    for (std::size_t i = 1; i < v.size(); ++i) {
        const auto e = spline::evaluate_spline(v[i - 1], v[i - 1].length);
        v[i].position = {e.x, e.y, e.z, 0.f};
        v[i].heading_deg = e.heading_rad * 180.f / 3.14159265f;
        v[i].prev_id = v[i - 1].id;
        v[i - 1].next_id = v[i].id;
    }
}

int check(const char* name, const std::vector<map::SplineInst>& parts, const editor::ConformTop& ti, const World& wd,
          float clearance, float tol) {
    const auto w = wd.w();
    float gmin = 1e9f, gmax = -1e9f, jump_xy = 0.f, jump_z = 0.f, total = 0.f;
    int n_no = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& p = parts[i];
        total += p.length;
        const int n = (std::max)(8, static_cast<int>(p.length * 4.f));
        for (int k = 0; k <= n; ++k) {
            const float s = p.length * static_cast<float>(k) / static_cast<float>(n);
            for (const float l : {ti.umin, 0.f, ti.umax}) {
                const auto e = spline::evaluate_spline(p, s, l, ti.zmin);
                const auto h = editor::surface_under(e.x, e.y, w);
                if (!h) {
                    ++n_no;
                    continue;
                }
                const float gap = e.z - h->z;
                gmin = (std::min)(gmin, gap);
                gmax = (std::max)(gmax, gap);
            }
        }
        if (i + 1 < parts.size()) {
            const auto e = spline::evaluate_spline(p, p.length);
            const auto& q = parts[i + 1];
            jump_xy = (std::max)(jump_xy, std::hypot(e.x - q.position.x, e.y - q.position.y));
            jump_z = (std::max)(jump_z, std::fabs(e.z - q.position.z));
        }
    }
    const bool ok = gmin > clearance - 0.004f && gmax < clearance + tol + 0.01f && jump_xy < 0.01f && jump_z < 0.003f;
    std::printf("%-22s parts %2zu  len %7.2f  gap %+.4f .. %+.4f  joint xy %.4f z %.4f  off-deck %d  %s\n", name,
                parts.size(), total, gmin, gmax, jump_xy, jump_z, n_no, ok ? "OK" : "BAD");
    for (const auto& p : parts)
        std::printf("    id %d  xy (%.2f, %.2f) z %.3f  h %.2f  L %.2f  R %.2f  g %.2f/%.2f  dH %.3f  cant %.2f/%.2f\n", p.id,
                    p.position.x, p.position.y, p.position.z, p.heading_deg, p.length, p.radius, p.start_grad, p.end_grad,
                    p.delta_height, p.cant_start, p.cant_end);
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path root = argc > 1 ? argv[1] : "F:/SteamLibrary/steamapps/common/OMSI 2";
    const auto road_sli = root / "Splines" / "ADDON_SimpleStreets" / "RQ_10,5_2spur_7,5m_Sidewalk.sli";
    const auto panza_sli = root / "Splines" / "Felix" / "9m calle panza un sentido.sli";
    const auto line_sli = root / "Splines" / "1942ertan_Spline" / "mark_1linie.sli";
    const auto line_def = spline::load_sli_shared(line_sli);
    if (!line_def) {
        std::printf("no line .sli\n");
        return 2;
    }
    const auto ti = editor::conform_top_from_def(*line_def);
    std::printf("line: lateral %.3f .. %.3f  zmin %.3f\n", ti.umin, ti.umax, ti.zmin);
    int fails = 0;
    for (const auto& road : {road_sli, panza_sli}) {
        const auto def = spline::load_sli_shared(road);
        if (!def) continue;
        std::printf("== road %s\n", road.filename().string().c_str());
        std::vector<map::SplineInst> v(3);
        for (int i = 0; i < 3; ++i) {
            v[i].sli_path = road;
            v[i].id = 100 + i;
            v[i].is_spline_h = v[i].use_delta_height = true;
        }
        v[0].position = {0.f, 0.f, 10.f, 0.f};
        v[0].heading_deg = 20.f;
        v[0].length = 40.f;
        v[0].start_grad = 0.f;
        v[0].end_grad = 4.f;
        v[0].delta_height = 0.8f;
        v[0].cant_start = 0.f;
        v[0].cant_end = 3.f;
        v[1].length = 35.f;
        v[1].radius = 80.f;
        v[1].start_grad = 4.f;
        v[1].end_grad = 6.f;
        v[1].delta_height = 1.8f;
        v[1].cant_start = 3.f;
        v[1].cant_end = 5.f;
        v[2].length = 30.f;
        v[2].radius = -60.f;
        v[2].start_grad = 6.f;
        v[2].end_grad = -2.f;
        v[2].delta_height = 0.9f;
        v[2].cant_start = 5.f;
        v[2].cant_end = -2.f;
        chain(v);
        World wd;
        for (const auto& s : v)
            if (auto b = editor::make_conform_base(s, *def)) wd.bases.push_back(*b);
        const auto w = wd.w();
        editor::ConformOptions opt;
        // 1) along the road, 1.5 m right of the centre, from 10 m in, 80 m long: over all three road splines
        {
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 1;
            top.heading_deg = 25.f;
            top.length = 80.f;
            const auto at = spline::evaluate_spline(v[0], 10.f, 1.5f, 0.f, std::nullopt, false);
            editor::ConformReport rep;
            if (!editor::conform_single(top, ti, at.x, at.y, w, opt, &rep)) {
                std::printf("single: no road\n");
                ++fails;
            } else {
                std::printf("single: base %d along %.2f lat %.2f err %.3f pen %.3f\n", rep.base_id, rep.along, rep.lateral,
                            rep.max_err, rep.penetration);
                fails += check("along_single", {top}, ti, wd, opt.clearance, 1.0f); // (one piece: only no dip asked)
                const auto parts = editor::conform_parts(top, ti, w, opt, &rep);
                fails += check("along_parts", parts, ti, wd, opt.clearance, opt.tolerance);
            }
        }
        // 2) the other way round, left of the centre, from the curve back onto the straight
        {
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 2;
            top.heading_deg = 200.f;
            top.length = 45.f;
            const auto at = spline::evaluate_spline(v[1], 20.f, -2.f, 0.f, std::nullopt, false);
            editor::ConformReport rep;
            if (editor::conform_single(top, ti, at.x, at.y, w, opt, &rep)) {
                const auto parts = editor::conform_parts(top, ti, w, opt, &rep);
                fails += check("reverse_parts", parts, ti, wd, opt.clearance, opt.tolerance);
            } else {
                ++fails;
            }
        }
        // 3) same start + to the end: exactly the first road spline, 2 m left
        {
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 3;
            top.heading_deg = 20.f;
            top.length = 5.f;
            editor::ConformOptions o3 = opt;
            o3.same_start = o3.to_end = true;
            const auto at = spline::evaluate_spline(v[1], 12.f, -2.f, 0.f, std::nullopt, false);
            editor::ConformReport rep;
            if (editor::conform_single(top, ti, at.x, at.y, w, o3, &rep)) {
                const auto parts = editor::conform_parts(top, ti, w, o3, &rep);
                fails += check("start_to_end", parts, ti, wd, o3.clearance, o3.tolerance);
                if (std::fabs(parts.front().radius - (80.f + 2.f)) > 0.05f) {
                    std::printf("  radius %.3f, expected 82\n", parts.front().radius);
                    ++fails;
                }
            } else {
                ++fails;
            }
        }
        // 4) free angle (a "desvio"): its own heading and radius, heights only, cut where needed
        {
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 4;
            top.heading_deg = 35.f;
            top.radius = 120.f;
            top.length = 40.f;
            editor::ConformOptions o4 = opt;
            o4.align_rotation = false;
            const auto at = spline::evaluate_spline(v[0], 18.f, -2.5f, 0.f, std::nullopt, false);
            editor::ConformReport rep;
            if (editor::conform_single(top, ti, at.x, at.y, w, o4, &rep)) {
                const auto parts = editor::conform_parts(top, ti, w, o4, &rep);
                fails += check("free_angle", parts, ti, wd, o4.clearance, o4.tolerance);
            } else {
                ++fails;
            }
        }
    }
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
