// Material maps of the textures (surface_maps.hpp).

#include "gfx/gl/gl_dx12_hooks.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"

#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/o3d/surface_maps.hpp"
#include "gfx/dx12/texture/internal.hpp"
#include "gfx/relief_finder.hpp"
#include "gfx/window_finder.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/surface_kind.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace omsi::gfx::dx12 {

namespace {

namespace fs = std::filesystem;
using MapFiles = HelloO3dRenderer::MaterialMapFiles;

// the generator's normals: slope = height difference to the next texel x relief level x this (pbr_maps.cpp)
constexpr float kSlopePerLevel = 1.15f;
constexpr float kSobel = 0.25f / 255.f; // its Sobel weights, on bytes
constexpr std::uint64_t kShapeBytes = 256ull << 20; // video memory for the shapes read out of the pictures
constexpr int kWaitingMaps = 6; // unpacked maps that may wait for the renderer (it takes one a frame)

std::wstring lower_w(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

// One texture, whatever its ending (.dds / .bmp of one picture) and the slashes and case of the path.
std::wstring map_key(const fs::path& p) {
    return lower_w((p.parent_path() / p.stem()).lexically_normal().generic_wstring());
}
// A season's texture (texture\Winter\x.dds): the plain one's folder, whose maps serve it too. Empty: not one.
fs::path season_base_folder(const fs::path& p) {
    const auto dir = p.parent_path();
    const std::wstring n = lower_w(dir.filename().wstring());
    for (const wchar_t* s : {L"spring", L"summer", L"summerdry", L"fall", L"winter", L"wintersnow", L"wintersnowfall"})
        if (n == s) return dir.parent_path();
    return {};
}

struct Packed {
    texture_detail::RgbaMipChain a; // normal xy, height, roughness
    texture_detail::RgbaMipChain b; // occlusion, metal (half size)
    float baked = 3.f;              // the relief level the normals were made with
    int depth = 0;                  // depth of that relief in 1/1024 of the texture
    bool height = false;
};

bool any_file(const MapFiles& f) {
    return !f.normal.empty() || !f.height.empty() || !f.orm.empty() || !f.occlusion.empty() || !f.roughness.empty() ||
           !f.metal.empty();
}
bool same_files(const MapFiles& a, const MapFiles& b) {
    return a.normal == b.normal && a.height == b.height && a.orm == b.orm && a.occlusion == b.occlusion &&
           a.roughness == b.roughness && a.metal == b.metal;
}

// Decodes the maps and packs them in two textures with their mips. The mips are averages of the data itself (not of
// colours), and where the averaged normals differ the roughness grows by as much: far away the relief turns into a
// duller surface instead of glittering.
std::optional<Packed> pack_maps(const MapFiles& f, std::uint32_t cap) {
    using Img = std::optional<CpuRgbaImage>;
    auto load = [](const fs::path& p) -> Img {
        if (p.empty()) return std::nullopt;
        Img i = load_image_cpu_rgba(p);
        if (i && (i->width == 0 || i->height == 0 || i->rgba.size() < static_cast<std::size_t>(i->width) * i->height * 4u))
            i.reset();
        return i;
    };
    const Img nrm = load(f.normal), hgt = load(f.height), orm = load(f.orm);
    const Img occ = orm ? Img{} : load(f.occlusion), rgh = orm ? Img{} : load(f.roughness), met = orm ? Img{} : load(f.metal);
    const CpuRgbaImage* first = nullptr;
    for (const Img* i : {&nrm, &hgt, &orm, &rgh, &occ, &met})
        if (!first && i->has_value()) first = &**i;
    if (!first) return std::nullopt;
    const std::uint32_t w = first->width, h = first->height;
    auto px = [w, h](const Img& i, std::uint32_t x, std::uint32_t y, int c) -> float {
        const std::uint32_t sx = i->width == w ? x : static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * i->width / w);
        const std::uint32_t sy = i->height == h ? y : static_cast<std::uint32_t>(static_cast<std::uint64_t>(y) * i->height / h);
        return static_cast<float>(i->rgba[(static_cast<std::size_t>(sy) * i->width + sx) * 4u + static_cast<std::size_t>(c)]);
    };
    // the height's slope as the generator takes it (Sobel, wrapping as the texture does), 0..1 per texel
    auto slope = [&](std::uint32_t x, std::uint32_t y, float& gx, float& gy) {
        const std::uint32_t l = (x + w - 1u) % w, r = (x + 1u) % w, u = (y + h - 1u) % h, d = (y + 1u) % h;
        const float lu = px(hgt, l, u, 0), mu = px(hgt, x, u, 0), ru = px(hgt, r, u, 0), lm = px(hgt, l, y, 0),
                    rm = px(hgt, r, y, 0), ld = px(hgt, l, d, 0), md = px(hgt, x, d, 0), rd = px(hgt, r, d, 0);
        gx = kSobel * (ru - lu + 2.f * (rm - lm) + rd - ld);
        gy = kSobel * (ld - lu + 2.f * (md - mu) + rd - ru);
    };
    auto unpack = [](float v) { // (128 is flat, as the generator and most programs round it)
        return (std::clamp)((v - 128.f) / 127.f, -1.f, 1.f);
    };

    Packed out;
    out.height = hgt.has_value();
    if (nrm && hgt && nrm->width == hgt->width && nrm->height == hgt->height) {
        double sn = 0.0, sh = 0.0;
        const std::uint32_t step = (std::max)(1u, (std::max)(w, h) / 512u);
        for (std::uint32_t y = 0; y < h; y += step)
            for (std::uint32_t x = 0; x < w; x += step) {
                const float nx = unpack(px(nrm, x, y, 0)), ny = unpack(px(nrm, x, y, 1));
                const float nz2 = (std::max)(1.f - nx * nx - ny * ny, 0.02f);
                float gx = 0.f, gy = 0.f;
                slope(x, y, gx, gy);
                sn += (nx * nx + ny * ny) / nz2;
                sh += gx * gx + gy * gy;
            }
        if (sh > 1e-9) out.baked = (std::clamp)(static_cast<float>(std::sqrt(sn / sh)) / kSlopePerLevel, 0.f, 7.f);
    }
    if (out.height)
        out.depth = (std::clamp)(static_cast<int>(std::lround(out.baked * kSlopePerLevel * 1024.f /
                                                              std::sqrt(static_cast<float>(w) * static_cast<float>(h)))),
                                 out.baked > 0.2f ? 1 : 0, 15);

    struct Texel {
        float nx = 0.f, ny = 0.f, nz = 1.f, h = 0.5f, r4 = 0.f, ao = 1.f, m = 0.f; // (r4: roughness ^ 4, what averages)
    };
    auto texel = [&](std::uint32_t x, std::uint32_t y) {
        Texel t;
        if (nrm) {
            t.nx = unpack(px(nrm, x, y, 0));
            t.ny = unpack(px(nrm, x, y, 1));
            t.nz = std::sqrt((std::max)(1.f - t.nx * t.nx - t.ny * t.ny, 0.f));
        } else if (hgt) {
            float gx = 0.f, gy = 0.f;
            slope(x, y, gx, gy);
            const float k = out.baked * kSlopePerLevel;
            const float inv = 1.f / std::sqrt((gx * gx + gy * gy) * k * k + 1.f);
            t.nx = -gx * k * inv;
            t.ny = -gy * k * inv;
            t.nz = inv;
        }
        if (hgt) t.h = px(hgt, x, y, 0) / 255.f;
        const float r = orm ? px(orm, x, y, 1) / 255.f : rgh ? px(rgh, x, y, 0) / 255.f : 0.85f;
        t.r4 = r * r * r * r;
        t.ao = orm ? px(orm, x, y, 0) / 255.f : occ ? px(occ, x, y, 0) / 255.f : 1.f;
        t.m = orm ? px(orm, x, y, 2) / 255.f : met ? px(met, x, y, 0) / 255.f : 0.f;
        return t;
    };
    auto to_byte = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 1.f) * 255.f + 0.5f); };
    auto put_a = [&](std::uint8_t* d, const Texel& t, bool averaged) {
        const float len = (std::max)(std::sqrt(t.nx * t.nx + t.ny * t.ny + t.nz * t.nz), 1e-4f);
        float r4 = t.r4;
        if (averaged) { // the spread of the normals under this texel, as roughness
            const float r = (std::min)(len, 0.9995f);
            const float kappa = (3.f * r - r * r * r) / (1.f - r * r);
            r4 = (std::min)(1.f, r4 + (std::min)(2.f / kappa, 0.5f));
        }
        d[0] = static_cast<std::uint8_t>((std::clamp)(t.nx / len * 127.f + 128.f, 1.f, 255.f) + 0.5f);
        d[1] = static_cast<std::uint8_t>((std::clamp)(t.ny / len * 127.f + 128.f, 1.f, 255.f) + 0.5f);
        d[2] = to_byte(t.h);
        d[3] = to_byte(std::sqrt(std::sqrt(r4)));
    };
    auto put_b = [&](std::uint8_t* d, const Texel& t) {
        d[0] = to_byte(t.ao);
        d[1] = to_byte(t.m);
        d[2] = 0;
        d[3] = 255;
    };
    std::uint32_t levels = 1;
    while (((std::max)(w, h) >> levels) > 0u) ++levels;
    std::uint32_t skip = 0;
    while (skip + 1u < levels && ((std::max)(w, h) >> skip) > (std::max)(cap, 1u)) ++skip;
    const std::uint32_t skip_b = (std::min)(skip + 1u, levels - 1u);
    auto dims = [w, h](std::uint32_t l, std::uint32_t& lw, std::uint32_t& lh) {
        lw = (std::max)(1u, w >> l);
        lh = (std::max)(1u, h >> l);
    };
    dims(skip, out.a.width, out.a.height);
    dims(skip_b, out.b.width, out.b.height);
    out.a.levels = levels - skip;
    out.b.levels = levels - skip_b;
    out.a.mips.resize(out.a.levels);
    out.b.mips.resize(out.b.levels);
    std::vector<Texel> cur, next;
    for (std::uint32_t l = 0; l < levels; ++l) {
        std::uint32_t lw = 1, lh = 1;
        dims(l, lw, lh);
        const std::size_t n = static_cast<std::size_t>(lw) * lh;
        if (l > 0) { // a box over the level above (the first one is read straight from the files)
            std::uint32_t pw = 1, ph = 1;
            dims(l - 1u, pw, ph);
            next.assign(n, Texel{});
            for (std::uint32_t y = 0; y < lh; ++y)
                for (std::uint32_t x = 0; x < lw; ++x) {
                    const std::uint32_t xs[2] = {(std::min)(x * 2u, pw - 1u), (std::min)(x * 2u + 1u, pw - 1u)};
                    const std::uint32_t ys[2] = {(std::min)(y * 2u, ph - 1u), (std::min)(y * 2u + 1u, ph - 1u)};
                    Texel s;
                    s.nz = s.h = s.ao = 0.f;
                    for (const std::uint32_t cy : ys)
                        for (const std::uint32_t cx : xs) {
                            const Texel t = l == 1u ? texel(cx, cy) : cur[static_cast<std::size_t>(cy) * pw + cx];
                            s.nx += 0.25f * t.nx;
                            s.ny += 0.25f * t.ny;
                            s.nz += 0.25f * t.nz;
                            s.h += 0.25f * t.h;
                            s.r4 += 0.25f * t.r4;
                            s.ao += 0.25f * t.ao;
                            s.m += 0.25f * t.m;
                        }
                    next[static_cast<std::size_t>(y) * lw + x] = s;
                }
            cur.swap(next);
        }
        std::vector<std::uint8_t>* const da = l >= skip ? &out.a.mips[l - skip] : nullptr;
        std::vector<std::uint8_t>* const db = l >= skip_b ? &out.b.mips[l - skip_b] : nullptr;
        if (!da && !db) continue;
        if (da) da->resize(n * 4u);
        if (db) db->resize(n * 4u);
        for (std::size_t i = 0; i < n; ++i) {
            const Texel t = l == 0 ? texel(static_cast<std::uint32_t>(i % lw), static_cast<std::uint32_t>(i / lw)) : cur[i];
            if (da) put_a(da->data() + i * 4u, t, l > 0);
            if (db) put_b(db->data() + i * 4u, t);
        }
    }
    return out;
}

// What the workers and the renderer share: it outlives the renderer while a job still runs.
struct MapJobs {
    using Names = std::shared_ptr<const std::unordered_set<std::wstring>>;
    struct Job {
        std::wstring key;
        std::uint32_t req = 0;
        fs::path texture;
        MapFiles files; // given (not saved yet); none: looked for beside the texture and in the folders
        std::vector<fs::path> folders;
        std::uint32_t cap = 2048;
        bool night = false; // texture is a night one: its windows are wanted
        fs::path day;       // the wall it belongs to
        bool shape = false; // the shape of `day` is wanted (texture: its night one, or empty)
        bool detect = true; // what the texture is decides whether it has any and how deep (surface_kind.hpp)
    };
    struct Result {
        std::wstring key;
        std::uint32_t req = 0;
        std::optional<Packed> maps;
        float deepest = 0.f; // metres its relief may go down; 0 not known, -1 none at all
        bool night = false, shape = false;
        std::optional<texture_detail::RgbaMipChain> windows; // or the shape
    };
    std::mutex mu;
    std::deque<Job> todo;
    std::vector<Result> done;
    int workers = 0;
    // the map files of each folder (lower case), listed once: thousands of textures lie in a few folders
    std::unordered_map<std::wstring, Names> dirs;
    std::uint32_t dirs_age = 0; // (a listing begun before the last reload is not kept)

    [[nodiscard]] int waiting() const { // (with mu held)
        int n = 0;
        for (const auto& r : done)
            if (r.maps || r.windows) ++n;
        return n;
    }

    Names list(const fs::path& dir) {
        const std::wstring k = lower_w(dir.generic_wstring());
        std::uint32_t age = 0;
        {
            std::lock_guard<std::mutex> lk(mu);
            if (const auto it = dirs.find(k); it != dirs.end()) return it->second;
            age = dirs_age;
        }
        auto names = std::make_shared<std::unordered_set<std::wstring>>();
        std::error_code ec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            std::wstring n = lower_w(it->path().filename().wstring());
            const auto dot = n.rfind(L'.');
            if (dot == std::wstring::npos) continue;
            const std::wstring_view stem = std::wstring_view(n).substr(0, dot);
            bool map = false;
            for (const wchar_t* s : {L"_nn", L"_height", L"_disp", L"_orm", L"_aa", L"_rr", L"_mm"}) map = map || stem.ends_with(s);
            if (map) names->insert(std::move(n));
        }
        std::lock_guard<std::mutex> lk(mu);
        if (age == dirs_age) dirs[k] = names;
        return names;
    }

    MapFiles look(const fs::path& texture, const std::vector<fs::path>& folders) {
        std::vector<fs::path> where{texture.parent_path()};
        if (auto b = season_base_folder(texture); !b.empty()) where.push_back(std::move(b));
        where.insert(where.end(), folders.begin(), folders.end());
        const std::wstring stem = lower_w(texture.stem().wstring());
        for (const auto& dir : where) {
            const Names names = list(dir);
            if (names->empty()) continue;
            auto pick = [&](const wchar_t* suffix) -> fs::path {
                for (const wchar_t* e : {L".png", L".dds", L".tga", L".bmp", L".jpg"})
                    if (const std::wstring n = stem + suffix + e; names->count(n) != 0) return dir / n;
                return {};
            };
            MapFiles f;
            f.normal = pick(L"_nn");
            f.height = pick(L"_height");
            if (f.height.empty()) f.height = pick(L"_disp");
            f.orm = pick(L"_orm");
            if (f.orm.empty()) {
                f.occlusion = pick(L"_aa");
                f.roughness = pick(L"_rr");
                f.metal = pick(L"_mm");
            }
            if (any_file(f)) return f;
        }
        return {};
    }
};

void map_worker(const std::shared_ptr<MapJobs>& sh) {
    for (;;) {
        MapJobs::Job j;
        {
            std::lock_guard<std::mutex> lk(sh->mu);
            // (enough unpacked for the renderer to take: it starts a worker again when it has)
            if (sh->todo.empty() || sh->waiting() >= kWaitingMaps) {
                --sh->workers;
                return;
            }
            j = std::move(sh->todo.front());
            sh->todo.pop_front();
        }
        MapJobs::Result r;
        r.key = j.key;
        r.req = j.req;
        r.night = j.night;
        r.shape = j.shape;
        if (j.shape) {
            try {
                const auto good = [](const std::optional<CpuRgbaImage>& i) {
                    return i && i->width > 0 && i->rgba.size() >= static_cast<std::size_t>(i->width) * i->height * 4u;
                };
                const auto day = load_image_cpu_rgba(j.day);
                const auto night = j.texture.empty() ? std::optional<CpuRgbaImage>{} : load_image_cpu_rgba(j.texture);
                if (good(day)) {
                    const int w = static_cast<int>(day->width), h = static_cast<int>(day->height);
                    const bool dark = good(night);
                    const int nw = dark ? static_cast<int>(night->width) : 0, nh = dark ? static_cast<int>(night->height) : 0;
                    std::vector<omsi::gfx::WindowRect> win;
                    if (dark) win = omsi::gfx::find_windows(night->rgba.data(), nw, nh, day->rgba.data(), w, h);
                    omsi::gfx::ReliefHint hint;
                    bool any = true;
                    if (j.detect) {
                        namespace sf = omsi::surface;
                        const auto look = sf::look_at(day->rgba.data(), w, h);
                        const auto v = sf::classify(omsi::path_utf8(j.day), &look, {.windows = !win.empty(), .cutout = false});
                        any = v.relief;
                        // (unknown: read as before. A wall of plaster with windows in it: its ledges, its windows)
                        if (v.kind != sf::Kind::Unknown) hint = {true, v.kind == sf::Kind::Cobbles || v.kind == sf::Kind::Stone, v.joints || !win.empty(), v.joint, v.uneven, v.grain, v.step};
                    }
                    omsi::gfx::ReliefMap m;
                    if (any) m = omsi::gfx::find_relief(day->rgba.data(), w, h, dark ? night->rgba.data() : nullptr, nw, nh, win, 0, hint);
                    if (m.width > 0) {
                        std::uint32_t levels = 1;
                        while (((std::max)(m.width, m.height) >> levels) > 0) ++levels;
                        r.windows = texture_detail::build_rgba_mip_chain(m.rgba.data(), static_cast<std::uint32_t>(m.width),
                                                                         static_cast<std::uint32_t>(m.height), 0, levels);
                        if (r.windows->mips.empty()) r.windows.reset();
                    }
                }
            } catch (...) { // (unreadable or no memory: it stays flat)
                r.windows.reset();
            }
            std::lock_guard<std::mutex> lk(sh->mu);
            sh->done.push_back(std::move(r));
            continue;
        }
        if (j.night) {
            try {
                if (const auto img = load_image_cpu_rgba(j.texture);
                    img && img->rgba.size() >= static_cast<std::size_t>(img->width) * img->height * 4u) {
                    const int w = static_cast<int>(img->width), h = static_cast<int>(img->height);
                    const auto find = [&](const CpuRgbaImage& n) {
                        if (const auto lit = omsi::gfx::find_windows(n.rgba.data(), w, h); lit.empty()) return lit;
                        const auto wall = load_image_cpu_rgba(j.day);
                        const bool ok = wall && wall->width > 0 && wall->rgba.size() >= static_cast<std::size_t>(wall->width) * wall->height * 4u;
                        return omsi::gfx::find_windows(n.rgba.data(), w, h, ok ? wall->rgba.data() : nullptr,
                                                       ok ? static_cast<int>(wall->width) : 0, ok ? static_cast<int>(wall->height) : 0);
                    };
                    if (auto m = omsi::gfx::window_map(find(*img), w, h); m.width > 0) {
                        auto& c = r.windows.emplace();
                        c.width = m.width;
                        c.height = m.height;
                        c.levels = 1;
                        c.mips.push_back(std::move(m.rgba));
                    }
                }
            } catch (...) { // (unreadable: it glows as it always did)
                r.windows.reset();
            }
            std::lock_guard<std::mutex> lk(sh->mu);
            sh->done.push_back(std::move(r));
            continue;
        }
        try {
            // the given ones, and what is missing there from the saved ones
            const MapFiles saved = sh->look(j.texture, j.folders);
            MapFiles f = j.files;
            if (f.normal.empty()) f.normal = saved.normal;
            if (f.height.empty()) f.height = saved.height;
            if (f.orm.empty()) {
                if (f.occlusion.empty() && f.roughness.empty() && f.metal.empty()) f.orm = saved.orm;
                if (f.occlusion.empty()) f.occlusion = saved.occlusion;
                if (f.roughness.empty()) f.roughness = saved.roughness;
                if (f.metal.empty()) f.metal = saved.metal;
            }
            if (any_file(f)) {
                r.maps = pack_maps(f, j.cap);
                const auto v = omsi::surface::classify(omsi::path_utf8(j.texture)); // (by its name: the maps are somebody's own work)
                // (no depth for what is flat; a name that only leans says nothing)
                r.deepest = v.sure < 0.6f ? 0.f : v.relief ? v.deepest : -1.f;
            }
        } catch (...) { // (unreadable or no memory: drawn without maps)
            r.maps.reset();
        }
        std::lock_guard<std::mutex> lk(sh->mu);
        sh->done.push_back(std::move(r));
    }
}

} // namespace

struct SurfaceMaps::State {
    struct Entry {
        fs::path texture;
        std::wstring base_key;        // of the plain texture, for a season's one
        std::uint32_t relief_key = 0; // the same name MaterialDrawBatch has (relief per texture)
        std::uint32_t req = 0;        // the newest request: older answers are dropped
        bool busy = false, ready = false;
        std::uint32_t home = 0; // two descriptors: the maps
        ComPtr<ID3D12Resource> a, b;
        std::uint64_t bytes = 0;
        float baked = 3.f;
        int depth = 0;
        bool height = false;
        float deepest = 0.f; // see MapJobs::Result
        std::vector<std::uint32_t> slots; // the materials' first slots that show this texture
    };
    struct Night { // what is read out of a wall and its night texture (there may be none): its windows, its shape
        ComPtr<ID3D12Resource> tex, shape;
        std::uint32_t home = 0, shape_home = 0;
        std::uint32_t req = 0, shape_req = 0;
        bool ready = false, shape_ready = false;
        bool shape_asked = false; // (or there is nothing in it)
        fs::path night, day;
        std::vector<std::uint32_t> slots;
    };
    struct Slot {
        Entry* e = nullptr;
        Night* night = nullptr;
        std::size_t hash = 0;    // of the path it was seen with
        std::uint32_t table = 0; // six descriptors, 0 = none yet
        std::uint32_t count = 2; // descriptors of its own table
    };
    std::shared_ptr<MapJobs> jobs = std::make_shared<MapJobs>();
    std::unordered_map<std::wstring, Entry> entries;
    std::unordered_map<std::wstring, Night> nights; // by the two paths
    std::vector<Slot> slots;
    std::vector<std::uint32_t> mapped; // slots that have a table
    std::vector<SurfaceMaps::Note> noted; // (tables no cache knows: their texture may be swapped in place)
    std::unordered_map<std::wstring, MapFiles> preview;
    std::vector<fs::path> folders;
    std::uint32_t next_req = 1;
    std::uint64_t bytes = 0;
    bool was_on = true, maps_shown = true, rooms_shown = true, shapes_shown = true, detect_shown = true;
    std::uint64_t shape_bytes = 0;
    // the walk over the texture cache, some keys a frame
    std::string cursor;
    bool walking = true;
    std::size_t seen_cache = 0, seen_variants = 0, note_i = 0;
    std::uint32_t seen_next = 0;
    std::uint64_t frame = 0;
    // copies of the materials' own descriptors, made again after one of them changed
    std::uint64_t own_sig = 0;
    std::size_t refresh_i = 0, refresh_left = 0;
};

namespace {

using MapState = SurfaceMaps::State;
using Renderer = HelloO3dRenderer::Impl;

MapState& map_state(Renderer& d) {
    if (!d.surf.st) d.surf.st = std::make_shared<MapState>();
    return *d.surf.st;
}

D3D12_CPU_DESCRIPTOR_HANDLE slot_cpu(Renderer& d, std::uint32_t slot) {
    return offset_cpu_handle(d.srv_heap->GetCPUDescriptorHandleForHeapStart(), d.srv_stride, kCbvDescriptorCount + slot);
}

float bind_flags(const Renderer& d, const MapState::Entry& e) {
    const int made = (std::clamp)(static_cast<int>(std::lround(e.baked)), 0, 7);
    int level = made;
    if (const auto it = d.relief_tex.find(e.relief_key); it != d.relief_tex.end()) level = it->second;
    // the slider scales what the maps were made with; at that level they show exactly as they are
    const float k = level == made ? 1.f : e.baked > 0.2f ? static_cast<float>(level) / e.baked : 0.f;
    const int strength = (std::clamp)(static_cast<int>(std::lround(k * 12.f)), 0, 31);
    const int depth = (std::clamp)(static_cast<int>(std::lround(static_cast<float>(e.depth) * k)), 0, 15);
    const bool told = d.gfx.surface_detect;
    const bool deep = e.height && depth > 0 && level > 0 && !(told && e.deepest < 0.f);
    // (how deep this kind of surface is, in 4 mm, at level 3; 0: 3 mm a level, whatever it is)
    const int most = told && e.deepest > 0.f ? (std::clamp)(static_cast<int>(std::lround(e.deepest * 250.f)), 1, 15) : 0;
    const int bits = 1 | (deep ? 2 : 0) | (strength << 2) | (depth << 7) | (level << 11) | (most << 15);
    return -static_cast<float>(bits);
}

// The material's own table again with the maps after it: t0 t1 t4 t5 are its own, t6 t7 the maps.
void fill_table(Renderer& d, MapState& s, std::uint32_t slot) {
    const auto& sl = s.slots[slot];
    for (std::uint32_t k = 0; k < 4u; ++k)
        omsi_gl_copy_descriptors(d.device, 1, slot_cpu(d, sl.table + k), slot_cpu(d, k < sl.count ? slot + k : 0u),
                                 D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (sl.count < 4u && sl.night && sl.night->ready) // (t5 is free where there is no transmap)
        omsi_gl_copy_descriptors(d.device, 1, slot_cpu(d, sl.table + 3u), slot_cpu(d, sl.night->home), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (std::uint32_t k = 0; k < 2u; ++k)
        omsi_gl_copy_descriptors(d.device, 1, slot_cpu(d, sl.table + 4u + k), slot_cpu(d, sl.e && sl.e->ready ? sl.e->home + k : 0u),
                                 D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    if (!(d.gfx.material_maps && sl.e && sl.e->ready) && sl.night && sl.night->shape_ready) // (maps made for it say it better)
        omsi_gl_copy_descriptors(d.device, 1, slot_cpu(d, sl.table + 4u), slot_cpu(d, sl.night->shape_home), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
}

// What a material with a table shows of it now (the settings, what is loaded).
void show_bind(Renderer& d, MapState& s, std::uint32_t slot) {
    auto& sl = s.slots[slot];
    auto& b = d.surf.bind[slot];
    const bool maps = d.gfx.material_maps && sl.e && sl.e->ready;
    b.rooms = d.gfx.window_rooms && sl.count < 4u && sl.night && sl.night->ready;
    // (relief 0 chosen for this texture in Herramientas > Relieve: the person knows better)
    const auto own = sl.e ? d.relief_tex.find(sl.e->relief_key) : d.relief_tex.end();
    b.shape = !maps && d.gfx.wall_shapes && sl.night && sl.night->shape_ready && !(d.gfx.surface_detect && own != d.relief_tex.end() && own->second == 0);
    b.flags = maps ? bind_flags(d, *sl.e) : 0.f;
    b.table = maps || b.rooms || b.shape ? offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, sl.table) : D3D12_GPU_DESCRIPTOR_HANDLE{};
}

bool take_slots(Renderer& d, std::uint32_t n, std::uint32_t& first) {
    // (full: these stay without maps. The last 64 are given out: light shafts, wet road, mirrors, scene copies)
    if (d.srv_next + n > kSrvDescriptorCount - 64u) return false;
    first = d.srv_next;
    d.srv_next += n;
    return true;
}

void attach_maps(Renderer& d, MapState& s, std::uint32_t slot) {
    auto& sl = s.slots[slot];
    if (!(sl.e && sl.e->ready) && !(sl.night && (sl.night->shape_ready || (sl.night->ready && sl.count < 4u)))) return;
    if (sl.table == 0) {
        std::uint32_t first = 0;
        if (!take_slots(d, 6u, first)) return;
        sl.table = first;
        s.mapped.push_back(slot);
    }
    fill_table(d, s, slot);
    if (d.surf.bind.size() < s.slots.size()) d.surf.bind.resize(s.slots.size());
    show_bind(d, s, slot);
    d.surf.on = true;
    scene_dirty_look(d, "material maps");
}

void detach_maps(Renderer& d, std::uint32_t slot) {
    if (slot >= d.surf.bind.size() || d.surf.bind[slot].table.ptr == 0) return;
    d.surf.bind[slot].table.ptr = 0;
    d.surf.bind[slot].rooms = d.surf.bind[slot].shape = false;
    scene_dirty_look(d, "material maps");
}

void drop_maps(Renderer& d, MapState& s, MapState::Entry& e) {
    // (frames under way still read them)
    if (e.a) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(e.a));
    if (e.b) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(e.b));
    e.a.Reset();
    e.b.Reset();
    s.bytes -= (std::min)(s.bytes, e.bytes);
    e.bytes = 0;
    e.ready = false;
}

void request_maps(MapState& s, const std::wstring& key, MapState::Entry& e, bool first) {
    MapJobs::Job j;
    j.key = key;
    j.req = e.req = s.next_req++;
    j.texture = e.texture;
    if (const auto it = s.preview.find(key); it != s.preview.end()) j.files = it->second;
    else if (const auto ib = s.preview.find(e.base_key); ib != s.preview.end()) j.files = ib->second;
    j.folders = s.folders;
    // as sharp as the colours: 256 px textures get maps of at most 512, and many maps smaller ones
    if (texture_max_edge() > 0) j.cap = (std::max)(512u, static_cast<std::uint32_t>(texture_max_edge()));
    else j.cap = s.bytes > (640ull << 20) ? 512u : s.bytes > (320ull << 20) ? 1024u : 2048u;
    e.busy = true;
    std::lock_guard<std::mutex> lk(s.jobs->mu);
    if (first) s.jobs->todo.push_front(std::move(j));
    else s.jobs->todo.push_back(std::move(j));
}

// Material table `slot` shows `texture`.
void see_material(Renderer& d, MapState& s, std::uint32_t slot, std::uint32_t count, const fs::path& texture, std::size_t hash) {
    if (slot == 0 || slot >= kSrvDescriptorCount || texture.empty()) return;
    if (s.slots.size() <= slot) s.slots.resize((std::max)(static_cast<std::size_t>(slot) + 1u, s.slots.size() * 2u));
    auto& sl = s.slots[slot];
    if (sl.e && sl.hash == hash) return;
    if (sl.e) { // another texture in the same place
        auto& v = sl.e->slots;
        v.erase(std::remove(v.begin(), v.end(), slot), v.end());
        sl.e = nullptr;
        detach_maps(d, slot);
    }
    sl.hash = hash;
    sl.count = count;
    const std::wstring key = map_key(texture);
    const auto [it, made] = s.entries.try_emplace(key);
    auto& e = it->second;
    if (made) {
        e.texture = texture;
        if (const auto b = season_base_folder(texture); !b.empty()) e.base_key = map_key(b / texture.filename());
        e.relief_key = relief_key_hash(relief_texture_key(texture));
        request_maps(s, key, e, false);
    }
    sl.e = &e; // (a node of the map: it does not move)
    e.slots.push_back(slot);
    if (e.ready) attach_maps(d, s, slot);
}

// The wall that material table `slot` shows, and the night texture it has at t4 (empty: none).
void see_night(Renderer& d, MapState& s, std::uint32_t slot, const fs::path& night, const fs::path& day) {
    if (slot >= s.slots.size()) return;
    auto& sl = s.slots[slot];
    const auto [it, made] = s.nights.try_emplace(lower_w(night.lexically_normal().generic_wstring() + L"|" + day.lexically_normal().generic_wstring()));
    auto& n = it->second;
    if (sl.night == &n) return;
    if (sl.night) std::erase(sl.night->slots, slot);
    sl.night = &n;
    n.slots.push_back(slot);
    if (made) {
        n.night = night;
        n.day = day;
    }
    if (made && !night.empty()) {
        MapJobs::Job j;
        j.key = it->first;
        j.req = n.req = s.next_req++;
        j.texture = night;
        j.day = day;
        j.night = true;
        std::lock_guard<std::mutex> lk(s.jobs->mu);
        s.jobs->todo.push_back(std::move(j));
    }
    if (n.ready || n.shape_ready) attach_maps(d, s, slot);
}

// A texture-cache key: "<albedo>#env#...", with "#night#..." and "#trans#..." after it where it has them.
void see_cache_key(Renderer& d, MapState& s, const std::string& key, D3D12_GPU_DESCRIPTOR_HANDLE gpu) {
    const auto at = key.find("#env#");
    if (at == std::string::npos || at == 0 || gpu.ptr <= d.srv_heap_gpu.ptr) return;
    if (key.rfind("__", 0) == 0 || key.rfind("vfs:", 0) == 0) return; // (plain colours; BeamNG)
    const auto slot = static_cast<std::uint32_t>((gpu.ptr - d.srv_heap_gpu.ptr) / d.srv_stride);
    const std::string_view name(key.data(), at);
    auto known = [&](std::size_t h) { return slot < s.slots.size() && s.slots[slot].e && s.slots[slot].hash == h; };
    const std::size_t name_hash = std::hash<std::string_view>{}(name);
    // a season puts another file of the same name in the same slot (any other name there is from before the slots
    // were given out again)
    const auto file = d.texture_slot_files.find(slot);
    const bool has_file = file != d.texture_slot_files.end() && !file->second.empty();
    const std::size_t file_hash = has_file ? std::hash<std::wstring_view>{}(file->second.native()) : name_hash;
    if (known(file_hash)) return;
    const auto utf8 = [](std::string_view s) { return fs::path(std::u8string(s.begin(), s.end())); }; // (the keys are path_utf8)
    const fs::path named = utf8(name);
    const bool own = has_file && relief_texture_key(file->second) == relief_texture_key(named);
    if (!own && known(name_hash)) return;
    const std::uint32_t count =
        key.find("#trans#", at) != std::string::npos ? 4u : key.find("#night#", at) != std::string::npos ? 3u : 2u;
    see_material(d, s, slot, count, own ? file->second : named, own ? file_hash : name_hash);
    // (with a transmap t5 is taken: its shape without the windows)
    see_night(d, s, slot, count == 3u ? utf8(std::string_view(key).substr(key.find("#night#", at) + 7u)) : fs::path{}, named);
}

} // namespace

void surface_maps_reset(HelloO3dRenderer::Impl& d) {
    d.surf.bind.clear();
    d.surf.notes.clear();
    d.surf.on = false;
    if (!d.surf.st) return;
    auto& s = *d.surf.st;
    for (auto& [k, e] : s.entries) drop_maps(d, s, e);
    s.slots.clear();
    s.entries.clear();
    for (auto& [k, n] : s.nights)
        for (ComPtr<ID3D12Resource>* const t : {std::addressof(n.tex), std::addressof(n.shape)})
            if (*t) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(*t));
    s.nights.clear();
    s.shape_bytes = 0;
    d.surf.near_by.clear();
    s.mapped.clear();
    s.noted.clear();
    s.cursor.clear();
    s.walking = true;
    s.seen_cache = s.seen_variants = s.note_i = s.refresh_i = s.refresh_left = 0;
    s.seen_next = 0;
    std::lock_guard<std::mutex> lk(s.jobs->mu);
    s.jobs->todo.clear();
    s.jobs->done.clear();
}

void surface_maps_reload(HelloO3dRenderer::Impl& d) {
    if (!d.surf.st) return;
    auto& s = *d.surf.st;
    {
        std::lock_guard<std::mutex> lk(s.jobs->mu);
        s.jobs->dirs.clear();
        ++s.jobs->dirs_age;
        s.jobs->todo.clear(); // (all of it is asked for again)
    }
    for (auto& [k, e] : s.entries) request_maps(s, k, e, false);
    std::lock_guard<std::mutex> lk(s.jobs->mu);
    for (auto& [k, n] : s.nights) {
        if (!n.shape_ready) n.shape_asked = false;
        if (!n.ready && !n.night.empty()) {
            MapJobs::Job j;
            j.key = k;
            j.req = n.req = s.next_req++;
            j.texture = n.night;
            j.day = n.day;
            j.night = true;
            s.jobs->todo.push_back(std::move(j));
        }
    }
}

// One set of maps on its way to the card: true when it was sent.
static bool upload_maps(HelloO3dRenderer::Impl& d, MapState& s, MapState::Entry& e, const Packed& p) {
    Dx12Texture ta{}, tb{};
    bool ok = false;
    try {
        ta = texture_detail::upload_rgba_mip_chain(d.device.Get(), d.upload_command_list.Get(), slot_cpu(d, e.home),
                                                   offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, e.home), p.a);
        tb = texture_detail::upload_rgba_mip_chain(d.device.Get(), d.upload_command_list.Get(), slot_cpu(d, e.home + 1u),
                                                   offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, e.home + 1u), p.b);
        ok = ta.valid && tb.valid;
    } catch (const std::exception& ex) {
        omsi::log::warn("material maps of " + omsi::path_utf8(e.texture) + ": " + ex.what());
    }
    // (closed in any case; not sent unless both are there: what it recorded goes away with this function)
    if (FAILED(d.upload_command_list->Close())) ok = false;
    drop_maps(d, s, e);
    if (!ok) return false;
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 fv = d.fence_value++;
    if (SUCCEEDED(d.queue->Signal(d.fence.Get(), fv))) d.pending_tex_upload_fence = fv;
    for (const auto& t : {ta, tb})
        if (t.upload_staging) d.texture_upload_scratch.push_back(t.upload_staging);
    e.a = ta.resource;
    e.b = tb.resource;
    e.baked = p.baked;
    e.depth = p.depth;
    e.height = p.height;
    for (const auto* c : {&p.a, &p.b})
        for (const auto& m : c->mips) e.bytes += m.size();
    s.bytes += e.bytes;
    e.ready = true;
    return true;
}

// One picture read out of a wall on its way to the card, to descriptor `home`.
static bool upload_one(HelloO3dRenderer::Impl& d, std::uint32_t home, ComPtr<ID3D12Resource>& tex, const texture_detail::RgbaMipChain& c) {
    Dx12Texture t{};
    try {
        t = texture_detail::upload_rgba_mip_chain(d.device.Get(), d.upload_command_list.Get(), slot_cpu(d, home),
                                                  offset_gpu_handle(d.srv_heap_gpu, d.srv_stride, home), c);
    } catch (const std::exception& ex) {
        omsi::log::warn(std::string("windows or shape of a wall: ") + ex.what());
    }
    if (FAILED(d.upload_command_list->Close()) || !t.valid) return false;
    ID3D12CommandList* lists[] = {d.upload_command_list.Get()};
    d.queue->ExecuteCommandLists(1, lists);
    const UINT64 fv = d.fence_value++;
    if (SUCCEEDED(d.queue->Signal(d.fence.Get(), fv))) d.pending_tex_upload_fence = fv;
    if (t.upload_staging) d.texture_upload_scratch.push_back(t.upload_staging);
    tex = t.resource;
    return true;
}

void HelloO3dRenderer::pump_surface_maps() {
    if (!impl_ || gl_ || omsi::gfx::gl::mirror::enabled()) return; // (the OpenGL picture has no material maps)
    auto& d = *impl_;
    if (!d.device || !d.queue || !d.fence || !d.srv_heap || d.srv_stride == 0) return;
    auto& s = map_state(d);
    if (!d.gfx.material_maps && !d.gfx.window_rooms && !d.gfx.wall_shapes) {
        if (s.was_on) {
            s.was_on = d.surf.on = false;
            scene_dirty(d, "material maps off");
        }
        return;
    }
    if (!s.was_on) {
        s.was_on = true;
        d.surf.on = !s.mapped.empty();
        scene_dirty(d, "material maps on");
    }
    if (s.maps_shown != d.gfx.material_maps || s.rooms_shown != d.gfx.window_rooms || s.shapes_shown != d.gfx.wall_shapes) {
        s.shapes_shown = d.gfx.wall_shapes;
        s.maps_shown = d.gfx.material_maps;
        s.rooms_shown = d.gfx.window_rooms;
        d.surf.levels_changed = true;
        scene_dirty(d, "material maps / rooms");
    }
    if (s.detect_shown != d.gfx.surface_detect) { // (every shape again, as its wall is next seen near; until then the old one)
        s.detect_shown = d.gfx.surface_detect;
        s.shape_bytes = 0;
        for (auto& [k, n] : s.nights) n.shape_asked = false;
        d.surf.levels_changed = true;
        scene_dirty(d, "surface detection");
    }
    ++s.frame;

    // --- which materials show which texture: a part of the cache each frame, all of it again when it changed
    std::uint64_t sig = 1469598103934665603ull;
    for (const std::uint64_t v : {static_cast<std::uint64_t>(d.late_textures.size()), static_cast<std::uint64_t>(d.season_rebind_cursor),
                                  static_cast<std::uint64_t>(d.season_rebind_queue.size()),
                                  static_cast<std::uint64_t>(d.retired_textures.size())})
        sig = (sig ^ v) * 1099511628211ull;
    const bool own_changed = sig != s.own_sig;
    s.own_sig = sig;
    if (!s.walking && (own_changed || d.texture_cache.size() != s.seen_cache || d.srv_next != s.seen_next || s.frame % 600u == 0u)) {
        s.walking = true;
        s.cursor.clear();
        s.seen_cache = d.texture_cache.size();
    }
    if (s.walking) {
        auto it = s.cursor.empty() ? d.texture_cache.begin() : d.texture_cache.upper_bound(s.cursor);
        for (int n = 0; n < 300 && it != d.texture_cache.end(); ++n) {
            see_cache_key(d, s, it->first, it->second);
            s.cursor = it->first;
            ++it;
        }
        if (it == d.texture_cache.end()) {
            s.walking = false;
            s.cursor.clear();
            s.seen_next = d.srv_next;
        }
    }
    auto see_note = [&](const SurfaceMaps::Note& n) {
        see_material(d, s, n.slot, n.count, n.texture, std::hash<std::wstring_view>{}(n.texture.native()));
    };
    for (auto& n : d.surf.notes) {
        see_note(n);
        s.noted.push_back(std::move(n));
    }
    d.surf.notes.clear();
    for (int k = 0; k < 16 && !s.noted.empty(); ++k) { // (a new picture put in the same slot)
        s.note_i = (s.note_i + 1u) % s.noted.size();
        auto& n = s.noted[s.note_i];
        const auto it = d.texture_slot_files.find(n.slot);
        if (it == d.texture_slot_files.end() || it->second.empty() || it->second == n.texture) continue;
        n.texture = it->second;
        see_note(n);
    }
    if (d.freetex_variants.size() != s.seen_variants) { // [matl_change] / repaint tables: "<slot>|<texture>"
        s.seen_variants = d.freetex_variants.size();
        for (const auto& [k, gpu] : d.freetex_variants) {
            const auto bar = k.find('|');
            if (bar == std::string::npos || bar + 1u >= k.size() || gpu.ptr <= d.srv_heap_gpu.ptr) continue;
            const std::string_view name = std::string_view(k).substr(bar + 1u);
            if (name[0] == 't' && name.find('|') != std::string_view::npos) continue; // (a night map's: "t1|...")
            const auto slot = static_cast<std::uint32_t>((gpu.ptr - d.srv_heap_gpu.ptr) / d.srv_stride);
            const std::size_t hash = std::hash<std::string_view>{}(name);
            if (slot < s.slots.size() && s.slots[slot].e) continue; // (known, or its material's own table)
            // (all four of its own: which of them it reads is in the material's flags)
            see_material(d, s, slot, 4u, fs::path(std::string(name)), hash);
        }
    }

    // --- the walls and streets seen near by get their shape (a few a frame, the newest first)
    if (d.gfx.wall_shapes && s.shape_bytes < kShapeBytes) {
        int left = 4;
        const std::size_t n_near = (std::min)(d.surf.near_by.size(), s.slots.size());
        for (std::size_t i = 0; i < n_near && left > 0; ++i) {
            if (d.surf.near_by[i] == 0) continue;
            d.surf.near_by[i] = 0;
            auto& sl = s.slots[i];
            if (!sl.night || sl.night->shape_asked || (sl.e && (sl.e->ready || sl.e->busy))) continue;
            auto& n = *sl.night;
            n.shape_asked = true;
            MapJobs::Job j;
            j.key = lower_w(n.night.lexically_normal().generic_wstring() + L"|" + n.day.lexically_normal().generic_wstring());
            j.req = n.shape_req = s.next_req++;
            j.texture = n.night;
            j.day = n.day;
            j.shape = true;
            j.detect = d.gfx.surface_detect;
            std::lock_guard<std::mutex> lk(s.jobs->mu);
            s.jobs->todo.push_front(std::move(j));
            --left;
        }
    }
    if (d.surf.near_by.size() < s.slots.size()) d.surf.near_by.resize(s.slots.size(), 0);

    // --- what the workers finished: every "none" at once, one set of maps a frame
    std::vector<MapJobs::Result> got;
    {
        std::lock_guard<std::mutex> lk(s.jobs->mu);
        auto& done = s.jobs->done;
        bool one = false;
        std::size_t keep = 0;
        for (std::size_t i = 0; i < done.size(); ++i) {
            const bool heavy = done[i].maps || done[i].windows;
            if (heavy && one) {
                if (keep != i) done[keep] = std::move(done[i]);
                ++keep;
                continue;
            }
            one = one || heavy;
            got.push_back(std::move(done[i]));
        }
        done.resize(keep);
    }
    for (auto& r : got) {
        if (r.night || r.shape) {
            const auto in = s.nights.find(r.key);
            if (in == s.nights.end() || (r.shape ? in->second.shape_req : in->second.req) != r.req) continue;
            auto& n = in->second;
            if (!r.windows) { // (nothing in it. A shape it had before the detection was switched goes)
                if (r.shape && n.shape_ready) {
                    n.shape_ready = false;
                    if (n.shape) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, std::move(n.shape));
                    n.shape.Reset();
                    for (const auto slot : n.slots) { detach_maps(d, slot); attach_maps(d, s, slot); }
                }
                continue;
            }
            auto& home = r.shape ? n.shape_home : n.home;
            if (home == 0) {
                std::uint32_t first = 0;
                if (!take_slots(d, 1u, first)) continue;
                home = first;
            }
            if (!d.upload_command_list || !d.upload_allocator || !try_reset_upload_allocator() ||
                FAILED(d.upload_command_list->Reset(d.upload_allocator.Get(), nullptr))) {
                std::lock_guard<std::mutex> lk(s.jobs->mu);
                s.jobs->done.insert(s.jobs->done.begin(), std::move(r));
                continue;
            }
            if (r.shape && n.shape) d.lod_graveyard.emplace_back(d.lod_frame_counter + 8u, n.shape); // (frames under way still read it)
            if (upload_one(d, home, r.shape ? n.shape : n.tex, *r.windows)) {
                (r.shape ? n.shape_ready : n.ready) = true;
                if (r.shape)
                    for (const auto& m : r.windows->mips) s.shape_bytes += m.size();
                for (const auto slot : n.slots) attach_maps(d, s, slot);
            }
            continue;
        }
        const auto it = s.entries.find(r.key);
        if (it == s.entries.end() || it->second.req != r.req) continue;
        auto& e = it->second;
        if (!r.maps) {
            e.busy = false;
            if (!e.ready) continue;
            drop_maps(d, s, e);
            for (const auto slot : e.slots) { detach_maps(d, slot); attach_maps(d, s, slot); } // (its windows stay)
            continue;
        }
        if (e.home == 0) {
            std::uint32_t first = 0;
            if (!take_slots(d, 2u, first)) {
                e.busy = false;
                continue;
            }
            e.home = first;
        }
        if (!d.upload_command_list || !d.upload_allocator || !try_reset_upload_allocator() ||
            FAILED(d.upload_command_list->Reset(d.upload_allocator.Get(), nullptr))) {
            std::lock_guard<std::mutex> lk(s.jobs->mu); // (every upload list in flight: the next frame)
            s.jobs->done.insert(s.jobs->done.begin(), std::move(r));
            continue;
        }
        e.busy = false;
        e.deepest = r.deepest;
        if (!upload_maps(d, s, e, *r.maps)) {
            for (const auto slot : e.slots) { detach_maps(d, slot); attach_maps(d, s, slot); } // (its windows stay)
            continue;
        }
        for (const auto slot : e.slots) attach_maps(d, s, slot);
        omsi::log::info("material maps: " + omsi::path_utf8(e.texture.filename()) + " " + std::to_string(r.maps->a.width) + "x" +
                        std::to_string(r.maps->a.height) + (e.height ? " +height" : "") + " relief " +
                        std::to_string(static_cast<int>(std::lround(e.baked))) + " materials " + std::to_string(e.slots.size()) +
                        " total " + std::to_string(s.bytes >> 20) + " MB");
    }

    // --- the materials' own descriptors changed under the copies (late textures, seasons, quality): copied again
    if (own_changed) s.refresh_left = s.mapped.size();
    const bool refreshing = s.refresh_left > 0;
    for (int n = refreshing ? 64 : 4; n > 0 && !s.mapped.empty(); --n) { // (a few every frame, whatever happened)
        s.refresh_i = (s.refresh_i + 1u) % s.mapped.size();
        const auto slot = s.mapped[s.refresh_i];
        if (slot < d.surf.bind.size() && s.slots[slot].table != 0 && d.surf.bind[slot].table.ptr != 0) fill_table(d, s, slot);
        if (s.refresh_left > 0 && --s.refresh_left == 0) break;
    }
    if (refreshing) scene_dirty_look(d, "material maps refresh");

    if (d.surf.levels_changed) {
        d.surf.levels_changed = false;
        for (const auto slot : s.mapped)
            if (slot < d.surf.bind.size() && s.slots[slot].table != 0) {
                fill_table(d, s, slot);
                show_bind(d, s, slot);
            }
    }

    // --- at most two workers, and only while there is something to do
    int start = 0;
    {
        std::lock_guard<std::mutex> lk(s.jobs->mu);
        const int want = s.jobs->waiting() >= kWaitingMaps ? 0 : static_cast<int>((std::min)(std::size_t{2}, s.jobs->todo.size()));
        for (; s.jobs->workers < want; ++start) ++s.jobs->workers;
    }
    for (; start > 0; --start)
        omsi::JobSystem::global().submit([jobs = s.jobs]() { map_worker(jobs); }, omsi::JobSystem::Priority::Low);
}

// ---- what the editor calls -------------------------------------------------------------------------------------------

void HelloO3dRenderer::set_material_map_preview(const std::vector<std::pair<std::filesystem::path, MaterialMapFiles>>& maps) {
    if (!impl_) return;
    auto& s = map_state(*impl_);
    std::unordered_map<std::wstring, MapFiles> now;
    for (const auto& [t, f] : maps)
        if (any_file(f)) now[map_key(t)] = f;
    now.swap(s.preview); // (now: what was shown before)
    auto files_of = [](const std::unordered_map<std::wstring, MapFiles>& m, const MapState::Entry& e,
                       const std::wstring& k) -> const MapFiles* {
        if (const auto it = m.find(k); it != m.end()) return &it->second;
        if (const auto it = m.find(e.base_key); it != m.end()) return &it->second;
        return nullptr;
    };
    for (auto& [k, e] : s.entries) {
        const MapFiles* const a = files_of(now, e, k);
        const MapFiles* const b = files_of(s.preview, e, k);
        if ((a || b) && !(a && b && same_files(*a, *b))) request_maps(s, k, e, true);
    }
}

void HelloO3dRenderer::reload_material_maps(const std::vector<std::filesystem::path>& textures) {
    if (!impl_) return;
    if (textures.empty()) return surface_maps_reload(*impl_);
    auto& s = map_state(*impl_);
    {
        std::lock_guard<std::mutex> lk(s.jobs->mu);
        s.jobs->dirs.clear();
        ++s.jobs->dirs_age;
    }
    std::unordered_set<std::wstring> keys;
    for (const auto& t : textures) keys.insert(map_key(t));
    for (auto& [k, e] : s.entries)
        if (keys.count(k) != 0 || (!e.base_key.empty() && keys.count(e.base_key) != 0)) request_maps(s, k, e, true);
}

void HelloO3dRenderer::set_material_map_folders(std::vector<std::filesystem::path> folders) {
    if (!impl_) return;
    auto& s = map_state(*impl_);
    if (s.folders == folders) return;
    s.folders = std::move(folders);
    if (!s.entries.empty()) surface_maps_reload(*impl_);
}

int HelloO3dRenderer::material_map_state(const std::filesystem::path& texture) const {
    if (!impl_ || !impl_->surf.st || !impl_->gfx.material_maps) return 0;
    const auto& s = *impl_->surf.st;
    const auto it = s.entries.find(map_key(texture));
    if (it == s.entries.end()) return 0;
    if (it->second.busy && s.preview.count(it->first) != 0) return 1;
    return it->second.ready ? 2 : 0;
}

int HelloO3dRenderer::material_map_level(const std::filesystem::path& texture) const {
    if (!impl_ || !impl_->surf.st) return -1;
    const auto& s = *impl_->surf.st;
    const auto it = s.entries.find(map_key(texture));
    if (it == s.entries.end() || !it->second.ready) return -1;
    return (std::clamp)(static_cast<int>(std::lround(it->second.baked)), 0, 7);
}

} // namespace omsi::gfx::dx12
