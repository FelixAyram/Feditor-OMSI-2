// cross_sim <folder of OMSI_CROSS_DUMP> <out.png> <crossing>...: each crossing made again on its own and drawn beside
// its aerial, in a second and with no map: for trying how the photo is read. "worst <n>" / "some <n>" pick them.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#include "omsi/path_utf8.hpp"
#include "routegen/aerial_cross.hpp"

using namespace omsi;
using namespace omsi::routegen;
namespace fs = std::filesystem;

namespace {
struct Case {
    editor::JunctionParams p;
    std::vector<map::SplineInst> arms;
    std::vector<unsigned char> bgr;
    [[nodiscard]] Rgb at(V2d q) const {
        const int x = std::clamp(static_cast<int>(std::floor(q.x / 0.25 + 240)), 0, 479), y = std::clamp(static_cast<int>(std::floor(240 - q.y / 0.25)), 0, 479);
        const auto* c = &bgr[static_cast<std::size_t>(y * 480 + x) * 3];
        return {static_cast<float>(c[2]), static_cast<float>(c[1]), static_cast<float>(c[0])};
    }
};
bool load(const fs::path& dir, const std::string& id, Case& c) {
    std::ifstream f(dir / ("c" + id + ".txt"), std::ios::binary);
    std::string l;
    while (std::getline(f, l)) {
        std::istringstream s(l);
        char k = 0;
        s >> k;
        std::size_t n = 0;
        if (k == 'p') s >> c.p.corner_radius >> c.p.sidewalks >> c.p.crossings >> c.p.centre_yellow;
        if (k == 'r') {
            editor::JunctionLaneRule r;
            s >> r.spline_id >> n;
            for (int v; n-- && s >> v;) r.moves.push_back(static_cast<std::uint8_t>(v));
            c.p.lane_rules.push_back(r);
        }
        if (k == 'k') {
            editor::JunctionLinkPick r;
            s >> r.from_spline >> r.from_sli >> r.to_spline >> n;
            for (int v; n-- && s >> v;) r.to_sli.push_back(v);
            c.p.link_picks.push_back(r);
        }
        if (k == 'a') {
            map::SplineInst a{};
            float v[8]{};
            int dh = 0, sh = 0;
            s >> a.id;
            for (int i = 0; i < 8; ++i) s >> v[i];
            a.position.x = v[0], a.position.y = v[1], a.position.z = v[2];
            a.heading_deg = v[3], a.length = v[4], a.radius = v[5], a.start_grad = v[6], a.end_grad = v[7];
            float d = 0;
            s >> dh >> d >> sh;
            a.use_delta_height = dh != 0, a.delta_height = d, a.is_spline_h = sh != 0;
            std::string path;
            std::getline(s >> std::ws, path);
            a.sli_path = fs::path(std::u8string(path.begin(), path.end()));
            c.arms.push_back(a);
        }
    }
    std::ifstream b(dir / ("c" + id + ".bgr"), std::ios::binary);
    c.bgr.assign(std::istreambuf_iterator<char>(b), {});
    if (!c.arms.empty()) {
        const auto t = c.arms[0].sli_path.parent_path() / "texture";
        c.p.tex_road = t / "f4_asfalto.bmp", c.p.tex_side = t / "f4_vereda.bmp", c.p.tex_kerb = t / "f4_cordon.bmp";
    }
    c.p.quiet = true;
    return c.arms.size() >= 2 && c.bgr.size() == 480 * 480 * 3;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    const fs::path dir = argv[1];
    std::vector<std::string> ids(argv + 3, argv + argc);
    if (ids[0] == "some" || ids[0] == "worst") {
        const auto n = static_cast<std::size_t>(argc > 4 ? std::atoi(argv[4]) : 12), from = static_cast<std::size_t>(argc > 5 ? std::atoi(argv[5]) : 0);
        std::vector<std::string> all;
        for (const auto& e : fs::directory_iterator(dir))
            if (e.path().extension() == ".txt") all.push_back(e.path().stem().string().substr(1));
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return std::atoi(a.c_str()) < std::atoi(b.c_str()); });
        ids.clear();
        for (std::size_t i = from; i < all.size() && ids.size() < n; i += (std::max)(std::size_t{1}, all.size() / n)) ids.push_back(all[i]);
    }
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::GdiplusStartup(&tok, &in, nullptr);
    {
        constexpr int S = 480, kCols = 2; // px of a panel (80 m), crossings in a row
        const int rows = (static_cast<int>(ids.size()) + kCols - 1) / kCols;
        Gdiplus::Bitmap bmp(S * 2 * kCols, S * rows, PixelFormat32bppRGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const double k = S / 80.0;
        int told = 0, corners = 0;
        for (std::size_t q = 0; q < ids.size(); ++q) {
            Case c;
            if (!load(dir, ids[q], c)) {
                std::printf("%s: not there\n", ids[q].c_str());
                continue;
            }
            auto r = editor::build_junction(c.arms, {}, c.p);
            const int off0 = r.off_road_paths;
            const auto seen = read_aerial_cross(r.arms, [&](V2d p) { return c.at(p); }, c.p.corner_radius);
            auto p = c.p;
            p.corner_radii = seen.radii;
            const auto r2 = seen.told ? editor::build_junction(c.arms, {}, p) : r;
            const bool took = seen.told && r2.error.empty() && r2.off_road_paths <= off0;
            if (took) r = r2;
            told += seen.told, corners += static_cast<int>(seen.radii.size());
            std::printf("%s: %zu streets, off %d -> %d%s, photo off %.0f,%.0f, corners", ids[q].c_str(), r.arms.size(), off0, r2.off_road_paths, took ? "" : " (not taken)", seen.shift.x,
                        seen.shift.y);
            for (const float x : seen.radii) std::printf(" %.1f", x);
            std::printf(" %s\n", r.error.c_str());
            const int X = static_cast<int>(q % kCols) * S * 2, Y = static_cast<int>(q / kCols) * S;
            for (int pn = 0; pn < 2; ++pn) {
                const auto P = [&](double x, double y) { return Gdiplus::PointF(static_cast<float>(X + pn * S + S / 2 + x * k), static_cast<float>(Y + S / 2 - y * k)); };
                g.SetClip(Gdiplus::Rect(X + pn * S, Y, S - 2, S - 2));
                if (pn == 0) {
                    Gdiplus::Bitmap im(480, 480, 480 * 3, PixelFormat24bppRGB, c.bgr.data());
                    g.DrawImage(&im, Gdiplus::RectF(static_cast<float>(X + S / 2 - 60 * k), static_cast<float>(Y + S / 2 - 60 * k), static_cast<float>(120 * k), static_cast<float>(120 * k)));
                } else {
                    Gdiplus::SolidBrush b(Gdiplus::Color(96, 122, 72));
                    g.FillRectangle(&b, X + S, Y, S, S);
                }
                // the streets themselves
                Gdiplus::Pen cy(Gdiplus::Color(200, 0, 230, 255), 1.4f);
                Gdiplus::SolidBrush as(Gdiplus::Color(92, 92, 96));
                for (const auto& a : r.arms) {
                    const V2d d{a.dir_x, a.dir_y}, s = right_of(d), m{a.mouth_x, a.mouth_y};
                    const V2d l0 = m + s * a.u_l, r0 = m + s * a.u_r, l1 = l0 + d * 40, r1 = r0 + d * 40;
                    if (pn) {
                        const Gdiplus::PointF v[4] = {P(l0.x, l0.y), P(r0.x, r0.y), P(r1.x, r1.y), P(l1.x, l1.y)};
                        g.FillPolygon(&as, v, 4);
                    } else {
                        g.DrawLine(&cy, P(l0.x, l0.y), P(l1.x, l1.y));
                        g.DrawLine(&cy, P(r0.x, r0.y), P(r1.x, r1.y));
                    }
                }
                std::map<std::pair<std::pair<int, int>, std::pair<int, int>>, int> rim;
                const auto key = [&](std::uint32_t i) {
                    const auto& v = r.mesh.vertices[i];
                    return std::pair{static_cast<int>(std::lround(v.position[0] * 50)), static_cast<int>(std::lround(v.position[1] * 50))};
                };
                std::vector<std::pair<float, std::size_t>> order;
                for (std::size_t t = 0; t < r.mesh.triangles.size(); ++t) {
                    const auto& tr = r.mesh.triangles[t];
                    const auto& vs = r.mesh.vertices;
                    order.push_back({vs[tr.i0].position[2] + vs[tr.i1].position[2] + vs[tr.i2].position[2], t});
                }
                std::sort(order.begin(), order.end());
                for (const auto& [z, t] : order) {
                    const auto& tr = r.mesh.triangles[t];
                    const auto& m = r.materials[tr.material];
                    const std::string file = path_utf8(m.file.filename());
                    Gdiplus::Color col(210, 235, 235, 235);
                    const bool road = m.generated.empty() && file == "f4_asfalto.bmp";
                    if (road) col = Gdiplus::Color(84, 84, 88);
                    else if (file == "f4_vereda.bmp") col = Gdiplus::Color(182, 180, 172);
                    else if (file == "f4_cordon.bmp") col = Gdiplus::Color(140, 140, 136);
                    else if (m.generated.find("yellow") != std::string::npos) col = Gdiplus::Color(230, 190, 40);
                    if (pn) {
                        Gdiplus::PointF v[3];
                        int i = 0;
                        for (const auto vi : {tr.i0, tr.i1, tr.i2}) v[i++] = P(r.mesh.vertices[vi].position[0] + r.cx, r.mesh.vertices[vi].position[1] + r.cy);
                        Gdiplus::SolidBrush b(col);
                        g.FillPolygon(&b, v, 3);
                    }
                    if (road)
                        for (const auto& [a, b] : {std::pair{tr.i0, tr.i1}, std::pair{tr.i1, tr.i2}, std::pair{tr.i2, tr.i0}}) {
                            auto u = key(a), w = key(b);
                            if (w < u) std::swap(u, w);
                            ++rim[{u, w}];
                        }
                }
                if (pn == 0) {
                    Gdiplus::Pen ye(Gdiplus::Color(255, 255, 225, 0), 1.8f);
                    for (const auto& [e, n] : rim)
                        if (n == 1) g.DrawLine(&ye, P(e.first.first / 50.0 + r.cx, e.first.second / 50.0 + r.cy), P(e.second.first / 50.0 + r.cx, e.second.second / 50.0 + r.cy));
                } else {
                    Gdiplus::Pen bl(Gdiplus::Color(170, 60, 130, 255), 1.f);
                    for (const auto& pt : r.paths) {
                        if (pt.typ != 0) continue;
                        double h = pt.heading_deg, x = pt.x + r.cx, y = pt.y + r.cy;
                        const int n = 12;
                        for (int i = 0; i < n; ++i) {
                            const double st = pt.length / n;
                            const V2d d = dir_of_heading(h + (pt.radius != 0 ? st / 2 / pt.radius * 57.29578 : 0));
                            g.DrawLine(&bl, P(x, y), P(x + d.x * st, y + d.y * st));
                            x += d.x * st, y += d.y * st;
                            if (pt.radius != 0) h += st / pt.radius * 57.29578;
                        }
                    }
                }
                g.ResetClip();
            }
            Gdiplus::Font fo(L"Segoe UI", 13);
            Gdiplus::SolidBrush wh(Gdiplus::Color(255, 255, 255));
            const std::wstring tx(ids[q].begin(), ids[q].end());
            g.DrawString(tx.c_str(), -1, &fo, Gdiplus::PointF(static_cast<float>(X + 4), static_cast<float>(Y + 2)), &wh);
        }
        std::printf("corners told %d of %d\n", told, corners);
        CLSID png;
        CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
        bmp.Save(fs::path(argv[2]).c_str(), &png, nullptr);
    }
    Gdiplus::GdiplusShutdown(tok);
    return 0;
}
