// Part of route_map_gen.cpp: houses that were built all alike (a terrace, a street of an estate, its blocks) look alike:
// the same storeys, roof, colour and front, each with the garden it has. Which ones they are: look_rules.hpp.

void Gen::find_series(const std::vector<Lot*>& all) const {
    std::vector<Twin> v;
    std::vector<Lot*> who;
    for (Lot* const l : all) {
        l->kin = -1;
        if (l->out.x != 0 || l->out.y != 0 || !l->skins.empty() || l->bare || !l->more.empty() || l->h.kind == Built::shed || l->h.kind == Built::shop || l->h.city < 0) continue;
        if (!built_in_series(all_looks()[static_cast<std::size_t>(l->h.city)])) continue;
        Twin t = twin_of(l->h.poly);
        if (t.area < 24) continue;
        if (const Beside b = beside(l->c); b.edge >= 0 && b.gap < 60) { // (a street's pieces have its name in common)
            const Edge& e = net.edges[static_cast<std::size_t>(b.edge)];
            t.street = e.name.empty() ? b.edge : static_cast<int>(std::hash<std::string>{}(e.name) & 0x3fffffff) | 0x40000000;
        }
        t.id = l->h.seed;
        v.push_back(t), who.push_back(l);
    }
    const auto of = series_of(v);
    for (std::size_t i = 0; i < who.size(); ++i) who[i]->kin = of[i];
}

int Gen::join_series(const std::vector<Lot*>& all, std::vector<std::vector<V2d>>& poly, std::vector<std::vector<Wall>>& sides) {
    std::map<int, std::vector<std::size_t>> rows;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i]->kin >= 0 && !poly[i].empty()) rows[all[i]->kin].push_back(i);
    // what most of them have
    const auto most = [&](const std::vector<std::size_t>& v, const auto& what) {
        std::map<int, int> n;
        for (const std::size_t i : v) ++n[static_cast<int>(what(all[i]->h))];
        return std::max_element(n.begin(), n.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    };
    int joined = 0;
    for (auto& [k, v] : rows) {
        std::sort(v.begin(), v.end(), [&](std::size_t a, std::size_t b) { return all[a]->h.seed < all[b]->h.seed; });
        const House first = all[v[0]]->h;
        std::vector<std::size_t> known;
        for (const std::size_t i : v)
            if (all[i]->counted) known.push_back(i);
        std::sort(known.begin(), known.end(), [&](std::size_t a, std::size_t b) { return all[a]->h.height < all[b]->h.height; });
        const House& tall = known.empty() ? first : all[known[known.size() / 2]]->h;
        const int floors = tall.floors, roof = most(v, [](const House& h) { return h.roof; });
        const double height = tall.height;
        const House like = tall; // (whose front they have)
        const bool gable = most(v, [](const House& h) { return h.gable; }) != 0;
        Rgb tint = first.tint;
        RoofTold told = first.told;
        for (const std::size_t i : v) {
            if (tint.r < 0) tint = all[i]->h.tint;
            if (told.shape == RoofTold::unknown) told = all[i]->h.told;
        }
        std::vector<double> front;
        for (const std::size_t i : v) { // its front is its first wall: the longest on the street
            auto& p = poly[i];
            auto& s = sides[i];
            std::size_t at = p.size();
            double best = 0;
            for (std::size_t w = 0; w < p.size() && w < s.size(); ++w)
                if (const double l = len(p[(w + 1) % p.size()] - p[w]); s[w] == Wall::front && l > best) best = l, at = w;
            if (at < p.size() && at > 0 && p.size() == s.size()) std::rotate(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(at), p.end()), std::rotate(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(at), s.end());
            if (best > 0) front.push_back(best);
        }
        double wide = first.poly.size() > 1 ? twin_of(first.poly).wide : 10;
        if (!front.empty()) std::sort(front.begin(), front.end()), wide = front[front.size() / 2];
        for (const std::size_t i : v) {
            House& h = all[i]->h;
            h.own = h.seed, h.seed = first.seed, h.alike = static_cast<float>((std::max)(1.0, wide)), h.uniform = true;
            h.facade = first.facade, h.roof = roof, h.gable = gable && poly[i].size() == 4 && floors <= 3, h.tint = tint;
            if (h.told.shape == RoofTold::unknown) h.told = told;
            if (all[i]->counted && std::fabs(h.height - height) > 1.6) continue; // (somebody has built on it)
            h.floors = floors, h.height = height;
            h.tall = like.tall, h.tall_base = like.tall_base, h.tall_tint = like.tall_tint; // (settle_high has their pictures)
            if (h.tall >= 0) h.kind = Built::drawn;
            else if (h.kind == Built::drawn) h.kind = like.kind;
            if (h.kind != Built::drawn) h.kind = floors >= 4 ? Built::flats : h.kind == Built::flats && first.kind == Built::flats ? Built::flats : Built::house;
            ++joined;
        }
    }
    return joined;
}
