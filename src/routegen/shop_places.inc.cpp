// Part of footprints.cpp: Overture's places, from the same bucket as its buildings and read the same way: for the towns where
// OpenStreetMap has few shops. Of a place only what trade it is, where, how sure and whether it is open: the tiles also carry its
// name, telephone and page, and none of those is ever read.

namespace omsi::routegen {

void places_of_tile(const std::vector<std::uint8_t>& b, int x, int y, std::vector<PlaceSeen>& out) {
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
        if (name != "place") continue;
        for (const Field& r : raw) {
            PlaceSeen o;
            std::int64_t px = 0, py = 0;
            bool point = false;
            std::string id;
            const std::uint8_t* s = r.p;
            for (Field f; field(s, r.end, f);) {
                if (f.no == 4 && f.type == 2) { // one point: "move to", then where
                    const std::uint8_t* t = f.p;
                    std::uint64_t c = 0, a = 0, d = 0;
                    if (varint(t, f.end, c) && (c & 7) == 1 && varint(t, f.end, a) && varint(t, f.end, d)) px = zigzag(a), py = zigzag(d), point = true;
                } else if (f.no == 2 && f.type == 2) {
                    std::uint64_t k = 0, v = 0;
                    for (const std::uint8_t* t = f.p; t < f.end && varint(t, f.end, k) && varint(t, f.end, v);) {
                        if (k >= keys.size() || v >= values.size()) continue;
                        const auto& key = keys[static_cast<std::size_t>(k)];
                        const auto& val = values[static_cast<std::size_t>(v)];
                        if (key == "id") id = val.s;
                        else if (key == "basic_category") o.kind = val.s;
                        else if (key == "confidence") o.sure = static_cast<float>(val.n);
                        else if (key == "operating_status") o.open = val.s.empty() || val.s == "open";
                        else if (key == "taxonomy") { // {"primary":"book_store",...}
                            const std::string mark = "\"primary\":\"";
                            if (const auto at = val.s.find(mark); at != std::string::npos)
                                if (const auto to = val.s.find('"', at + mark.size()); to != std::string::npos) o.fine = val.s.substr(at + mark.size(), to - at - mark.size());
                        }
                    }
                }
            }
            if (!point || px < 0 || py < 0 || px >= extent || py >= extent || (o.kind.empty() && o.fine.empty())) continue; // (past its edge: the neighbour tile's)
            const double z = static_cast<double>(1 << kZoom), mx = (x + static_cast<double>(px) / static_cast<double>(extent)) / z, my = (y + static_cast<double>(py) / static_cast<double>(extent)) / z;
            o.lat = std::atan(std::sinh(kPi_ * (1 - 2 * my))) * 180 / kPi_, o.lon = mx * 360 - 180;
            o.key = fnv(id.empty() ? std::to_string(x) + "/" + std::to_string(y) + "/" + std::to_string(px) + "/" + std::to_string(py) + o.kind : id);
            out.push_back(std::move(o));
        }
    }
}

bool load_places(const std::vector<Box>& boxes, const fs::path& cache, const std::function<bool()>& stop, std::vector<PlaceSeen>& out, std::string& err) {
    std::set<std::pair<int, int>> want;
    for (const auto& b : boxes) {
        const auto [x0, y0] = map_tile(b.n, b.w, kZoom);
        const auto [x1, y1] = map_tile(b.s, b.e, kZoom);
        for (int x = x0; x <= x1; ++x)
            for (int y = y0; y <= y1; ++y) want.insert({x, y});
    }
    if (want.empty()) return err = "no tiles", false;
    const std::vector<std::pair<int, int>> tiles(want.begin(), want.end());
    const fs::path dir = cache / "overture";
    const auto file = [&](const std::string& release, std::size_t i) { return dir / release / ("lugares-" + std::to_string(kZoom) + "-" + std::to_string(tiles[i].first) + "-" + std::to_string(tiles[i].second) + ".mvt.gz"); };
    std::error_code ec;
    // all of them kept from an earlier time: the net is not asked (the shops of a map stay the same ones when it is made again)
    std::string release;
    std::vector<std::string> kept;
    for (const auto& d : fs::directory_iterator(dir, ec))
        if (d.is_directory(ec)) kept.push_back(omsi::path_utf8(d.path().filename()));
    std::sort(kept.rbegin(), kept.rend());
    for (const auto& r : kept) {
        bool all = true;
        for (std::size_t i = 0; i < tiles.size() && all; ++i) all = fs::exists(file(r, i), ec);
        if (all) {
            release = r;
            break;
        }
    }
    if (release.empty()) {
        const Bytes list = fetch(std::string(kBucket) + "/?list-type=2&prefix=tiles/&delimiter=/", stop);
        release = newest(std::string(list.begin(), list.end()));
    }
    if (stop()) return err = "stopped", false;
    if (release.empty()) return err = "the Overture server does not answer", false;

    Archive a;
    a.url = std::string(kBucket) + "/tiles/" + release + "/places.pmtiles";
    std::vector<Entry> at(tiles.size());
    std::vector<char> state(tiles.size(), 0); // 0 to fetch, 1 kept on disk, 2 not to be had
    bool open = false, dead = false;
    for (std::size_t i = 0; i < tiles.size() && !stop(); ++i) {
        if (fs::exists(file(release, i), ec)) state[i] = 1;
        else if (dead) state[i] = 2;
        else {
            if (!open) open = a.open(stop) && a.max_zoom >= kZoom, dead = !open;
            if (dead || !a.where(kZoom, tiles[i].first, tiles[i].second, stop, at[i])) state[i] = 2;
        }
    }
    std::vector<std::vector<PlaceSeen>> got(tiles.size());
    std::atomic<int> failed{static_cast<int>(std::count(state.begin(), state.end(), 2))};
    several(static_cast<int>(tiles.size()), 4, stop, [&](int k) {
        const auto i = static_cast<std::size_t>(k);
        if (state[i] == 2) return;
        Bytes b;
        if (state[i] == 1) b = read_file(file(release, i));
        else {
            if (at[i].length > (1u << 25)) return; // (no tile is that large)
            if (at[i].length) b = fetch(a.url, stop, a.data + at[i].offset, at[i].length);
            if (stop()) return;
            if (at[i].length && b.empty()) {
                ++failed;
                return;
            }
            if (b.empty() || a.packed == 2) write_file(file(release, i), b.data(), b.size()); // (empty: there are none)
        }
        if (b.empty()) return;
        const auto raw = b.size() > 2 && b[0] == 0x1f && b[1] == 0x8b ? gunzip(b) : std::optional<Bytes>(b);
        if (raw) places_of_tile(*raw, tiles[i].first, tiles[i].second, got[i]);
        else { // (broken: fetched again the next time)
            std::error_code e2;
            fs::remove(file(release, i), e2);
            ++failed;
        }
    });
    if (stop()) return err = "stopped", false;
    if (failed > 0) err = std::to_string(failed.load()) + " of " + std::to_string(tiles.size()) + " tiles could not be had";
    if (failed >= static_cast<int>(tiles.size())) return false;
    std::set<std::uint64_t> seen;
    const std::size_t was = out.size();
    for (auto& v : got)
        for (auto& o : v)
            if (seen.insert(o.key).second) out.push_back(std::move(o));
    log::info("routegen: shops: " + std::to_string(out.size() - was) + " places of Overture " + release + " in " + std::to_string(tiles.size()) + " tiles" + (err.empty() ? "" : "; " + err));
    return true;
}

} // namespace omsi::routegen
