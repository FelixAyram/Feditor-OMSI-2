// Offline check of the "lay a spline over the road under it" solver (spline_conform): roads with radius,
// gradients, delta H and cant, a line laid on them in several ways, and how far the line's body stays from
// the deck (it must never dip in, and stay within the tolerance above the clearance).
#include "omsi/spline_conform.hpp"
#include "omsi/spline_types.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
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

// a long random road: 8..14 splines, straight / R 25..400 both ways, gradients -9..+9 % continuous, cant -5..+5
std::vector<map::SplineInst> random_chain(std::mt19937& rng, const std::filesystem::path& sli, std::int32_t id0) {
    std::uniform_real_distribution<float> U(0.f, 1.f);
    const int n = 8 + static_cast<int>(U(rng) * 7.f);
    std::vector<map::SplineInst> v(static_cast<std::size_t>(n));
    float g = (U(rng) - 0.5f) * 8.f, c = 0.f;
    for (int i = 0; i < n; ++i) {
        auto& s = v[static_cast<std::size_t>(i)];
        s.sli_path = sli;
        s.id = id0 + i;
        s.is_spline_h = s.use_delta_height = true;
        s.length = 12.f + U(rng) * 48.f;
        const float k = U(rng);
        s.radius = k < 0.35f ? 0.f : (U(rng) < 0.5f ? 1.f : -1.f) * (25.f + U(rng) * U(rng) * 375.f);
        // (a radius smaller than the road's half width + the line would fold the line's own curve)
        s.start_grad = g;
        g = (std::clamp)(g + (U(rng) - 0.5f) * 6.f, -9.f, 9.f);
        s.end_grad = g;
        s.delta_height = s.length * (s.start_grad + s.end_grad) / 200.f + (U(rng) - 0.5f) * 0.3f;
        s.cant_start = c;
        c = (std::clamp)(c + (U(rng) - 0.5f) * 4.f, -5.f, 5.f);
        s.cant_end = c;
    }
    v[0].position = {U(rng) * 200.f, U(rng) * 200.f, 20.f + U(rng) * 30.f, 0.f};
    v[0].heading_deg = U(rng) * 360.f - 180.f;
    chain(v);
    return v;
}

// a point at a distance along the whole chain: which spline, along in it
std::pair<std::size_t, float> chain_at(const std::vector<map::SplineInst>& v, float d) {
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (d <= v[i].length || i + 1 == v.size()) return {i, (std::min)(d, v[i].length)};
        d -= v[i].length;
    }
    return {0, 0.f};
}

float chain_len(const std::vector<map::SplineInst>& v) {
    float t = 0.f;
    for (const auto& s : v) t += s.length;
    return t;
}

int stress(const std::filesystem::path& road, const std::filesystem::path& line_sli, const editor::ConformTop& ti) {
    const auto def = spline::load_sli_shared(road);
    if (!def) return 0;
    int fails = 0, cases = 0;
    std::uniform_real_distribution<float> U(0.f, 1.f);
    for (int seed = 1; seed <= 24; ++seed) {
        std::mt19937 rng(static_cast<unsigned>(seed * 7919));
        auto v = random_chain(rng, road, 1000);
        World wd;
        for (const auto& s : v)
            if (auto b = editor::make_conform_base(s, *def)) wd.bases.push_back(*b);
        const auto w = wd.w();
        const float total = chain_len(v);
        // the drivable half width of the road (lines stay on the deck)
        const float half = (std::min)(std::fabs(wd.bases[0].umin), std::fabs(wd.bases[0].umax)) - 0.6f;
        // (a) long lines in both directions, rotation aligned (splits into parts)
        for (int k = 0; k < 3; ++k) {
            const bool rev = (k == 1);
            const float lat = (U(rng) * 2.f - 1.f) * (std::max)(0.3f, half);
            const float d0 = 3.f + U(rng) * total * 0.3f;
            const float len = (std::min)(total - d0 - 3.f, 100.f + U(rng) * 200.f);
            if (len < 20.f) continue;
            const auto [i0, a0] = chain_at(v, rev ? d0 + len : d0);
            const auto at = spline::evaluate_spline(v[i0], a0, lat, 0.f, std::nullopt, false);
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 1;
            top.heading_deg = at.heading_rad * 180.f / 3.14159265f + (rev ? 180.f : 0.f) + (U(rng) - 0.5f) * 20.f;
            top.length = len;
            editor::ConformOptions opt;
            editor::ConformReport rep;
            ++cases;
            if (!editor::conform_single(top, ti, at.x, at.y, w, opt, &rep)) {
                std::printf("seed %d line %d: no road\n", seed, k);
                ++fails;
                continue;
            }
            opt.max_parts = 64;
            const auto parts = editor::conform_parts(top, ti, w, opt, &rep);
            char nm[64];
            std::snprintf(nm, sizeof nm, "s%02d %s lat%+.1f", seed, rev ? "rev" : "fwd", lat);
            const int f = check(nm, parts, ti, wd, opt.clearance, opt.tolerance);
            if (f) {
                std::printf("    (chain:");
                for (const auto& s : v) std::printf(" [L%.0f R%.0f g%.1f/%.1f c%.1f/%.1f]", s.length, s.radius, s.start_grad, s.end_grad, s.cant_start, s.cant_end);
                std::printf(")\n");
            }
            fails += f;
        }
        // (b) the mouse ray: from a camera 20..120 m away, 12..70 deg down, at a road point; a bridge 6 m over the
        //     road crossing it - the ray must hit the deck the camera sees first
        {
            World wb = wd;
            map::SplineInst br{};
            br.sli_path = road;
            br.id = 5000;
            const auto [bi, ba] = chain_at(v, total * 0.5f);
            const auto mid = spline::evaluate_spline(v[bi], ba);
            const float bh = mid.heading_rad + 1.5707963f;
            br.position = {mid.x - std::cos(bh) * 30.f, mid.y - std::sin(bh) * 30.f, mid.z + 6.f, 0.f};
            br.heading_deg = bh * 180.f / 3.14159265f;
            br.length = 60.f;
            if (auto b = editor::make_conform_base(br, *def)) wb.bases.push_back(*b);
            const auto wbw = wb.w();
            int miss = 0, n = 0;
            for (int r = 0; r < 40; ++r) {
                const auto [i, a] = chain_at(v, 2.f + U(rng) * (total - 4.f));
                const float lat = (U(rng) * 2.f - 1.f) * half;
                const auto p = spline::evaluate_spline(v[i], a, lat, 0.f, std::nullopt, false);
                const auto top = editor::surface_under(p.x, p.y, wbw); // what is seen from above there
                if (!top) continue;
                const float dist = 20.f + U(rng) * 100.f, el = (12.f + U(rng) * 58.f) * 3.14159265f / 180.f;
                const float az = U(rng) * 6.2831853f;
                const float ox = p.x - std::cos(az) * std::cos(el) * dist, oy = p.y - std::sin(az) * std::cos(el) * dist;
                const float oz = top->z + std::sin(el) * dist;
                const float dx = p.x - ox, dy = p.y - oy, dz = top->z - oz, dl = std::sqrt(dx * dx + dy * dy + dz * dz);
                // the ground plane point (z = 0) the editor hands in: far from the deck
                const float tg = -oz / (dz / dl);
                const float gx = ox + dx / dl * tg, gy = oy + dy / dl * tg;
                // (the camera may see another deck first on the way - then that one is right)
                const auto h = editor::ray_surface_hit(ox, oy, oz, dx / dl, dy / dl, dz / dl, gx, gy, wbw);
                ++n;
                if (!h) {
                    ++miss;
                    continue;
                }
                const auto hp = spline::evaluate_spline(h->base->sp, h->along, h->lat_world, 0.f, std::nullopt, false);
                const float t_hit = (oz - h->z) / (-dz / dl), t_tgt = dl;
                const bool bad = t_hit > t_tgt + 0.3f || // went through the deck seen
                                 (t_hit > t_tgt - 0.3f && std::hypot(hp.x - p.x, hp.y - p.y) > 0.3f);
                if (bad) {
                    ++miss;
                    std::printf("    ray miss: target (%.2f,%.2f,%.3f) base %d  hit (%.2f,%.2f,%.3f) base %d  t %.2f/%.2f el %.1f\n",
                                p.x, p.y, top->z, top->base->sp.id, hp.x, hp.y, h->z, h->base->sp.id, t_hit, t_tgt,
                                el * 57.29578f);
                }
            }
            ++cases;
            const bool ok = miss == 0;
            std::printf("s%02d rays %d  missed %d  %s\n", seed, n, miss, ok ? "OK" : "BAD");
            fails += ok ? 0 : 1;
        }
        // (c) heights only ("Apoyar final" + "Alinear gradientes"): a short spline after another, its xy on the
        //     road, start z / gradient from the one before, heights from noisy rays (+-4 mm); never into the deck,
        //     close to it, no kink at the joint
        for (int k = 0; k < 4; ++k) {
            const float L1 = 2.f + U(rng) * (k < 2 ? 6.f : 40.f);
            const float d0 = 2.f + U(rng) * (total - L1 - 6.f);
            const auto [i0, a0] = chain_at(v, d0);
            const auto st = spline::evaluate_spline(v[i0], a0, 0.f, 0.f, std::nullopt, false);
            map::SplineInst top{};
            top.sli_path = line_sli;
            top.id = 2;
            if (!editor::conform_single(top, ti, st.x, st.y, w, editor::ConformOptions{}, nullptr)) continue;
            top.length = L1;
            const float g_prev = top.start_grad + (U(rng) - 0.5f) * 1.f; // the previous spline's end, near the road's
            // a messy start: flat, wrong height above
            top.start_grad = top.end_grad = 0.f;
            top.delta_height = 0.f;
            editor::HeightFitOptions ho;
            ho.keep_start_z = true;
            ho.fit_cant = false;
            ho.fixed_start_grad = g_prev;
            ho.noise = 0.005f;
            std::mt19937 nr(static_cast<unsigned>(seed * 31 + k));
            std::uniform_real_distribution<float> N(-0.004f, 0.004f);
            const auto surf = [&](float x, float y) -> std::optional<float> {
                const auto h = editor::surface_under(x, y, w);
                if (!h) return std::nullopt;
                return h->z + N(nr);
            };
            ++cases;
            const auto r = editor::fit_heights(top, ti, surf, ho);
            float pen = 0.f, far_ = 0.f;
            int nn = 0;
            for (int q = 0; q <= 40; ++q) {
                const float s = L1 * static_cast<float>(q) / 40.f;
                const auto e = spline::evaluate_spline(top, s, 0.f, ti.zmin);
                const auto h = editor::surface_under(e.x, e.y, w);
                if (!h) continue;
                ++nn;
                pen = (std::max)(pen, h->z - e.z);
                if (s > L1 * 0.25f) far_ = (std::max)(far_, e.z - h->z);
            }
            // (start z is the user's: only past the first quarter must it sit on the road)
            const bool ok = r && std::fabs(top.start_grad - g_prev) < 1.e-3f && pen < 0.012f + 0.02f &&
                            (far_ < 0.08f + 0.002f * L1 || top.position.z - st.z > 0.05f);
            std::printf("s%02d fit L%5.1f  grad %.2f->%.2f (prev %.2f)  dip %.4f  above %.4f  %s\n", seed, L1, top.start_grad,
                        top.end_grad, g_prev, pen, far_, ok ? "OK" : "BAD");
            if (!ok) {
                std::printf("      z0 %.3f g %.3f/%.3f dH %.4f R %.2f mirror %d cant %.2f/%.2f umin %.3f umax %.3f\n",
                            top.position.z, top.start_grad, top.end_grad, top.delta_height, top.radius, (int)top.mirror,
                            top.cant_start, top.cant_end, ti.umin, ti.umax);
                int cnt = 0;
                const auto dbg = [&](float x, float y) -> std::optional<float> {
                    const auto h = editor::surface_under(x, y, w);
                    if (cnt++ < 60 && (cnt % 6) == 1)
                        std::printf("        sample (%.2f,%.2f) deck %.3f\n", x, y, h ? h->z : -1.f);
                    return h ? std::optional<float>(h->z) : std::nullopt;
                };
                map::SplineInst t2 = top;
                (void)editor::fit_heights(t2, ti, dbg, ho);
                std::printf("      refit g %.3f/%.3f dH %.4f\n", t2.start_grad, t2.end_grad, t2.delta_height);
                for (int q = 0; q <= 10; ++q) {
                    const float s = L1 * static_cast<float>(q) / 10.f;
                    const auto e = spline::evaluate_spline(top, s, 0.f, ti.zmin);
                    const auto h = editor::surface_under(e.x, e.y, w);
                    std::printf("      s %.2f (%.2f,%.2f) line %.3f  deck %.3f (base %d along %.2f)\n", s, e.x, e.y, e.z, h ? h->z : -1.f,
                                h ? h->base->sp.id : -1, h ? h->along : -1.f);
                }
            }
            fails += ok ? 0 : 1;
        }
    }
    std::printf("stress %s: %d cases, %d failed\n", road.filename().string().c_str(), cases, fails);
    return fails;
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
    for (const auto& road : {road_sli, panza_sli}) fails += stress(road, line_sli, ti);
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
