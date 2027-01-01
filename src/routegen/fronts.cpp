#include "routegen/fronts.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "routegen/house_shapes.hpp"
#include "routegen/look_rules.hpp"
#include "routegen/omsi_textures.hpp"
#include "routegen/shop_fronts.hpp"
#include "routegen/tall_fronts.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
// what a front is for: a house, a shop, a factory; one upper storey of those; of a block of flats its ground floor, a
// storey, two storeys; a whole block of offices; a window alone, for the walls towards the yard; and in the looks' sheets
// (city_look.hpp) a whole block of flats, a bare wall
enum class Role : unsigned char { House, Shop, Works, Upper, Entrance, Storey, Storeys, Offices, Rear, Block, Bare };
enum Blank { kGrey, kBrick, kWhite, kSheet, kMembrane, kTerrace, kScreed, kTank, kZinc };
struct Front {
    int sheet;
    int at[4]; // left, top, width, height (texels)
    float w, h;
    Role role;
    bool text;
    int photo;
    unsigned char wall[3];
    int storeys = 0;                 // (the looks' only: a whole front that can be taken apart)
    float g0 = -1, g1 = -1;          // its garage gate, metres from its left
    float d0 = -1, d1 = -1;          // its door
    float b0 = -1, b1 = -1;          // a bay window
    bool plain = false;              // (its wall's colour is not known)
};
#include "routegen/fronts_table.inc.cpp"
constexpr double kSide[kSheets] = {4096, 2048, 4096, 4096, 4096, 4096};
const char* const kDay[kSheets] = {"barrio_v4a.dds", "barrio_v4b.dds", "barrio_v4c.dds", "barrio_v4d.dds", "barrio_v4e.dds", "barrio_v4f.dds"};
constexpr const char* kCredits = "barrio_autores.txt";

// The fronts of a look and the sheets they are on. Buenos Aires' own (assets/barrio) have storeys, doors and windows apart.
struct Set {
    std::vector<Front> f;
    std::vector<std::string> file, picture; // by sheet: its texture on a map, the picture it is made from
    std::vector<double> side, tall;         // and its width and height, texels
    std::vector<int> bare;                  // of f: walls towards the neighbours
    std::string walls;                      // those bare walls again, in a texture of their own that repeats (wall_strip)
    bool barrio = false;
};
// A blind wall made of pieces of a sheet took two triangles for every 4 x 3.2 m: half of all a dense block had. In a texture
// of their own the bare walls go on to both sides without end, each beside its mirror image, and up for so many storeys
// (an even number: every other row begins with the mirrored one).
constexpr int kWallW = 512, kWallRow = 256, kWallRows = 16;
int rows_of(const Set& s) { return (std::max)(2, kWallRows / static_cast<int>((std::max)(std::size_t{1}, s.bare.size())) & ~1); }
int walls_shown(const Set& s) { return (std::min)(static_cast<int>(s.bare.size()), kWallRows / rows_of(s)); }

fs::path pictures();
std::pair<int, int> jpeg_size(const fs::path& f);

double chance(unsigned seed, unsigned salt) { // 0..1
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | salt) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}
std::size_t pick(unsigned seed, unsigned salt, std::size_t n) { return (std::min)(static_cast<std::size_t>(chance(seed, salt) * static_cast<double>(n)), n - 1); }

// By look (all_looks()); empty where this copy of the program has none of its pictures.
const Set& set_of(int look) {
    static std::once_flag once;
    static std::vector<Set> all;
    std::call_once(once, [] {
        const auto& looks = all_looks();
        all.resize(looks.size());
        for (std::size_t i = 0; i < looks.size(); ++i) {
            Set& s = all[i];
            if (looks[i].id == "ba") {
                if (pictures().empty()) continue;
                s.barrio = true;
                s.f.assign(std::begin(kFronts), std::end(kFronts));
                s.file.assign(std::begin(kDay), std::end(kDay));
                s.side.assign(std::begin(kSide), std::end(kSide)), s.tall = s.side;
                continue;
            }
            const fs::path dir = pictures_dir(looks[i]);
            int n = 0;
            static constexpr Role kRole[] = {Role::House, Role::Shop, Role::Block, Role::Works, Role::Bare};
            const auto add = [&](const LookFront& q, int sheet) {
                Front f{sheet, {q.x, q.y, q.w, q.h}, q.width_m, q.height_m, kRole[q.kind], q.text, (q.from < 0 ? static_cast<int>(i + 1) : q.from + 1) * 100000 + (q.photo >= 0 ? q.photo : 50000 + n), {128, 128, 128}};
                f.storeys = q.storeys, f.g0 = q.garage_x0, f.g1 = q.garage_x1, f.d0 = q.door_x0, f.d1 = q.door_x1, f.b0 = q.bay_x0, f.b1 = q.bay_x1;
                f.plain = q.r < 0;
                if (!f.plain) f.wall[0] = static_cast<unsigned char>(q.r), f.wall[1] = static_cast<unsigned char>(q.g), f.wall[2] = static_cast<unsigned char>(q.b);
                if (f.role == Role::Bare) s.bare.push_back(static_cast<int>(s.f.size()));
                s.f.push_back(f);
            };
            for (const LookFront& q : fronts_of(looks[i])) {
                ++n;
                if (q.kind == LookFront::roof) continue; // (house_shapes.cpp's)
                if (q.from >= 0) { // (on a sheet of the look that lends it)
                    const CityLook& of = looks[static_cast<std::size_t>(q.from)];
                    const std::string stem = std::string("hoja_") + static_cast<char>('a' + q.sheet), file = look_texture(of, stem);
                    const auto k = static_cast<std::size_t>(std::find(s.file.begin(), s.file.end(), file) - s.file.begin());
                    if (k == s.file.size()) {
                        s.file.push_back(file), s.picture.push_back("../" + of.id + "/" + stem);
                        const auto size = jpeg_size(look_dir(of) / (stem + ".jpg"));
                        s.side.push_back(size.first), s.tall.push_back(size.second);
                    }
                    if (s.side[k] > 0 && q.x + q.w <= s.side[k] && q.y + q.h <= s.tall[k]) add(q, static_cast<int>(k));
                    continue;
                }
                while (static_cast<int>(s.file.size()) <= q.sheet) {
                    const std::string stem = std::string("hoja_") + static_cast<char>('a' + s.file.size());
                    s.file.push_back(look_texture(looks[i], stem)), s.picture.push_back(stem);
                    const auto size = jpeg_size(dir / (stem + ".jpg"));
                    s.side.push_back(size.first), s.tall.push_back(size.second);
                }
                const auto sheet = static_cast<std::size_t>(q.sheet);
                if (s.side[sheet] <= 0 || q.x + q.w > s.side[sheet] || q.y + q.h > s.tall[sheet]) continue;
                add(q, q.sheet);
            }
            if (!s.bare.empty()) s.walls = look_texture(looks[i], "muros");
            if (s.bare.size() == s.f.size()) s = {}; // (nothing to put on a street)
        }
    });
    static const Set none;
    return look >= 0 && look < static_cast<int>(all.size()) ? all[static_cast<std::size_t>(look)] : none;
}
// A look and the ones its missing pieces come from, itself first; those that have pictures.
std::vector<int> chain_of(int look) {
    std::vector<int> v, had;
    const auto& all = all_looks();
    while (look >= 0 && look < static_cast<int>(all.size()) && std::find(had.begin(), had.end(), look) == had.end()) {
        had.push_back(look);
        if (!set_of(look).f.empty()) v.push_back(look);
        look = look_index(all[static_cast<std::size_t>(look)].fallback);
    }
    return v;
}

struct Piece { // a front on a stretch of a wall: from where to where, how much of its width is shown
    int front = 0;
    double a = 0, b = 0, shown = 1;
    bool flip = false;
};
// The fronts of `list` that fill a wall with as little stretching as there is, no photograph twice running.
std::vector<Piece> fill(const std::vector<Front>& all, const std::vector<int>& list, double len, unsigned seed, unsigned salt) {
    std::vector<int> best;
    double least = 1e18;
    if (list.empty()) return {};
    for (unsigned t = 0; t < 28; ++t) {
        std::vector<int> row, ok;
        double sum = 0;
        while (sum < len * 0.86 && row.size() < 40) {
            ok.clear(); // (one that ends the row well rather than any)
            for (const int f : list)
                if ((row.empty() || all[static_cast<std::size_t>(f)].photo != all[static_cast<std::size_t>(row.back())].photo) && all[static_cast<std::size_t>(f)].w < (len - sum) * 1.22 + 0.2) ok.push_back(f);
            const auto& from = ok.empty() ? list : ok;
            row.push_back(from[pick(seed, salt ^ (t * 64 + static_cast<unsigned>(row.size()) + 1) << 8, from.size())]);
            sum += all[static_cast<std::size_t>(row.back())].w;
        }
        int twice = 0;
        for (std::size_t i = 1; i < row.size(); ++i) twice += all[static_cast<std::size_t>(row[i])].photo == all[static_cast<std::size_t>(row[i - 1])].photo;
        const double cost = (std::max)(std::fabs(std::log(len / sum)) - 0.1, 0.0) + 0.3 * twice + 0.02 * chance(seed, salt ^ t << 20);
        if (cost < least) least = cost, best = row;
    }
    double sum = 0, s = 0;
    for (const int f : best) sum += all[static_cast<std::size_t>(f)].w;
    const double by = len / sum;
    std::vector<Piece> out;
    for (std::size_t i = 0; i < best.size(); ++i) {
        const auto& f = all[static_cast<std::size_t>(best[i])];
        // (what would be squeezed too thin is cut instead; not through a word)
        out.push_back({best[i], s, s + f.w * by, f.text ? 1.0 : (std::min)(1.0, by / 0.78), !f.text && pick(seed, salt ^ (static_cast<unsigned>(i) + 1) << 4, 2) == 1});
        s += f.w * by;
    }
    return out;
}
struct Row { // pieces side by side, from where to where they reach up, which part of their pictures' height is shown
    std::vector<Piece> p;
    double z0, z1, v0 = 0, v1 = 1;
};

double length(const std::vector<V2d>& p, std::size_t i) { return len(p[(i + 1) % p.size()] - p[i]); }
Wall side_of(const House& h, std::size_t i) { return i < h.sides.size() ? h.sides[i] : Wall::back; }

// All of a building's walls are on one sheet: each about as often as it has fronts for a building like it.
int barrio_sheet(const House& h, const std::vector<V2d>& p) {
    double broad = 0;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (side_of(h, i) == Wall::front) broad = (std::max)(broad, length(p, i));
    static constexpr double kShare[7][kSheets] = {{0.14, 0, 0.23, 0.23, 0.2, 0.2}, {0.14, 0.06, 0.24, 0.24, 0.16, 0.16}, {0.09, 0.03, 0.2, 0.2, 0.24, 0.24}, {0.24, 0, 0.18, 0.18, 0.2, 0.2},
                                                  {0.12, 0, 0.1, 0.12, 0.33, 0.33}, {0.3, 0, 0, 0, 0.35, 0.35}, {1, 0, 0, 0, 0, 0}};
    const int k = h.kind == Built::shop ? (h.floors > 2 ? 0 : 1) : h.kind == Built::house ? 2 : h.kind == Built::shed ? 3 : broad >= 7.5 ? 4 : broad >= 5 ? 5 : 6;
    double at = chance(h.look, 31);
    for (int i = 0; i < kSheets; ++i) {
        if (at < kShare[k][i]) return i;
        at -= kShare[k][i];
    }
    return 0;
}
// The fronts of a role for a wall h tall: those whose own height is near it.
std::vector<int> barrio_list(const House& h, Role role, double tall, int sheet, bool only_near = false) {
    std::vector<int> near_, any, worded;
    for (int i = 0; i < static_cast<int>(std::size(kFronts)); ++i) {
        const auto& f = kFronts[i];
        if (f.sheet != sheet || f.role != role) continue;
        if (f.text && !h.words) {
            worded.push_back(i);
            continue;
        }
        any.push_back(i);
        if (const double r = tall / f.h; r >= 0.76 && r < 1.3) near_.push_back(i);
    }
    return only_near || !near_.empty() ? near_ : any.empty() ? worded : any;
}

const std::vector<Front>& barrio_all() {
    static const std::vector<Front> v(std::begin(kFronts), std::end(kFronts));
    return v;
}
std::vector<Row> barrio_front(const House& h, std::size_t wall, double len, double top, int sheet) {
    const auto& all = barrio_all();
    const unsigned seed = h.look, salt = 1000 * (static_cast<unsigned>(wall) + 1);
    const int n = (std::max)(1, h.floors);
    const auto whole = [&](const std::vector<int>& l) { return std::vector<Row>{{fill(all, l, len, seed, salt), 0, top}}; };
    // the storeys over a ground floor g tall: one over the other as they are built, the same windows
    const auto over = [&](std::vector<Row>& out, double g, Role role, int own) {
        const double up = (top - g) / (n - 1);
        auto l = barrio_list(h, role, up, sheet);
        const auto of_it = [&](int f) { return kFronts[f].photo == own; }; // (those of the very building the ground floor is of)
        if (std::any_of(l.begin(), l.end(), of_it) && pick(seed, 48, 3) > 0) std::erase_if(l, [&](int f) { return !of_it(f); });
        const auto row = fill(all, l, len, seed, salt + 7);
        for (int k = 0; k + 1 < n; ++k) out.push_back({row, g + up * k, g + up * (k + 1)});
    };
    if (h.kind == Built::shed) return whole(barrio_list(h, Role::Works, top, sheet));
    if (h.kind == Built::flats) {
        if (n == 3 && sheet == 0 && len >= 7.4 && len < 11.2 && pick(seed, 41, 3) > 0) return whole(barrio_list(h, Role::Offices, top, 0));
        const double g = n == 1 ? top : (std::clamp)(top / n * 1.1, 3.0, 3.8);
        const auto doors = barrio_list(h, Role::Entrance, g, sheet);
        if (doors.empty()) return {};
        const int door = doors[pick(seed, 47, doors.size())];
        const double w = kFronts[door].w;
        auto shops = barrio_list(h, Role::Shop, g, sheet);
        if (sheet >= 4) { // (its shops are tall ones: other ground floors as well)
            std::erase_if(shops, [&](int f) { return g / kFronts[f].h < 0.76 || g / kFronts[f].h >= 1.3; });
            for (const int f : doors)
                if (f != door) shops.push_back(f);
        }
        std::vector<Row> out(1);
        out[0].z0 = 0, out[0].z1 = g;
        if (len < w * 1.6 || shops.empty()) out[0].p = fill(all, {door}, len, seed, salt);
        else { // the way in, shops beside it
            const auto rest = fill(all, shops, len - w, seed, salt);
            const auto before = pick(seed, 42 + salt, rest.size() + 1);
            double s = 0;
            for (std::size_t k = 0; k <= rest.size(); ++k) {
                if (k == before) out[0].p.push_back({door, s, s + w, 1, !kFronts[door].text && pick(seed, 43, 2) == 1}), s += w;
                if (k == rest.size()) break;
                auto q = rest[k];
                const double l = q.b - q.a;
                q.a = s, q.b = s + l, s += l;
                out[0].p.push_back(q);
            }
        }
        if (n >= 5 && sheet == 0 && pick(seed, 44, 3) > 0) { // two storeys to a picture; an odd one shows the lower half of it
            const double up = (top - g) / (n - 1);
            const auto row = fill(all, barrio_list(h, Role::Storeys, up * 2, 0), len, seed, salt + 7);
            for (int k = 0; k < n - 1; k += 2) {
                const int two = (std::min)(n - 1 - k, 2);
                out.push_back({row, g + up * k, g + up * (k + two), 0, two / 2.0});
            }
        } else if (n > 1) over(out, g, Role::Storey, kFronts[door].photo);
        return out;
    }
    const Role role = h.kind == Built::shop ? Role::Shop : Role::House;
    if (n == 1) return whole(barrio_list(h, role, top, sheet));
    // two storeys from one photograph, more often than not
    if (const auto tall = barrio_list(h, role, top, sheet, true); !tall.empty() && chance(seed, 45) < 0.68) return whole(tall);
    const double g = (std::clamp)(top - 2.75 * (n - 1), 2.9, 4.0);
    auto low = barrio_list(h, role, g, sheet);
    if (std::any_of(low.begin(), low.end(), [](int f) { return kFronts[f].h < 5.2f; })) std::erase_if(low, [](int f) { return kFronts[f].h >= 5.2f; });
    std::vector<Row> out{{fill(all, low, len, seed, salt), 0, g}};
    over(out, g, Role::Upper, -1);
    return out;
}
// What goes on a wall for a building of this kind, the best first.
std::vector<Role> roles_of(const House& h) {
    switch (h.kind) {
    case Built::shop: return {Role::Shop, Role::House, Role::Block};
    case Built::flats: return {Role::Block, Role::House, Role::Shop};
    case Built::shed: return {Role::Works, Role::Shop, Role::House};
    default: return {Role::House, Role::Block, Role::Shop};
    }
}
// Is this whole front one for a building so high, as it is?
bool as_it_is(const Front& f, int floors, double top) {
    const double r = top / f.h, each = top / (std::max)(1, f.storeys);
    if (r < 0.8 || r >= 1.25) return false;
    // (one with a storey more or less only where its storeys stay as high as they are built)
    return f.role == Role::Works || (std::abs(f.storeys - floors) <= (floors >= 5 ? 1 : 0) && (f.storeys < 2 || (each >= 2.8 && each <= 3.45)));
}
// The fronts of a look for a building (sheet < 0: on any): of the first kind there is any of.
std::vector<int> look_list(const Set& s, const House& h, int sheet) {
    std::vector<int> v, worded;
    for (const Role role : roles_of(h)) {
        for (std::size_t i = 0; i < s.f.size(); ++i)
            if (s.f[i].role == role && (sheet < 0 || s.f[i].sheet == sheet)) (s.f[i].text && !h.words ? worded : v).push_back(static_cast<int>(i));
        if (!v.empty()) return v;
    }
    return worded;
}
// A front no two houses have (by its photograph): half timbered; of blocks of flats, the ones from before the first war,
// that were each another builder's. A series is what was built after them.
bool one_of_its_kind(int photo) {
    static const int de = (look_index("germany") + 1) * 100000, pl = (look_index("poland") + 1) * 100000;
    static const std::set<int> kDe{24, 33, 54, 55, 56, 57, 58, 59, 60, 61, 83, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 46, 47, 48, 49, 51, 75, 76, 82}, kPl{0, 3, 4, 6, 8, 10, 11, 12, 13, 20, 21, 25, 59};
    return kDe.count(photo - de) > 0 || kPl.count(photo - pl) > 0;
}
// Of the fronts that would do for a wall: all of them, or the one that a uniform building has all round
std::vector<int> one_of(const Set& s, const House& h, std::vector<int> l) {
    if (!h.uniform || l.size() < 2) return l;
    std::vector<int> usual;
    for (const int i : l)
        if (!one_of_its_kind(s.f[static_cast<std::size_t>(i)].photo)) usual.push_back(i);
    if (!usual.empty()) l = std::move(usual);
    double wall = h.alike;
    for (std::size_t i = 0; i < h.poly.size() && h.alike <= 0; ++i) wall = (std::max)(wall, length(h.poly, i));
    std::vector<double> wide;
    for (const int i : l) wide.push_back(s.f[static_cast<std::size_t>(i)].w);
    return {l[same_front(wide, wall, h.look)]};
}
// A whole front where there is one of that height; else one taken apart: its ground floor, the storeys between and the
// topmost one with its cornice, as many as the building has.
std::vector<Row> look_front(const Set& s, const House& h, std::size_t wall, double len, double top, int sheet) {
    const unsigned seed = h.look, salt = 1000 * (static_cast<unsigned>(wall) + 1);
    const int n = (std::max)(1, h.floors);
    const auto any = look_list(s, h, sheet);
    if (any.empty()) return {};
    std::vector<int> l;
    for (const int i : any)
        if (as_it_is(s.f[static_cast<std::size_t>(i)], n, top)) l.push_back(i);
    if (!l.empty()) return std::vector<Row>{Row{fill(s.f, one_of(s, h, l), len, seed, salt), 0, top}};
    int k = 0, least = 1 << 20; // (of those with as many storeys, or nearly: all of a row alike)
    for (const int i : any) {
        const int has = s.f[static_cast<std::size_t>(i)].storeys, bad = std::abs(has - n) * 2 + (has > n ? 1 : 0) + (has < 2 && n > 1 ? 1000 : 0);
        if (bad < least) least = bad, k = has;
    }
    for (const int i : any)
        if (s.f[static_cast<std::size_t>(i)].storeys == k) l.push_back(i);
    const auto row = fill(s.f, one_of(s, h, l), len, seed, salt);
    // (a block of flats' ground floor is a little higher: house_shapes.cpp puts its balconies by that)
    const double g = h.kind == Built::flats && n > 1 ? (std::clamp)(top / n * 1.1, 3.0, 3.8) : top / n, up = n > 1 ? (top - g) / (n - 1) : top, v = 1.0 / k;
    std::vector<Row> out{Row{row, 0, g, 0, v}};
    const auto more = [&](double z0, double z1, double v0, double v1) {
        Row& last = out.back();
        if (std::fabs(last.v1 - v0) < 1e-6 && std::fabs((v1 - v0) * (last.z1 - last.z0) - (last.v1 - last.v0) * (z1 - z0)) < 1e-6) last.z1 = z1, last.v1 = v1; // (one goes on into the other)
        else out.push_back({row, z0, z1, v0, v1});
    };
    for (int j = 1; j + 1 < n; ++j) {
        const int q = k > 2 ? 1 + (j - 1) % (k - 2) : k - 1;
        more(g + up * (j - 1), g + up * j, v * q, v * (q + (k > 2 ? 1.0 : 0.86)));
    }
    if (n > 1) more(top - up, top, v * (k - 1), 1);
    return out;
}

// What a building's walls are made from: the set and the sheet of it; null: the generator's own drawn walls.
struct Source {
    const Set* s = nullptr;
    int sheet = 0;
    bool barrio = false; // Buenos Aires' own is among the looks it may take from: its bare walls and yard windows
};
Source source_of(const House& h, const std::vector<V2d>& p) {
    Source o;
    if (h.kind == Built::drawn) return o;
    const auto chain = chain_of(h.city);
    const int n = (std::max)(1, h.floors);
    const double top = h.height + (h.gable ? 0 : kParapet);
    unsigned salt = 61;
    for (const int look : chain) o.barrio |= set_of(look).barrio;
    for (const int look : chain) {
        const Set& s = set_of(look);
        if (s.barrio) return o.s = &s, o.sheet = barrio_sheet(h, p), o;
        const auto any = look_list(s, h, -1);
        if (any.empty()) continue;
        std::vector<double> as_is(s.file.size(), 0.0), some(s.file.size(), 0.0);
        double whole = 0;
        for (const int i : any) {
            const Front& f = s.f[static_cast<std::size_t>(i)];
            some[static_cast<std::size_t>(f.sheet)] += 1;
            if (as_it_is(f, n, top)) as_is[static_cast<std::size_t>(f.sheet)] += 1, whole += 1;
        }
        // (the more it has that fit, the less is taken from the next one)
        const bool last = look == chain.back();
        const double enough = whole > 0 ? whole / (whole + (h.uniform ? 0.5 : 2.5)) : 0.35; // (a series needs but one)
        if (!last && chance(h.look, salt++) >= enough) {
            if (!o.s) o.s = &s, o.sheet = s.f[static_cast<std::size_t>(any[0])].sheet; // (if none after it has any)
            continue;
        }
        const auto& of = whole > 0 ? as_is : some;
        double at = chance(h.look, 31) * (whole > 0 ? whole : static_cast<double>(any.size()));
        o.s = &s;
        for (std::size_t k = 0; k < of.size(); ++k) {
            if (of[k] <= 0) continue;
            o.sheet = static_cast<int>(k);
            if (at < of[k]) break;
            at -= of[k];
        }
        return o;
    }
    return o;
}
std::vector<Row> front_of(const Source& o, const House& h, std::size_t wall, double len, double top) {
    return o.s->barrio ? barrio_front(h, wall, len, top, o.sheet) : look_front(*o.s, h, wall, len, top, o.sheet);
}
double top_of(const House& h) { return h.height + (h.gable ? 0 : kParapet); }

fs::path pictures() {
    wchar_t b[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, b, static_cast<DWORD>(std::size(b)));
    if (n == 0 || n >= std::size(b)) return {};
    std::error_code ec;
    for (fs::path d = fs::path(b).parent_path(); !d.empty(); d = d.parent_path()) { // (beside the program, or the source's own)
        if (fs::exists(d / "assets" / "barrio" / "barrio_a.jpg", ec)) return d / "assets" / "barrio";
        if (d == d.parent_path()) break;
    }
    return {};
}
std::string night_of(std::string day) { return day.insert(day.size() - 4, "_noche"); }
// A picture's width and height, out of its head (0: it is no JPEG)
std::pair<int, int> jpeg_size(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    unsigned char b[9]{};
    if (!in.read(reinterpret_cast<char*>(b), 2) || b[0] != 0xff || b[1] != 0xd8) return {0, 0};
    while (in.read(reinterpret_cast<char*>(b), 4) && b[0] == 0xff) {
        const int size = b[2] << 8 | b[3], what = b[1];
        if (size < 2) break;
        if (what >= 0xc0 && what <= 0xcf && what != 0xc4 && what != 0xc8 && what != 0xcc) {
            if (!in.read(reinterpret_cast<char*>(b), 5)) break;
            return {b[3] << 8 | b[4], b[1] << 8 | b[2]};
        }
        in.seekg(size - 2, std::ios::cur);
    }
    return {0, 0};
}
} // namespace

bool has_fronts(const fs::path& dir) {
    std::error_code ec;
    return fs::exists(dir / kCredits, ec) && std::all_of(std::begin(kDay), std::end(kDay), [&](const char* d) { return fs::exists(dir / d, ec) && fs::exists(dir / night_of(d), ec); });
}

bool write_fronts(const fs::path& dir, const fs::path& from) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    if (has_fronts(dir)) return true;
    fs::create_directories(dir, ec);
    std::vector<std::string> names{kCredits};
    for (const char* d : kDay) names.push_back(d), names.push_back(night_of(d));
    if (!from.empty() && has_fronts(from)) {
        for (const auto& n : names) {
            std::error_code e2;
            if (fs::exists(dir / n, e2)) continue;
            fs::create_hard_link(from / n, dir / n, e2);
            if (e2) fs::copy_file(from / n, dir / n, fs::copy_options::overwrite_existing, e2);
        }
        if (has_fronts(dir)) return true;
    }
    const fs::path src = pictures();
    if (src.empty()) return false;
    std::atomic<int> next{0}, bad{0};
    std::vector<std::thread> v;
    for (int t = 0; t < 3; ++t) // (100 MB of picture each)
        v.emplace_back([&] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (int i; (i = next++) < kSheets * 2;) {
                const std::string file = i % 2 ? night_of(kDay[i / 2]) : kDay[i / 2];
                const std::string jpg = std::string("barrio_") + static_cast<char>('a' + i / 2) + (i % 2 ? "_noche.jpg" : ".jpg");
                std::error_code e2;
                if (fs::exists(dir / file, e2)) continue;
                const fs::path part = dir / (file + ".part"); // (whole or not at all)
                if (save_dds(part, load_image(src / jpg))) fs::rename(part, dir / file, e2);
                else e2 = std::make_error_code(std::errc::io_error);
                if (e2) ++bad, fs::remove(part, e2);
            }
        });
    for (auto& t : v) t.join();
    fs::copy_file(src / "AUTORES.txt", dir / kCredits, fs::copy_options::overwrite_existing, ec);
    return bad == 0 && has_fronts(dir);
}

std::string front_night(const std::string& texture) {
    if (texture.rfind("f4_torre_", 0) == 0) return tall_night(texture);
    if (texture.rfind("f4_local_", 0) == 0) return shop_night(texture);
    return texture.size() > 4 && (texture.rfind("barrio_v", 0) == 0 || (texture.rfind("asp_", 0) == 0 && texture.find("_hoja_") != std::string::npos) || texture == "f4_ventanal.dds") ? night_of(texture) : std::string();
}

bool has_look(int look) { return !chain_of(look).empty(); }
bool front_by_storeys(int look) {
    const auto l = chain_of(look);
    return !l.empty() && set_of(l.front()).barrio;
}

int photographed_storeys(int look) {
    for (const int i : chain_of(look)) {
        const Set& s = set_of(i);
        if (s.barrio) return 8; // (Buenos Aires' are put together of storeys: any height, but the same ones over again)
        int most = 0;
        for (const Front& f : s.f)
            if (f.role == Role::Block) most = (std::max)(most, f.storeys);
        if (most > 0) return i == look ? most : (std::min)(most, 6);
    }
    return 0;
}

// A picture that repeats, laid n times each way on one of 1024 x 1024
static Image laid(Image im, int n) {
    im = half_image(std::move(im), (std::max)(64, 1024 / n));
    Image o;
    if (!im.ok()) return o;
    o.w = o.h = 1024;
    o.bgr.resize(std::size_t{3} * 1024 * 1024);
    for (int y = 0; y < 1024; ++y)
        for (int x = 0; x < 1024; ++x) {
            const double u = (x + 0.5) / 1024 * n, v = (y + 0.5) / 1024 * n;
            const int a = static_cast<int>((u - std::floor(u)) * im.w), b = static_cast<int>((v - std::floor(v)) * im.h);
            const Rgb c = im.at(a, b);
            auto* p = &o.bgr[(static_cast<std::size_t>(y) * 1024 + static_cast<std::size_t>(x)) * 3];
            p[0] = static_cast<std::uint8_t>(c.b), p[1] = static_cast<std::uint8_t>(c.g), p[2] = static_cast<std::uint8_t>(c.r);
        }
    return o;
}

// A piece of a sheet as one of a wall strip's pictures (w x h), without the texels at its edge
static Image piece_of(const Image& im, const int (&at)[4], int w, int h) {
    Image o;
    o.w = w, o.h = h;
    o.bgr.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double u = at[0] + 0.75 + (at[2] - 1.5) * (x + 0.5) / w - 0.5, v = at[1] + 0.75 + (at[3] - 1.5) * (y + 0.5) / h - 0.5;
            const int a = static_cast<int>(std::floor(u)), b = static_cast<int>(std::floor(v));
            const float s = static_cast<float>(u - a), t = static_cast<float>(v - b);
            const Rgb c[4] = {im.at(a, b), im.at(a + 1, b), im.at(a, b + 1), im.at(a + 1, b + 1)};
            const auto mix = [&](float Rgb::*k) { return static_cast<std::uint8_t>((std::clamp)((c[0].*k * (1 - s) + c[1].*k * s) * (1 - t) + (c[2].*k * (1 - s) + c[3].*k * s) * t + 0.5f, 0.f, 255.f)); };
            auto* p = &o.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3];
            p[0] = mix(&Rgb::b), p[1] = mix(&Rgb::g), p[2] = mix(&Rgb::r);
        }
    return o;
}
// The bare walls of a set one over the other, rows_of() rows of each (add_front_walls has their places)
static Image wall_strip(const Set& s, const std::vector<Image>& piece) {
    const int rows = rows_of(s), n = walls_shown(s);
    Image o;
    int high = kWallRow;
    while (high < n * rows * kWallRow) high *= 2;
    o.w = kWallW, o.h = high;
    o.bgr.assign(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 3, 128);
    for (int k = 0; k < n; ++k) {
        const Image& im = piece[static_cast<std::size_t>(k)];
        if (!im.ok()) return {};
        for (int y = 0; y < rows * kWallRow; ++y) {
            const int row = rows - 1 - y / kWallRow; // (counted from the wall's foot)
            for (int x = 0; x < kWallW; ++x) {
                const int in = x % im.w, from = (x / im.w + row) % 2 ? im.w - 1 - in : in;
                std::copy_n(&im.bgr[(static_cast<std::size_t>(y % kWallRow) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(from)) * 3], 3,
                            &o.bgr[(static_cast<std::size_t>(k * rows * kWallRow + y) * static_cast<std::size_t>(kWallW) + static_cast<std::size_t>(x)) * 3]);
            }
        }
    }
    return o;
}

bool write_look(int look, const fs::path& dir, const fs::path& from, int source, const fs::path& omsi_root, const std::function<bool()>& stop) {
    static std::mutex one;
    bool ok = true;
    std::shared_ptr<const GameTextures> theirs;
    for (const int i : chain_of(look)) {
        const Set& s = set_of(i);
        if (s.barrio) {
            ok &= write_fronts(dir, from);
            continue;
        }
        std::lock_guard<std::mutex> lk(one);
        const CityLook& l = all_looks()[static_cast<std::size_t>(i)];
        if (l.wood > 0) ok &= write_wood_textures(dir);
        const fs::path src = pictures_dir(l);
        std::error_code ec;
        fs::create_directories(dir, ec);
        struct Job {
            fs::path from;
            std::string to;
            fs::path game{}; // the game's instead, if it can be read, laid so many times each way
            int times = 1;
        };
        std::vector<Job> jobs; // (by day and by night in turns, then the roofs)
        std::vector<const GameTexture*> taken;
        for (std::size_t k = 0; k < s.file.size(); ++k) {
            jobs.push_back({src / (s.picture[k] + ".jpg"), s.file[k]});
            jobs.push_back({src / (s.picture[k] + "_noche.jpg"), night_of(s.file[k])});
        }
        for (const LookFront& q : fronts_of(l))
            if (q.kind == LookFront::roof) {
                const std::string stem = std::string("techo_") + static_cast<char>('a' + q.sheet);
                const CityLook& of = q.from < 0 ? l : all_looks()[static_cast<std::size_t>(q.from)];
                if (std::any_of(jobs.begin(), jobs.end(), [&](const Job& j) { return j.to == look_texture(of, stem); })) continue;
                jobs.push_back({look_dir(of) / (stem + ".jpg"), look_texture(of, stem)});
                if (omsi_root.empty() || !(source == 1 || (source == 2 && q.sheet % 2 == 1))) continue;
                if (!theirs) theirs = game_textures(omsi_root, stop);
                const Rgb want = q.r < 0 ? Rgb{150, 96, 76} : Rgb{static_cast<float>(q.r), static_cast<float>(q.g), static_cast<float>(q.b)};
                if (const GameTexture* g = nearest_game_texture(*theirs, GameTexture::roof, want, taken, 90.f)) {
                    taken.push_back(g);
                    jobs.back().game = omsi_root / fs::u8path(g->path);
                    jobs.back().times = (std::clamp)(static_cast<int>(std::lround(q.height_m / (std::max)(0.5f, g->metres))), 1, 8);
                }
            }
        const int sheets = static_cast<int>(2 * s.file.size());
        std::atomic<int> next{0}, bad{0};
        const auto linked = [&](const std::string& name) { // (another folder of the map's has it)
            std::error_code e2;
            if (from.empty() || !fs::exists(from / name, e2)) return false;
            fs::create_hard_link(from / name, dir / name, e2);
            if (e2) fs::copy_file(from / name, dir / name, fs::copy_options::overwrite_existing, e2);
            return !e2;
        };
        const bool strip = !s.walls.empty() && !fs::exists(dir / s.walls, ec) && !linked(s.walls);
        std::vector<Image> piece(s.bare.size()); // (cut out while their sheets are open)
        const auto cut = [&](const Image& im, int sheet) {
            for (std::size_t b = 0; b < s.bare.size(); ++b)
                if (const Front& f = s.f[static_cast<std::size_t>(s.bare[b])]; f.sheet == sheet) piece[b] = piece_of(im, f.at, kWallW / 2, kWallRow);
        };
        std::vector<std::thread> v;
        for (int t = 0; t < 3; ++t)
            v.emplace_back([&] {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                for (int k; (k = next++) < static_cast<int>(jobs.size());) {
                    if (stop && stop()) {
                        ++bad;
                        break;
                    }
                    const Job& j = jobs[static_cast<std::size_t>(k)];
                    std::error_code e2;
                    if (fs::exists(dir / j.to, e2)) continue;
                    if (linked(j.to)) continue;
                    Image im;
                    if (!j.game.empty()) im = laid(load_image(j.game), j.times);
                    if (im.ok()) {} // (the game's)
                    else if (fs::exists(j.from, e2)) im = load_image(j.from);
                    else if (k % 2 && k < sheets) im.w = im.h = 8, im.bgr.assign(8 * 8 * 3, 0); // (no picture of its night: all dark)
                    if (strip && k < sheets && k % 2 == 0 && im.ok()) cut(im, k / 2);
                    const fs::path part = dir / (j.to + ".part"); // (whole or not at all)
                    if (im.ok() && save_dds(part, im)) fs::rename(part, dir / j.to, e2);
                    else e2 = std::make_error_code(std::errc::io_error);
                    if (e2) {
                        log::warn("routegen: look " + l.id + ": " + j.to + " could not be made");
                        ++bad;
                        std::error_code e3;
                        fs::remove(part, e3);
                    }
                }
            });
        for (auto& t : v) t.join();
        if (strip && bad == 0) {
            for (std::size_t b = 0; b < s.bare.size(); ++b) // (of sheets that were there already)
                if (const int sheet = s.f[static_cast<std::size_t>(s.bare[b])].sheet; !piece[b].ok())
                    if (const Image im = load_image(src / (s.picture[static_cast<std::size_t>(sheet)] + ".jpg")); im.ok()) cut(im, sheet);
            const fs::path part = dir / (s.walls + ".part");
            std::error_code e2;
            if (save_dds(part, wall_strip(s, piece))) fs::rename(part, dir / s.walls, e2);
            else e2 = std::make_error_code(std::errc::io_error);
            if (e2) {
                log::warn("routegen: look " + l.id + ": " + s.walls + " could not be made");
                ++bad;
                std::error_code e3;
                fs::remove(part, e3);
            }
        }
        std::set<int> lent; // (each lender's photographs keep their authors)
        for (const LookFront& q : fronts_of(l)) lent.insert(q.from);
        for (const int k : lent) {
            const CityLook& of = k < 0 ? l : all_looks()[static_cast<std::size_t>(k)];
            fs::copy_file(look_dir(of) / "AUTORES.txt", dir / ("asp_" + of.id + "_autores.txt"), fs::copy_options::overwrite_existing, ec);
        }
        ok &= bad == 0;
    }
    return ok;
}

int material_of(o3d::WritableMesh& m, const std::string& texture) {
    for (std::size_t i = 0; i < m.materials.size(); ++i)
        if (m.materials[i].texture == texture) return static_cast<int>(i);
    o3d::Material mt{};
    for (float& c : mt.fixed.diffuse) c = 1.f;
    mt.fixed.power = 5.f;
    mt.texture = texture;
    m.materials.push_back(std::move(mt));
    return static_cast<int>(m.materials.size()) - 1;
}

const CityLook* look_of_house(const House& h) {
    const auto& all = all_looks();
    return h.city >= 0 && h.city < static_cast<int>(all.size()) ? &all[static_cast<std::size_t>(h.city)] : nullptr;
}

std::vector<FrontOpening> openings_of(const House& h) {
    std::vector<FrontOpening> out;
    const auto& p = h.poly;
    if (p.size() < 3) return out;
    const Source o = source_of(h, p);
    if (!o.s) return out;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double l = length(p, i);
        if (side_of(h, i) != Wall::front || l < 2.2) continue;
        for (const auto& r : front_of(o, h, i, l, top_of(h))) {
            if (r.z0 > 0) continue;
            for (const auto& q : r.p) {
                const auto& f = o.s->f[static_cast<std::size_t>(q.front)];
                const double by = (q.b - q.a) / (f.w * q.shown);
                const auto add = [&](FrontOpening::Kind kind, float a, float b) {
                    if (a < 0 || b <= a) return;
                    // (what is cut off lies at the picture's right, or mirrored at its left)
                    double s0 = q.flip ? q.a + (f.w * q.shown - b) * by : q.a + a * by, s1 = q.flip ? q.a + (f.w * q.shown - a) * by : q.a + b * by;
                    s0 = (std::max)(s0, q.a), s1 = (std::min)(s1, q.b);
                    if (s1 - s0 > 0.6) out.push_back({kind, i, s0, s1});
                };
                add(FrontOpening::garage, f.g0, f.g1), add(FrontOpening::door, f.d0, f.d1), add(FrontOpening::bay, f.b0, f.b1);
            }
        }
    }
    return out;
}

std::function<bool(int, double, double, float*, std::uint16_t&)> skin_of(o3d::WritableMesh& m, const House& h) {
    const auto& p = h.poly;
    const Source o = p.size() < 3 ? Source{} : source_of(h, p);
    if (!o.s) return {};
    auto rows = std::make_shared<std::vector<std::vector<Row>>>(p.size());
    for (std::size_t i = 0; i < p.size(); ++i)
        if (const double l = length(p, i); side_of(h, i) == Wall::front && l >= 2.2) (*rows)[i] = front_of(o, h, i, l, top_of(h));
    const auto mat = static_cast<std::uint16_t>(material_of(m, o.s->file[static_cast<std::size_t>(o.sheet)]));
    return [rows, mat, o](int wall, double s, double z, float* uv, std::uint16_t& to) {
        if (wall < 0 || wall >= static_cast<int>(rows->size())) return false;
        const auto& all = (*rows)[static_cast<std::size_t>(wall)];
        for (const auto& r : all) {
            if (z > r.z1 + 1e-6 && &r != &all.back()) continue;
            for (const auto& q : r.p) {
                if (s > q.b + 1e-6 && &q != &r.p.back()) continue;
                const auto& f = o.s->f[static_cast<std::size_t>(q.front)];
                const double t = (std::clamp)((s - q.a) / (q.b - q.a), 0.0, 1.0) * q.shown, u = q.flip ? 1 - t : t;
                const double v = r.v0 + (r.v1 - r.v0) * (std::clamp)((z - r.z0) / (r.z1 - r.z0), 0.0, 1.0), S = o.s->side[static_cast<std::size_t>(o.sheet)], T = o.s->tall[static_cast<std::size_t>(o.sheet)];
                uv[0] = static_cast<float>((f.at[0] + 0.75 + (f.at[2] - 1.5) * u) / S), uv[1] = static_cast<float>((f.at[1] + 0.75 + (f.at[3] - 1.5) * (1 - v)) / T);
                return to = mat, true;
            }
        }
        return false;
    };
}

Shown shown_by(const House& h) {
    Shown o;
    const auto& p = h.poly;
    if (h.kind == Built::drawn || p.size() < 3) return o;
    const Source from = source_of(h, p);
    if (!from.s) return o;
    double sum = 0, all = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double l = length(p, i);
        if (side_of(h, i) != Wall::front || l < 2.2) continue;
        for (const auto& r : front_of(from, h, i, l, top_of(h)))
            for (const auto& q : r.p) {
                const auto& f = from.s->f[static_cast<std::size_t>(q.front)];
                if (r.z0 == 0) o.photos.push_back(f.photo);
                if (h.tint.r < 0 || f.plain) continue;
                // (its hue more than its lightness)
                const double a = (f.wall[0] + f.wall[1] + f.wall[2]) / 3.0, b = (h.tint.r + h.tint.g + h.tint.b) / 3.0, w = (q.b - q.a) * (r.z1 - r.z0);
                sum += w * (std::fabs((f.wall[0] - a) - (h.tint.r - b)) + std::fabs((f.wall[1] - a) - (h.tint.g - b)) + std::fabs((f.wall[2] - a) - (h.tint.b - b)) + 0.4 * std::fabs(a - b));
                all += w;
            }
    }
    std::sort(o.photos.begin(), o.photos.end());
    o.photos.erase(std::unique(o.photos.begin(), o.photos.end()), o.photos.end());
    if (all > 0) o.off = sum / all;
    return o;
}

// a water tank on its little stand, where the roof has room for it
bool roof_tank(const House& h, V2d& at) {
    if (!h.roofed || h.gable || h.floors > 3 || (h.kind != Built::house && h.kind != Built::shop) || h.poly.size() < 3 || chance(h.look, 9) >= 0.65 || !source_of(h, h.poly).barrio) return false;
    const auto& p = h.poly;
    V2d lo = p[0], hi = p[0], c{};
    for (const V2d q : p) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
    double room = 1.1;
    for (int y = 1; y < 8; ++y)
        for (int x = 1; x < 8; ++x) {
            const V2d q{lo.x + (hi.x - lo.x) * x / 8, lo.y + (hi.y - lo.y) * y / 8};
            bool in = false;
            double edge = 1e9;
            for (std::size_t k = 0, j = p.size() - 1; k < p.size(); j = k++) {
                if ((p[k].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[k].x) * (q.y - p[k].y) / (p[j].y - p[k].y) + p[k].x) in = !in;
                edge = (std::min)(edge, seg_dist(q, p[j], p[k]));
            }
            if (in && edge > room) room = edge, c = q;
        }
    return at = c, room > 1.1;
}

void add_front_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden) {
    const Source from_ = source_of(h, p);
    if (!from_.s) return;
    const Set& set = *from_.s;
    const double top = top_of(h), z0 = h.base;
    struct Sheet { // a texture, its width and height in texels
        std::uint16_t mat;
        double S, T;
    };
    const Sheet own{static_cast<std::uint16_t>(material_of(m, set.file[static_cast<std::size_t>(from_.sheet)])), set.side[static_cast<std::size_t>(from_.sheet)], set.tall[static_cast<std::size_t>(from_.sheet)]};
    // bare walls, yard windows and tanks: Buenos Aires' own, on the building's sheet or the one with the most fronts
    const int plain = set.barrio ? from_.sheet : 2;
    const Sheet yard = set.barrio || !from_.barrio ? own : Sheet{static_cast<std::uint16_t>(material_of(m, kDay[plain])), kSide[plain], kSide[plain]};
    struct Patch {
        Sheet on;
        const int* at;
        double w, h; // metres
        const Set* by = nullptr; // (with a wall strip) whose bare wall it is, which of them
        int strip = -1;
    };
    const auto blank = [&](int what) -> Patch {
        const Set* by = &set;
        if (by->bare.empty())
            for (const int look : chain_of(h.city))
                if (const Set& q = set_of(look); by->bare.empty() && !q.bare.empty()) by = &q;
        if (from_.barrio && (by->bare.empty() || what == kSheet)) return {yard, kBlanks[plain][what], 4, 3.2};
        std::vector<int> of; // (those of its own sheet, else any)
        for (const int k : by->bare)
            if (by == &set && set.f[static_cast<std::size_t>(k)].sheet == from_.sheet) of.push_back(k);
        if (of.empty()) of = by->bare;
        if (of.empty()) of = look_list(set, h, -1); // (no bare wall at all: rather one of its fronts than a hole)
        const int chosen = of[pick(h.look, 2, of.size())];
        const Front& f = by->f[static_cast<std::size_t>(chosen)];
        const auto place = std::find(by->bare.begin(), by->bare.end(), chosen);
        const int strip = by->walls.empty() || place - by->bare.begin() >= walls_shown(*by) ? -1 : static_cast<int>(place - by->bare.begin());
        return {{static_cast<std::uint16_t>(material_of(m, by->file[static_cast<std::size_t>(f.sheet)])), by->side[static_cast<std::size_t>(f.sheet)], by->tall[static_cast<std::size_t>(f.sheet)]}, f.at, f.w, f.h, by, strip};
    };
    // an upright rectangle on the wall a -> b, from s0 to s1 along it: at[] on the sheet, u and v (0..1, up) of it
    const auto panel = [&](const Sheet& on, V2d a, V2d b, double s0, double s1, double lo, double hi, const int* at, double u0, double u1, double v0, double v1) {
        if (hi - lo < 0.01 || s1 - s0 < 0.01 || !at) return;
        const V2d d = norm(b - a), n = right_of(d);
        const double S = on.S, T = on.T, in = 0.75;
        const auto id = static_cast<std::uint32_t>(m.vertices.size());
        for (int i = 0; i < 4; ++i) {
            const bool far_ = i == 1 || i == 2, high = i >= 2;
            const V2d q = a + d * (far_ ? s1 : s0);
            const double u = far_ ? u1 : u0, v = high ? v1 : v0;
            o3d::Vertex x{};
            x.position[0] = static_cast<float>(q.x), x.position[1] = static_cast<float>(q.y), x.position[2] = static_cast<float>(z0 + (high ? hi : lo));
            x.normal[0] = static_cast<float>(n.x), x.normal[1] = static_cast<float>(n.y);
            x.uv[0] = static_cast<float>((at[0] + in + (at[2] - 2 * in) * u) / S), x.uv[1] = static_cast<float>((at[1] + in + (at[3] - 2 * in) * (1 - v)) / T);
            m.vertices.push_back(x);
        }
        m.triangles.push_back({id, id + 1, id + 2, on.mat});
        m.triangles.push_back({id, id + 2, id + 3, on.mat});
    };
    // bare wall, in pieces as large as the picture of it
    const auto bare = [&](V2d a, V2d b, double s0, double s1, double lo, double hi, const Patch& w) {
        const int n = (std::max)(1, static_cast<int>(std::lround((s1 - s0) / w.w))), k = (std::max)(1, static_cast<int>(std::lround((hi - lo) / w.h)));
        const double part = (std::min)(1.0, (s1 - s0) / n / w.w); // (a narrow piece shows less of it rather than all of it squeezed)
        if (w.strip >= 0 && n * k > 1) { // from the texture that repeats: one piece for as many storeys as it has
            const int rows = rows_of(*w.by), high = [&] {
                int q = 1;
                while (q < walls_shown(*w.by) * rows) q *= 2;
                return q;
            }();
            const Sheet on{static_cast<std::uint16_t>(material_of(m, w.by->walls)), 0, 0};
            const V2d d = norm(b - a), out = right_of(d);
            if (hi - lo < 0.01 || s1 - s0 < 0.01) return;
            for (int j = 0; j < k; j += rows) {
                const int up = (std::min)(rows, k - j);
                const double q0 = lo + (hi - lo) * j / k, q1 = lo + (hi - lo) * (j + up) / k;
                const double foot = static_cast<double>((w.strip + 1) * rows) - 0.004; // (in rows from the top; a texel clear of the next wall's)
                const double head = foot + 0.008 - (std::min)(static_cast<double>(up), (q1 - q0) / w.h * (k == 1 ? 1.0 : 1e9));
                const auto id = static_cast<std::uint32_t>(m.vertices.size());
                for (int i = 0; i < 4; ++i) {
                    const V2d q = a + d * (i == 1 || i == 2 ? s1 : s0);
                    o3d::Vertex x{};
                    x.position[0] = static_cast<float>(q.x), x.position[1] = static_cast<float>(q.y), x.position[2] = static_cast<float>(z0 + (i >= 2 ? q1 : q0));
                    x.normal[0] = static_cast<float>(out.x), x.normal[1] = static_cast<float>(out.y);
                    x.uv[0] = i == 1 || i == 2 ? static_cast<float>(n * part * 0.5) : 0.f, x.uv[1] = static_cast<float>((i >= 2 ? head : foot) / high);
                    m.vertices.push_back(x);
                }
                m.triangles.push_back({id, id + 1, id + 2, on.mat});
                m.triangles.push_back({id, id + 2, id + 3, on.mat});
            }
            return;
        }
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < k; ++j) {
                const double q0 = lo + (hi - lo) * j / k, q1 = lo + (hi - lo) * (j + 1) / k;
                const bool turn = (i + j) % 2 == 1;
                panel(w.on, a, b, s0 + (s1 - s0) * i / n, s0 + (s1 - s0) * (i + 1) / n, q0, q1, w.at, turn ? part : 0.0, turn ? 0.0 : part, 0, (std::min)(1.0, (q1 - q0) / w.h));
            }
    };
    static constexpr int kBlind[] = {kGrey, kWhite, kBrick, kGrey, kBrick};
    const int kind_ = h.kind == Built::shed && pick(h.look, 3, 2) ? kSheet : kBlind[pick(h.look, 2, 5)];
    const Patch blind = blank(kind_), grey = blank(kGrey), white = blank(kWhite);
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double l = len(b - a), from = i < hidden.size() ? hidden[i] : 0.0; // (seen from there up)
        if (l < 0.02) continue;
        if (h.roofed && !h.gable) panel(grey.on, b, a, 0, l, h.height, top, grey.at, 0, 1, 0.6, 0.75); // the parapet's inner face
        if (from + 0.02 >= top) continue;
        if (from <= 0 && h.deep > 0) panel(grey.on, a, b, 0, l, -h.deep, 0, grey.at, 0, 1, 0, (std::min)(1.0, h.deep / grey.h));
        const Wall what = side_of(h, i);
        if (what == Wall::front && l >= 2.2) {
            for (const auto& r : front_of(from_, h, i, l, top)) {
                if (r.z1 <= from + 0.02) continue;
                for (const auto& q : r.p) {
                    const auto& f = set.f[static_cast<std::size_t>(q.front)];
                    // (a factory's upper wall is cut rather than squeezed)
                    const double up = f.role == Role::Works ? r.v0 + (r.v1 - r.v0) * (std::min)(1.0, (r.z1 - r.z0) / (f.h * 0.88)) : r.v1;
                    panel(own, a, b, q.a, q.b, r.z0, r.z1, f.at, q.flip ? 1 : 0, q.flip ? 1 - q.shown : q.shown, r.v0, up);
                }
            }
        } else if (what == Wall::back && l >= 3.4 && h.kind != Built::shed && !from_.barrio) { // as its street side is, upstairs
            const auto any = look_list(set, h, from_.sheet);
            std::vector<int> of;
            for (const int k : any)
                if (set.f[static_cast<std::size_t>(k)].storeys >= 2) of.push_back(k);
            if (of.empty()) {
                bare(a, b, 0, l, (std::max)(0.0, from), top, blind);
                continue;
            }
            const auto row = fill(set.f, one_of(set, h, of), l, h.look, 900 + static_cast<unsigned>(h.uniform ? 0 : i));
            const int n = (std::max)(1, h.floors);
            for (int k = 0; k < n; ++k) {
                const double lo = top * k / n, hi = top * (k + 1) / n;
                if (hi <= from + 0.02) continue;
                for (const auto& q : row) {
                    const auto& f = set.f[static_cast<std::size_t>(q.front)];
                    const double v = 1.0 / f.storeys;
                    panel(own, a, b, q.a, q.b, lo, hi, f.at, q.flip ? 1 : 0, q.flip ? 1 - q.shown : q.shown, v, v * (f.storeys > 2 ? 2.0 : 1.86));
                }
            }
        } else if (what == Wall::back && l >= 3.4 && h.kind != Built::shed) { // a window to each storey
            int rear = 0;
            for (int f = 0; f < static_cast<int>(std::size(kFronts)); ++f)
                if (kFronts[f].role == Role::Rear && kFronts[f].sheet == plain) rear = f;
            const double w = kFronts[rear].w, tall = kFronts[rear].h, at = 0.4 + (l - w - 0.8) * chance(h.look, 80 + static_cast<unsigned>(i));
            const int n = (std::max)(1, h.floors);
            const double up = h.height / n;
            bare(a, b, 0, at, (std::max)(0.0, from), top, blind), bare(a, b, at + w, l, (std::max)(0.0, from), top, blind);
            double z = 0;
            for (int k = 0; k < n; ++k) {
                const double sill = up * k + (std::max)(up - tall, 0.1) * 0.6, end = (std::min)(sill + tall, h.height);
                if (end > from) bare(a, b, at, at + w, z, sill, blind), panel(yard, a, b, at, at + w, sill, end, kFronts[rear].at, 0, 1, 0, 1);
                z = end;
            }
            bare(a, b, at, at + w, z, top, blind);
        } else bare(a, b, 0, l, (std::max)(0.0, from), top, what == Wall::front ? white : blind); // (a bit of front too short for a door)
    }
    V2d c{};
    if (!roof_tank(h, c)) return;
    const double foot = h.height + 0.5 + 0.7 * chance(h.look, 10);
    const auto drum = [&](double r, int n, double a0, double b0, double b1, int what) {
        std::vector<V2d> q;
        for (int i = 0; i < n; ++i) q.push_back(c + V2d{std::cos((i + a0) * 6.283185307 / n), std::sin((i + a0) * 6.283185307 / n)} * r);
        for (int i = 0; i < n; ++i) panel(yard, q[static_cast<std::size_t>(i)], q[static_cast<std::size_t>((i + 1) % n)], 0, len(q[static_cast<std::size_t>((i + 1) % n)] - q[static_cast<std::size_t>(i)]), b0, b1, kBlanks[plain][what], 0, 1, 0, 1);
        const auto id = static_cast<std::uint32_t>(m.vertices.size());
        const int* at = kBlanks[plain][what];
        for (const V2d v : q) {
            o3d::Vertex x{};
            x.position[0] = static_cast<float>(v.x), x.position[1] = static_cast<float>(v.y), x.position[2] = static_cast<float>(z0 + b1);
            x.normal[2] = 1;
            x.uv[0] = static_cast<float>((at[0] + at[2] * 0.5) / yard.S), x.uv[1] = static_cast<float>((at[1] + at[3] * 0.08) / yard.T);
            m.vertices.push_back(x);
        }
        for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(n); ++i) m.triangles.push_back({id, id + i, id + i + 1, yard.mat});
    };
    drum(0.75, 4, 0.5, h.height, foot, kGrey);
    drum(0.55, 8, 0, foot, foot + 1.15, kTank);
}

} // namespace omsi::routegen
