// Part of route_map_gen.cpp: which buildings get a drawn high front (tall_fronts.hpp) and the pictures of those.

namespace {
std::string used_for(const Tags& t) { // what a building is, as far as the map says
    const std::string& kind = tag(t, "building");
    if (!kind.empty() && kind != "yes") return kind;
    if (const std::string& u = tag(t, "building:use"); !u.empty()) return u;
    if (tag(t, "tourism") == "hotel" || tag(t, "tourism") == "hostel") return "hotel";
    if (!tag(t, "office").empty()) return "office";
    if (const std::string& s = tag(t, "shop"); s == "mall" || s == "department_store" || s == "supermarket") return s;
    if (const std::string& am = tag(t, "amenity"); am == "hospital" || am == "school" || am == "university" || am == "college" || am == "parking" || am == "clinic")
        return am;
    const std::string& group = tag(t, "overture");
    return group == "yes" ? std::string() : group;
}
double area_of_ring(const std::vector<V2d>& p) {
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) a += cross(p[i], p[(i + 1) % p.size()]);
    return std::fabs(a) * 0.5;
}
} // namespace

// A high front for this house, if it is one for it. t: its tags (null: none), area: m2, photos: it would have photographed
// fronts, part: it is drawn whatever it is
bool Gen::high_front(House& h, const Tags* t, double area, bool photos, bool part) const {
    TallAsk a;
    if (t) {
        a.use = used_for(*t);
        a.material = tag(*t, "building:material");
        if (a.material.empty()) a.material = tag(*t, "facade_material");
    }
    if (h.kind == Built::shed && a.use.empty()) return false;
    if (const CityLook* l = look_of_house(h)) a.look = l->id;
    a.floors = h.floors, a.area = area, a.seed = h.seed, a.colour = h.tint, a.part = part;
    a.photographed = photos ? photographed_storeys(h.city) : 0;
    return dress_tall(h, a);
}

// The colours they end up with, few to a cell and to the map, and their pictures, which are made meanwhile. What comes
// back says whether they are there.
std::future<bool> Gen::settle_high() {
    const int across = (std::max)(1, static_cast<int>(std::lround(fr.tile_span() / 100.0))); // (add_houses' cells)
    const double wide = fr.tile_span() / across;
    const auto pierced = [&](const Lot& l) {
        for (const auto& [a, b] : passages)
            for (const double t : {0.1, 0.3, 0.5, 0.7, 0.9})
                if (in_ring(l.h.poly, a + (b - a) * t)) return true;
        return false;
    };
    std::vector<TallUse> v;
    std::vector<House*> of;
    int cells = 0;
    const auto take = [&](House& h, int cell_) { // (one it is: its colour is settled with the others')
        if (h.tall < 0) return;
        TallUse u;
        u.seed = h.seed, u.area = area_of_ring(h.poly), u.floors = h.floors, u.cell = cell_;
        for (const V2d p : h.poly) u.c = u.c + p * (1.0 / static_cast<double>(h.poly.size()));
        u.f = {static_cast<Tall>(h.tall), h.tall_base, h.tall_tint};
        v.push_back(u), of.push_back(&h);
    };
    for (auto& [k, all] : lots) {
        const V2d org = fr.tile_origin(k.first, k.second);
        for (Lot& l : all) {
            if (l.stock >= 0 || !l.skins.empty()) continue;
            if (!passages.empty() && pierced(l)) { // (add_pierced draws it in parts: broad panes below the tracks)
                House as = l.h;
                as.floors = (std::max)(as.floors, 12);
                if (guessed_tint(as)) as.tint = {-1, -1, -1}; // (a tower's own usual ones are paler)
                if (l.h.tall < 0 && high_front(as, nullptr, area_of_ring(as.poly), false, true))
                    l.h.tall = as.tall, l.h.tall_tint = as.tall_tint, l.h.kind = Built::drawn;
                if (l.h.tall >= 0) l.h.tall_base = 1;
            }
            take(l.h, cells + (std::clamp)(static_cast<int>((l.c.x - org.x) / wide), 0, across - 1) * across +
                          (std::clamp)(static_cast<int>((l.c.y - org.y) / wide), 0, across - 1));
            if (l.h.tall >= 0) // (as high as what stands on it)
                for (const House& p : l.more) v.back().floors = (std::max)(v.back().floors, p.floors);
        }
        cells += across * across;
    }
    settle_tall(v);
    std::set<std::pair<Tall, unsigned>> used;
    std::map<Tall, int> n;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const TallFront& f = v[i].f;
        of[i]->tall = static_cast<signed char>(f.kind), of[i]->tall_base = static_cast<signed char>(f.base), of[i]->tall_tint = f.tint;
        used.insert({f.kind, f.tint}), ++n[f.kind];
        if (f.base > 0) used.insert({Tall::base, f.tint});
    }
    if (!v.empty()) {
        static constexpr const char* kSaid[kTalls] = {"glass",  "ribbon windows", "shops upstairs", "balconies", "closed balconies",
                                                      "panels", "galleries",      "stone",          "brick"};
        std::string s;
        for (const auto& [k, c] : n) s += (s.empty() ? "" : ", ") + std::to_string(c) + " " + kSaid[static_cast<std::size_t>(k)];
        log::info("routegen: houses: " + std::to_string(v.size()) + " with high fronts of our own (" + s + "), " + std::to_string(used.size()) + " pictures");
    }
    return std::async(std::launch::async, [this, used = std::move(used), dir = sco_dir / "texture", from = sco_dir.parent_path() / "texture"] {
        try {
            return write_tall_textures(dir, used, from, [this] { return job.cancelled(); });
        } catch (const std::exception& e) {
            log::warn(std::string("routegen: high fronts: ") + e.what());
            return false;
        }
    });
}
