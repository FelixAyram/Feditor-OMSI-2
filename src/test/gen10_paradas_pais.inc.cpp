// What stands and what is painted at the stops of some countries (1.50). Included by route_map_gen_test.cpp's self_test.
#include <cstdlib>
#include <functional>
#include <set>

#include "routegen/stop_looks.hpp"
#include "routegen/stop_marks.hpp"

static void checks_paradas_pais(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    { // Britain's bay, diagram 1025.1
        bool inside = true, solid = true, marks = true, words = true;
        for (const double kerb : {-1.0, 1.0})
            for (const double half : {7.5, 9.5, 11.5, 14.0}) {
                const double wide = 2.7;
                const auto v = british_bay(half, wide, kerb);
                int lines = 0, letters_up = 0, letters_down = 0;
                double painted = 0;
                for (const auto& p : v) {
                    double x0 = 9, x1 = -9, y0 = 99, y1 = -99;
                    for (const V2d q : p) x0 = (std::min)(x0, q.x), x1 = (std::max)(x1, q.x), y0 = (std::min)(y0, q.y), y1 = (std::max)(y1, q.y);
                    inside = inside && x0 > -wide / 2 - 0.01 && x1 < wide / 2 + 0.01 && y0 > -half - 0.01 && y1 < half + 0.01;
                    if (y1 - y0 > 2 * half - 0.3) ++lines, solid = solid && std::fabs(x1 - x0 - 0.2) < 1e-6 && kerb * x0 > 0 && kerb * x1 > wide / 2 - 0.3; // (200 mm, by the kerb)
                    else if (kerb * (x0 + x1) < -wide + 0.3) painted += y1 - y0; // the outer line
                    else if (std::fabs(y0) < half - 0.2 && std::fabs(y1) < half - 0.2) (y0 > 0 ? letters_up : letters_down) += 1;
                }
                solid = solid && lines == 1;
                marks = marks && painted > half * 0.9 && painted < half * 1.35; // (half of it marks, half gaps)
                words = words && letters_up >= 3 && letters_down >= 4;
                if (std::getenv("GEN_BAY_OUT") && kerb < 0 && half == 9.5)
                    for (const auto& p : v) {
                        for (const V2d q : p) std::printf("%.3f,%.3f ", q.x, q.y);
                        std::printf("#\n");
                    }
            }
        check("stops of Britain: the marks stay in the bay", inside);
        check("stops of Britain: a solid line of 200 mm by the kerb, and one alone", solid);
        check("stops of Britain: the outer line is as much paint as gaps", marks);
        check("stops of Britain: BUS ahead of STOP, across the bay", words);
        const auto a = british_bay(9.5, 2.7, -1), b = british_bay(9.5, 2.7, 1), c = british_bay(12.5, 2.7, -1);
        check("stops of Britain: its words the right way round from either kerb, twice in 24 m", a.size() == b.size() && c.size() > a.size() + 8);
    }
    { // whose its posts are
        const auto key = [](double la, double lo) { const auto f = stop_forms("GB", la, lo); return std::to_string(f.head.r) + " " + std::to_string(f.head.g) + " " + std::to_string(f.head.b) + f.word; };
        const auto london = key(51.5, -0.12), york = key(53.96, -1.08), manchester = key(53.48, -2.24), liverpool = key(53.41, -2.98), cardiff = key(51.48, -3.18), edinburgh = key(55.95, -3.19);
        check("stops of Britain: a post for each part of it", std::set<std::string>{london, york, manchester, cardiff, edinburgh}.size() == 5 && manchester == liverpool && key(54.28, -0.4) == york && key(53.82, -3.05) == york);
        check("stops of Britain: in both tongues in Wales alone", stop_forms("GB", 53.14, -4.27).word2 == "BUS STOP" && stop_forms("GB", 51.45, -2.58).word2.empty() && stop_forms("GB", 51.44, -2.86).word2.empty());
        bool none = true;
        int with = 0;
        for (const auto& [la, lo] : {std::pair{51.5, -0.12}, {53.96, -1.08}, {51.48, -3.18}}) {
            const auto f = stop_forms("GB", la, lo);
            for (const auto& k : f.sheds) none = none && k.coat != Coat::red; // (a red one is left out, whatever the country: none of them may be)
            for (unsigned i = 0; i < 200; ++i) {
                StopFacts s;
                s.seed = i * 104729 + 7, s.walk = 3.0, s.lines = 2;
                with += stop_look(f, s, 4).shed != Shed::none;
            }
        }
        check("stops of Britain: six in ten of a town's have a shelter, and none is red", none && with > 270 && with < 450);
    }
    { // Argentina: what people walk by, and no strip across the sidewalk but where there is one
        bool strip = false, told = true, way = true, some = true;
        const Tags yes{{"highway", "bus_stop"}, {"tactile_paving", "yes"}}, shed{{"highway", "bus_stop"}, {"shelter", "yes"}};
        const auto any = [](double, double, double, bool) { return true; };
        for (const auto& [la, lo] : {std::pair{-34.6037, -58.3816}, {-34.7608, -58.4060}, {-31.42, -64.18}}) {
            const auto f = stop_forms("AR", la, lo);
            int n = 0;
            for (unsigned i = 0; i < 300; ++i) {
                StopFacts s;
                s.seed = i * 7919 + 3, s.walk = 1.6 + 0.01 * i, s.lines = 1 + static_cast<int>(i % 6), s.big = i % 9 == 0;
                strip = strip || stop_look(f, s, 3).tactile;
                s.tags = &yes;
                told = told && stop_look(f, s, 3).tactile;
                s.tags = &shed;
                const auto l = stop_look(f, s, 3);
                if (l.shed == Shed::none) continue;
                const auto p = seat_shed(l.shed, s.walk, false, false, any, f.free);
                if (!p.ok) continue;
                ++n;
                way = way && (std::max)(s.walk - p.off - p.deep / 2, p.off - p.deep / 2) >= 1.5 - 1e-6; // behind it or before it
            }
            some = some && n > 100;
        }
        check("stops of Argentina: no paving across the sidewalk but where the map has it", !strip && told);
        check("stops of Argentina: 1.5 m to walk by the shelter", way && some);
    }
    { // Hong Kong has all of its own: a post in both tongues, lamps, lights of Britain's kind with no button
        const auto f = stop_forms("HK", 22.32, 114.17);
        const auto l = signal_look("HK", 22.32, 114.17);
        const auto lamp = lamp_look({"HK", 1, 10, false, false, 77});
        check("stops of Hong Kong: its post, its lamps and its lights", f.town == Pole::flag && f.word == "巴士站" && f.word2 == "BUS STOP" && l.place.near_side && l.place.beyond == 2 && !l.button && lamp.form == LampForm::straight);
    }
    { // the red poles: Oviedo, Gijon, Aviles, Cangas del Narcea, Llanes, Taramundi, Castropol; and round it Ribadeo, Villablino, Potes, Riano, Unquera, Leon
        bool in = true, out = true;
        for (const auto& [la, lo] : {std::pair{43.362, -5.849}, {43.535, -5.662}, {43.556, -5.922}, {43.178, -6.549}, {43.420, -4.755}, {43.360, -7.108}, {43.527, -7.030}, {42.942, -6.50}}) in = in && in_asturias(la, lo);
        for (const auto& [la, lo] : {std::pair{43.535, -7.042}, {42.935, -6.320}, {43.154, -4.623}, {42.975, -5.007}, {43.373, -4.505}, {42.60, -5.57}}) out = out && !in_asturias(la, lo);
        check("stops of Asturias: in the Principality and not across its rivers and passes", in && out);
    }
}
