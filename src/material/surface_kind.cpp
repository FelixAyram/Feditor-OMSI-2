// What a texture shows (surface_kind.hpp).

#include "omsi/surface_kind.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

namespace omsi::surface {
namespace {

struct Word {
    const char* text;
    Kind kind;
    float sure; // a word for a place (street, wall) only leans; the picture may say better
};
using enum Kind;
// Written the way `fold` leaves a name: small letters, no accents, ae/oe/ue/ss as a/o/u/s. Three letters or fewer, or a
// leading '=': only as a word of its own. Of all that are found the longest decides.
constexpr Word kWords[] = {
    // --- cobbles
    {"kopfstein", Cobbles, .95f}, {"kopfsteinpflaster", Cobbles, .97f}, {"pflaster", Cobbles, .8f}, {"pflasterstein", Cobbles, .85f}, {"grospflaster", Cobbles, .95f},
    {"kleinpflaster", Cobbles, .95f}, {"mosaikpflaster", Cobbles, .95f}, {"natursteinpflaster", Cobbles, .95f}, {"klpfl", Cobbles, .9f}, {"cobble", Cobbles, .95f}, {"cobblestone", Cobbles, .97f},
    {"setts", Cobbles, .9f}, {"adoquin", Cobbles, .95f}, {"empedrad", Cobbles, .95f}, {"bruk", Cobbles, .9f}, {"kocielby", Cobbles, .95f}, {"kostka", Cobbles, .75f}, {"dlazb", Cobbles, .75f},
    {"kocici", Cobbles, .9f}, {"macskako", Cobbles, .95f}, {"pave", Cobbles, .5f}, {"paves", Cobbles, .8f}, {"sanpietrini", Cobbles, .95f}, {"paralelepipedo", Cobbles, .95f}, {"kassei", Cobbles, .9f},
    // --- slabs of a pavement
    {"gehweg", Slabs, .5f}, {"gehsteig", Slabs, .5f}, {"burgersteig", Slabs, .5f}, {"trottoir", Slabs, .5f}, {"fusweg", Slabs, .45f}, {"gehwegplatte", Slabs, .95f}, {"gehwegplatten", Slabs, .95f},
    {"platten", Slabs, .6f}, {"betonplatten", Slabs, .9f}, {"betonplatte", Slabs, .85f}, {"verbundpflaster", Slabs, .95f}, {"verbundstein", Slabs, .95f}, {"betonpflaster", Slabs, .9f}, {"knochenstein", Slabs, .95f},
    {"gehwegpflaster", Slabs, .9f}, {"sidewalk", Slabs, .5f}, {"pavement", Slabs, .5f}, {"paving", Slabs, .85f}, {"paver", Slabs, .9f}, {"flagstone", Slabs, .9f}, {"slab", Slabs, .85f},
    {"vereda", Slabs, .55f}, {"acera", Slabs, .5f}, {"baldosa", Slabs, .9f}, {"losa", Slabs, .85f}, {"adocreto", Slabs, .95f}, {"chodnik", Slabs, .5f}, {"plyty", Slabs, .85f}, {"plytychodnik", Slabs, .9f},
    {"trylinka", Slabs, .95f}, {"trotuar", Slabs, .5f}, {"bahnsteig", Slabs, .5f}, {"stoep", Slabs, .5f}, {"marciapiede", Slabs, .5f}, {"calcada", Slabs, .5f},
    // --- brick
    {"brick", Brick, .9f}, {"ziegel", Brick, .7f}, {"ziegelwand", Brick, .95f}, {"ziegelmauer", Brick, .95f}, {"backstein", Brick, .95f}, {"klinker", Brick, .95f}, {"ladrillo", Brick, .95f}, {"cegla", Brick, .95f},
    {"cegly", Brick, .9f}, {"cihl", Brick, .9f}, {"tegla", Brick, .9f}, {"tijolo", Brick, .95f}, {"mattoni", Brick, .95f}, {"brique", Brick, .95f}, {"baksteen", Brick, .95f},
    // --- roofs
    {"dachziegel", RoofTiles, .97f}, {"dachpfanne", RoofTiles, .97f}, {"ziegeldach", RoofTiles, .97f}, {"biberschwanz", RoofTiles, .97f}, {"rooftile", RoofTiles, .97f}, {"roofing", RoofTiles, .6f}, {"shingle", RoofTiles, .8f},
    {"=dach", RoofTiles, .5f}, {"=roof", RoofTiles, .5f}, {"=techo", RoofTiles, .5f}, {"tejado", RoofTiles, .7f}, {"=teja", RoofTiles, .9f}, {"=tejas", RoofTiles, .95f}, {"dachowk", RoofTiles, .97f}, {"strecha", RoofTiles, .5f},
    {"stresnitaska", RoofTiles, .97f}, {"taska", RoofTiles, .8f}, {"tasky", RoofTiles, .8f}, {"pannendach", RoofTiles, .97f}, {"toiture", RoofTiles, .5f},
    // --- loose ground
    {"schotter", Gravel, .9f}, {"gravel", Gravel, .95f}, {"=kies", Gravel, .9f}, {"kiesweg", Gravel, .95f}, {"splitt", Gravel, .9f}, {"ripio", Gravel, .95f}, {"grava", Gravel, .95f}, {"ballast", Gravel, .95f}, {"gleisbett", Gravel, .95f},
    {"gleisschotter", Gravel, .97f}, {"zwir", Gravel, .9f}, {"tluczen", Gravel, .95f}, {"sterk", Gravel, .8f}, {"balasto", Gravel, .9f}, {"gravier", Gravel, .95f}, {"grind", Gravel, .6f}, {"kavics", Gravel, .9f}, {"pebble", Gravel, .85f},
    {"erde", Earth, .7f}, {"acker", Earth, .85f}, {"feldweg", Earth, .85f}, {"waldweg", Earth, .85f}, {"waldboden", Earth, .9f}, {"matsch", Earth, .9f}, {"schlamm", Earth, .9f}, {"dirt", Earth, .85f}, {"=mud", Earth, .9f}, {"=soil", Earth, .9f},
    {"tierra", Earth, .9f}, {"barro", Earth, .85f}, {"ziemia", Earth, .9f}, {"bloto", Earth, .9f}, {"hlina", Earth, .9f}, {"rindenmulch", Earth, .9f},
    {"=gras", Grass, .9f}, {"=grass", Grass, .9f}, {"gras", Grass, .6f}, {"wiese", Grass, .9f}, {"rasen", Grass, .9f}, {"lawn", Grass, .9f}, {"meadow", Grass, .9f}, {"cesped", Grass, .95f}, {"pasto", Grass, .85f}, {"hierba", Grass, .9f},
    {"trawa", Grass, .95f}, {"trawnik", Grass, .95f}, {"trava", Grass, .9f}, {"travnik", Grass, .95f}, {"grama", Grass, .7f}, {"herbe", Grass, .85f},
    {"=sand", Sand, .9f}, {"sandweg", Sand, .9f}, {"=arena", Sand, .8f}, {"piasek", Sand, .95f}, {"pisek", Sand, .9f}, {"strand", Sand, .6f},
    {"schnee", Snow, .95f}, {"snow", Snow, .95f}, {"nieve", Snow, .95f}, {"snieg", Snow, .95f}, {"snih", Snow, .95f}, {"snehu", Snow, .9f},
    // --- streets, and what only says "a street"
    {"asphalt", Asphalt, .9f}, {"=asph", Asphalt, .85f}, {"asfalt", Asphalt, .9f}, {"tarmac", Asphalt, .9f}, {"bitumen", Asphalt, .9f}, {"teerdecke", Asphalt, .9f}, {"fahrbahn", Asphalt, .5f}, {"strase", Asphalt, .4f}, {"strasen", Asphalt, .4f}, {"road", Asphalt, .4f}, {"street", Asphalt, .4f},
    {"=str", Asphalt, .35f}, {"calle", Asphalt, .4f}, {"calzada", Asphalt, .45f}, {"ulica", Asphalt, .4f}, {"jezdni", Asphalt, .45f}, {"droga", Asphalt, .4f}, {"vozovka", Asphalt, .45f}, {"silnice", Asphalt, .45f}, {"radweg", Asphalt, .45f}, {"parkplatz", Asphalt, .4f}, {"autobahn", Asphalt, .5f}, {"busspur", Asphalt, .45f},
    {"beton", Concrete, .85f}, {"concrete", Concrete, .9f}, {"hormigon", Concrete, .9f}, {"cemento", Concrete, .85f}, {"cement", Concrete, .8f}, {"waschbeton", Concrete, .9f},
    // --- kerbs
    {"bordstein", Kerb, .95f}, {"randstein", Kerb, .95f}, {"bordkante", Kerb, .95f}, {"=bord", Kerb, .7f}, {"hochbord", Kerb, .9f}, {"kerb", Kerb, .9f}, {"curb", Kerb, .9f}, {"cordon", Kerb, .85f}, {"bordillo", Kerb, .95f}, {"krawznik", Kerb, .95f}, {"kraweznik", Kerb, .95f}, {"obrubnik", Kerb, .95f}, {"trottoirband", Kerb, .9f},
    // --- other walls and floors
    {"putz", Plaster, .8f}, {"rauputz", Plaster, .9f}, {"plaster", Plaster, .85f}, {"stucco", Plaster, .9f}, {"revoque", Plaster, .9f}, {"tynk", Plaster, .9f}, {"omitka", Plaster, .9f}, {"fasade", Plaster, .3f}, {"facade", Plaster, .3f}, {"fachada", Plaster, .3f}, {"=wand", Plaster, .3f}, {"=wall", Plaster, .3f}, {"pared", Plaster, .3f}, {"sciana", Plaster, .3f}, {"=haus", Plaster, .25f}, {"house", Plaster, .25f}, {"elewacj", Plaster, .3f},
    {"naturstein", Stone, .9f}, {"bruchstein", Stone, .95f}, {"sandstein", Stone, .85f}, {"=stein", Stone, .6f}, {"=steine", Stone, .65f}, {"steinmauer", Stone, .9f}, {"stonewall", Stone, .9f}, {"=stone", Stone, .7f}, {"=stones", Stone, .7f}, {"piedra", Stone, .85f}, {"kamien", Stone, .85f}, {"kamen", Stone, .8f}, {"mauer", Stone, .45f}, {"=muro", Stone, .4f}, {"granit", Stone, .7f}, {"felsen", Stone, .8f}, {"=rock", Stone, .8f},
    {"fliese", Tiles, .9f}, {"fliesen", Tiles, .9f}, {"kachel", Tiles, .9f}, {"=tile", Tiles, .7f}, {"=tiles", Tiles, .8f}, {"azulejo", Tiles, .9f}, {"mosaic", Tiles, .8f}, {"mosaik", Tiles, .8f}, {"kafel", Tiles, .9f}, {"obklad", Tiles, .8f},
    {"holz", Wood, .85f}, {"wood", Wood, .85f}, {"madera", Wood, .9f}, {"drewno", Wood, .95f}, {"drewnian", Wood, .9f}, {"drevo", Wood, .95f}, {"dreven", Wood, .9f}, {"planken", Wood, .9f}, {"plank", Wood, .85f}, {"bretter", Wood, .9f}, {"timber", Wood, .9f}, {"deski", Wood, .9f}, {"tablones", Wood, .9f}, {"parkett", Wood, .8f},
    {"metal", Metal, .8f}, {"stahl", Metal, .85f}, {"steel", Metal, .85f}, {"blech", Metal, .9f}, {"chapa", Metal, .85f}, {"eisen", Metal, .7f}, {"schiene", Metal, .8f}, {"=rail", Metal, .7f}, {"=rails", Metal, .8f}, {"=riel", Metal, .8f}, {"rieles", Metal, .8f}, {"=alu", Metal, .7f}, {"blacha", Metal, .9f}, {"plech", Metal, .9f}, {"=zaun", Metal, .4f}, {"gelander", Metal, .6f}, {"riffelblech", Metal, .95f}, {"chrom", Metal, .7f},
    {"gully", Grate, .95f}, {"gullydeckel", Grate, .97f}, {"kanaldeckel", Grate, .97f}, {"=kanal", Grate, .5f}, {"schachtdeckel", Grate, .97f}, {"gitterrost", Grate, .95f}, {"manhole", Grate, .97f}, {"=grate", Grate, .9f}, {"=drain", Grate, .8f}, {"alcantarilla", Grate, .9f}, {"rejilla", Grate, .9f}, {"sumidero", Grate, .9f}, {"studzienka", Grate, .95f}, {"=wlaz", Grate, .85f}, {"kanalizacj", Grate, .8f}, {"=poklop", Grate, .9f}, {"kanalova", Grate, .8f},
    // --- never
    {"glas", Glass, .8f}, {"glass", Glass, .9f}, {"scheibe", Glass, .85f}, {"fensterglas", Glass, .95f}, {"vidrio", Glass, .95f}, {"szyba", Glass, .95f}, {"szklo", Glass, .9f}, {"=sklo", Glass, .9f}, {"spiegel", Glass, .7f}, {"=mirror", Glass, .7f},
    {"schild", Sign, .9f}, {"=sign", Sign, .9f}, {"=signs", Sign, .9f}, {"verkehrszeichen", Sign, .97f}, {"vkz", Sign, .9f}, {"wegweiser", Sign, .95f}, {"plakat", Sign, .9f}, {"werbung", Sign, .9f}, {"reklam", Sign, .9f}, {"litfas", Sign, .8f}, {"cartel", Sign, .9f}, {"publicidad", Sign, .9f}, {"senal", Sign, .85f}, {"znak", Sign, .9f}, {"znacka", Sign, .9f}, {"tablica", Sign, .85f}, {"tabulka", Sign, .9f}, {"poster", Sign, .9f}, {"billboard", Sign, .9f}, {"logo", Sign, .9f}, {"fahrplan", Sign, .95f}, {"rozklad", Sign, .9f}, {"haltestellenschild", Sign, .97f}, {"schrift", Sign, .85f}, {"=text", Sign, .7f}, {"display", Sign, .7f}, {"graffiti", Sign, .9f},
    {"markierung", Marking, .95f}, {"strasenmarkierung", Marking, .97f}, {"fahrbahnmarkierung", Marking, .97f}, {"marking", Marking, .95f}, {"roadmarking", Marking, .97f}, {"zebra", Marking, .9f}, {"haltelinie", Marking, .95f}, {"=linie", Marking, .7f}, {"=linien", Marking, .8f}, {"senda", Marking, .7f}, {"pasy", Marking, .5f}, {"oznakowanie", Marking, .9f}, {"prechod", Marking, .7f}, {"=pfeil", Marking, .85f}, {"=pfeile", Marking, .85f}, {"=arrow", Marking, .8f}, {"demarcacion", Marking, .95f},
    {"baum", Foliage, .9f}, {"=tree", Foliage, .9f}, {"trees", Foliage, .9f}, {"arbol", Foliage, .9f}, {"arboles", Foliage, .9f}, {"drzewo", Foliage, .95f}, {"drzewa", Foliage, .95f}, {"strom", Foliage, .5f}, {"stromy", Foliage, .9f}, {"busch", Foliage, .85f}, {"=bush", Foliage, .9f}, {"hecke", Foliage, .85f}, {"hedge", Foliage, .9f}, {"strauch", Foliage, .9f}, {"laub", Foliage, .8f}, {"=leaf", Foliage, .9f}, {"leaves", Foliage, .9f}, {"foliage", Foliage, .95f}, {"krzak", Foliage, .95f}, {"krzew", Foliage, .95f}, {"=blatt", Foliage, .8f}, {"blatter", Foliage, .85f}, {"blume", Foliage, .9f}, {"flower", Foliage, .9f}, {"pflanze", Foliage, .9f}, {"arbusto", Foliage, .95f}, {"=seto", Foliage, .85f}, {"efeu", Foliage, .8f},
    {"=mensch", People, .9f}, {"menschen", People, .9f}, {"=human", People, .9f}, {"humans", People, .9f}, {"person", People, .8f}, {"people", People, .9f}, {"passagier", People, .9f}, {"ludzie", People, .9f}, {"=face", People, .7f}, {"gesicht", People, .9f}, {"=gente", People, .9f},
    {"fahrzeug", Vehicle, .8f}, {"=auto", Vehicle, .7f}, {"=autos", Vehicle, .8f}, {"=car", Vehicle, .8f}, {"=cars", Vehicle, .8f}, {"=pkw", Vehicle, .9f}, {"=lkw", Vehicle, .9f}, {"vehicle", Vehicle, .8f}, {"karosserie", Vehicle, .95f}, {"repaint", Vehicle, .9f}, {"lackierung", Vehicle, .9f}, {"samochod", Vehicle, .9f}, {"vozidl", Vehicle, .9f},
};

// Small letters without accents; what is no letter, and where a capital follows a small one, parts two words.
std::vector<std::string> fold(std::string_view s) {
    std::vector<std::string> out(1);
    const auto add = [&](char c) {
        std::string& w = out.back();
        // (ae oe ue ss -> a o u s: the two ways to write a German name are one)
        if (c == 'e' && !w.empty() && (w.back() == 'a' || w.back() == 'o' || w.back() == 'u')) return;
        if (c == 's' && !w.empty() && w.back() == 's') return;
        w += c;
    };
    bool small = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            const bool up = c >= 'A' && c <= 'Z', low = c >= 'a' && c <= 'z';
            if ((!up && !low) || (up && small)) {
                if (!out.back().empty()) out.emplace_back();
            }
            if (up || low) add(static_cast<char>(up ? c + 32 : c));
            small = low;
            continue;
        }
        std::uint32_t u = c & 0x1Fu;
        int more = 1;
        if (c >= 0xF0) u = c & 7u, more = 3;
        else if (c >= 0xE0) u = c & 15u, more = 2;
        while (more-- > 0 && i + 1 < s.size()) u = (u << 6) | (static_cast<unsigned char>(s[++i]) & 0x3Fu);
        static constexpr struct { std::uint32_t from, to; char c; } kPlain[] = {
            {0xC0, 0xC6, 'a'}, {0xC7, 0xC7, 'c'}, {0xC8, 0xCB, 'e'}, {0xCC, 0xCF, 'i'}, {0xD1, 0xD1, 'n'}, {0xD2, 0xD8, 'o'}, {0xD9, 0xDC, 'u'}, {0xDD, 0xDD, 'y'}, {0xDF, 0xDF, 's'},
            {0xE0, 0xE6, 'a'}, {0xE7, 0xE7, 'c'}, {0xE8, 0xEB, 'e'}, {0xEC, 0xEF, 'i'}, {0xF1, 0xF1, 'n'}, {0xF2, 0xF8, 'o'}, {0xF9, 0xFC, 'u'}, {0xFD, 0xFF, 'y'}, {0x100, 0x105, 'a'}, {0x106, 0x10D, 'c'},
            {0x10E, 0x111, 'd'}, {0x112, 0x11B, 'e'}, {0x139, 0x142, 'l'}, {0x143, 0x148, 'n'}, {0x14C, 0x153, 'o'}, {0x154, 0x159, 'r'}, {0x15A, 0x161, 's'}, {0x162, 0x165, 't'}, {0x168, 0x173, 'u'}, {0x179, 0x17E, 'z'}};
        for (const auto& p : kPlain)
            if (u >= p.from && u <= p.to) {
                out.back() += p.c; // (an accented one is never the second half of "ae")
                small = true;
                break;
            }
    }
    if (out.back().empty() && out.size() > 1) out.pop_back();
    return out;
}

const std::vector<std::string>& folded_words() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> v;
        v.reserve(std::size(kWords));
        for (const Word& w : kWords) v.push_back(fold(w.text[0] == '=' ? w.text + 1 : w.text).back());
        return v;
    }();
    return all;
}

struct Said {
    Kind kind = Unknown;
    float sure = 0.f;
};
Said read_name(std::string_view text) {
    const auto& words = folded_words();
    std::size_t best = 0;
    Said out;
    for (const std::string& t : fold(text))
        for (std::size_t i = 0; i < words.size(); ++i) {
            const std::string& w = words[i];
            const bool whole = kWords[i].text[0] == '=' || w.size() <= 3;
            if (whole ? t != w : t.find(w) == std::string::npos) continue;
            // (a word that means something beats a longer one that only names a place)
            const std::size_t weight = w.size() * (kWords[i].sure >= 0.6f ? 4u : 1u) + (t == w ? 3u : 0u);
            if (weight > best) best = weight, out = {kWords[i].kind, kWords[i].sure};
        }
    return out;
}

bool never(Kind k) { return k >= Glass && k < Count; }

float ramp(float a, float b, float v) {
    const float t = std::clamp((v - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// How regularly a line of numbers comes back, 0..1
float repeats(const std::vector<float>& a) {
    const int n = static_cast<int>(a.size());
    float mean = 0.f, var = 0.f;
    for (const float v : a) mean += v;
    mean /= static_cast<float>(n);
    for (const float v : a) var += (v - mean) * (v - mean);
    if (var < 1e-6f * static_cast<float>(n)) return 0.f;
    float best = 0.f, was = 1.f, now = 1.f;
    for (int k = 1; k < n / 2; ++k) {
        float c = 0.f;
        for (int i = 0; i + k < n; ++i) c += (a[i] - mean) * (a[i + k] - mean);
        c = c / var * static_cast<float>(n) / static_cast<float>(n - k);
        if (k > 4 && now > was && now >= c) best = std::max(best, now);
        was = now;
        now = c;
    }
    return best;
}

Said read_look(const Look& l, Use use) {
    if (!l.valid) return {};
    if (l.holes > 0.05f && l.holes < 0.97f && use.cutout) return l.green > 0.02f ? Said{Foliage, .8f} : Said{Sign, .6f};
    if (l.ink > 0.012f && l.flat > 0.72f) return {Sign, .55f + .4f * ramp(0.72f, 0.92f, l.flat)};
    const float courses = std::max(l.rows, l.cols);
    if (courses > 0.5f) {
        const float s = 0.45f + 0.4f * ramp(0.5f, 0.8f, courses);
        if (l.red > 0.05f) return {Brick, s};
        return l.rows > 0.45f && l.cols > 0.45f ? Said{use.windows ? Tiles : Slabs, s} : Said{use.windows ? Brick : Slabs, s * 0.8f};
    }
    if (l.net > 0.5f && l.green < 0.03f) return {Cobbles, 0.45f + 0.4f * l.net};
    if (l.green > 0.045f) return {Grass, 0.45f + 2.f * std::min(l.green, 0.15f)};
    if (l.light > 0.82f && l.contrast < 0.06f) return {use.windows ? Plaster : Snow, .3f};
    if (std::abs(l.red) < 0.03f && l.contrast < 0.10f && l.light > 0.12f && l.light < 0.6f) return {use.windows ? Plaster : Asphalt, .4f};
    return {};
}

} // namespace

const char* name_of(Kind k) {
    static constexpr const char* const names[] = {"unknown", "asphalt", "concrete", "slabs", "cobbles", "brick", "roof tiles", "gravel", "earth", "grass", "sand", "snow", "wood", "metal", "grate", "kerb",
                                                  "plaster", "stone", "tiles", "glass", "sign", "marking", "foliage", "people", "vehicle"};
    static_assert(std::size(names) == static_cast<std::size_t>(Count));
    return k < Count ? names[static_cast<std::size_t>(k)] : "unknown";
}

Look look_at(const std::uint8_t* px, int w, int h) {
    Look out;
    if (!px || w < 16 || h < 16) return out;
    // the structure on a grid of at most 192 cells, each the mean of what it covers
    const float k = std::min(1.f, 192.f / static_cast<float>(std::max(w, h)));
    const int gw = std::max(16, static_cast<int>(static_cast<float>(w) * k)), gh = std::max(16, static_cast<int>(static_cast<float>(h) * k));
    const auto cells = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
    std::vector<float> L(cells);
    double red = 0.0, green = 0.0, sum = 0.0, sum2 = 0.0;
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x) {
            const int x0 = x * w / gw, x1 = std::max(x0 + 1, (x + 1) * w / gw), y0 = y * h / gh, y1 = std::max(y0 + 1, (y + 1) * h / gh);
            const int sx = std::max(1, (x1 - x0) / 4), sy = std::max(1, (y1 - y0) / 4);
            float c[3] = {0.f, 0.f, 0.f};
            int n = 0;
            for (int j = y0; j < y1; j += sy)
                for (int i = x0; i < x1; i += sx, ++n)
                    for (int q = 0; q < 3; ++q) c[q] += px[(static_cast<std::size_t>(j) * static_cast<std::size_t>(w) + static_cast<std::size_t>(i)) * 4u + static_cast<std::size_t>(q)];
            for (float& v : c) v /= 255.f * static_cast<float>(n);
            const float l = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2];
            L[static_cast<std::size_t>(y * gw + x)] = l;
            sum += l;
            sum2 += l * l;
            red += c[0] - 0.5f * (c[1] + c[2]);
            green += c[1] - std::max(c[0], c[2]);
        }
    const auto total = static_cast<double>(cells);
    out.light = static_cast<float>(sum / total);
    out.contrast = static_cast<float>(std::sqrt(std::max(0.0, sum2 / total - (sum / total) * (sum / total))));
    out.red = static_cast<float>(red / total);
    out.green = static_cast<float>(green / total);

    // texel by texel, in a piece of the middle: grain, flat colour, hard edges, holes
    {
        const int n = 256, x0 = std::max(0, (w - n) / 2), y0 = std::max(0, (h - n) / 2), x1 = std::min(w, x0 + n) - 1, y1 = std::min(h, y0 + n) - 1;
        const auto at = [&](int x, int y, int q) { return static_cast<int>(px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u + static_cast<std::size_t>(q)]); };
        const auto step = [&](int x, int y, int i, int j) { return std::max({std::abs(at(x, y, 0) - at(i, j, 0)), std::abs(at(x, y, 1) - at(i, j, 1)), std::abs(at(x, y, 2) - at(i, j, 2))}); };
        long flat = 0, ink = 0, change = 0, all = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x, ++all) {
                const int d = std::max(step(x, y, x + 1, y), step(x, y, x, y + 1));
                change += d;
                flat += d <= 2 ? 1 : 0;
                // (an edge with an even colour on both sides of it, two texels off)
                if (d > 60 && x > x0 + 3 && y > y0 + 3 && x + 4 < x1 && y + 4 < y1) {
                    const bool lying = step(x, y, x + 1, y) >= step(x, y, x, y + 1);
                    ink += (lying ? step(x - 2, y, x - 3, y) <= 4 && step(x + 3, y, x + 4, y) <= 4 : step(x, y - 2, x, y - 3) <= 4 && step(x, y + 3, x, y + 4) <= 4) ? 1 : 0;
                }
            }
        out.grain = static_cast<float>(change) / (255.f * static_cast<float>(std::max(1L, all)));
        out.flat = static_cast<float>(flat) / static_cast<float>(std::max(1L, all));
        out.ink = static_cast<float>(ink) / static_cast<float>(std::max(1L, all));
        long gone = 0, seen = 0, half = 0;
        const int sx = std::max(1, w / 128), sy = std::max(1, h / 128);
        for (int y = 0; y < h; y += sy)
            for (int x = 0; x < w; x += sx, ++seen) {
                const int a = at(x, y, 3);
                gone += a < 24 ? 1 : 0;
                half += a >= 24 && a <= 230 ? 1 : 0;
            }
        // (an alpha of many middle values is how much it mirrors, no holes)
        out.holes = half * 3 < seen ? static_cast<float>(gone) / static_cast<float>(seen) : 0.f;
    }

    // dark lines: what a closing over two cells fills
    const auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    const auto pass = [&](const std::vector<float>& in, bool lying, bool most) {
        std::vector<float> o(in.size());
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x) {
                float v = in[static_cast<std::size_t>(y * gw + x)];
                for (int e = -2; e <= 2; ++e) {
                    const float q = in[static_cast<std::size_t>(lying ? y * gw + wrap(x + e, gw) : wrap(y + e, gh) * gw + x)];
                    v = most ? std::max(v, q) : std::min(v, q);
                }
                o[static_cast<std::size_t>(y * gw + x)] = v;
            }
        return o;
    };
    std::vector<float> dark = pass(pass(pass(pass(L, true, true), false, true), true, false), false, false);
    std::vector<float> pale = pass(pass(pass(pass(L, true, false), false, false), true, true), false, true); // (light mortar)
    double mean = 0.0, mean_pale = 0.0;
    for (std::size_t i = 0; i < cells; ++i) {
        dark[i] = std::min(dark[i] - L[i], 0.3f);
        pale[i] = std::min(L[i] - pale[i], 0.3f);
        mean += dark[i];
        mean_pale += pale[i];
    }
    mean /= total;
    mean_pale /= total;
    // courses: the lines along each axis come back evenly, and each goes on a good way
    const auto courses = [&](const std::vector<float>& line, double usual, bool lying) {
        const int n = lying ? gh : gw, m = lying ? gw : gh;
        std::vector<float> sums(static_cast<std::size_t>(n)), share(sums);
        for (int i = 0; i < n; ++i)
            for (int t = 0; t < m; ++t) {
                const float v = line[static_cast<std::size_t>(lying ? i * gw + t : t * gw + i)];
                sums[static_cast<std::size_t>(i)] += v;
                share[static_cast<std::size_t>(i)] += v > std::max(0.02f, static_cast<float>(usual)) ? 1.f / static_cast<float>(m) : 0.f;
            }
        std::vector<float> s = share;
        std::sort(s.begin(), s.end());
        return repeats(sums) * ramp(0.6f, 0.85f, s[s.size() * 97u / 100u]);
    };
    out.rows = std::max(courses(dark, mean, true), 0.95f * courses(pale, mean_pale, true));
    out.cols = std::max(courses(dark, mean, false), 0.95f * courses(pale, mean_pale, false));
    // a net of them everywhere: about as dense in each of sixteen pieces, dark, and not as fine as grain
    {
        std::array<float, 16> fill{};
        std::array<int, 16> count{};
        int runs = 0, on = 0;
        float deep = 0.f;
        const float over = std::max(0.05f, static_cast<float>(mean) * 1.4f);
        for (int y = 0; y < gh; ++y) {
            bool was = false;
            for (int x = 0; x < gw; ++x) {
                const float v = dark[static_cast<std::size_t>(y * gw + x)];
                const auto c = static_cast<std::size_t>((y * 4 / gh) * 4 + x * 4 / gw);
                const bool o = v > over;
                fill[c] += o ? 1.f : 0.f;
                ++count[c];
                if (o) ++on, deep += v;
                runs += o && !was ? 1 : 0;
                was = o;
            }
        }
        for (std::size_t c = 0; c < 16; ++c) fill[c] /= static_cast<float>(std::max(1, count[c]));
        std::sort(fill.begin(), fill.end());
        const float mid = fill[8], size = static_cast<float>(cells) / static_cast<float>(std::max(1, runs));
        deep /= static_cast<float>(std::max(1, on));
        // (gaps between stones hang together all over the picture; the dark sides of gravel are islands)
        std::vector<std::uint8_t> seen(cells, 0);
        std::vector<std::size_t> one;
        std::size_t most = 0;
        for (std::size_t i0 = 0; i0 < cells; ++i0) {
            if (seen[i0] || dark[i0] <= over) continue;
            one.assign(1, i0);
            seen[i0] = 1;
            for (std::size_t q = 0; q < one.size(); ++q) {
                const int x = static_cast<int>(one[q]) % gw, y = static_cast<int>(one[q]) / gw;
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i) {
                        const auto o = static_cast<std::size_t>(wrap(y + j, gh) * gw + wrap(x + i, gw));
                        if (!seen[o] && dark[o] > over) seen[o] = 1, one.push_back(o);
                    }
            }
            most = std::max(most, one.size());
        }
        const float hangs = static_cast<float>(most) / static_cast<float>(std::max(1, on));
        out.net = ramp(0.35f, 0.6f, hangs) * ramp(0.11f, 0.18f, deep) * ramp(0.08f, 0.14f, mid) * ramp(0.35f, 0.6f, fill[1] / std::max(mid, 1e-3f)) * ramp(6.f, 9.f, size) * (1.f - ramp(0.5f, 0.7f, std::max(out.rows, out.cols)));
    }
    out.valid = true;
    return out;
}

Verdict classify(std::string_view path, const Look* look, Use use) {
    // the file's own name, then its folders from the nearest one out; what lies under Vehicles or Humans is that
    Said said;
    std::size_t end = path.find_last_of("/\\");
    std::string_view file = end == std::string_view::npos ? path : path.substr(end + 1);
    if (const auto dot = file.rfind('.'); dot != std::string_view::npos && dot > 0) file = file.substr(0, dot);
    said = read_name(file);
    bool first = true;
    while (end != std::string_view::npos) {
        const std::size_t begin = path.find_last_of("/\\", end == 0 ? 0 : end - 1);
        const std::string_view dir = path.substr(begin == std::string_view::npos || begin >= end ? 0 : begin + 1, end - (begin == std::string_view::npos || begin >= end ? 0 : begin + 1));
        const auto words = fold(dir);
        const std::string& w = words.front();
        if (words.size() == 1 && (w == "vehicles" || w == "humans")) {
            said = {w == "humans" ? People : Vehicle, .95f};
            break;
        }
        if (words.size() == 1 && (w == "sceneryobjects" || w == "splines" || w == "maps")) break;
        if (first || said.kind == Unknown) { // (a folder says less than the name: a wood has more in it than wood)
            const Said d = read_name(dir);
            if (d.sure * 0.55f > said.sure) said = {d.kind, d.sure * 0.55f};
        }
        if (w != "texture") first = false;
        if (begin == std::string_view::npos || begin >= end) break;
        end = begin;
    }
    // the picture: it decides where the name only leans, and may shake a name that claims what is not to be seen
    if (look && look->valid) {
        const Said seen = read_look(*look, use);
        if (seen.kind == said.kind) said.sure = 1.f - (1.f - said.sure) * (1.f - seen.sure);
        else if (seen.sure > said.sure) said = seen;
        else if (seen.kind != Unknown) said.sure *= 1.f - 0.3f * seen.sure;
    }
    // (a house wall with lit windows is a wall, whatever else its file is called after)
    if (use.windows && never(said.kind) && said.kind != Vehicle && !(look && look->valid && look->flat > 0.8f)) said = {Plaster, .3f};

    Verdict v;
    v.kind = said.kind;
    v.sure = said.sure;
    const auto depth = [&](float joint, float uneven, float grain, float deepest) { v.joint = joint, v.uneven = uneven, v.grain = grain, v.deepest = deepest; };
    switch (said.kind) {
    case Cobbles: depth(.024f, .009f, .002f, .028f); break;
    case Stone: depth(.018f, .008f, .003f, .024f); break;
    case Brick: depth(.011f, .003f, .001f, .012f); break;
    case RoofTiles: depth(.008f, .003f, .001f, .050f), v.step = .040f; break;
    case Slabs: depth(.008f, .0025f, .001f, .010f); break;
    case Kerb: depth(.008f, .002f, .0015f, .010f); break;
    case Tiles: depth(.004f, .001f, 0.f, .005f); break;
    case Wood: depth(.008f, .002f, .0015f, .010f); break;
    case Gravel: depth(0.f, 0.f, .022f, .024f), v.joints = false; break;
    case Earth: depth(0.f, 0.f, .018f, .020f), v.joints = false; break;
    // (these cover half the picture and have nothing to dig for: flat, and so cheaper than before)
    case Grass: depth(0.f, 0.f, 0.f, .016f), v.joints = false; break;
    case Sand: depth(0.f, 0.f, 0.f, .008f), v.joints = false; break;
    case Snow: depth(0.f, 0.f, 0.f, .008f), v.joints = false; break;
    case Grate: depth(.014f, 0.f, .006f, .016f); break;
    case Metal: depth(.003f, 0.f, 0.f, .004f); break;
    case Asphalt: depth(0.f, 0.f, 0.f, .004f), v.joints = false; break;
    case Concrete: depth(.005f, 0.f, .001f, .005f); break;
    case Plaster: depth(0.f, 0.f, .0015f, .006f); break; // (its lines may be panels: as the picture says)
    case Unknown: break;
    default: v.relief = false; break;
    }
    // little faith, little depth: a guess does not dig as deep as a name
    if (v.relief && v.kind != Unknown && v.sure < 0.6f) {
        const float k = 0.5f + 0.5f * v.sure / 0.6f;
        v.joint *= k, v.uneven *= k, v.grain *= k, v.step *= v.sure < 0.5f ? 0.f : k;
    }
    return v;
}

int tyre_surface(const Verdict& v) {
    switch (v.kind) {
    case Asphalt: case Marking: return 0;
    case Concrete: return 1;
    case Cobbles: case Stone: return 2;
    case Earth: case Sand: return 3;
    case Grass: return 4;
    case Gravel: return 5;
    case Snow: return 6;
    case Metal: return 8;
    case Wood: return 9;
    case Slabs: case Tiles: case Kerb: case Brick: return 10;
    case Grate: return 11;
    default: return -1;
    }
}

} // namespace omsi::surface
