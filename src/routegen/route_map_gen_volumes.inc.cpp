// Part of route_map_gen.cpp: what the buildings are made of (massing.hpp decides it, volumes.hpp draws it): the parts
// somebody mapped, a base with its towers where nobody has, churches, towers for television. A Lot keeps the outline
// that stands on the street - as high as its base, or not built at all where its parts are the whole of it - and the
// pieces over it are in Lot::more.

// The mapped parts, each to the building it stands in
void Gen::join_parts(const std::vector<Footprint>& parts) {
    if (parts.empty()) return;
    std::unique_ptr<LineUp> up;
    int joined = 0;
    std::set<int> of;
    for (const Footprint& f : parts) {
        Outline p;
        for (const auto& [la, lo] : f.outer) p.push_back(fr.to_plane(la, lo));
        if (p.size() < 3) continue;
        if (LineUp::area(p) < 0) std::reverse(p.begin(), p.end());
        V2d lo = p[0], hi = p[0];
        for (const V2d q : p) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
        std::vector<int> near_;
        std::vector<const std::vector<V2d>*> rings;
        if (const auto it = area_grid.find(cell((lo + hi) * 0.5, 100)); it != area_grid.end())
            for (const int i : it->second)
                if (const auto& a = areas[static_cast<std::size_t>(i)]; a.kind == 0 && a.p.size() >= 3) near_.push_back(i), rings.push_back(&a.p);
        const int at = stands_in(p, rings);
        if (at < 0) continue;
        const int best = near_[static_cast<std::size_t>(at)];
        MappedPart q = mapped_part(f, std::move(p));
        const double from = q.low > 0 ? q.low : q.low_floors * 3.0;
        if (from < 4.7 && std::any_of(q.p.begin(), q.p.end(), [&](V2d v) { return road_gap(v) < 0.2; })) { // (its walls would stand on the street)
            if (!up) up = std::make_unique<LineUp>(*this);
            Outline cut = up->fit(q.p);
            if (cut.size() < 3) continue;
            q.p = std::move(cut);
        }
        told[static_cast<std::size_t>(best)].parts.push_back(std::move(q));
        ++joined, of.insert(best);
    }
    log::info("routegen: " + std::to_string(joined) + " of " + std::to_string(parts.size()) + " mapped parts of buildings, in " + std::to_string(of.size()) + " of them");
}

namespace {
bool bell_tower_said(const Tags& t) {
    const auto &k = tag(t, "tower:type"), &b = tag(t, "building");
    return k == "bell_tower" || k == "campanile" || b == "bell_tower" || b == "campanile";
}
bool christian(const Tags& t) {
    const auto& k = tag(t, "building");
    return k == "church" || k == "cathedral" || k == "chapel" || ((k.empty() || k == "yes") && tag(t, "amenity") == "place_of_worship" && tag(t, "religion") == "christian");
}
} // namespace

// Whether a lot is more than a block, and of what then
void Gen::compose(Lot& l, std::size_t ai) {
    if (!l.skins.empty()) return; // (as it was photographed)
    const auto& a = areas[ai];
    const Tags& t = *a.tags;
    if (iron_tower(t)) return; // (add_towers)
    House& h = l.h;
    static const Told none;
    const Told& said = ai < told.size() ? told[ai] : none;
    for (std::size_t i = 0; i < h.poly.size() && !h.slim; ++i) {
        const V2d p = h.poly[i], q = h.poly[(i + 1) % h.poly.size()];
        const int n = (std::max)(1, static_cast<int>(len(q - p) / 5));
        for (int k = 0; k < n; ++k) h.slim |= road_gap(p + (q - p) * (static_cast<double>(k) / n)) < 1.8;
    }
    double la = 0, lo = 0;
    fr.to_latlon(l.c, la, lo);
    const double size = area_size(h.poly), high = metres_of(tag(t, "height")), known = high > 2 ? high : said.height;
    const bool holy = christian(t);
    const bool sends = sending_tower(tag(t, "man_made"), tag(t, "tower:type"), tag(t, "overture"), known, size);
    ChurchAsk c;
    c.height = high > 2 ? high : 0, c.seed = h.seed, c.lat = la, c.lon = lo;
    c.chapel = tag(t, "building") == "chapel", c.cathedral = tag(t, "building") == "cathedral";
    c.eastern = tag(t, "denomination").find("orthodox") != std::string::npos;
    const auto& of = tag(t, "building:material");
    const Rgb wall = colour_written(tag(t, "building:colour"));
    c.wall = of.find("brick") != std::string::npos ? 3 : of.find("stone") != std::string::npos ? 2 : of == "plaster" || of == "stucco" ? (wall.r > wall.b + 30 ? 1 : 0) : wall.r >= 0 ? nearest_church(wall) : -1;
    c.cover = colour_written(tag(t, "roof:colour"));
    const auto take = [&](std::vector<House> more, bool base, double up_to, int floors) {
        if (more.empty()) return false;
        l.more = std::move(more), l.bare = !base;
        for (House& p : l.more) p.slim = h.slim;
        h.height = up_to, h.floors = (std::max)(1, floors), h.gable = false;
        return true;
    };
    const auto towered = [&] {
        if (area_spired.size() != areas.size()) area_spired.assign(areas.size(), 0);
        area_spired[ai] = 1; // (the decoration puts no tower of its own on it)
    };
    const bool pierced = std::any_of(passages.begin(), passages.end(), [&](const auto& p) { return in_ring(h.poly, (p.first + p.second) * 0.5); }); // (add_pierced has parts of its own)
    if (!pierced && !said.parts.empty()) {
        int built = -1;
        PartsAsk q;
        q.height = known, q.floors = said.floors > 0 ? said.floors : std::atoi(tag(t, "building:levels").c_str()), q.usual = h.height, q.church = holy, q.smooth = sends;
        if (holy || sends) q.floors = 0;
        Arranged r = arrange(h.poly, said.parts, q);
        double most = 0; // (a church is of one stone: what nobody gave a colour is as the largest piece that has one)
        for (const House& p : r.more)
            if (const double s = area_size(p.poly); holy && c.wall < 0 && p.paint.r >= 0 && s > most) most = s, built = nearest_church(p.paint);
        if (holy && c.wall < 0) c.wall = built >= 0 ? built : static_cast<int>(church_wall(la, lo, h.seed));
        for (House& p : r.more)
            if (holy && p.paint.r < 0) p.wall = static_cast<signed char>(c.wall);
        int most_floors = 0; // (nobody may have said of the whole how high it is: its parts do)
        for (const House& p : r.more)
            if (p.piece == kPart && area_size(p.poly) > 60) most_floors = (std::max)(most_floors, p.floors);
        if (h.tall < 0 && !holy && !sends && most_floors > h.floors) {
            House as = h;
            as.floors = most_floors;
            if (as.kind == Built::shed) as.kind = Built::flats;
            if (high_front(as, &t, size, faced.count(h.city) > 0)) h.tall = as.tall, h.tall_tint = as.tall_tint, h.tall_base = 0, h.kind = Built::drawn;
        }
        if (take(std::move(r.more), r.base, r.base_height, r.base_floors)) {
            if (holy) h.piece = kChurch, h.wall = static_cast<signed char>(c.wall), towered();
            return;
        }
    }
    if (bell_tower_said(t)) {
        take(bell_tower(h.poly, known, c), false, (std::max)(4.0, known * 0.4), 1);
        return;
    }
    if (holy) {
        for (int x = -1; x <= 1 && !c.tower_apart; ++x) // (its tower may be a building of its own, wall to wall with it or a step off)
            for (int y = -1; y <= 1; ++y)
                if (const auto it = area_grid.find(cell(l.c + V2d{x * 45.0, y * 45.0}, 100)); it != area_grid.end())
                    for (const int i : it->second)
                        if (const auto& b = areas[static_cast<std::size_t>(i)]; b.kind == 0 && b.tags && static_cast<std::size_t>(i) != ai && bell_tower_said(*b.tags) && -edge_gap(h.poly, (b.lo + b.hi) * 0.5) < 9) c.tower_apart = true;
        auto v = church_of(h.poly, c);
        const double eaves = v.empty() ? 0 : v[0].height;
        if (take(std::move(v), false, eaves * 0.5, 1)) towered();
        return;
    }
    if (sends) {
        take(plain_tower(h.poly, known, h.seed), false, 4, 1);
        return;
    }
    if (h.floors < 10 || size < 1200 || pierced) return;
    const Mass m = mass(h.poly, {h.height, h.floors, h.seed, mass_use(tag(t, "building"), tag(t, "building:use"), tag(t, "tourism"), tag(t, "overture"), h.floors), estates_at(la, lo)});
    if (m.more.empty()) return;
    std::vector<House> more;
    for (const auto& v : m.more) {
        House p;
        p.poly = v.p, p.base = v.z0, p.height = v.z1 - v.z0, p.floors = v.floors, p.seed = h.seed, p.street = false, p.deep = 0;
        p.piece = m.base > 24 ? kBase : kTower; // (an office tower that steps in goes on as it was)
        p.sides.assign(v.p.size(), Wall::front), p.hidden.assign(v.p.size(), 0.f);
        more.push_back(std::move(p));
    }
    h.piece = kBase;
    take(std::move(more), true, m.base, m.floors);
}

// The lot's own outline up to its base and the pieces over it. h: that outline in the cell's coordinates, on the ground.
void Gen::add_pieces(o3d::WritableMesh& m, const Lot& l, const House& h, V2d c, double k) const {
    volume_pictures();
    std::vector<House> on;
    for (House p : l.more) {
        for (V2d& q : p.poly) q = (q - c) * k;
        p.base += h.base, p.deep = p.street ? h.deep : 0.0;
        if (p.facade == 0) p.facade = h.facade;
        if (p.piece == kPart || p.piece == kTower || p.piece == kBase) { // (as the whole of it would be)
            p.kind = h.kind == Built::shed ? Built::drawn : h.kind, p.look = h.look, p.words = h.words && p.street;
            if (h.tall >= 0 && (p.floors >= 6 || p.base > h.base + 12)) p.tall = h.tall, p.tall_tint = h.tall_tint, p.tall_base = 0;
            if (p.kind != Built::drawn) p.sides = sides_from(p.poly, h.poly, h.sides, front_by_storeys(h.city) ? Wall::front : Wall::back, p.street);
        }
        p.city = h.city, p.roof = h.roof, p.roofed = h.roofed, p.tint = p.paint.r >= 0 ? p.paint : h.tint;
        if (p.tall >= 0 && p.paint.r < 0) p.tint = {static_cast<float>(p.tall_tint >> 16 & 255), static_cast<float>(p.tall_tint >> 8 & 255), static_cast<float>(p.tall_tint & 255)};
        on.push_back(std::move(p));
    }
    if (!l.bare) {
        House b = h;
        b.top = kFlat, b.gable = false;
        if (b.piece == kBase && b.height < 24) b.tall = -1;
        if (b.piece == kBase) add_volume(m, b), add_roof_garden(m, b.poly, b.base + b.height, on, b.seed, opt.decor > 0); // (its roof)
        else if (b.piece == kChurch) b.plain_mask = 0, add_volume(m, b); // (there it says where the door is: a part has it)
        else add_house(m, b);
    }
    for (const House& p : on) add_volume(m, p);
}

void Gen::volume_pictures() const {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    if (volumes_drawn) return;
    volumes_drawn = true; // (tried once: a full disk would have every tile try again)
    if (!write_volume_textures(sco_dir / "texture")) log::warn("routegen: the pictures of towers and churches could not be written");
}
