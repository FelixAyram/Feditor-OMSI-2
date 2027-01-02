#include "routegen/tall_fronts.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>

#include "omsi/logger.hpp"
#include "routegen/fronts.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

#include "routegen/tall_paint.inc.cpp"

namespace {
double roll(unsigned seed, unsigned salt) { // 0..1, the same every time
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | (salt + 9100u)) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}
struct Share {
    Tall kind;
    int weight;
};
Tall one_of(std::initializer_list<Share> of, double at) {
    int all = 0;
    for (const Share& s : of) all += s.weight;
    at *= all;
    for (const Share& s : of)
        if ((at -= s.weight) < 0) return s.kind;
    return of.begin()->kind;
}
bool among(const std::string& s, std::initializer_list<const char*> of) {
    return std::any_of(of.begin(), of.end(), [&](const char* q) { return s == q; });
}
// Places alike in how they build high
enum class Region { south, plate, china, southeast, india, japan, korea, gulf, africa, east, centre, paris, low, britain, states };
Region region_of(const std::string& id) {
    static const std::map<std::string, Region> kBy{
        {"italy", Region::south},         {"spain", Region::south},        {"portugal", Region::south},      {"france", Region::paris},
        {"paris", Region::paris},         {"brazil", Region::plate},       {"mexico", Region::plate},        {"china", Region::china},
        {"hong_kong", Region::china},     {"hongkong", Region::china},     {"taiwan", Region::china},        {"seasia", Region::southeast},
        {"vietnam", Region::southeast},   {"thailand", Region::southeast}, {"indonesia", Region::southeast}, {"philippines", Region::southeast},
        {"singapore", Region::southeast}, {"malaysia", Region::southeast}, {"south_asia", Region::india},    {"india", Region::india},
        {"japan", Region::japan},         {"korea", Region::korea},        {"gulf", Region::gulf},           {"middle_east", Region::gulf},
        {"egypt", Region::gulf},          {"turkey", Region::south},       {"iran", Region::gulf},           {"maghreb", Region::gulf},
        {"tropics", Region::plate},       {"alpine", Region::centre},      {"austria", Region::centre},      {"africa", Region::africa},
        {"poland", Region::east}, {"hungary", Region::east},         {"russia", Region::east},        {"germany", Region::centre},      {"netherlands", Region::low},
        {"london", Region::britain},      {"england", Region::britain},    {"ireland", Region::britain},     {"usa", Region::states}};
    if (const auto it = kBy.find(id); it != kBy.end()) return it->second;
    return id.rfind("ba", 0) == 0 ? Region::plate : Region::south;
}
Tall flats_of(Region r, double at) {
    using enum Tall;
    switch (r) {
    case Region::china:
        return one_of({{asia, 78}, {balcony, 14}, {hotel, 8}}, at);
    case Region::southeast:
        return one_of({{asia, 62}, {balcony, 26}, {hotel, 12}}, at);
    case Region::india:
        return one_of({{asia, 55}, {balcony, 45}}, at);
    case Region::japan:
        return one_of({{hotel, 62}, {balcony, 20}, {asia, 18}}, at);
    case Region::korea:
        return one_of({{asia, 60}, {panel, 40}}, at);
    case Region::gulf:
        return one_of({{balcony, 50}, {stone, 20}, {hotel, 18}, {glass, 12}}, at);
    case Region::africa:
        return one_of({{balcony, 70}, {ribbon, 18}, {asia, 12}}, at);
    case Region::east:
        return one_of({{panel, 78}, {balcony, 22}}, at);
    case Region::centre:
        return one_of({{panel, 48}, {balcony, 40}, {hotel, 12}}, at);
    case Region::paris:
        return one_of({{balcony, 45}, {panel, 35}, {hotel, 20}}, at);
    case Region::low:
        return one_of({{hotel, 45}, {brick, 25}, {balcony, 30}}, at);
    case Region::britain:
        return one_of({{brick, 42}, {balcony, 34}, {panel, 24}}, at);
    case Region::states:
        return one_of({{brick, 52}, {balcony, 30}, {hotel, 10}, {glass, 8}}, at);
    case Region::plate:
        return one_of({{balcony, 84}, {hotel, 12}, {brick, 4}}, at);
    default:
        return one_of({{balcony, 78}, {hotel, 16}, {brick, 6}}, at);
    }
}
bool homes(Tall k) { return k == Tall::balcony || k == Tall::asia || k == Tall::panel || k == Tall::hotel || k == Tall::brick; }
Rgb rgb_of(unsigned t) { return {static_cast<float>(t >> 16 & 255), static_cast<float>(t >> 8 & 255), static_cast<float>(t & 255)}; }
unsigned key_of(int r, int g, int b) { return static_cast<unsigned>(r) << 16 | static_cast<unsigned>(g) << 8 | static_cast<unsigned>(b); }
double apart(unsigned a, unsigned b) { // (hue weighs more than lightness)
    const Rgb p = rgb_of(a), q = rgb_of(b);
    const double dr = p.r - q.r, dg = p.g - q.g, db = p.b - q.b, l = (dr + dg + db) / 3;
    return std::fabs(dr - l) + std::fabs(dg - l) + std::fabs(db - l) + 0.6 * std::fabs(l);
}
} // namespace

unsigned tame_tint(Rgb c) {
    const float v[3] = {(std::clamp)(c.r, 1.f, 255.f), (std::clamp)(c.g, 1.f, 255.f), (std::clamp)(c.b, 1.f, 255.f)};
    const float top = (std::max)({v[0], v[1], v[2]}), high = (std::clamp)(top, 78.f, 232.f);
    const float low = (std::min)({v[0], v[1], v[2]}), some = (top - low) / top, most = 0.42f;
    int o[3];
    for (int i = 0; i < 3; ++i) {
        const float s = some > 0 ? (top - v[i]) / top * (std::min)(1.f, most / some) : 0.f; // (paler, its hue the same)
        o[i] = static_cast<int>(std::lround(high * (1 - s) / 17.f)) * 17;                   // (16 levels: two that look alike are one)
    }
    return key_of((std::min)(o[0], 255), (std::min)(o[1], 255), (std::min)(o[2], 255));
}

std::vector<unsigned> tall_tints(Tall kind, const std::string& look) {
    const Region r = region_of(look);
    switch (kind) {
    case Tall::glass:
        return {0x7C96AA, 0x78988F, 0x8A9298, 0x6C747C}; // (the glass': blue, green, grey, smoked)
    case Tall::brick:
        if (r == Region::britain) return {0xA8855E, 0x9C5C48, 0x8A6A58};
        if (r == Region::low) return {0x9C5C48, 0x8E6E58, 0xB08A64};
        return {0x9E5E48, 0x86654F, 0xB07A58};
    case Tall::stone:
        if (r == Region::gulf) return {0xDCC8A2, 0xD8D0BE, 0xC8AE88};
        return {0xD2C6AE, 0xBEBAB2, 0xDAD2C2, 0xB49A86};
    case Tall::panel:
        if (r == Region::east) return {0xE0D0A6, 0xDCC0A8, 0xC2CFC0, 0xBECAD2};
        return {0xDEDACE, 0xD6C6A6, 0xC2C8C4, 0xD8B8A0};
    default:
        break;
    }
    switch (r) {
    case Region::china:
        return {0xDCD0BA, 0xDAD8D0, 0xD2B8A8, 0xC2CEBC};
    case Region::southeast:
        return {0xE2D8BE, 0xDAD8D0, 0xC6D2BE, 0xDCB4A0};
    case Region::india:
        return {0xDECCA0, 0xD6AC9C, 0xD8D4C8, 0xCCAA78};
    case Region::japan:
        return {0xD4D0C8, 0xC6B498, 0x9A7862, 0xB4B4B0};
    case Region::korea:
        return {0xE0DED8, 0xD0D0CC, 0xDACDB4};
    case Region::gulf:
        return {0xDCC8A2, 0xE2DED2, 0xCCB08E};
    case Region::africa:
        return {0xDED0AC, 0xCCA474, 0xDAD8D0, 0xC4937A};
    case Region::east:
        return {0xDCD4BE, 0xE0C89A, 0xCCCCC6, 0xD6B49C};
    case Region::centre:
        return {0xE0DCD0, 0xCCCAC4, 0xDAC698, 0xC4CCBC};
    case Region::paris:
        return {0xDCCEB2, 0xDEDAD0, 0xC8C6C0};
    case Region::low:
        return {0xD6D2C6, 0xC4C0B8, 0xDCCCAA};
    case Region::britain:
        return {0xC2BCB0, 0xD8D4C8, 0xC0A888};
    case Region::states:
        return {0xCCC2AE, 0xC2BEB6, 0xD8D4CA, 0xB8A48E};
    case Region::plate:
        return {0xDED2B8, 0xDCDAD4, 0xC6C2BA, 0xD6BC98};
    default:
        return {0xDEC49A, 0xDEDACC, 0xDCB08C, 0xD2C4A8};
    }
}

TallFront tall_front(const TallAsk& a) {
    TallFront o;
    const std::string& u = a.use;
    const int n = a.floors;
    const Region r = region_of(a.look);
    if (among(u, {"industrial", "warehouse",    "factory",   "hangar",       "manufacture", "depot",    "works",          "barn",     "garage",
                  "garages",    "parking",      "church",    "cathedral",    "chapel",      "mosque",   "synagogue",      "temple",   "greenhouse",
                  "stadium",    "grandstand",   "religious", "agricultural", "outbuilding", "military", "transportation", "service",  "train_station",
                  "silo",       "storage_tank", "ruins",     "castle",       "monastery",   "house",    "detached",       "bungalow", "semidetached_house",
                  "terrace",    "roof",         "hut",       "shed"}))
        return o;
    const bool commerce = among(u, {"commercial", "bank", "company"}), office = u == "office" || (commerce && n >= 5);
    const bool shops = among(u, {"retail", "mall", "department_store", "supermarket", "shop", "store"}) || (commerce && !office);
    const bool inn = among(u, {"hotel", "hostel"}),
               civic = among(u, {"hospital", "clinic", "school", "university", "college", "public", "civic", "government", "education", "medical"});
    // where photographs do they do it better, but not repeated over and over up a tower
    const bool beyond = a.photographed > 0 ? n > a.photographed * 1.6 : n >= 5;
    const double at = roll(a.seed, 1);
    using enum Tall;
    const auto is = [&](const char* q) { return a.material.find(q) != std::string::npos; };
    if (is("glass") && n >= 2 && !shops) o.kind = glass;
    else if (office) {
        if (!(a.part || beyond || n >= 6 || (n >= 3 && a.area >= 600))) return o;
        const bool old = r == Region::paris || r == Region::south || r == Region::britain || r == Region::states;
        if (n >= 20) o.kind = one_of({{glass, 62}, {ribbon, 20}, {stone, 18}}, at);
        else if (n >= 9) o.kind = one_of({{glass, 34}, {ribbon, 40}, {stone, 26}}, at);
        else o.kind = old ? one_of({{stone, 48}, {ribbon, 38}, {glass, 14}}, at) : one_of({{ribbon, 52}, {stone, 32}, {glass, 16}}, at);
    } else if (shops) {
        if (!(a.part || (n >= 3 && a.area >= 600) || (a.photographed == 0 && n >= 3))) return o;
        o.kind = n >= 10 ? one_of({{ribbon, 45}, {stone, 30}, {glass, 25}}, at) : Tall::base;
    } else if (inn) {
        if (!(a.part || beyond || n >= 8)) return o;
        o.kind = one_of({{hotel, 52}, {ribbon, 18}, {balcony, 16}, {glass, 14}}, at);
    } else if (civic) {
        if (!(a.part || beyond)) return o;
        o.kind = one_of({{ribbon, 60}, {stone, 25}, {panel, 15}}, at);
    } else {
        if (!(a.part || beyond)) return o;
        o.kind = flats_of(r, at);
    }
    // (what the map says of its walls)
    if (is("brick") && o.kind != base) o.kind = brick;
    else if ((is("stone") || is("marble") || is("granite")) && o.kind != base && !homes(o.kind)) o.kind = stone;
    else if (is("concrete") && o.kind == glass) o.kind = ribbon;
    const auto usual = tall_tints(o.kind, a.look);
    o.tint = usual[static_cast<std::size_t>(roll(a.seed, 2) * static_cast<double>(usual.size()))];
    if (a.colour.r >= 0 && o.kind != glass) { // (its own; one of the usual ones if it is as good as that)
        o.tint = tame_tint(a.colour);
        for (const unsigned t : usual)
            if (apart(t, o.tint) < 16) {
                o.tint = t;
                break;
            }
    }
    // the shops at its foot go on upstairs
    if (!a.part && n >= 8 && o.kind != glass && o.kind != base) {
        const bool east = r == Region::china || r == Region::southeast || r == Region::korea || r == Region::japan;
        const double some = homes(o.kind) ? (east ? 0.5 : 0.1) : 0.35;
        if (roll(a.seed, 3) < some) o.base = 1 + static_cast<int>(roll(a.seed, 4) * (east ? 2.99 : 1.99));
    }
    return o;
}

bool dress_tall(House& h, const TallAsk& a) {
    const TallFront f = tall_front(a);
    if (f.kind == Tall::none) return false;
    h.tall = static_cast<signed char>(f.kind), h.tall_base = static_cast<signed char>(f.base), h.tall_tint = f.tint;
    h.kind = Built::drawn, h.gable = false;
    return true;
}

void settle_tall(std::vector<TallUse>& v, int per_cell, int per_map) {
    std::vector<TallUse*> all;
    for (TallUse& u : v)
        if (u.f.kind != Tall::none) all.push_back(&u);
    std::sort(all.begin(), all.end(), [](const TallUse* a, const TallUse* b) { return std::tuple(a->seed, a->c.x, a->c.y) < std::tuple(b->seed, b->c.x, b->c.y); });
    // an estate: blocks of flats as large and as high as each other, near by
    constexpr double kNear = 220;
    std::map<std::pair<int, int>, std::vector<const TallUse*>> first;
    for (TallUse* u : all) {
        if (!homes(u->f.kind)) continue;
        const int gx = static_cast<int>(std::floor(u->c.x / kNear)), gy = static_cast<int>(std::floor(u->c.y / kNear));
        const TallUse* like = nullptr;
        for (int x = -1; x <= 1 && !like; ++x)
            for (int y = -1; y <= 1 && !like; ++y)
                if (const auto it = first.find({gx + x, gy + y}); it != first.end())
                    for (const TallUse* o : it->second)
                        if (len(o->c - u->c) < kNear && std::fabs(o->area - u->area) < 0.08 * o->area && std::abs(o->floors - u->floors) <= 2) {
                            like = o;
                            break;
                        }
        if (like) u->f = like->f;
        else first[{gx, gy}].push_back(u);
    }
    using Key = std::pair<Tall, unsigned>;
    const auto cap = [](const std::vector<TallUse*>& of, int most) {
        std::map<Key, double> w;
        for (const TallUse* u : of) {
            const double much = u->floors * std::sqrt((std::max)(1.0, u->area));
            w[{u->f.kind, u->f.tint}] += much;
            if (u->f.base > 0) w[{Tall::base, u->f.tint}] += much * 0.1;
        }
        if (static_cast<int>(w.size()) <= most) return;
        std::vector<std::pair<Key, double>> by(w.begin(), w.end());
        std::stable_sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::set<Key> kept;
        std::set<Tall> had;
        for (const auto& [k, much] : by) // (one of each kind before a second colour of any)
            if (static_cast<int>(kept.size()) < most && k.first != Tall::base && had.insert(k.first).second) kept.insert(k);
        for (const auto& [k, much] : by)
            if (static_cast<int>(kept.size()) < most) kept.insert(k);
        for (TallUse* u : of) {
            if (!kept.count({u->f.kind, u->f.tint})) {
                const Key* best = nullptr;
                double least = 1e18;
                for (const Key& k : kept)
                    if (const double d = apart(k.second, u->f.tint); k.first == u->f.kind && d < least) least = d, best = &k;
                if (!best) // (its kind has no place left: as the most of them are)
                    for (const auto& [k, much] : by)
                        if (!best && kept.count(k)) best = &k;
                u->f.kind = best->first, u->f.tint = best->second;
            }
            if (u->f.base > 0 && !kept.count({Tall::base, u->f.tint})) u->f.base = 0;
        }
    };
    cap(all, per_map);
    std::map<int, std::vector<TallUse*>> cells;
    for (TallUse* u : all) cells[u->cell].push_back(u);
    for (auto& [k, of] : cells) cap(of, per_cell);
}

// ---- their files ----
namespace {
constexpr const char* kNames[kTalls] = {"vidrio", "corrida", "base", "balcon", "patio", "panel", "corredor", "piedra", "ladrillo"};
constexpr void (*kPaint[kTalls])(Sheet&) = {paint_glass, paint_ribbon, paint_base, paint_balcony, paint_asia, paint_panel, paint_hotel, paint_stone, paint_brick};
constexpr const char* kStem = "f4_torre_";
std::string hex_of(unsigned t) {
    char b[8];
    std::snprintf(b, sizeof(b), "%06x", t & 0xffffffu);
    return b;
}
// (the bare wall of a glass tower is its core of concrete, not of the glass' colour; so is what stands on a slope)
constexpr unsigned kConcrete = 0xB4B2AC;
unsigned blind_tint(Tall k, unsigned tint) { return k == Tall::glass ? kConcrete : tint; }
} // namespace

std::string tall_texture(Tall kind, unsigned tint) { return kStem + std::string(kNames[static_cast<std::size_t>(kind)]) + "_" + hex_of(tint) + ".dds"; }
std::string blind_texture(Tall kind, unsigned tint) {
    return std::string(kStem) + (kind == Tall::brick ? "ciego_" : "muro_") + hex_of(blind_tint(kind, tint)) + ".dds";
}

std::string tall_night(const std::string& texture) {
    if (texture.rfind(kStem, 0) != 0) return {};
    if (texture == kGroundTexture) return "f4_torre_planta_noche.dds";
    for (const char* n : kNames)
        if (const std::string stem = kStem + std::string(n) + "_"; texture.rfind(stem, 0) == 0) return stem + "noche.dds"; // (whatever its walls' colour)
    return {};
}

std::pair<int, int> tall_windows(Tall kind) {
    Sheet t(256, 256, 4 * kTallBay, 4 * kS);
    kPaint[static_cast<std::size_t>(kind)](t);
    return {t.rooms, t.lit};
}

bool write_tall_textures(const fs::path& dir, const std::set<std::pair<Tall, unsigned>>& of, const fs::path& from, const std::function<bool()>& stop) {
    if (of.empty()) return true;
    static std::mutex one;
    const std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto there = [&](const std::string& name) { // (in this folder, or in another one of the map's)
        std::error_code e2;
        if (fs::exists(dir / name, e2)) return true;
        if (from.empty() || !fs::exists(from / name, e2)) return false;
        fs::create_hard_link(from / name, dir / name, e2);
        if (e2) fs::copy_file(from / name, dir / name, fs::copy_options::overwrite_existing, e2);
        return !e2;
    };
    const auto keep = [&](const Image& im, const std::string& name) { // (whole or not at all)
        const fs::path part = dir / (name + ".part");
        std::error_code e2;
        if (save_dds(part, im)) fs::rename(part, dir / name, e2);
        else e2 = std::make_error_code(std::errc::io_error);
        if (!e2) return true;
        std::error_code e3;
        fs::remove(part, e3);
        return false;
    };
    struct Job {
        void (*paint)(Sheet&) = nullptr;
        int size = 1024;
        double high = 4 * kS;
        unsigned seed = 0;
        std::string night;
        std::map<std::string, unsigned> day; // name, colour
    };
    std::map<std::string, Job> jobs;
    for (const auto& [kind, tint] : of) {
        if (kind == Tall::none) continue;
        const auto k = static_cast<std::size_t>(kind);
        const std::string name = tall_texture(kind, tint), bare = blind_texture(kind, tint);
        Job& j = jobs[kNames[k]];
        j.paint = kPaint[k], j.seed = 300 + static_cast<unsigned>(k) * 10, j.night = tall_night(name), j.day[name] = tint;
        Job& b = jobs[kind == Tall::brick ? "ciego" : "muro"];
        b.paint = kind == Tall::brick ? +[](Sheet& t) { paint_blind(t, true); } : +[](Sheet& t) { paint_blind(t, false); };
        b.size = kind == Tall::brick ? 1024 : 512, b.seed = 400, b.day[bare] = blind_tint(kind, tint);
    }
    Job& foot = jobs["muro"];
    foot.paint = [](Sheet& t) { paint_blind(t, false); }, foot.size = 512, foot.seed = 400, foot.day[blind_texture(Tall::glass, 0)] = kConcrete;
    jobs["planta"] = {paint_ground, 1024, 4 * kG, 410, tall_night(kGroundTexture), {{kGroundTexture, 0}}};
    std::vector<const Job*> todo;
    for (const auto& [name, j] : jobs) todo.push_back(&j);
    std::atomic<int> next{0}, bad{0};
    std::vector<std::thread> v;
    for (int t = 0; t < 3; ++t) // (some 60 MB each)
        v.emplace_back([&] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (int k; (k = next++) < static_cast<int>(todo.size());) {
                if (stop && stop()) {
                    ++bad;
                    break;
                }
                const Job& j = *todo[static_cast<std::size_t>(k)];
                std::vector<std::pair<std::string, unsigned>> day;
                for (const auto& [name, tint] : j.day)
                    if (!there(name)) day.emplace_back(name, tint);
                const bool night = !j.night.empty() && !there(j.night);
                if (day.empty() && !night) continue;
                Sheet s(j.size, j.size, 4 * kTallBay, j.high);
                j.paint(s), s.light(j.seed);
                if (night && !keep(s.night(), j.night)) ++bad;
                for (const auto& [name, tint] : day)
                    if (!keep(s.day(rgb_of(tint)), name)) ++bad;
            }
        });
    for (auto& t : v) t.join();
    if (bad > 0) log::warn("routegen: " + std::to_string(bad.load()) + " pictures of high fronts could not be made");
    return bad == 0;
}

// ---- the walls ----
void add_tall_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden, int blind) {
    if (h.tall < 0 || h.tall >= kTalls || p.size() < 3) return;
    const auto kind = static_cast<Tall>(h.tall);
    const std::size_t c = p.size();
    const int n = (std::max)(1, h.floors);
    const double each = h.height / n;
    // its ground floor is a higher one, if that leaves the others high enough
    double g = h.street ? (std::clamp)(each * 1.28, 3.2, 4.6) : each;
    if (n < 2 || h.height - g < 2.5 * (n - 1)) g = each;
    const double up = n > 1 ? (h.height - g) / (n - 1) : each;
    const auto foot = [&](int k) { return k <= 0 ? 0.0 : k >= n ? h.height : g + up * (k - 1); }; // where the k-th storey begins
    std::vector<double> l(c);
    std::vector<char> plain(c), begins(c);
    for (std::size_t i = 0; i < c; ++i) l[i] = len(p[(i + 1) % c] - p[i]), plain[i] = i < 31 && (blind >> i & 1);
    // Walls that go round a bend are one: the modules go on over their edges (a round tower's, some 40 of 2 m)
    for (std::size_t i = 0; i < c; ++i) {
        const std::size_t b = (i + c - 1) % c;
        const V2d u = norm(p[i] - p[b]), v = norm(p[(i + 1) % c] - p[i]);
        begins[i] = plain[i] != plain[b] || dot(u, v) < 0.8;
    }
    const auto start = static_cast<std::size_t>(std::find(begins.begin(), begins.end(), 1) - begins.begin()) % c;
    std::vector<double> u0(c), u1(c); // in modules
    for (std::size_t k = 0; k < c;) {
        std::size_t to = k + 1;
        double all = l[(start + k) % c];
        while (to < c && !begins[(start + to) % c]) all += l[(start + to++) % c];
        const double some = all < 2.0 ? all / kTallBay : (std::max)(1.0, std::round(all / kTallBay)); // (a bit of a wall is cut, not squeezed)
        unsigned first = (h.seed >> ((start + k) % 8)) % 4;
        for (int t = 0; t < 4 && kind == Tall::balcony && (first % 4 == 1 || (first + static_cast<unsigned>(std::ceil(some))) % 4 == 1); ++t)
            ++first; // (no pair of balconies cut in two)
        double at = first % 4;
        for (; k < to; ++k) {
            const std::size_t i = (start + k) % c;
            u0[i] = at, at += l[i] / all * some, u1[i] = at;
        }
    }
    const auto quad = [&](std::size_t i, double lo, double hi, double v_lo, double v_hi, std::uint16_t mat) {
        if (hi - lo < 0.02) return;
        const V2d a = p[i], b = p[(i + 1) % c], out = right_of(norm(b - a));
        const auto id = static_cast<std::uint32_t>(m.vertices.size());
        for (int k = 0; k < 4; ++k) {
            const bool far_ = k == 1 || k == 2, high = k >= 2;
            o3d::Vertex x{};
            x.position[0] = static_cast<float>(far_ ? b.x : a.x), x.position[1] = static_cast<float>(far_ ? b.y : a.y),
            x.position[2] = static_cast<float>(h.base + (high ? hi : lo));
            x.normal[0] = static_cast<float>(out.x), x.normal[1] = static_cast<float>(out.y);
            x.uv[0] = static_cast<float>((far_ ? u1[i] : u0[i]) * 0.25), x.uv[1] = static_cast<float>(high ? v_hi : v_lo);
            m.vertices.push_back(x);
        }
        m.triangles.push_back({id, id + 1, id + 2, mat});
        m.triangles.push_back({id, id + 2, id + 3, mat});
    };
    // storeys from .. to of a picture that goes on without end, its first one `row` up from the picture's foot
    const auto stack = [&](std::size_t i, int from, int to, int row, const std::string& texture) {
        if (to <= from) return;
        const double v = 1.0 + 0.25 * ((to - from + row + 3) / 4 * 4) - 0.25 * row;
        quad(i, foot(from), foot(to), v, v - 0.25 * (to - from), static_cast<std::uint16_t>(material_of(m, texture)));
    };
    const int row = static_cast<int>(h.seed >> 9 & 3), base = kind == Tall::base ? 0 : (std::clamp)(static_cast<int>(h.tall_base), 0, n - 1);
    const bool work = kind == Tall::glass || kind == Tall::ribbon || kind == Tall::stone;
    const int front = kind == Tall::base || base > 0 || (kind == Tall::asia && h.seed >> 5 & 1) ? 3 : work || kind == Tall::hotel ? 2 : 1; // which ground floor
    for (std::size_t i = 0; i < c; ++i) {
        if (l[i] < 0.02) continue;
        const double from = i < hidden.size() ? hidden[i] : 0.0; // (seen from there up)
        const std::string wall = blind_texture(kind, h.tall_tint);
        if (from <= 0 && h.deep > 0) { // down into the ground
            if (h.deep > 2.0 || plain[i])
                quad(i, -h.deep, 0, 1.0 + h.deep / kS * 0.25, 1.0, static_cast<std::uint16_t>(material_of(m, h.deep > 2.0 ? blind_texture(Tall::glass, 0) : wall)));
            else quad(i, -h.deep, 0, 0.9985, 0.9965, static_cast<std::uint16_t>(material_of(m, kGroundTexture)));
        }
        int k = 0; // the lowest storey that is seen
        while (k < n && foot(k + 1) <= from + 0.02) ++k;
        if (k >= n) continue;
        if (plain[i]) {
            stack(i, k, n, 0, wall);
            continue;
        }
        if (k == 0 && h.street) {
            const Wall what = i < h.sides.size() ? h.sides[i] : Wall::front;
            const double v = 1.0 - 0.25 * (what == Wall::front ? front : 0);
            quad(i, 0, foot(1), v - 0.0015, v - 0.2485, static_cast<std::uint16_t>(material_of(m, kGroundTexture)));
            k = 1;
        }
        if (k <= base && base > 0) stack(i, k, base + 1, 0, tall_texture(Tall::base, h.tall_tint)), k = base + 1;
        stack(i, k, n, (row + k) % 4, tall_texture(kind, h.tall_tint));
    }
}

} // namespace omsi::routegen
