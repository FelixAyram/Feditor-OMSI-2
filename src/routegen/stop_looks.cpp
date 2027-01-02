// See stop_looks.hpp.
#include "routegen/stop_looks.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <set>

#include "routegen/osm_data.hpp"
#include "routegen/stop_bays.hpp"

namespace omsi::routegen {

namespace {

bool one_of(const std::string& cc, std::initializer_list<const char*> l) {
    return std::any_of(l.begin(), l.end(), [&](const char* c) { return cc == c; });
}
double dice(unsigned seed, unsigned salt) { // 0..1, always the same one
    std::uint64_t x = (static_cast<std::uint64_t>(seed) + 0x9E3779B9ull * (salt + 101)) * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 29, x *= 0x94D049BB133111EBull, x ^= x >> 32;
    return static_cast<double>(x & 0xFFFFFF) / 16777216.0;
}
// 1 yes, 0 no, -1 nobody says
int told(const Tags* t, const char* k) {
    if (!t) return -1;
    const std::string& v = tag(*t, k);
    if (v.empty()) return -1;
    return v == "no" || v == "none" || v == "0" ? 0 : 1;
}
constexpr Rgb kWhite{240, 240, 236}, kBlack{28, 28, 30}, kYellow{246, 198, 20}, kBlue{0, 82, 158}, kNavy{14, 44, 92}, kRed{196, 30, 38}, kGreen{0, 104, 62}, kSteel{128, 132, 136}, kDark{54, 56, 60};

// The city of Buenos Aires, as city_look.cpp has it (kCaba): Avellaneda, Lanus and San Martin are not in it, which a box round it would take in
constexpr double kCity[][2] = {{-34.533, -58.460}, {-34.549, -58.501}, {-34.615, -58.531}, {-34.654, -58.529}, {-34.705, -58.461}, {-34.662, -58.420}, {-34.656, -58.368}, {-34.632, -58.335}, {-34.570, -58.370}};
template <std::size_t N> bool inside(const double (&ring)[N][2], double la, double lo) {
    bool in = false;
    for (std::size_t i = 0, j = N - 1; i < N; j = i++)
        if ((ring[i][0] > la) != (ring[j][0] > la) && lo < (ring[j][1] - ring[i][1]) * (la - ring[i][0]) / (ring[j][0] - ring[i][0]) + ring[i][1]) in = !in;
    return in;
}
bool in_buenos_aires(double la, double lo) { return inside(kCity, la, lo); }

// The Principality, by its rivers and passes: a box round it took in Ribadeo, Villablino and Potes, which have other stops
constexpr double kAsturias[][2] = {{43.75, -7.036}, {43.51, -7.036}, {43.48, -7.065}, {43.38, -7.15}, {43.32, -7.14}, {43.25, -7.08}, {43.20, -7.00}, {43.12, -6.97}, {43.04, -6.98},
                                   {42.96, -6.85}, {42.90, -6.72}, {42.89, -6.55}, {42.96, -6.45}, {43.01, -6.42}, {43.04, -6.25}, {43.06, -6.05}, {42.99, -5.87}, {42.975, -5.76},
                                   {43.01, -5.65}, {43.05, -5.45}, {43.08, -5.35}, {43.09, -5.20}, {43.17, -5.09}, {43.24, -5.00}, {43.20, -4.90}, {43.19, -4.83}, {43.22, -4.72},
                                   {43.27, -4.69}, {43.29, -4.60}, {43.32, -4.53}, {43.372, -4.523}, {43.42, -4.51}, {43.75, -4.51}};

} // namespace

bool in_asturias(double lat, double lon) { return inside(kAsturias, lat, lon); }

// As far as is known here, and of nobody's emblem: a country without a row has the commonest one, a blue square with a bus in it.
StopForms stop_forms(const std::string& cc, double lat, double lon) {
    StopForms f;
    f.cc = cc;
    f.word = "BUS";
    f.sheds = {{Shed::glass, Coat::dark, 60, 15}, {Shed::arch, Coat::steel, 30, 15}, {Shed::slab, Coat::cream, 10, 70}};
    using P = Pole;
    using S = Shed;
    using C = Coat;
    const auto poles = [&](P town, P village, P big) { f.town = town, f.village = village, f.big = big; };
    const auto head = [&](Rgb h, Rgb i) { f.head = h, f.head_ink = i; };
    if (cc == "AR" && in_buenos_aires(lat, lon)) { // black poles and shelters, the same ones all over the city
        poles(P::arm, P::arm, P::arm);
        f.word = "PARADA", f.post = {30, 31, 33}, f.by_line = true, f.times = 0;
        f.sheds = {{S::bent, C::black, 100, 100}}, f.clear_roof = true;
        // (OpenStreetMap has 6687 stops there: 2078 with a shelter, 4061 without; this is for the ones it says nothing of)
        f.shed_town = f.shed_village = 0.26f, f.bin = 0.25f, f.tactile = 0, f.blister = 1, f.free = 1.5; // (no strip across the sidewalk but where the map has one)
    } else if (cc == "AR") { // its suburbs and the provinces: green plates, shelters of green sheet
        poles(P::blades, P::square, P::blades);
        f.word = "PARADA", f.post = {196, 199, 198}, f.by_line = true, f.times = 0, f.tile = {0, 128, 92}, f.tile_ink = kWhite; // (tile: the plates, each line has its own colour elsewhere)
        f.sheds = {{S::sheet, C::green, 60, 45}, {S::glass, C::dark, 15, 5}, {S::bent, C::dark, 10, 5}, {S::slab, C::cream, 15, 45}};
        f.shed_town = 0.33f, f.shed_village = 0.35f, f.bin = 0.25f, f.tactile = 0, f.free = 1.5;
    } else if (one_of(cc, {"UY", "PY"})) { // a plate for each line, under one with the bus
        poles(cc == "PY" ? P::square : P::plates, P::square, P::panel);
        f.word = "PARADA", f.post = kDark, f.by_line = true, f.times = 0;
        f.sheds = {{S::bent, C::dark, 40, 5}, {S::glass, C::dark, 35, 5}, {S::sheet, C::blue, 10, 40}, {S::slab, C::cream, 15, 50}};
        f.shed_town = 0.38f, f.shed_village = 0.35f, f.bin = 0.25f, f.tactile = 0.12f;
    } else if (one_of(cc, {"CL", "PE", "CO", "BO", "EC", "VE", "MX", "GT", "HN", "SV", "NI", "CR", "PA", "DO", "CU"})) {
        poles(cc == "CL" || cc == "CO" ? P::flag : P::square, P::square, P::panel);
        f.word = one_of(cc, {"PE", "CO", "BO"}) ? "PARADERO" : "PARADA", f.by_line = cc != "MX", f.times = 0, f.picture = cc == "MX" ? Bus::front : Bus::side;
        f.sheds = {{S::arch, C::steel, 35, 5}, {S::glass, cc == "CL" ? C::teal : C::dark, 30, 5}, {S::sheet, cc == "MX" ? C::green : C::blue, 25, 45}, {S::slab, C::white, 10, 45}};
        f.shed_town = 0.35f, f.shed_village = 0.3f, f.bin = 0.15f, f.tactile = 0.15f;
    } else if (cc == "BR") {
        poles(P::panel, P::square, P::totem);
        f.word = "PONTO DE ÔNIBUS", f.ground = kNavy, f.ink = kWhite, head({22, 74, 150}, kWhite), f.tile = kWhite, f.tile_ink = kNavy, f.times = 0;
        f.sheds = {{S::slab, C::blue, 30, 60}, {S::glass, C::dark, 35, 5}, {S::arch, C::blue, 25, 10}, {S::wood, C::wood, 10, 25}};
        f.shed_town = 0.45f, f.shed_village = 0.45f, f.tactile = 0.25f, f.bin = 0.2f;
    } else if (one_of(cc, {"US", "CA", "PR"})) {
        poles(P::flag, P::flag, P::flag);
        const bool quebec = cc == "CA" && lon > -79.6 && lon < -64.5 && lat > 45.0 && !(lon < -75.0 && lat < 45.42) && !(lon > -67.5 && lat < 47.9);
        f.word = quebec ? "ARRÊT" : "BUS STOP", f.picture = Bus::front, f.times = 0.15f;
        if (cc == "CA") head(quebec ? kBlue : kRed, kWhite);
        f.sheds = {{S::glass, C::dark, 60, 40}, {S::arch, C::dark, 30, 30}, {S::wood, C::wood, 10, 30}};
        f.shed_town = 0.28f, f.shed_village = 0.05f, f.bench = 0.35f, f.bin = 0.3f, f.tactile = 0.08f, f.live = false;
    } else if (one_of(cc, {"GB", "IM", "JE", "GG"})) {
        poles(P::flag, P::flag, P::flag);
        f.word = "BUS STOP", f.picture = Bus::front, f.post = {92, 94, 98}, f.tile = {52, 54, 58}, f.times = 0.9f;
        // whose the post is: London's red, black on yellow round Manchester and Liverpool, both tongues in Wales, and elsewhere the
        // blue plate with a white bus every one of them may have (diagram 970)
        const auto box = [&](double s, double w, double n, double e) { return lat > s && lat < n && lon > w && lon < e; };
        head({0, 84, 166}, kWhite);
        if (cc != "GB") {
        } else if (box(51.29, -0.52, 51.69, 0.32)) head(kRed, kWhite);
        else if (box(53.33, -2.74, 53.69, -1.91) || box(53.30, -3.23, 53.70, -2.74)) head(kYellow, kBlack), f.tile = kBlack, f.tile_ink = kYellow;
        else if (lat > 51.35 && lat < 53.45 && lon > -5.4 && lon < (lat < 51.55 ? -2.93 : lat < 51.9 ? -2.67 : -3.05)) f.word2 = f.word, f.word = "SAFLE BWS", f.post = {96, 104, 100};
        else if (lat > 55.0 && lon > -7.6 && lon < -1.9) f.post = kDark, head(kNavy, kWhite); // (Scotland)
        f.sheds = {{S::glass, C::dark, 45, 10}, {S::arch, lat > 51.29 && lat < 51.69 && lon > -0.52 && lon < 0.32 ? C::black : C::steel, 45, 20}, {S::brick, C::white, 10, 45}, {S::wood, C::wood, 0, 25}};
        f.shed_town = 0.5f, f.shed_village = 0.4f, f.bin = 0.3f, f.tactile = 0.05f, f.blister = 2, f.live = true;
    } else if (cc == "IE") {
        poles(P::flag, P::flag, P::totem);
        f.word = "STAD BUS", f.word2 = "BUS STOP", head(kYellow, kBlack), f.picture = Bus::front, f.ground = {16, 42, 78}, f.ink = kWhite, f.tile = kYellow, f.tile_ink = kBlack, f.post = kDark, f.times = 0.6f;
        f.sheds = {{S::glass, C::dark, 60, 20}, {S::arch, C::steel, 35, 20}, {S::slab, C::white, 5, 60}};
        f.shed_town = 0.4f, f.shed_village = 0.25f, f.blister = 2, f.live = true;
    } else if (one_of(cc, {"DE", "AT"})) { // the H
        poles(P::disc, P::disc, P::disc);
        f.word = "HALTESTELLE", f.picture = Bus::h, head(kYellow, {0, 108, 62}), f.times = 0.95f, f.tactile = 0.3f, f.blister = 1;
        if (cc == "AT") f.ground = {244, 226, 150}, f.tile = kRed;
        f.sheds = {{S::glass, C::steel, 55, 15}, {S::arch, C::dark, 30, 10}, {S::brick, C::white, 10, 35}, {S::wood, C::wood, 5, 40}};
        f.shed_town = 0.45f, f.shed_village = 0.45f, f.bin = 0.5f, f.live = true;
    } else if (one_of(cc, {"CH", "LI"})) {
        poles(P::panel, P::panel, P::totem);
        f.word = lon < 7.0 ? "ARRÊT" : lat < 46.4 && lon > 8.4 && lon < 9.3 ? "FERMATA" : "HALTESTELLE", f.ground = kWhite, head(lon < 7.0 ? kBlue : Rgb{20, 74, 140}, kWhite), f.by_line = true, f.times = 0.95f;
        f.sheds = {{S::glass, C::steel, 65, 15}, {S::arch, C::dark, 25, 10}, {S::wood, C::wood, 10, 75}};
        f.shed_town = 0.5f, f.shed_village = 0.45f, f.bin = 0.5f, f.tactile = 0.35f, f.blister = 1, f.live = true;
    } else if (one_of(cc, {"FR", "MC", "LU"})) {
        poles(P::panel, P::square, P::totem);
        f.word = "ARRÊT", head({0, 92, 84}, kWhite), f.picture = Bus::front, f.by_line = true, f.post = kDark, f.times = 0.8f;
        f.sheds = {{S::glass, C::green, 45, 10}, {S::glass, C::dark, 45, 10}, {S::slab, C::cream, 5, 50}, {S::wood, C::wood, 5, 30}};
        f.shed_town = 0.6f, f.shed_village = 0.4f, f.bin = 0.35f, f.tactile = 0.4f, f.blister = 1, f.live = true;
    } else if (cc == "BE") {
        poles(P::panel, P::square, P::totem);
        f.word = lat > 50.72 ? "HALTE" : "ARRÊT", head(kYellow, kBlack), f.by_line = true, f.times = 0.9f;
        f.sheds = {{S::glass, C::dark, 65, 25}, {S::arch, C::steel, 25, 15}, {S::brick, C::white, 10, 60}};
        f.shed_town = 0.5f, f.shed_village = 0.35f, f.tactile = 0.5f, f.blister = 1, f.live = true;
    } else if (cc == "NL") { // the stop's blue plate, its rows under it
        poles(P::square, P::square, P::totem);
        f.word = "HALTE", head(kBlue, kWhite), f.tile = kYellow, f.tile_ink = kBlack, f.times = 0.95f;
        f.sheds = {{S::glass, C::steel, 70, 45}, {S::arch, C::dark, 25, 15}, {S::brick, C::white, 5, 40}};
        f.shed_town = 0.55f, f.shed_village = 0.45f, f.bin = 0.4f, f.tactile = 0.85f, f.blister = 1, f.live = true;
    } else if (one_of(cc, {"ES", "AD"})) {
        poles(P::panel, P::square, P::totem);
        f.word = "PARADA", head({10, 88, 160}, kWhite), f.by_line = true, f.post = kDark, f.times = 0.5f;
        f.sheds = {{S::glass, C::dark, 65, 15}, {S::glass, C::steel, 25, 5}, {S::slab, C::white, 5, 50}, {S::sheet, C::green, 5, 30}};
        f.shed_town = 0.6f, f.shed_village = 0.4f, f.bin = 0.35f, f.tactile = 0.35f, f.blister = 2, f.live = true;
    } else if (one_of(cc, {"PT"})) {
        poles(P::square, P::square, P::panel);
        f.word = "PARAGEM", head(kBlue, kWhite), f.tile = {216, 150, 20}, f.tile_ink = kBlack, f.times = 0.6f;
        f.sheds = {{S::glass, C::dark, 70, 15}, {S::arch, C::steel, 20, 10}, {S::slab, C::white, 10, 75}};
        f.shed_town = 0.5f, f.shed_village = 0.4f, f.tactile = 0.2f;
    } else if (one_of(cc, {"IT", "SM", "VA", "MT"})) { // the palina: a column for each line
        poles(P::panel, P::panel, P::panel);
        f.word = "FERMATA", head(kYellow, kBlack), f.tile = {24, 78, 150}, f.times = 0.3f;
        f.sheds = {{S::glass, C::dark, 60, 15}, {S::glass, C::green, 25, 10}, {S::sheet, C::steel, 10, 35}, {S::slab, C::cream, 5, 40}};
        f.shed_town = 0.3f, f.shed_village = 0.2f, f.bin = 0.35f, f.tactile = 0.2f, f.blister = 1, f.live = true;
    } else if (one_of(cc, {"GR", "CY"})) {
        poles(P::square, P::square, P::panel);
        f.word = "ΣΤΑΣΗ", f.word2 = "STOP", head(kBlue, kWhite), f.tile = kBlue, f.times = 0.3f;
        f.sheds = {{S::glass, C::blue, 60, 15}, {S::sheet, C::white, 25, 30}, {S::slab, C::blue, 15, 55}};
        f.shed_town = 0.4f, f.shed_village = 0.35f, f.tactile = 0.2f;
    } else if (one_of(cc, {"PL"})) {
        poles(P::square, P::square, P::square);
        f.word = "PRZYSTANEK", head(kBlue, kWhite), f.times = 0.95f, f.bin = 0.75f;
        f.sheds = {{S::glass, C::dark, 50, 15}, {S::arch, C::blue, 40, 25}, {S::slab, C::yellow, 5, 25}, {S::brick, C::green, 5, 35}};
        f.shed_town = 0.55f, f.shed_village = 0.5f, f.tactile = 0.25f, f.live = true;
    } else if (one_of(cc, {"CZ", "SK"})) {
        poles(P::panel, P::panel, P::panel);
        f.word = "ZASTÁVKA", head(cc == "SK" ? Rgb{0, 86, 150} : kRed, kWhite), f.tile = cc == "SK" ? Rgb{0, 86, 150} : kRed, f.post = kYellow, f.times = 0.95f, f.bin = 0.5f;
        f.sheds = {{S::glass, C::dark, 55, 15}, {S::arch, C::green, 35, 15}, {S::brick, C::white, 5, 35}, {S::wood, C::wood, 5, 35}};
        f.shed_town = 0.5f, f.shed_village = 0.5f, f.tactile = 0.35f, f.blister = 1, f.live = true;
    } else if (cc == "HU") {
        poles(P::square, P::square, P::panel);
        f.word = "MEGÁLLÓ", head(kBlue, kWhite), f.tile = {0, 122, 190}, f.times = 0.95f;
        f.sheds = {{S::glass, C::dark, 60, 10}, {S::arch, C::yellow, 30, 15}, {S::wood, C::wood, 5, 50}, {S::slab, C::white, 5, 25}};
        f.shed_town = 0.45f, f.shed_village = 0.5f, f.bin = 0.45f, f.tactile = 0.2f, f.live = true;
    } else if (one_of(cc, {"SI", "HR", "RS", "BA", "ME", "MK", "AL", "XK", "RO", "MD", "BG"})) {
        poles(P::square, P::square, P::panel);
        f.word = cc == "SI" ? "POSTAJALIŠČE" : one_of(cc, {"HR", "BA", "ME"}) ? "STAJALIŠTE" : cc == "RS" ? "СТАЈАЛИШТЕ" : cc == "MK" ? "ПОСТОЈКА" : cc == "BG" ? "СПИРКА" : one_of(cc, {"RO", "MD"}) ? "STAȚIE" : "STACION";
        head(kBlue, kWhite), f.times = 0.4f;
        f.sheds = {{S::arch, C::blue, 40, 15}, {S::glass, C::dark, 45, 10}, {S::sheet, C::green, 10, 20}, {S::slab, C::orange, 5, 55}};
        f.shed_town = 0.45f, f.shed_village = 0.45f, f.tactile = 0.12f;
    } else if (one_of(cc, {"SE", "NO", "IS", "DK", "FO", "FI", "EE", "LV", "LT"})) {
        const bool yellow = one_of(cc, {"FI", "DK"});
        poles(cc == "DK" ? P::flag : P::square, cc == "DK" ? P::flag : P::square, cc == "SE" || cc == "NO" ? P::totem : cc == "DK" ? P::flag : P::square);
        f.word = cc == "SE" ? "HÅLLPLATS" : cc == "NO" ? "HOLDEPLASS" : cc == "DK" ? "STOPPESTED" : cc == "FI" ? "PYSÄKKI" : cc == "EE" ? "PEATUS" : cc == "LV" ? "PIETURA" : cc == "LT" ? "STOTELĖ" : cc == "IS" ? "BIÐSTÖÐ" : "BUSS";
        head(yellow ? kYellow : kBlue, yellow ? kBlack : kWhite), f.picture = cc == "SE" || cc == "NO" ? Bus::front : Bus::side, f.tile = yellow ? kBlack : kBlue, f.times = 0.9f;
        f.sheds = {{S::glass, C::dark, 55, 25}, {S::arch, C::steel, 40, 15}, {S::wood, one_of(cc, {"SE", "FI", "NO"}) ? C::red : C::wood, 5, 60}};
        f.shed_town = 0.6f, f.shed_village = 0.45f, f.bin = 0.5f, f.tactile = 0.35f, f.blister = 1, f.live = true;
    } else if (one_of(cc, {"RU", "BY", "UA", "KZ", "KG", "UZ", "TJ", "TM", "GE", "AM", "AZ", "MN"})) { // (villages kept the mosaics)
        poles(P::square, P::square, P::panel);
        f.word = cc == "UA" ? "ЗУПИНКА" : cc == "BY" ? "ПРЫПЫНАК" : cc == "KZ" ? "АЯЛДАМА" : cc == "KG" ? "АЯЛДАМА" : cc == "UZ" ? "BEKAT" : cc == "GE" ? "გაჩერება" : cc == "AM" ? "ԿԱՆԳԱՌ" : cc == "AZ" ? "DAYANACAQ" : cc == "MN" ? "БУУДАЛ" : cc == "TM" ? "DURALGA" : cc == "TJ" ? "ИСТГОҲ" : "ОСТАНОВКА";
        head(kBlue, kWhite), f.times = 0.4f;
        f.sheds = {{S::glass, C::dark, 45, 5}, {S::arch, C::blue, 35, 10}, {S::sheet, C::green, 10, 20}, {S::slab, C::mosaic, 10, 65}};
        f.shed_town = 0.6f, f.shed_village = 0.6f, f.bin = 0.6f, f.tactile = 0.2f, f.live = one_of(cc, {"RU", "KZ"});
    } else if (cc == "TR") {
        poles(P::flag, P::square, P::totem);
        f.word = "DURAK", f.picture = Bus::d, head({0, 96, 168}, kWhite), f.tile = kYellow, f.tile_ink = kBlack, f.times = 0.3f;
        f.sheds = {{S::glass, C::dark, 60, 15}, {S::arch, C::steel, 30, 15}, {S::sheet, C::blue, 10, 40}, {S::slab, C::white, 0, 30}};
        f.shed_town = 0.45f, f.shed_village = 0.35f, f.tactile = 0.45f, f.live = true;
    } else if (one_of(cc, {"AE", "QA", "SA", "KW", "BH", "OM"})) {
        poles(P::totem, P::square, P::totem);
        f.word = "موقف حافلات", f.word2 = "BUS STOP", head({140, 24, 44}, kWhite), f.picture = Bus::front, f.tile = {140, 24, 44}, f.times = 0.3f, f.post = {168, 170, 172};
        if (cc != "QA") head(cc == "SA" ? Rgb{0, 110, 78} : kRed, kWhite), f.tile = f.head;
        f.sheds = {{S::cabin, C::white, 60, 10}, {S::glass, C::steel, 30, 20}, {S::sheet, C::cream, 10, 70}};
        f.shed_town = 0.65f, f.shed_village = 0.4f, f.bin = 0.4f, f.tactile = 0.5f, f.live = true;
    } else if (one_of(cc, {"MA", "DZ", "TN", "EG", "LY", "JO", "LB", "SY", "IQ", "PS", "YE", "SD"})) {
        poles(P::square, P::square, P::panel);
        const bool french = one_of(cc, {"MA", "DZ", "TN", "LB"});
        f.word = "موقف حافلات", f.word2 = french ? "ARRÊT BUS" : "BUS STOP", head(cc == "DZ" ? kGreen : kBlue, kWhite), f.by_line = french, f.times = 0;
        f.sheds = {{S::glass, C::dark, 45, 5}, {S::sheet, C::blue, 35, 40}, {S::slab, C::cream, 20, 55}};
        f.shed_town = 0.35f, f.shed_village = 0.3f, f.bin = 0.1f;
    } else if (cc == "IL") {
        poles(P::panel, P::square, P::panel);
        f.word = "תחנת אוטובוס", head(kYellow, kBlack), f.picture = Bus::front, f.tile = {0, 112, 74}, f.times = 0.6f;
        f.sheds = {{S::glass, C::dark, 60, 25}, {S::slab, C::white, 25, 60}, {S::arch, C::steel, 15, 15}};
        f.shed_town = 0.65f, f.shed_village = 0.6f, f.bin = 0.5f, f.live = true, f.tactile = 0.3f;
    } else if (cc == "IR") {
        poles(P::square, P::square, P::panel);
        f.word = "ایستگاه اتوبوس", f.word2 = "BUS STOP", head(kBlue, kWhite), f.times = 0;
        f.sheds = {{S::glass, C::dark, 50, 10}, {S::arch, C::blue, 40, 20}, {S::sheet, C::blue, 10, 70}};
        f.tactile = 0.4f;
    } else if (one_of(cc, {"IN", "PK", "BD", "LK", "NP", "BT"})) {
        poles(P::square, P::square, P::flag);
        f.word = "BUS STOP", f.word2 = cc == "PK" ? "بس اسٹاپ" : cc == "BD" ? "বাস স্টপ" : cc == "LK" ? "" : lat < 13.6 && cc == "IN" ? "" : "बस स्टॉप", f.picture = Bus::front, head(cc == "IN" ? Rgb{0, 74, 150} : kGreen, kWhite), f.tile = kRed, f.times = 0;
        f.sheds = {{S::hoarding, C::steel, 60, 15}, {S::slab, C::yellow, 20, 55}, {S::sheet, C::blue, 20, 30}};
        f.shed_town = 0.5f, f.shed_village = 0.4f, f.bin = 0.1f, f.tactile = 0.1f;
    } else if (cc == "CN") {
        poles(P::plates, P::plates, P::board);
        f.word = "公交站", head({0, 98, 170}, kWhite), f.picture = Bus::front, f.tile = {0, 98, 170}, f.times = 0, f.post = {150, 153, 156};
        f.sheds = {{S::lights, C::dark, 45, 5}, {S::lights, C::red, 25, 5}, {S::glass, C::steel, 25, 15}, {S::slab, C::white, 5, 75}};
        f.shed_town = 0.65f, f.shed_village = 0.35f, f.bin = 0.5f, f.tactile = 0.5f, f.live = true;
    } else if (cc == "TW") {
        poles(P::plates, P::plates, P::plates);
        f.word = "公車站", f.word2 = "BUS STOP", head({24, 110, 74}, kWhite), f.picture = Bus::front, f.tile = {24, 110, 74}, f.times = 0.2f;
        f.sheds = {{S::glass, C::dark, 50, 20}, {S::arch, C::steel, 40, 20}, {S::slab, C::white, 10, 60}};
        f.shed_town = 0.45f, f.tactile = 0.3f, f.live = true;
    } else if (one_of(cc, {"HK", "MO"})) {
        poles(P::flag, P::flag, P::totem);
        f.word = "巴士站", f.word2 = cc == "HK" ? "BUS STOP" : "PARAGEM", head(cc == "HK" ? kRed : Rgb{0, 120, 100}, kWhite), f.picture = Bus::front, f.times = 0.8f, f.tile = kBlack;
        f.sheds = {{S::glass, C::dark, 55, 20}, {S::arch, C::steel, 45, 40}, {S::slab, C::white, 0, 40}};
        f.shed_town = 0.55f, f.shed_village = 0.35f, f.tactile = 0.2f, f.live = true;
    } else if (cc == "JP") {
        poles(P::drum, P::drum, P::totem);
        f.word = "バスのりば", head({0, 62, 140}, kWhite), f.picture = Bus::none, f.tile = {0, 62, 140}, f.post = {214, 214, 208}, f.times = 1;
        f.sheds = {{S::sheet, C::steel, 45, 25}, {S::glass, C::dark, 40, 5}, {S::bent, C::steel, 15, 5}, {S::wood, C::wood, 0, 65}};
        f.shed_town = 0.25f, f.shed_village = 0.25f, f.bench = 0.35f, f.bin = 0, f.tactile = 0.55f;
    } else if (cc == "KR") {
        poles(P::panel, P::square, P::totem);
        f.word = "버스정류장", f.word2 = "BUS", head({0, 84, 166}, kWhite), f.picture = Bus::front, f.by_line = true, f.times = 0.3f;
        f.sheds = {{S::glass, C::dark, 60, 25}, {S::arch, C::steel, 35, 15}, {S::brick, C::white, 5, 60}};
        f.shed_town = 0.6f, f.shed_village = 0.5f, f.tactile = 0.6f, f.live = true;
    } else if (one_of(cc, {"SG", "BN"})) {
        poles(P::flag, P::flag, P::flag);
        f.word = "BUS STOP", head({0, 104, 94}, kWhite), f.picture = Bus::front, f.tile = {44, 46, 50}, f.times = 0.7f;
        f.sheds = {{S::arch, C::green, 50, 50}, {S::glass, C::steel, 30, 20}, {S::sheet, C::orange, 20, 30}};
        f.shed_town = f.shed_village = 0.9f, f.bin = 0.8f, f.tactile = 0.8f, f.live = true;
    } else if (one_of(cc, {"MY", "ID", "PH", "TH", "VN", "KH", "LA", "MM", "TL"})) {
        poles(cc == "MY" ? P::flag : P::square, P::square, cc == "VN" || cc == "TH" ? P::panel : P::flag);
        f.word = cc == "MY" ? "HENTIAN BAS" : cc == "ID" ? "HALTE BUS" : cc == "VN" ? "ĐIỂM DỪNG XE BUÝT" : cc == "TH" ? "ป้ายรถเมล์" : cc == "LA" ? "ປ້າຍລົດເມ" : cc == "KH" ? "ចំណតឡានក្រុង" : cc == "MM" ? "ဘတ်စ်ကားမှတ်တိုင်" : "BUS STOP";
        f.word2 = one_of(cc, {"TH", "LA", "KH", "MM"}) ? "BUS STOP" : "", f.picture = Bus::front, head(cc == "VN" ? Rgb{0, 92, 170} : cc == "ID" ? Rgb{0, 104, 120} : kBlue, kWhite), f.tile = cc == "TH" ? kRed : f.head, f.times = 0;
        f.sheds = {{S::arch, cc == "VN" ? C::green : C::blue, 40, 10}, {S::glass, C::dark, 25, 5}, {S::hoarding, C::steel, 15, 5}, {S::sheet, C::blue, 20, 80}};
        f.shed_town = 0.4f, f.shed_village = 0.3f, f.bin = 0.2f, f.tactile = 0.35f;
    } else if (one_of(cc, {"AU", "NZ"})) {
        poles(P::flag, P::flag, P::totem);
        f.word = "BUS STOP", head(cc == "AU" ? kYellow : Rgb{0, 72, 60}, cc == "AU" ? kBlack : kWhite), f.picture = Bus::front, f.tile = cc == "AU" ? Rgb{0, 86, 150} : Rgb{0, 72, 60}, f.times = 0.6f;
        f.sheds = {{S::glass, C::dark, 55, 5}, {S::sheet, C::green, 30, 45}, {S::brick, C::cream, 5, 15}, {S::wood, C::wood, 10, 35}};
        f.shed_town = 0.4f, f.shed_village = 0.15f, f.bench = 0.4f, f.bin = 0.3f, f.tactile = 0.4f;
    } else if (one_of(cc, {"ZA", "NA", "BW", "ZW", "ZM", "MZ", "AO", "KE", "TZ", "UG", "RW", "ET", "NG", "GH", "MW", "LS", "SZ", "SN", "CI", "CM", "ML", "BF", "BJ", "TG", "NE", "GN", "CD", "CG", "GA", "MG", "BI", "TD", "DJ", "MR", "MU", "RE"})) {
        const bool french = one_of(cc, {"SN", "CI", "CM", "ML", "BF", "BJ", "TG", "NE", "GN", "CD", "CG", "GA", "MG", "BI", "TD", "DJ", "MR", "RE"});
        poles(P::square, P::square, P::square);
        f.word = french ? "ARRÊT" : one_of(cc, {"MZ", "AO"}) ? "PARAGEM" : one_of(cc, {"KE", "UG"}) ? "BUS STAGE" : one_of(cc, {"TZ"}) ? "KITUO CHA BASI" : "BUS STOP", head(cc == "ZA" ? Rgb{0, 70, 140} : kBlue, kWhite), f.picture = Bus::front, f.times = 0;
        f.sheds = {{S::sheet, C::blue, 45, 40}, {S::slab, C::cream, 25, 50}, {S::glass, C::dark, 30, 5}, {S::sheet, C::green, 0, 5}};
        f.shed_town = 0.3f, f.shed_village = 0.2f, f.bin = 0.1f;
    }
    return f;
}

StopForms tram_forms(StopForms f) {
    if (f.picture != Bus::h && f.picture != Bus::none) f.picture = Bus::tram;
    // (where the word for a stop says "bus")
    if (f.cc == "JP") f.word = "電車のりば";
    else if (f.cc == "CN") f.word = "有轨电车";
    else if (f.cc == "BR") f.word = "PARADA";
    else if (f.cc == "AT" || f.cc == "DE" || f.cc == "GR") f.word2.clear();
    else if (f.word.find("BUS") != std::string::npos || one_of(f.cc, {"IS", "VN", "MY"}) || (!latin_name(f.word) && !one_of(f.cc, {"RU", "UA", "BY", "KZ", "KG", "TJ", "MN", "BG", "RS", "MK", "GE", "AM"}))) f.word = "TRAM";
    if (f.word2.find("BUS") != std::string::npos || f.word == "TRAM") f.word2.clear();
    return f;
}

namespace {
// how deep a shelter is in `room` metres (0: that is too little for it)
double deep_in(Shed s, double room) {
    double most = 0, least = 0;
    switch (s) {
    case Shed::none: return 0;
    case Shed::glass: most = 1.4, least = 1.0; break;
    case Shed::arch: most = 1.5, least = 1.05; break;
    case Shed::bent: most = 1.2, least = 0.8; break;
    case Shed::sheet: most = 1.5, least = 1.1; break;
    case Shed::slab: most = 1.6, least = 1.3; break;
    case Shed::brick: most = 1.8, least = 1.4; break;
    case Shed::wood: most = 1.7, least = 1.3; break;
    case Shed::cabin: most = 1.9, least = 1.6; break;
    case Shed::lights: most = 1.4, least = 0.95; break;
    case Shed::hoarding: most = 1.6, least = 1.2; break;
    }
    return room + 1e-6 < least ? 0.0 : (std::min)(most, room);
}
} // namespace

double shed_deep(Shed s, double walk) { return deep_in(s, walk - kFreeWay - 0.08); }
double shed_kerb(Shed s) { // 0.6 and how far its roof stands out (stop_models.cpp)
    switch (s) {
    case Shed::none: return 0.6;
    case Shed::glass: return 0.92;
    case Shed::arch: case Shed::bent: case Shed::wood: return 0.88;
    case Shed::sheet: return 0.94;
    case Shed::slab: return 0.98;
    case Shed::brick: return 0.80;
    case Shed::cabin: return 0.96;
    case Shed::lights: return 1.03;
    case Shed::hoarding: return 0.89;
    }
    return 1.0;
}
double kerb_deep(Shed s, double walk) { return deep_in(s, walk - kFreeWay - shed_kerb(s)); }

std::vector<ShedKind> sheds_of(const StopForms& f, unsigned place) {
    // the usual one, a second one that differs from place to place, and the village's
    std::vector<ShedKind> v;
    if (f.sheds.empty()) return v;
    const auto draw = [&](bool village, unsigned salt) {
        int all = 0;
        for (const auto& k : f.sheds)
            if (std::none_of(v.begin(), v.end(), [&](const ShedKind& o) { return o.what == k.what && o.coat == k.coat; })) all += village ? k.village : k.town;
        double x = dice(place, salt) * all;
        for (const auto& k : f.sheds) {
            if (std::any_of(v.begin(), v.end(), [&](const ShedKind& o) { return o.what == k.what && o.coat == k.coat; })) continue;
            const int n = village ? k.village : k.town;
            if (n > 0 && x < n) return v.push_back(k), true;
            x -= n;
        }
        return false;
    };
    draw(false, 1), draw(false, 2), draw(true, 3);
    return v;
}

StopLook stop_look(const StopForms& f, const StopFacts& s, unsigned place) {
    StopLook l;
    l.pole = !s.town ? f.village : s.big || s.lines >= 5 ? f.big : f.town;
    // ---- the shelter ----
    const double more = f.free - kFreeWay;
    const int says = told(s.tags, "shelter") >= 0 ? told(s.tags, "shelter") : told(s.tags, "covered");
    const double share = (s.town ? f.shed_town : f.shed_village) * (s.big || s.lines >= 4 ? 1.7 : s.lines >= 2 ? 1.2 : 0.85);
    if (says == 1 || (says < 0 && dice(s.seed, 11) < share)) {
        const auto kinds = sheds_of(f, place);
        int all = 0;
        for (const auto& k : kinds) all += (s.town ? k.town : k.village) + (says == 1 ? 1 : 0);
        double x = dice(s.seed, 12) * all;
        const ShedKind* one = nullptr;
        for (const auto& k : kinds) {
            const int n = (s.town ? k.town : k.village) + (says == 1 ? 1 : 0);
            if (!one && n > 0 && x < n) one = &k;
            x -= n;
        }
        if (one) l.shed = one->what, l.coat = one->coat, l.deep = shed_deep(l.shed, s.walk - more);
        if (l.shed != Shed::none && l.deep <= 0) // (too narrow for it: the slim one, or none)
            l.shed = s.verge ? Shed::none : Shed::bent, l.coat = l.coat == Coat::mosaic || l.coat == Coat::cream || l.coat == Coat::wood ? Coat::dark : l.coat, l.deep = shed_deep(l.shed, s.walk - more);
        if (l.coat == Coat::red) l.shed = Shed::none, l.deep = 0; // (no red cabins: the pole alone)
        if (l.deep <= 0) l.shed = Shed::none, l.deep = 0;
    }
    static constexpr double kWide[] = {0, 4.2, 4.4, 4.0, 4.2, 3.8, 3.6, 3.6, 5.2, 6.6, 5.4};
    l.wide = kWide[static_cast<int>(l.shed)];
    if (l.shed == Shed::glass || l.shed == Shed::lights || l.shed == Shed::hoarding || l.shed == Shed::arch || (l.shed == Shed::bent && f.clear_roof)) {
        const int ads = told(s.tags, "advertising");
        if (ads == 1 || (ads < 0 && (l.shed != Shed::arch ? dice(s.seed, 13) < 0.85 : dice(s.seed, 13) < 0.3))) l.poster = static_cast<int>(dice(s.seed, 14) * 4);
    }
    // ---- and the rest ----
    const auto is = [&](const char* k, double usual, unsigned salt) { const int t = told(s.tags, k); return t == 1 || (t < 0 && dice(s.seed, salt) < usual); };
    const bool bench = is("bench", l.shed != Shed::none ? 0.9 : s.town ? f.bench : f.bench * 0.4, 15);
    l.seat = l.shed != Shed::none && bench;
    l.bench = l.shed == Shed::none && bench && !s.bench_there && s.walk >= kFreeWay + 0.75;
    l.bin = !s.bin_there && s.walk >= kFreeWay + 0.9 && is("bin", s.town ? f.bin : f.bin * 0.4, 16);
    l.tactile = !s.verge && s.walk >= 1.5 && is("tactile_paving", (s.town ? f.tactile : f.tactile * 0.25) * (s.big ? 1.6 : 1.0), 17);
    l.times = f.times > 0 && dice(s.seed, 18) < f.times;
    { // when the next one comes: on the map a word that says how it is known
        const std::string board = s.tags ? tag(*s.tags, "departures_board") : std::string();
        const int info = told(s.tags, "passenger_information_display");
        const bool on = info == 1 || board == "realtime" || board == "delay" || board == "yes" || board.rfind("realtime", 0) == 0;
        l.live = on || (info < 0 && board.empty() && f.live && s.town && l.shed != Shed::none && dice(s.seed, 19) < (s.big ? 0.7 : 0.25));
        if (board == "timetable") l.times = true;
        if (board == "no" || told(s.tags, "timetable") == 0) l.times = false;
    }
    l.lit = l.shed != Shed::none && is("lit", s.town ? 0.8 : 0.1, 20);
    return l;
}

double pole_off(double reach, double walk) {
    const double off = (std::max)(0.6, 0.42 + reach);
    return walk > 0 ? (std::max)(0.35, (std::min)(off, walk - 0.2)) : off;
}

StopSeat seat_shed(Shed what, double walk, bool verge, bool told_, const std::function<bool(double, double, double, bool)>& free, double way) {
    StopSeat s;
    const double room = walk - (way - kFreeWay);
    for (const bool strict : {true, false}) {
        if (!strict && !told_) break;
        for (const bool kerb : {true, false}) {
            if (kerb && verge) continue;
            s.deep = kerb ? kerb_deep(what, room) : shed_deep(what, room);
            if (s.deep <= 0) continue;
            s.off = kerb ? shed_kerb(what) + s.deep / 2 : walk - 0.05 - s.deep / 2;
            for (const double along : {-7.0, -8.6, 6.4, -10.4, 8.2})
                if (free(along, s.off, s.deep, strict)) return s.along = along, s.ok = true, s;
        }
    }
    return s;
}

bool latin_name(const std::string& s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0xCA || (c == 0xE2)) continue; // (letters up to U+024F, the dashes and quotes)
        if (c == 0xE1 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0xB8 && static_cast<unsigned char>(s[i + 1]) <= 0xBB) continue; // (Vietnam's)
        return false;
    }
    return true;
}

std::pair<std::string, std::string> stop_names(const std::string& name, const Tags* tags, const std::string& cc) {
    const auto of = [&](const char* k) { return tags ? tag(*tags, k) : std::string(); };
    if (latin_name(name)) {
        const std::string ga = cc == "IE" ? of("name:ga") : std::string();
        return {name, ga != name ? ga : std::string()};
    }
    if (one_of(cc, {"HK", "MO"})) { // (both in one: the Chinese one, then the other)
        std::size_t i = 0;
        while (i < name.size() && (static_cast<unsigned char>(name[i]) >= 0x80 || name[i] == ' ' || name[i] == '(' || name[i] == ')' || (name[i] >= '0' && name[i] <= '9'))) ++i;
        std::string a = name.substr(0, i), b = name.substr(i);
        while (!a.empty() && (a.back() == ' ' || a.back() == '(')) a.pop_back();
        if (!a.empty() && b.size() > 2) return {a, b};
    }
    for (const char* k : {"name:en", "int_name", "name:latin", "name:ja-Latn", "name:ja_rm", "name:ko-Latn", "name:zh_pinyin", "name:zh-Latn-pinyin", "name:fr"})
        if (const auto o = of(k); !o.empty() && o != name && latin_name(o)) return {name, o};
    return {name, {}};
}

std::vector<StopLine> stop_lines(std::vector<StopLine> v, const std::string& route_ref) {
    std::erase_if(v, [](const StopLine& l) { return l.ref.empty(); });
    std::stable_sort(v.begin(), v.end(), [](const StopLine& a, const StopLine& b) { return bay_before(a.ref, b.ref); });
    std::set<std::string> had;
    std::erase_if(v, [&](const StopLine& l) { return !had.insert(l.ref).second; });
    std::vector<StopLine> more;
    std::string one;
    for (const char c : route_ref + ";") {
        if (c != ';' && c != ',') {
            if (c != ' ' || !one.empty()) one += c;
            continue;
        }
        while (!one.empty() && one.back() == ' ') one.pop_back();
        if (!one.empty() && one.size() <= 8 && had.insert(one).second) more.push_back({one, {}, {}, -1});
        one.clear();
    }
    std::stable_sort(more.begin(), more.end(), [](const StopLine& a, const StopLine& b) { return bay_before(a.ref, b.ref); });
    for (auto& l : more) v.push_back(std::move(l));
    return v;
}

Rgb line_colour(const std::string& cc, const std::string& ref) {
    int n = 0, digits = 0;
    unsigned h = 2166136261u;
    for (const char c : ref) {
        h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
        if (c >= '0' && c <= '9') n = n * 10 + (c - '0'), ++digits;
        if (n > 99999) break;
    }
    if (cc == "KR") return digits >= 4 ? (n / 1000 == 9 ? Rgb{208, 44, 40} : Rgb{58, 150, 62}) : digits == 3 ? Rgb{36, 96, 184} : Rgb{240, 176, 30}; // (what their colours say there: long ways blue, near ones green)
    static constexpr Rgb kOf[] = {{196, 36, 44}, {0, 92, 168}, {0, 124, 78}, {232, 122, 22}, {112, 58, 142}, {0, 146, 168}, {150, 88, 44}, {214, 60, 124}, {92, 128, 40}, {58, 66, 82}};
    h ^= h >> 13;
    return kOf[(digits ? static_cast<unsigned>(n % 10 * 3 + n / 10 % 10 * 7 + n / 100) + (digits < static_cast<int>(ref.size()) ? h % 5u : 0u) : h) % 10u];
}

std::vector<std::string> stop_rows(const std::string& name, std::size_t most, std::size_t rows) {
    std::vector<std::string> v;
    if (rows == 0) return v;
    std::string rest = name;
    for (const auto& [a, b] : {std::pair<const char*, const char*>{"Avenida ", "Av. "}, {"Boulevard ", "Bv. "}, {"Bulevar ", "Bv. "}})
        for (auto at = rest.find(a); at != std::string::npos; at = rest.find(a, at + 1))
            if (at == 0 || rest[at - 1] == ' ') rest.replace(at, std::string(a).size(), b);
    const auto letters = [](const std::string& s) { return static_cast<std::size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; })); };
    while (!rest.empty() && v.size() < rows) {
        const auto cut = rest.find(" / "); // (a corner: a street on each row)
        std::string row = cut == std::string::npos ? rest : rest.substr(0, cut);
        std::string after = cut == std::string::npos ? std::string() : rest.substr(cut + 3);
        if (letters(row) > most && v.size() + (cut == std::string::npos ? 1 : 2) < rows) { // the last space that lets it in, else the first one
            std::size_t at = std::string::npos;
            for (auto p = row.find(' '); p != std::string::npos; p = row.find(' ', p + 1))
                if (at == std::string::npos || letters(row.substr(0, p)) <= most) at = p;
            if (at != std::string::npos && at > 0) after = row.substr(at + 1) + (after.empty() ? "" : " / " + after), row.resize(at);
        }
        v.push_back(row);
        rest = after;
    }
    return v;
}

} // namespace omsi::routegen
