    // (included by mod_parked_cars.inc.cpp, before parked_place.) The refuse bins of the streets, out of the vehicle pack:
    // a container in place of a parked car here and there, a wheelie bin at the kerb before the low houses. A map made
    // with Feditor's generator has its own where they are in real life (route_map_gen_bins.inc.cpp): those are found
    // among its objects and nothing is added. The work of the refuse collector (mod_refuse) takes, tips and puts them back.
    //   Without the pack, or with the option off: nothing is looked for and nothing is drawn.
    struct StreetBin {
        int kind = 0;                                    // 0 wheelie bin 240 l, 1 container 1100 l, 2 container 3200 l
        float hx = 0.f, hy = 0.f, hz = 0.f, hyaw = 0.f;  // its place: +y towards the street, rad clockwise
        XMFLOAT4X4 at{};                                 // where it is now
        float lid = 0.f;                                 // 0 shut, 1 open
        std::int32_t object = 0;                         // the map's own, drawn by us from the first time it is near
        struct Part {
            std::size_t chunk = kNoChunk;
            int lod = 0;
            bool lid = false;
            XMFLOAT4X4 root{};
        };
        std::vector<Part> parts;
        std::size_t mesh = 0; // the next one of its .sco
        bool whole = false, moved = true;
        int shown = -1;
        double emptied = -1e9;
        int user = 0; // 0 nobody, 1 the player, 2.. a mate of the lorry
    };
    struct StreetBins {
        bool on = true, own = false; // own: the map has its own
        std::unordered_map<std::int64_t, StreetBin> all;
        std::unordered_map<std::wstring, int> what; // of an object's file: -1 nothing, 0..2 one of ours, 10 a low house
        std::unordered_map<std::int32_t, int> houses; // looked at already
        std::unordered_set<std::int32_t> spaces;
        std::vector<std::int32_t> ask; // houses whose kerb is still to be found
        std::size_t scan = 0;
        double lod_t = 0.0, kerb_t = 0.0;
        std::string map;
    } bins;
    const auto bins_file = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_tachos.txt"; };
    {
        std::ifstream f(bins_file());
        int v = 1;
        if (f >> v) bins.on = v != 0;
    }
    const auto bins_sco = [&](int kind) {
        return cfg.omsi_root / "Vehicles" / "Feditor_Coches" / (kind == 0 ? "tacho_240.sco" : kind == 1 ? "contenedor_1100.sco" : "contenedor_3200.sco");
    };
    // (a pack from before the service vehicles has none of them)
    const auto bins_here = [&]() {
        static int s_here = -1;
        if (!own_cars.there.load()) return false;
        if (s_here < 0) {
            std::error_code ec;
            s_here = std::filesystem::exists(bins_sco(0), ec) && std::filesystem::exists(bins_sco(1), ec) && std::filesystem::exists(bins_sco(2), ec) ? 1 : 0;
        }
        return s_here == 1;
    };
    const auto bin_place = [](float x, float y, float z, float yaw) {
        const float s = std::sin(yaw), c = std::cos(yaw);
        return XMFLOAT4X4(c, -s, 0.f, 0.f, s, c, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, x, y, z, 1.f);
    };
    auto bin_put = [&](StreetBin& b, float x, float y, float z, float yaw) { b.at = bin_place(x, y, z, yaw), b.moved = true; };
    const auto bin_yaw = [](const StreetBin& b) { return std::atan2(b.at._21, b.at._22); };
    auto bin_let_go = [&](StreetBin& b) {
        for (const auto& p : b.parts) renderer.release_chunk_gpu(p.chunk);
        b.parts.clear(), b.mesh = 0, b.whole = false, b.shown = -1;
    };
    auto bins_clear = [&]() {
        for (auto& [id, b] : bins.all) bin_let_go(b);
        bins.all.clear(), bins.spaces.clear(), bins.houses.clear(), bins.ask.clear();
        bins.scan = 0;
    };
    auto bin_add = [&](std::int64_t key, int kind, float x, float y, float z, float yaw, std::int32_t object) {
        auto [it, fresh] = bins.all.try_emplace(key);
        if (!fresh) return;
        StreetBin& b = it->second;
        b.kind = kind, b.hx = x, b.hy = y, b.hz = z, b.hyaw = yaw, b.object = object;
        b.at = bin_place(x, y, z, yaw);
    };
    // The kerb nearest to x, y (within `most`), half a metre back from it: x, y, z, the way to the street (rad). False: none
    auto bins_kerb = [&](float x, float y, float most, float out[4]) -> bool {
        float best = most;
        bool got = false;
        for (const auto& sp : edit_splines) {
            if (sp.length < 5.f || std::hypot(sp.position.x - x, sp.position.y - y) > most + sp.length) continue;
            const auto def = spline::load_sli_shared(sp.sli_path);
            if (!def || def->only_editor) continue;
            float lo = 1e9f, up = -1e9f;
            for (const auto& q : def->paths)
                if (q.typ == 0) lo = (std::min)(lo, q.lateral - q.width * 0.5f), up = (std::max)(up, q.lateral + q.width * 0.5f);
            if (lo > up || up - lo > 40.f) continue;
            for (float a = 2.f; a < sp.length - 1.5f; a += 2.f) {
                const auto mid = spline::evaluate_spline(sp, a, (lo + up) * 0.5f);
                for (const float lat : {lo - 0.55f, up + 0.55f}) {
                    const auto q = spline::evaluate_spline(sp, a, lat);
                    const float d = std::hypot(q.x - x, q.y - y);
                    if (d >= best) continue;
                    best = d, got = true;
                    out[0] = q.x, out[1] = q.y, out[2] = q.z, out[3] = std::atan2(mid.x - q.x, mid.y - q.y);
                }
            }
        }
        return got;
    };
    // Shall the car of parking space `id` (at x y z, heading in degrees; h its number) be a container instead?
    auto bins_at_space = [&](std::int32_t id, const std::array<float, 4>& at, std::uint64_t h) -> bool {
        // As often as in Buenos Aires (its open data, January 2026: 27686 of them, 1.3 a block of 100 m, nine blocks in ten have
        // one, the next one in the same street 92 m on): one at least 58 m from the others of its street, 26 m from any
        if (!bins.on || bins.own || bins.map.empty() || (h >> 7) % 5 > 2 || !bins_here()) return false;
        if (bins.spaces.count(id)) return true;
        for (const auto& [k, b] : bins.all)
            if (b.kind && std::hypot(b.hx - at[0], b.hy - at[1]) < 26.f) return false;
        float k[4];
        const float yaw = bins_kerb(at[0], at[1], 14.f, k) ? k[3] : (at[3] - 90.f) / 57.29578f;
        const float fx = std::sin(yaw), fy = std::cos(yaw); // (across the street)
        for (const auto& [n, b] : bins.all)
            if (const float dx = b.hx - at[0], dy = b.hy - at[1]; b.kind && std::hypot(dx, dy) < 58.f && std::fabs(std::sin(b.hyaw) * fx + std::cos(b.hyaw) * fy) > 0.94f && std::fabs(dx * fx + dy * fy) < 18.f) return false;
        bins.spaces.insert(id);
        bin_add(static_cast<std::int64_t>(id) * 4 + 1, (h >> 12) % 2 == 0 ? 2 : 1, at[0] - std::sin(yaw) * 0.35f, at[1] - std::cos(yaw) * 0.35f, at[2], yaw, 0);
        return true;
    };
    // What the .sco of an object is, by its name
    const auto bins_kind_of = [&](const std::filesystem::path& sco) -> int {
        const auto [it, fresh] = bins.what.try_emplace(sco.native(), -1);
        if (!fresh) return it->second;
        std::wstring f = sco.stem().wstring();
        for (auto& c : f) c = static_cast<wchar_t>(std::towlower(c));
        const auto has = [&](std::initializer_list<const wchar_t*> w) { return std::any_of(w.begin(), w.end(), [&](const wchar_t* q) { return f.find(q) != f.npos; }); };
        if (f == L"tacho_240") it->second = 0;
        else if (f == L"contenedor_1100") it->second = 1;
        else if (f == L"contenedor_3200") it->second = 2;
        else if (has({L"haus", L"house", L"casa", L"wohn", L"villa", L"home", L"bungalow", L"cottage", L"terrace", L"semi_"}) &&
                 !has({L"casas_", L"fotos_", L"wartehaus", L"bushaus", L"krankenhaus", L"hochhaus", L"parkhaus", L"lagerhaus", L"rathaus", L"kaufhaus", L"treibhaus", L"gewaechs", L"schulhaus", L"autohaus", L"warehouse", L"greenhouse",
                       L"lighthouse", L"powerhouse", L"depot", L"licht", L"light", L"fence", L"zaun", L"garage", L"schild", L"sign"}))
            it->second = 10;
        return it->second;
    };
    // Its meshes, one a call; true: it is whole
    auto bin_build = [&](StreetBin& b) -> bool {
        const auto file = bins_sco(b.kind);
        const auto type = parked_type_read(file);
        if (!type || !type->ok) return false;
        const sco::SceneryObject* sco = sco::peek_sco(file);
        if (!sco) return false;
        for (; b.mesh < sco->meshes.size(); ++b.mesh) {
            const auto& mr = sco->meshes[b.mesh];
            if (!mr.is_o3d || mr.lod_index > 2) continue;
            const auto mapped = o3d::load_mapped_shared(mr.mesh_file);
            if (!mapped || !mapped->valid()) continue;
            auto matl = sco_matl_cfg(*sco, mr.mesh_file);
            const auto ch = append_or_clone_o3d(*mapped, mr.mesh_file, &matl, file);
            if (!ch) continue;
            StreetBin::Part p;
            p.chunk = *ch, p.lod = mr.lod_index, p.lid = omsi::path_utf8(mr.mesh_file.stem()).find("_tapa_") != std::string::npos;
            XMStoreFloat4x4(&p.root, ma4_to_xm(o3d::o3d_unity_root_transform(mapped->mesh().object_rows())));
            renderer.set_chunk_visible(*ch, false);
            b.parts.push_back(p);
            ++b.mesh;
            return false;
        }
        b.whole = true, b.moved = true, b.shown = -1;
        return true;
    };
    auto bin_draw = [&](StreetBin& b) {
        if (!b.whole || !b.moved) return;
        b.moved = false;
        static constexpr float kHinge[3][2] = {{-0.37f, 1.f}, {-0.52f, 1.2f}, {-0.73f, 1.44f}}; // (its lid's: y, z)
        const XMMATRIX w = XMLoadFloat4x4(&b.at);
        const XMMATRIX open = XMMatrixTranslation(0.f, -kHinge[b.kind][0], -kHinge[b.kind][1]) * XMMatrixRotationX(b.lid * 115.f / 57.29578f) * XMMatrixTranslation(0.f, kHinge[b.kind][0], kHinge[b.kind][1]);
        for (const auto& p : b.parts) renderer.set_chunk_world_matrix(p.chunk, store_world_transposed(XMLoadFloat4x4(&p.root) * (p.lid ? open * w : w)).data());
    };
    auto bins_frame = [&](double now) {
        auto& o = bins;
        const bool want = o.on && !cfg.beamng && bins_here();
        const auto dir = cfg.global.root.filename();
        if (!want || o.map != path_utf8(dir)) {
            if (!o.all.empty() || !o.houses.empty()) bins_clear();
            if (!want) return;
            o.map = path_utf8(dir);
            std::error_code ec;
            o.own = std::filesystem::exists(cfg.omsi_root / "Sceneryobjects" / (L"feditor_" + dir.wstring()) / "tacho_240.sco", ec);
        }
        const auto t0 = std::chrono::steady_clock::now();
        const auto over = [&](double ms) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > ms; };
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        // the map's own ones, and its houses
        const std::size_t n = edit_objects.size();
        for (std::size_t k = 0; k < 600 && k < n; ++k) {
            if (++o.scan >= n) o.scan = 0;
            const auto& q = edit_objects[o.scan];
            if (std::fabs(q.position.x - ex) > 260.f || std::fabs(q.position.y - ey) > 260.f) continue;
            const int what = bins_kind_of(q.sco_path);
            if (what < 0 || editor_deleted_object_ids.count(q.id)) continue;
            if (what < 10) {
                const std::int64_t key = static_cast<std::int64_t>(q.id) * 4 + 2;
                if (o.all.count(key)) continue;
                if (const sco::SceneryObject* s = sco::peek_sco(q.sco_path)) {
                    const auto at = parked_pose(q, *s);
                    bin_add(key, what, at[0], at[1], at[2], at[3] / 57.29578f, q.id);
                }
            } else if (!o.own) {
                const std::uint64_t h = (static_cast<std::uint64_t>(static_cast<std::int64_t>(q.id)) * 0x9E3779B97F4A7C15ull) >> 33;
                if (h % 100 < 50 && o.houses.try_emplace(q.id, 0).second) o.ask.push_back(q.id);
            }
        }
        // one house's kerb at a time
        if (!o.ask.empty() && now - o.kerb_t > 0.06) {
            o.kerb_t = now;
            const std::int32_t id = o.ask.back();
            o.ask.pop_back();
            const auto it = std::find_if(edit_objects.begin(), edit_objects.end(), [&](const auto& q) { return q.id == id; });
            float k[4];
            if (it != edit_objects.end() && bins_kerb(it->position.x, it->position.y, 28.f, k)) {
                const bool stop = std::any_of(parked_stops.begin(), parked_stops.end(), [&](const auto& s) { return std::hypot(s.second[0] - k[0], s.second[1] - k[1]) < 14.f; });
                const bool near_one = std::any_of(o.all.begin(), o.all.end(), [&](const auto& q) { return std::hypot(q.second.hx - k[0], q.second.hy - k[1]) < 1.6f; });
                float other[4]; // (a corner: that point may be on the other street)
                const bool on_road = bins_kerb(k[0] + std::sin(k[3]) * 0.3f, k[1] + std::cos(k[3]) * 0.3f, 6.f, other) && std::fabs(other[0] - k[0]) + std::fabs(other[1] - k[1]) > 2.5f;
                if (!stop && !near_one && !on_road) {
                    const float turn = static_cast<float>((id * 37) % 13 - 6) / 57.29578f;
                    bin_add(static_cast<std::int64_t>(id) * 4 + 3, 0, k[0], k[1], bus_ground(k[0], k[1], k[2] + 0.4f), k[3] + turn, 0);
                }
            }
        }
        // how near each is: up close whole, further off lighter, then none
        const bool look = now - o.lod_t > 0.2;
        if (look) o.lod_t = now;
        for (auto it = o.all.begin(); it != o.all.end();) {
            auto& b = it->second;
            if (look) {
                const float d = std::hypot(b.at._41 - ex, b.at._42 - ey), big = b.kind == 0 ? 1.f : 1.5f;
                if (d > 420.f && !b.user) {
                    if (b.object)
                        for (const auto& sp : scene_places)
                            if (sp.alive && sp.object_id == b.object) renderer.set_chunk_visible(sp.chunk, true);
                    bin_let_go(b);
                    o.houses.erase(static_cast<std::int32_t>(it->first / 4)), o.spaces.erase(static_cast<std::int32_t>(it->first / 4));
                    it = o.all.erase(it);
                    continue;
                }
                const int want_lod = d > 210.f * big ? -2 : d > 55.f * big ? 2 : d > 20.f * big ? 1 : 0;
                if (want_lod >= 0 && !b.whole && !over(1.2)) (void)bin_build(b);
                if (b.whole && b.shown != want_lod) {
                    b.shown = want_lod;
                    for (const auto& p : b.parts) renderer.set_chunk_visible(p.chunk, p.lod == want_lod);
                }
                if (b.object && b.whole) // (ours is drawn in its place: it may be taken away and its lid opens)
                    for (const auto& sp : scene_places)
                        if (sp.alive && sp.object_id == b.object) renderer.set_chunk_visible(sp.chunk, false);
            }
            bin_draw(b);
            ++it;
        }
    };
    auto bins_options = [&]() {
        namespace i18n = omsi::ui::i18n;
        if (!own_cars.there.load() && omsi::vehicle_pack::status().state != omsi::vehicle_pack::State::Ready) return;
        if (ImGui::Checkbox(i18n::tr_lit("Tachos y contenedores en la calle"), &bins.on)) std::ofstream(bins_file(), std::ios::trunc) << (bins.on ? 1 : 0) << "\n";
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(i18n::tr_lit("Algún contenedor en lugar de un auto estacionado y tachos en la vereda de las casas bajas. No se guardan en el mapa."));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    };
    bins_options_ref = [&]() { bins_options(); };
