// Part of route_map_gen.cpp: railway and bus stations, and the few places that are like no other (places.hpp makes their models).

namespace {
struct Famous { // measures OpenStreetMap has not got
    const char* wikidata;
    double la, lo, high;
};
constexpr Famous kFamous[] = {{"Q841167", 47.50035, 19.08390, 43}}; // Budapest-Keleti, its front (hu.wikipedia.org)

bool in_asturias(double la, double lo) { return la > 42.88 && la < 43.70 && lo > -7.20 && lo < -4.50; }
} // namespace

// <sco_dir>\<stem>.sco, made the first time it is asked for
template <class F> fs::path Gen::own_place(const std::string& stem, F&& build) {
    const fs::path f = sco_dir / (stem + ".sco");
    std::lock_guard<std::mutex> lk(place_mu);
    if (!place_done.insert(stem).second) return f;
    places::Model m;
    build(m);
    if (!places::write(sco_dir, stem, std::move(m), false)) log::warn("routegen: could not write " + stem);
    return f;
}

places::Site Gen::site_of(const std::vector<V2d>& ring, V2d c, double k) const {
    places::Site s;
    double reach = 0;
    for (const V2d p : ring) s.ring.push_back((p - c) * k), reach = (std::max)(reach, len(p - c) * k);
    auto rails = std::make_shared<std::vector<V2d>>();
    for (const auto& t : surface()) {
        if (t.e.pieces.empty() || tag(t.e.tags, "tunnel") == "yes" || std::atof(tag(t.e.tags, "layer").c_str()) < 0) continue;
        for (double q = 0; q <= t.e.length; q += 1.5)
            if (const V2d p = (spot(t.e, q).p - c) * k; len(p) < reach + 30) rails->push_back(p);
    }
    s.rail = [rails](V2d p, double r) { return std::any_of(rails->begin(), rails->end(), [&](V2d q) { return len(q - p) < r; }); };
    s.street = [this, c, k](V2d p) { return road_gap(c + p * (1 / k)) * k; };
    return s;
}

bool Gen::keep_place(const std::string& stem, places::Model&& m, V2d c, const std::vector<V2d>& ring) {
    double z = 0;
    for (const V2d p : ring) z += terrain(p) / static_cast<double>(ring.size());
    if (!places::write(sco_dir, stem, std::move(m), true)) return false;
    TileKey k;
    fr.tile_of(c, k.first, k.second);
    great_places[k].push_back({stem, c, z});
    log::info("routegen: place " + stem);
    return true;
}

// Is this building made as what it is? open: only the roofs that streets go under
bool Gen::make_place(std::size_t ai, bool open) {
    const Area& a = areas[ai];
    const auto& t = *a.tags;
    const bool roof = tag(t, "amenity") == "bus_station" && tag(t, "building") == "roof", train = tag(t, "building") == "train_station";
    if (!(open ? roof : train) || opt.decor <= 0 || !places::ready() || !a.holes.empty()) return false;
    const V2d c = (a.lo + a.hi) * 0.5;
    TileKey key;
    fr.tile_of(c, key.first, key.second);
    if (!tile_order.count(key)) return false;
    const double k = fr.scale(key.second);
    places::Site s = site_of(a.p, c, k);
    s.high = std::atof(tag(t, "height").c_str());
    if (s.high <= 0 && ai < told.size()) s.high = told[ai].height;
    double la = 0, lo = 0;
    fr.to_latlon(c, la, lo);
    for (const auto& f : kFamous)
        if (tag(t, "wikidata") == f.wikidata || (std::fabs(la - f.la) < 0.0008 && std::fabs(lo - f.lo) < 0.0012 && places::area_of(s.ring) * places::area_of(s.ring) > 25e6)) s.high = f.high;
    const double size = std::fabs(places::area_of(s.ring));
    places::Model m;
    if (open ? !(size > 60 && places::bus_roof(m, s)) : size >= 1000 ? !places::terminal(m, s) : !places::town_station(m, s)) return false;
    return keep_place((open ? "estacion_buses_" : "estacion_tren_") + std::to_string(static_cast<unsigned long long>(a.id)), std::move(m), c, a.p);
}

// The stations somebody only put a point for, saying there is a building: a small one, along its tracks
void Gen::make_small_stations() {
    if (opt.decor <= 0 || !places::ready()) return;
    for (const auto& [id, n] : osm.nodes) {
        if (n.tags.empty() || tag(n.tags, "building").empty() || tag(n.tags, "building") == "no") continue;
        if (const auto& r = tag(n.tags, "railway"); r != "station" && r != "halt") continue;
        V2d c = fr.to_plane(n.lat, n.lon);
        TileKey key;
        fr.tile_of(c, key.first, key.second);
        if (!tile_order.count(key) || area_at(c, 1u) >= 0) continue;
        const double k = fr.scale(key.second);
        if (std::any_of(areas.begin(), areas.end(), [&](const Area& b) { // (its building is on the map too)
                return b.kind == 0 && b.tags && tag(*b.tags, "building") == "train_station" && len((b.lo + b.hi) * 0.5 - c) * k < 150;
            })) continue;
        if (std::any_of(station_halls.begin(), station_halls.end(), [&](const StationHall& h) { return len(h.h.a - c) * k < 150; })) continue; // (plan_stations made it)
        double near_ = 60;
        V2d d{}, at{};
        for (const auto& t : surface())
            for (double q = 0; !t.e.pieces.empty() && q <= t.e.length; q += 2)
                if (const Spot o = spot(t.e, q); len(o.p - c) * k < near_) near_ = len(o.p - c) * k, d = o.d, at = o.p;
        if (near_ >= 60) continue;
        V2d away = right_of(d);
        if (dot(c - at, away) < 0) away = away * -1.0;
        if (near_ < 11.5) c = c + away * ((11.5 - near_) / k); // (room for its platform and awning)
        const std::vector<V2d> ring{c - d * (11 / k) - away * (4.5 / k), c + d * (11 / k) - away * (4.5 / k), c + d * (11 / k) + away * (4.5 / k), c - d * (11 / k) + away * (4.5 / k)};
        if (std::any_of(ring.begin(), ring.end(), [&](V2d p) { return road_gap(p) < 0.3 || area_at(p, 1u) >= 0; }) || road_gap(c) < 1 || !may_build(ring)) {
            log::info("routegen: no room for the station " + tag(n.tags, "name"));
            continue;
        }
        places::Model m;
        if (places::town_station(m, site_of(ring, c, k)) && keep_place("estacion_tren_" + std::to_string(id), std::move(m), c, ring)) small_stations.push_back(ring);
    }
}

void Gen::add_great_places(map::MapTileData& t) {
    if (const auto it = great_places.find({t.grid_x, t.grid_y}); it != great_places.end())
        for (const auto& g : it->second) put(t, sco_dir / (g.stem + ".sco"), g.p, g.z, 0, {}, 0, true);
}

// A bus station's own roof along the kerb behind the stop: four bays of 4.5 m. at_kerb: the kerb beside the stop
bool Gen::add_bays(map::MapTileData& t, V2d at_kerb, V2d d, V2d out, double z, double room) {
    if (!places::ready() || room < 3.0) return false;
    const V2d c = at_kerb + out * 1.2 - d * 8.0;
    for (const double q : {-8.5, 0.0, 8.5})
        if (const Beside by = beside(c + d * q + out * 0.5); by.side < 0.5) return false;
    const int deep = static_cast<int>(std::lround((std::clamp)((room - 1.2) / 3.6, 0.5, 1.0) * 10));
    const auto f = own_place("darsenas_" + std::to_string(deep), [&](places::Model& m) {
        for (int i = 0; i < 4; ++i) m.add("darsena", {i * 4.5 - 6.75, 0, 0}, {0, 1}, {1, deep * 0.1, 1});
    });
    put(t, f, c, z, heading_of(out * -1.0), {}, 0, true);
    return true;
}

// The Principality's red stops: their pole and their shelter (empty: not there, or somebody's own list has others)
std::pair<fs::path, fs::path> Gen::red_stops() {
    double la = 0, lo = 0;
    if (tiles.empty() || !places::ready()) return {};
    fr.to_latlon(fr.tile_origin(tiles[0].first, tiles[0].second), la, lo);
    if (!in_asturias(la, lo)) return {};
    return {own_place("poste_rojo", [](places::Model& m) { m.add("poste", {}); }), own_place("refugio_rojo", [](places::Model& m) { m.add("refugio", {}); })};
}

// Blackpool: the arch over the Promenade where it begins, at Starr Gate, and lit figures on posts between the strings of bulbs
void Gen::add_promenade(map::MapTileData& t) {
    double la = 0, lo = 0;
    fr.to_latlon(fr.tile_origin(t.grid_x, t.grid_y), la, lo);
    if (la < 53.76 || la > 53.89 || lo < -3.07 || lo > -3.02 || !places::ready()) return;
    const V2d gate = fr.to_plane(53.7785, -3.0573);
    const Edge* on = nullptr;
    double best = 250, where = 0;
    int n = 0;
    for (const auto& e : net.edges) {
        if (e.inner || e.pieces.empty() || e.name.find("Promenade") == std::string::npos || e.length < 25) continue;
        for (double s = 6; s < e.length - 6; s += 4)
            if (const double g = len(spot(e, s).p - gate); g < best) best = g, on = &e, where = s;
        for (double s = 34.5; opt.lamps && s < e.length - 8; s += 45) { // (halfway between two strings: add_illuminations)
            const Spot o = spot(e, s);
            for (const int side : {-1, 1}) {
                const V2d p = o.p + right_of(o.d) * (side * (e.cls.road_half() + 0.55));
                TileKey k;
                fr.tile_of(p, k.first, k.second);
                const int what = (static_cast<int>(s / 45) + (side > 0 ? 3 : 0)) % 6;
                if (o.kind != 0 || k != TileKey{t.grid_x, t.grid_y}) continue;
                const std::string part = "adorno" + std::to_string(what);
                put(t, own_place("ilum_" + std::to_string(what), [&](places::Model& m) { m.add(part.c_str(), {}); }), p, o.z + 0.1, heading_of(o.d * -side), {}, 0, true);
                ++n;
            }
        }
    }
    if (n) log::info("routegen: " + std::to_string(n) + " lit figures");
    if (!on) return;
    const Spot o = spot(*on, where);
    TileKey k;
    fr.tile_of(o.p, k.first, k.second);
    if (k != TileKey{t.grid_x, t.grid_y}) return;
    const int half = static_cast<int>(std::ceil((on->cls.road_half() + 1.3) * 2)); // (by the half metre)
    put(t, own_place("arco_" + std::to_string(half * 5), [&](places::Model& m) { m.add("arco", {}, {0, 1}, {half * 0.5 / 12.6, 1, 1}); }), o.p, o.z, heading_of(o.d), {}, 0, true);
}
