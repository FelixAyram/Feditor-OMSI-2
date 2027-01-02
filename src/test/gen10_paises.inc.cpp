// The looks of the world's countries, how they paint their streets, the houses in series (package "paises").
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "routegen/city_look.hpp"
#include "routegen/look_rules.hpp"
#include "routegen/street_look.hpp"

static void checks_paises(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    struct City {
        const char *name, *cc;
        double lat, lon;
        const char* look; // what it must look like, told its country or not
        const char* paint; // how a bus lane there is painted (nullptr: not looked at)
    };
    static const City kCities[] = {
        // as they were before there were any looks but the photographed ones
        {"Buenos Aires", "AR", -34.60, -58.44, "ba_palermo", "SOLO/BUS"}, {"Cordoba", "AR", -31.42, -64.18, "ba", "SOLO/BUS"}, {"Montevideo", "UY", -34.90, -56.17, "ba", "SOLO/BUS"}, {"Santiago", "CL", -33.45, -70.66, "ba", "SOLO/BUS"},
        {"Bogota", "CO", 4.65, -74.08, "ba", "SOLO/BUS"}, {"Sao Paulo", "BR", -23.55, -46.63, "brazil", "ONIBUS/"}, {"Ciudad de Mexico", "MX", 19.43, -99.13, "mexico", "SOLO/BUS"}, {"Guatemala", "GT", 14.63, -90.51, "mexico", "SOLO/BUS"},
        {"New York", "US", 40.75, -73.98, "usa", "BUS/ONLY"}, {"Houston", "US", 29.76, -95.37, "usa", "BUS/ONLY"}, {"Toronto", "CA", 43.65, -79.38, "usa", "BUS/ONLY"}, {"London", "GB", 51.51, -0.13, "london", "LANE/BUS"},
        {"Manchester", "GB", 53.48, -2.24, "england", "LANE/BUS"}, {"Dublin", "IE", 53.35, -6.26, "ireland", "LANE/BUS"}, {"Paris", "FR", 48.86, 2.35, "paris", "BUS/"}, {"Lyon", "FR", 45.76, 4.84, "france", "BUS/"},
        {"Amsterdam", "NL", 52.37, 4.90, "netherlands", "BUS/"}, {"Berlin", "DE", 52.52, 13.40, "germany", "BUS/"}, {"Hamburg", "DE", 53.55, 9.99, "germany", "BUS/"}, {"Copenhagen", "DK", 55.68, 12.57, "germany", nullptr},
        {"Warszawa", "PL", 52.23, 21.01, "poland", "BUS/"}, {"Budapest", "HU", 47.50, 19.04, "hungary", "BUS/"}, {"Praha", "CZ", 50.08, 14.43, "poland", "BUS/"}, {"Moskva", "RU", 55.75, 37.62, "poland", "BUS/"},
        {"Roma", "IT", 41.90, 12.49, "italy", "BUS/"}, {"Athina", "GR", 37.98, 23.73, "italy", nullptr}, {"Istanbul", "TR", 41.01, 28.97, "italy", nullptr}, {"Madrid", "ES", 40.42, -3.70, "spain", "BUS/"},
        {"Lisboa", "PT", 38.72, -9.14, "portugal", "BUS/"}, {"Sydney", "AU", -33.87, 151.21, "london", "LANE/BUS"}, {"Auckland", "NZ", -36.85, 174.76, "london", nullptr}, {"Cape Town", "ZA", -33.92, 18.42, "london", "LANE/BUS"},
        // that had somebody else's
        {"Chongqing", "CN", 29.55, 106.54, "china", nullptr}, {"Shanghai", "CN", 31.23, 121.47, "china", nullptr}, {"Hong Kong", "HK", 22.32, 114.17, "china", "LANE/BUS"}, {"Taipei", "TW", 25.03, 121.56, "china", nullptr},
        {"Tokyo", "JP", 35.68, 139.70, "japan", nullptr}, {"Sapporo", "JP", 43.06, 141.35, "japan", nullptr}, {"Seoul", "KR", 37.57, 126.98, "korea", nullptr}, {"Hanoi", "VN", 21.03, 105.85, "seasia", "BUS/"},
        {"Bangkok", "TH", 13.75, 100.50, "seasia", "LANE/BUS"}, {"Jakarta", "ID", -6.20, 106.82, "seasia", "BUSWAY/"}, {"Manila", "PH", 14.60, 120.98, "seasia", "BUS/ONLY"}, {"Mumbai", "IN", 19.08, 72.88, "south_asia", "LANE/BUS"},
        {"Karachi", "PK", 24.86, 67.01, "south_asia", nullptr}, {"Dhaka", "BD", 23.81, 90.41, "south_asia", nullptr}, {"Dubai", "AE", 25.20, 55.27, "gulf", "ONLY/BUS"}, {"Riyadh", "SA", 24.71, 46.68, "gulf", "ONLY/BUS"},
        {"Lagos", "NG", 6.52, 3.38, "africa", "LANE/BUS"}, {"Nairobi", "KE", -1.29, 36.82, "africa", "LANE/BUS"}, {"Dakar", "SN", 14.72, -17.47, "africa", "BUS/"}, {"Casablanca", "MA", 33.57, -7.59, "maghreb", "BUS/"},
        {"Cairo", "EG", 30.04, 31.24, "maghreb", "BUS/"}, {"Tehran", "IR", 35.69, 51.39, "maghreb", "BUS/"}, {"Tbilisi", "GE", 41.72, 44.79, "poland", "BUS/"}, {"Almaty", "KZ", 43.24, 76.89, "poland", "BUS/"},
        {"Vladivostok", "RU", 43.12, 131.89, "poland", nullptr}, {"Kingston", "JM", 17.98, -76.79, "tropics", nullptr}, {"Fort-de-France", "FR", 14.61, -61.07, "tropics", nullptr}, {"San Juan", "US", 18.45, -66.07, "mexico", nullptr},
        {"Wien", "AT", 48.21, 16.37, "austria", "BUS/"}, {"Innsbruck", "AT", 47.27, 11.40, "alpine", "BUS/"}, {"Zermatt", "CH", 46.02, 7.75, "alpine", nullptr}, {"Basel", "CH", 47.56, 7.59, "austria", nullptr},
    };
    int by_cc = 0, by_place = 0, near_ = 0, painted = 0;
    std::set<std::string> used;
    for (const City& c : kCities) {
        const std::string told = look_of(c.cc, c.lat, c.lon).id, guessed = look_of("", c.lat, c.lon).id;
        by_cc += told != c.look, by_place += guessed != c.look, near_ += country_near(c.lat, c.lon).empty();
        used.insert(told);
        if (told != c.look || guessed != c.look) check((std::string("look of ") + c.name + ": " + told + ", " + guessed).c_str(), false);
        if (!c.paint) continue;
        const RoadPaint p = paint_of(c.cc);
        const std::string words = std::string(p.bus_near) + "/" + p.bus_far;
        painted += words != c.paint;
        if (words != c.paint) check((std::string("bus lane of ") + c.name + ": " + words).c_str(), false);
    }
    check("a look for each of 64 cities, told their country", by_cc == 0 && std::size(kCities) >= 40);
    check("and without a network, by the nearest place", by_place == 0 && near_ == 0);
    check("what a bus lane says in them", painted == 0);
    check("lower case countries too", look_of("jp", 0, 0).id == "japan" && look_of("at", 48.2, 16.4).id == "austria");

    // the Alps: by height, where it is known
    check("alpine: Salzburg is a town, Bad Gastein a village", look_of("AT", 47.80, 13.04, 424).id == "alpine" && look_of("AT", 47.11, 13.13, 1000).id == "alpine");
    check("alpine: Bregenz by the lake is not", look_of("AT", 47.50, 9.74, 398).id == "austria");
    check("alpine: Garmisch and Cortina are, Munich and Milan are not",
          look_of("DE", 47.49, 11.10, 708).id == "alpine" && look_of("IT", 46.54, 12.14, 1211).id == "alpine" && look_of("DE", 48.14, 11.58, 519).id == "germany" && look_of("IT", 45.46, 9.19, 120).id == "italy");
    check("alpine: Bolzano down in its valley is Italian, a German town of unknown height German", look_of("IT", 46.50, 11.35, 262).id == "italy" && look_of("DE", 47.49, 11.10, nan).id == "germany");
    check("alpine: not in the Andes nor the Carpathians", look_of("AR", -41.13, -71.31, 890).id == "ba" && look_of("PL", 49.30, 19.95, 830).id == "poland");

    // the looks themselves
    int bad = 0, lent = 0, own = 0;
    std::set<std::string> ids;
    for (const CityLook& l : all_looks()) {
        bad += !ids.insert(l.id).second || l.storeys_lo < 1 || l.storeys_hi < l.storeys_lo || l.flats_hi < l.flats_lo || l.ac < 0 || l.ac > 1 || (l.tank && l.tank != 'r' && l.tank != 'c');
        if (l.loans.empty()) continue;
        ++own;
        bad += l.row || l.walls.empty() || l.low_m2 <= 0;
        // every photograph it asks for is there, on the lender's sheet; homes, shops and blocks among them
        std::size_t asked = 1;
        for (std::size_t i = 0; i < l.loans.size(); ++i) asked += l.loans[i] == ',' || l.loans[i] == ';';
        const auto& f = fronts_of(l);
        std::set<std::pair<int, int>> had; // (some photographs gave two fronts)
        for (const LookFront& q : f) had.insert({q.from, q.photo});
        std::set<int> kinds;
        std::set<std::pair<int, int>> sheets;
        for (const LookFront& q : f) kinds.insert(q.kind), bad += q.from < 0, q.kind == LookFront::roof ? 0 : (sheets.insert({q.from, q.sheet}), 0);
        const bool pictures = !look_dir(all_looks()[static_cast<std::size_t>(look_index("germany"))]).empty(); // (the tests may run without them)
        if (pictures && (had.size() != asked || kinds.size() < 5 || sheets.size() > 7)) ++lent, check(("loans of " + l.id + ": " + std::to_string(had.size()) + " of " + std::to_string(asked) + ", " + std::to_string(sheets.size()) + " sheets").c_str(), false);
    }
    check("the looks are whole: names, storeys, tanks, colours", bad == 0 && own == 12);
    check("the photographs they are lent are there, on few sheets", lent == 0);

    // storeys and walls where nobody has said
    const auto look = [](const char* id) -> const CityLook& { return all_looks()[static_cast<std::size_t>(look_index(id))]; };
    int high = 0, sheds = 0, towers = 0, low = 0;
    std::map<int, int> estate;
    for (unsigned s = 0; s < 4000; ++s) {
        const unsigned seed = s * 2654435761u;
        for (const char* id : {"china", "japan", "korea", "seasia", "south_asia", "gulf", "africa", "maghreb", "alpine", "austria", "tropics", "hungary"}) {
            const CityLook& l = look(id);
            sheds += usual_storeys(l, 6000, Use::works, seed) != 1 || usual_storeys(l, 4000, Use::plain, seed) > 3 || usual_storeys(l, 20, Use::plain, seed) != 1;
            const int n = usual_storeys(l, l.low_m2 + 60, Use::plain, seed);
            high += n < l.storeys_lo || n > l.storeys_hi;
            low += usual_storeys(l, l.low_m2 - 5, Use::plain, seed) > (std::min)(3, l.storeys_lo);
            const int t = usual_storeys(l, 700, Use::flats, seed);
            towers += t < l.flats_lo || t > l.flats_hi;
            bad += usual_wall(l, seed).r < 0;
        }
        ++estate[usual_storeys(look("china"), 700, Use::flats, seed)];
    }
    check("storeys: no shed of eight, small outlines low, the others as the look has them", !sheds && !high && !low && !towers && bad == 0);
    check("storeys: a Chinese estate has blocks of 11, of 18 and towers of 26 to 33", estate[11] > 1200 && estate[18] > 600 && estate.rbegin()->first == 33 && estate.size() >= 5);
    check("storeys: the photographed looks go as they always did", usual_storeys(look("germany"), 200, Use::plain, 7) == 0 && usual_storeys(look("ba"), 200, Use::flats, 7) == 0 && usual_wall(look("usa"), 7).r < 0);
    check("use of a building", use_of("garage", 30) == Use::works && use_of("apartments", 400) == Use::flats && use_of("residential", 500) == Use::flats && use_of("residential", 90) == Use::plain && use_of("terrace", 90) == Use::house && use_of("yes", 900) == Use::plain);

    // the streets
    check("stop words", stop_word("AR") == "PARE" && stop_word("br") == "PARE" && stop_word("CR") == "ALTO" && stop_word("PA") == "ALTO" && stop_word("CO") == "PARE" && stop_word("TR") == "DUR" && stop_word("MY") == "BERHENTI" && stop_word("ES") == "STOP" &&
                            stop_word("") == "STOP" && stop_word("JM") == "STOP");
    const auto on_road = [](const char* cc) { // every letter of it can be painted
        const std::string w = road_word(cc);
        return !w.empty() && std::all_of(w.begin(), w.end(), [&](char c) {
            const std::string one(1, c);
            for (double u = 0.05; u < 1; u += 0.1)
                for (double v = 0.05; v < 1; v += 0.1)
                    if (word_ink(one, u, v)) return true;
            return false;
        });
    };
    bool all = true;
    for (const char* cc : {"AR", "MX", "US", "TR", "MY", "JP", "KR", "CN", "TW", "TH", "SA", "FR"}) all = all && on_road(cc);
    check("stop words: every letter can be painted", all && road_word("TH") == "STOP" && road_word("SA") == "STOP" && road_word("JP").size() == 3 && road_word("CN").size() == 1);
    all = true;
    int apart = 0;
    for (int a = 'A'; a <= 'Z'; ++a)
        for (int b = 'A'; b <= 'Z'; ++b) {
            const std::string cc{static_cast<char>(a), static_cast<char>(b)};
            const RoadPaint p = paint_of(cc);
            for (const double per : {static_cast<double>(p.dash + p.gap), static_cast<double>(p.mid_dash + p.mid_gap)}) apart += std::fabs(std::remainder(24.0, per)) > 0.01;
            for (const char* w : {p.bus_near, p.bus_far})
                for (const char* c = w; *c; ++c) {
                    bool inked = false;
                    for (double u = 0.05; u < 1; u += 0.1)
                        for (double v = 0.05; v < 1; v += 0.1) inked = inked || word_ink(std::string(1, *c), u, v);
                    all = all && inked;
                }
        }
    check("bus lanes: every letter of every country can be painted", all);
    check("lines: every country's marks go into the picture", apart == 0);
    check("yellow middles", yellow_middle("ar", -58) && yellow_middle("cn", 106) && yellow_middle("TW", 121) && !yellow_middle("de", 10) && !yellow_middle("in", 77) && !yellow_middle("mq", -61) && yellow_middle("", -70) && !yellow_middle("", 10));
    const auto quads = road_quads(road_word("JP"), 3.2);
    all = !quads.empty();
    for (const auto& q : quads) {
        double two = 0;
        for (std::size_t i = 0; i < q.size(); ++i) two += cross(q[i], q[(i + 1) % q.size()]), all = all && std::fabs(q[i].x) < 1.3 && std::fabs(q[i].y) < 2.8;
        all = all && two > 0;
    }
    check("the painted strokes look up and stay in their lane", all);

    // houses in series
    const auto box = [](double x, double y, double w, double d, double turn, int street, std::int64_t id) {
        const V2d u{std::cos(turn), std::sin(turn)}, n{-u.y, u.x}, o{x, y};
        Twin t = twin_of({o, o + u * w, o + u * w + n * d, o + n * d});
        t.street = street, t.id = id;
        return t;
    };
    {
        const Twin t = box(3, 4, 12, 7, 0.4, 1, 1);
        check("series: what an outline measures", std::fabs(t.area - 84) < 1e-6 && std::fabs(t.wide - 12) < 1e-6 && std::fabs(t.deep - 7) < 1e-6 && std::fabs(t.turn - 0.4) < 1e-6);
    }
    const auto in_one = [](const std::vector<int>& s) { return !s.empty() && s[0] >= 0 && std::all_of(s.begin(), s.end(), [&](int k) { return k == s[0]; }); };
    std::vector<Twin> v;
    for (int i = 0; i < 12; ++i) v.push_back(box(i * 5.6, 0, 5.5, 9 + 0.2 * (i % 3), 0, 1, 100 + i)); // a terrace, measured a little unevenly
    check("series: a terrace is one", in_one(series_of(v)));
    v.resize(3);
    auto s = series_of(v);
    check("series: three alike are chance", std::all_of(s.begin(), s.end(), [](int k) { return k < 0; }));
    v.clear();
    for (int i = 0; i < 6; ++i) v.push_back(box(i * 62.0, 0, 48, 12, 0, -1, i)), v.push_back(box(i * 62.0, 45, 48, 12, 0, -1, 10 + i));
    for (int i = 0; i < 3; ++i) v.push_back(box(i * 90.0, 110, 14, 14, 0, -1, 30 + i)); // (the towers beside them: only three)
    s = series_of(v);
    check("series: the blocks of an estate, not what else stands there", in_one({s.begin(), s.begin() + 12}) && s[12] < 0 && s[13] < 0 && s[14] < 0);
    v.clear();
    for (int i = 0; i < 40; ++i) v.push_back(box(i * 10.5, 0, 6.0 + (i * 7 % 11) * 0.7, 9.0 + (i * 5 % 13) * 0.9, (i * 3 % 5) * 0.05, 1, i)); // each its own plot
    s = series_of(v);
    check("series: a street where each built his own has none", std::count_if(s.begin(), s.end(), [](int k) { return k >= 0; }) < 4);
    v.clear();
    for (int i = 0; i < 8; ++i) v.push_back(box(i * 20.0, (i % 2) * 30.0, 13, 9, i % 2 ? 1.5707963 : 0.0, 1, i)); // every other one turned
    s = series_of(v);
    check("series: turned by a right angle is another", s[0] != s[1] || s[0] < 0);
    v.clear();
    for (int i = 0; i < 3000; ++i) v.push_back(box((i % 60) * 18.0, (i / 60) * 34.0, 12.1, 9.3, 0.01 * (i % 3), i / 60, i * 7919 % 100003));
    const auto big = series_of(v);
    auto w = v;
    std::reverse(w.begin(), w.end());
    auto back = series_of(w);
    std::reverse(back.begin(), back.end());
    check("series: a tract of 3000 is one, whatever order they come in", in_one(big) && in_one(back));
    check("series: not where fronts are each another's, nor behind the boulevards of Paris",
          !built_in_series(look("ba")) && !built_in_series(look("ba_palermo")) && !built_in_series(look("mexico")) && !built_in_series(look("paris")) && built_in_series(look("england")) && built_in_series(look("usa")) && built_in_series(look("poland")) && built_in_series(look("china")));
    check("series: the front as wide as the house", same_front({5.2, 11.0, 7.4}, 11.3, 1) == 1 && same_front({5.2, 9.0, 7.4}, 15.1, 1) == 2 && same_front({}, 9, 1) == 0 && same_front({20}, 5, 1) == 0);
    check("series: one picture to a house, before three narrow ones", same_front({4.7, 4.6, 12.0, 4.5}, 14.0, 3) == 2 && same_front({4.7, 12.0, 4.6}, 14.0, 5) == 1);
}
