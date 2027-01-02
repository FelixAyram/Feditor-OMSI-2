    // (included by mod_story.inc.cpp, before mod_phone.) Work with the refuse lorry: it is lent, and its round is the bins
    // that stand about the streets (mod_street_bins). The mates ride on its rear steps, get down where it stops, bring the
    // bins, tip them and take them back (oo_people_crew); or the player does all that on foot: F takes a bin by its handles
    // or a loose bag, a click throws the bag - into the lorry, if they are any good.
    //   The lorry's own frame: x right, y ahead, z up. Behind it, its comb takes a bin by its front (own_cars/enganches.json).
    struct RefuseLoad { // what the comb has or is to have
        std::int64_t bin = 0;
        float x = 0.f;     // where on the comb
        int mate = -1;     // who brings it; -1: the player
        int step = 0;      // 0 to the bin, 1 bringing it, 2 it hangs, 3 taking it back, 4 done
        float back[2]{};   // where the mate's feet were told to be
        double t = 0.0;
    };
    struct RefuseBag {
        std::size_t chunk = kNoChunk;
        int at = 0; // 0 lies there, 1 in the hand, 2 flies, 3 gone
        float x = 0.f, y = 0.f, z = 0.f, vx = 0.f, vy = 0.f, vz = 0.f, turn = 0.f, spin = 0.f, from = 0.f;
        double t = 0.0;
        float fx = 0.f, fy = 0.f;
    };
    struct Refuse {
        int at = 0; // 0 nothing, 1 the lorry is coming, 2 the round, 3 done: the lorry is to be left
        bool by_hand = false, here = false;
        double wait_t = 0.0; // (the test) the mates stay on their step until then
        // somebody else is at its wheel: it goes from bin to bin while the player rides on the rear step
        bool driven = false;
        int drive = 0; // 0 stands, 1 on its way to a bin, 2 about the streets: none around
        int step = 0;  // the player is on the step: -1 the left one, 1 the right one
        double drive_t = 0.0;
        std::vector<std::int64_t> skip; // the ones it does not stop at (again)
        bool side = false; // the lorry that lifts the big containers at its right, from the cab: nobody gets down
        const void* lorry = nullptr;
        double t = 0.0, none_t = 0.0, goal_t = 0.0, crew_t = 0.0, bag_t = 0.0, press_t = -1e9, sent_t = 0.0;
        int goal = 8, bins = 0, bags = 0, streak = 0, crashes = 0;
        double pay = 0.0;
        std::int64_t next = 0; // the bin the navigator goes to
        std::vector<RefuseLoad> loads;
        int lift = 0; // 0 down, 1 comb to its height, 2 up, 3 shaking, 4 down again
        double lift_t = 0.0;
        float arm = 0.f, comb = 0.f, lid = 0.f, full = 0.f, comb_to = 0.f;
        // (its arm: out, up, over, the grip. `held`: the container; from: where it stood, in the lorry's frame)
        float out = 0.f, up = 0.f, over = 0.f, grip = 0.f, out_to = 0.f;
        std::int64_t held = 0;
        std::array<float, 3> from{};
        double still_t = 0.0; // stands since
        std::int64_t cart = 0; // the bin the player pushes
        std::vector<RefuseBag> bag;
        std::size_t bag_mesh = kNoChunk;
        float power = 0.f; // of the throw, while the button is held
        bool f_was = false, l_was = false, f_test = false;
        std::array<std::array<double, 6>, 2> told{}; // each mate's last order
        std::array<bool, 2> hired{};
    } refuse;
    constexpr float kCombY = -4.66f, kArmY = -4.5f, kArmZ = 1.2f;
    const auto refuse_file = [&] { return std::string(refuse.side ? "Vehicles\\Feditor_Coches\\recolector_b.ovh" : "Vehicles\\Feditor_Coches\\recolector_a.ovh"); };
    const auto refuse_half = [](int kind) { return kind == 0 ? 0.365f : 0.535f; };             // from its middle to its front rim
    const auto refuse_reach = [](int kind) { return kind == 0 ? 0.72f : 0.98f; };              // from its middle to who pushes it
    auto refuse_lorry = [&]() -> OmsiBusInst* {
        if (!refuse.here) return nullptr;
        if (omsi_bus && omsi_bus.get() == refuse.lorry) return omsi_bus.get();
        for (auto& q : parked_buses)
            if (q.get() == refuse.lorry) return q.get();
        return nullptr;
    };
    // Heard from where the player is: the lorry's own, or what happens at x, y
    auto refuse_sound_at = [&](omsi::editor::SfxCue cue, float x, float y, float pitch = 1.f, float loud = 1.f) {
        const bool in = bus_drive_active && omsi_bus;
        const float d = std::hypot(x - (in ? omsi_bus->x : walk.x), y - (in ? omsi_bus->y : walk.y));
        if (sim_paused || d > 60.f) return;
        editor_sfx.play_own(cue, loud * (in ? 0.45f : 0.8f) / (1.f + d * d / 90.f), pitch);
    };
    auto refuse_sound = [&](omsi::editor::SfxCue cue, const OmsiBusInst& b, float pitch = 1.f) { refuse_sound_at(cue, b.x, b.y, pitch); };
    const auto refuse_frame_of = [](const OmsiBusInst& b) {
        XMFLOAT4X4 m;
        std::memcpy(&m, b.oo_body, sizeof(m));
        return m;
    };
    const auto refuse_out = [](const XMFLOAT4X4& m, float x, float y, float z) {
        XMFLOAT3 o;
        XMStoreFloat3(&o, XMVector3Transform(XMVectorSet(x, y, z, 1.f), XMLoadFloat4x4(&m)));
        return o;
    };
    const auto refuse_in = [](const XMFLOAT4X4& m, float x, float y, float z) {
        XMFLOAT3 o;
        XMStoreFloat3(&o, XMVector3Transform(XMVectorSet(x, y, z, 1.f), XMMatrixInverse(nullptr, XMLoadFloat4x4(&m))));
        return o;
    };
    auto refuse_bin = [&](std::int64_t k) -> StreetBin* {
        const auto it = bins.all.find(k);
        return it == bins.all.end() ? nullptr : &it->second;
    };
    // The mates: what 1 go there, 2 ride, 0 off. Said again only when it is something else
    auto refuse_tell = [&](int k, int what, double x, double y, double z, double h, float pace, bool hands) {
#ifdef OO_CREW_API
        auto& r = refuse;
        if (!people.sim || people.leaving) return;
        const std::array<double, 6> say{static_cast<double>(what), x, y, h, static_cast<double>(pace), hands ? 1.0 : 0.0};
        auto& was = r.told[static_cast<std::size_t>(k)];
        const bool same = say[0] == was[0] && std::hypot(say[1] - was[1], say[2] - was[2]) < 0.05 && std::fabs(say[3] - was[3]) < 1.5 && say[4] == was[4] && say[5] == was[5];
        if (same) return;
        was = say, r.hired[static_cast<std::size_t>(k)] = what != 0;
        oo_people_crew(people.sim, k, what, x, y, z, h, pace, hands ? 1 : 0);
#else
        (void)k, (void)what, (void)x, (void)y, (void)z, (void)h, (void)pace, (void)hands;
#endif
    };
    auto refuse_mate = [&](int k, std::uint32_t* who = nullptr) -> int {
#ifdef OO_CREW_API
        return people.sim && !people.leaving ? oo_people_crew_at(people.sim, k, who) : 0;
#else
        (void)k, (void)who;
        return 0;
#endif
    };
    auto refuse_mates_off = [&]() {
        for (int k = 0; k < 2; ++k)
            if (refuse.hired[static_cast<std::size_t>(k)]) refuse_tell(k, 0, 0.0, 0.0, 0.0, 0.0, 1.4f, false);
        refuse.told = {};
    };
    // A rubbish bag: soft, tied on top
    auto refuse_bag_mesh = [&]() -> std::size_t {
        if (refuse.bag_mesh != kNoChunk) return refuse.bag_mesh;
        std::vector<omsi::o3d::Vertex> v;
        std::vector<std::uint32_t> idx;
        constexpr int kUp = 9, kRound = 14;
        for (int i = 0; i <= kUp; ++i)
            for (int k = 0; k <= kRound; ++k) {
                const float e = static_cast<float>(i) / kUp, a = 6.2831853f * static_cast<float>(k % kRound) / kRound;
                // (its shape from the ground up, then the folds that run to the knot)
                static constexpr float kR[kUp + 1] = {0.f, 0.19f, 0.25f, 0.27f, 0.26f, 0.22f, 0.15f, 0.05f, 0.035f, 0.075f}, kZ[kUp + 1] = {0.f, 0.f, 0.05f, 0.15f, 0.26f, 0.35f, 0.42f, 0.465f, 0.485f, 0.55f};
                const float r = kR[i] * (1.f + 0.07f * std::sin(a * 5.f + e * 3.f) * (e > 0.2f ? 1.f : 0.4f) + 0.04f * std::sin(a * 3.f + 1.3f));
                omsi::o3d::Vertex q{};
                q.position[0] = std::sin(a) * r, q.position[1] = std::cos(a) * r, q.position[2] = kZ[i];
                v.push_back(q);
                if (i < kUp && k < kRound) {
                    const auto p = static_cast<std::uint32_t>(i * (kRound + 1) + k);
                    const auto w = static_cast<std::uint32_t>(kRound + 1);
                    idx.insert(idx.end(), {p, p + 1, p + w + 1, p, p + w + 1, p + w, p + w + 1, p + 1, p, p + w, p + w + 1, p});
                }
            }
        for (int i = 0; i <= kUp; ++i)
            for (int k = 0; k <= kRound; ++k) {
                const auto at = [&](int ii, int kk) { return v[static_cast<std::size_t>((std::clamp)(ii, 0, kUp) * (kRound + 1) + (kk + kRound) % kRound)].position; };
                const float *u0 = at(i - 1, k), *u1 = at(i + 1, k), *s0 = at(i, k - 1), *s1 = at(i, k + 1);
                const XMVECTOR up = XMVectorSet(u1[0] - u0[0], u1[1] - u0[1], u1[2] - u0[2], 0.f), side = XMVectorSet(s1[0] - s0[0], s1[1] - s0[1], s1[2] - s0[2], 0.f);
                XMVECTOR n = XMVector3Cross(up, side);
                auto& q = v[static_cast<std::size_t>(i * (kRound + 1) + k)];
                if (XMVectorGetX(XMVector3LengthSq(n)) < 1e-12f) n = XMVectorSet(0.f, 0.f, i ? 1.f : -1.f, 0.f);
                else if (XMVectorGetX(XMVector3Dot(n, XMVectorSet(q.position[0], q.position[1], 0.f, 0.f))) < 0.f) n = -n; // (outwards)
                XMFLOAT3 o;
                XMStoreFloat3(&o, XMVector3Normalize(n));
                q.normal[0] = o.x, q.normal[1] = o.y, q.normal[2] = o.z;
            }
        std::vector<omsi::gfx::dx12::ProcMeshSubrange> parts(1);
        parts[0].index_start = 0, parts[0].index_count = static_cast<std::uint32_t>(idx.size()), parts[0].has_solid = true;
        parts[0].solid_rgba[0] = 0.045f, parts[0].solid_rgba[1] = 0.05f, parts[0].solid_rgba[2] = 0.055f, parts[0].solid_rgba[3] = 1.f;
        if (!renderer.append_textured_mesh_merged(v.data(), static_cast<std::uint32_t>(v.size()), idx.data(), static_cast<std::uint32_t>(idx.size()), parts)) return kNoChunk;
        refuse.bag_mesh = renderer.chunk_count() - 1;
        (void)renderer.make_chunk_person(refuse.bag_mesh, nullptr, static_cast<std::uint32_t>(v.size())); // (never picked with the mouse)
        renderer.set_chunk_visible(refuse.bag_mesh, false);
        return refuse.bag_mesh;
    };
    auto refuse_bags_clear = [&]() {
        for (auto& g : refuse.bag)
            if (g.chunk != kNoChunk) renderer.release_chunk_gpu(g.chunk);
        refuse.bag.clear();
    };
    auto refuse_bag_draw = [&](RefuseBag& g) {
        if (g.chunk == kNoChunk) return;
        const XMMATRIX m = XMMatrixTranslation(0.f, 0.f, -0.25f) * XMMatrixRotationX(g.spin) * XMMatrixRotationZ(-g.turn) * XMMatrixTranslation(g.x, g.y, g.z + 0.25f);
        renderer.set_chunk_world_matrix(g.chunk, store_world_transposed(m).data());
        renderer.set_chunk_visible(g.chunk, true);
    };
    auto refuse_put_back = [&](StreetBin& b) { bin_put(b, b.hx, b.hy, b.hz, b.hyaw), b.lid = 0.f, b.user = 0; };
    auto refuse_cart_off = [&]() {
        if (!refuse.cart) return;
        if (auto* b = refuse_bin(refuse.cart)) b->user = 0;
        refuse.cart = 0;
        if (walk.cart.on && !walk.cart.who) walk_leave_cart();
    };
    // Its driver lets go of the wheel: the brake on, or the pedals the player's
    auto refuse_wheel_off = [&](bool driving) {
        auto& r = refuse;
        if (!r.drive) return;
        r.drive = 0;
        ai_trip = AiTrip{}, ai_trip_on_flag = false, ai_drive = AiDrive{}, autopilot = BusAutopilot{};
        if (auto* b = refuse_lorry(); b && b->oo) oo_set_analog(b->oo, driving ? 0 : 1, 0.f, driving ? 0.f : 1.f, 0.f);
    };
    auto refuse_step_off = [&](const OmsiBusInst* b) {
        auto& r = refuse;
        if (!r.step) return;
        if (b && coop_walk_active) {
            const auto p = refuse_out(refuse_frame_of(*b), static_cast<float>(r.step) * 1.55f, -4.9f, 0.3f);
            walk.x = p.x, walk.y = p.y, walk.z = coop_ground(p.x, p.y, p.z + 0.8f);
        }
        r.step = 0, walk_ride = nullptr;
    };
    // All of it over: the bins home, nobody left on the lorry
    auto refuse_clear = [&]() {
        auto& r = refuse;
        refuse_cart_off();
        for (const auto& l : r.loads)
            if (auto* b = refuse_bin(l.bin)) refuse_put_back(*b);
        r.loads.clear();
        if (auto* c = refuse_bin(r.held)) refuse_put_back(*c);
        r.held = 0, r.out = r.up = r.over = r.grip = 0.f;
        refuse_mates_off();
        refuse_bags_clear();
        refuse_step_off(refuse_lorry());
        refuse_wheel_off(bus_drive_active);
        r.lift = 0, r.next = 0, r.arm = r.lid = r.comb = 0.f;
        if (auto* b = refuse_lorry(); b && b->oo)
            for (const char* v : {"serv_brazo", "serv_peine", "serv_baliza_A", "serv_baliza_B", "serv_brazo_sale", "serv_brazo_sube", "serv_brazo_vuelca", "serv_pinza"}) oo_set_var(b->oo, v, 0.f);
    };
    auto refuse_lorry_gone = [&]() {
        auto& r = refuse;
        if (auto* b = refuse_lorry()) {
            if (b == omsi_bus.get()) despawn_omsi_bus();
            else
                for (std::size_t i = 0; i < parked_buses.size(); ++i)
                    if (parked_buses[i].get() == b) {
                        bus_release(*parked_buses[i]);
                        parked_buses.erase(parked_buses.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
        }
        r.lorry = nullptr, r.here = false, r.at = 0;
    };
    // Why it cannot be begun now, or nothing
    auto refuse_why = [&](bool driving) -> const char* {
        namespace i18n = omsi::ui::i18n;
        std::error_code ec;
        if (!bins_here() || !std::filesystem::exists(cfg.omsi_root / std::filesystem::u8path(refuse_file()), ec)) return i18n::tr_lit("Hace falta el pack de vehículos de Feditor, con los de servicio.");
        if (refuse.at || ai_tow.busy) return i18n::tr_lit("Primero terminá el trabajo que tenés.");
        if (story.line_at || (story.job != StoryJob::None && story.job != StoryJob::Offer) || omsi::duty::current().active) return i18n::tr_lit("Primero terminá el trabajo que tenés.");
        if (driving || !coop_walk_active) return i18n::tr_lit("Bajate con F7: el camión se toma a pie.");
        return nullptr;
    };
    auto refuse_begin = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        float p[4];
        if (pending_bus_spawn || !story_place(walk.x, walk.y, 9.f, 120.f, true, p)) return story_note(i18n::tr_lit("No hay una calle cerca donde dejar el camión."), 2);
        bins.on = true;
        const bool hand = r.by_hand, side = r.side, driven = r.driven && hand && !side;
        const auto mesh = r.bag_mesh;
        r = {};
        r.by_hand = hand, r.side = side, r.driven = driven, r.bag_mesh = mesh;
        r.at = 1, r.t = now, r.goal = 8 + 2 * story_tier(4), r.crashes = story.crashes;
        bus_spawn_at = std::array<float, 3>{p[0], p[1], p[3]};
        bus_spawn_keep_next = omsi_bus != nullptr;
        r.lorry = omsi_bus.get(); // (until it is there: the one before it)
        request_spawn_omsi_bus(story_u8(cfg.omsi_root / std::filesystem::u8path(refuse_file())));
        story.next_offer = now + 1e6;
        story_goal(p[0] + tile_ox, p[1] + tile_oy, p[2], i18n::tr_lit("Camión recolector"));
        story_note(driven ? i18n::tr_lit("El camión recolector está llegando, con chofer. Subite al estribo de atrás con F.") : i18n::tr_lit("El camión recolector está llegando."));
    };
    auto refuse_end = [&](double now, bool fault) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        if (!r.at) return;
        const bool begun = r.at == 2;
        refuse_clear();
        story_shared.goal = false;
        story.next_offer = now + story_random(15.0, 35.0);
        if (begun && story.on && (r.bins || r.bags || fault)) {
            const double stars = (std::clamp)((fault ? 3.4 : 5.0) - 0.6 * (std::max)(0, story.crashes - r.crashes), 1.0, 5.0);
            const double pay = std::round(r.pay * kStoryPay[story_tier(4)] * (0.6 + 0.08 * stars));
            const int xp = r.bins * 6 + r.bags * 3, lv = story_level();
            ++story.jobs, story.stars += stars, story.xp += xp;
            story_rate(4, stars, xp);
            char b[64];
            std::snprintf(b, sizeof(b), "  %.1f/5", stars);
            if (pay >= 1.0) story_earn(pay, 0.0, std::string(i18n::tr_lit("Recolección")) + b);
            if (!fault) story_meta_add(stars, pay);
            if (story_level() > lv) story_note(std::string(i18n::tr_lit("Subiste de nivel")) + ": " + std::to_string(story_level()), 1);
        }
        r.at = r.here ? 3 : 0;
        if (r.at) story_note(r.driven ? i18n::tr_lit("Listo: el camión lo devuelve tu compañero.") : i18n::tr_lit("Listo: estacioná, bajate con F7 y dejá el camión ahí."));
    };
    // ----- the bags: some lie about, one is in the hand, one flies
    auto refuse_bags_tick = [&](double now, float dt, OmsiBusInst* b, bool foot, bool take, bool hold, bool let_go) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        const float cx = foot ? walk.x : b ? b->x : camera.target_x, cy = foot ? walk.y : b ? b->y : camera.target_y;
        std::erase_if(r.bag, [&](RefuseBag& g) {
            const bool off = g.at == 3 || (g.at == 0 && std::hypot(g.x - cx, g.y - cy) > 260.f);
            if (off && g.chunk != kNoChunk) renderer.release_chunk_gpu(g.chunk);
            return off;
        });
        if (r.bag.size() < 9 && now - r.bag_t > 1.3) {
            r.bag_t = now;
            const auto first = refuse_bag_mesh();
            float p[4];
            if (first != kNoChunk && story_place(cx, cy, 14.f, 150.f, false, p)) {
                const float z = coop_ground(p[0], p[1], p[2] + 1.5f);
                const int n = story_random(0.0, 1.0) < 0.35 ? 2 : 1;
                for (int k = 0; k < n && std::fabs(z - p[2]) < 1.2f; ++k) {
                    RefuseBag g;
                    const auto ch = renderer.clone_chunk(first);
                    if (!ch) break;
                    g.chunk = *ch;
                    g.x = p[0] + 0.55f * static_cast<float>(k), g.y = p[1] + 0.2f * static_cast<float>(k), g.z = z, g.turn = static_cast<float>(story_random(0.0, 6.2)), g.spin = static_cast<float>(story_random(-0.12, 0.12));
                    refuse_bag_draw(g);
                    r.bag.push_back(g);
                }
            }
        }
        RefuseBag* held = nullptr;
        for (auto& g : r.bag)
            if (g.at == 1) held = &g;
        const float cp = std::cos(walk.pitch), lx = std::sin(walk.yaw) * cp, ly = std::cos(walk.yaw) * cp, lz = std::sin(walk.pitch);
        if (held && !foot) held->at = 0, held->z = coop_ground(held->x, held->y, held->z + 0.5f), held->spin = 0.f, refuse_bag_draw(*held), held = nullptr;
        if (foot && take && !held) {
            float best = 1.9f;
            for (auto& g : r.bag) {
                const float dx = g.x - walk.x, dy = g.y - walk.y, d = std::hypot(dx, dy);
                if (g.at == 0 && d < best && std::fabs(g.z - walk.z) < 1.4f && (d < 0.8f || (dx * lx + dy * ly) > 0.4f * d * cp)) best = d, held = &g;
            }
            if (held) held->at = 1, r.power = 0.f;
        } else if (held && take) { // (put down)
            held->at = 0, held->x = walk.x + std::sin(walk.yaw) * 0.7f, held->y = walk.y + std::cos(walk.yaw) * 0.7f, held->z = coop_ground(held->x, held->y, walk.z + 1.f), held->spin = 0.f;
            refuse_bag_draw(*held), held = nullptr;
        }
        if (held) {
            r.power = hold ? (std::min)(1.f, r.power + dt / 0.9f) : let_go ? r.power : 0.f;
            const float rx = std::cos(walk.yaw), ry = -std::sin(walk.yaw), back = 0.5f - 0.62f * r.power, sway = 0.02f * std::sin(static_cast<float>(now) * 7.f) * (std::min)(1.f, std::hypot(walk.vx, walk.vy));
            held->x = walk.x + std::sin(walk.yaw) * back + rx * 0.36f, held->y = walk.y + std::cos(walk.yaw) * back + ry * 0.36f;
            held->z = walk.z + walk.lift + 0.72f + 0.35f * r.power + sway, held->turn = walk.yaw, held->spin = -0.5f * r.power;
            if (let_go) {
                const float v = 4.6f + 5.4f * r.power;
                held->at = 2, held->t = now, held->fx = walk.x, held->fy = walk.y;
                held->x = walk.x + lx * 0.55f + rx * 0.15f, held->y = walk.y + ly * 0.55f + ry * 0.15f, held->z = walk.z + walk.lift + 1.4f + lz * 0.4f;
                held->vx = lx * v + walk.vx, held->vy = ly * v + walk.vy, held->vz = lz * v + 1.9f;
                r.power = 0.f, coop_self_av.cast = 1.f;
            }
            refuse_bag_draw(*held);
        }
        for (auto& g : r.bag) {
            if (g.at != 2 || dt <= 0.f) continue;
            const int n = (std::clamp)(static_cast<int>(dt / 0.012f) + 1, 1, 12);
            const float h = dt / static_cast<float>(n);
            const float ground = coop_ground(g.x, g.y, g.z + 0.4f);
            for (int k = 0; k < n && g.at == 2; ++k) {
                g.vz -= 9.81f * h;
                const float px = g.x, py = g.y, pz = g.z;
                g.x += g.vx * h, g.y += g.vy * h, g.z += g.vz * h, g.spin -= 3.2f * h;
                if (b) {
                    const auto m = refuse_frame_of(*b);
                    const auto q = refuse_in(m, g.x, g.y, g.z + 0.25f), w = refuse_in(m, px, py, pz + 0.25f);
                    // (in through the back: the hopper is open from its rim up to the tail gate)
                    if (std::fabs(q.x) < 1.f && q.y > -4.25f && q.y < -2.9f && q.z > 1.3f && q.z < 2.6f) {
                        g.at = 3, g.t = now;
                        refuse_sound_at(omsi::editor::SfxCue::BagIn, g.x, g.y);
                        ++r.bags, ++r.streak, r.full = (std::min)(1.f, r.full + 0.08f);
                        const float d = std::hypot(g.fx - g.x, g.fy - g.y);
                        const double won = 2.0 + 0.4 * d + 0.5 * (std::min)(r.streak - 1, 6);
                        r.pay += won;
                        char t[128];
                        std::snprintf(t, sizeof(t), i18n::tr_lit("¡Adentro! %.0f m, %d seguidas"), static_cast<double>(d), r.streak);
                        story_note(std::string(t) + (story.on ? "  +" + story_money(won) : std::string()), 1);
                        break;
                    }
                    if (std::fabs(q.x) < 1.42f && q.y > -4.72f && q.y < 4.6f && q.z > 0.2f && q.z < 3.45f && !(std::fabs(q.x) < 1.f && q.y < -2.9f && q.z > 1.3f && q.z < 2.6f)) { // (its sides, its rim)
                        g.x = px, g.y = py, g.z = pz;
                        const auto c = refuse_out(m, 0.f, 0.f, 0.f), ax = refuse_out(m, 1.f, 0.f, 0.f), ay = refuse_out(m, 0.f, 1.f, 0.f);
                        const bool side = std::fabs(w.x) >= 1.42f, top = !side && w.z >= 3.45f;
                        const float nx = side ? ax.x - c.x : ay.x - c.x, ny = side ? ax.y - c.y : ay.y - c.y, vn = g.vx * nx + g.vy * ny;
                        if (top) g.vz = std::fabs(g.vz) * 0.2f, g.vx *= 0.6f, g.vy *= 0.6f, g.z += 0.01f;
                        else g.vx -= 1.25f * vn * nx, g.vy -= 1.25f * vn * ny;
                        if (top && std::fabs(g.vz) < 0.3f) g.vx += (ax.x - c.x) * (w.x < 0.f ? -0.6f : 0.6f), g.vy += (ax.y - c.y) * (w.x < 0.f ? -0.6f : 0.6f); // (off its roof)
                    }
                }
                if (g.z <= ground) {
                    g.z = ground;
                    if (g.vz < -1.5f) refuse_sound_at(omsi::editor::SfxCue::BagSoft, g.x, g.y, 1.f, (std::min)(1.f, -g.vz * 0.16f));
                    if (g.vz < -1.2f) g.vz *= -0.18f, g.vx *= 0.45f, g.vy *= 0.45f;
                    else {
                        g.at = 0, g.vx = g.vy = g.vz = 0.f, g.spin = 0.1f;
                        if (r.streak > 1) story_note(i18n::tr_lit("Se cortó la racha."));
                        r.streak = 0;
                    }
                }
            }
            if (g.at == 2 && now - g.t > 8.0) g.at = 0, g.z = ground;
            if (g.at == 3) renderer.set_chunk_visible(g.chunk, false);
            else refuse_bag_draw(g);
        }
        coop_self_av.hold_to = held ? 1.f : 0.f, coop_self_av.aim = held ? r.power : 0.f;
        return held != nullptr;
    };
    // The lorry's parts: its lights, the rubbish in it and the plate that presses it
    auto refuse_parts = [&](OmsiBusInst& b, double now, float dt, float kmh, bool busy) {
        auto& r = refuse;
        static double s_press_told = -1e9;
        if (r.full > 0.7f && !busy && now - r.press_t > 8.0) r.press_t = now, refuse_sound(omsi::editor::SfxCue::RefusePress, b);
        const float pt = static_cast<float>(now - r.press_t);
        const auto seg = [&](float a, float e) { return (std::clamp)((pt - a) / (e - a), 0.f, 1.f); };
        const bool presses = pt >= 0.f && pt < 6.4f;
        if (presses || now - s_press_told < 0.2) {
            if (presses) s_press_told = now;
            // (the plate down with its shovel open, the shovel in, up with all it has, open again)
            oo_set_var(b.oo, "serv_pala", presses ? seg(1.5f, 2.9f) * (1.f - seg(4.8f, 6.2f)) : 0.f);
            oo_set_var(b.oo, "serv_placa", presses ? seg(0.f, 1.4f) * (1.f - seg(3.f, 4.6f)) : 0.f);
            if (pt > 3.f && presses) r.full = (std::max)(0.f, r.full - dt * 0.6f);
        }
        const bool works = busy || presses, blink = std::fmod(now, 0.9) < 0.45;
        oo_set_var(b.oo, "serv_carga", r.full);
        oo_set_var(b.oo, "serv_baliza_A", (works || kmh < 25.f) && blink ? 1.f : 0.f);
        oo_set_var(b.oo, "serv_baliza_B", (works || kmh < 25.f) && !blink ? 1.f : 0.f);
    };
    // Where the navigator goes next: the nearest of the ones this lorry takes
    auto refuse_where = [&](OmsiBusInst& b, const XMFLOAT4X4& body, double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        if (now - r.goal_t <= 1.0) return;
        r.goal_t = now;
        const auto skips = [&](std::int64_t k) { return std::find(r.skip.begin(), r.skip.end(), k) != r.skip.end(); };
        if (r.next && skips(r.next)) r.next = 0;
        const auto* was = r.next ? refuse_bin(r.next) : nullptr;
        if (was && now - was->emptied >= 1200.0 && std::hypot(was->hx - b.x, was->hy - b.y) <= 300.f) return void(r.none_t = now);
        r.next = 0;
        float best = 1e9f;
        for (const auto& [k, c] : bins.all) {
            if ((c.kind == 2) != r.side || now - c.emptied < 1200.0 || skips(k)) continue;
            // (none in a street the lorry would have to turn round in, or back out of. Not known: any)
            if (const int w = ways_at(c.hx, c.hy); w == -1 || w == -2) continue;
            // (its arm is on the right: only what one drives past on that side. A container looks to the street)
            if (r.side && ways.ready && ways.table.good >= 1.f && !ways.table.passed(c.hx + tile_ox, c.hy + tile_oy, std::cos(c.hyaw), -std::sin(c.hyaw), 6.5f)) continue;
            const auto q = refuse_in(body, c.hx, c.hy, c.hz);
            // (the lorry does not turn round for the one behind it while there are others ahead)
            const float d = std::hypot(q.x, q.y) * (q.y < -12.f ? 3.f : 1.f);
            if (d < best && std::fabs(q.z) < 12.f) best = d, r.next = k;
        }
        if (r.side && !r.next) {
            // (a map with hardly any parking space has none of the big ones, and that lorry would have no work: the nearest
            // smaller one on its side becomes one of them, out of sight, until its street is let go again)
            StreetBin* grows = nullptr;
            best = 1e9f;
            for (auto& [k, c] : bins.all) {
                const float d = std::hypot(c.hx - b.x, c.hy - b.y);
                if (c.kind == 2 || c.user || now - c.emptied < 1200.0 || d < 40.f || d >= best || std::fabs(c.hz - b.z) > 12.f) continue;
                if (const int w = ways_at(c.hx, c.hy); w == -1 || w == -2) continue;
                if (ways.ready && ways.table.good >= 1.f && !ways.table.passed(c.hx + tile_ox, c.hy + tile_oy, std::cos(c.hyaw), -std::sin(c.hyaw), 6.5f)) continue;
                if (std::any_of(bins.all.begin(), bins.all.end(), [&](const auto& o) { return o.second.kind == 2 && std::hypot(o.second.hx - c.hx, o.second.hy - c.hy) < 26.f; })) continue;
                best = d, grows = &c, r.next = k;
            }
            if (grows) {
                auto& c = *grows;
                bin_let_go(c);
                if (c.kind == 0) c.hx -= std::sin(c.hyaw) * 0.38f, c.hy -= std::cos(c.hyaw) * 0.38f; // (deeper: its front stays at the kerb)
                c.kind = 2, c.lid = 0.f;
                bin_put(c, c.hx, c.hy, c.hz, c.hyaw);
                log::info("refuse: no big container around, one put " + std::to_string(static_cast<int>(best)) + " m away");
            }
        }
        if (const auto* c = r.next ? refuse_bin(r.next) : nullptr) {
            r.none_t = now;
            story_goal(c->hx + tile_ox, c->hy + tile_oy, c->hz, c->kind ? i18n::tr_lit("Contenedor") : i18n::tr_lit("Tacho"));
        } else {
            story_shared.goal = false;
        }
    };
    // ----- the lorry with the arm: it stops with a container at its right and does the rest by itself
    //   The pins of the container come to x 1.10 + 2 out, y 1.80, z 1.10 + 2.25 up; it goes over about (0.40, 1.10).
    constexpr float kPinX = 1.10f, kPinY = 1.80f, kOut = 2.f, kUp = 2.25f, kOverX = 0.40f, kOverZ = 1.10f;
    auto refuse_side_tick = [&](double now, float dt, OmsiBusInst& b, const XMFLOAT4X4& body, float kmh) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        const float head = std::atan2(body._21, body._22);
        if (kmh > 0.8f) r.still_t = now;
        auto* c = refuse_bin(r.held);
        if (r.lift && !c) r.lift = 9, r.held = 0; // (gone with its street: the arm comes home)
        if (!r.lift && now - r.still_t > 0.6 && r.bins < r.goal) {
            float best = 1e9f;
            std::int64_t k = 0;
            std::array<float, 3> at{};
            for (const auto& [id, o] : bins.all) {
                if (o.kind != 2 || !o.whole || o.user || now - o.emptied < 1200.0 || std::hypot(o.hx - b.x, o.hy - b.y) > 12.f) continue;
                const auto q = refuse_in(body, o.at._41, o.at._42, o.at._43);
                const float turn = std::remainder(bin_yaw(o) - (head - 1.5707963f), 6.2831853f), d = std::fabs(q.y - kPinY);
                if (d > 0.6f || q.x < 1.98f || q.x > kPinX + kOut || std::fabs(q.z) > 0.7f || std::fabs(turn) > 0.45f || d >= best) continue;
                best = d, k = id, at = {q.x, q.y, turn};
            }
            if (k) {
                r.lift = 1, r.lift_t = now, r.held = k, r.from = at, r.out_to = (at[0] - kPinX) / kOut;
                c = refuse_bin(k), c->user = 2;
                refuse_sound(omsi::editor::SfxCue::RefuseLift, b, 1.12f);
            }
        }
        const auto towards = [&](float& v, float to, float per_s) {
            v += (std::clamp)(to - v, -per_s * dt, per_s * dt);
            return std::fabs(to - v) < 1e-4f;
        };
        const auto next = [&](int n) { r.lift = n, r.lift_t = now; };
        switch (r.lift) {
        case 1: // out to it
            if (towards(r.out, r.out_to, 0.42f)) next(2);
            break;
        case 2:
            if (towards(r.grip, 1.f, 2.2f)) next(3), refuse_sound(omsi::editor::SfxCue::RefuseLift, b);
            break;
        case 3: { // up beside the lorry, and in over its side at the top
            const bool top = towards(r.up, 1.f, 0.4f);
            if (towards(r.out, r.up > 0.6f ? 0.f : (std::min)(r.out, 0.46f), 0.55f) && top) next(4);
            break;
        }
        case 4:
            r.lid = (std::clamp)((r.over - 0.45f) / 0.3f, 0.f, 1.f);
            if (towards(r.over, 1.f, 0.6f)) next(5), refuse_sound(omsi::editor::SfxCue::RefuseKnock, b, 0.9f);
            break;
        case 5: // (a couple of knocks to have it all out)
            r.over = 1.f - 0.05f * std::fabs(std::sin(static_cast<float>(now - r.lift_t) * 7.f)), r.lid = 1.f;
            if (now - r.lift_t > 1.4) {
                if (c && now - c->emptied > 600.0) {
                    const bool neat = std::fabs(r.from[1] - kPinY) < 0.15f;
                    c->emptied = now;
                    ++r.bins, r.pay += neat ? 15.0 : 12.0, r.full = (std::min)(1.f, r.full + 0.75f);
                    if (neat) story_note(std::string(i18n::tr_lit("¡Justo al lado!")) + (story.on ? "  +" + story_money(3.0) : std::string()), 1);
                }
                next(6), refuse_sound(omsi::editor::SfxCue::RefuseDown, b);
            }
            break;
        case 6:
            r.lid = (std::clamp)((r.over - 0.4f) / 0.3f, 0.f, 1.f);
            if (towards(r.over, 0.f, 0.65f)) next(7);
            break;
        case 7: { // out over its place, then down
            const bool there = towards(r.out, r.out_to, 0.55f);
            if (r.out > (std::min)(r.out_to, 0.46f) - 1e-3f && towards(r.up, 0.f, 0.42f) && there) next(8), refuse_sound(omsi::editor::SfxCue::BagSoft, b, 0.75f);
            break;
        }
        case 8:
            if (towards(r.grip, 0.f, 2.2f)) {
                if (c) {
                    // (where it was; the lorry gone from there: where it is now)
                    const auto p = refuse_out(body, kPinX + kOut * r.out, kPinY, 0.f);
                    if (std::hypot(p.x - c->hx, p.y - c->hy) < 0.8f) refuse_put_back(*c);
                    else bin_put(*c, p.x, p.y, coop_ground(p.x, p.y, p.z + 0.6f), head - 1.5707963f), c->lid = 0.f, c->user = 0;
                }
                r.held = 0, c = nullptr;
                next(9);
            }
            break;
        case 9:
            r.lid = 0.f;
            towards(r.over, 0.f, 0.65f), towards(r.up, 0.f, 0.42f), towards(r.grip, 0.f, 2.2f);
            if (towards(r.out, 0.f, 0.6f) && r.over <= 0.f && r.up <= 0.f) r.lift = 0;
            break;
        default: break;
        }
        if (c && r.lift >= 2 && r.lift <= 8) {
            // (from where it stood into the grip; back out of it as it is put down)
            const float in = r.lift == 2 ? r.grip : r.lift == 8 ? r.grip : 1.f;
            const float x = kPinX + (r.from[0] - kPinX - kOut * r.out_to) * (1.f - in), y = kPinY + (r.from[1] - kPinY) * (1.f - in), turn = -1.5707963f + r.from[2] * (1.f - in);
            const XMFLOAT4X4 rest = bin_place(x, y, 0.f, turn);
            const XMMATRIX at = XMLoadFloat4x4(&rest) * XMMatrixTranslation(-kOverX, 0.f, -kOverZ) * XMMatrixRotationY(-150.f / 57.29578f * r.over) * XMMatrixTranslation(kOverX + kOut * r.out, 0.f, kOverZ + kUp * r.up);
            XMStoreFloat4x4(&c->at, at * XMLoadFloat4x4(&body));
            c->lid = r.lid, c->moved = true;
        }
        refuse_parts(b, now, dt, kmh, r.lift != 0);
        oo_set_var(b.oo, "serv_brazo_sale", r.out);
        oo_set_var(b.oo, "serv_brazo_sube", r.up);
        oo_set_var(b.oo, "serv_brazo_vuelca", r.over);
        oo_set_var(b.oo, "serv_pinza", r.grip);
        static double s_said = -100.0;
        if (kmh > 6.f && r.lift && r.lift < 9 && now - s_said > 12.0) s_said = now, story_note(i18n::tr_lit("¡Esperá! El brazo todavía está afuera."), 2);
        refuse_where(b, body, now);
        if (r.bins >= r.goal && !r.lift) refuse_end(now, false);
    };
    // ----- somebody else at its wheel (the traffic's own way of driving, mod_omsi_bus): F on the rear step and it goes to the
    // next bin; F again gets down, when it stands. Whoever takes the wheel with F7 drives it from then on.
    const auto refuse_at_step = [&](const XMFLOAT4X4& body) -> int {
        const auto q = refuse_in(body, walk.x, walk.y, walk.z);
        return std::fabs(q.z) < 1.3f && q.y > -6.f && q.y < -3.8f && std::fabs(q.x) > 0.45f && std::fabs(q.x) < 2.3f ? (q.x < 0.f ? -1 : 1) : 0;
    };
    auto refuse_driver = [&](double now, OmsiBusInst& b, const XMFLOAT4X4& body, float kmh, bool foot, bool& press) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        if (!foot || &b != omsi_bus.get() || !r.by_hand) {
            if (foot) refuse_step_off(&b);
            r.step = 0, walk_ride = nullptr;
            refuse_wheel_off(bus_drive_active && &b == omsi_bus.get());
            if (bus_drive_active && r.driven) r.driven = false, story_note(i18n::tr_lit("Ahora manejás vos."));
            return;
        }
        const auto hook = refuse_out(body, 0.f, kCombY - 0.4f, 0.f);
        const auto stop = [&] { ai_trip.place = ai_trip.on = true, ai_trip.hold = 1e9f, r.drive = 0, r.drive_t = now; }; // (on its brake)
        if (!r.step) {
            if (!press || r.cart || r.lift || !r.loads.empty()) return;
            const int s = refuse_at_step(body);
            // (what is in reach goes before the step: a bag, a bin that is still full)
            if (!s || std::any_of(r.bag.begin(), r.bag.end(), [&](const RefuseBag& g) { return g.at == 1 || (g.at == 0 && std::hypot(g.x - walk.x, g.y - walk.y) < 1.9f); })) return;
            if (std::any_of(bins.all.begin(), bins.all.end(), [&](const auto& q) { return q.second.kind < 2 && !q.second.user && std::hypot(q.second.at._41 - walk.x, q.second.at._42 - walk.y) < 2.1f && (now - q.second.emptied > 600.0 || std::hypot(q.second.at._41 - q.second.hx, q.second.at._42 - q.second.hy) > 1.5f); })) return;
            press = false;
            r.step = s, r.drive_t = now;
            walk_ride = [&, s](float p[3], float& h) {
                auto* q = refuse_lorry();
                if (!q || !refuse.step) return false;
                const auto m = refuse_frame_of(*q);
                const auto at = refuse_out(m, static_cast<float>(s) * 0.98f, -4.56f, 0.46f);
                p[0] = at.x, p[1] = at.y, p[2] = at.z, h = std::atan2(m._21, m._22);
                return true;
            };
            // (what the player left where the lorry stands is left for good)
            for (const auto& [k, c] : bins.all)
                if (c.kind < 2 && std::hypot(c.hx - hook.x, c.hy - hook.y) < 13.f) r.skip.push_back(k);
            if (r.skip.size() > 400) r.skip.erase(r.skip.begin(), r.skip.begin() + 200);
            r.goal_t = 0.0;
            return;
        }
        if (press) {
            press = false;
            if (kmh < 4.f) {
                stop();
                refuse_step_off(&b);
                return;
            }
            story_note(i18n::tr_lit("Esperá a que pare para bajar."), 2);
        }
        if (now - r.drive_t < 0.8) return;
        const auto* c = r.next ? refuse_bin(r.next) : nullptr;
        const bool due = c && now - c->emptied >= 1200.0;
        const auto take_wheel = [&] { autopilot = BusAutopilot{}, autopilot.on = autopilot.ai = true, autopilot.t = 100.f; };
        static double s_look = 0.0;
        if (r.drive != 1 && due && now - s_look > 0.5) {
            // (there already?)
            if (const auto q = refuse_in(body, c->hx, c->hy, c->hz); r.drive == 0 && std::fabs(q.x) < 7.f && q.y > -14.f && q.y < 0.f) return;
            s_look = now;
            ai_trip = AiTrip{}, ai_drive = AiDrive{};
            ai_trip.on = ai_trip.place = true, ai_trip.at = {c->hx, c->hy, c->hz}, ai_trip.past = 7;
            ai_trip.stops.emplace_back();
            take_wheel();
            if (trip_route(b) && ai_trip.exact) {
                r.drive = 1, r.drive_t = now;
                log::info("refuse: driven to bin " + std::to_string(r.next) + ", " + std::to_string(static_cast<int>(std::hypot(c->hx - b.x, c->hy - b.y))) + " m away");
            } else { // (no way there from here)
                r.skip.push_back(r.next), r.next = 0, r.goal_t = 0.0;
                if (r.drive == 2) { // (on, as it was)
                    ai_trip = AiTrip{};
                    if (!ai_start(b)) stop();
                } else stop();
            }
            return;
        }
        if (r.drive == 1) {
            if (ai_trip.there) {
                stop();
                refuse_sound(omsi::editor::SfxCue::RefuseKnock, b, 1.5f);
                log::info("refuse: there after " + std::to_string(static_cast<int>(now - r.t)) + " s");
            } else if (!due || ai_trip.unreachable > 4 || now - r.drive_t > 240.0) {
                r.skip.push_back(r.next), r.next = 0, r.goal_t = 0.0;
                stop();
            }
        } else if (r.drive == 0 && !r.next && now - r.none_t > 3.0 && now - s_look > 2.0) {
            s_look = now;
            ai_trip = AiTrip{}, ai_trip_on_flag = false;
            if (ai_start(b)) take_wheel(), r.drive = 2, r.drive_t = now, log::info("refuse: none around, on along the streets");
            else stop();
        }
    };
    // Test (FEDITOR_TEST_REFUSE=<0 at its rear, with the mates | 1 the arm | 2 somebody drives>, with FEDITOR_PLAY=0): begins the round, puts the lorry
    // where one would stop for each bin it goes to, and the player where all of it is seen.
    auto refuse_test = [&](double now) {
        auto& r = refuse;
        static const bool s_side = std::atoi(std::getenv("FEDITOR_TEST_REFUSE")) == 1, s_driven = std::atoi(std::getenv("FEDITOR_TEST_REFUSE")) == 2;
        static double s_t = 0.0, s_said = 0.0;
        static std::int64_t s_at = 0;
        if (!r.at && coop_walk_active && !pending_bus_spawn && now - s_t > 20.0) {
            r.side = s_side, r.by_hand = r.driven = s_driven;
            const char* why = refuse_why(false);
            if (!why) s_t = now, refuse_begin(now);
            else if (now - s_said > 5.0) s_said = now, log::info(std::string("refuse test: not yet: ") + why);
        }
        OmsiBusInst* const b = r.at == 2 ? refuse_lorry() : nullptr;
        if (s_driven) { // (up on the step; where it stops, down, that bin emptied by magic, and up again)
            if (!b || !coop_walk_active || now - s_t < 4.0) return;
            if (!r.step) {
                const auto p = refuse_out(refuse_frame_of(*b), 1.3f, -4.7f, 0.3f);
                walk.x = p.x, walk.y = p.y, walk.z = coop_ground(p.x, p.y, p.z + 0.8f);
                r.f_test = true, s_t = now;
            } else if (r.drive == 0 && r.next && now - r.drive_t > 3.0) {
                if (auto* c = refuse_bin(r.next)) {
                    const auto q = refuse_in(refuse_frame_of(*b), c->hx, c->hy, c->hz);
                    log::info("refuse test: driven to bin " + std::to_string(r.next) + ", it is at " + std::to_string(q.x) + ", " + std::to_string(q.y) + " of the lorry, " + std::to_string(r.bins + 1) + "/" + std::to_string(r.goal));
                    c->emptied = now, ++r.bins;
                }
                r.f_test = true, s_t = now;
            }
            return;
        }
        if (!b || !b->oo || !r.next || r.next == s_at || r.lift || !r.loads.empty() || now - s_t < 5.0) return;
        const auto* c = refuse_bin(r.next);
        if (!c) return;
        float h = c->hyaw + 1.5707963f, x = c->hx - std::cos(h) * 2.5f - std::sin(h) * kPinY, y = c->hy + std::sin(h) * 2.5f - std::cos(h) * kPinY;
        if (!s_side) {
            float p[4];
            if (!story_place(c->hx, c->hy, 0.f, 30.f, true, p, 0)) return;
            h = p[3] / 57.29578f, x = p[0] + std::sin(h) * 7.f, y = p[1] + std::cos(h) * 7.f;
        }
        bus_put_at(*b, x, y, bus_stand_height(x, y, c->hz + 3.f), h * 57.29578f);
        if (bus_drive_active) exit_bus_drive(), coop_walk_enter(), coop_walk_edit = false, walk_from_vehicle = true; // (seen from outside)
        r.wait_t = now + 1.5; // (the mates are still on its step where it was)
        // (its frame there: oo_body is still the one of where it was)
        XMFLOAT4X4 body;
        XMStoreFloat4x4(&body, XMMatrixRotationZ(-h) * XMMatrixTranslation(x, y, b->z));
        const auto eye = s_side ? refuse_out(body, 5.5f, 9.f, 0.f) : refuse_out(body, -3.6f, -11.f, 0.f), at = s_side ? refuse_out(body, 2.f, kPinY, 0.f) : refuse_out(body, 0.f, kCombY, 0.f);
        walk.x = eye.x, walk.y = eye.y, walk.z = coop_ground(eye.x, eye.y, c->hz + 2.5f);
        walk.yaw = std::atan2(at.x - eye.x, at.y - eye.y), walk.pitch = -0.03f;
        s_at = r.next, s_t = now;
        log::info("refuse test: at bin " + std::to_string(r.next) + " kind " + std::to_string(c->kind) + ", " + std::to_string(r.bins) + "/" + std::to_string(r.goal) + " emptied");
    };
    // ----- once a frame
    auto refuse_tick = [&](double now, float dt) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        coop_self_av.hold_to = 0.f; // (refuse_bags_tick says it again while there is a bag in the hand)
        static const bool s_test = std::getenv("FEDITOR_TEST_REFUSE") != nullptr;
        if (s_test) refuse_test(now);
        if (!r.at) return;
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        const float x = driving ? omsi_bus->x : walk.x, y = driving ? omsi_bus->y : walk.y;
        if (r.at == 1) {
            const bool there = omsi_bus && !pending_bus_spawn && omsi_bus.get() != r.lorry && story_same(story_rel(omsi_bus->bus_file), refuse_file());
            if (there) {
                r.here = true, r.lorry = omsi_bus.get(), r.at = 2, r.t = r.crew_t = r.none_t = now;
                log::info("refuse: the lorry is here");
                if (r.driven && bus_drive_active) { // (somebody sits at its wheel already: the player stays where they were)
                    const float wx = walk.x, wy = walk.y, wz = walk.z, yaw = walk.yaw;
                    exit_bus_drive(), coop_walk_enter();
                    walk.x = wx, walk.y = wy, walk.z = coop_ground(wx, wy, wz + 1.f), walk.yaw = yaw;
                    coop_walk_edit = false, walk_from_vehicle = true;
                    oo_set_analog(omsi_bus->oo, 1, 0.f, 1.f, 0.f);
                } else if (!r.driven) {
                    story_note(r.side ? i18n::tr_lit("Ya estás al volante: pará con un contenedor al costado derecho.") : i18n::tr_lit("Ya estás al volante: andá hasta los tachos."));
                }
            } else if (!pending_bus_spawn && now - r.t > 25.0) {
                story_note(i18n::tr_lit("El camión no pudo llegar."), 2);
                r.at = 0, story_shared.goal = false, story.next_offer = now + 15.0;
            }
            return;
        }
        OmsiBusInst* const b = refuse_lorry();
        if (!b || !b->oo) { // (taken off the map)
            r.here = false;
            refuse_clear();
            r.at = 0, r.lorry = nullptr, story_shared.goal = false, story.next_offer = now + 15.0;
            return;
        }
        if (r.at == 3) {
            if ((driving && b != omsi_bus.get()) || (!driving && std::hypot(b->x - x, b->y - y) > 28.f)) refuse_lorry_gone();
            return;
        }
        if (dt <= 0.f) return;
        OoStatus st{};
        oo_status(b->oo, &st);
        const float kmh = std::fabs(st.speed_kmh);
        const bool stands = kmh < 1.5f, foot = coop_walk_active && !driving, bare = foot && !coop_walk_edit && !coop_walk_cursor && !play_shared.menu && !ImGui::GetIO().WantTextInput;
        const auto body = refuse_frame_of(*b);
        const float head = std::atan2(body._21, body._22), head_deg = head * 57.29578f;
        const auto hook = refuse_out(body, 0.f, kCombY - 0.4f, 0.f);
        if (r.side) return refuse_side_tick(now, dt, *b, body, kmh);
        // the keys
        const bool f = bare && glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS, l = bare && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        bool press = (f && !r.f_was) || r.f_test;
        r.f_test = false;
        const bool freed = !l && r.l_was;
        r.f_was = f, r.l_was = l;
        const auto load_of = [&](std::int64_t k) { return std::find_if(r.loads.begin(), r.loads.end(), [&](const RefuseLoad& q) { return q.bin == k; }); };
        // --- the bin the player pushes
        if (r.cart) {
            auto* c = refuse_bin(r.cart);
            if (!c || !foot || !walk.cart.on || walk.cart.who) {
                refuse_cart_off();
            } else {
                bin_put(*c, walk.cart.x, walk.cart.y, walk.cart.z, walk.cart.yaw);
                const auto q = refuse_in(body, walk.cart.x, walk.cart.y, walk.cart.z);
                const float turn = std::remainder(walk.cart.yaw - head, 6.2831853f), want = kCombY - refuse_half(c->kind);
                const bool fits = c->kind == 0 ? std::fabs(q.x) < 0.95f : std::fabs(q.x) < 0.55f;
                const bool room = std::none_of(r.loads.begin(), r.loads.end(), [&](const RefuseLoad& o) { const auto* e = refuse_bin(o.bin); return !e || e->kind || c->kind || std::fabs(o.x - q.x) < 0.4f; });
                if (now - c->emptied > 600.0 && stands && walk.cart.grab >= 1.f && !r.lift && room && r.loads.size() < 2 && fits && std::fabs(q.y - want) < 0.5f && std::fabs(turn) < 0.7f) {
                    // onto the comb
                    float at = c->kind == 0 ? (q.x < 0.f ? -0.42f : 0.42f) : 0.f;
                    if (std::any_of(r.loads.begin(), r.loads.end(), [&](const RefuseLoad& o) { return std::fabs(o.x - at) < 0.1f; })) at = -at;
                    r.loads.push_back({r.cart, at, -1, 2, {}, now});
                    c->user = 2, r.cart = 0;
                    walk_leave_cart();
                    press = false;
                    refuse_sound_at(omsi::editor::SfxCue::BagSoft, hook.x, hook.y, 1.3f, 0.6f);
                    story_note(i18n::tr_lit("Enganchado. Con F lo levantás, o traé otro."));
                } else if (press) {
                    if (now - c->emptied < 600.0 && std::hypot(walk.cart.x - c->hx, walk.cart.y - c->hy) < 4.f) bin_put(*c, walk.cart.x, walk.cart.y, coop_ground(walk.cart.x, walk.cart.y, walk.z + 0.5f), walk.cart.yaw);
                    refuse_cart_off();
                    press = false;
                }
            }
        }
        if (r.driven || r.step) refuse_driver(now, *b, body, kmh, foot, press);
        const bool may_hand = foot && !r.cart && !r.step;
        bool lift_now = false;
        if (may_hand && press && !r.lift && !r.loads.empty() && std::all_of(r.loads.begin(), r.loads.end(), [](const RefuseLoad& q) { return q.mate < 0 && q.step == 2; }) && std::hypot(walk.x - hook.x, walk.y - hook.y) < 3.2f)
            lift_now = true, press = false;
        // --- the bags (a bag close by goes before a bin)
        const bool bag_in_hand = refuse_bags_tick(now, dt, b, may_hand, press && may_hand, l && may_hand, freed && may_hand);
        const bool bag_near = std::any_of(r.bag.begin(), r.bag.end(), [&](const RefuseBag& g) { return g.at == 1 || (g.at == 0 && std::hypot(g.x - walk.x, g.y - walk.y) < 1.9f); });
        if (may_hand && press && !bag_in_hand && !bag_near) {
            std::int64_t best = 0;
            float near_ = 2.1f;
            for (auto& [k, c] : bins.all)
                if (const float d = std::hypot(c.at._41 - walk.x, c.at._42 - walk.y); c.kind < 2 && c.whole && !c.user && d < near_ && std::fabs(c.at._43 - walk.z) < 1.5f) near_ = d, best = k;
            if (auto* c = refuse_bin(best)) {
                c->user = 1, r.cart = best;
                walk_take_cart(0, c->at._41, c->at._42, c->at._43, bin_yaw(*c), refuse_reach(c->kind) + 0.05f, refuse_half(c->kind), c->kind == 0 ? 0.3f : 0.68f);
                walk.cart.chunks.clear();
                for (const auto& p : c->parts) walk.cart.chunks.push_back(p.chunk);
            }
        }
        // --- the mates
        bool crew = !r.by_hand && people.sim && !people.leaving;
        if (crew) {
            const bool there = refuse_mate(0) != 0;
            if (there) r.crew_t = now;
            else if (now - r.crew_t > 12.0) {
                r.by_hand = true, crew = false;
                story_note(i18n::tr_lit("Tus compañeros no pudieron venir: los tachos los llevás vos."), 2);
            }
        }
        if (!crew && !r.lift && (r.hired[0] || r.hired[1])) { // (whatever they had in their hands goes home)
            for (const auto& q : r.loads)
                if (auto* c = refuse_bin(q.bin); c && q.mate >= 0) refuse_put_back(*c);
            std::erase_if(r.loads, [](const RefuseLoad& q) { return q.mate >= 0; });
            refuse_mates_off();
        }
        const auto stand_of = [&](const StreetBin& c, float sx, float sy, float yaw) { // who pushes it from behind
            const float d = refuse_reach(c.kind);
            return std::array<float, 2>{sx - std::sin(yaw) * d, sy - std::cos(yaw) * d};
        };
        if (crew) {
            // what is near enough, the nearest first; two small ones at a time, one of the big
            if (r.loads.empty() && !r.lift && stands && r.bins < r.goal && now > r.wait_t) {
                std::vector<std::pair<float, std::int64_t>> near_;
                for (const auto& [k, c] : bins.all)
                    if (c.kind < 2 && c.whole && !c.user && now - c.emptied > 1200.0)
                        if (const float d = std::hypot(c.hx - hook.x, c.hy - hook.y); d < 17.f && std::fabs(c.hz - b->z) < 3.f) near_.push_back({d, k});
                std::sort(near_.begin(), near_.end());
                if (!near_.empty()) {
                    const int kind = refuse_bin(near_[0].second)->kind;
                    for (const auto& [d, k] : near_) {
                        auto* c = refuse_bin(k);
                        if (c->kind != kind || r.loads.size() >= (kind ? 1u : 2u)) continue;
                        c->user = 2;
                        const auto q = refuse_in(body, c->hx, c->hy, c->hz);
                        r.loads.push_back({k, kind ? 0.f : q.x < 0.f ? -0.42f : 0.42f, static_cast<int>(r.loads.size()), 0, {}, now});
                    }
                    if (r.loads.size() == 2 && r.loads[0].x == r.loads[1].x) r.loads[1].x = -r.loads[0].x;
                }
            }
            for (int k = 0; k < 2; ++k) {
                const auto it = std::find_if(r.loads.begin(), r.loads.end(), [&](const RefuseLoad& q) { return q.mate == k && q.step != 4; });
                auto* c = it != r.loads.end() ? refuse_bin(it->bin) : nullptr;
                const float side = k == 0 ? -1.f : 1.f;
                if (it != r.loads.end() && !c) {
                    it->step = 4;
                    continue;
                }
                if (!c) {
                    // (the other one helps with a big one from its side; without work they go up again)
                    const bool helps = !r.loads.empty() && r.loads[0].step < 4 && stands;
                    const auto p = refuse_out(body, side * 1.5f, -5.3f, 0.f);
                    if (helps) refuse_tell(k, 1, p.x, p.y, p.z, head_deg, 1.5f, false);
                    else refuse_tell(k, 2, side * 0.98, -4.56, 0.46, 0.0, 1.8f, false);
                    continue;
                }
                std::uint32_t who = 0;
                const int at = refuse_mate(k, &who);
                const auto told_there = [&](float px, float py) { return at == 1 && std::hypot(it->back[0] - px, it->back[1] - py) < 0.06f && now - it->t > 0.25; };
                const auto go = [&](float px, float py, float pz, float yaw, float pace, bool hands) {
                    if (std::hypot(it->back[0] - px, it->back[1] - py) > 0.05f) it->back[0] = px, it->back[1] = py, it->t = now;
                    refuse_tell(k, 1, px, py, pz, yaw * 57.29578, pace, hands);
                };
                // (their hands are where the bin is)
                const auto carry = [&]() {
                    for (std::size_t i = 0; i < people.n && i < people.all.size(); ++i)
                        if (const auto& q = people.all[i]; q.id == who && who) {
                            const float ux = q.m[4], uy = q.m[5], n = (std::max)(1e-4f, std::hypot(ux, uy)), d = refuse_reach(c->kind);
                            bin_put(*c, q.m[12] + ux / n * d, q.m[13] + uy / n * d, q.m[14], std::atan2(ux, uy));
                            break;
                        }
                };
                switch (it->step) {
                case 0: {
                    const auto p = stand_of(*c, c->at._41, c->at._42, bin_yaw(*c));
                    go(p[0], p[1], c->at._43, bin_yaw(*c), 1.7f, false);
                    if (told_there(p[0], p[1])) it->step = 1, it->t = now, it->back[0] = it->back[1] = 0.f;
                    break;
                }
                case 1: {
                    const auto at_hook = refuse_out(body, it->x, kCombY - refuse_half(c->kind), 0.f);
                    const auto p = stand_of(*c, at_hook.x, at_hook.y, head);
                    go(p[0], p[1], at_hook.z, head, 1.35f, true);
                    carry();
                    if (stands && told_there(p[0], p[1])) it->step = 2, it->t = now;
                    break;
                }
                case 2: { // (a step aside while it goes up)
                    const auto p = refuse_out(body, side * 1.5f, -5.3f, 0.f);
                    go(p.x, p.y, p.z, head + side * -0.6f, 1.4f, false);
                    break;
                }
                case 3: {
                    if (now - it->t > 0.0 && it->back[0] == 0.f) { // first to its handles
                        const auto p = stand_of(*c, c->at._41, c->at._42, bin_yaw(*c));
                        refuse_tell(k, 1, p[0], p[1], c->at._43, bin_yaw(*c) * 57.29578, 1.4f, false);
                        if (at == 1 && now - it->t > 0.4) it->back[0] = 1e-3f, it->t = now;
                    } else {
                        const auto p = stand_of(*c, c->hx, c->hy, c->hyaw);
                        go(p[0], p[1], c->hz, c->hyaw, 1.4f, true);
                        carry();
                        if (told_there(p[0], p[1])) refuse_put_back(*c), it->step = 4;
                    }
                    break;
                }
                default: break;
                }
            }
            if (!r.loads.empty() && !r.lift && std::all_of(r.loads.begin(), r.loads.end(), [&](const RefuseLoad& q) { return q.mate >= 0 && q.step == 2 && now - q.t > 0.6; })) lift_now = true;
        }
        std::erase_if(r.loads, [&](const RefuseLoad& q) { return q.step == 4 || !refuse_bin(q.bin); });
        // --- the comb
        if (lift_now && !r.loads.empty()) {
            const auto* c = refuse_bin(r.loads[0].bin);
            r.lift = 1, r.lift_t = now, r.comb_to = c && c->kind ? 0.667f : 0.f;
        }
        const auto towards = [&](float& v, float to, float per_s) {
            v += (std::clamp)(to - v, -per_s * dt, per_s * dt);
            return std::fabs(to - v) < 1e-4f;
        };
        switch (r.lift) {
        case 1:
            if (towards(r.comb, r.comb_to, 0.9f)) r.lift = 2, refuse_sound(omsi::editor::SfxCue::RefuseLift, *b);
            break;
        case 2:
            r.lid = (std::clamp)((r.arm - 0.55f) / 0.3f, 0.f, 1.f);
            if (towards(r.arm, 1.f, 0.36f)) r.lift = 3, r.lift_t = now, refuse_sound(omsi::editor::SfxCue::RefuseKnock, *b);
            break;
        case 3: // (a couple of knocks to have it all out)
            r.arm = 1.f - 0.05f * std::fabs(std::sin(static_cast<float>(now - r.lift_t) * 7.f)), r.lid = 1.f;
            if (now - r.lift_t > 1.4) {
                r.lift = 4;
                refuse_sound(omsi::editor::SfxCue::RefuseDown, *b);
                for (const auto& q : r.loads)
                    if (auto* c = refuse_bin(q.bin); c && now - c->emptied > 600.0) {
                        c->emptied = now;
                        ++r.bins, r.pay += c->kind ? 9.0 : 5.0, r.full = (std::min)(1.f, r.full + (c->kind ? 0.4f : 0.18f));
                    }
            }
            break;
        case 4:
            r.lid = (std::clamp)((r.arm - 0.5f) / 0.3f, 0.f, 1.f);
            if (towards(r.arm, 0.f, 0.42f)) {
                r.lift = 0, r.lid = 0.f;
                for (auto& q : r.loads) {
                    if (q.mate >= 0) {
                        q.step = 3, q.t = now, q.back[0] = q.back[1] = 0.f;
                        continue;
                    }
                    q.step = 4; // (the player takes it from there)
                    if (auto* c = refuse_bin(q.bin)) {
                        const auto p = refuse_out(body, q.x, kCombY - refuse_half(c->kind) - 0.12f, 0.f);
                        bin_put(*c, p.x, p.y, coop_ground(p.x, p.y, p.z + 0.6f), head), c->lid = 0.f, c->user = 0;
                    }
                }
                if (std::any_of(r.loads.begin(), r.loads.end(), [](const RefuseLoad& q) { return q.mate < 0; })) story_note(i18n::tr_lit("Vacío. Llevalo de vuelta a su lugar."));
            }
            break;
        default: break;
        }
        // what hangs goes with the comb: it slides up a little, then turns over
        for (const auto& q : r.loads) {
            auto* c = refuse_bin(q.bin);
            if (!c || q.step != 2) continue;
            const XMMATRIX up = XMMatrixTranslation(q.x, kCombY - refuse_half(c->kind), 0.f) * XMMatrixTranslation(0.f, -kArmY, -kArmZ) * XMMatrixRotationX(-150.f / 57.29578f * r.arm) * XMMatrixTranslation(0.f, kArmY, kArmZ);
            XMStoreFloat4x4(&c->at, up * XMLoadFloat4x4(&body));
            c->lid = r.lid, c->moved = true;
        }
        refuse_parts(*b, now, dt, kmh, r.lift || !r.loads.empty());
        oo_set_var(b->oo, "serv_brazo", r.arm);
        oo_set_var(b->oo, "serv_peine", r.comb);
        // --- off with somebody on the ground, or with a bin on the comb
        static double s_said = -100.0;
        if (kmh > 8.f && now - s_said > 12.0 && (r.lift || std::any_of(r.loads.begin(), r.loads.end(), [](const RefuseLoad& q) { return q.mate >= 0; }))) s_said = now, story_note(i18n::tr_lit("¡Esperá! Tus compañeros están abajo."), 2);
        refuse_where(*b, body, now);
        if (r.bins >= r.goal && r.loads.empty() && !r.lift && !r.cart) refuse_end(now, false);
    };
    // What there is to do now, and the aim of a throw
    auto refuse_draw = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        auto& r = refuse;
        if (r.at != 1 && r.at != 2) return;
        const bool foot = coop_walk_active && !bus_drive_active;
        auto* b = refuse_lorry();
        const bool held = std::any_of(r.bag.begin(), r.bag.end(), [](const RefuseBag& g) { return g.at == 1; });
        const char* key = nullptr;
        if (r.step) {
            if (r.drive == 0 && r.at == 2) key = i18n::tr_lit("F: bajar del estribo.");
        } else if (foot && r.at == 2 && b && !r.side) {
            const auto m = refuse_frame_of(*b);
            const auto hook = refuse_out(m, 0.f, kCombY - 0.4f, 0.f);
            const bool hung = !r.lift && !r.loads.empty() && r.loads[0].mate < 0 && r.loads[0].step == 2;
            if (r.cart) key = i18n::tr_lit("F: soltarlo. Arrimalo a la parte de atrás del camión para engancharlo.");
            else if (held) key = i18n::tr_lit("Mantené el clic para tomar fuerza y soltalo para lanzar. F: dejarla.");
            else if (hung && std::hypot(walk.x - hook.x, walk.y - hook.y) < 3.2f) key = i18n::tr_lit("F: levantar y vaciar.");
            else if (std::any_of(r.bag.begin(), r.bag.end(), [&](const RefuseBag& g) { return g.at == 0 && std::hypot(g.x - walk.x, g.y - walk.y) < 1.9f; })) key = i18n::tr_lit("F: agarrar la bolsa.");
            else if (std::any_of(bins.all.begin(), bins.all.end(), [&](const auto& q) { return q.second.kind < 2 && !q.second.user && std::hypot(q.second.at._41 - walk.x, q.second.at._42 - walk.y) < 2.1f; })) key = i18n::tr_lit("F: agarrar el tacho.");
            else if (r.driven && refuse_at_step(m)) key = i18n::tr_lit("F: subir al estribo. El camión sigue hasta el próximo tacho.");
        }
        // (the lorry with the arm: how much further, a hand's breadth is enough)
        static std::string s_guide;
        if (r.side && r.at == 2 && b && !foot && !r.lift)
            if (const auto* c = r.next ? refuse_bin(r.next) : nullptr) {
                const auto q = refuse_in(refuse_frame_of(*b), c->hx, c->hy, c->hz);
                const float off = q.y - kPinY;
                char t[160]{};
                if (std::fabs(off) < 14.f && q.x > 0.f && q.x < 7.f) {
                    if (q.x > kPinX + kOut) std::snprintf(t, sizeof(t), i18n::tr_lit("Acercate %.1f m más al contenedor."), static_cast<double>(q.x - kPinX - kOut + 0.3f));
                    else if (q.x < 1.98f) std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("Estás demasiado pegado al contenedor."));
                    else if (off > 0.35f) std::snprintf(t, sizeof(t), i18n::tr_lit("Adelantá %.1f m."), static_cast<double>(off));
                    else if (off < -0.35f) std::snprintf(t, sizeof(t), i18n::tr_lit("Retrocedé %.1f m."), static_cast<double>(-off));
                    else std::snprintf(t, sizeof(t), "%s", i18n::tr_lit("¡Ahí! Quedate quieto."));
                    s_guide = t, key = s_guide.c_str();
                }
            }
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const float fs = ImGui::GetFontSize();
        if (key) {
            const ImVec2 t = ImGui::CalcTextSize(key), p(vp->Pos.x + (vp->Size.x - t.x) * 0.5f, vp->Pos.y + vp->Size.y * 0.72f);
            dl->AddRectFilled(ImVec2(p.x - fs, p.y - fs * 0.5f), ImVec2(p.x + t.x + fs, p.y + t.y + fs * 0.5f), IM_COL32(20, 22, 27, 205), 8.f);
            dl->AddText(p, IM_COL32(236, 238, 244, 255), key);
        }
        if (held && !coop_walk_cursor) {
            const ImVec2 c(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
            dl->AddCircle(c, 9.f, IM_COL32(255, 255, 255, 170), 0, 1.6f);
            if (r.power > 0.f) dl->PathArcTo(c, 15.f, -1.5708f, -1.5708f + 6.2831853f * r.power, 40), dl->PathStroke(IM_COL32(250, 206, 70, 255), 0, 4.f);
        }
        ImGui::SetNextWindowPos(ImVec2(story_corner().x, story_corner().y + fs * 8.4f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(270.f, 0.f), ImVec2(340.f, 500.f));
        if (ImGui::Begin("##refuse", nullptr, kStoryCard)) {
            ImGui::PushTextWrapPos(320.f);
            if (r.at == 1) {
                ImGui::TextUnformatted(i18n::tr_lit("El camión recolector está llegando."));
            } else {
                ImGui::Text("%s  %d/%d", i18n::tr_lit("Tachos vaciados"), r.bins, r.goal);
                ImGui::ProgressBar(static_cast<float>(r.bins) / static_cast<float>((std::max)(1, r.goal)), ImVec2(-1.f, 5.f), "");
                if (r.bags) ImGui::Text("%s: %d", i18n::tr_lit("Bolsas embocadas"), r.bags);
                if (story.on) ImGui::Text("%s", story_money(r.pay).c_str());
                const char* what = nullptr;
                if (r.lift) what = i18n::tr_lit("Vaciando…");
                else if (r.side) what = r.next || now - r.none_t <= 4.0 ? i18n::tr_lit("Pará con el contenedor al costado derecho.") : i18n::tr_lit("Por acá no hay contenedores grandes a mano derecha: seguí por otra calle.");
                else if (!r.loads.empty() && r.loads[0].mate >= 0) what = i18n::tr_lit("Esperá: tus compañeros están con los tachos.");
                else if (r.driven && r.drive) what = r.drive == 1 ? i18n::tr_lit("Agarrate: vamos al próximo tacho.") : i18n::tr_lit("Por acá no hay más tachos: seguimos buscando.");
                else if (r.driven && r.step) what = i18n::tr_lit("Llegamos: bajate con F y traé los tachos.");
                else if (r.driven) what = i18n::tr_lit("Traé los tachos al camión. Para seguir, subite al estribo de atrás con F.");
                else if (!r.next && now - r.none_t > 4.0) what = i18n::tr_lit("Por acá no hay más tachos: seguí por otra calle.");
                else if (r.by_hand) what = foot ? i18n::tr_lit("Llevá los tachos hasta el camión. Las bolsas sueltas se pueden lanzar adentro.") : i18n::tr_lit("Pará al lado de los tachos y bajate con F7.");
                else what = i18n::tr_lit("Pará cerca de los tachos: tus compañeros se bajan solos.");
                ImGui::TextUnformatted(what);
                if (r.next && b) {
                    if (const auto* c = refuse_bin(r.next)) ImGui::TextDisabled("%s: %.0f m", c->kind ? i18n::tr_lit("Contenedor") : i18n::tr_lit("Tacho"), static_cast<double>(std::hypot(c->hx - b->x, c->hy - b->y)));
                }
                int a = 0;
                if (story_ask.open) a = 0;
                else if (r.side) a = story_buttons({i18n::tr_lit("Terminar el recorrido")}) ? 2 : 0;
                else a = story_buttons({r.by_hand ? i18n::tr_lit("Que bajen mis compañeros") : i18n::tr_lit("Los tachos los llevo yo"), i18n::tr_lit("Terminar el recorrido")});
                if (a == 1) r.by_hand = !r.by_hand, r.crew_t = now, r.driven = r.driven && r.by_hand;
                else if (a == 2) refuse_end(now, r.bins < r.goal / 2);
            }
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    };

    // ----- what a service vehicle of ours carries (light bar, siren, a taxi's sign), at the wheel: J
    auto service_lamps_tick = [&](double now) {
        namespace i18n = omsi::ui::i18n;
        static const void* s_bus = nullptr;
        static std::string s_kind;
        static bool s_was = false;
        static double s_hint = 1e18;
        if (!bus_drive_active || !omsi_bus || !omsi_bus->oo) return void(s_bus = nullptr);
        if (s_bus != omsi_bus.get()) { // (another vehicle: what it is, once)
            s_bus = omsi_bus.get(), s_kind.clear();
            const std::string file = story_rel(omsi_bus->bus_file);
            OoOwnCar c{};
            for (int32_t i = 0, n = oo_own_cars_count(); i < n; ++i)
                if (oo_own_cars_info(i, &c) > 0 && story_same(file, std::string("Vehicles\\Feditor_Coches\\") + c.file)) s_kind = c.kind;
            if (s_kind != "patrullero" && s_kind != "ambulancia" && s_kind != "recolector" && s_kind != "grua" && s_kind != "taxi") s_kind.clear();
            s_hint = now + 2.0;
        }
        if (s_kind.empty() || (refuse.at == 2 && omsi_bus.get() == refuse.lorry) || omsi_bus.get() == ai_tow.truck) return; // (at work the lorry's lights go by themselves)
        const bool siren = s_kind == "patrullero" || s_kind == "ambulancia";
        if (now > s_hint) s_hint = 1e18, story_note(siren ? i18n::tr_lit("J: luces de emergencia; otra vez, la sirena.") : s_kind == "taxi" ? i18n::tr_lit("J: cartel de libre u ocupado.") : i18n::tr_lit("J: balizas."));
        const bool j = !ImGui::GetIO().WantTextInput && !play_shared.menu && glfwGetKey(window, GLFW_KEY_J) == GLFW_PRESS;
        if (j && !s_was) {
            s_hint = 1e18;
            const int32_t is = oo_own_lamps(omsi_bus->oo);
            if (siren && is >= 0) story_note(is == 0 ? i18n::tr_lit("Luces de emergencia apagadas") : is == 1 ? i18n::tr_lit("Luces de emergencia encendidas") : i18n::tr_lit("Sirena encendida"));
            else if (s_kind == "taxi" && is >= 0) story_note(is ? i18n::tr_lit("Taxi ocupado") : i18n::tr_lit("Taxi libre"));
        }
        s_was = j;
    };
