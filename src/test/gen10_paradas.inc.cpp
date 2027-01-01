// The bus stops of each country: what stands at them, decided off numbers alone, and their models.
// Included by route_map_gen_test.cpp's self_test (its `check` counts what fails).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "routegen/osm_data.hpp"
#include "routegen/stop_looks.hpp"
#include "routegen/stop_models.hpp"

static void checks_paradas(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    static const char* const kLands[] = {"", "AR", "UY", "PY", "CL", "PE", "CO", "BO", "EC", "VE", "MX", "BR", "US", "CA", "GB", "IE", "DE", "AT", "CH", "FR", "BE", "NL", "LU", "ES", "PT", "IT", "GR", "PL", "CZ", "SK", "HU", "SI", "HR", "RS", "RO", "BG", "SE", "NO", "DK",
        "FI", "RU", "UA", "KZ", "GE", "AM", "TR", "AE", "QA", "SA", "MA", "EG", "IL", "IR", "IN", "PK", "BD", "CN", "TW", "HK", "MO", "JP", "KR", "SG", "MY", "ID", "PH", "TH", "VN", "KH", "ZA", "KE", "SN", "NG", "AU", "NZ"};
    { // what each country has
        bool ok = true, narrow = true;
        std::set<std::string> kinds;
        for (const char* cc : kLands) {
            const auto f = stop_forms(cc, 40, 5);
            int town = 0, village = 0;
            for (const auto& k : f.sheds) town += k.town, village += k.village;
            ok = ok && !f.word.empty() && town > 0 && village > 0 && f.shed_town > 0 && f.shed_town <= 1;
            char key[64];
            std::snprintf(key, sizeof(key), "%d %d %d %d %d", static_cast<int>(f.town), static_cast<int>(f.head.r), static_cast<int>(f.head.g), static_cast<int>(f.head.b), static_cast<int>(f.picture));
            kinds.insert(key + f.word);
            for (unsigned i = 0; i < 40; ++i) {
                StopFacts s;
                s.seed = i * 7919 + 3, s.walk = 1.0 + 0.1 * i, s.lines = static_cast<int>(i % 7), s.town = i % 3 != 0;
                const auto l = stop_look(f, s, 11);
                narrow = narrow && (l.shed == Shed::none ? l.deep == 0 : l.deep > 0.7 && l.deep + kFreeWay <= s.walk && l.wide > 3);
                narrow = narrow && !(l.bench && s.walk < kFreeWay + 0.75) && !(l.bin && s.walk < kFreeWay + 0.9);
            }
        }
        check("stops: every country has its post and its shelters", ok);
        check("stops: not the same ones all over the world", kinds.size() > 45);
        check("stops: 1.2 m are left to walk by, whatever stands there", narrow);
    }
    { // Argentina: the city of Buenos Aires, and the rest
        const auto at = [](double la, double lo) { return stop_forms("AR", la, lo).town; };
        // Obelisco, Constitucion, Liniers, Barracas, Villa Soldati; then Avellaneda, Lanus, Banfield, Lomas de Zamora, San Martin, San Justo, Cordoba
        bool in = true, out = true;
        for (const auto& [la, lo] : {std::pair{-34.6037, -58.3816}, {-34.6277, -58.3808}, {-34.6398, -58.5235}, {-34.6450, -58.3800}, {-34.6650, -58.4430}}) in = in && at(la, lo) == Pole::arm;
        for (const auto& [la, lo] : {std::pair{-34.6620, -58.3655}, {-34.7077, -58.3900}, {-34.7440, -58.3960}, {-34.7608, -58.4060}, {-34.5750, -58.5370}, {-34.6830, -58.5590}, {-31.4200, -64.1900}}) out = out && at(la, lo) == Pole::blades;
        check("stops: the city of Buenos Aires has its own, what lies round it the others'", in && out && stop_forms("UY", -34.6037, -58.3816).town == Pole::plates);
        const auto city = stop_forms("AR", -34.6037, -58.3816), round = stop_forms("AR", -34.7608, -58.4060);
        int with = 0, posters = 0, green = 0, others = 0;
        bool same = true;
        for (unsigned i = 0; i < 600; ++i) {
            StopFacts s;
            s.seed = i * 104729 + 7, s.walk = 3.5, s.lines = 1 + static_cast<int>(i % 4);
            const auto a = stop_look(city, s, i % 9), b = stop_look(round, s, i % 9);
            same = same && a.pole == Pole::arm && (a.shed == Shed::none || (a.shed == Shed::bent && a.coat == Coat::black)) && b.pole == Pole::blades;
            with += a.shed != Shed::none, posters += a.poster >= 0;
            (b.shed == Shed::sheet && b.coat == Coat::green ? green : others) += b.shed != Shed::none;
        }
        check("stops: one kind of pole and of shelter all over Buenos Aires", same && posters > with / 2 && posters <= with);
        check("stops: some three in ten there have one", with > 130 && with < 260);
        check("stops: its suburbs have shelters of green sheet, and some others", green > 60 && others > 20);
        // the black plate: the numbers to the street, the long end to the houses, over people's heads, with any number of lines
        bool sides = true;
        for (const bool left : {false, true})
            for (const int n : {0, 1, 2, 6, 7, 14})
                for (const auto* f : {&city, &round}) {
                    StopText t;
                    t.name = "Av. Rivadavia / Medrano";
                    for (int i = 0; i < n; ++i) t.lines.push_back({std::to_string(100 + i), "Retiro", {"A", "B", "C", "D", "E"}, i % 5});
                    StopSheet sheet;
                    StopLook l;
                    l.pole = f->town;
                    const auto b = stop_post(sheet, *f, l, t, {}, left);
                    double street = 0, houses = 0, low = 9, top = 0;
                    for (const auto& v : b.m.vertices) {
                        const double x = (left ? -1.0 : 1.0) * v.position[0];
                        street = (std::min)(street, x), houses = (std::max)(houses, x), top = (std::max)(top, static_cast<double>(v.position[2]));
                        if (std::fabs(x) > 0.1) low = (std::min)(low, static_cast<double>(v.position[2]));
                    }
                    Image day, night;
                    sides = sides && street > -0.221 && street < -0.2 && low > 1.9 && top > 2.6 && top < 3.1 && (f == &city ? houses > 0.55 : houses < 0.23) && sheet.draw(day, night);
                }
        check("stops: Argentina's plates over people's heads, 0.22 m out to the street", sides);
    }
    { // what the map says goes first
        const auto f = stop_forms("DE", 52.5, 13.4);
        const Tags yes{{"highway", "bus_stop"}, {"shelter", "yes"}, {"bench", "yes"}, {"bin", "yes"}, {"tactile_paving", "yes"}, {"departures_board", "realtime"}}, no{{"shelter", "no"}, {"bench", "no"}, {"bin", "no"}, {"tactile_paving", "no"}, {"passenger_information_display", "no"}};
        bool all = true, none = true, slim = true, seat = true;
        std::set<std::pair<int, int>> kinds;
        int many = 0;
        for (unsigned i = 0; i < 400; ++i) {
            StopFacts s;
            s.seed = i * 104729 + 7, s.walk = 3.5, s.lines = 2, s.tags = &yes;
            const auto a = stop_look(f, s, 5);
            all = all && a.shed != Shed::none && a.seat && a.bin && a.tactile && a.live && !a.bench;
            kinds.insert({static_cast<int>(a.shed), static_cast<int>(a.coat)});
            s.tags = &no;
            const auto b = stop_look(f, s, 5);
            none = none && b.shed == Shed::none && !b.bench && !b.bin && !b.tactile && !b.live;
            s.tags = &yes, s.walk = 1.6;
            const auto c = stop_look(f, s, 5);
            slim = slim && c.shed == Shed::none;
            s.walk = 2.15;
            const auto e = stop_look(f, s, 5);
            slim = slim && (e.shed == Shed::bent || e.deep <= 2.15 - kFreeWay);
            s.tags = nullptr, s.walk = 3.5;
            const auto d = stop_look(f, s, 5);
            many += d.shed != Shed::none;
            s.bench_there = s.bin_there = true, s.tags = &yes;
            seat = seat && !stop_look(f, s, 5).bin;
        }
        check("stops: a shelter, a bench, a bin where the map says so", all);
        check("stops: none of them where it says no", none);
        check("stops: no shelter on a narrow sidewalk, a slim one on a middling one", slim);
        check("stops: a bin that is mapped is not put twice", seat);
        check("stops: two or three kinds of shelter in one place", kinds.size() >= 2 && kinds.size() <= 3);
        check("stops: some have one and some do not", many > 120 && many < 320);
        const auto g = stop_look(f, {&yes, 3.5, false, 2, false, true, false, false, 9}, 5), h = stop_look(f, {&yes, 3.5, false, 2, false, true, false, false, 9}, 5);
        check("stops: the same stop comes out the same", g.shed == h.shed && g.coat == h.coat && g.poster == h.poster && g.times == h.times);
    }
    { // where trams halt
        bool ok = true;
        for (const char* cc : kLands) {
            const auto f = tram_forms(stop_forms(cc, 40, 5));
            ok = ok && !f.word.empty() && f.word.find("BUS") == std::string::npos && f.word2.find("BUS") == std::string::npos && f.picture != Bus::side && f.picture != Bus::front;
        }
        check("stops: no bus on a tram's stop", ok && tram_forms(stop_forms("CZ", 50, 14)).word == "ZASTÁVKA");
    }
    { // where they stand
        bool ok = true;
        for (const Pole p : {Pole::flag, Pole::plates, Pole::disc, Pole::panel, Pole::square, Pole::totem, Pole::drum, Pole::board, Pole::arm, Pole::blades}) ok = ok && pole_off(pole_reach(p), 3) >= 0.6 && pole_off(pole_reach(p), 3) - pole_reach(p) >= 0.4 && pole_off(pole_reach(p), 1.0) < 0.85;
        check("stops: the post and its plates off the kerb", ok);
        const auto any = [](double, double, double, bool) { return true; };
        const auto free = seat_shed(Shed::glass, 3.0, false, false, any), ahead = seat_shed(Shed::glass, 3.0, false, false, [](double a, double, double, bool) { return a > 0; });
        const auto door = [](double, double, double, bool strict) { return !strict; };
        check("stops: the shelter behind the front door's place, by the back of a usual sidewalk", free.ok && free.along == -7.0 && std::fabs(free.off - 2.25) < 1e-6 && ahead.ok && ahead.along > 5);
        check("stops: before somebody's door only where the map has one", !seat_shed(Shed::glass, 3.0, false, false, door).ok && seat_shed(Shed::glass, 3.0, false, true, door).ok);
        bool kerb = true;
        for (int k = 1; k <= static_cast<int>(Shed::hoarding); ++k)
            for (const double walk : {2.0, 2.6, 3.0, 3.5, 4.2, 6.0}) {
                const auto what = static_cast<Shed>(k);
                const auto a = seat_shed(what, walk, false, false, any), b = seat_shed(what, walk, true, false, any);
                if (kerb_deep(what, walk) > 0) kerb = kerb && a.ok && a.off - a.deep / 2 > 0.75 && walk - a.off - a.deep / 2 >= kFreeWay - 1e-6;
                else if (a.ok) kerb = kerb && a.off - a.deep / 2 >= kFreeWay - 1e-6;
                if (b.ok) kerb = kerb && std::fabs(b.off + b.deep / 2 - walk + 0.05) < 1e-6;
            }
        check("stops: by the kerb with 1.2 m behind it, or at the back with 1.2 m before it", kerb && seat_shed(Shed::bent, 3.0, false, false, any).off < 1.5 && !seat_shed(Shed::bent, 1.8, false, false, any).ok);
    }
    { // the lines and the names
        const auto v = stop_lines({{"152", "Olivos", {}, 0}, {"10", "", {}, 0}, {"", "x", {}, 0}, {"9", "", {}, 0}, {"10", "", {}, 3}}, "9; 64,152 ;29");
        check("stops: each line once, in order, then the ones the map tells of", v.size() == 5 && v[0].ref == "9" && v[1].ref == "10" && v[2].ref == "152" && v[3].ref == "29" && v[4].ref == "64");
        const auto r = stop_rows("Avenida Rivadavia / Medrano", 17, 3), w = stop_rows("Terminal de Omnibus General San Martin", 14, 3), one = stop_rows("Bellevue", 17, 3);
        check("stops: a corner on two rows, a long name on three", r.size() == 2 && r[0] == "Av. Rivadavia" && r[1] == "Medrano" && w.size() == 3 && w[0] == "Terminal de" && one.size() == 1);
        check("stops: Latin letters or not", latin_name("Čapkova Đặng Łódź – x") && latin_name("Bến Thành") && !latin_name("Площадь") && !latin_name("渋谷") && !latin_name("سوق"));
        const Tags t{{"name:en", "Shibuya"}, {"name:ga", "Faiche"}};
        check("stops: the second name", stop_names("渋谷", &t, "JP").second == "Shibuya" && stop_names("彌敦道 Nathan Road", nullptr, "HK") == std::pair<std::string, std::string>{"彌敦道", "Nathan Road"} && stop_names("College Green", &t, "IE").second == "Faiche" && stop_names("Bellevue", &t, "CH").second.empty());
    }
    { // the models: open to the street from either hand, their letters never turned over
        StopText t;
        t.name = "Plaza / Norte", t.lines = {{"5", "Centro", {"A", "B", "C"}, 0}, {"12", "", {}, 0}, {"40", "Sur", {}, 0}};
        bool open = true, clear = true, read = true, upright = true, sheet_ok = true;
        const auto hit = [](const omsi::o3d::WritableMesh& m, V2d a, V2d c, double z) { // does anything stand between two places, so high up?
            for (const auto& tr : m.triangles) {
                const float *p = m.vertices[tr.i0].position, *q = m.vertices[tr.i1].position, *r = m.vertices[tr.i2].position;
                const double d[3] = {c.x - a.x, c.y - a.y, 0}, e1[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, e2[3] = {r[0] - p[0], r[1] - p[1], r[2] - p[2]};
                const double h[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]}, det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
                if (std::fabs(det) < 1e-9) continue;
                const double s[3] = {a.x - p[0], a.y - p[1], z - p[2]}, u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
                const double g[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]}, v = (d[0] * g[0] + d[1] * g[1] + d[2] * g[2]) / det, w = (e2[0] * g[0] + e2[1] * g[1] + e2[2] * g[2]) / det;
                if (u >= 0 && v >= 0 && u + v <= 1 && w > 0 && w < 1) return true;
            }
            return false;
        };
        // (as they are read: u goes to the reader's right, v down)
        const auto reads = [](const StopBody& b) {
            for (std::size_t i = 0; i + 3 < b.on_sheet.size(); i += 4) {
                const auto* v = &b.m.vertices[b.on_sheet[i].first];
                if (std::fabs(v[0].normal[2]) > 0.5f || std::fabs(v[1].uv[0] - v[0].uv[0]) < 0.99f || std::hypot(v[3].position[0] - v[0].position[0], v[3].position[1] - v[0].position[1]) > 1e-4) continue; // (upright ones)
                const double dx = v[1].position[0] - v[0].position[0], dy = v[1].position[1] - v[0].position[1]; // (who looks at it looks against its normal: right is n turned)
                if (dx * -v[0].normal[1] + dy * v[0].normal[0] <= 0 || (v[3].uv[1] - v[0].uv[1]) * (v[3].position[2] - v[0].position[2]) > 0) return false;
            }
            return true;
        };
        for (const char* cc : {"AR", "GB", "JP", "CN", "IN", "city"}) // (city: Buenos Aires)
            for (const bool left : {false, true}) {
                const auto f = std::string(cc) == "city" ? stop_forms("AR", -34.6037, -58.3816) : stop_forms(cc, 0, 0);
                const double s = left ? -1 : 1;
                StopSheet sheet;
                std::vector<StopBody> made;
                for (int k = 1; k <= static_cast<int>(Shed::hoarding); ++k) {
                    StopLook l;
                    l.shed = static_cast<Shed>(k), l.deep = shed_deep(l.shed, 3.4), l.wide = 4.4, l.poster = k % 4, l.lit = l.live = true;
                    const auto b = stop_shed(sheet, f, l, t, left);
                    const double y = l.shed == Shed::cabin ? 0.0 : -0.6;
                    open = open && !hit(b.m, {s * (-l.deep / 2 - 0.3), y}, {s * (l.deep / 2 - 0.62), y}, 1.2) && hit(b.m, {s * 0.1, y - 0.3}, {s * (l.deep / 2 + 0.2), y - 0.3}, l.shed == Shed::sheet ? 0.8 : 1.2);
                    clear = clear && std::all_of(b.m.vertices.begin(), b.m.vertices.end(), [&](const auto& v) { return v.position[2] > 1.84f || s * v.position[0] >= -l.deep / 2 - 0.07; });
                    read = read && reads(b);
                    made.push_back(b);
                }
                StopGround g{[](double a, double o) { return P3m{o - 0.8, a - 0.5, 0}; }, 3.2, 3.3, 1.6};
                for (int k = 0; k <= static_cast<int>(Pole::blades); ++k) {
                    StopLook l;
                    l.pole = static_cast<Pole>(k), l.times = l.live = l.bench = l.bin = l.tactile = true;
                    const auto b = stop_post(sheet, f, l, t, g, left);
                    clear = clear && std::all_of(b.m.vertices.begin(), b.m.vertices.end(), [&](const auto& v) { return s * v.position[0] >= -(std::max)(0.16, pole_reach(l.pole)) - (v.position[2] > 2.2f ? 0.35 : 0.06) || v.position[2] < 0.05f || (v.position[2] < 0.9f && s * v.position[0] >= -0.35); }); // (what is low, the bin: 0.45 m off the kerb, which is at -0.8)
                    read = read && reads(b);
                    made.push_back(b);
                }
                made.push_back(stop_station(sheet, f, t, 2.2, 24, 1, left));
                read = read && reads(made.back());
                for (const auto& b : made)
                    for (const auto& tr : b.m.triangles) { // (each face looks where its corners say)
                        const auto &p = b.m.vertices[tr.i0], &q = b.m.vertices[tr.i1], &r = b.m.vertices[tr.i2];
                        const double e[3] = {q.position[0] - p.position[0], q.position[1] - p.position[1], q.position[2] - p.position[2]}, h[3] = {r.position[0] - p.position[0], r.position[1] - p.position[1], r.position[2] - p.position[2]};
                        const double n[3] = {e[1] * h[2] - e[2] * h[1], e[2] * h[0] - e[0] * h[2], e[0] * h[1] - e[1] * h[0]};
                        upright = upright && n[0] * p.normal[0] + n[1] * p.normal[1] + n[2] * p.normal[2] > -1e-6;
                    }
                Image day, night;
                sheet_ok = sheet_ok && sheet.draw(day, night) && day.w <= 2048 && day.h <= 1024 && night.w * 2 == day.w;
                for (const auto& b : made)
                    for (const auto& [i, face] : b.on_sheet) {
                        float uv[2];
                        sheet.uv(face, b.m.vertices[i].uv[0], b.m.vertices[i].uv[1], uv);
                        sheet_ok = sheet_ok && uv[0] >= 0 && uv[0] <= 1 && uv[1] >= 0 && uv[1] <= 1;
                    }
            }
        check("stops: the shelters open to the street, from either hand", open);
        check("stops: nothing in the way before them", clear);
        check("stops: their letters are read the right way round, from either hand", read);
        check("stops: every face looks out", upright);
        check("stops: a tile's names on one picture", sheet_ok);
    }
}
