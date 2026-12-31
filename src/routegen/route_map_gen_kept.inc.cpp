// Part of route_map_gen.cpp: what was worked out before and need not be again.
//
// Most of the time a map takes goes into its crossings: which ones are taken apart, where their mouths lie, and which of
// some twenty layouts of each is most like its photo. What came out is kept (<OMSI>\.feditor\osm\cruces), by what it was
// worked out from: the same streets under the same photo take it from there, whatever map they are for, and only what
// changed is worked out again. The crossings themselves are always built anew, with the generator as it is now.

namespace {

// Another number here when a change to the generator should have them all worked out again.
constexpr int kFitRules = 1; // crossing_read, crossing_fit, junction_gen
constexpr int kNetRules = 1; // split_crossings, open_mouths

struct Digest { // FNV-1a, 64 bits
    std::uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, std::size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    }
    void text(const std::string& s) { num(s.size()), bytes(s.data(), s.size()); }
    template <class T> void num(T v) { bytes(&v, sizeof(v)); }
    void at(V2d p) { num(std::llround(p.x * 100)), num(std::llround(p.y * 100)); } // (to the centimetre)
};

int today() { return static_cast<int>(std::chrono::duration_cast<std::chrono::hours>(std::chrono::system_clock::now().time_since_epoch()).count() / 24); }

} // namespace

struct Gen::Kept {
    struct Fit {
        std::int64_t node = 0; // the crossing's
        int day = 0;           // used last
        bool better = false;
        double was = 0, now = 0;
        std::string note;      // (better) the options, as an object's own note says them
    };
    struct Shard { // the crossings of 32 x 32 tiles, a file
        fs::path file;
        std::unordered_map<std::uint64_t, Fit> fits;
        bool changed = false;
    };
    fs::path dir;
    std::mutex mu;
    std::map<TileKey, Shard> shards;

    Shard& at(TileKey k) { // (mu held)
        const TileKey s{k.first >> 5, k.second >> 5};
        const auto [it, fresh] = shards.try_emplace(s);
        auto& d = it->second;
        if (!fresh) return d;
        d.file = dir / ("c_" + std::to_string(s.first) + "_" + std::to_string(s.second) + ".txt");
        read(d.file, d.fits);
        return d;
    }
    static void read(const fs::path& f, std::unordered_map<std::uint64_t, Fit>& to) {
        std::ifstream in(f, std::ios::binary);
        std::string line;
        if (!in || !std::getline(in, line) || line != "feditor_cruces " + std::to_string(kFitRules)) return;
        Fit* now = nullptr;
        while (std::getline(in, line)) {
            if (line.rfind("@ ", 0) == 0) {
                std::istringstream s(line.substr(2));
                s.imbue(std::locale::classic());
                std::uint64_t key = 0;
                Fit v;
                now = s >> key >> v.node >> v.day >> v.better >> v.was >> v.now ? &(to[key] = std::move(v)) : nullptr;
            } else if (now && line.rfind("#fed ", 0) == 0) {
                now->note += line + '\n';
            }
        }
    }
    void save() {
        std::lock_guard<std::mutex> lk(mu);
        std::error_code ec;
        for (auto& [k, d] : shards) {
            if (!d.changed) continue;
            d.changed = false;
            // the last three of each crossing, and none that nobody asked for in half a year
            std::map<std::int64_t, std::vector<std::pair<int, std::uint64_t>>> of;
            for (const auto& [key, v] : d.fits)
                if (today() - v.day < 180) of[v.node].push_back({-v.day, key});
            std::ostringstream o;
            o.imbue(std::locale::classic());
            o.precision(7);
            o << "feditor_cruces " << kFitRules << '\n';
            for (auto& [node, v] : of) {
                std::sort(v.begin(), v.end());
                if (v.size() > 3) v.resize(3);
                for (const auto& [day, key] : v) {
                    const auto& t = d.fits.at(key);
                    o << "@ " << key << ' ' << t.node << ' ' << t.day << ' ' << t.better << ' ' << t.was << ' ' << t.now << '\n' << t.note;
                }
            }
            fs::create_directories(dir, ec);
            fs::path tmp = d.file;
            tmp += L".tmp" + std::to_wstring(GetCurrentProcessId());
            {
                const std::string b = o.str();
                std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
                f.write(b.data(), static_cast<std::streamsize>(b.size()));
                f.close();
                if (f.fail()) {
                    fs::remove(tmp, ec);
                    continue;
                }
            }
            if (!MoveFileExW(tmp.c_str(), d.file.c_str(), MOVEFILE_REPLACE_EXISTING)) fs::remove(tmp, ec);
        }
    }
};

Gen::Kept& Gen::kept() {
    std::call_once(kept_once, [&] {
        kept_ = std::make_shared<Kept>();
        kept_->dir = (opt.cache_dir.empty() ? opt.omsi_root / ".feditor" / "osm" : opt.cache_dir) / "cruces";
    });
    return *kept_;
}
Gen::~Gen() {
    try {
        if (kept_) kept_->save();
    } catch (const std::exception& e) {
        log::warn(std::string("routegen: crossings not kept: ") + e.what());
    }
}

// The crossing as made so far and all that is seen there: the same key, the same outcome.
std::uint64_t Gen::fit_key(const std::vector<map::SplineInst>& arms, const editor::JunctionResult& r, const CrossSeen& seen) const {
    Digest d;
    editor::JunctionNote n = *r.src;
    const auto to = [&](std::int32_t id) { // (the splines' numbers are the map's: here they are counted)
        for (std::size_t i = 0; i < arms.size(); ++i)
            if (arms[i].id == id) return static_cast<std::int32_t>(i + 1);
        return std::int32_t{0};
    };
    editor::remap_junction_ids(n.prm, to);
    for (auto& s : n.streets) s.id = to(s.id), s.sli_path = s.sli_path.filename(); // (its folder is the map's too)
    for (auto* t : {&n.prm.tex_road, &n.prm.tex_side, &n.prm.tex_kerb, &n.prm.tex_island}) *t = t->filename();
    d.text(editor::junction_note_text(n, r.cx, r.cy, r.cz, {}));
    d.num(seen.n), d.num(seen.cell), d.at(seen.lo);
    d.bytes(seen.ground.data(), seen.ground.size() * sizeof(seen.ground[0]));
    d.bytes(seen.ground_sure.data(), seen.ground_sure.size() * sizeof(seen.ground_sure[0]));
    for (const auto& c : seen.corners) {
        d.num(c.radius), d.num(c.sure);
        for (const V2d p : c.kerb) d.at(p);
    }
    for (const auto& i : seen.islands) {
        d.num(i.raised), d.num(i.green), d.num(i.sure);
        for (const V2d p : i.rim) d.at(p);
    }
    for (const auto& a : seen.arms) {
        for (const float v : {a.width, a.offset, a.width_sure, a.median, a.median_sure, a.zebra_at, a.zebra_wide, a.zebra_turn, a.zebra_sure, a.stop_at, a.stop_sure}) d.num(v);
        d.num(a.zebra);
        for (const auto& l : a.lanes) d.num(l.left), d.num(l.ahead), d.num(l.right), d.num(l.sure);
    }
    for (const V2d p : seen.lights) d.at(p);
    d.at(seen.shift), d.num(seen.sure);
    return d.h;
}

// 1: r and p are the one that came out best before; 0: the plain one did; -1: not known.
int Gen::fit_before(int ci, std::uint64_t key, const std::vector<map::SplineInst>& arms, editor::JunctionParams& p, editor::JunctionResult& r) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    TileKey k;
    fr.tile_of(c.c, k.first, k.second);
    Kept::Fit was;
    {
        auto& kp = kept();
        std::lock_guard<std::mutex> lk(kp.mu);
        auto& d = kp.at(k);
        const auto it = d.fits.find(key);
        if (it == d.fits.end()) return -1;
        if (it->second.day != today()) it->second.day = today(), d.changed = true;
        was = it->second;
    }
    if (was.better) {
        editor::JunctionNote n;
        std::istringstream in(was.note);
        if (!editor::read_junction_note(in, opt.omsi_root, n)) return -1;
        editor::place_junction_note(n, r.cx, r.cy, r.cz, 0.f);
        editor::remap_junction_ids(n.prm, [&](std::int32_t id) {
            return id > 0 && static_cast<std::size_t>(id) <= arms.size() ? arms[static_cast<std::size_t>(id) - 1].id : 0;
        });
        auto& q = n.prm;
        q.ways = p.ways, q.beside = p.beside, q.routes = p.routes, q.lawns = p.lawns, q.green_at = p.green_at;
        q.quiet = p.quiet, q.links_only = p.links_only;
        q.tex_road = p.tex_road, q.tex_side = p.tex_side, q.tex_kerb = p.tex_kerb, q.tex_island = p.tex_island;
        auto made_ = editor::build_junction(arms, opt.omsi_root, q);
        if (!made_.error.empty() || made_.off_road_paths > r.off_road_paths) return -1;
        p = std::move(q);
        r = std::move(made_);
        ++n_better;
    }
    ++n_compared;
    ++n_known;
    like_was += std::llround(was.was * 1e4);
    like_now += std::llround(was.now * 1e4);
    return was.better;
}

void Gen::keep_fit(int ci, std::uint64_t key, const std::vector<map::SplineInst>& arms, const CrossFit& f) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    TileKey k;
    fr.tile_of(c.c, k.first, k.second);
    Kept::Fit v;
    v.node = c.nodes.empty() ? 0 : *std::min_element(c.nodes.begin(), c.nodes.end());
    v.day = today();
    v.better = f.better;
    v.was = f.like_before, v.now = f.like;
    if (f.better) {
        if (!f.made.src) return;
        editor::JunctionNote n = *f.made.src;
        n.prm.ways.clear(), n.prm.beside.clear(), n.prm.routes.clear(), n.prm.lawns.clear(); // (the crossing has them anyway)
        const auto to = [&](std::int32_t id) {
            for (std::size_t i = 0; i < arms.size(); ++i)
                if (arms[i].id == id) return static_cast<std::int32_t>(i + 1);
            return std::int32_t{0};
        };
        editor::remap_junction_ids(n.prm, to);
        for (auto& s : n.streets) s.id = to(s.id);
        v.note = editor::junction_note_text(n, f.made.cx, f.made.cy, f.made.cz, opt.omsi_root);
        if (v.note.find("#fed v") == std::string::npos) return;
        if (v.note.front() == '\n') v.note.erase(0, 1);
    }
    auto& kp = kept();
    std::lock_guard<std::mutex> lk(kp.mu);
    auto& d = kp.at(k);
    d.fits[key] = std::move(v);
    d.changed = true;
}

// The streets as they are before any crossing is taken apart, and all that is asked of them.
std::uint64_t Gen::net_key() const {
    Digest d;
    d.num(kNetRules), d.num(left_hand ? 2 : 0), /* (1 until 1.47: crossings of one-way streets as on the right) */ d.num(far_lights), d.num(british), d.num(net.edges.size()), d.num(net.clusters.size());
    for (const auto& e : net.edges) {
        d.num(e.a), d.num(e.b), d.num(e.oneway), d.num(e.inner), d.num(e.on_route), d.num(e.roundabout), d.num(e.way), d.num(e.layer);
        for (const auto n : e.osm) d.num(n);
        for (const V2d p : e.line) d.at(p);
        const auto& k = e.cls;
        for (const int v : {k.fwd, k.back, k.lane_dm, k.park_l_dm, k.park_r_dm, k.side_l_dm, k.side_r_dm, k.rank, k.bus_lane + 0, k.bus_f + 0, k.bus_b + 0, k.surf, k.cyc_l_dm, k.cyc_r_dm}) d.num(v);
        for (const auto& p : e.pieces) d.at(p.p), d.num(std::llround(p.length * 100)), d.num(std::llround(p.radius * 100)), d.num(std::llround(p.z * 100)), d.num(p.kind);
        for (const auto& [a, b] : e.tags)
            if (a.rfind("turn", 0) == 0 || a.rfind("lanes", 0) == 0) d.text(a), d.text(b);
    }
    for (const auto& c : net.clusters) {
        for (const auto n : c.nodes) d.num(n);
        d.at(c.c), d.num(c.signals), d.num(c.mid), d.num(c.joint), d.num(c.round), d.num(c.mini), d.num(std::llround(c.ring_r * 100));
    }
    for (const auto& r : routes) {
        d.num(r.nodes.size());
        for (const auto n : r.nodes) d.num(n);
    }
    std::uint64_t all = 0; // (kept in no order)
    for (const auto* m : {&turns.at_node, &turns.over_way})
        for (const auto& [at, v] : *m)
            for (const auto& t : v) {
                Digest q;
                q.num(m == &turns.at_node), q.num(at), q.num(t.from), q.num(t.to), q.num(t.only);
                all += q.h;
            }
    d.num(all);
    return d.h;
}

static fs::path kept_net_file(const fs::path& dir, std::uint64_t key) {
    char b[40];
    std::snprintf(b, sizeof(b), "red_%016llx.txt", static_cast<unsigned long long>(key));
    return dir / b;
}
bool Gen::net_before(std::uint64_t key) {
    const auto file = kept_net_file(kept().dir, key);
    std::ifstream in(file, std::ios::binary);
    std::string line, k;
    if (!in || !std::getline(in, line) || line != "feditor_red " + std::to_string(kNetRules)) return false;
    decltype(apart) a;
    decltype(mouths) m;
    decltype(corner_r) c;
    bool whole = false;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        s.imbue(std::locale::classic());
        s >> k;
        std::int64_t x = 0, y = 0;
        double v = 0;
        if (k == "separadas" && s >> x >> y) a.insert({x, y});
        else if (k == "boca" && s >> x >> y >> v) m[{x, y}] = v;
        else if (k == "esquina" && s >> x >> v) c[x] = static_cast<float>(v);
        else if (k == "fin") whole = true;
    }
    if (!whole) return false;
    apart = std::move(a), mouths = std::move(m), corner_r = std::move(c);
    std::error_code ec;
    fs::last_write_time(file, fs::file_time_type::clock::now(), ec); // (used today)
    return true;
}
void Gen::keep_net(std::uint64_t key) {
    std::error_code ec;
    const auto dir = kept().dir;
    fs::create_directories(dir, ec);
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(17);
    o << "feditor_red " << kNetRules << '\n';
    for (const auto& [a, b] : apart) o << "separadas " << a << ' ' << b << '\n';
    for (const auto& [k, m] : mouths) o << "boca " << k.first << ' ' << k.second << ' ' << m << '\n';
    for (const auto& [n, m] : corner_r) o << "esquina " << n << ' ' << m << '\n';
    o << "fin\n";
    std::ofstream(kept_net_file(dir, key), std::ios::binary | std::ios::trunc) << o.str();
    // the last sixty
    std::vector<std::pair<fs::file_time_type, fs::path>> all;
    for (const auto& f : fs::directory_iterator(dir, ec))
        if (f.path().filename().wstring().rfind(L"red_", 0) == 0) all.push_back({f.last_write_time(ec), f.path()});
    std::sort(all.rbegin(), all.rend());
    for (std::size_t i = 60; i < all.size(); ++i) fs::remove(all[i].second, ec);
}
