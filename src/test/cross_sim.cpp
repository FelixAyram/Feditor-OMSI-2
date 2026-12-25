// cross_sim <folder of OMSI_CROSS_DUMP> <out.png> <crossing>...: each crossing made again on its own and drawn beside
// its aerial, in a second and with no map. "worst <n> [from]" / "some <n> [from]" pick them; "all" only measures.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>

#include "omsi/path_utf8.hpp"
#include "routegen/cross_case.hpp"
#include "routegen/crossing_fit.hpp"

using namespace omsi;
using namespace omsi::routegen;
namespace fs = std::filesystem;

namespace {
struct Out {
    CrossCase c;
    editor::JunctionResult r;
    CrossFlaws f;
    double blind = 0; // its score without the photo as a witness
    double like0 = 0, like = 0; // how much of it agrees with the photo: as planned, as fitted to it
    std::string why;
    double ms = 0;
    std::string note;
    int vtx = 0;
};
// as the generator does it: the corners off the photo, unless that leaves less room for the lanes
void make(Out& o) {
    const auto t0 = std::chrono::steady_clock::now();
    auto& p = o.c.p;
    if (std::getenv("SIM_LOG")) p.quiet = false;
    if (std::getenv("SIM_KIND")) p.kind = std::atoi(std::getenv("SIM_KIND")), p.ways_first = true;
    const SeenAt seen = [&o](V2d q) { return o.c.at(q); };
    const auto ways = p.ways; // (the map's streets: what it is judged by)
    if (!o.c.bgr.empty()) p.green_at = grass_on(seen, ways);
    o.r = editor::build_junction(o.c.arms, {}, p);
    if (!o.r.error.empty() && p.kind == 1) {
        p.kind = 0;
        o.r = editor::build_junction(o.c.arms, {}, p);
    }
    if (p.kind == 0 && !o.c.bgr.empty() && o.r.error.empty()) {
        const auto told = read_aerial_cross(o.r.arms, seen, p.corner_radius);
        if (told.told) {
            auto q = p;
            q.corner_radii = told.radii;
            auto r2 = editor::build_junction(o.c.arms, {}, q);
            if (r2.error.empty() && r2.off_road_paths <= o.r.off_road_paths) o.r = std::move(r2), p = q;
        }
    }
    ring_as_streets(o.c.arms, {}, p, o.r, o.c.near_);
    bare_walks(o.c.arms, {}, p, o.r, o.c.near_);
    if (!o.c.bgr.empty() && o.r.error.empty() && !std::getenv("SIM_PLAIN")) { // as Gen::fit_photo
        auto f = fit_crossing(o.c.arms, {}, p, o.r, read_crossing(o.r.arms, seen, {}), [&, had = -1.0](const editor::JunctionResult& r, const editor::JunctionParams& q) mutable {
            editor::JunctionParams w;
            w.kind = q.kind, w.ways = ways;
            auto x = flaws_of(r, w, o.c.near_, &seen);
            if (had < 0) had = x.extra; // (the first one is the crossing as it was)
            const double more = (std::max)(0.0, x.extra - had - 20.0); // (what the photo shows as road is not in extra)
            x.extra = 0;
            return x.score() + more * 0.5;
        });
        o.like0 = f.like_before, o.like = f.like, o.why = f.why;
        if (f.better) p = std::move(f.prm), o.r = std::move(f.made);
    }
    o.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    auto as_mapped = p;
    as_mapped.ways = ways;
    o.f = flaws_of(o.r, as_mapped, o.c.near_, &seen);
    o.blind = flaws_of(o.r, as_mapped, o.c.near_).score();
    o.vtx = static_cast<int>(o.r.mesh.vertices.size());
    o.note = o.r.error.empty() ? o.r.ways_note : "error";
    if (o.note.empty()) o.note = o.r.from_ways ? "ground" : "plain";
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    const fs::path dir = argv[1];
    std::vector<int> ids;
    const std::string mode = argv[3];
    const auto n = static_cast<std::size_t>(argc > 4 ? std::atoi(argv[4]) : 12), from = static_cast<std::size_t>(argc > 5 ? std::atoi(argv[5]) : 0);
    if (mode == "area" && argc > 5) { // area x y [metres]: every crossing there at its place, the photo beside it
        const V2d mid{std::atof(argv[4]), std::atof(argv[5])};
        const double span = argc > 6 ? std::atof(argv[6]) : 400.0;
        std::vector<std::pair<V2d, Out>> v;
        for (const auto& e : fs::directory_iterator(dir)) {
            if (e.path().extension() != ".txt") continue;
            Out o;
            if (!load_case(dir, std::atoi(e.path().stem().string().c_str() + 1), o.c)) continue;
            const auto at = o.c.note.find(" at ");
            V2d q;
            if (at == std::string::npos || std::sscanf(o.c.note.c_str() + at, " at %lf,%lf", &q.x, &q.y) != 2) continue;
            if (std::fabs(q.x - mid.x) > span * 0.5 + 60 || std::fabs(q.y - mid.y) > span * 0.5 + 60) continue;
            make(o);
            v.push_back({q, std::move(o)});
        }
        ULONG_PTR tok = 0;
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&tok, &in, nullptr);
        {
            constexpr int S = 950;
            const double k = S / span;
            Gdiplus::Bitmap bmp(S * 2 + 4, S, PixelFormat32bppRGB);
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.Clear(Gdiplus::Color(96, 122, 72));
            for (int pass = 0; pass < 4; ++pass) // photos, streets, crossings, numbers
                for (auto& [q, o] : v) {
                    const auto P = [&, q = q](int pn, double x, double y) { return Gdiplus::PointF(static_cast<float>(pn * (S + 4) + S / 2 + (q.x + x - mid.x) * k), static_cast<float>(S / 2 - (q.y + y - mid.y) * k)); };
                    if (pass == 0 && !o.c.bgr.empty()) {
                        const int side = o.c.side(), row = (side * 3 + 3) & ~3;
                        std::vector<unsigned char> px(static_cast<std::size_t>(row) * static_cast<std::size_t>(side));
                        for (int y = 0; y < side; ++y) std::copy_n(&o.c.bgr[static_cast<std::size_t>(y) * side * 3], side * 3, &px[static_cast<std::size_t>(y) * row]);
                        Gdiplus::Bitmap im(side, side, row, PixelFormat24bppRGB, px.data());
                        g.SetClip(Gdiplus::Rect(0, 0, S, S));
                        const auto c = P(0, -60, 60);
                        g.DrawImage(&im, Gdiplus::RectF(c.X, c.Y, static_cast<float>(120 * k), static_cast<float>(120 * k)));
                    }
                    g.SetClip(Gdiplus::Rect(S + 4, 0, S, S));
                    if (pass == 1)
                        for (const auto* l : {&o.c.near_, &o.c.own})
                            for (const auto& w : *l) {
                                Gdiplus::Pen pen(l == &o.c.own ? Gdiplus::Color(92, 92, 96) : Gdiplus::Color(70, 80, 100), static_cast<float>(w.half * 2 * k));
                                std::vector<Gdiplus::PointF> pt;
                                for (std::size_t i = 0; i < w.x.size(); ++i) pt.push_back(P(1, w.x[i], w.y[i]));
                                g.DrawLines(&pen, pt.data(), static_cast<int>(pt.size()));
                            }
                    if (pass == 2) {
                        const auto& r = o.r;
                        std::vector<std::pair<float, std::size_t>> order;
                        for (std::size_t t = 0; t < r.mesh.triangles.size(); ++t) {
                            const auto& tr = r.mesh.triangles[t];
                            order.push_back({(tr.material == 0 ? -1e4f : 0.f) + r.mesh.vertices[tr.i0].position[2] + r.mesh.vertices[tr.i1].position[2] + r.mesh.vertices[tr.i2].position[2], t});
                        }
                        std::sort(order.begin(), order.end());
                        for (const auto& [z, t] : order) {
                            const auto& tr = r.mesh.triangles[t];
                            const auto& m = r.materials[tr.material];
                            const std::string file = path_utf8(m.file.filename());
                            Gdiplus::Color col(210, 235, 235, 235);
                            if (tr.material == 0) col = Gdiplus::Color(70, 70, 78);
                            else if (m.generated == "grass") col = Gdiplus::Color(90, 150, 70);
                            else if (file == "f4_vereda.bmp") col = Gdiplus::Color(182, 180, 172);
                            else if (file == "f4_cordon.bmp") col = Gdiplus::Color(140, 140, 136);
                            Gdiplus::PointF w[3];
                            int i = 0;
                            for (const auto vi : {tr.i0, tr.i1, tr.i2}) w[i++] = P(1, r.mesh.vertices[vi].position[0] + r.cx, r.mesh.vertices[vi].position[1] + r.cy);
                            Gdiplus::SolidBrush b(col);
                            g.FillPolygon(&b, w, 3);
                        }
                    }
                    if (pass == 3) {
                        Gdiplus::Font fo(L"Segoe UI", 9);
                        Gdiplus::SolidBrush b(o.f.score() > 25 ? Gdiplus::Color(255, 60, 40) : Gdiplus::Color(255, 240, 0));
                        g.DrawString(std::to_wstring(o.c.id).c_str(), -1, &fo, P(1, 0, 0), &b);
                    }
                }
            CLSID png;
            CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
            bmp.Save(fs::path(argv[2]).c_str(), &png, nullptr);
        }
        Gdiplus::GdiplusShutdown(tok);
        std::printf("%zu crossings\n", v.size());
        return 0;
    }
    const bool pick = mode == "some" || mode == "worst" || mode == "all";
    if (pick) {
        for (const auto& e : fs::directory_iterator(dir))
            if (e.path().extension() == ".txt") ids.push_back(std::atoi(e.path().stem().string().c_str() + 1));
        std::sort(ids.begin(), ids.end());
        if (mode == "some") {
            std::vector<int> v;
            for (std::size_t i = from; i < ids.size() && v.size() < n; i += (std::max)(std::size_t{1}, ids.size() / n)) v.push_back(ids[i]);
            ids = v;
        }
    } else {
        for (int i = 3; i < argc; ++i) ids.push_back(std::atoi(argv[i]));
    }
    std::vector<Out> v(ids.size());
    {
        std::atomic<std::size_t> at{0};
        std::vector<std::thread> th;
        for (unsigned k = 0; k < (std::max)(1u, std::thread::hardware_concurrency()); ++k)
            th.emplace_back([&] {
                for (std::size_t i; (i = at++) < ids.size();) {
                    if (!load_case(dir, ids[i], v[i].c)) continue;
                    make(v[i]);
                    if (mode == "worst" || mode == "all") v[i].c.bgr.clear(), v[i].r = {}; // (made again below if it is drawn)
                }
            });
        for (auto& t : th) t.join();
    }
    if (mode == "worst" || mode == "all") {
        CrossFlaws s;
        double ms = 0, l0 = 0, l1 = 0;
        int bad = 0, off = 0, errors = 0, clean = 0, blind = 0;
        std::sort(v.begin(), v.end(), [](const Out& a, const Out& b) { return a.f.score() > b.f.score(); });
        for (const auto& o : v) {
            s.off += o.f.off, s.lane += o.f.lane, s.hole += o.f.hole, s.street += o.f.street, s.lost += o.f.lost, s.extra += o.f.extra, s.tight += o.f.tight, s.kink += o.f.kink, s.none += o.f.none, s.proven += o.f.proven, s.bends += o.f.bends, blind += o.blind > 25;
            l0 += o.like0, l1 += o.like;
            ms += o.ms, off += o.f.off > 0, errors += o.f.error, bad += o.f.score() > 25, clean += o.f.score() < 8;
        }
        std::printf("%zu crossings: clean %d, bad %d, errors %d, with a lane over a kerb %d; %.0f ms of work\nsum: %s\n", v.size(), clean, bad, errors, off, ms, s.text().c_str());
        std::printf("bad if asphalt off the map's streets counted where the photo shows road too: %d\n", blind);
        if (l0 > 0) std::printf("like the photo: %.1f %% -> %.1f %%\n", 100 * l0 / static_cast<double>(v.size()), 100 * l1 / static_cast<double>(v.size()));
        const auto show = [&](const char* what, auto get) {
            auto w = v;
            std::sort(w.begin(), w.end(), [&](const Out& a, const Out& b) { return get(a) > get(b); });
            std::printf("%s:", what);
            for (std::size_t i = 0; i < w.size() && i < 14 && get(w[i]) > 0; ++i) std::printf(" %d(%.0f)", w[i].c.id, static_cast<double>(get(w[i])));
            std::printf("\n");
        };
        show("off", [](const Out& o) { return o.f.off; });
        show("lane", [](const Out& o) { return o.f.lane; });
        show("hole", [](const Out& o) { return o.f.hole; });
        show("street", [](const Out& o) { return o.f.street; });
        show("lost", [](const Out& o) { return o.f.lost; });
        show("extra", [](const Out& o) { return o.f.extra; });
        show("tight", [](const Out& o) { return o.f.tight; });
        show("kink", [](const Out& o) { return o.f.kink; });
        show("none", [](const Out& o) { return o.f.none; });
        show("slow", [](const Out& o) { return o.ms; });
        show("vertices", [](const Out& o) { return o.vtx; });
        std::map<std::string, std::vector<int>> why;
        for (const auto& o : v) why[o.note].push_back(o.c.id);
        for (const auto& [k, l] : why) {
            std::printf("%s: %zu |", k.c_str(), l.size());
            for (std::size_t i = 0; i < l.size() && i < 16; ++i) std::printf(" %d", l[i]);
            std::printf("\n");
        }
        if (mode == "all") return 0;
        if (from < v.size()) v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(from));
        if (v.size() > n) v.resize(n);
        for (auto& o : v) {
            const int id = o.c.id;
            load_case(dir, id, o.c);
            make(o);
        }
    }
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::GdiplusStartup(&tok, &in, nullptr);
    {
        const char* env = std::getenv("SIM_M");
        const double span = env ? std::atof(env) : 90.0; // metres across a panel
        constexpr int S = 480, kCols = 2;
        const int rows = (static_cast<int>(v.size()) + kCols - 1) / kCols;
        Gdiplus::Bitmap bmp(S * 2 * kCols, S * rows, PixelFormat32bppRGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const double k = S / span;
        for (std::size_t q = 0; q < v.size(); ++q) {
            auto& o = v[q];
            const auto& r = o.r;
            std::printf("%d: %s [%s] | %s %s | like %.1f -> %.1f %s\n", o.c.id, o.f.text().c_str(), o.note.c_str(), o.c.note.c_str(), r.error.c_str(), o.like0 * 100, o.like * 100, o.why.c_str());
            const int X = static_cast<int>(q % kCols) * S * 2, Y = static_cast<int>(q / kCols) * S;
            for (int pn = 0; pn < 2; ++pn) {
                const auto P = [&](double x, double y) { return Gdiplus::PointF(static_cast<float>(X + pn * S + S / 2 + x * k), static_cast<float>(Y + S / 2 - y * k)); };
                g.SetClip(Gdiplus::Rect(X + pn * S, Y, S - 2, S - 2));
                if (pn == 0 && !o.c.bgr.empty()) {
                    const int side = o.c.side(), row = (side * 3 + 3) & ~3; // (a bitmap's lines are multiples of 4 bytes)
                    std::vector<unsigned char> px(static_cast<std::size_t>(row) * static_cast<std::size_t>(side));
                    for (int y = 0; y < side; ++y) std::copy_n(&o.c.bgr[static_cast<std::size_t>(y) * side * 3], side * 3, &px[static_cast<std::size_t>(y) * row]);
                    Gdiplus::Bitmap im(side, side, row, PixelFormat24bppRGB, px.data());
                    g.DrawImage(&im, Gdiplus::RectF(static_cast<float>(X + S / 2 - 60 * k), static_cast<float>(Y + S / 2 - 60 * k), static_cast<float>(120 * k), static_cast<float>(120 * k)));
                } else {
                    Gdiplus::SolidBrush b(Gdiplus::Color(96, 122, 72));
                    g.FillRectangle(&b, X + pn * S, Y, S, S);
                }
                const auto way = [&](const editor::JunctionWay& w, Gdiplus::Color col, double half) {
                    Gdiplus::Pen pen(col, static_cast<float>(half * 2 * k));
                    std::vector<Gdiplus::PointF> pt;
                    for (std::size_t i = 0; i < w.x.size(); ++i) pt.push_back(P(w.x[i], w.y[i]));
                    pen.SetLineJoin(Gdiplus::LineJoinRound);
                    g.DrawLines(&pen, pt.data(), static_cast<int>(pt.size()));
                };
                if (pn)
                    for (const auto& w : o.c.near_) way(w, Gdiplus::Color(70, 80, 100), w.half);
                // the streets themselves
                Gdiplus::Pen cy(Gdiplus::Color(200, 0, 230, 255), 1.4f);
                Gdiplus::SolidBrush as(Gdiplus::Color(92, 92, 96));
                if (!o.c.own.empty()) { // as they are really laid
                    if (pn) {
                        for (const auto& w : o.c.own) way(w, Gdiplus::Color(92, 92, 96), w.half);
                        for (const auto& w : o.c.near_) way(w, Gdiplus::Color(70, 80, 100), w.half);
                    } else {
                        for (const auto& w : o.c.own)
                            for (const float sd : {-1.f, 1.f}) {
                                std::vector<Gdiplus::PointF> pt;
                                for (std::size_t i = 0; i < w.x.size(); ++i) {
                                    const std::size_t a = i ? i - 1 : 0, b = (std::min)(i + 1, w.x.size() - 1);
                                    const V2d s = right_of(norm(V2d{w.x[b], w.y[b]} - V2d{w.x[a], w.y[a]})) * (sd * w.half);
                                    pt.push_back(P(w.x[i] + s.x, w.y[i] + s.y));
                                }
                                g.DrawLines(&cy, pt.data(), static_cast<int>(pt.size()));
                            }
                    }
                }
                for (const auto& a : r.arms) {
                    if (!o.c.own.empty()) break;
                    const V2d d{a.dir_x, a.dir_y}, s = right_of(d), m{a.mouth_x, a.mouth_y};
                    const V2d l0 = m + s * a.u_l, r0 = m + s * a.u_r, l1 = l0 + d * 60, r1 = r0 + d * 60;
                    if (pn) {
                        const Gdiplus::PointF w[4] = {P(l0.x, l0.y), P(r0.x, r0.y), P(r1.x, r1.y), P(l1.x, l1.y)};
                        g.FillPolygon(&as, w, 4);
                    } else {
                        g.DrawLine(&cy, P(l0.x, l0.y), P(l1.x, l1.y));
                        g.DrawLine(&cy, P(r0.x, r0.y), P(r1.x, r1.y));
                    }
                }
                std::map<std::pair<std::pair<int, int>, std::pair<int, int>>, int> rim;
                const auto key = [&](std::uint32_t i) {
                    const auto& w = r.mesh.vertices[i];
                    return std::pair{static_cast<int>(std::lround(w.position[0] * 50)), static_cast<int>(std::lround(w.position[1] * 50))};
                };
                std::vector<std::pair<float, std::size_t>> order;
                for (std::size_t t = 0; t < r.mesh.triangles.size(); ++t) {
                    const auto& tr = r.mesh.triangles[t];
                    const auto& vs = r.mesh.vertices;
                    order.push_back({(tr.material == 0 ? -1e4f : 0.f) + vs[tr.i0].position[2] + vs[tr.i1].position[2] + vs[tr.i2].position[2], t});
                }
                std::sort(order.begin(), order.end());
                for (const auto& [z, t] : order) {
                    const auto& tr = r.mesh.triangles[t];
                    const auto& m = r.materials[tr.material];
                    const std::string file = path_utf8(m.file.filename());
                    Gdiplus::Color col(210, 235, 235, 235);
                    const bool road = tr.material == 0;
                    if (road) col = Gdiplus::Color(84, 84, 88);
                    else if (m.generated == "grass") col = Gdiplus::Color(90, 150, 70);
                    else if (file == "f4_vereda.bmp") col = Gdiplus::Color(182, 180, 172);
                    else if (file == "f4_cordon.bmp") col = Gdiplus::Color(140, 140, 136);
                    else if (m.generated.find("yellow") != std::string::npos) col = Gdiplus::Color(230, 190, 40);
                    if (pn) {
                        Gdiplus::PointF w[3];
                        int i = 0;
                        for (const auto vi : {tr.i0, tr.i1, tr.i2}) w[i++] = P(r.mesh.vertices[vi].position[0] + r.cx, r.mesh.vertices[vi].position[1] + r.cy);
                        Gdiplus::SolidBrush b(col);
                        g.FillPolygon(&b, w, 3);
                    }
                    if (road || file == "f4_cordon.bmp")
                        for (const auto& [a, b] : {std::pair{tr.i0, tr.i1}, std::pair{tr.i1, tr.i2}, std::pair{tr.i2, tr.i0}}) {
                            auto u = key(a), w = key(b);
                            if (u == w) continue;
                            if (w < u) std::swap(u, w);
                            rim[{u, w}] += road ? 1 : 100;
                        }
                }
                if (pn == 0) {
                    Gdiplus::Pen ye(Gdiplus::Color(255, 255, 225, 0), 1.8f);
                    for (const auto& [e, c] : rim)
                        if (c == 1 || c >= 100) g.DrawLine(&ye, P(e.first.first / 50.0 + r.cx, e.first.second / 50.0 + r.cy), P(e.second.first / 50.0 + r.cx, e.second.second / 50.0 + r.cy));
                } else {
                    for (const auto& w : o.c.p.ways) way(w, Gdiplus::Color(200, 255, 120, 0), 0.12);
                    Gdiplus::Pen bl(Gdiplus::Color(170, 60, 130, 255), 1.f);
                    for (const auto& pt : r.paths) {
                        if (pt.typ != 0) continue;
                        const auto l = line_of(pt, {r.cx, r.cy});
                        for (std::size_t i = 1; i < l.size(); ++i) g.DrawLine(&bl, P(l[i - 1].x, l[i - 1].y), P(l[i].x, l[i].y));
                    }
                }
                g.ResetClip();
            }
            Gdiplus::Font fo(L"Segoe UI", 11);
            Gdiplus::SolidBrush wh(Gdiplus::Color(255, 255, 255)), bk(Gdiplus::Color(150, 0, 0, 0));
            const std::string s = std::to_string(o.c.id) + "  " + o.f.text();
            const std::wstring tx(s.begin(), s.end());
            g.FillRectangle(&bk, X, Y, S * 2 - 2, 20);
            g.DrawString(tx.c_str(), -1, &fo, Gdiplus::PointF(static_cast<float>(X + 4), static_cast<float>(Y + 1)), &wh);
        }
        CLSID png;
        CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
        bmp.Save(fs::path(argv[2]).c_str(), &png, nullptr);
    }
    Gdiplus::GdiplusShutdown(tok);
    return 0;
}
