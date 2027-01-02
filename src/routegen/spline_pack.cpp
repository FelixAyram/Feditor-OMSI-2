// See spline_pack.hpp.
#include "routegen/spline_pack.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/spline_types.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

std::string low(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

PackPicture read_tga(const fs::path& p) {
    PackPicture o;
    std::ifstream in(p, std::ios::binary);
    std::string b{std::istreambuf_iterator<char>(in), {}};
    if (b.size() < 18) return o;
    const auto at = [&](std::size_t i) { return static_cast<int>(static_cast<unsigned char>(b[i])); };
    const int kind = at(2), w = at(12) + at(13) * 256, h = at(14) + at(15) * 256, bits = at(16), px = bits / 8;
    const bool packed = kind == 10 || kind == 11, grey = kind == 3 || kind == 11;
    if ((kind != 2 && kind != 3 && !packed) || w < 1 || h < 1 || w > 8192 || h > 8192 || (grey ? bits != 8 : bits != 24 && bits != 32)) return o;
    std::size_t i = 18 + static_cast<std::size_t>(at(0)) + static_cast<std::size_t>(at(1) ? (at(5) + at(6) * 256) * ((at(7) + 7) / 8) : 0);
    std::vector<std::uint8_t> v(static_cast<std::size_t>(w) * h * 4, 255);
    const std::size_t all = static_cast<std::size_t>(w) * h;
    std::size_t n = 0;
    const auto one = [&](std::size_t from) {
        for (int c = 0; c < 4; ++c) v[n * 4 + c] = c < 3 ? static_cast<std::uint8_t>(b[from + (grey ? 0 : c)]) : px == 4 ? static_cast<std::uint8_t>(b[from + 3]) : 255;
        ++n;
    };
    while (n < all) {
        if (!packed) {
            if (i + px > b.size()) return o;
            one(i), i += px;
            continue;
        }
        if (i >= b.size()) return o;
        const int k = at(i++), run = (k & 127) + 1;
        for (int q = 0; q < run && n < all; ++q) {
            if (i + px > b.size()) return o;
            one(i);
            if (!(k & 128)) i += px;
        }
        if (k & 128) i += px;
    }
    if (!(at(17) & 32)) // (from the bottom up)
        for (int y = 0; y < h / 2; ++y) std::swap_ranges(v.begin() + static_cast<std::ptrdiff_t>(y) * w * 4, v.begin() + static_cast<std::ptrdiff_t>(y + 1) * w * 4, v.begin() + static_cast<std::ptrdiff_t>(h - 1 - y) * w * 4);
    o.w = w, o.h = h, o.bgra = std::move(v);
    return o;
}

PackPicture read_picture(const fs::path& p) {
    if (low(omsi::path_utf8(p.extension())) == ".tga") return read_tga(p);
    PackPicture o;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) {
        IWICBitmapDecoder* d = nullptr;
        if (SUCCEEDED(f->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))) {
            IWICBitmapFrameDecode* fr = nullptr;
            IWICFormatConverter* cv = nullptr;
            UINT w = 0, h = 0;
            if (SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) &&
                SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(cv->GetSize(&w, &h)) && w && h && w <= 8192 && h <= 8192) {
                o.bgra.resize(static_cast<std::size_t>(w) * h * 4);
                if (SUCCEEDED(cv->CopyPixels(nullptr, w * 4, static_cast<UINT>(o.bgra.size()), o.bgra.data()))) o.w = static_cast<int>(w), o.h = static_cast<int>(h);
            }
            if (cv) cv->Release();
            if (fr) fr->Release();
            d->Release();
        }
        f->Release();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return o;
}

// The picture a spline names: in the texture folder beside it, or in the game's.
fs::path picture_of(const fs::path& sli, const fs::path& root, const std::string& name) {
    std::error_code ec;
    const fs::path n = text_path(name).filename();
    for (const fs::path& d : {sli.parent_path() / "texture", sli.parent_path().parent_path() / "texture", root / "Texture"}) {
        if (fs::is_regular_file(d / n, ec)) return d / n;
        for (const char* x : {".dds", ".bmp", ".tga", ".png", ".jpg"}) {
            fs::path q = d / n;
            if (fs::is_regular_file(q.replace_extension(x), ec)) return q;
        }
    }
    return {};
}

bool read_street(const fs::path& file, const fs::path& root, PackStreet& s) {
    const auto d = spline::load_sli(file);
    if (!d || d->only_editor || d->paths.empty()) return false;
    struct Lane { double x, w, z; int way; };
    std::vector<Lane> lanes;
    for (const auto& p : d->paths) {
        if (p.typ != 0) continue;
        if (p.direction != 0 && p.direction != 1) return false; // (both ways on one lane: not a street of ours)
        lanes.push_back({p.lateral, p.width > 1.5f && p.width < 6.f ? p.width : 3.0, p.height, p.direction});
    }
    if (lanes.empty() || lanes.size() > 8) return false;
    std::sort(lanes.begin(), lanes.end(), [](const Lane& a, const Lane& b) { return a.x < b.x; });
    for (std::size_t i = 1; i < lanes.size(); ++i)
        if (lanes[i].x - lanes[i - 1].x < 1.6) return false; // (two paths on the same lane: a branch, a bus' way in)
    const double z0 = lanes[0].z;
    for (const auto& l : lanes)
        if (std::fabs(l.z - z0) > 0.3) return false;
    // what lies level, no higher than the lanes
    std::vector<PackStreet::Strip> all;
    for (const auto& prof : d->profiles)
        for (std::size_t i = 0; i + 1 < prof.size(); ++i) {
            const auto *a = &prof[i], *b = &prof[i + 1];
            if (a->x > b->x) std::swap(a, b);
            const double wide = b->x - a->x, z = (a->z + b->z) * 0.5;
            const int m = a->material_id;
            if (wide < 0.02 || std::fabs(b->z - a->z) > 0.12 * wide + 0.02 || m < 0 || m >= static_cast<int>(d->textures.size())) continue;
            const bool clear = static_cast<std::size_t>(m) < d->texture_alpha.size() && d->texture_alpha[static_cast<std::size_t>(m)] != 0;
            all.push_back({a->x, b->x, z, a->uv_x, b->uv_x, a->y_tiling, m, clear});
        }
    const double base = [&] { // (its lanes may be given a little over the asphalt, or on it)
        double best = 1e9;
        for (const auto& t : all)
            if (!t.clear && t.x0 - 0.05 <= lanes[lanes.size() / 2].x && t.x1 + 0.05 >= lanes[lanes.size() / 2].x && std::fabs(t.z - z0) < std::fabs(best - z0)) best = t.z;
        return best;
    }();
    if (std::fabs(base - z0) > 0.5) return false;
    std::erase_if(all, [&](const PackStreet::Strip& t) { return t.z > base + 0.075 || t.z < base - 0.25; });
    // from the lanes out to where it ends
    double l = lanes.front().x, r = lanes.back().x;
    for (bool more = true; more;) {
        more = false;
        for (const auto& t : all) {
            if (t.clear) continue;
            if (t.x0 < l - 0.001 && t.x1 > l - 0.12) l = t.x0, more = true;
            if (t.x1 > r + 0.001 && t.x0 < r + 0.12) r = t.x1, more = true;
        }
    }
    // (verges and shoulders far out are not the street's: a lane and a half past the last lane's edge is the most)
    s.left = (std::max)(l, lanes.front().x - lanes.front().w / 2 - 4.5), s.right = (std::min)(r, lanes.back().x + lanes.back().w / 2 + 4.5);
    if (s.left > lanes.front().x - 0.9 || s.right < lanes.back().x + 0.9) return false;
    // (all of it covered between them)
    for (double x = s.left + 0.1; x < s.right - 0.05; x += 0.25)
        if (std::none_of(all.begin(), all.end(), [&](const auto& t) { return !t.clear && t.x0 <= x + 0.06 && t.x1 >= x - 0.06; })) return false;
    std::erase_if(all, [&](const PackStreet::Strip& t) { return t.x1 <= s.left || t.x0 >= s.right; });
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.clear != b.clear ? !a.clear : a.z < b.z; });
    std::map<int, int> kept;
    for (auto& t : all) {
        const auto [it, fresh] = kept.try_emplace(t.picture, static_cast<int>(s.pictures.size()));
        if (fresh) {
            const auto p = picture_of(file, root, d->textures[static_cast<std::size_t>(t.picture)]);
            if (p.empty() && !t.clear) return false;
            s.pictures.push_back(p);
        }
        t.picture = it->second;
    }
    s.file = file, s.strips = std::move(all);
    // halfway between two of them, and as far out again at the sides
    for (std::size_t i = 0; i <= lanes.size(); ++i) {
        const double half = lanes.size() < 2 ? 1e9 : (i == 0 ? lanes[1].x - lanes[0].x : lanes.back().x - lanes[lanes.size() - 2].x) / 2;
        s.edges.push_back(i == 0 ? (std::max)(s.left, lanes[0].x - half) : i == lanes.size() ? (std::min)(s.right, lanes.back().x + half) : (lanes[i - 1].x + lanes[i].x) / 2);
    }
    for (const auto& q : lanes) s.ways.push_back(q.way);
    return true;
}

// A sidewalk's level strip, with how far its picture reaches before it comes back.
bool read_walk(const fs::path& file, const fs::path& root, fs::path& picture, double& across, double& along) {
    const auto d = spline::load_sli(file);
    if (!d || d->only_editor) return false;
    for (const auto& p : d->paths) {
        if (p.typ != 1) continue;
        for (const auto& prof : d->profiles)
            for (std::size_t i = 0; i + 1 < prof.size(); ++i) {
                const auto &a = prof[i], &b = prof[i + 1];
                const double x0 = (std::min)(a.x, b.x), x1 = (std::max)(a.x, b.x), wide = x1 - x0, u = std::fabs(b.uv_x - a.uv_x), v = std::fabs(a.y_tiling);
                const int m = a.material_id;
                if (wide < 1.2 || p.lateral < x0 - 0.01 || p.lateral > x1 + 0.01 || std::fabs(b.z - a.z) > 0.05 * wide || std::fabs((a.z + b.z) / 2 - p.height) > 0.3) continue;
                if (u < 0.05 || v < 0.01 || m < 0 || m >= static_cast<int>(d->textures.size())) continue;
                if (static_cast<std::size_t>(m) < d->texture_alpha.size() && d->texture_alpha[static_cast<std::size_t>(m)] != 0) continue;
                picture = picture_of(file, root, d->textures[static_cast<std::size_t>(m)]);
                across = wide / u, along = 1 / v;
                return !picture.empty() && across > 0.3 && across < 12 && along > 0.3 && along < 12;
            }
    }
    return false;
}

// A pack's piece as it lies in our street: its lanes from our left, and which way they go there.
struct Laid {
    const PackStreet* s;
    bool round, mirror;
    [[nodiscard]] bool back() const { return round != mirror; } // (its left is our right)
    [[nodiscard]] int n() const { return static_cast<int>(s->ways.size()); }
    [[nodiscard]] int way(int i) const { return s->ways[static_cast<std::size_t>(back() ? n() - 1 - i : i)] ^ (round ? 1 : 0); }
    // a lane's two edges, the one to our left first
    [[nodiscard]] std::pair<double, double> lane(int i) const {
        const auto k = static_cast<std::size_t>(back() ? n() - 1 - i : i);
        return back() ? std::pair{s->edges[k + 1], s->edges[k]} : std::pair{s->edges[k], s->edges[k + 1]};
    }
    [[nodiscard]] double kerb(bool right) const { return right != back() ? s->right : s->left; }
};

double name_cost(const PackStreet& s, const PackWant& want) {
    const std::string name = low(omsi::path_utf8(s.file.stem()));
    const auto has = [&](std::initializer_list<const char*> l) { return std::any_of(l.begin(), l.end(), [&](const char* k) { return name.find(k) != std::string::npos; }); };
    double cost = 0.01 * static_cast<double>(name.size());
    for (const char* odd : {"cross", "zebra", "park", "stop", "halt", "tram", "gleis", "zone", "invis", "transition", "start", "end", "dirt", "gravel", "feldweg", "pflaster", "cobble"})
        if (name.find(odd) != std::string::npos) cost += 4;
    if (has({"bus"})) cost += want.bus ? -3 : 4;
    // a flyover's, a motorway's: solid lines at its sides
    const bool fast = has({"flyover", "corridor", "bridge", "bruecke", "viaduct", "tunnel", "highway", "motorway", "expressway", "autobahn", "autopista", "autostrad"});
    if (fast) cost += want.rank >= 3 ? -1.5 : 4;
    // the two ways of a busier street are kept apart by a solid line
    if (std::count(want.ways.begin(), want.ways.end(), 1) % static_cast<std::ptrdiff_t>(want.ways.size()) != 0 && has({"double", "solid", "doppel"})) cost += want.rank >= 2 ? -1 : 2;
    return cost;
}

} // namespace

PackPicture read_any_picture(const fs::path& file) { return read_picture(file); }

constexpr const char* kOwnRail = "f4_baranda_propia";
void lay_rail_picture(const fs::path& texture_dir, const fs::path& file) {
    std::error_code ec;
    if (read_picture(file).w < 1) {
        log::warn("routegen: the picture for the railings cannot be read");
        return;
    }
    fs::create_directories(texture_dir, ec);
    fs::copy_file(file, texture_dir / fs::path(kOwnRail).concat(low(omsi::path_utf8(file.extension()))), fs::copy_options::overwrite_existing, ec);
}
PackPicture own_rail(const fs::path& texture_dir) {
    std::error_code ec;
    for (const char* e : {".tga", ".png", ".dds", ".bmp", ".jpg", ".jpeg"})
        if (const auto f = texture_dir / (std::string(kOwnRail) + e); fs::exists(f, ec)) return read_picture(f);
    return {};
}

std::shared_ptr<const SplinePack> SplinePack::read(const fs::path& root, const std::string& folder) {
    if (const auto cut = folder.rfind('|'); cut != std::string::npos) { // (from the last one, each in front of those after it)
        std::shared_ptr<const SplinePack> chain = read(root, folder.substr(cut + 1));
        std::string rest = folder.substr(0, cut);
        while (!rest.empty()) {
            const auto c = rest.rfind('|');
            if (const auto one = read(root, c == std::string::npos ? rest : rest.substr(c + 1))) {
                auto p = std::make_shared<SplinePack>(*one);
                p->next_ = chain;
                chain = std::move(p);
            }
            rest = c == std::string::npos ? std::string() : rest.substr(0, c);
        }
        return chain;
    }
    if (folder.empty() || folder.find("..") != std::string::npos) return nullptr;
    static std::mutex mu;
    static std::map<fs::path, std::shared_ptr<const SplinePack>> made;
    const fs::path dir = root / "Splines" / fs::path(std::u8string(folder.begin(), folder.end()));
    std::lock_guard<std::mutex> lk(mu);
    if (const auto it = made.find(dir); it != made.end()) return it->second;
    auto p = std::make_shared<SplinePack>();
    std::error_code ec;
    int seen = 0;
    std::map<fs::path, Walk> walks;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (low(omsi::path_utf8(it->path().extension())) != ".sli" || ++seen > 3000) continue;
        PackStreet s;
        if (read_street(it->path(), root, s)) p->all_.push_back(std::move(s));
        Walk w;
        if (read_walk(it->path(), root, w.picture, w.across, w.along)) {
            auto& q = walks[w.picture];
            w.times = q.times + 1, q = w;
        }
    }
    for (const auto& [f, w] : walks)
        if (w.times > p->walk_.times) p->walk_ = w;
    std::sort(p->all_.begin(), p->all_.end(), [](const auto& a, const auto& b) { return a.file < b.file; }); // (the same one every time)
    log::info("routegen: spline pack " + folder + ": " + std::to_string(p->all_.size()) + " streets of use in " + std::to_string(seen) + " splines");
    std::shared_ptr<const SplinePack> r = p->all_.empty() ? nullptr : std::shared_ptr<const SplinePack>(std::move(p));
    return made[dir] = r;
}

PackFit SplinePack::like(const PackWant& want) const {
    PackFit f = like_own(want);
    return f.ok() || !next_ ? f : next_->like(want);
}

PackFit SplinePack::like_own(const PackWant& want) const {
    const int n = static_cast<int>(want.ways.size());
    if (n < 1) return {};
    // the best piece for our lanes first..first+k-1
    const auto best_for = [&](int first, int k, double& cost) {
        PackFit::Part best;
        cost = 1e9;
        for (const auto& s : all_) {
            const double named = name_cost(s, want);
            for (const bool m : {false, true})
                for (const bool r : {false, true}) {
                    const Laid l{&s, r, m};
                    const int has = l.n();
                    // ours, the one at each side its own; the ones between them again, or not all of them
                    std::vector<int> lanes;
                    for (int i = 0; i < k; ++i) lanes.push_back(i == 0 ? 0 : i == k - 1 ? has - 1 : (std::min)(i, (std::max)(1, has - 2)));
                    if (has != k) {
                        if (k < 2 || has < 2 || (k > has && has < 3) || std::abs(k - has) > 3) continue;
                        for (int i = 0; i < has; ++i)
                            if (l.way(i) != l.way(0)) lanes.clear(); // (where its ways part would be anywhere)
                        if (lanes.empty()) continue;
                    }
                    double wide = 0;
                    bool same = true;
                    for (int i = 0; i < k; ++i) {
                        const auto [a, b] = l.lane(lanes[static_cast<std::size_t>(i)]);
                        same = same && l.way(lanes[static_cast<std::size_t>(i)]) == want.ways[static_cast<std::size_t>(first + i)];
                        wide += std::fabs(b - a) / k;
                    }
                    const double q = wide / want.lane;
                    if (!same || q < 0.65 || q > 1.6) continue;
                    const double c = named + std::fabs(std::log(q)) * 10 + (m ? 6 : 0) + (r ? 0.1 : 0) + (has != k ? 3 + std::abs(has - k) : 0);
                    if (c < cost - 1e-9) cost = c, best = {&s, r, m, first, std::move(lanes)};
                }
        }
        return best;
    };
    PackFit f;
    double whole = 0;
    if (auto p = best_for(0, n, whole); p.s) f.parts.push_back(std::move(p));
    int turn = 1; // where the ways part
    while (turn < n && want.ways[static_cast<std::size_t>(turn)] == want.ways[0]) ++turn;
    if (turn < n && std::all_of(want.ways.begin() + turn, want.ways.end(), [&](int w) { return w != want.ways[0]; })) {
        double a = 0, b = 0;
        auto p = best_for(0, turn, a), q = best_for(turn, n - turn, b);
        if (p.s && q.s && (std::max)(a, b) + 3 < whole) f.parts = {std::move(p), std::move(q)};
    }
    f.bus = want.bus && f.ok() && std::any_of(f.parts.begin(), f.parts.end(), [](const auto& p) { return low(omsi::path_utf8(p.s->file.stem())).find("bus") != std::string::npos; });
    return f;
}

bool SplinePack::draw(const PackFit& f, const PackWant& want, double length, int w, int h, const std::function<void(int, int, Rgb, float)>& put) {
    if (!f.ok()) return false;
    const double wide = want.width();
    const int all = static_cast<int>(want.ways.size());
    std::vector<std::vector<PackPicture>> pics(f.parts.size());
    for (std::size_t k = 0; k < f.parts.size(); ++k) {
        for (const auto& p : f.parts[k].s->pictures) pics[k].push_back(p.empty() ? PackPicture{} : read_picture(p));
        for (const auto& t : f.parts[k].s->strips)
            if (!t.clear && pics[k][static_cast<std::size_t>(t.picture)].w < 1) return false;
    }
    for (std::size_t part = 0; part < f.parts.size(); ++part) {
        const auto& P = f.parts[part];
        const auto& s = *P.s;
        const Laid l{&s, P.round, P.mirror};
        const int n = static_cast<int>(P.lanes.size());
        // our place across (from the left kerb) as one across the pack's piece; NaN: another part's
        const auto theirs = [&](double x) {
            const double q = (x - want.before) / want.lane;
            const int i = static_cast<int>(std::floor(q));
            if ((i < P.first && P.first > 0) || (i >= P.first + n && P.first + n < all)) return std::nan("");
            const int k = (std::clamp)(i - P.first, 0, n - 1);
            const auto [a, b] = l.lane(P.lanes[static_cast<std::size_t>(k)]);
            const bool lone = n < 2;
            const double side = q - (P.first + k); // 0..1 in it; less, more: beside the street's first or last lane
            for (const bool right : {false, true}) {
                if (right ? k != n - 1 || P.first + n != all || (lone && side < 0.5) : k != 0 || P.first != 0 || (lone && side >= 0.5)) continue;
                const double room = right ? want.after : want.before, edge = right ? b : a, kerb = l.kerb(right), inner = right ? a : b;
                if (room < 0.05) { // (our lane goes up to the kerb: so does what they have beside theirs, a line as a rule)
                    const double from = lone ? (a + b) / 2 : inner, t = lone ? std::fabs(side - 0.5) * 2 : right ? side : 1 - side;
                    if (std::fabs(kerb - edge) < 0.8) return from + (kerb - from) * (std::clamp)(t, 0.0, 1.0);
                    break;
                }
                const double out = right ? side - 1 : -side; // (lanes)
                if (out <= 0) break;
                const double m = out * want.lane, theirs_ = std::fabs(kerb - edge), dir = kerb < edge || (kerb == edge && edge < inner) ? -1 : 1;
                if (theirs_ > room * 0.6) return edge + dir * (std::min)(m / room, 1.0) * theirs_;
                // no room for parked cars there: the lane's own asphalt again, back and forth between its lines
                const double span = std::fabs(b - a) * 0.6, z = std::fmod(m, 2 * span);
                return edge - dir * (std::fabs(b - a) * 0.2 + (z < span ? z : 2 * span - z));
            }
            return a + (b - a) * (std::clamp)(side, 0.0, 1.0);
        };
        constexpr int kSub = 2;
        std::vector<double> at(static_cast<std::size_t>(w) * kSub);
        for (std::size_t i = 0; i < at.size(); ++i) at[i] = theirs((static_cast<double>(i) + 0.5) / kSub / w * wide);
        for (const auto& t : s.strips) {
            const auto& q = pics[part][static_cast<std::size_t>(t.picture)];
            if (q.w < 1) continue;
            // (as many whole repeats as go into our length)
            const double times = t.along == 0 ? 0 : std::copysign((std::max)(1.0, std::round(std::fabs(t.along) * length)), t.along);
            for (int x = 0; x < w; ++x) {
                double us[kSub]{};
                int in = 0;
                for (int k = 0; k < kSub; ++k) {
                    const double a = at[static_cast<std::size_t>(x * kSub + k)];
                    if (!(a >= t.x0 - 0.005 && a <= t.x1 + 0.005)) continue;
                    us[in++] = t.u0 + (t.u1 - t.u0) * (std::clamp)((a - t.x0) / (t.x1 - t.x0), 0.0, 1.0);
                }
                if (!in) continue;
                for (int y = 0; y < h; ++y) {
                    double c[4]{};
                    for (int ky = 0; ky < kSub; ++ky) {
                        double v = (y + (ky + 0.5) / kSub) / h;
                        if (P.round) v = 1 - v;
                        v *= times;
                        const double py = (v - std::floor(v)) * q.h - 0.5;
                        const int y0 = static_cast<int>(std::floor(py));
                        for (int iu = 0; iu < in; ++iu) {
                            const double u = us[iu], px = (u - std::floor(u)) * q.w - 0.5;
                            const int x0 = static_cast<int>(std::floor(px));
                            for (int j = 0; j < 2; ++j)
                                for (int i = 0; i < 2; ++i) {
                                    const double g = (i ? px - x0 : 1 - (px - x0)) * (j ? py - y0 : 1 - (py - y0));
                                    const auto* p = &q.bgra[(static_cast<std::size_t>((y0 + j + q.h) % q.h) * q.w + static_cast<std::size_t>((x0 + i + q.w) % q.w)) * 4];
                                    const double a = t.clear ? p[3] / 255.0 : 1.0;
                                    c[0] += g * a * p[0], c[1] += g * a * p[1], c[2] += g * a * p[2], c[3] += g * a;
                                }
                        }
                    }
                    if (c[3] < 0.02) continue;
                    // (half of it another strip's: what was laid there first stays under it, never what lies under the pack)
                    put(x, y, {static_cast<float>(c[2] / c[3]), static_cast<float>(c[1] / c[3]), static_cast<float>(c[0] / c[3])},
                        static_cast<float>((std::min)(1.0, c[3] / (kSub * (t.clear ? kSub : in)))));
                }
            }
        }
    }
    return true;
}

bool SplinePack::draw_walk(double metres, int px, const std::function<void(int, int, Rgb)>& put) const {
    if (walk_.times < 1) return next_ && next_->draw_walk(metres, px, put);
    const auto q = read_picture(walk_.picture);
    if (q.w < 1) return next_ && next_->draw_walk(metres, px, put);
    const double nu = (std::max)(1.0, std::round(metres / walk_.across)), nv = (std::max)(1.0, std::round(metres / walk_.along));
    const int su = (std::max)(1, static_cast<int>(std::ceil(q.w * nu / px))), sv = (std::max)(1, static_cast<int>(std::ceil(q.h * nv / px)));
    for (int y = 0; y < px; ++y)
        for (int x = 0; x < px; ++x) {
            double c[3]{};
            for (int j = 0; j < sv; ++j)
                for (int i = 0; i < su; ++i) {
                    const int a = static_cast<int>((x + (i + 0.5) / su) / px * nu * q.w) % q.w, b = static_cast<int>((y + (j + 0.5) / sv) / px * nv * q.h) % q.h;
                    for (int k = 0; k < 3; ++k) c[k] += q.bgra[(static_cast<std::size_t>(b) * q.w + static_cast<std::size_t>(a)) * 4 + static_cast<std::size_t>(k)];
                }
            const double n = su * sv;
            put(x, y, {static_cast<float>(c[2] / n), static_cast<float>(c[1] / n), static_cast<float>(c[0] / n)});
        }
    return true;
}

std::vector<std::string> spline_packs(const fs::path& root) {
    std::vector<std::string> v;
    std::error_code ec;
    for (const auto& d : fs::directory_iterator(root / "Splines", ec)) {
        if (!d.is_directory(ec)) continue;
        const std::string name = path_utf8(d.path().filename());
        if (low(name).rfind("feditor_", 0) == 0) continue;
        int n = 0, looked = 0;
        std::error_code e2;
        for (auto it = fs::recursive_directory_iterator(d.path(), fs::directory_options::skip_permission_denied, e2); !e2 && it != fs::recursive_directory_iterator() && n < 3 && looked < 4000; it.increment(e2))
            ++looked, n += low(omsi::path_utf8(it->path().extension())) == ".sli";
        if (n >= 3) v.push_back(name);
    }
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return low(a) < low(b); });
    return v;
}

} // namespace omsi::routegen
