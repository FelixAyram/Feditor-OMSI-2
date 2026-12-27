#include "routegen/omsi_textures.hpp"

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

using Clock = std::chrono::steady_clock;
constexpr const char* kHead = "feditor-texturas 2"; // (2: patches, thin lines and sheets of several pictures told apart)
constexpr const char* kTops[] = {"Splines", "Sceneryobjects", "Texture"};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return s;
}
std::string utf8(const fs::path& p) {
    try {
        return path_utf8(p);
    } catch (const std::exception&) { // (a name that is no text)
        return {};
    }
}

// What a picture is of, by its file's name in lower case: the add-ons are German, English, Polish, French, Portuguese...
GameTexture::Kind kind_of_name(const std::string& n) {
    const auto has = [&](std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* w) { return n.find(w) != std::string::npos; }); };
    if (has({"night", "nacht", "winter", "snow", "schnee", "mark", "zebra", "line", "linia", "linie", "streifen", "pfeil", "arrow", "schild", "sign", "alpha", "logo", "werbung",
             "reklam", "helper", "path", "rail", "gleis", "tram", "kerb", "curb", "bord", "krawez", "zaun", "fence", "preview", "tree", "baum", "bump", "normal", "_env", "gully", "kanal"}))
        return GameTexture::none;
    if (has({"kostka_gran", "granitow"})) return GameTexture::setts;
    if (has({"gehweg", "gehw", "pavement", "sidewalk", "trottoir", "chodnik", "calcada", "cal\xC3\xA7" "ada", "vereda", "acera", "marciapiede", "platten", "paving", "slab", "flagstone", "kostka", "str_side"}))
        return GameTexture::sidewalk;
    if (has({"kopfst", "kopfgr", "cobble", "adoquin", "kocie", "setts", "bruk", "pflaster", "paves", "pave_", "sampietr", "paralele"})) return GameTexture::setts;
    if (has({"beton", "concrete", "hormigon"})) return GameTexture::concrete;
    if (has({"asph", "asfalt", "tarmac", "fahrbahn"})) return GameTexture::asphalt;
    if (has({"dach", "roof", "ziegel", "toit", "tetto", "techo", "telhado"})) return GameTexture::roof;
    if (has({"gras", "trawa", "rasen", "wiese", "cesped", "grama"})) return GameTexture::grass;
    if (has({"erde", "dirt", "soil", "schotter", "kies", "gravel", "ziemia", "tierra"})) return GameTexture::earth;
    if (has({"fassade", "facade", "fachada", "haus", "house", "front", "altbau", "neubau", "kamienica", "building"})) return GameTexture::front;
    return GameTexture::none;
}

void measure(const fs::path& file, GameTexture& t) {
    const auto kind = t.kind;
    t.kind = GameTexture::none;
    Image im = load_image(file);
    if (im.w < 64 || im.h < 64) return;
    t.w = im.w, t.h = im.h;
    im = half_image(std::move(im), 256);
    const int W = im.w, H = im.h;
    if (H < 16) return;
    const auto n = static_cast<std::size_t>(W) * static_cast<std::size_t>(H);
    std::vector<float> l(n);
    double c[3] = {};
    for (std::size_t i = 0; i < n; ++i) {
        const auto* p = &im.bgr[i * 3];
        for (std::size_t k = 0; k < 3; ++k) c[k] += p[k];
        l[i] = static_cast<float>(p[0] + p[1] + p[2]) / 3.f;
    }
    const double N = static_cast<double>(n);
    t.mean = {static_cast<float>(c[2] / N), static_cast<float>(c[1] / N), static_cast<float>(c[0] / N)};
    const float mid = (t.mean.r + t.mean.g + t.mean.b) / 3.f;
    if (mid < 18.f) return; // (a mask, or empty)
    const auto at = [&](int x, int y) { return l[static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)]; };
    double var = 0, dx = 0, dy = 0, sx = 0, sy = 0, block[4][4] = {};
    std::size_t paint = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = at(x, y);
            const auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)) * 3];
            var += static_cast<double>(v - mid) * (v - mid);
            block[y * 4 / H][x * 4 / W] += v;
            if (x) dx += std::fabs(v - at(x - 1, y));
            if (y) dy += std::fabs(v - at(x, y - 1));
            paint += (v > 185.f && v > mid * 1.5f) || (p[2] > 150 && p[1] > 105 && p[2] - p[0] > 80 && mid < 150.f);
        }
    for (int y = 0; y < H; ++y) sx += std::fabs(at(0, y) - at(W - 1, y));
    for (int x = 0; x < W; ++x) sy += std::fabs(at(x, 0) - at(x, H - 1));
    // a stripe along an edge (a gutter, the end of the paving) would come back at every turn
    double rim = 0;
    for (const int e : {0, 1, 2, 3}) {
        double m = 0;
        const int many = e < 2 ? H : W;
        for (int i = 0; i < many; ++i)
            for (int k = 0; k < 3; ++k) m += e == 0 ? at(k, i) : e == 1 ? at(W - 1 - k, i) : e == 2 ? at(i, k) : at(i, H - 1 - k);
        rim = (std::max)(rim, std::fabs(m / (3.0 * many) / mid - 1));
    }
    dx /= static_cast<double>(W - 1) * H, dy /= static_cast<double>(H - 1) * W, sx /= H, sy /= W;
    double uneven = 0;
    for (const auto& r : block)
        for (const double b : r) {
            const double d = b / (N / 16) / mid - 1;
            uneven += d * d / 16;
        }
    t.rough = static_cast<float>(std::sqrt(var / N) / mid);
    t.lines = static_cast<double>(paint) > (kind == GameTexture::sidewalk ? 0.012 : 0.006) * N;
    const bool stones = kind == GameTexture::setts || kind == GameTexture::sidewalk;
    t.repeats = sx < dx * 1.9 + 2 && sy < dy * 1.9 + 2 && std::sqrt(uneven) < (stones ? 0.11 : 0.08) && rim < (stones ? 0.16 : 0.10);
    if (kind == GameTexture::asphalt || kind == GameTexture::concrete) {
        // a patch, a pothole or a line comes back every few metres all over a crossing; a long sheet holds several pictures
        const auto thin = [&](const std::vector<double>& m) { // the most a row or column differs from those around it
            const int many = static_cast<int>(m.size());
            double worst = 0;
            for (int i = 0; i < many; ++i) {
                double around = 0;
                for (int k = -6; k <= 6; ++k) around += m[static_cast<std::size_t>(((i + k) % many + many) % many)] / 13;
                worst = (std::max)(worst, std::fabs(m[static_cast<std::size_t>(i)] - around) / mid);
            }
            return worst;
        };
        std::vector<double> col(static_cast<std::size_t>(W), 0.0), row(static_cast<std::size_t>(H), 0.0), cell(256, 0.0), in(256, 0.0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const double v = at(x, y);
                col[static_cast<std::size_t>(x)] += v / H, row[static_cast<std::size_t>(y)] += v / W;
                const auto c16 = static_cast<std::size_t>(y * 16 / H * 16 + x * 16 / W);
                cell[c16] += v, in[c16] += 1;
            }
        double patch = 0;
        for (std::size_t i = 0; i < cell.size(); ++i)
            if (in[i] > 0) patch = (std::max)(patch, std::fabs(cell[i] / in[i] / mid - 1));
        if ((std::max)(thin(col), thin(row)) > 0.045 || patch > 0.16 || t.w > t.h * 4 || t.h > t.w * 4) t.repeats = false;
    }
    // (stones too small to be told apart here: many of them, so many metres)
    t.metres = kind == GameTexture::setts ? 5.f : kind == GameTexture::sidewalk ? 3.2f : kind == GameTexture::front || kind == GameTexture::roof ? 4.f : 5.f;
    if (stones) { // how far apart its rows are: the first shift down at which it looks like itself again
        const int most = H / 3;
        std::vector<double> d(static_cast<std::size_t>(most) + 1, 0.0);
        double all = 0;
        for (int s = 4; s <= most; ++s) {
            double e = 0;
            for (int y = 0; y < H; y += 2)
                for (int x = 1; x < W; x += 3) e += std::fabs(at(x, y) - at(x, (y + s) % H));
            d[static_cast<std::size_t>(s)] = e, all += e;
        }
        all /= (std::max)(1, most - 3);
        for (int s = 6; s < most; ++s) {
            const auto i = static_cast<std::size_t>(s);
            if (d[i] >= all * 0.85 || d[i] > d[i - 1] || d[i] > d[i + 1]) continue;
            const double stone = kind == GameTexture::setts ? 0.13 : 0.30;
            t.metres = static_cast<float>((std::clamp)(stone * H / s, 1.0, kind == GameTexture::setts ? 6.0 : 3.2));
            break;
        }
    }
    t.kind = kind;
}

struct Kept {
    GameTextures all;
    std::uint64_t sign = 0; // of the add-ons there were
    bool whole = false;     // nothing was left to measure
};

std::uint64_t signature(const fs::path& root) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const char* top : kTops)
        for (fs::directory_iterator it(root / top, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            const std::string n = lower(utf8(it->path().filename()));
            if (n.rfind("feditor_", 0) == 0 || !it->is_directory(e2)) continue;
            v.push_back(top + ("/" + n) + std::to_string(it->last_write_time(e2).time_since_epoch().count()));
        }
    std::sort(v.begin(), v.end());
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& s : v)
        for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

fs::path list_file(const fs::path& root) { return root / ".feditor" / "texturas_juego.txt"; }

Kept read_list(const fs::path& root) {
    Kept k;
    std::ifstream in(list_file(root), std::ios::binary);
    std::string l;
    if (!in || !std::getline(in, l) || l.rfind(kHead, 0) != 0) return k;
    {
        std::istringstream f(l.substr(std::char_traits<char>::length(kHead)));
        int whole = 0;
        f >> whole >> k.sign;
        k.whole = whole != 0;
    }
    while (std::getline(in, l)) {
        while (!l.empty() && l.back() == '\r') l.pop_back();
        std::istringstream f(l);
        GameTexture t;
        int kind = -1, repeats = 0, lines = 0;
        if (!(f >> kind >> t.w >> t.h >> t.bytes >> t.mean.r >> t.mean.g >> t.mean.b >> t.rough >> t.metres >> repeats >> lines) || kind < -1 || kind >= GameTexture::kinds) continue;
        if (!std::getline(f >> std::ws, t.path) || t.path.empty() || t.path.find("..") != std::string::npos) continue;
        t.kind = static_cast<GameTexture::Kind>(kind), t.repeats = repeats != 0, t.lines = lines != 0;
        k.all.push_back(std::move(t));
    }
    return k;
}

void write_list(const fs::path& root, const Kept& k) {
    std::error_code ec;
    const fs::path file = list_file(root);
    fs::path part = file;
    part += L".part";
    fs::create_directories(file.parent_path(), ec);
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        o << kHead << ' ' << (k.whole ? 1 : 0) << ' ' << k.sign << '\n';
        for (const auto& t : k.all)
            o << static_cast<int>(t.kind) << ' ' << t.w << ' ' << t.h << ' ' << t.bytes << ' ' << t.mean.r << ' ' << t.mean.g << ' ' << t.mean.b << ' ' << t.rough << ' ' << t.metres << ' '
              << (t.repeats ? 1 : 0) << ' ' << (t.lines ? 1 : 0) << ' ' << t.path << '\n';
        if (!o) {
            o.close();
            fs::remove(part, ec);
            return;
        }
    }
    fs::rename(part, file, ec);
    if (ec) fs::remove(part, ec);
}

Kept make_list(const fs::path& root, const std::function<bool()>& stop) {
    const auto t0 = Clock::now();
    const auto over = [&](double s) { return (stop && stop()) || std::chrono::duration<double>(Clock::now() - t0).count() > s; };
    Kept k = read_list(root);
    const auto sign = signature(root);
    if (k.whole && k.sign == sign) return k;
    // The same picture lies in many add-ons: one of each name and size.
    std::set<std::pair<std::string, std::uint64_t>> have;
    std::error_code ec;
    std::erase_if(k.all, [&](const GameTexture& t) { return !fs::exists(root / fs::u8path(t.path), ec); });
    for (const auto& t : k.all) have.insert({lower(utf8(fs::u8path(t.path).filename())), t.bytes});
    GameTextures todo;
    bool cut = false;
    for (const char* top : kTops) {
        ec.clear();
        fs::recursive_directory_iterator it(root / top, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if (over(50)) {
                cut = true;
                break;
            }
            std::error_code e2;
            const std::string name = lower(utf8(it->path().filename()));
            if (it->is_directory(e2)) { // (not what Feditor made, nor the winter's)
                if (name.empty() || name[0] == '.' || name.rfind("feditor_", 0) == 0 || name.find("winter") != std::string::npos || it.depth() > 9) it.disable_recursion_pending();
                continue;
            }
            const auto dot = name.rfind('.');
            if (dot == std::string::npos) continue;
            const std::string e = name.substr(dot);
            if (e != ".bmp" && e != ".jpg" && e != ".jpeg" && e != ".png" && e != ".dds") continue;
            GameTexture t;
            t.kind = kind_of_name(name.substr(0, dot));
            if (t.kind == GameTexture::none) continue;
            t.bytes = it->file_size(e2);
            if (e2 || t.bytes < 6000 || t.bytes > (24u << 20) || !have.insert({name, t.bytes}).second) continue;
            t.path = utf8(it->path().lexically_relative(root));
            if (!t.path.empty()) todo.push_back(std::move(t));
        }
    }
    std::vector<char> done(todo.size(), 0);
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> v;
    for (int i = 0; i < 3; ++i)
        v.emplace_back([&] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
            for (std::size_t j; (j = next++) < todo.size() && !over(120);) {
                try {
                    measure(root / fs::u8path(todo[j].path), todo[j]);
                } catch (const std::exception&) {
                    todo[j].kind = GameTexture::none;
                }
                done[j] = 1;
            }
        });
    for (auto& t : v) t.join();
    int left = 0, of[GameTexture::kinds] = {};
    for (std::size_t j = 0; j < todo.size(); ++j)
        if (done[j]) k.all.push_back(std::move(todo[j]));
        else ++left;
    k.sign = sign, k.whole = !cut && left == 0;
    write_list(root, k);
    std::string s;
    for (const auto& t : k.all)
        if (t.kind != GameTexture::none && t.repeats && !t.lines) ++of[t.kind];
    for (const int n : of) s += ' ' + std::to_string(n);
    log::info("routegen: the game's textures: " + std::to_string(k.all.size()) + " looked at, " + std::to_string(left) + " left" + (cut ? " and folders" : "") +
              "; of use (asphalt, setts, concrete, earth, sidewalk, grass, front, roof):" + s);
    return k;
}

struct State {
    std::mutex mu; // held while the list is made
    fs::path root;
    std::shared_ptr<const GameTextures> all;
    std::atomic<bool> started{false};
};
State& state() { // (never destroyed: its thread may outlive the program's end)
    static State& s = *new State;
    return s;
}

// the same picture under another name?
bool alike(const GameTexture& a, const GameTexture& b) {
    return &a == &b || (std::fabs(a.mean.r - b.mean.r) + std::fabs(a.mean.g - b.mean.g) + std::fabs(a.mean.b - b.mean.b) < 4.f && std::fabs(a.rough - b.rough) < 0.012f);
}

} // namespace

std::shared_ptr<const GameTextures> game_textures(const fs::path& omsi_root, const std::function<bool()>& stop) {
    State& s = state();
    std::unique_lock<std::mutex> lk(s.mu, std::defer_lock);
    while (!lk.try_lock()) {
        if (stop && stop()) return std::make_shared<GameTextures>();
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
    }
    if (s.all && s.root == omsi_root) return s.all;
    Kept k = make_list(omsi_root, stop);
    auto all = std::make_shared<const GameTextures>(std::move(k.all));
    if (!stop || !stop()) s.root = omsi_root, s.all = all; // (cut short: gone on with the next time)
    return all;
}

void start_game_textures(const fs::path& omsi_root) {
    if (omsi_root.empty() || state().started.exchange(true)) return;
    std::thread([omsi_root] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        try {
            (void)game_textures(omsi_root);
        } catch (const std::exception& e) {
            log::warn(std::string("routegen: the game's textures: ") + e.what());
        }
    }).detach();
}

const GameTexture* nearest_game_texture(const GameTextures& all, GameTexture::Kind kind, Rgb want, const std::vector<const GameTexture*>& taken, float most) {
    const GameTexture* best = nullptr;
    float least = most;
    for (const auto& t : all) {
        if (t.kind != kind || !t.repeats || t.lines) continue;
        if (std::any_of(taken.begin(), taken.end(), [&](const GameTexture* q) { return alike(*q, t); })) continue;
        const float r = t.mean.r - want.r, g = t.mean.g - want.g, b = t.mean.b - want.b;
        float d = std::sqrt(r * r + g * g + b * b);
        if (t.w < 256 || t.h < 256) d += 16.f; // (blurred on the ground)
        if (t.rough < 0.015f) d += 25.f;       // (one plain colour)
        if (d < least) least = d, best = &t;
    }
    return best;
}

std::vector<GameRoof> game_roofs(const GameTextures& all) {
    std::vector<GameRoof> out;
    std::vector<const GameTexture*> had;
    for (const auto& t : all) {
        if (t.kind != GameTexture::roof || !t.repeats || t.lines || t.w < 128 || t.h < 128) continue;
        if (std::any_of(had.begin(), had.end(), [&](const GameTexture* q) { return alike(*q, t); })) continue;
        had.push_back(&t);
        GameRoof g;
        g.path = t.path;
        g.front.kind = LookFront::roof;
        g.front.sheet = static_cast<int>(out.size());
        g.front.w = t.w, g.front.h = t.h;
        g.front.height_m = t.metres, g.front.width_m = t.metres * static_cast<float>(t.w) / static_cast<float>(t.h);
        g.front.storeys = 1;
        g.front.r = static_cast<int>(t.mean.r), g.front.g = static_cast<int>(t.mean.g), g.front.b = static_cast<int>(t.mean.b);
        out.push_back(std::move(g));
    }
    return out;
}

} // namespace omsi::routegen
