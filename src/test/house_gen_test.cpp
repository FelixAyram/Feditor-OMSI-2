// The houses of the story, many of them: each has what one needs to live in it, nothing stands in anything else, and one can
// walk from the street to all of it. With a file's name: writes one out, to be looked at (tools/house/ver_casa.py).
//   house_gen_test muebles.txt [out.txt w d h seed tier [folder textures]]
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "omsi/house_gen.hpp"

using namespace omsi::house;

static bool walk_all(const House& h, const Spec& s, std::string& why) {
    constexpr float kCell = 0.1f, kBody = 0.22f;
    const float ox = -s.w / 2 - 1.5f, oy = -s.d / 2 - 1.5f;
    const int nx = static_cast<int>((s.w + 3.f) / kCell) + 1, ny = static_cast<int>((s.d + 3.f) / kCell) + 1;
    std::vector<char> g(static_cast<std::size_t>(nx * ny), 0);
    for (const auto& b : h.solids) {
        const bool side = std::fabs(std::fabs(b.yaw) - 90.f) < 1.f;
        const float hw = (side ? b.hd : b.hw) + kBody, hd = (side ? b.hw : b.hd) + kBody;
        for (int y = (std::max)(0, static_cast<int>(std::ceil((b.y - hd - oy) / kCell))); y <= (std::min)(ny - 1, static_cast<int>(std::floor((b.y + hd - oy) / kCell))); ++y)
            for (int x = (std::max)(0, static_cast<int>(std::ceil((b.x - hw - ox) / kCell))); x <= (std::min)(nx - 1, static_cast<int>(std::floor((b.x + hw - ox) / kCell))); ++x) g[static_cast<std::size_t>(y * nx + x)] = 1;
    }
    const auto cell = [&](const float* p) { return static_cast<int>(std::lround((p[1] - oy) / kCell)) * nx + static_cast<int>(std::lround((p[0] - ox) / kCell)); };
    std::vector<int> q{cell(h.entrance)};
    if (g[static_cast<std::size_t>(q[0])]) return why = "la entrada", false;
    g[static_cast<std::size_t>(q[0])] = 2;
    for (std::size_t k = 0; k < q.size(); ++k)
        for (const int d : {-1, 1, -nx, nx}) {
            const int t = q[k] + d;
            if (t >= 0 && t < nx * ny && !g[static_cast<std::size_t>(t)]) g[static_cast<std::size_t>(t)] = 2, q.push_back(t);
        }
    for (const auto& i : h.items)
        if (i.use != Use::None && g[static_cast<std::size_t>(cell(i.at))] != 2) return why = "no se llega a " + i.kind, false;
    for (std::size_t r = 0; r < h.rooms.size(); ++r) { // each room, and by more than its doorway
        int in = 0;
        for (const int k : q) {
            const float x = ox + static_cast<float>(k % nx) * kCell, y = oy + static_cast<float>(k / nx) * kCell;
            in += x > h.rooms[r].x0 && x < h.rooms[r].x1 && y > h.rooms[r].y0 && y < h.rooms[r].y1;
        }
        if (in < 40) return why = "no se entra al cuarto " + std::to_string(r), false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::stringstream t;
    t << std::ifstream(argv[1]).rdbuf();
    const auto pieces = read_pieces(t.str());
    if (argc > 7) {
        const Spec s{static_cast<float>(std::atof(argv[3])), static_cast<float>(std::atof(argv[4])), static_cast<float>(std::atof(argv[5])), static_cast<std::uint32_t>(std::atoi(argv[6])), std::atoi(argv[7])};
        const auto h = make(s, pieces);
        std::ofstream f(argv[2]);
        const auto mesh = [&](const Mesh& m) {
            f << "M " << static_cast<int>(m.surface) << " " << m.room << " " << m.texture << " " << m.tint << " " << m.v.size() << " " << m.idx.size() << "\n";
            for (const auto& v : m.v) f << v.x << " " << v.y << " " << v.z << " " << v.nx << " " << v.ny << " " << v.nz << " " << v.u << " " << v.v << "\n";
            for (const auto i : m.idx) f << i << " ";
            f << "\n";
        };
        for (const auto& m : h.meshes) mesh(m);
        for (const auto& d : h.doors) f << "D " << d.x << " " << d.y << " " << d.z << " " << d.closed << " " << d.open << "\n", mesh(d.leaf);
        for (const auto& i : h.items) f << "I " << i.kind << " " << (i.model.empty() ? "-" : i.model) << " " << i.x << " " << i.y << " " << i.z << " " << i.yaw << " " << i.scale << " " << i.room << "\n";
        std::printf("%s: %zu cuartos, %zu muebles\n", h.ok ? "casa" : "NADA", h.rooms.size(), h.items.size());
        if (argc > 9) std::printf("guardada: %d\n", save(h, argv[8], "casa", argv[9], {0x80C0A0}));
        return h.ok ? 0 : 1;
    }
    int made = 0, bad = 0, none = 0;
    std::set<std::string> models;
    std::set<std::size_t> shapes;
    double worst = 0.0, total = 0.0;
    std::map<std::string, int> whys;
    const auto fail = [&](const Spec& s, const std::string& what) {
        ++whys[what];
        if (++bad <= 12) std::printf("MAL %.1f x %.1f x %.1f semilla %u tipo %d: %s\n", s.w, s.d, s.h, s.seed, s.tier, what.c_str());
    };
    for (const float w : {7.f, 8.f, 9.3f, 11.f, 13.5f, 18.f})
        for (const float d : {7.f, 8.5f, 10.f, 12.f, 15.f, 18.f})
            for (int tier = 0; tier < 4; ++tier)
                for (std::uint32_t seed = 1; seed <= 12; ++seed) {
                    const Spec s{w, d, 2.8f + static_cast<float>(seed % 5) * 1.6f, seed, tier};
                    const auto t0 = std::chrono::steady_clock::now();
                    const auto h = make(s, pieces);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    worst = (std::max)(worst, ms), total += ms, ++made;
                    if (!h.ok) {
                        ++none, fail(s, "no sale");
                        continue;
                    }
                    for (const char* k : {"sofa", "tele", "heladera", "cocina", "mesada", "inodoro", "lavatorio", "ducha"})
                        if (std::none_of(h.items.begin(), h.items.end(), [&](const Item& i) { return i.kind == k; })) fail(s, std::string("falta ") + k);
                    if (std::none_of(h.items.begin(), h.items.end(), [](const Item& i) { return i.use == Use::Sleep; })) fail(s, "falta la cama");
                    if (h.doors.empty() || h.doors[0].to != -1 || h.entrance[1] < s.d / 2 || h.doors[0].y < s.d / 2 - 0.3f) fail(s, "la entrada");
                    for (std::size_t r = 0; r < h.rooms.size(); ++r) // (the kitchen's is an opening without a leaf)
                        if (h.rooms[r].kind != Room::Kitchen && std::none_of(h.doors.begin(), h.doors.end(), [&](const Door& o) { return o.from == static_cast<int>(r); })) fail(s, "un cuarto sin puerta");
                    for (const auto& i : h.items) {
                        models.insert(i.model);
                        const bool q = std::fabs(std::fabs(i.yaw) - 90.f) < 1.f;
                        const float hw = (q ? i.d : i.w) * i.scale / 2, hd = (q ? i.w : i.d) * i.scale / 2;
                        if (std::fabs(i.x) + hw > s.w / 2 || std::fabs(i.y) + hd > s.d / 2) fail(s, i.kind + " atraviesa la pared");
                        for (const auto& o : h.items) { // what stands on the floor
                            if (&o <= &i || i.room != o.room || std::fabs(i.z - o.z) > 0.3f || i.kind == "silla" || o.kind == "silla" || i.kind == "cortina" || o.kind == "cortina" || i.kind == "planta" || o.kind == "planta") continue;
                            const bool r = std::fabs(std::fabs(o.yaw) - 90.f) < 1.f;
                            const float ow = (r ? o.d : o.w) / 2, od = (r ? o.w : o.d) / 2;
                            if (std::fabs(i.x - o.x) < hw + ow - 0.02f && std::fabs(i.y - o.y) < hd + od - 0.02f) fail(s, i.kind + " dentro de " + o.kind);
                        }
                    }
                    std::string why;
                    if (!walk_all(h, s, why)) fail(s, why);
                    std::size_t sum = h.items.size();
                    for (const auto& m : h.meshes) {
                        sum = sum * 31 + m.v.size();
                        for (const auto& v : m.v)
                            if (!std::isfinite(v.x + v.y + v.z + v.u + v.v) || std::fabs(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz - 1.f) > 0.01f) {
                                fail(s, "malla");
                                break;
                            }
                        for (const auto k : m.idx)
                            if (k >= m.v.size()) {
                                fail(s, "indices");
                                break;
                            }
                    }
                    for (const auto& i : h.items) sum = sum * 31 + static_cast<std::size_t>(std::lround(i.x * 100.f) + 5000);
                    shapes.insert(sum);
                    if (seed == 1) {
                        const auto again = make(s, pieces);
                        if (again.items.size() != h.items.size() || again.meshes.size() != h.meshes.size() || (!h.items.empty() && again.items.back().x != h.items.back().x)) fail(s, "no es la misma casa");
                    }
                }
    std::printf("%d casas: %d mal, %d no salen; %zu distintas, %zu muebles usados; media %.1f ms, la peor %.1f ms\n", made, bad, none, shapes.size(), models.size(), total / made, worst);
    for (const auto& [k, v] : whys) std::printf("  %5d  %s\n", v, k.c_str());
    return bad ? 1 : 0;
}
