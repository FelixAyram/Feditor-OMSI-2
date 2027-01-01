// The shops along the streets (routegen/shop_fronts.hpp): what trade each is, which stretch of which wall it gets, what stands
// before it, the words over it.
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "routegen/fronts.hpp"
#include "routegen/house_shapes.hpp"
#include "routegen/shop_fronts.hpp"

static void checks_comercios(const std::function<void(const char*, bool)>& check) {
    using namespace omsi::routegen;
    // ---- what trade ----
    check("shops: OpenStreetMap's tags", trade_of({{"shop", "bakery"}}) == Trade::bakery && trade_of({{"amenity", "pharmacy"}}) == Trade::pharmacy && trade_of({{"shop", "greengrocer"}}) == Trade::grocer && trade_of({{"amenity", "pub"}}) == Trade::bar &&
                                              trade_of({{"shop", "mall"}}) == Trade::none && trade_of({{"amenity", "school"}}) == Trade::none && trade_of({{"shop", "a word nobody knows"}}) == Trade::gifts && trade_of({}) == Trade::none);
    check("shops: to let, upstairs", shop_empty({{"shop", "vacant"}}) && trade_of({{"shop", "vacant"}}) != Trade::none && shop_upstairs({{"level", "1"}}) && shop_upstairs({{"level", "-1"}}) && !shop_upstairs({{"level", "0"}}) && !shop_upstairs({{"level", "0;1"}}) && !shop_upstairs({}));
    check("shops: Overture's categories", trade_of_place("restaurant", "italian_restaurant") == Trade::restaurant && trade_of_place("food_and_beverage_store", "butcher_shop") == Trade::butcher && trade_of_place("personal_or_beauty_service", "barber") == Trade::hairdresser &&
                                              trade_of_place("bank_or_credit_union", "") == Trade::bank && trade_of_place("elementary_school", "public_school") == Trade::none && trade_of_place("", "") == Trade::none);
    // ---- the two sources ----
    const auto seen = [](std::uint64_t id, double x, double y, Trade t, float sure = 1, bool shut = false) { return ShopSeen{id, {x, y}, t, sure, shut, 0}; };
    {
        const std::vector<ShopSeen> mapped{seen(9, 0, 0, Trade::cafe), seen(4, 50, 0, Trade::bank)};
        const std::vector<ShopSeen> places{seen(100, 12, 0, Trade::cafe, 0.9f),   // the same café, a little aside
                                           seen(101, 2, 1, Trade::books, 0.9f),   // no room beside it
                                           seen(102, 20, 0, Trade::books, 0.95f), // one more
                                           seen(103, 30, 0, Trade::books, 0.8f),  // the same one twice
                                           seen(104, 80, 0, Trade::shoes, 0.5f),  // nobody is sure
                                           seen(105, 90, 0, Trade::shoes, 0.9f, true)};
        const auto v = merge_shops(mapped, places);
        check("shops: Overture's only where nobody mapped one, sure, open", v.size() == 3 && v[0].id == 4 && v[1].id == 9 && v[2].id == 102);
        auto back = places;
        std::reverse(back.begin(), back.end());
        const auto w = merge_shops({mapped[1], mapped[0]}, back);
        bool same = v.size() == w.size();
        for (std::size_t i = 0; same && i < v.size(); ++i) same = v[i].id == w[i].id;
        check("shops: the same in any order", same);
        ShopSeen hall = seen(20, 6, 0, Trade::supermarket);
        hall.wide = 16;
        const auto once = merge_shops({hall, seen(21, 9, 3, Trade::supermarket), seen(22, 9, 3, Trade::cafe)}, {});
        check("shops: a building and a point in it are one shop", once.size() == 2 && once[0].wide > 0 && once[1].trade == Trade::cafe);
    }
    // ---- which stretch of which wall ----
    const auto wall = [](V2d a, V2d b, int next = -1, bool cut = false) {
        ShopWall w;
        w.a = a, w.b = b, w.next = next, w.cut = cut;
        return w;
    };
    const auto apart = [](const std::vector<ShopFront>& v, const std::vector<ShopWall>& walls) { // within its wall, over no other, before no door
        for (std::size_t i = 0; i < v.size(); ++i) {
            const double l = len(walls[static_cast<std::size_t>(v[i].wall)].b - walls[static_cast<std::size_t>(v[i].wall)].a);
            if (v[i].s0 < -1e-6 || v[i].s1 > l + 1e-6 || v[i].s1 - v[i].s0 < 1.5) return false;
            for (std::size_t k = 0; k < i; ++k)
                if (v[k].wall == v[i].wall && (std::min)(v[k].s1, v[i].s1) - (std::max)(v[k].s0, v[i].s0) > 1e-6) return false;
            for (const auto& [a, b] : walls[static_cast<std::size_t>(v[i].wall)].shut)
                if ((std::min)(b, v[i].s1) - (std::max)(a, v[i].s0) > 1e-6) return false;
        }
        return true;
    };
    {
        std::vector<ShopWall> w{wall({0, 0}, {30, 0})};
        w[0].shut.push_back({12, 13.5});
        const std::vector<ShopSeen> five{seen(1, 3, 1, Trade::bakery), seen(2, 8, 1, Trade::cafe), seen(3, 13, 1, Trade::shoes), seen(4, 20, 1, Trade::books), seen(5, 26, 1, Trade::bank)};
        const auto v = place_shops(w, five, 2, true);
        bool wide = true, order = true;
        for (const auto& f : v) wide = wide && f.s1 - f.s0 >= kShopLeast - 1e-6 && f.s1 - f.s0 <= kShopMost + 1e-6;
        for (std::size_t i = 1; i < v.size(); ++i) order = order && v[i].s0 >= v[i - 1].s1 - 1e-6;
        check("shops: five in a row beside a door", v.size() == 5 && apart(v, w) && wide && order);
        auto turned = five;
        std::reverse(turned.begin(), turned.end());
        const auto u = place_shops(w, turned, 2, true);
        bool same = u.size() == v.size();
        for (std::size_t i = 0; same && i < v.size(); ++i) same = u[i].id == v[i].id && u[i].s0 == v[i].s0 && u[i].seed == v[i].seed;
        check("shops: the same row every time", same);
        std::vector<ShopSeen> many;
        for (int i = 0; i < 20; ++i) many.push_back(seen(static_cast<std::uint64_t>(i) + 1, 1.5 * i, 1, Trade::clothes, i % 2 ? 1.f : 0.8f));
        const auto c = place_shops(w, many, 2, true);
        check("shops: no more than there is room for, the surer ones first", !c.empty() && c.size() <= 8 && apart(c, w) && std::all_of(c.begin(), c.end(), [](const ShopFront& f) { return f.id % 2 == 0; }));
        const auto high = place_shops({wall({0, 0}, {24, 0})}, {seen(1, 5, 1, Trade::cafe), seen(2, 12, 1, Trade::bank)}, 6, false);
        check("shops: under flats a way in beside them", std::count_if(high.begin(), high.end(), [](const ShopFront& f) { return f.part == ShopFront::entry; }) == 1 && high.size() == 3 && apart(high, {wall({0, 0}, {24, 0})}));
        check("shops: far inside a hall, none", place_shops({wall({0, 0}, {60, 0})}, {seen(1, 30, 40, Trade::cafe)}, 1, true).empty());
        const auto narrow = place_shops({wall({0, 0}, {3.4, 0})}, {seen(1, 1, 1, Trade::kiosk)}, 1, true);
        check("shops: a narrow house has one as wide as itself", narrow.size() == 1 && narrow[0].s0 < 1e-6 && narrow[0].s1 > 3.4 - 1e-6);
    }
    { // a corner of 90 degrees cut at 45: the street is to the right of each wall
        const std::vector<ShopWall> w{wall({0, 0}, {12, 0}, 1), wall({12, 0}, {14, 2}, 2, true), wall({14, 2}, {14, 14})};
        const auto v = place_shops(w, {seen(7, 12, 2, Trade::cafe)}, 2, true);
        int corner = 0, side = 0, round = 0;
        for (const auto& f : v) corner += f.part == ShopFront::corner, side += f.part == ShopFront::side, round += f.round;
        check("shops: a cut corner has its door there and glass round both sides", v.size() == 3 && corner == 1 && side == 2 && round == 2 + 3 + 1 && apart(v, w) && std::fabs(v[1].turn0 - 0.7854f) < 0.01f);
        bool door = false;
        for (const auto& f : v) door |= f.part == ShopFront::corner && shop_parts(f, shop_style("AR", -34.6, -58.4), 3.4).door0 > 0;
        check("shops: its door is in the cut", door);
    }
    // ---- its parts, what stands before it ----
    const char* const kPlaces[] = {"AR", "ES", "FR", "GB", "DE", "PL", "US", "CN", "HK", "JP", "KR", "TH", "EG", "IN", "NG", "BR", "GR", "RU"};
    bool fits = true, walk = true, before = true, inside = true, cheap = true, sheet = true;
    int most = 0;
    std::set<int> drawn;
    for (const char* cc : kPlaces) {
        const ShopStyle s = shop_style(cc, 40, 10);
        sheet = sheet && shop_texture(s).rfind("f4_local_", 0) == 0 && is_trim(shop_texture(s)) && front_night(shop_texture(s)) == shop_night(shop_texture(s)) && !shop_night(shop_texture(s)).empty() && shop_night(shop_night(shop_texture(s))).empty();
        for (int t = 0; t < kTrades; ++t)
            for (unsigned k = 0; k < 12; ++k) {
                ShopFront f;
                f.trade = static_cast<Trade>(t), f.seed = k * 7919u + static_cast<unsigned>(t) * 31u, f.s0 = 2, f.s1 = 2 + shop_width(f.trade, f.seed);
                fits = fits && f.s1 - f.s0 >= kShopLeast && f.s1 - f.s0 <= kShopMost;
                const double l = f.s1 - f.s0, high = 2.8 + 0.12 * k;
                const ShopParts p = shop_parts(f, s, high);
                if (p.lintel <= 0) continue;
                inside = inside && p.top <= high + 1e-6 && p.lintel >= 2.05 && p.door0 >= 0 && p.door1 <= l && p.door1 - p.door0 > 0.8;
                for (const auto& [a, b] : p.panes) inside = inside && a >= 0 && b <= l + 1e-6 && (b <= p.door0 + 1e-6 || a >= p.door1 - 1e-6);
                omsi::o3d::WritableMesh m;
                ShopPlace at;
                at.u = {1, 0}, at.room = 4.5, at.above = 5;
                const int n = add_shop(m, f, p, at, s);
                most = (std::max)(most, n), cheap = cheap && n > 10 && n <= 260; // (246: a wide one of wood, with four lamps over its board)
                for (const auto& v : m.vertices) inside = inside && v.position[0] > f.s0 - 0.4 && v.position[0] < f.s1 + 0.4 && v.position[1] > -(at.room - 0.5) && v.position[1] < 0.02 && v.uv[0] >= 0 && v.uv[0] <= 1 && v.uv[1] >= 0 && v.uv[1] <= 1;
                for (const double room : {1.5, 2.5, 3.6, 5.0})
                    for (const auto& g : shop_things(f, p, s, room)) {
                        drawn.insert(g.kind);
                        walk = walk && room - (g.out + g.deep) >= kWayFree + kKerbFree - 1e-6 && g.out - g.deep > 0.1;
                        before = before && (g.s + g.half <= p.door0 + 1e-6 || g.s - g.half >= p.door1 - 1e-6) && g.s - g.half > -0.01 && g.s + g.half < l + 0.01;
                        omsi::o3d::WritableMesh q;
                        cheap = cheap && add_shop_thing(q, g, f, at, s, 0) <= 200;
                    }
            }
    }
    check("shops: 3.5 to 8 m wide", fits);
    check("shops: all of it in its place, none over the kerb", inside);
    check("shops: 1.2 m left to walk and 0.45 m at the kerb", walk);
    check("shops: nothing before a door", before);
    check("shops: tables, crates, boards, plants, buckets", drawn.size() == 5);
    check(("shops: few triangles (at most " + std::to_string(most) + " a front)").c_str(), cheap);
    check("shops: their pictures are no walls, and have a night", sheet);
    {
        ShopFront f;
        f.trade = Trade::cafe, f.s1 = 5;
        check("shops: no room under a low ceiling", shop_parts(f, shop_style("AR", -34, -58), 2.2).lintel <= 0);
    }
    // ---- the words ----
    bool all = true, own = true;
    for (const char* lang : {"es", "es-ES", "es-MX", "pt", "pt-BR", "fr", "it", "de", "nl", "pl", "cs", "hu", "ro", "bg", "el", "ru", "uk", "tr", "ar", "he", "fa", "th", "vi", "id", "zh", "zh-TW", "zh-HK", "ja", "ko", "sv", "da", "no", "fi"}) {
        int differ = 0;
        for (int t = 1; t < kTrades; ++t) {
            const std::string w = shop_word(static_cast<Trade>(t), lang);
            all = all && !w.empty() && w.size() < 60, differ += w != shop_word(static_cast<Trade>(t), "en");
        }
        own = own && differ >= 17;
    }
    check("shops: every trade has its word in every language", all);
    check("shops: and it is that language's", own);
    check("shops: a country's own words are in their places", shop_word(Trade::books, "es-MX") == "Papelería" && shop_word(Trade::kiosk, "es-MX") == "Kiosco" && shop_word(Trade::books, "es") == "Librería" && shop_word(Trade::laundry, "en-US") == "Laundromat" && shop_word(Trade::gifts, "en-IN") == "Gift Centre");
    check("shops: the words of a place", shop_word(Trade::pharmacy, shop_language("AR", -34, -58)) == "Farmacia" && shop_word(Trade::pharmacy, shop_language("DE", 52, 13)) == "Apotheke" && shop_word(Trade::plain, "es").empty() && shop_language("BE", 50.4, 4.4) == "fr" &&
                                             shop_language("BE", 51.2, 4.4) == "nl" && shop_language("CA", 45.5, -73.6) == "fr" && shop_language("CA", 43.7, -79.4) != "fr" && shop_language("CH", 46.2, 6.1) == "fr");
    check("shops: as in their country", shop_style("GB", 51, 0).wood > 0.5f && shop_style("DE", 52, 13).awning < shop_style("ES", 40, -3).awning && shop_style("JP", 35, 139).asian() && shop_style("HK", 22, 114).upright > shop_style("CN", 30, 106).upright && shop_style("HK", 22, 114).board > shop_style("DE", 52, 13).board);
}
