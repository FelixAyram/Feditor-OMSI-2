#include "routegen/shop_fronts.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <numeric>
#include <system_error>

#include "omsi/logger.hpp"
#include "routegen/fronts.hpp"
#include "routegen/name_plates.hpp"

#include "routegen/shop_words.inc.cpp"
#include "routegen/shop_paint.inc.cpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

double roll(unsigned seed, unsigned salt) { // 0..1, the same every time
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 17300u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}
unsigned seed_of(std::uint64_t id) { return static_cast<unsigned>((id ^ id >> 32) * 2654435761u) ^ static_cast<unsigned>(id >> 7); }

constexpr const char* kNames[kTrades] = {"plain", "pharmacy", "bakery", "cafe", "restaurant", "bar", "grocer", "supermarket", "clothes", "shoes", "hairdresser", "hardware", "bank", "kiosk", "phones", "books",
                                         "furniture", "optician", "florist", "garage", "fast food", "butcher", "ice cream", "laundry", "gifts"};

const std::map<std::string, Trade>& shop_values() { // of OpenStreetMap's shop=
    static const std::map<std::string, Trade> k = [] {
        std::map<std::string, Trade> m;
        const auto put = [&](Trade t, std::initializer_list<const char*> v) {
            for (const char* s : v) m[s] = t;
        };
        put(Trade::none, {"no", "mall", "gas", "fuel", "vending_machine", "disused", "abandoned", "storage_rental", "wholesale", "boat", "caravan", "truck"});
        put(Trade::plain, {"yes", "vacant", "estate_agent", "travel_agency", "insurance", "ticket", "money_lender", "funeral_directors", "rental", "outpost", "bookmaker", "security", "coworking", "energy", "fuel_office", "employment_agency"});
        put(Trade::pharmacy, {"chemist", "medical_supply", "drugstore", "pharmacy", "herbalist"});
        put(Trade::bakery, {"bakery", "pastry", "confectionery", "chocolate", "pasta"});
        put(Trade::cafe, {"coffee", "tea"});
        put(Trade::grocer, {"convenience", "greengrocer", "deli", "alcohol", "wine", "beverages", "farm", "frozen_food", "health_food", "spices", "cheese", "dairy", "grocery", "food", "general", "water", "nuts", "rice", "organic"});
        put(Trade::supermarket, {"supermarket", "cash_and_carry"});
        put(Trade::butcher, {"butcher", "seafood", "fishmonger", "poultry"});
        put(Trade::kiosk, {"kiosk", "newsagent", "tobacco", "lottery", "e-cigarette", "hookah"});
        put(Trade::clothes, {"clothes", "boutique", "fashion", "fashion_accessories", "fabric", "tailor", "baby_goods", "sports", "outdoor", "second_hand", "charity", "department_store", "wool", "sewing", "hat", "underwear"});
        put(Trade::shoes, {"shoes", "bag", "leather", "shoe_repair"});
        put(Trade::hairdresser, {"hairdresser", "beauty", "massage", "tattoo", "hairdresser_supply", "wigs", "nails"});
        put(Trade::hardware, {"hardware", "doityourself", "paint", "trade", "electrical", "glaziery", "locksmith", "bathroom_furnishing", "tiles", "tool_hire", "building_materials", "bicycle", "plumbing", "fishing", "agrarian"});
        put(Trade::phones, {"mobile_phone", "electronics", "computer", "hifi", "video_games", "telecommunication", "appliance", "vacuum_cleaner", "radiotechnics", "camera", "printer_ink"});
        put(Trade::books, {"books", "stationery", "copyshop", "music", "musical_instrument", "photo", "comics", "art", "frame", "video"});
        put(Trade::furniture, {"furniture", "bed", "carpet", "curtain", "interior_decoration", "kitchen", "lighting", "houseware", "antiques", "flooring", "household_linen", "fireplace", "doors", "window_blind", "country_store"});
        put(Trade::optician, {"optician", "hearing_aids"});
        put(Trade::florist, {"florist", "garden_centre", "garden_furniture", "flowers"});
        put(Trade::garage, {"car_repair", "tyres", "car_parts", "motorcycle", "motorcycle_repair", "car", "car_wash"});
        put(Trade::laundry, {"laundry", "dry_cleaning"});
        put(Trade::ice_cream, {"ice_cream"});
        return m;
    }();
    return k;
}
bool has(const std::string& s, std::initializer_list<const char*> v) {
    return std::any_of(v.begin(), v.end(), [&](const char* w) { return s.find(w) != std::string::npos; });
}
} // namespace

const char* trade_name(Trade t) { return t >= Trade::plain && t < Trade::count ? kNames[static_cast<int>(t)] : "none"; }

Trade trade_of(const Tags& t) {
    const std::string &shop = tag(t, "shop"), &am = tag(t, "amenity");
    if (!shop.empty()) {
        const std::string first = shop.substr(0, shop.find(';'));
        const auto it = shop_values().find(first);
        return it == shop_values().end() ? Trade::gifts : it->second;
    }
    static const std::map<std::string, Trade> kBy{{"restaurant", Trade::restaurant}, {"cafe", Trade::cafe}, {"bar", Trade::bar}, {"pub", Trade::bar}, {"biergarten", Trade::none}, {"fast_food", Trade::fast_food}, {"pharmacy", Trade::pharmacy}, {"bank", Trade::bank}, {"bureau_de_change", Trade::bank}, {"ice_cream", Trade::ice_cream}};
    const auto it = kBy.find(am);
    return it == kBy.end() ? Trade::none : it->second;
}

bool shop_empty(const Tags& t) { return tag(t, "shop") == "vacant"; }

bool shop_upstairs(const Tags& t) {
    const std::string& l = tag(t, "level");
    if (l.empty()) return false;
    std::size_t from = 0;
    while (from <= l.size()) { // "0;1", "-1"
        const std::size_t to = (std::min)(l.find(';', from), l.size());
        const std::string one = l.substr(from, to - from);
        if (one.empty() || std::fabs(std::strtod(one.c_str(), nullptr)) < 0.9 || one.find('-', 1) != std::string::npos) return false; // ("0-2" begins there)
        from = to + 1;
    }
    return true;
}

Trade trade_of_place(const std::string& kind, const std::string& fine) {
    // what it says more exactly comes first: "food_and_beverage_store" is anything from a baker's to a butcher's
    if (!fine.empty()) {
        if (has(fine, {"pharmacy", "drugstore"})) return Trade::pharmacy;
        if (has(fine, {"ice_cream", "gelato", "frozen_yogurt"})) return Trade::ice_cream;
        if (has(fine, {"bakery", "pastry", "patisserie", "cupcake", "donut", "dessert"})) return Trade::bakery;
        if (has(fine, {"butcher", "meat_shop", "fish_market", "seafood_market"})) return Trade::butcher;
        if (has(fine, {"laundr", "dry_clean"})) return Trade::laundry;
        if (has(fine, {"hair", "barber", "beauty_salon", "nail_salon"})) return Trade::hairdresser;
        if (has(fine, {"eyewear", "optician", "optical"})) return Trade::optician;
        if (has(fine, {"florist", "flower"})) return Trade::florist;
        if (has(fine, {"furniture", "mattress", "home_decor", "rug_", "lighting_store", "antique"})) return Trade::furniture;
        if (has(fine, {"mobile_phone", "computer_store", "electronics"})) return Trade::phones;
        if (has(fine, {"shoe", "handbag", "leather_goods"})) return Trade::shoes;
        if (has(fine, {"bookstore", "comic", "stationery", "newspaper"})) return Trade::books;
        if (has(fine, {"tobacco", "vape", "newsstand", "lottery"})) return Trade::kiosk;
        if (has(fine, {"supermarket"})) return Trade::supermarket;
        if (has(fine, {"grocery", "convenience", "delicatessen", "wine_store", "liquor", "fruits_and_vegetables"})) return Trade::grocer;
        if (has(fine, {"auto_repair", "tire_", "car_wash", "motorcycle_repair", "auto_body"})) return Trade::garage;
        if (has(fine, {"wine_bar", "cocktail_bar", "beer_bar", "pub"}) && !has(fine, {"public"})) return Trade::bar;
    }
    static const std::map<std::string, Trade> kBy{
        {"restaurant", Trade::restaurant}, {"casual_eatery", Trade::fast_food}, {"fast_food_restaurant", Trade::fast_food}, {"bar", Trade::bar}, {"lounge", Trade::bar}, {"alcoholic_beverage_venue", Trade::bar}, {"brewery", Trade::bar},
        {"cafe", Trade::cafe}, {"coffee_shop", Trade::cafe}, {"non_alcoholic_beverage_venue", Trade::cafe}, {"smoothie_juice_bar", Trade::cafe}, {"bakery", Trade::bakery},
        {"food_and_beverage_store", Trade::grocer}, {"grocery_store", Trade::grocer}, {"convenience_store", Trade::grocer}, {"supermarket", Trade::supermarket}, {"warehouse_club_store", Trade::none}, {"superstore", Trade::supermarket},
        {"fashion_and_apparel_store", Trade::clothes}, {"second_hand_store", Trade::clothes}, {"department_store", Trade::clothes}, {"sporting_goods_store", Trade::clothes},
        {"personal_or_beauty_service", Trade::hairdresser}, {"personal_care_and_beauty_store", Trade::gifts}, {"pharmacy_and_drug_store", Trade::pharmacy}, {"vision_or_eye_care_clinic", Trade::optician},
        {"hardware_home_and_garden_store", Trade::hardware}, {"hardware_store", Trade::hardware}, {"furniture_store", Trade::furniture}, {"electronics_store", Trade::phones}, {"telecommunications_service", Trade::phones},
        {"books_music_and_video_store", Trade::books}, {"office_supply_store", Trade::books}, {"printing_service", Trade::books}, {"bank_or_credit_union", Trade::bank}, {"flowers_and_gifts_store", Trade::gifts}, {"arts_crafts_and_hobby_store", Trade::gifts},
        {"toys_and_games_store", Trade::gifts}, {"specialty_store", Trade::gifts}, {"discount_store", Trade::gifts}, {"animal_and_pet_store", Trade::gifts}, {"laundry_service", Trade::laundry}, {"automotive_service", Trade::garage}, {"vehicle_parts_store", Trade::garage}};
    const auto it = kBy.find(kind);
    return it == kBy.end() ? Trade::none : it->second;
}

std::vector<ShopSeen> merge_shops(std::vector<ShopSeen> mapped, const std::vector<ShopSeen>& places) {
    std::erase_if(mapped, [](const ShopSeen& s) { return s.trade == Trade::none; });
    std::sort(mapped.begin(), mapped.end(), [](const ShopSeen& a, const ShopSeen& b) { return a.id < b.id; });
    const auto square = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 20)), static_cast<int>(std::floor(p.y / 20))}; };
    { // (the building and a point in it, both with its tags: once, as wide as the building)
        std::map<std::pair<int, int>, std::vector<std::pair<V2d, Trade>>> whole;
        for (const auto& s : mapped)
            if (s.wide > 0) whole[square(s.p)].push_back({s.p, s.trade});
        std::erase_if(mapped, [&](const ShopSeen& s) {
            if (s.wide > 0 || whole.empty()) return false;
            const auto c = square(s.p);
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (const auto it = whole.find({c.first + x, c.second + y}); it != whole.end())
                        for (const auto& [p, t] : it->second)
                            if (t == s.trade && len(p - s.p) < 18) return true;
            return false;
        });
    }
    std::vector<ShopSeen> more;
    for (const auto& s : places)
        if (s.trade != Trade::none && s.sure >= kPlaceSure && !s.shut) more.push_back(s);
    std::sort(more.begin(), more.end(), [](const ShopSeen& a, const ShopSeen& b) { return a.sure != b.sure ? a.sure > b.sure : a.id < b.id; });
    std::map<std::pair<int, int>, std::vector<std::pair<V2d, Trade>>> at;
    for (const auto& s : mapped) at[square(s.p)].push_back({s.p, s.trade});
    std::vector<ShopSeen> out = std::move(mapped);
    for (auto& s : more) {
        const auto c = square(s.p);
        bool known = false;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = at.find({c.first + x, c.second + y}); it != at.end()) // (the same one, a little aside; or no room beside it)
                    for (const auto& [p, t] : it->second) known |= len(p - s.p) < (t == s.trade ? 18.0 : 3.5);
        if (known) continue;
        at[c].push_back({s.p, s.trade});
        out.push_back(std::move(s));
    }
    return out;
}

// ---- how they look in a country ----

ShopStyle shop_style(const std::string& cc, double lat, double lon) {
    static const std::map<std::string, ShopStyle::Kind> kBy = [] {
        std::map<std::string, ShopStyle::Kind> m;
        const auto put = [&](ShopStyle::Kind k, std::initializer_list<const char*> v) {
            for (const char* s : v) m[s] = k;
        };
        put(ShopStyle::latin, {"AR", "UY", "PY", "CL", "BO", "PE", "EC", "CO", "VE", "MX", "GT", "HN", "SV", "NI", "CR", "PA", "CU", "DO", "PR", "BR", "TR", "AZ"});
        put(ShopStyle::south, {"ES", "PT", "IT", "GR", "CY", "MT", "AL", "HR", "ME", "MK", "BA", "RS", "XK", "SM", "AD", "GE", "AM", "IL"});
        put(ShopStyle::french, {"FR", "BE", "LU", "MC"});
        put(ShopStyle::british, {"GB", "IE", "IM", "JE", "GG", "GI"});
        put(ShopStyle::north, {"DE", "AT", "CH", "LI", "NL", "DK", "SE", "NO", "FI", "IS", "SI", "FO"});
        put(ShopStyle::east, {"PL", "CZ", "SK", "HU", "RO", "BG", "MD", "UA", "BY", "RU", "LT", "LV", "EE", "KZ", "KG", "UZ", "TJ", "TM", "MN"});
        put(ShopStyle::america, {"US", "CA", "AU", "NZ"});
        put(ShopStyle::china, {"CN", "TW", "HK", "MO"});
        put(ShopStyle::japan, {"JP"});
        put(ShopStyle::korea, {"KR", "KP"});
        put(ShopStyle::tropics, {"TH", "VN", "ID", "MY", "PH", "SG", "KH", "LA", "MM", "BN", "TL"});
        put(ShopStyle::arab, {"EG", "LY", "TN", "DZ", "MA", "SA", "AE", "QA", "KW", "BH", "OM", "YE", "JO", "LB", "SY", "IQ", "PS", "IR", "AF"});
        put(ShopStyle::india, {"IN", "PK", "BD", "LK", "NP", "BT"});
        return m;
    }();
    ShopStyle s;
    s.cc = cc, s.lang = shop_language(cc, lat, lon);
    const auto it = kBy.find(cc);
    s.kind = it == kBy.end() ? ShopStyle::africa : it->second;
    const auto set = [&](float board, float awning, float hang, float upright, float shut, float tables, float goods, float open, float wood, float guess) {
        s.board = board, s.awning = awning, s.hang = hang, s.upright = upright, s.shut = shut, s.tables = tables, s.goods = goods, s.open = open, s.wood = wood, s.guess = guess;
    };
    switch (s.kind) {
    case ShopStyle::latin: set(0.66f, 0.32f, 0.35f, 0, 0.08f, 0.4f, 0.6f, 0.1f, 0, 0); break;
    case ShopStyle::south: set(0.52f, 0.45f, 0.3f, 0, 0.08f, 0.6f, 0.5f, 0.05f, 0.06f, 0); break;
    case ShopStyle::french: set(0.52f, 0.5f, 0.25f, 0, 0.05f, 0.7f, 0.5f, 0.03f, 0.65f, 0); break;
    case ShopStyle::british: set(0.56f, 0.14f, 0.35f, 0, 0.03f, 0.25f, 0.35f, 0.02f, 0.85f, 0); break;
    case ShopStyle::north: set(0.44f, 0.12f, 0.3f, 0, 0.02f, 0.5f, 0.45f, 0, 0.05f, 0); break;
    case ShopStyle::east: set(0.56f, 0.08f, 0.2f, 0, 0.03f, 0.3f, 0.25f, 0, 0, 0); break;
    case ShopStyle::america: set(0.62f, 0.35f, 0.25f, 0, 0.04f, 0.3f, 0.12f, 0, 0.05f, 0); break;
    case ShopStyle::china: set(0.95f, 0.04f, 0.1f, cc == "HK" || cc == "MO" || cc == "TW" ? 0.42f : 0.16f, 0.06f, 0.08f, 0.6f, 0.3f, 0, 0.75f); break;
    case ShopStyle::japan: set(0.72f, 0.25f, 0.25f, 0.42f, 0.07f, 0.04f, 0.45f, 0.1f, 0, 0.4f); break;
    case ShopStyle::korea: set(0.78f, 0.05f, 0.4f, 0.38f, 0.04f, 0.1f, 0.35f, 0.05f, 0, 0.7f); break;
    case ShopStyle::tropics: set(0.8f, 0.5f, 0.15f, cc == "SG" || cc == "MY" ? 0.2f : 0.08f, 0.12f, 0.45f, 0.6f, 0.45f, 0, 0.7f); break;
    case ShopStyle::arab: set(0.75f, 0.2f, 0.12f, 0, 0.1f, 0.35f, 0.55f, 0.2f, 0, 0.55f); break;
    case ShopStyle::india: set(0.88f, 0.25f, 0.08f, 0, 0.12f, 0.05f, 0.6f, 0.5f, 0, 0.65f); break;
    case ShopStyle::africa: set(0.72f, 0.25f, 0.05f, 0, 0.12f, 0.15f, 0.6f, 0.4f, 0, 0.45f); break;
    }
    return s;
}

Trade likely_trade(const ShopStyle& s, unsigned seed) {
    using T = Trade;
    static constexpr T kUsual[] = {T::grocer, T::grocer, T::grocer, T::restaurant, T::restaurant, T::clothes, T::clothes, T::hairdresser, T::hairdresser, T::phones, T::phones, T::pharmacy, T::bakery, T::fast_food, T::fast_food,
                                   T::hardware, T::plain, T::plain, T::bank, T::shoes, T::books, T::cafe, T::laundry, T::butcher, T::optician, T::gifts, T::kiosk, T::furniture, T::florist, T::ice_cream};
    static constexpr T kEast[] = {T::restaurant, T::restaurant, T::restaurant, T::restaurant, T::fast_food, T::fast_food, T::fast_food, T::grocer, T::grocer, T::grocer, T::kiosk, T::kiosk, T::kiosk, T::clothes, T::clothes, T::hairdresser, T::hairdresser,
                                  T::phones, T::phones, T::pharmacy, T::pharmacy, T::hardware, T::plain, T::bakery, T::bank, T::cafe, T::laundry, T::shoes, T::gifts, T::optician};
    const auto at = static_cast<std::size_t>(roll(seed, 1) * 30);
    return s.asian() || s.kind == ShopStyle::tropics ? kEast[at] : kUsual[at];
}

// ---- which wall, how wide ----

double shop_width(Trade t, unsigned seed) {
    const double r = roll(seed, 2);
    switch (t) {
    case Trade::kiosk: return 3.5 + 0.8 * r;
    case Trade::laundry: case Trade::butcher: case Trade::ice_cream: case Trade::florist: case Trade::phones: return 3.6 + 1.4 * r;
    case Trade::supermarket: return 7.0 + 1.0 * r;
    case Trade::bank: case Trade::furniture: return 5.6 + 2.0 * r;
    case Trade::garage: return 4.4 + 2.0 * r;
    case Trade::restaurant: case Trade::clothes: case Trade::hardware: return 4.4 + 2.2 * r;
    default: return 3.9 + 1.9 * r;
    }
}

namespace {
using Span = std::pair<double, double>;
struct Pick { // a shop on its way to its place on a wall
    const ShopSeen* s = nullptr;
    double at = 0, away = 0, want = 0;
};
std::vector<Span> free_spans(double l, std::vector<Span> shut, double least) {
    std::sort(shut.begin(), shut.end());
    std::vector<Span> out;
    double from = 0;
    shut.push_back({l, l});
    for (const auto& [a, b] : shut) {
        if ((std::min)(a, l) - from >= least) out.push_back({from, (std::min)(a, l)});
        from = (std::max)(from, b);
    }
    return out;
}
// Side by side in a free stretch, each as near its place as the others let it
std::vector<Span> side_by_side(const Span& in, std::vector<Pick>& v) {
    const double l = in.second - in.first;
    const auto least = [&](const Pick& p) { return (std::min)(l, (std::min)(kShopLeast, p.want)); };
    // (no room for all: the surer ones stay, then the nearer to the wall)
    std::sort(v.begin(), v.end(), [](const Pick& a, const Pick& b) {
        if (a.s->sure != b.s->sure) return a.s->sure > b.s->sure;
        if (std::fabs(a.away - b.away) > 0.01) return a.away < b.away;
        return a.s->id < b.s->id;
    });
    double sum = 0;
    std::size_t n = 0;
    while (n < v.size() && sum + least(v[n]) <= l + 1e-6) sum += least(v[n++]);
    v.resize(n);
    if (v.empty()) return {};
    std::sort(v.begin(), v.end(), [](const Pick& a, const Pick& b) { return a.at != b.at ? a.at < b.at : a.s->id < b.s->id; });
    double want = 0;
    for (const auto& p : v) want += (std::max)(p.want, least(p));
    const double k = want > l && want > sum ? (l - sum) / (want - sum) : 1.0;
    std::vector<double> w(n), s(n);
    for (std::size_t i = 0; i < n; ++i) w[i] = least(v[i]) + ((std::max)(v[i].want, least(v[i])) - least(v[i])) * k;
    // (pushed on from the left, then back from the right: half of either)
    double from = in.first;
    for (std::size_t i = 0; i < n; ++i) s[i] = (std::max)(from, v[i].at - w[i] * 0.5), from = s[i] + w[i];
    double to = in.second;
    for (std::size_t i = n; i-- > 0;) s[i] = (std::min)(s[i], to - w[i]), to = s[i];
    std::vector<Span> out;
    for (std::size_t i = 0; i < n; ++i) out.push_back({s[i], s[i] + w[i]});
    // no slit of the old wall between two, nor at the end
    const auto most = [&](std::size_t i) { return (std::max)(kShopMost, v[i].want); };
    for (std::size_t i = 0; i <= n; ++i) {
        const double a = i ? out[i - 1].second : in.first, b = i < n ? out[i].first : in.second, gap = b - a;
        if (gap <= 0 || gap > 1.3) continue;
        const bool left = i > 0 && out[i - 1].second - out[i - 1].first + gap <= most(i - 1), right = i < n && out[i].second - out[i].first + gap <= most(i);
        const double cut_ = left && right ? a + gap * 0.5 : left ? b : a;
        if (left) out[i - 1].second = cut_;
        if (right) out[i].first = cut_;
    }
    return out;
}
} // namespace

std::vector<ShopFront> place_shops(const std::vector<ShopWall>& walls, std::vector<ShopSeen> shops, int storeys, bool door) {
    std::vector<ShopFront> out;
    const std::size_t n = walls.size();
    std::vector<double> l(n);
    std::vector<V2d> u(n);
    std::vector<std::vector<Span>> shut(n);
    std::vector<std::vector<Pick>> on(n);
    for (std::size_t i = 0; i < n; ++i) l[i] = len(walls[i].b - walls[i].a), u[i] = norm(walls[i].b - walls[i].a), shut[i] = walls[i].shut;
    std::sort(shops.begin(), shops.end(), [](const ShopSeen& a, const ShopSeen& b) { return a.id < b.id; });
    for (const auto& s : shops) {
        if (s.trade == Trade::none) continue;
        Pick best;
        std::size_t at = n;
        double least = s.wide > 0 ? 1e9 : 14.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double t = (std::clamp)(dot(s.p - walls[i].a, u[i]), 0.0, l[i]), away = len(s.p - (walls[i].a + u[i] * t));
            const double bad = away + (walls[i].cut || !free_spans(l[i], walls[i].shut, 2.6).empty() ? 0.0 : 6.0) - (s.wide > 0 ? l[i] : 0.0);
            if (bad < least) least = bad, best = {&s, t, away, 0}, at = i;
        }
        if (at == n) continue;
        best.want = s.wide > 0 ? (std::min)(s.wide, 16.0) : shop_width(s.trade, seed_of(s.id));
        on[at].push_back(best);
    }
    const auto front = [&](const ShopSeen& s, std::size_t wall, double s0, double s1, ShopFront::Part part) {
        ShopFront f;
        f.part = part, f.wall = static_cast<int>(wall), f.s0 = s0, f.s1 = s1, f.trade = s.trade, f.seed = seed_of(s.id), f.id = s.id, f.shut = s.shut;
        return f;
    };
    const auto turn = [&](std::size_t i, std::size_t j) { return static_cast<float>(std::asin((std::clamp)(cross(u[i], u[j]), -1.0, 1.0))); };
    const auto at_end = [&](std::size_t i) { // how much of a wall is free at its end, at its beginning
        const auto v = free_spans(l[i], shut[i], 0.5);
        return Span{!v.empty() && v.back().second > l[i] - 0.05 ? v.back().second - v.back().first : 0.0, !v.empty() && v.front().first < 0.05 ? v.front().second - v.front().first : 0.0};
    };
    // ---- the corners first: the shop there goes round them ----
    for (std::size_t i = 0; i < n; ++i) {
        if (walls[i].cut || walls[i].next < 0 || walls[i].next == static_cast<int>(i)) continue;
        const auto j = static_cast<std::size_t>(walls[i].next);
        const bool cut_ = walls[j].cut;
        const int k_ = cut_ ? walls[j].next : static_cast<int>(j);
        if (k_ < 0 || k_ == static_cast<int>(i)) continue;
        const auto k = static_cast<std::size_t>(k_);
        const V2d corner = cut_ ? (walls[j].a + walls[j].b) * 0.5 : walls[i].b;
        // whose is it: the nearest one
        std::vector<Pick>* from = nullptr;
        std::size_t which = 0;
        double least = 1e9;
        const auto look = [&](std::size_t w, double reach) {
            for (std::size_t q = 0; q < on[w].size(); ++q) {
                const double d = len(walls[w].a + u[w] * on[w][q].at - corner);
                if (d < reach && d < least) least = d, from = &on[w], which = q;
            }
        };
        look(i, cut_ ? 7.5 : 4.5), look(k, cut_ ? 7.5 : 4.5);
        if (cut_) look(j, 1e9);
        if (!from) continue;
        const Pick p = (*from)[which];
        const double ei = at_end(i).first, bk = at_end(k).second;
        if (cut_) {
            ShopFront c = front(*p.s, j, 0, l[j], ShopFront::corner);
            const double w = p.s->wide > 0 ? 7.0 : (std::clamp)((p.want - l[j] * 0.4), 2.4, 4.2);
            const double wi = ei < w + 1.2 ? (std::min)(ei, 5.5) : w, wk = bk < w + 1.2 ? (std::min)(bk, 5.5) : w;
            c.turn0 = turn(i, j), c.turn1 = turn(j, k);
            if (wi >= 1.6) {
                ShopFront a = front(*p.s, i, l[i] - wi, l[i], ShopFront::side);
                a.round = 2, a.turn1 = c.turn0, c.round |= 1;
                shut[i].push_back({a.s0, l[i]}), out.push_back(a);
            }
            if (wk >= 1.6) {
                ShopFront a = front(*p.s, k, 0, wk, ShopFront::side);
                a.round = 1, a.turn0 = c.turn1, c.round |= 2;
                shut[k].push_back({0, wk}), out.push_back(a);
            }
            shut[j].push_back({0, l[j]}), out.push_back(c);
            from->erase(from->begin() + static_cast<std::ptrdiff_t>(which));
        } else {
            const float bend = turn(i, k);
            const bool first = from == &on[i];
            const double own = first ? ei : bk, other = first ? bk : ei;
            if (own < kShopLeast || other < 1.6 || bend < 0.5 || roll(seed_of(p.s->id), 3) > 0.8) continue; // (it stays among the others of its wall)
            const double w = own < p.want + 1.2 ? (std::min)(own, kShopMost + 1) : p.want, z = other < 4.4 ? other : 2.4 + 1.6 * roll(seed_of(p.s->id), 4);
            ShopFront a = first ? front(*p.s, i, l[i] - w, l[i], ShopFront::whole) : front(*p.s, k, 0, w, ShopFront::whole);
            ShopFront b = first ? front(*p.s, k, 0, z, ShopFront::side) : front(*p.s, i, l[i] - z, l[i], ShopFront::side);
            ShopFront &e = first ? a : b, &g = first ? b : a; // (the one that ends at the corner, the one that begins there)
            e.round |= 2, e.turn1 = bend, g.round |= 1, g.turn0 = bend;
            for (const auto* q : {&a, &b}) shut[static_cast<std::size_t>(q->wall)].push_back({q->s0, q->s1}), out.push_back(*q);
            from->erase(from->begin() + static_cast<std::ptrdiff_t>(which));
        }
    }
    // ---- the way in to the storeys above, where nobody has said where it is ----
    if (!door && storeys >= 3 && (!out.empty() || std::any_of(on.begin(), on.end(), [](const auto& v) { return !v.empty(); }))) {
        std::size_t at = n;
        double most = 0;
        Span in;
        for (std::size_t i = 0; i < n; ++i)
            if (!walls[i].cut)
                for (const auto& q : free_spans(l[i], shut[i], 2.0))
                    if (const double r = q.second - q.first; r > most + 0.01) most = r, at = i, in = q;
        if (at < n && (most >= 5.2 || !out.empty())) { // (the end of it that is further from the shops)
            double a = 1e9, b = 1e9;
            for (const auto& p : on[at]) a = (std::min)(a, p.at - in.first), b = (std::min)(b, in.second - p.at);
            ShopSeen none;
            none.id = static_cast<std::uint64_t>(std::llround(walls[at].a.x * 10)) * 7919u + static_cast<std::uint64_t>(std::llround(walls[at].a.y * 10));
            const double s0 = a >= b ? in.first : in.second - 1.6;
            out.push_back(front(none, at, s0, s0 + 1.6, ShopFront::entry));
            shut[at].push_back({s0, s0 + 1.6});
        }
    }
    // ---- the others, side by side ----
    for (std::size_t i = 0; i < n; ++i) {
        if (on[i].empty()) continue;
        const auto spans = free_spans(l[i], shut[i], 2.6);
        std::vector<std::vector<Pick>> in(spans.size());
        for (const auto& p : on[i]) {
            std::size_t best = spans.size();
            double least = 8.0; // (not to the other end of the house)
            for (std::size_t q = 0; q < spans.size(); ++q)
                if (const double d = (std::max)({spans[q].first - p.at, p.at - spans[q].second, 0.0}); d < least) least = d, best = q;
            if (best < spans.size()) in[best].push_back(p);
        }
        for (std::size_t q = 0; q < spans.size(); ++q) {
            const auto v = side_by_side(spans[q], in[q]);
            for (std::size_t k = 0; k < v.size(); ++k) out.push_back(front(*in[q][k].s, i, v[k].first, v[k].second, ShopFront::whole));
        }
    }
    std::sort(out.begin(), out.end(), [](const ShopFront& a, const ShopFront& b) { return a.wall != b.wall ? a.wall < b.wall : a.s0 < b.s0; });
    return out;
}

std::vector<ShopSeen> guess_shops(const ShopWall& w, const ShopStyle& s, unsigned seed) {
    std::vector<ShopSeen> out;
    const double l = len(w.b - w.a);
    const V2d u = norm(w.b - w.a);
    unsigned k = 0;
    for (double at = 0; at + 3.0 < l && k < 40; ++k) {
        ShopSeen q;
        const unsigned h = seed * 31u + k * 7717u;
        q.id = (std::uint64_t{1} << 62) | static_cast<std::uint64_t>(h) << 8 | k;
        q.trade = likely_trade(s, h), q.sure = 0.1f;
        const double wide = shop_width(q.trade, seed_of(q.id));
        q.p = w.a + u * (at + wide * 0.5);
        at += wide;
        if (roll(h, 5) < 0.9) out.push_back(q);
    }
    return out;
}

// ---- its parts ----

ShopParts shop_parts(const ShopFront& f, const ShopStyle& s, double high) {
    ShopParts p;
    const double l = f.s1 - f.s0, r = roll(f.seed, 10);
    double board = s.board * (0.92 + 0.2 * roll(f.seed, 11));
    p.wood = roll(f.seed, 12) < s.wood;
    p.lintel = p.wood ? 2.5 : 2.42 + 0.16 * r;
    if (f.part == ShopFront::entry) board = 0.35;
    if (p.lintel + board > high) board = (std::max)((std::min)(board, 0.36), high - p.lintel);
    if (p.lintel + board > high) p.lintel = high - board;
    if (p.lintel < 2.08) return p.lintel = 0, p;
    // (the storey is higher than that: some of it goes to the glass)
    if (const double more = high - p.lintel - board; more > 0.1) p.lintel += (std::min)(more * 0.6, 0.35);
    p.top = p.lintel + board;
    p.pier = f.part == ShopFront::entry ? 0.18 : p.wood ? 0.2 : s.asian() ? 0.12 : 0.16 + 0.08 * roll(f.seed, 13);
    if (f.part == ShopFront::entry) {
        p.sill = 0, p.door0 = p.pier, p.door1 = l - p.pier;
        return p;
    }
    const bool garage = f.trade == Trade::garage;
    const bool airy = f.trade == Trade::grocer || f.trade == Trade::fast_food || f.trade == Trade::hardware || f.trade == Trade::butcher || f.trade == Trade::florist || f.trade == Trade::laundry || f.trade == Trade::restaurant || f.trade == Trade::kiosk;
    p.open = f.part != ShopFront::side && !p.wood && (garage || (airy && roll(f.seed, 14) < s.open));
    p.sill = p.open ? 0.0 : p.wood ? 0.55 + 0.15 * r : f.trade == Trade::clothes || f.trade == Trade::furniture || f.trade == Trade::supermarket || f.trade == Trade::phones ? 0.18 + 0.12 * r : 0.3 + 0.25 * r;
    const double a = p.pier, b = l - p.pier;
    const auto pane = [&](double x, double y) {
        if (y - x > 0.25) p.panes.push_back({x, y});
    };
    if (f.part == ShopFront::side) return pane(a, b), p;
    if (p.open) { // (all of it is the way in; of a wide one a part)
        const double w = garage ? (std::min)(b - a, 3.2) : (std::min)(b - a, 4.4);
        const bool left = roll(f.seed, 15) < 0.5;
        p.door0 = left || b - a - w < 0.6 ? a : b - w, p.door1 = b - a - w < 0.6 ? b : p.door0 + w;
        p.sill = 0.35;
        pane(a, p.door0 - 0.1), pane(p.door1 + 0.1, b);
        return p;
    }
    p.twin = l > 5.4 && (f.trade == Trade::supermarket || f.trade == Trade::bank || f.trade == Trade::clothes || f.trade == Trade::furniture || roll(f.seed, 16) < 0.25);
    const double w = (std::min)(p.twin ? 1.75 : 0.98, b - a);
    const double where = roll(f.seed, 17);
    const double x = f.part == ShopFront::corner || (l > 4.6 && where < (p.wood ? 0.45 : 0.3)) ? (a + b - w) * 0.5 : (f.round & 2) || (!(f.round & 1) && where < 0.65) ? a : b - w; // (its door away from the corner)
    p.door0 = x, p.door1 = x + w;
    pane(a, x), pane(x + w, b);
    return p;
}

// ---- what stands before it ----

std::vector<ShopThing> shop_things(const ShopFront& f, const ShopParts& p, const ShopStyle& s, double room) {
    std::vector<ShopThing> out;
    if (f.part == ShopFront::entry || f.shut || p.lintel <= 0) return out;
    const double deep = room - kWayFree - kKerbFree, from = 0.24; // (before its piers and its board)
    const double way0 = p.door0 - 0.3, way1 = p.door1 + 0.3;
    const auto clear = [&](double a, double b) { return a >= 0.05 && b <= f.s1 - f.s0 - 0.05 && (p.door0 < 0 || b <= way0 + 1e-6 || a >= way1 - 1e-6); };
    const auto spans = [&] { // beside its door
        std::vector<Span> v;
        const double l = f.s1 - f.s0;
        if (p.door0 < 0) v.push_back({0.1, l - 0.1});
        else v.push_back({0.1, way0}), v.push_back({way1, l - 0.1});
        return v;
    }();
    const bool eats = f.trade == Trade::cafe || f.trade == Trade::restaurant || f.trade == Trade::bar || f.trade == Trade::ice_cream || f.trade == Trade::bakery || f.trade == Trade::fast_food;
    const double some = f.trade == Trade::bakery || f.trade == Trade::fast_food ? 0.4 : f.trade == Trade::cafe ? 1.25 : 1.0;
    if (eats && deep >= from + 0.75 && roll(f.seed, 20) < s.tables * some) {
        const bool parasol = deep >= from + 1.5 && roll(f.seed, 21) < 0.5;
        unsigned k = 0;
        for (double out_ = from + 0.42; out_ + 0.42 <= deep && out_ < 3.4; out_ += 1.35)
            for (const auto& [a, b] : spans) {
                const int n = static_cast<int>((b - a) / 1.7);
                for (int i = 0; i < n; ++i, ++k) {
                    ShopThing t;
                    t.kind = ShopThing::table, t.half = 0.78, t.deep = 0.38, t.seed = f.seed + k * 97u, t.umbrella = parasol && k % 2 == 0;
                    t.s = a + (b - a) * (i + 0.5) / n, t.out = out_;
                    if (k < 8) out.push_back(t);
                }
            }
    }
    const bool fruit = f.trade == Trade::grocer, flowers = f.trade == Trade::florist, wares = f.trade == Trade::hardware || f.trade == Trade::books || f.trade == Trade::gifts;
    if (out.empty() && deep >= from + 0.62 && ((fruit && roll(f.seed, 22) < s.goods) || (flowers && roll(f.seed, 22) < s.goods * 1.4) || (wares && roll(f.seed, 22) < s.goods * 0.35))) {
        for (const auto& [a, b] : spans)
            if (b - a > 0.9) {
                ShopThing t;
                t.kind = flowers ? ShopThing::buckets : ShopThing::crates;
                t.half = (std::min)((b - a) * 0.5 - 0.05, 1.35), t.deep = 0.31, t.s = (a + b) * 0.5, t.out = from + 0.31, t.seed = f.seed + static_cast<unsigned>(out.size());
                out.push_back(t);
            }
        return out;
    }
    const auto beside = [&](ShopThing::Kind kind, double half, double deep_, bool left) {
        ShopThing t;
        t.kind = kind, t.half = half, t.deep = deep_, t.out = from + deep_, t.seed = f.seed;
        t.s = left ? way0 - half : way1 + half;
        if (p.door0 >= 0 && from + 2 * deep_ <= deep && clear(t.s - half, t.s + half)) out.push_back(t);
    };
    if (!out.empty()) return out;
    if (eats && roll(f.seed, 23) < 0.45) beside(ShopThing::board, 0.3, 0.26, roll(f.seed, 24) < 0.5);
    else if (roll(f.seed, 25) < (s.kind == ShopStyle::north || s.kind == ShopStyle::french || s.kind == ShopStyle::south ? 0.3 : s.kind == ShopStyle::british ? 0.22 : 0.12))
        for (const bool left : {true, false}) beside(ShopThing::plant, 0.24, 0.2, left);
    return out;
}

} // namespace omsi::routegen

#include "routegen/shop_shapes.inc.cpp"
