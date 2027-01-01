// Part of route_map_gen.cpp: a crossing's traffic lights on the map, as its country has them (signal_looks.hpp: the rules,
// signal_models.hpp: the objects, junction_posts.hpp: where they stand).

const SignalLook& Gen::signals_here() {
    std::call_once(lights_once, [&] {
        double la = 0, lo = 0;
        fr.to_latlon({0, 0}, la, lo);
        lights_look = signal_look(hong_kong ? "HK" : british ? "GB" : land.empty() ? sign_country() : land, la, lo);
    });
    return lights_look;
}

// False: not one could be written (the game's own, then).
bool Gen::add_lights(map::MapTileData& t, int ci, const editor::JunctionResult& r, std::int32_t object) {
    const auto& c = net.clusters[static_cast<std::size_t>(ci)];
    const auto& l = signals_here();
    const bool old = old_signals(l, c.nodes.empty() ? ci : *std::min_element(c.nodes.begin(), c.nodes.end()));
    const auto stand = [&](SignalObject o, const editor::JunctionPole& p, V2d w) {
        o.old = old;
        const auto sco = sco_dir / (signal_stem(l, o) + ".sco");
        if (!write_signal_sco(sco_dir, l, o)) return false;
        {
            std::lock_guard<std::mutex> lk(abs_mu);
            sco_abs[path_utf8(sco)] = true;
        }
        put(t, sco, w, p.z, p.heading_deg, {std::to_string(p.light)}, object, true);
        return true;
    };
    if (!l.place.real || !write_signal_sco(sco_dir, l, {})) return false;
    const fs::path arrow = opt.omsi_root / "Sceneryobjects" / "Verkehrszeichen_MC" / "Ampel_VacArrow.sco";
    for (const auto& p : r.signals.poles) {
        const V2d w{c.c.x + p.x, c.c.y + p.y};
        if (p.kind == 3 || below_deck(w, p.z)) continue; // (the metrobus' own: add_crossing)
        SignalObject o;
        if (p.kind == 2) o.kind = p.host >= 0 ? SignalObject::walker : SignalObject::walker_post;
        else if (p.host >= 0) o.kind = SignalObject::head;
        else if (!p.over.empty() && !below_deck(w, p.z + editor::kArmHigh + 1)) {
            o.kind = SignalObject::arm, o.left = p.beam_left;
            for (const float d : p.over) o.over.push_back(std::round(d * 2.f) * 0.5f); // (few kinds of them)
        }
        o.low = l.low && p.place == 1;
        stand(o, p, w);
        if (p.over_light >= 0 && p.over_light != p.light) // the arrow of the cars that turn over the metrobus, above
            put(t, arrow, w + dir_of_heading(p.heading_deg) * (o.kind == SignalObject::arm ? 0.45 : 0.25), p.z + p.head_h + (l.count == 2 ? 1.5 : 1.05), p.heading_deg, {std::to_string(p.over_light)}, object, true);
    }
    return true;
}
