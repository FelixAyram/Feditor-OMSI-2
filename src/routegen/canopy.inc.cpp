// Part of footprints.cpp: how high the trees of the whole world are, a value every metre or so: the Canopy Height Maps,
// version 2 (CHMv2), of Meta and the World Resources Institute (CC BY 4.0; imagery (c) 2016 Vantor). One GeoTIFF for each
// map tile of zoom 10, a byte of whole metres a point. Its squares of 512 x 512 are the map tiles of zoom 16, as OMSI's are
// here: of a file only its description and the squares wanted are asked for.

namespace omsi::routegen {

namespace {

const char* const kCanopy = "https://dataforgood-fb-data.s3.amazonaws.com/forests/v2/global/dinov3_global_chm_v2_ml3/chm/";
constexpr std::uint64_t kCanopyHead = 98304; // (its description and where the squares of its two pictures used here lie: 87 kB)
constexpr std::size_t kCanopySquare = std::size_t{512} * 512;

struct CanopyFile {
    std::vector<std::uint32_t> at, size; // of its squares, row after row; size 0: it has none there

    // From its first bytes: the picture `wide` points wide. The masks lie between the pictures: it is known by its width
    // and by not being one, never by its place in the row of them.
    bool read(const Bytes& b, int wide, int x10, int y10) {
        const auto u16 = [&](std::size_t i) { return i + 2 <= b.size() ? static_cast<std::uint32_t>(b[i] | b[i + 1] << 8) : 0u; };
        const auto u32 = [&](std::size_t i) { return u16(i) | u16(i + 2) << 16; };
        const auto f64 = [&](std::size_t i) {
            double v = std::nan("");
            if (i + 8 <= b.size()) std::memcpy(&v, b.data() + i, 8);
            return v;
        };
        if (b.size() < 1024 || b[0] != 'I' || b[1] != 'I' || u16(2) != 42) return false;
        std::size_t dir = u32(4);
        for (int n = 0; n < 32 && dir != 0 && dir + 2 < b.size(); ++n) {
            std::map<std::uint32_t, std::array<std::uint32_t, 3>> tag; // type, how many, the value or where it is
            const std::uint32_t many = u16(dir);
            if (many > 64) return false;
            for (std::uint32_t i = 0; i < many; ++i) {
                const std::size_t e = dir + 2 + 12 * static_cast<std::size_t>(i);
                tag[u16(e)] = {u16(e + 2), u32(e + 4), u16(e + 2) == 3 && u32(e + 4) == 1 ? u16(e + 8) : u32(e + 8)};
            }
            const auto v = [&](std::uint32_t t, std::uint32_t none = 0) { return tag.count(t) ? tag[t][2] : none; };
            if (n == 0) { // (where it lies: a file of another place or another grid is none of ours)
                constexpr double kHalf = 20037508.342789244;
                const double side = 2 * kHalf / 1024;
                if (!tag.count(33550) || !tag.count(33922)) return false;
                const double step = f64(v(33550)), x = f64(v(33922) + std::size_t{24}), y = f64(v(33922) + std::size_t{32});
                if (!(std::fabs(step * v(256) - side) < 1) || !(std::fabs(x - (x10 * side - kHalf)) < 5) || !(std::fabs(y - (kHalf - y10 * side)) < 5)) return false;
            }
            if (v(256) != static_cast<std::uint32_t>(wide) || (v(254) & 4)) {
                dir = u32(dir + 2 + std::size_t{12} * many);
                continue;
            }
            const auto cells = static_cast<std::uint32_t>((wide / 512) * (wide / 512));
            if (v(257) != v(256) || v(258) != 8 || v(259) != 8 || v(277, 1) != 1 || v(317, 1) != 1 || v(322) != 512 || v(323) != 512) return false;
            if (tag[324][0] != 4 || tag[324][1] != cells || tag[325][0] != 4 || tag[325][1] != cells) return false;
            if (v(324) + std::size_t{4} * cells > b.size() || v(325) + std::size_t{4} * cells > b.size()) return false;
            at.clear(), size.clear();
            for (std::uint32_t i = 0; i < cells; ++i) at.push_back(u32(v(324) + std::size_t{4} * i)), size.push_back(u32(v(325) + std::size_t{4} * i));
            return true;
        }
        return false;
    }
};

std::pair<int, int> map_tile(double lat, double lon, int zoom) {
    const double n = static_cast<double>(1 << zoom);
    const auto in = [&](double v) { return (std::clamp)(static_cast<int>(std::floor(v * n)), 0, (1 << zoom) - 1); };
    return {in((lon + 180) / 360), in((1 - std::asinh(std::tan(lat * kPi_ / 180)) / kPi_) / 2)};
}

} // namespace

std::string CanopyHeights::file_of(int x, int y, int zoom) {
    x >>= zoom - 10, y >>= zoom - 10;
    std::string s;
    for (int b = 9; b >= 0; --b) s += static_cast<char>('0' + ((x >> b) & 1) + 2 * ((y >> b) & 1));
    return s;
}

bool CanopyHeights::load(const std::vector<Box>& boxes, bool coarse, const fs::path& cache, const std::function<bool()>& stop, std::string& err) {
    zoom_ = coarse ? 14 : 16;
    const int wide = coarse ? 8192 : 32768, across = wide / 512, down = zoom_ - 10;
    std::map<std::pair<int, int>, std::vector<std::pair<int, int>>> want; // by file, its squares
    for (const auto& b : boxes) {
        // (over the polar ice it takes snow for leaves; a hair inside the box: not the row beside a tile's own)
        constexpr double kHair = 1e-6;
        if (b.n > 70 || b.s < -60) continue;
        const auto p = map_tile(b.n - kHair, b.w + kHair, zoom_), q = map_tile(b.s + kHair, b.e - kHair, zoom_);
        for (int x = p.first; x <= q.first; ++x)
            for (int y = p.second; y <= q.second; ++y)
                if (auto& v = want[{x >> down, y >> down}]; std::find(v.begin(), v.end(), std::pair{x, y}) == v.end()) v.push_back({x, y});
    }
    if (want.empty()) return err = "the data has nothing there", false;
    const fs::path dir = cache / "copas";
    struct Part {
        std::pair<int, int> t;
        std::uint64_t at = 0, size = 0;
    };
    struct Ask {
        std::string url;
        std::vector<Part> parts;
    };
    std::vector<Ask> asks;
    int all = 0, lost = 0;
    const auto kept_of = [&](std::pair<int, int> t) { return dir / (std::to_string(zoom_) + "_" + std::to_string(t.first) + "_" + std::to_string(t.second) + ".z"); };
    const auto good = [](const std::uint8_t* p, std::size_t n) {
        const auto raw = inflate(p, n, true);
        return raw && raw->size() == kCanopySquare;
    };
    for (auto& [f, v] : want) {
        if (stop()) break;
        all += static_cast<int>(v.size());
        std::erase_if(v, [&](const std::pair<int, int>& t) { // the ones read before
            Bytes b = read_file(kept_of(t));
            if (!good(b.data(), b.size())) return false;
            packed_[t] = std::move(b);
            return true;
        });
        if (v.empty()) continue;
        const std::string name = file_of(f.first << down, f.second << down, zoom_);
        const fs::path head = dir / (name + ".cabeza");
        CanopyFile q;
        if (Bytes b = read_file(head); b.size() != kCanopyHead || !q.read(b, wide, f.first, f.second)) {
            b = fetch(kCanopy + name + ".tif", stop, 0, kCanopyHead);
            if (!q.read(b, wide, f.first, f.second)) {
                lost += static_cast<int>(v.size());
                continue;
            }
            write_file(head, b.data(), b.size());
        }
        // Those beside each other lie one after the other in the file and are asked for at once.
        std::vector<Part> parts;
        for (const auto& t : v) {
            const auto i = static_cast<std::size_t>((t.second & (across - 1)) * across + (t.first & (across - 1)));
            if (q.size[i] == 0 || q.size[i] > (1u << 20)) ++lost; // (nothing was seen there)
            else parts.push_back({t, q.at[i], q.size[i]});
        }
        std::sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.at < b.at; });
        bool fresh = true;
        for (const Part& p : parts) {
            const Part* last = fresh ? nullptr : &asks.back().parts.back();
            if (!last || p.at < last->at + last->size || p.at - (last->at + last->size) > 65536 || p.at + p.size - asks.back().parts.front().at > (1u << 20)) asks.push_back({kCanopy + name + ".tif", {}});
            asks.back().parts.push_back(p), fresh = false;
        }
    }
    std::mutex mu;
    std::atomic<int> failed{lost};
    several(static_cast<int>(asks.size()), 6, stop, [&](int k) {
        const auto& ask = asks[static_cast<std::size_t>(k)];
        const auto from = ask.parts.front().at;
        const Bytes b = fetch(ask.url, stop, from, ask.parts.back().at + ask.parts.back().size - from);
        for (const auto& p : ask.parts) {
            const std::uint8_t* q = b.empty() ? nullptr : b.data() + (p.at - from);
            if (!q || !good(q, static_cast<std::size_t>(p.size))) {
                ++failed;
                continue;
            }
            write_file(kept_of(p.t), q, static_cast<std::size_t>(p.size));
            std::lock_guard<std::mutex> lk(mu);
            packed_[p.t] = Bytes(q, q + p.size);
        }
    });
    const int have = static_cast<int>(packed_.size());
    if (have < all) err = std::to_string(all - have) + " of " + std::to_string(all) + " squares could not be had";
    log::info("routegen: leaves: " + std::to_string(have) + " of " + std::to_string(all) + (coarse ? " coarse" : "") + " squares, " + std::to_string(asks.size()) + " asks, " + std::to_string(failed.load()) + " not there or lost");
    return have > 0;
}

std::vector<std::uint8_t> CanopyHeights::square(int x, int y) const {
    const auto it = packed_.find({x, y});
    if (it == packed_.end()) return {};
    auto raw = inflate(it->second.data(), it->second.size(), true);
    return raw && raw->size() == kCanopySquare ? std::move(*raw) : Bytes();
}

std::vector<float> CanopyHeights::over(double lat, double lon) const {
    std::vector<float> out;
    const auto [x, y] = map_tile(lat, lon, zoom_);
    const auto v = square(x, y);
    if (v.empty()) return out;
    out.resize(v.size());
    for (std::size_t r = 0; r < 512; ++r)
        for (std::size_t c = 0; c < 512; ++c) {
            const auto h = v[(511 - r) * 512 + c];
            out[r * 512 + c] = h > 120 ? -1.f : static_cast<float>(h); // (255: nothing seen; no tree is higher)
        }
    return out;
}

int CanopyView::at(double lat, double lon) {
    const int z = all_.zoom();
    const double n = static_cast<double>(1 << z), fx = (lon + 180) / 360 * n, fy = (1 - std::asinh(std::tan(lat * kPi_ / 180)) / kPi_) / 2 * n;
    const int x = static_cast<int>(std::floor(fx)), y = static_cast<int>(std::floor(fy));
    const auto [it, fresh] = open_.try_emplace({x, y});
    if (fresh) it->second = all_.square(x, y);
    if (it->second.empty()) return -1;
    const auto in = [](double f) { return static_cast<std::size_t>((std::clamp)(static_cast<int>((f - std::floor(f)) * 512), 0, 511)); };
    const int h = it->second[in(fy) * 512 + in(fx)];
    return h > 120 ? -1 : h;
}

} // namespace omsi::routegen
