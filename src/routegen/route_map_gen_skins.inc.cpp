// Part of route_map_gen.cpp: the buildings a survey has photographed (Footprint::skin): their own shape with their own
// pictures, in place of a house of ours. The pictures of some 100 m of street go together on one, so that the game
// draws them all at once.

namespace {

using P2 = V2d;

// A flat face cut into triangles by its corners (ears); up: its normal.
std::vector<std::array<int, 3>> cut_face(const std::vector<std::array<double, 3>>& p, std::array<double, 3>& up) {
    std::vector<std::array<int, 3>> out;
    const int n = static_cast<int>(p.size());
    up = {0, 0, 0};
    for (int i = 0, j = n - 1; i < n; j = i++) { // (Newell's)
        const auto &a = p[static_cast<std::size_t>(j)], &b = p[static_cast<std::size_t>(i)];
        up[0] += (a[1] - b[1]) * (a[2] + b[2]), up[1] += (a[2] - b[2]) * (a[0] + b[0]), up[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    const double l = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (n < 3 || l < 0.02) return out;
    for (double& c : up) c /= l;
    // seen along the axis it faces most, counter-clockwise
    const int ax = std::fabs(up[2]) >= std::fabs(up[0]) && std::fabs(up[2]) >= std::fabs(up[1]) ? 2 : std::fabs(up[0]) >= std::fabs(up[1]) ? 0 : 1;
    std::vector<P2> q;
    for (const auto& c : p) {
        P2 s = ax == 2 ? P2{c[0], c[1]} : ax == 0 ? P2{c[1], c[2]} : P2{c[2], c[0]};
        if (up[static_cast<std::size_t>(ax)] < 0) s.x = -s.x;
        q.push_back(s);
    }
    std::vector<int> left(static_cast<std::size_t>(n));
    std::iota(left.begin(), left.end(), 0);
    const auto at = [&](std::size_t i) { return q[static_cast<std::size_t>(left[i % left.size()])]; };
    while (left.size() > 3) {
        const std::size_t m = left.size();
        std::size_t ear = m;
        for (std::size_t i = 0; i < m && ear == m; ++i) {
            const P2 a = at(i + m - 1), b = at(i), c = at(i + 1);
            if (cross(b - a, c - b) <= 1e-9) continue;
            bool clear = true;
            for (std::size_t k = 0; k < m && clear; ++k) {
                if (k == i || k == (i + 1) % m || k == (i + m - 1) % m) continue;
                const P2 s = at(k);
                if (len(s - a) < 1e-6 || len(s - b) < 1e-6 || len(s - c) < 1e-6) continue; // (a hole cut open: the same corner twice)
                clear = !(cross(b - a, s - a) >= 0 && cross(c - b, s - b) >= 0 && cross(a - c, s - c) >= 0);
            }
            if (clear) ear = i;
        }
        if (ear == m) { // (three in a line, or it crosses itself)
            double least = 1e18;
            for (std::size_t i = 0; i < m; ++i)
                if (const double w = std::fabs(cross(at(i) - at(i + m - 1), at(i + 1) - at(i))); w < least) least = w, ear = i;
        }
        if (cross(at(ear) - at(ear + m - 1), at(ear + 1) - at(ear)) > 1e-6) out.push_back({left[(ear + m - 1) % m], left[ear], left[(ear + 1) % m]});
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(ear));
    }
    if (cross(at(1) - at(0), at(2) - at(1)) > 1e-6) out.push_back({left[0], left[1], left[2]});
    return out;
}

// A face of a building where it stands: its corners, its triangles, the way it looks.
struct CutFace {
    std::vector<std::array<double, 3>> p;
    std::vector<std::array<int, 3>> tris;
    std::array<double, 3> up{};
};

// Some surveys give buildings with their faces the wrong way round, all or some: OMSI does not draw a face from behind and
// they lost their walls. Only those buildings are touched, and only if it does them good.
bool turn_out(std::vector<CutFace>& cuts) {
    using Corner = std::array<float, 3>;
    std::vector<std::vector<std::array<Corner, 3>>> faces(cuts.size());
    std::size_t n = 0;
    for (std::size_t i = 0; i < cuts.size(); ++i)
        for (const auto& t : cuts[i].tris) {
            std::array<Corner, 3> c{};
            for (std::size_t k = 0; k < 3; ++k)
                for (std::size_t a = 0; a < 3; ++a) c[k][a] = static_cast<float>(cuts[i].p[static_cast<std::size_t>(t[k])][a]);
            faces[i].push_back(c);
            ++n;
        }
    const auto sides = [&](const std::vector<bool>& turned) {
        std::vector<o3d::Vertex> v;
        std::vector<std::uint32_t> idx;
        for (std::size_t i = 0; i < faces.size(); ++i)
            for (const auto& t : faces[i])
                for (const std::size_t k : {std::size_t{0}, std::size_t{turned[i] ? 2u : 1u}, std::size_t{turned[i] ? 1u : 2u}}) {
                    o3d::Vertex x{};
                    std::copy(t[k].begin(), t[k].end(), x.position);
                    idx.push_back(static_cast<std::uint32_t>(v.size()));
                    v.push_back(x);
                }
        const float still[3]{};
        o3d::FaceSidesMeter m;
        m.add(v.data(), v.size(), idx.data(), idx.size(), still);
        return m.measure();
    };
    const auto before = sides(std::vector<bool>(cuts.size(), false));
    if (!before.turned() || n > 2500) return false;
    const auto turn = o3d::faces_to_turn(faces);
    if (sides(turn).good <= before.good) return false;
    for (std::size_t i = 0; i < cuts.size(); ++i) {
        if (!turn[i]) continue;
        for (auto& t : cuts[i].tris) std::swap(t[1], t[2]);
        for (double& c : cuts[i].up) c = -c;
    }
    return true;
}

// An image made smaller (or as it is), each pixel the mean of those it covers.
Image shrunk(const Image& im, int w, int h) {
    if (w == im.w && h == im.h) return im;
    Image o;
    o.w = w, o.h = h, o.bgr.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int x0 = x * im.w / w, x1 = (std::max)(x0 + 1, (x + 1) * im.w / w), y0 = y * im.h / h, y1 = (std::max)(y0 + 1, (y + 1) * im.h / h);
            Rgb s{0, 0, 0};
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u) {
                    const Rgb c = im.at(u, v);
                    s.r += c.r, s.g += c.g, s.b += c.b;
                }
            const float n = static_cast<float>((x1 - x0) * (y1 - y0));
            auto* q = &o.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3];
            q[0] = static_cast<std::uint8_t>(s.b / n), q[1] = static_cast<std::uint8_t>(s.g / n), q[2] = static_cast<std::uint8_t>(s.r / n);
        }
    return o;
}

struct Sheet { // many pictures on one
    struct Spot {
        int x = 0, y = 0, w = 0, h = 0;
    };
    static constexpr int kGrey = 16, kEdge = 2; // the corner for faces nobody photographed; the rim round each picture
    int side = 0;
    std::vector<Spot> spots;
    // Where each goes, side by side in rows, at a scale at which all fit.
    explicit Sheet(const std::vector<Image>& all) {
        std::vector<std::size_t> order(all.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return all[a].h > all[b].h; });
        for (double scale = 1;; scale *= 0.88)
            for (side = scale < 1 ? 2048 : 256; side <= 2048; side *= 2) {
                spots.assign(all.size(), {});
                int x = kGrey, y = 0, row = kGrey;
                bool ok = true;
                for (const std::size_t i : order) {
                    if (!all[i].ok()) continue;
                    Spot& s = spots[i];
                    s.w = (std::clamp)(static_cast<int>(all[i].w * scale), 1, side - 2 * kEdge), s.h = (std::clamp)(static_cast<int>(all[i].h * scale), 1, side - 2 * kEdge);
                    if (x + s.w + 2 * kEdge > side) x = 0, y += row, row = 0;
                    s.x = x + kEdge, s.y = y + kEdge;
                    x += s.w + 2 * kEdge, row = (std::max)(row, s.h + 2 * kEdge);
                    if (y + row > side) { ok = false; break; }
                }
                if (ok || scale < 0.01) return;
            }
    }
    [[nodiscard]] Image draw(const std::vector<Image>& all) const {
        Image o;
        o.w = o.h = side, o.bgr.assign(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 3, 168);
        for (std::size_t i = 0; i < all.size(); ++i) {
            const Spot& s = spots[i];
            if (s.w <= 0) continue;
            const Image im = shrunk(all[i], s.w, s.h);
            for (int y = -kEdge; y < s.h + kEdge; ++y)
                for (int x = -kEdge; x < s.w + kEdge; ++x) {
                    const Rgb c = im.at(x, y); // (its rim goes on as its last pixel)
                    auto* q = &o.bgr[(static_cast<std::size_t>(s.y + y) * static_cast<std::size_t>(side) + static_cast<std::size_t>(s.x + x)) * 3];
                    q[0] = static_cast<std::uint8_t>(c.b), q[1] = static_cast<std::uint8_t>(c.g), q[2] = static_cast<std::uint8_t>(c.r);
                }
        }
        return o;
    }
};

} // namespace

// Downloads the pictures of the buildings that are built. One without them all is a house of ours, as the others.
void Gen::fetch_skins() {
    std::map<std::string, int> at;
    std::vector<std::string> all;
    int with = 0;
    for (auto& [k, v] : lots)
        for (auto& l : v)
            for (const auto& s : l.skins) {
                ++with;
                for (const auto& i : s->images)
                    if (at.try_emplace(i, static_cast<int>(all.size())).second) all.push_back(i);
            }
    if (all.empty()) return;
    const std::string stage = tr_lit("Esta zona tiene texturas reales de sus edificios: bajándolas");
    job.set(stage);
    const fs::path cache = opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir;
    const auto got = bring_pictures(all, cache, [&] { return job.cancelled(); }, [&](int n) {
        if (n % 20 == 0) job.edit([&](Snapshot& s) { s.stage = stage + " (" + std::to_string(n) + "/" + std::to_string(all.size()) + ")"; });
    });
    int have = 0, built = 0;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (!got[i].empty()) pictures[all[i]] = got[i], ++have;
    for (auto& [k, v] : lots)
        for (auto& l : v) {
            for (const auto& s : l.skins) {
                std::size_t n = 0;
                for (const auto& i : s->images) n += pictures.count(i);
                if (n * 10 < s->images.size() * 9) { l.skins.clear(); break; }
            }
            built += !l.skins.empty();
        }
    log::info("routegen: " + std::to_string(with) + " photographed buildings, " + std::to_string(have) + " of " + std::to_string(all.size()) + " pictures");
    if (built) job.note(tr_lit("Edificios con sus texturas reales: ") + std::to_string(built));
    else if (!job.cancelled()) job.note(tr_lit("No se pudieron bajar las texturas reales de los edificios: llevan las de Feditor"));
}

// Those of one cell of a tile, as one object.
void Gen::add_skins(map::MapTileData& t, const std::vector<const Lot*>& v, V2d c, double z0, double k, const std::string& stem) {
    std::map<std::string, int> at;
    std::vector<Image> images;
    for (const Lot* l : v)
        for (const auto& s : l->skins)
            for (const auto& i : s->images)
                if (at.try_emplace(i, static_cast<int>(images.size())).second) {
                    const auto it = pictures.find(i);
                    images.push_back(it == pictures.end() ? Image{} : half_image(load_image(fs::path(std::u8string(it->second.begin(), it->second.end()))), 1024));
                }
    const Sheet sheet(images);
    const std::string name = stem + ".dds";
    std::error_code ec;
    fs::create_directories(sco_dir / "texture", ec);
    if (!save_dds(sco_dir / "texture" / name, sheet.draw(images))) return;
    images.clear();
    o3d::WritableMesh m;
    int part = 0;
    const auto fresh = [&] {
        m = {};
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        mt.fixed.power = 5.f;
        mt.texture = name;
        m.materials.push_back(mt);
    };
    const auto finish = [&] {
        const std::string s = part++ ? stem + "_" + std::to_string(part) : stem;
        if (m.triangles.empty() || !write_house_sco(sco_dir, s, std::move(m), true)) return;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco_dir / (s + ".sco"))] = true;
        }
        put(t, sco_dir / (s + ".sco"), c, z0, 0, {}, 0, true);
    };
    fresh();
    int turned = 0;
    for (const Lot* l : v) {
        double lo = 1e9; // (its lowest point stands on the lowest ground along its walls)
        for (std::size_t i = 0; i < l->h.poly.size(); ++i) {
            const V2d a = l->h.poly[i], b = l->h.poly[(i + 1) % l->h.poly.size()];
            const int n = (std::max)(1, static_cast<int>(len(b - a) / 4.0));
            for (int q = 0; q < n; ++q) lo = (std::min)(lo, terrain(a + (b - a) * (static_cast<double>(q) / n)));
        }
        const double base = lo - z0 - 0.05;
        std::vector<CutFace> cuts; // (the building whole: its parts close one another)
        for (const auto& s : l->skins)
            for (const auto& f : s->faces) {
                CutFace& cut = cuts.emplace_back();
                for (const auto& q : f.p) {
                    const V2d w = (fr.to_plane(s->origin.first + q.la, s->origin.second + q.lo) - c) * k;
                    cut.p.push_back({w.x, w.y, base + q.z});
                }
                cut.tris = cut_face(cut.p, cut.up);
            }
        turned += turn_out(cuts);
        std::size_t cut_at = 0;
        for (const auto& s : l->skins)
            for (const auto& f : s->faces) {
                if (m.vertices.size() > 50000) finish(), fresh();
                const auto& [p, tris, up] = cuts[cut_at++];
                if (tris.empty() || (up[2] < -0.9 && std::all_of(f.p.begin(), f.p.end(), [](const Skin::Point& q) { return q.z < 0.3f; }))) continue; // (its floor)
                const Sheet::Spot* spot = f.image >= 0 ? &sheet.spots[static_cast<std::size_t>(at[s->images[static_cast<std::size_t>(f.image)]])] : nullptr;
                if (spot && spot->w <= 0) spot = nullptr;
                const bool tiled = spot && std::any_of(f.p.begin(), f.p.end(), [](const Skin::Point& q) { return q.u < -0.05f || q.u > 1.05f || q.v < -0.05f || q.v > 1.05f; });
                const auto first = static_cast<std::uint32_t>(m.vertices.size());
                for (std::size_t i = 0; i < p.size(); ++i) {
                    o3d::Vertex x{};
                    for (std::size_t j = 0; j < 3; ++j) x.position[j] = static_cast<float>(p[i][j]), x.normal[j] = static_cast<float>(up[j]);
                    double u = Sheet::kGrey * 0.5, w = u;
                    if (spot) { // (a picture repeated along the wall cannot be on the sheet: its middle colour then)
                        u = spot->x + (tiled ? 0.5 : (std::clamp)(static_cast<double>(f.p[i].u), 0.0, 1.0)) * spot->w;
                        w = spot->y + (tiled ? 0.5 : (std::clamp)(static_cast<double>(f.p[i].v), 0.0, 1.0)) * spot->h;
                    }
                    x.uv[0] = static_cast<float>(u / sheet.side), x.uv[1] = static_cast<float>(w / sheet.side);
                    m.vertices.push_back(x);
                }
                for (const auto& q : tris) m.triangles.push_back({first + static_cast<std::uint32_t>(q[0]), first + static_cast<std::uint32_t>(q[1]), first + static_cast<std::uint32_t>(q[2]), 0});
            }
    }
    finish();
    if (turned) log::info("routegen: " + stem + ": " + std::to_string(turned) + " buildings with their faces the wrong way round, turned");
}
