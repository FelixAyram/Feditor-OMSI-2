// Railway stations (station_shapes.hpp): where their platforms lie, which outlines are a roof or the station, their models.
// Part of the self test. No network, no map.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "editor/post_share.hpp"
#include "routegen/station_shapes.hpp"

static void checks_estacion(const std::function<void(const char*, bool)>& check) {
    using namespace omsi;
    using namespace omsi::routegen;
    namespace st = omsi::routegen::station;
    const auto close = [](double a, double b, double by = 0.06) { return std::fabs(a - b) < by; };
    const auto straight = [](double x, double half) { return std::vector<V2d>{{x, -half}, {x, half}}; };
    const auto clear_of = [](const std::vector<st::Cut>& v, const st::Tracks& t) { // the nearest a corner of it comes to a track
        double g = 1e9;
        for (const auto& c : v)
            for (const double q : {c.lo, (c.lo + c.hi) / 2, c.hi}) g = (std::min)(g, t.nearest(c.o + c.r * q, 9).gap);
        return g;
    };
    { // a line beside a track: moved until a train goes by, as wide as told, its free side away from it
        st::Tracks t;
        t.add(straight(0, 200));
        const st::Place at{&t, {}, {}};
        const auto near_ = st::along_line(straight(1.0, 40), 3.5, false, at), far_ = st::along_line(straight(-3.4, 40), 3.5, false, at);
        check("estacion: un anden dibujado casi sobre la via se corre a 1,6 m y conserva su ancho", near_.size() > 5 && close(clear_of(near_, t), st::kClear) && close(near_[3].hi - near_[3].lo, 3.5) && near_[3].rail_lo != near_[3].rail_hi);
        check("estacion: el del otro lado se arrima a la via por el suyo", close(clear_of(far_, t), st::kClear) && std::all_of(far_.begin(), far_.end(), [](const st::Cut& c) { return (c.o + c.r * ((c.lo + c.hi) / 2)).x < -1.6; }));
        const auto v = st::stretches(near_, 1.2, false, at);
        check("estacion: el anden es una sola pieza con su rampa en cada punta", v.size() == 1 && v[0].front().down && v[0].back().down && close(st::long_of(v[0]), 80 + 2 * 1.2 * 9, 0.5));
        const st::Place cut{&t, [](V2d p) { return std::fabs(p.y - 10) - 4; }, {}};
        check("estacion: una calle que lo cruza lo parte en dos", st::stretches(st::along_line(straight(1.0, 40), 3.5, false, cut), 1.2, false, cut).size() == 2);
        st::Place hole{&t, {}, {}}; // (the stairs of a metro, between two of its cuts)
        hole.dug = [](V2d p) { return std::fabs(p.y - 12.4) < 1.5; };
        const auto halves = st::stretches(st::along_line(straight(1.0, 40), 3.5, false, hole), 1.2, false, hole);
        check("estacion: una boca de subte lo parte y ninguna mitad la tapa", halves.size() == 2 && std::all_of(halves.begin(), halves.end(), [](const std::vector<st::Cut>& v) {
                  for (std::size_t i = 0; i + 1 < v.size(); ++i)
                      if (st::gap_to(v[i], v[i + 1], {-3.3, 12.4}) < 1 || st::gap_to(v[i], v[i + 1], {3.3, 12.4}) < 1) return false;
                  return true;
              }));
        const st::Place tight{&t, [](V2d p) { return 4.0 - std::fabs(p.x); }, {}};
        const auto thin = st::along_line(straight(1.0, 40), 3.5, false, tight);
        check("estacion: junto a una calle se angosta y no la pisa", thin[4].ok && thin[4].hi - thin[4].lo < 2.4 && thin[4].hi - thin[4].lo >= 1.5);
    }
    { // between two tracks, and round a curve
        st::Tracks t;
        std::vector<V2d> a, b, mid;
        for (double s = -100; s <= 100; s += 4) {
            const double w = s / 300;
            a.push_back({300 - 295 * std::cos(w), 295 * std::sin(w)}), b.push_back({300 - 305 * std::cos(w), 305 * std::sin(w)});
            if (std::fabs(s) < 70) mid.push_back({300 - 300.8 * std::cos(w), 300.8 * std::sin(w)});
        }
        t.add(a), t.add(b);
        const st::Place at{&t, {}, {}};
        const auto v = st::along_line(mid, 3.5, false, at);
        check("estacion: entre dos vias es un anden central, de una a la otra", v[5].rail_lo && v[5].rail_hi && close(v[5].hi - v[5].lo, 10 - 2 * st::kClear, 0.15));
        check("estacion: y sigue la curva", clear_of(v, t) > st::kClear - 0.08 && clear_of(v, t) < st::kClear + 0.08);
        const auto by_one = st::along_line(a, 3.5, false, at); // (one drawn on the track itself: beside it, no wider for it)
        check("estacion: el dibujado junto a una de las dos no llena el hueco", by_one[10].ok && by_one[10].hi - by_one[10].lo < 3.6);
        std::vector<V2d> ring;
        for (double s = -60; s <= 60; s += 10) ring.push_back({300 - 303.2 * std::cos(s / 300), 303.2 * std::sin(s / 300)});
        for (double s = 60; s >= -60; s -= 10) ring.push_back({300 - 296.6 * std::cos(s / 300), 296.6 * std::sin(s / 300)});
        const auto r = st::across_ring(ring, false, at);
        check("estacion: el dibujado como contorno tambien, sin pisar las vias", r.size() > 10 && r[6].ok && clear_of(r, t) > st::kClear - 0.08 && r[6].hi - r[6].lo > 6);
    }
    { // nobody drew them
        const auto l = st::look_of("AR");
        st::Tracks one, two, wide;
        one.add(straight(0, 300)), two.add(straight(-2, 300)), two.add(straight(2, 300)), wide.add(straight(-5, 300)), wide.add(straight(5, 300));
        const auto a = st::unmapped({{8, 0}, false, false}, one, l), b = st::unmapped({{3, 5}, false, false}, two, l), c = st::unmapped({{1, 0}, true, false}, wide, l);
        const auto span = [](const std::vector<V2d>& p) { double s = 0; for (std::size_t i = 1; i < p.size(); ++i) s += len(p[i] - p[i - 1]); return s; };
        check("estacion: sin anden en el mapa y con una via, uno, del lado de la estacion", a.size() == 1 && a[0][3].x > 1.6 && close(span(a[0]), l.usual, 6));
        check("estacion: con dos vias juntas, uno de cada lado", b.size() == 2 && b[0][3].x < -3 && b[1][3].x > 3);
        check("estacion: con las vias separadas, uno central, y mas corto en un apeadero", c.size() == 1 && close(c[0][3].x, 0) && close(span(c[0]), l.halt, 6));
        check("estacion: lejos de toda via, ninguno", st::unmapped({{90, 0}, false, false}, one, l).empty());
    }
    { // how high, by country
        check("estacion: alturas de cada pais", close(st::look_of("AR").high, 1.05) && close(st::look_of("DE").high, 0.76) && close(st::look_of("AT").high, 0.55) && close(st::look_of("GB").high, 0.915) && close(st::look_of("JP").high, 1.1) && close(st::look_of("FR").high, 0.55) && st::look_of("US").high < 0.4);
        check("estacion: techos y edificio de cada pais y epoca", st::look_of("AR").canopy == st::Canopy::iron && st::look_of("AR").house == 'e' && st::look_of("DE").canopy == st::Canopy::butterfly && st::look_of("DE").house == 'p' && st::look_of("AR", 2010).house == 'c');
    }
    { // what an outline is
        const auto as = [](const char* kind, double area, double on, double gap, int floors = 0, bool inside = false) {
            st::Outline o;
            o.kind = kind, o.area = area, o.on = on, o.gap = gap, o.floors = floors, o.inside = inside, o.rail = gap + 3;
            return st::what_is(o);
        };
        using B = st::Becomes;
        check("estacion: un contorno sobre el anden es su techo", as("roof", 200, 180, 0) == B::roof && as("yes", 200, 190, 0) == B::roof);
        check("estacion: el que esta parte encima es techo y edificio", as("train_station", 800, 330, 0) == B::both && as("", 300, 60, 0) == B::both);
        check("estacion: el de al lado, en su terreno, es la estacion", as("yes", 160, 0, 3, 0, true) == B::hall && as("train_station", 300, 0, 5) == B::hall);
        check("estacion: las terminales y las casas de los vecinos quedan como estaban", as("train_station", 9000, 900, 0) == B::as_ever && as("house", 120, 0, 6) == B::as_ever && as("yes", 160, 0, 12) == B::as_ever && as("apartments", 400, 30, 0, 8) == B::as_ever);
        check("estacion: en el terreno de la estacion, lo que pisa el anden es de ella aunque le cuenten tres pisos", as("yes", 929, 234, 0, 3, true) == B::both && as("yes", 929, 234, 0) == B::both && as("yes", 400, 30, 0, 8) == B::as_ever);
    }
    { // Burlington Road West, Blackpool: the platforms of a tramway that do not say so, and a railway station 300 m away
        st::Tracks all, trains;
        all.add({{0, -80}, {0, 80}}), all.add({{300, -80}, {300, 80}}), trains.add({{300, -80}, {300, 80}});
        check("estacion: un anden junto al tranvia es del tranvia", st::by_tram_only({{3, -20}, {3, 20}}, all, trains));
        check("estacion: uno junto al tren, o sin via cerca, no", !st::by_tram_only({{304, -20}, {304, 20}}, all, trains) && !st::by_tram_only({{100, -20}, {100, 20}}, all, trains));
        all.add({{9, -80}, {9, 80}}), trains.add({{9, -80}, {9, 80}});
        check("estacion: uno entre el tranvia y el tren sigue siendo de tren", !st::by_tram_only({{4, -20}, {4, 20}}, all, trains));
    }
    { // Pleasure Beach, Blackpool: the end of the siding half a metre beside the line, 5 degrees across it
        std::vector<Edge> e(3);
        for (auto& q : e) q.tags.emplace_back("railway", "tram");
        e[0].pts = {{0, -100}, {0, 100}};
        e[1].pts = {{-9.1, -60}, {-4.2, -40}, {-1.6, -20}, {-0.5, 0}};
        e[2].pts = {{60, 0}, {30, 1}, {0.4, 1}}; // (one that meets it square is left alone)
        join_switches(e, 1);
        const auto& p = e[1].pts;
        const V2d d = norm(p.back() - p[p.size() - 2]);
        check("desvio: la via que termina en otra llega hasta ella y siguiendola", std::fabs(p.back().x) < 0.02 && std::fabs(d.x) < 0.02 && len(p.front() - V2d{-9.1, -60}) < 1e-9);
        check("desvio: la principal y la que la corta de traves no se mueven", e[0].pts.size() == 2 && e[2].pts.size() == 3 && std::fabs(e[2].pts.back().x - 0.4) < 1e-9);
    }
    { // the loop there: one track that ends on itself
        std::vector<Edge> e(1);
        e[0].tags.emplace_back("railway", "tram");
        e[0].pts = {{0.1, 0}, {-4, -20}, {-20, -60}, {-50, -60}, {-50, 60}, {-20, 60}, {0, 40}, {0, -100}};
        join_switches(e, 0);
        const auto& p = e[0].pts;
        const V2d d = norm(p[1] - p[0]);
        check("desvio: la que vuelve sobre si misma tambien", std::fabs(p[0].x) < 0.02 && std::fabs(d.x) < 0.05 && len(p.back() - V2d{0, -100}) < 1e-9);
    }
    { // Adrogue: two tracks with a slight curve, a platform on either side, an outline that is roof and station in one
        st::Tracks t;
        t.add({{31.8, -281.1}, {18.2, -115.4}, {4.3, 38.9}, {-27.8, 383.5}}), t.add({{-21.2, 387.7}, {8.3, 39.2}, {22.4, -112.5}, {37.2, -281.8}});
        const st::Place at{&t, {}, {}};
        const auto l = st::look_of("AR", 1872);
        auto w = st::stretches(st::along_line({{-8.5, 151.9}, {2.3, 29.6}, {9.9, -55.8}, {11.5, -74.4}}, l.wide, false, at), l.high + st::kRailTop, false, at);
        const auto e = st::stretches(st::along_line({{20.8, -72.8}, {2.6, 152.9}}, l.wide, false, at), l.high + st::kRailTop, false, at);
        check("estacion: Adrogue tiene sus dos andenes, fuera del paso de los trenes", w.size() == 1 && e.size() == 1 && clear_of(w[0], t) > st::kClear - 0.1 && clear_of(e[0], t) > st::kClear - 0.1 && st::long_of(w[0]) > 220);
        const std::vector<V2d> house{{-4.2, -55.2}, {6.7, -55.5}, {9.9, -55.8}, {2.3, 29.6}, {-3.8, 26.2}, {-6.1, -26.2}};
        const auto gap = [&](V2d p) { double g = 1e9; for (std::size_t i = 0; i + 1 < w[0].size(); ++i) g = (std::min)(g, st::gap_to(w[0][i], w[0][i + 1], p)); return g; };
        st::Outline o;
        o.kind = "train_station", o.area = 800, o.on = st::covered(house, gap), o.gap = 0;
        const auto roof = st::over_platform(house, w[0]);
        st::Hall h;
        const bool has = st::hall_behind(house, w[0], at, h);
        check("estacion: y su contorno es techo sobre el anden y estacion detras", st::what_is(o) == st::Becomes::both && roof.size() == 1 && roof[0].s1 - roof[0].s0 > 70 && has && h.wide > 10 && h.deep >= 3.6);
        const V2d mid = h.a + h.d * (h.wide / 2) + h.back * (h.deep / 2);
        check("estacion: el edificio no toca las vias y mira a ellas", t.nearest(mid, 60).gap > 5 && dot(t.nearest(mid, 60).p - mid, h.back) < 0);
        st::meet(w[0], h);
        check("estacion: el anden llega hasta su frente", close(gap(h.a + h.d * (h.wide / 2) - h.back * 0.1), -0.1, 0.25));
        // its models: heavy enough to see, light enough for the game, nothing that hangs over the track
        st::Model m;
        m.board = "f4_est_1.dds";
        st::Plan p;
        p.cuts = w[0], p.roofs = roof, p.canopy = l.canopy, p.named = true, p.houses[h.side > 0].push_back(h.at);
        for (auto& c : p.cuts) c.z = c.down ? 0.03 : l.high + st::kRailTop;
        st::draw_platform(m, p, l);
        double over = 1e9;
        for (const auto& v : m.m[0].vertices) over = (std::min)(over, t.nearest({v.position[0], v.position[1]}, 6).gap);
        check("estacion: nada del modelo del anden entra en el paso del tren", over > st::kClear - 0.12);
        check("estacion: y pesa poco", m.m[0].triangles.size() > 2000 && m.m[0].triangles.size() < 30000 && m.m[1].triangles.size() < m.m[0].triangles.size() / 4);
        check("estacion: y dice donde tiene algo puesto, dentro de su largo", m.full.size() > 10 && std::all_of(m.full.begin(), m.full.end(), [&](const st::Span& q) { return q.s1 > q.s0 && q.s0 > -1 && q.s1 < st::long_of(w[0]) + 1; }));
        const auto was = m.m[0].triangles.size();
        st::draw_hall(m, h, l.high + st::kRailTop, 0, true, l);
        check("estacion: el edificio tambien", m.m[0].triangles.size() > was + 150 && m.m[0].triangles.size() < was + 3000);
    }
    { // where a roof is, if nobody mapped any
        const auto big = st::roof_spans(180, 90, 0, false, {}), small_ = st::roof_spans(90, 10, 0, true, {}), told = st::roof_spans(180, 90, 2, false, {}), mapped = st::roof_spans(180, 90, 0, false, {{100, 120}, {30, 60}, {123, 130}});
        check("estacion: techos por largo y por lo que dice el mapa", big.size() == 1 && big[0].s1 - big[0].s0 > 40 && small_.size() == 1 && small_[0].s1 - small_[0].s0 < 8 && small_[0].s0 >= 0 && told[0].s1 - told[0].s0 > 140 && mapped.size() == 2 && close(mapped[1].s1, 130));
    }
    { // a tram's: low, narrow, on what is made as the sidewalk
        st::Tracks t;
        t.add(straight(0, 60));
        const st::Place at{&t, {}, {}};
        const auto v = st::stretches(st::along_line(straight(2.2, 15), 2.6, true, at), st::kTramHigh, true, at);
        st::Model m;
        st::Plan p;
        p.low = true, p.canopy = st::Canopy::shelter;
        if (!v.empty()) p.cuts = v[0];
        for (auto& c : p.cuts) c.z = c.down ? 0.02 : st::kTramHigh;
        st::draw_platform(m, p, st::look_of("DE"));
        float top = 0;
        for (const auto& q : m.m[0].vertices) top = (std::max)(top, q.position[2]);
        check("estacion: el de un tranvia sigue bajo y sin nada encima", v.size() == 1 && close(clear_of(v[0], t), st::kTramClear) && top < 0.4);
    }
    { // traffic lights: two posts in one place are one (Darlington, Tubwell Row)
        using editor::JunctionPole;
        const auto pole = [](int kind, float x, float y, float heading, int light) {
            JunctionPole p;
            p.kind = kind, p.x = x, p.y = y, p.heading_deg = heading, p.light = light;
            return p;
        };
        std::vector<JunctionPole> p{pole(0, 0, 0, 207, 0), pole(0, 0.1f, 0, 177, 2), pole(0, 6, 0, 30, 1), pole(0, 6.5f, 0, 150, 3), pole(2, 0.3f, 0.2f, 90, 4)};
        editor::share_posts(p);
        editor::stack_heads(p);
        check("semaforos: dos postes a menos de 1 m quedan en uno, el peaton aparte", p[0].host < 0 && p[1].host == 0 && p[2].host < 0 && p[3].host == 2 && p[4].host < 0);
        check("semaforos: dos cabezas que miran casi igual van una sobre otra; si no, a la misma altura", p[1].head_h > 3.8f && p[3].head_h < 3.0f);
        std::vector<JunctionPole> arm{pole(0, 0, 0, 0, 0), pole(0, 0.2f, 0, 90, 1)};
        arm[1].beam = 2;
        editor::share_posts(arm);
        check("semaforos: el que tiene brazo conserva su poste", arm[0].host == 1 && arm[1].host < 0 && arm[1].beam == 2);
        const std::vector<JunctionPole> was{pole(0, 0, 0, 0, 0), pole(0, 5, 0, 90, 1), pole(0, 20, 0, 90, 2)};
        auto now = was;
        std::vector<editor::JunctionParams::PoleOpt> moved(3);
        now[0].x = 4.5f, now[2].x = 22, moved[0].moved = moved[2].moved = true;
        editor::keep_apart(now, was, moved);
        check("semaforos: el que la foto corre encima de otro vuelve a su lugar, el otro no", now[0].x == 0 && !moved[0].moved && now[2].x == 22 && moved[2].moved);
    }
}
