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
    if (low(p.extension().string()) == ".tga") return read_tga(p);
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
    const fs::path n = fs::path(name).filename();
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
    for (const auto& q : lanes) s.ways.push_back(q.way);
    return true;
}

std::vector<int> turned(std::vector<int> w) {
    std::reverse(w.begin(), w.end());
    for (int& k : w) k = 1 - k;
    return w;
}

} // namespace

std::shared_ptr<const SplinePack> SplinePack::read(const fs::path& root, const std::string& folder) {
    if (folder.empty() || folder.find("..") != std::string::npos) return nullptr;
    static std::mutex mu;
    static std::map<fs::path, std::shared_ptr<const SplinePack>> made;
    const fs::path dir = root / "Splines" / fs::path(std::u8string(folder.begin(), folder.end()));
    std::lock_guard<std::mutex> lk(mu);
    if (const auto it = made.find(dir); it != made.end()) return it->second;
    auto p = std::make_shared<SplinePack>();
    std::error_code ec;
    int seen = 0;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (low(it->path().extension().string()) != ".sli" || ++seen > 3000) continue;
        PackStreet s;
        if (read_street(it->path(), root, s)) p->all_.push_back(std::move(s));
    }
    std::sort(p->all_.begin(), p->all_.end(), [](const auto& a, const auto& b) { return a.file < b.file; }); // (the same one every time)
    log::info("routegen: spline pack " + folder + ": " + std::to_string(p->all_.size()) + " streets of use in " + std::to_string(seen) + " splines");
    std::shared_ptr<const SplinePack> r = p->all_.empty() ? nullptr : std::shared_ptr<const SplinePack>(std::move(p));
    return made[dir] = r;
}

const PackStreet* SplinePack::like(const std::vector<int>& ways, double width, bool& round, bool& mirror) const {
    const PackStreet* best = nullptr;
    double least = 1e9;
    std::vector<int> other = ways; // the same street where one drives on the other side
    std::reverse(other.begin(), other.end());
    for (const auto& s : all_) {
        const double w = s.right - s.left, k = w / width;
        if (s.ways.size() != ways.size() || k < 0.6 || k > 1.7) continue;
        const std::string name = low(s.file.stem().string());
        double cost = std::fabs(std::log(k)) * 10 + 0.01 * static_cast<double>(name.size());
        for (const char* odd : {"bus", "cross", "zebra", "park", "stop", "halt", "bridge", "bruecke", "tunnel", "tram", "gleis", "zone", "invis", "transition", "start", "end", "dirt", "gravel", "feldweg", "pflaster", "cobble"})
            if (name.find(odd) != std::string::npos) cost += 4;
        for (const bool m : {false, true})
            for (const bool r : {false, true}) {
                const auto want = m ? other : ways;
                if ((r ? turned(s.ways) : s.ways) != want) continue;
                const double c = cost + (m ? 6 : 0) + (r ? 0.1 : 0);
                if (c < least) least = c, best = &s, round = r, mirror = m;
            }
    }
    return best;
}

bool SplinePack::draw(const PackStreet& s, bool round, bool mirror, double length, int w, int h, const std::function<void(int, int, Rgb, float)>& put) {
    std::vector<PackPicture> pics;
    for (const auto& p : s.pictures) pics.push_back(p.empty() ? PackPicture{} : read_picture(p));
    for (const auto& t : s.strips)
        if (!t.clear && pics[static_cast<std::size_t>(t.picture)].w < 1) return false;
    const bool back = round != mirror; // (its left is our right)
    const double wide = s.right - s.left;
    for (std::size_t n = 0; n < s.strips.size(); ++n) {
        const auto& t = s.strips[n];
        const auto& q = pics[static_cast<std::size_t>(t.picture)];
        if (q.w < 1) continue;
        // (as many whole repeats as go into our length)
        const double times = t.along == 0 ? 0 : std::copysign((std::max)(1.0, std::round(std::fabs(t.along) * length)), t.along);
        constexpr int kSub = 2;
        for (int x = 0; x < w; ++x) {
            double us[kSub]{};
            bool in = false;
            for (int k = 0; k < kSub; ++k) {
                double a = (x + (k + 0.5) / kSub) / w;
                if (back) a = 1 - a;
                const double at = s.left + a * wide;
                in |= at >= t.x0 - 0.005 && at <= t.x1 + 0.005;
                const double b = (std::clamp)((at - t.x0) / (t.x1 - t.x0), 0.0, 1.0);
                us[k] = t.u0 + (t.u1 - t.u0) * b;
            }
            if (!in) continue;
            for (int y = 0; y < h; ++y) {
                double c[4]{};
                for (int ky = 0; ky < kSub; ++ky) {
                    double v = (y + (ky + 0.5) / kSub) / h;
                    if (round) v = 1 - v;
                    v *= times;
                    const double py = (v - std::floor(v)) * q.h - 0.5;
                    const int y0 = static_cast<int>(std::floor(py));
                    for (const double u : us) {
                        const double px = (u - std::floor(u)) * q.w - 0.5;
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
                put(x, y, {static_cast<float>(c[2] / c[3]), static_cast<float>(c[1] / c[3]), static_cast<float>(c[0] / c[3])}, static_cast<float>((std::min)(1.0, c[3] / (kSub * kSub))));
            }
        }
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
            ++looked, n += low(it->path().extension().string()) == ".sli";
        if (n >= 3) v.push_back(name);
    }
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return low(a) < low(b); });
    return v;
}

} // namespace omsi::routegen
