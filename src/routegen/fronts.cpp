#include "routegen/fronts.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
// what a front is for: a house, a shop, a factory; one upper storey of those; of a block of flats its ground floor, a
// storey, two storeys; a whole block of offices; a window alone, for the walls towards the yard
enum class Role : unsigned char { House, Shop, Works, Upper, Entrance, Storey, Storeys, Offices, Rear };
enum Blank { kGrey, kBrick, kWhite, kSheet, kMembrane, kTerrace, kScreed, kTank, kZinc };
struct Front {
    int sheet;
    int at[4]; // left, top, width, height (texels)
    float w, h;
    Role role;
    bool text;
    int photo;
    unsigned char wall[3];
};
#include "routegen/fronts_table.inc.cpp"
constexpr double kSide[kSheets] = {4096, 2048, 4096, 4096, 4096, 4096};
const char* const kDay[kSheets] = {"barrio_v4a.dds", "barrio_v4b.dds", "barrio_v4c.dds", "barrio_v4d.dds", "barrio_v4e.dds", "barrio_v4f.dds"};
constexpr const char* kCredits = "barrio_autores.txt";

double chance(unsigned seed, unsigned salt) { // 0..1
    std::uint64_t x = (static_cast<std::uint64_t>(seed) << 32 | salt) * 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return static_cast<double>((x ^ x >> 31) >> 11) / 9007199254740992.0;
}
std::size_t pick(unsigned seed, unsigned salt, std::size_t n) { return (std::min)(static_cast<std::size_t>(chance(seed, salt) * static_cast<double>(n)), n - 1); }

struct Piece { // a front on a stretch of a wall: from where to where, how much of its width is shown
    int front = 0;
    double a = 0, b = 0, shown = 1;
    bool flip = false;
};
// The fronts of `list` that fill a wall with as little stretching as there is, no photograph twice running.
std::vector<Piece> fill(const std::vector<int>& list, double len, unsigned seed, unsigned salt) {
    std::vector<int> best;
    double least = 1e18;
    if (list.empty()) return {};
    for (unsigned t = 0; t < 28; ++t) {
        std::vector<int> row, ok;
        double sum = 0;
        while (sum < len * 0.86 && row.size() < 40) {
            ok.clear(); // (one that ends the row well rather than any)
            for (const int f : list)
                if ((row.empty() || kFronts[f].photo != kFronts[row.back()].photo) && kFronts[f].w < (len - sum) * 1.22 + 0.2) ok.push_back(f);
            const auto& from = ok.empty() ? list : ok;
            row.push_back(from[pick(seed, salt ^ (t * 64 + static_cast<unsigned>(row.size()) + 1) << 8, from.size())]);
            sum += kFronts[row.back()].w;
        }
        int twice = 0;
        for (std::size_t i = 1; i < row.size(); ++i) twice += kFronts[row[i]].photo == kFronts[row[i - 1]].photo;
        const double cost = (std::max)(std::fabs(std::log(len / sum)) - 0.1, 0.0) + 0.3 * twice + 0.02 * chance(seed, salt ^ t << 20);
        if (cost < least) least = cost, best = row;
    }
    double sum = 0, s = 0;
    for (const int f : best) sum += kFronts[f].w;
    const double by = len / sum;
    std::vector<Piece> out;
    for (std::size_t i = 0; i < best.size(); ++i) {
        const auto& f = kFronts[best[i]];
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
int sheet_of(const House& h, const std::vector<V2d>& p) {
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
std::vector<int> list_of(const House& h, Role role, double tall, int sheet, bool only_near = false) {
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

std::vector<Row> front_of(const House& h, std::size_t wall, double len, double top, int sheet) {
    const unsigned seed = h.look, salt = 1000 * (static_cast<unsigned>(wall) + 1);
    const int n = (std::max)(1, h.floors);
    const auto whole = [&](const std::vector<int>& l) { return std::vector<Row>{{fill(l, len, seed, salt), 0, top}}; };
    // the storeys over a ground floor g tall: one over the other as they are built, the same windows
    const auto over = [&](std::vector<Row>& out, double g, Role role, int own) {
        const double up = (top - g) / (n - 1);
        auto l = list_of(h, role, up, sheet);
        const auto of_it = [&](int f) { return kFronts[f].photo == own; }; // (those of the very building the ground floor is of)
        if (std::any_of(l.begin(), l.end(), of_it) && pick(seed, 48, 3) > 0) std::erase_if(l, [&](int f) { return !of_it(f); });
        const auto row = fill(l, len, seed, salt + 7);
        for (int k = 0; k + 1 < n; ++k) out.push_back({row, g + up * k, g + up * (k + 1)});
    };
    if (h.kind == Built::shed) return whole(list_of(h, Role::Works, top, sheet));
    if (h.kind == Built::flats) {
        if (n == 3 && sheet == 0 && len >= 7.4 && len < 11.2 && pick(seed, 41, 3) > 0) return whole(list_of(h, Role::Offices, top, 0));
        const double g = n == 1 ? top : (std::clamp)(top / n * 1.1, 3.0, 3.8);
        const auto doors = list_of(h, Role::Entrance, g, sheet);
        if (doors.empty()) return {};
        const int door = doors[pick(seed, 47, doors.size())];
        const double w = kFronts[door].w;
        auto shops = list_of(h, Role::Shop, g, sheet);
        if (sheet >= 4) { // (its shops are tall ones: other ground floors as well)
            std::erase_if(shops, [&](int f) { return g / kFronts[f].h < 0.76 || g / kFronts[f].h >= 1.3; });
            for (const int f : doors)
                if (f != door) shops.push_back(f);
        }
        std::vector<Row> out(1);
        out[0].z0 = 0, out[0].z1 = g;
        if (len < w * 1.6 || shops.empty()) out[0].p = fill({door}, len, seed, salt);
        else { // the way in, shops beside it
            const auto rest = fill(shops, len - w, seed, salt);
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
            const auto row = fill(list_of(h, Role::Storeys, up * 2, 0), len, seed, salt + 7);
            for (int k = 0; k < n - 1; k += 2) {
                const int two = (std::min)(n - 1 - k, 2);
                out.push_back({row, g + up * k, g + up * (k + two), 0, two / 2.0});
            }
        } else if (n > 1) over(out, g, Role::Storey, kFronts[door].photo);
        return out;
    }
    const Role role = h.kind == Built::shop ? Role::Shop : Role::House;
    if (n == 1) return whole(list_of(h, role, top, sheet));
    // two storeys from one photograph, more often than not
    if (const auto tall = list_of(h, role, top, sheet, true); !tall.empty() && chance(seed, 45) < 0.68) return whole(tall);
    const double g = (std::clamp)(top - 2.75 * (n - 1), 2.9, 4.0);
    auto low = list_of(h, role, g, sheet);
    if (std::any_of(low.begin(), low.end(), [](int f) { return kFronts[f].h < 5.2f; })) std::erase_if(low, [](int f) { return kFronts[f].h >= 5.2f; });
    std::vector<Row> out{{fill(low, len, seed, salt), 0, g}};
    over(out, g, Role::Upper, -1);
    return out;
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

void front_materials(o3d::WritableMesh& m) {
    for (const char* d : kDay) {
        o3d::Material mt{};
        for (float& c : mt.fixed.diffuse) c = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = d;
        m.materials.push_back(std::move(mt));
    }
}

Shown shown_by(const House& h) {
    Shown o;
    const auto& p = h.poly;
    if (h.kind == Built::drawn || p.size() < 3) return o;
    const int sheet = sheet_of(h, p);
    double sum = 0, all = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double l = length(p, i);
        if (side_of(h, i) != Wall::front || l < 2.2) continue;
        for (const auto& r : front_of(h, i, l, top_of(h), sheet))
            for (const auto& q : r.p) {
                const auto& f = kFronts[q.front];
                if (r.z0 == 0) o.photos.push_back(f.photo);
                if (h.tint.r < 0) continue;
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

void add_front_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden) {
    const int sheet = sheet_of(h, p);
    const auto mat = static_cast<std::uint16_t>(kFacades + 1 + sheet);
    const double top = top_of(h), z0 = h.base;
    // an upright rectangle on the wall a -> b, from s0 to s1 along it: at[] on the sheet, u and v (0..1, up) of it
    const auto panel = [&](V2d a, V2d b, double s0, double s1, double lo, double hi, const int* at, double u0, double u1, double v0, double v1) {
        if (hi - lo < 0.01 || s1 - s0 < 0.01) return;
        const V2d d = norm(b - a), n = right_of(d);
        const double S = kSide[sheet], in = 0.75;
        const auto id = static_cast<std::uint32_t>(m.vertices.size());
        for (int i = 0; i < 4; ++i) {
            const bool far_ = i == 1 || i == 2, high = i >= 2;
            const V2d q = a + d * (far_ ? s1 : s0);
            const double u = far_ ? u1 : u0, v = high ? v1 : v0;
            o3d::Vertex x{};
            x.position[0] = static_cast<float>(q.x), x.position[1] = static_cast<float>(q.y), x.position[2] = static_cast<float>(z0 + (high ? hi : lo));
            x.normal[0] = static_cast<float>(n.x), x.normal[1] = static_cast<float>(n.y);
            x.uv[0] = static_cast<float>((at[0] + in + (at[2] - 2 * in) * u) / S), x.uv[1] = static_cast<float>((at[1] + in + (at[3] - 2 * in) * (1 - v)) / S);
            m.vertices.push_back(x);
        }
        m.triangles.push_back({id, id + 1, id + 2, mat});
        m.triangles.push_back({id, id + 2, id + 3, mat});
    };
    // bare wall, in pieces about 4 m long and 3.2 m high
    const auto bare = [&](V2d a, V2d b, double s0, double s1, double lo, double hi, int what) {
        const int n = (std::max)(1, static_cast<int>(std::lround((s1 - s0) / 4))), k = (std::max)(1, static_cast<int>(std::lround((hi - lo) / 3.2)));
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < k; ++j) {
                const double q0 = lo + (hi - lo) * j / k, q1 = lo + (hi - lo) * (j + 1) / k;
                const bool turn = (i + j) % 2 == 1;
                panel(a, b, s0 + (s1 - s0) * i / n, s0 + (s1 - s0) * (i + 1) / n, q0, q1, kBlanks[sheet][what], turn, !turn, 0, (std::min)(1.0, (q1 - q0) / 3.2));
            }
    };
    static constexpr int kBlind[] = {kGrey, kWhite, kBrick, kGrey, kBrick};
    const int blind = h.kind == Built::shed && pick(h.look, 3, 2) ? kSheet : kBlind[pick(h.look, 2, 5)];
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double l = len(b - a), from = i < hidden.size() ? hidden[i] : 0.0; // (seen from there up)
        if (l < 0.02) continue;
        const auto* grey = kBlanks[sheet][kGrey];
        if (h.roofed && !h.gable) panel(b, a, 0, l, h.height, top, grey, 0, 1, 0.6, 0.75); // the parapet's inner face
        if (from + 0.02 >= top) continue;
        if (from <= 0 && h.deep > 0) panel(a, b, 0, l, -h.deep, 0, grey, 0, 1, 0, (std::min)(1.0, h.deep / 3.2));
        const Wall what = side_of(h, i);
        if (what == Wall::front && l >= 2.2) {
            for (const auto& r : front_of(h, i, l, top, sheet)) {
                if (r.z1 <= from + 0.02) continue;
                for (const auto& q : r.p) {
                    const auto& f = kFronts[q.front];
                    // (a factory's upper wall is cut rather than squeezed)
                    const double up = f.role == Role::Works ? r.v0 + (r.v1 - r.v0) * (std::min)(1.0, (r.z1 - r.z0) / (f.h * 0.88)) : r.v1;
                    panel(a, b, q.a, q.b, r.z0, r.z1, f.at, q.flip ? 1 : 0, q.flip ? 1 - q.shown : q.shown, r.v0, up);
                }
            }
        } else if (what == Wall::back && l >= 3.4 && h.kind != Built::shed) { // a window to each storey
            int rear = 0;
            for (int f = 0; f < static_cast<int>(std::size(kFronts)); ++f)
                if (kFronts[f].role == Role::Rear && kFronts[f].sheet == sheet) rear = f;
            const double w = kFronts[rear].w, tall = kFronts[rear].h, at = 0.4 + (l - w - 0.8) * chance(h.look, 80 + static_cast<unsigned>(i));
            const int n = (std::max)(1, h.floors);
            const double up = h.height / n;
            bare(a, b, 0, at, (std::max)(0.0, from), top, blind), bare(a, b, at + w, l, (std::max)(0.0, from), top, blind);
            double z = 0;
            for (int k = 0; k < n; ++k) {
                const double sill = up * k + (std::max)(up - tall, 0.1) * 0.6, end = (std::min)(sill + tall, h.height);
                if (end > from) bare(a, b, at, at + w, z, sill, blind), panel(a, b, at, at + w, sill, end, kFronts[rear].at, 0, 1, 0, 1);
                z = end;
            }
            bare(a, b, at, at + w, z, top, blind);
        } else bare(a, b, 0, l, (std::max)(0.0, from), top, what == Wall::front ? kWhite : blind); // (a bit of front too short for a door)
    }
    // a water tank on its little stand, where the roof has room for it
    if (!h.roofed || h.gable || h.floors > 3 || (h.kind != Built::house && h.kind != Built::shop) || chance(h.look, 9) >= 0.65) return;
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
    if (room <= 1.1) return;
    const double foot = h.height + 0.5 + 0.7 * chance(h.look, 10);
    const auto drum = [&](double r, int n, double a0, double b0, double b1, int what) {
        std::vector<V2d> q;
        for (int i = 0; i < n; ++i) q.push_back(c + V2d{std::cos((i + a0) * 6.283185307 / n), std::sin((i + a0) * 6.283185307 / n)} * r);
        for (int i = 0; i < n; ++i) panel(q[static_cast<std::size_t>(i)], q[static_cast<std::size_t>((i + 1) % n)], 0, len(q[static_cast<std::size_t>((i + 1) % n)] - q[static_cast<std::size_t>(i)]), b0, b1, kBlanks[sheet][what], 0, 1, 0, 1);
        const auto id = static_cast<std::uint32_t>(m.vertices.size());
        const int* at = kBlanks[sheet][what];
        for (const V2d v : q) {
            o3d::Vertex x{};
            x.position[0] = static_cast<float>(v.x), x.position[1] = static_cast<float>(v.y), x.position[2] = static_cast<float>(z0 + b1);
            x.normal[2] = 1;
            x.uv[0] = static_cast<float>((at[0] + at[2] * 0.5) / kSide[sheet]), x.uv[1] = static_cast<float>((at[1] + at[3] * 0.08) / kSide[sheet]);
            m.vertices.push_back(x);
        }
        for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(n); ++i) m.triangles.push_back({id, id + i, id + i + 1, mat});
    };
    drum(0.75, 4, 0.5, h.height, foot, kGrey);
    drum(0.55, 8, 0, foot, foot + 1.15, kTank);
}

} // namespace omsi::routegen
