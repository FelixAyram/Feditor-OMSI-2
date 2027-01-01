// Part of footprints.cpp: the world's land cover out of Overture's "base" tiles (land_cover.hpp), with the same archive and
// the same vector tiles as its buildings.
#include "routegen/land_cover.hpp"

namespace omsi::routegen {

namespace {

struct Patch {
    std::vector<Ring> rings;
    Land land = Land::none;
    int order = 0; // the lowest lies on top
};

// A patch over what is there: whole points inside its rings, by the even-odd rule (its holes are rings too).
void fill(const Patch& t, std::int64_t extent, std::vector<std::uint8_t>& out) {
    constexpr int S = LandCover::kSide;
    const double k = static_cast<double>(S) / static_cast<double>(extent);
    std::vector<std::vector<float>> cross(static_cast<std::size_t>(S));
    for (const Ring& r : t.rings)
        for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
            double x0 = static_cast<double>(r[j].first) * k, y0 = static_cast<double>(r[j].second) * k, x1 = static_cast<double>(r[i].first) * k, y1 = static_cast<double>(r[i].second) * k;
            if (y0 == y1) continue;
            if (y0 > y1) std::swap(x0, x1), std::swap(y0, y1);
            const int from = (std::max)(0, static_cast<int>(std::ceil(y0 - 0.5))), to = (std::min)(S - 1, static_cast<int>(std::ceil(y1 - 0.5)) - 1);
            for (int y = from; y <= to; ++y) cross[static_cast<std::size_t>(y)].push_back(static_cast<float>(x0 + (x1 - x0) * (y + 0.5 - y0) / (y1 - y0)));
        }
    for (int y = 0; y < S; ++y) {
        auto& c = cross[static_cast<std::size_t>(y)];
        std::sort(c.begin(), c.end());
        for (std::size_t i = 0; i + 1 < c.size(); i += 2) {
            const int from = (std::max)(0, static_cast<int>(std::ceil(c[i] - 0.5f))), to = (std::min)(S - 1, static_cast<int>(std::ceil(c[i + 1] - 0.5f)) - 1);
            for (int x = from; x <= to; ++x) out[static_cast<std::size_t>(y) * S + static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(t.land);
        }
    }
}

} // namespace

Land land_named(const std::string& s) {
    if (s == "forest" || s == "mangrove") return Land::forest;
    if (s == "shrub") return Land::shrub;
    if (s == "grass" || s == "moss") return Land::grass;
    if (s == "crop") return Land::crop;
    if (s == "wetland") return Land::wetland;
    if (s == "barren" || s == "desert") return Land::barren;
    if (s == "urban") return Land::urban;
    if (s == "snow" || s == "glacier") return Land::snow;
    if (s == "sand") return Land::sand;
    if (s == "rock") return Land::rock;
    return Land::none; // ("land": a whole continent; "tree": a point)
}

std::vector<std::uint8_t> read_land(const std::vector<std::uint8_t>& b) {
    std::vector<std::uint8_t> out;
    std::vector<std::pair<std::int64_t, Patch>> list; // with the extent of its layer
    const std::uint8_t *p = b.data(), *end = p + b.size();
    for (Field l; field(p, end, l);) {
        if (l.no != 3 || l.type != 2) continue;
        std::string name;
        std::vector<std::string> keys;
        std::vector<Value> values;
        std::vector<Field> raw;
        std::int64_t extent = 4096;
        const std::uint8_t* q = l.p;
        for (Field f; field(q, l.end, f);) {
            if (f.no == 1 && f.type == 2) name.assign(reinterpret_cast<const char*>(f.p), static_cast<std::size_t>(f.end - f.p));
            else if (f.no == 2 && f.type == 2) raw.push_back(f);
            else if (f.no == 3 && f.type == 2) keys.emplace_back(reinterpret_cast<const char*>(f.p), static_cast<std::size_t>(f.end - f.p));
            else if (f.no == 4 && f.type == 2) values.push_back(value_of(f.p, f.end));
            else if (f.no == 5 && f.type == 0) extent = (std::max)(std::int64_t{1}, static_cast<std::int64_t>(f.n));
        }
        const bool mapped = name == "land"; // (OpenStreetMap's: over what the satellite makes out)
        if (!mapped && name != "land_cover") continue;
        for (const Field& r : raw) {
            Patch t;
            std::uint64_t kind = 0;
            const std::uint8_t* s = r.p;
            for (Field f; field(s, r.end, f);) {
                if (f.no == 3 && f.type == 0) kind = f.n;
                else if (f.no == 4 && f.type == 2) t.rings = rings_of(f.p, f.end);
                else if (f.no == 2 && f.type == 2) {
                    std::uint64_t k = 0, v = 0;
                    for (const std::uint8_t* a = f.p; a < f.end && varint(a, f.end, k) && varint(a, f.end, v);) {
                        if (k >= keys.size() || v >= values.size()) continue;
                        const auto& key = keys[static_cast<std::size_t>(k)];
                        const auto& val = values[static_cast<std::size_t>(v)];
                        if (key == "subtype") t.land = land_named(val.s);
                        else if (key == "cartography")
                            if (const auto at = val.s.find("\"sort_key\":"); at != std::string::npos) t.order = std::atoi(val.s.c_str() + at + 11);
                    }
                }
            }
            if (kind != 3 || t.rings.empty() || t.land == Land::none) continue;
            t.order = mapped ? -1000 : (std::clamp)(t.order, -999, 1000000);
            list.push_back({extent, std::move(t)});
        }
    }
    if (list.empty()) return out;
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& c) { return a.second.order > c.second.order; });
    out.assign(static_cast<std::size_t>(LandCover::kSide) * LandCover::kSide, 0);
    for (const auto& [extent, t] : list) fill(t, extent, out);
    return out;
}

Land LandCover::at(double lat, double lon) const {
    const double n = static_cast<double>(1 << kZoom), x = (lon + 180) / 360 * n, y = (1 - std::asinh(std::tan(lat * kPi_ / 180)) / kPi_) / 2 * n;
    const int tx = static_cast<int>(std::floor(x)), ty = static_cast<int>(std::floor(y));
    const auto it = tiles.find({tx, ty});
    if (it == tiles.end() || it->second.empty()) return Land::none;
    const auto i = (std::clamp)(static_cast<int>((x - tx) * kSide), 0, kSide - 1), j = (std::clamp)(static_cast<int>((y - ty) * kSide), 0, kSide - 1);
    return static_cast<Land>(it->second[static_cast<std::size_t>(j) * kSide + static_cast<std::size_t>(i)]);
}

bool load_land_cover(const std::vector<Box>& boxes, const fs::path& cache, const std::function<bool()>& stop, LandCover& out, std::string& err, const std::function<bool()>& late) {
    constexpr int Z = LandCover::kZoom;
    const double n = static_cast<double>(1 << Z);
    std::set<std::pair<int, int>> want;
    const auto tx = [&](double lon) { return (std::clamp)(static_cast<int>(std::floor((lon + 180) / 360 * n)), 0, (1 << Z) - 1); };
    const auto ty = [&](double lat) { return (std::clamp)(static_cast<int>(std::floor((1 - std::asinh(std::tan(lat * kPi_ / 180)) / kPi_) / 2 * n)), 0, (1 << Z) - 1); };
    for (const auto& b : boxes)
        for (int x = tx(b.w); x <= tx(b.e); ++x)
            for (int y = ty(b.n); y <= ty(b.s); ++y) want.insert({x, y});
    if (want.empty() || want.size() > 400) return err = "no tiles, or too many", false;
    const fs::path dir = cache / "overture";
    const auto file = [&](const std::string& release, std::pair<int, int> k) {
        return dir / release / ("base-" + std::to_string(Z) + "-" + std::to_string(k.first) + "-" + std::to_string(k.second) + ".mvt.gz");
    };
    const std::function<bool()> no_more = [&] { return stop() || (late && late()); };
    const Bytes list = fetch(std::string(kBucket) + "/?list-type=2&prefix=tiles/&delimiter=/", no_more);
    std::string release = newest(std::string(list.begin(), list.end()));
    std::error_code ec;
    if (release.empty()) // (no answer: the newest one that has any of them kept)
        for (const auto& d : fs::directory_iterator(dir, ec))
            if (d.is_directory(ec) && std::any_of(want.begin(), want.end(), [&](const auto& k) { return fs::exists(file(omsi::path_utf8(d.path().filename()), k), ec); }))
                release = (std::max)(release, omsi::path_utf8(d.path().filename()));
    if (stop()) return err = "stopped", false;
    if (release.empty()) return err = "the Overture server does not answer", false;
    Archive a;
    a.url = std::string(kBucket) + "/tiles/" + release + "/base.pmtiles";
    bool open = false, shut = false;
    int lost = 0;
    for (const auto& k : want) { // (a handful of some 100 kB each: one after another)
        if (stop()) return err = "stopped", false;
        const fs::path f = file(release, k);
        Bytes b;
        if (fs::exists(f, ec)) b = read_file(f);
        else {
            if (!shut && no_more()) shut = true;
            if (!open && !shut) open = a.open(no_more) && a.max_zoom >= Z, shut = !open;
            Entry e;
            if (shut || !a.where(Z, k.first, k.second, no_more, e)) {
                ++lost;
                continue;
            }
            if (e.length) b = fetch(a.url, no_more, a.data + e.offset, e.length);
            if (stop()) return err = "stopped", false;
            if (e.length && b.empty()) {
                ++lost;
                continue;
            }
            write_file(f, b.data(), b.size()); // (empty: open sea)
        }
        if (b.empty()) continue;
        const auto raw = b.size() > 2 && b[0] == 0x1f && b[1] == 0x8b ? gunzip(b) : std::optional<Bytes>(b);
        if (raw) out.tiles[k] = read_land(*raw);
        else fs::remove(f, ec), ++lost; // (broken: fetched again the next time)
    }
    if (lost) err = std::to_string(lost) + " of " + std::to_string(want.size()) + " tiles could not be had";
    std::erase_if(out.tiles, [](const auto& t) { return t.second.empty(); });
    log::info("routegen: land cover: Overture " + release + ", " + std::to_string(out.tiles.size()) + " tiles" + (err.empty() ? "" : "; " + err));
    return !out.empty();
}

} // namespace omsi::routegen
