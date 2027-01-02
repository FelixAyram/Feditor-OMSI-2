    // (included by mod_story.inc.cpp, after mod_transit and before mod_phone.) The homes of the story as houses one goes into:
    // one of the map's houses, to its measure, with its door, its rooms and its furniture (omsi/house_gen.hpp). Only while the
    // story is played: the map's own is not drawn meanwhile, and neither its .sco nor the map is written. What is made goes to
    // feditor_casas, beside the preferences.
    struct HouseMade {
        omsi::house::House h;
        std::filesystem::path folder;
        std::string name;
        bool ok = false;
    };
    struct HouseHere {
        int home = -1;          // in story.homes
        std::int64_t obj = 0;   // the map's, in whose place it stands
        XMFLOAT4X4 at{};
        std::future<std::shared_ptr<HouseMade>> making;
        std::shared_ptr<HouseMade> made;
        struct Thing { // what is still to be put on the card, and where
            std::filesystem::path sco;
            XMFLOAT4X4 local{};
            int kind = 0; // 0 the house, 1 a door, 2 furniture
            int n = 0;    // which door
            std::size_t mesh = 0;
        };
        std::vector<Thing> todo;
        struct Part {
            std::size_t chunk = kNoChunk;
            XMFLOAT4X4 root{}, local{};
            int kind = 0, n = 0;
        };
        std::vector<Part> parts;
        std::vector<float> open, open_to; // the doors: 0 shut .. 1
        int shown = -1;                   // 0 nothing, 1 the house, 2 its furniture too
        bool hid = false;
        std::uint64_t paint = 0;          // as it was made
    };
    struct Houses {
        std::vector<std::unique_ptr<HouseHere>> here;
        std::vector<omsi::house::Piece> pieces;
        std::filesystem::path assets;
        bool looked = false, ready = false;
        double look_t = 0.0, bind_t = 0.0;
        int inside = -1, room = -1; // the home one is in, and its room
        // what E does where one stands
        HouseHere* at = nullptr;
        int door = -1, item = -1;
        bool e_was = false;
        int user = 0;
    } houses;
    const auto house_ready = [&]() {
        if (houses.looked) return houses.ready;
        houses.looked = true;
        namespace fs = std::filesystem;
        wchar_t exe[1024]{};
        GetModuleFileNameW(nullptr, exe, 1023);
        std::error_code ec;
        for (const fs::path& d : {fs::path(exe).parent_path() / "assets" / "houses", fs::path(OMSI_F4_SOURCE_DIR) / "assets" / "houses"})
            if (fs::exists(d / "muebles.txt", ec)) {
                std::ifstream f(d / "muebles.txt", std::ios::binary);
                houses.pieces = omsi::house::read_pieces(std::string((std::istreambuf_iterator<char>(f)), {}));
                houses.assets = d, houses.ready = !houses.pieces.empty();
                break;
            }
        log::info("houses: " + std::to_string(houses.pieces.size()) + " pieces of furniture");
        return houses.ready;
    };
    auto house_let_go = [&](HouseHere& q) {
        for (const auto& p : q.parts) renderer.release_chunk_gpu(p.chunk);
        q.parts.clear(), q.todo.clear(), q.shown = -1;
        if (q.hid) game_hidden_ids.erase(static_cast<std::int32_t>(q.obj)), editor_visual_cull_cache_dirty = true;
        q.hid = false;
        if (houses.at == &q) houses.at = nullptr;
    };
    const auto house_paint_key = [](const StoryPlace& p) {
        std::uint64_t h = 1469598103934665603ull;
        for (const auto c : p.paint) h = (h ^ static_cast<std::uint64_t>(c + 2)) * 1099511628211ull;
        return h;
    };
    // One of the map's houses for a home that has none yet: to the measure of what can be made, on ground level enough, its
    // front to the street. Kept with the home
    auto house_bind = [&](StoryPlace& p) -> bool {
        const float x = static_cast<float>(p.x - tile_ox), y = static_cast<float>(p.y - tile_oy);
        float best = 60.f;
        for (const auto& o : edit_objects) {
            const float off = std::hypot(o.position.x - x, o.position.y - y);
            if (off >= best || editor_deleted_object_ids.count(o.id)) continue;
            std::wstring f = o.sco_path.filename().wstring();
            for (auto& c : f) c = static_cast<wchar_t>(std::towlower(c));
            const auto has = [&](std::initializer_list<const wchar_t*> w) { return std::any_of(w.begin(), w.end(), [&](const wchar_t* q) { return f.find(q) != f.npos; }); };
            if (!has({L"haus", L"house", L"casa", L"wohn", L"villa", L"home", L"edif", L"build", L"bldg", L"cottage", L"bungalow"}) ||
                has({L"wartehaus", L"bushaus", L"krankenhaus", L"hochhaus", L"parkhaus", L"lagerhaus", L"rathaus", L"kaufhaus", L"gewaechs", L"lighthouse", L"warehouse", L"garage", L"schild", L"sign", L"licht", L"zaun", L"fence"}))
                continue;
            if (std::any_of(story.homes.begin(), story.homes.end(), [&](const StoryPlace& q) { return &q != &p && q.map == p.map && q.obj == o.id; })) continue;
            const auto* sco = sco::peek_sco(o.sco_path);
            if (!sco || sco->tree.valid || sco->surface) continue;
            const auto& seen = bus_seen_of(o.sco_path, *sco);
            if (!seen.sure || seen.shapes.empty()) continue;
            double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
            for (const auto& s : seen.shapes) {
                lo[0] = (std::min)(lo[0], s->lo.x), lo[1] = (std::min)(lo[1], s->lo.y), lo[2] = (std::min)(lo[2], s->lo.z);
                hi[0] = (std::max)(hi[0], s->hi.x), hi[1] = (std::max)(hi[1], s->hi.y), hi[2] = (std::max)(hi[2], s->hi.z);
            }
            const auto pose = parked_pose(o, *sco);
            const float yaw = pose[3] / 57.29578f, sn = std::sin(yaw), cs = std::cos(yaw);
            const float mx = static_cast<float>(lo[0] + hi[0]) * 0.5f, my = static_cast<float>(lo[1] + hi[1]) * 0.5f;
            const float cx = pose[0] + mx * cs + my * sn, cy = pose[1] - mx * sn + my * cs;
            float k[4];
            if (!bins_kerb(cx, cy, 45.f, k)) continue;
            // (which of its four sides looks at the street)
            int side = 0;
            float most = -2.f;
            const float to = std::atan2(k[0] - cx, k[1] - cy);
            for (int i = 0; i < 4; ++i)
                if (const float c = std::cos(yaw + static_cast<float>(i) * 1.5707963f - to); c > most) most = c, side = i;
            float w = static_cast<float>(hi[0] - lo[0]), d = static_cast<float>(hi[1] - lo[1]);
            if (side % 2) std::swap(w, d);
            const float h = static_cast<float>(hi[2] - (std::max)(lo[2], 0.0));
            if (!omsi::house::fits(w, d, h)) continue;
            const float front = yaw + static_cast<float>(side) * 1.5707963f, fs = std::sin(front), fc = std::cos(front);
            float up = -1e9f, down = 1e9f;
            for (const auto& c : {std::array<float, 2>{0.f, 0.f}, {-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}, {0.f, 0.62f}}) {
                const float px = c[0] * w, py = c[1] * d, z = sample_terrain_editor_xy(cx + px * fc + py * fs, cy - px * fs + py * fc);
                up = (std::max)(up, z), down = (std::min)(down, z);
            }
            if (up - down > 0.4f) continue; // (a slope: its step would be too high)
            best = off;
            p.obj = o.id, p.hx = cx + tile_ox, p.hy = cy + tile_oy, p.hz = up + 0.02f, p.yaw = front, p.w = w, p.d = d, p.h = h;
            p.seed = static_cast<std::uint32_t>((static_cast<std::uint64_t>(static_cast<std::int64_t>(o.id)) * 0x9E3779B97F4A7C15ull) >> 40) + 1;
        }
        if (p.obj) story.dirty = true, log::info("houses: a home in object " + std::to_string(p.obj) + ", " + std::to_string(p.w) + " x " + std::to_string(p.d) + " x " + std::to_string(p.h));
        return p.obj != 0;
    };
    auto house_start = [&](HouseHere& q, const StoryPlace& p) {
        q.obj = p.obj, q.paint = house_paint_key(p);
        const omsi::house::Spec spec{p.w, p.d, p.h, p.seed, p.tier};
        const auto folder = options::editor_ui_prefs_path().parent_path() / "feditor_casas";
        char name[96];
        std::snprintf(name, sizeof(name), "casa_%08x_%d_%d_%d_%d_%016llx", p.seed, p.tier, static_cast<int>(p.w * 100.f), static_cast<int>(p.d * 100.f), static_cast<int>(p.h * 100.f), static_cast<unsigned long long>(q.paint));
        q.making = std::async(std::launch::async, [spec, folder, name = std::string(name), pieces = houses.pieces, textures = houses.assets / "pared", paint = p.paint] {
            auto out = std::make_shared<HouseMade>();
            out->h = omsi::house::make(spec, pieces), out->folder = folder, out->name = name;
            std::error_code ec;
            out->ok = out->h.ok && (std::filesystem::exists(folder / (name + ".sco"), ec) || omsi::house::save(out->h, folder, name, textures, paint));
            return out;
        });
    };
    auto house_list = [&](HouseHere& q, const StoryPlace& p) { // (made: what there is to draw)
        const auto& m = *q.made;
        const float turn = m.h.entrance[1] < 0.f ? 3.14159265f : 0.f; // (its front to the street)
        q.at = bin_place(static_cast<float>(p.hx - tile_ox), static_cast<float>(p.hy - tile_oy), p.hz, p.yaw + turn);
        q.open.assign(m.h.doors.size(), 0.f), q.open_to.assign(m.h.doors.size(), 0.f);
        XMFLOAT4X4 id{};
        XMStoreFloat4x4(&id, XMMatrixIdentity());
        q.todo.push_back({m.folder / (m.name + ".sco"), id, 0, 0, 0});
        for (std::size_t i = 0; i < m.h.doors.size(); ++i) q.todo.push_back({m.folder / (m.name + "_p" + std::to_string(i) + ".sco"), id, 1, static_cast<int>(i), 0});
        for (const auto& it : m.h.items) {
            if (it.model.empty()) continue;
            HouseHere::Thing t{houses.assets / (it.model + ".sco"), {}, 2, 0, 0};
            const auto at = bin_place(it.x, it.y, it.z, -it.yaw / 57.29578f);
            XMStoreFloat4x4(&t.local, XMMatrixScaling(it.scale, it.scale, it.scale) * XMLoadFloat4x4(&at));
            q.todo.push_back(std::move(t));
        }
    };
    // One mesh a call, as the street's bins
    auto house_build = [&](HouseHere& q) {
        auto& t = q.todo.front();
        const auto type = parked_type_read(t.sco);
        if (!type) { // (being read: the others meanwhile)
            if (q.todo.size() > 1) std::rotate(q.todo.begin(), q.todo.begin() + 1, q.todo.end());
            return;
        }
        const sco::SceneryObject* sco = type->ok ? sco::peek_sco(t.sco) : nullptr;
        for (; sco && t.mesh < sco->meshes.size(); ++t.mesh) {
            const auto& mr = sco->meshes[t.mesh];
            if (!mr.is_o3d || mr.lod_index > 0) continue;
            const auto mapped = o3d::load_mapped_shared(mr.mesh_file);
            if (!mapped || !mapped->valid()) continue;
            auto matl = sco_matl_cfg(*sco, mr.mesh_file);
            const auto ch = append_or_clone_o3d(*mapped, mr.mesh_file, &matl, t.sco);
            if (!ch) continue;
            HouseHere::Part p;
            p.chunk = *ch, p.kind = t.kind, p.n = t.n, p.local = t.local;
            XMStoreFloat4x4(&p.root, ma4_to_xm(o3d::o3d_unity_root_transform(mapped->mesh().object_rows())));
            renderer.set_chunk_visible(*ch, false);
            q.parts.push_back(p), q.shown = -1;
            ++t.mesh;
            return;
        }
        if (!sco) log::warn("houses: " + omsi::path_utf8(t.sco.filename()) + " cannot be read");
        q.todo.erase(q.todo.begin());
    };
    auto house_place = [&](HouseHere& q, bool doors_only) {
        const XMMATRIX w = XMLoadFloat4x4(&q.at);
        for (const auto& p : q.parts) {
            if (doors_only && p.kind != 1) continue;
            XMMATRIX l = XMLoadFloat4x4(&p.local);
            if (p.kind == 1) {
                const auto& d = q.made->h.doors[static_cast<std::size_t>(p.n)];
                const float k = q.open[static_cast<std::size_t>(p.n)];
                const auto at = bin_place(d.x, d.y, d.z, -(d.closed + (d.open - d.closed) * k * k * (3.f - 2.f * k)) / 57.29578f);
                l = XMLoadFloat4x4(&at);
            }
            renderer.set_chunk_world_matrix(p.chunk, store_world_transposed(XMLoadFloat4x4(&p.root) * l * w).data());
        }
    };
    auto house_use = [&](HouseHere& q, double now) {
        namespace i18n = omsi::ui::i18n;
        (void)now;
        auto& s = story;
        auto& p = s.homes[static_cast<std::size_t>(q.home)];
        if (houses.door >= 0) {
            auto& to = q.open_to[static_cast<std::size_t>(houses.door)];
            if (houses.door == 0 && p.let && to < 0.5f) return story_note(i18n::tr_lit("La tenés alquilada: adentro vive otra gente."), 2);
            to = to > 0.5f ? 0.f : 1.f;
            return;
        }
        if (houses.item < 0) return;
        const auto use = q.made->h.items[static_cast<std::size_t>(houses.item)].use;
        if (!p.mine) return story_note(i18n::tr_lit("Esta casa no es tuya: se compra en el celular."), 2);
        auto& st = panel.imgui_state();
        switch (use) {
        case omsi::house::Use::Sleep:
            if (s.sleep < 90.f) story_sleep(p);
            else story_note(i18n::tr_lit("No tenés sueño."));
            break;
        case omsi::house::Use::Cook:
        case omsi::house::Use::Food:
            if (s.hunger >= 85.f) story_note(i18n::tr_lit("No tenés hambre."));
            else if (s.money < 5.0) story_note(i18n::tr_lit("No te alcanza la plata para cocinar."), 2);
            else s.money -= 5.0, s.hunger = (std::min)(100.f, s.hunger + 60.f), s.dirty = true, st.sim_hour = std::fmod(st.sim_hour + 0.5f, 24.f), story_note(i18n::tr_lit("Comiste algo rico."), 1);
            break;
        default: // (the sofa, the television, the shower)
            s.energy = 100.f, s.tired = false, s.dirty = true;
            st.sim_hour = std::fmod(st.sim_hour + 0.25f, 24.f);
            story_note(use == omsi::house::Use::Shower ? i18n::tr_lit("Te diste una ducha.") : i18n::tr_lit("Descansaste un rato."), 1);
            break;
        }
    };
    auto house_tick = [&](double now, float dt) {
        auto& o = houses;
        const bool want = story.on && !cfg.beamng && house_ready();
        play_shared.near_use = false;
        if (!want) {
            for (auto& q : o.here) house_let_go(*q);
            o.here.clear(), o.inside = o.room = -1, o.at = nullptr;
            return;
        }
        float ex = 0.f, ey = 0.f, ez = 0.f;
        camera.eye_position(ex, ey, ez);
        const auto away = [&](const StoryPlace& p) { return p.obj ? std::hypot(p.hx - tile_ox - ex, p.hy - tile_oy - ey) : std::hypot(p.x - tile_ox - ex, p.y - tile_oy - ey); };
        if (now - o.bind_t > 1.0) {
            o.bind_t = now;
            for (auto& p : story.homes)
                if (p.map == story.map && !p.obj && away(p) < 220.0) {
                    static std::unordered_map<std::string, int> s_tries; // (the streets and houses come in little by little)
                    if (++s_tries[p.map + std::to_string(p.x)] > 20) continue;
                    (void)house_bind(p);
                    break;
                }
        }
        const bool look = now - o.look_t > 0.2;
        if (look) o.look_t = now;
        if (look)
            for (std::size_t i = 0; i < story.homes.size(); ++i) {
                auto& p = story.homes[i];
                if (p.map != story.map || !p.obj || away(p) > 170.0 || o.here.size() >= 3) continue;
                if (std::any_of(o.here.begin(), o.here.end(), [&](const auto& q) { return q->home == static_cast<int>(i); })) continue;
                o.here.push_back(std::make_unique<HouseHere>());
                o.here.back()->home = static_cast<int>(i);
                house_start(*o.here.back(), p);
            }
        bool built = false;
        for (std::size_t i = 0; i < o.here.size();) {
            auto& q = *o.here[i];
            const bool gone = q.home < 0 || q.home >= static_cast<int>(story.homes.size()) || story.homes[static_cast<std::size_t>(q.home)].obj != q.obj || story.homes[static_cast<std::size_t>(q.home)].map != story.map;
            const bool making = q.making.valid() && q.making.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
            if (!making && (gone || away(story.homes[static_cast<std::size_t>(q.home)]) > 260.0 || q.paint != house_paint_key(story.homes[static_cast<std::size_t>(q.home)]))) {
                house_let_go(q);
                o.here.erase(o.here.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            ++i;
            if (making || gone) continue;
            const auto& p = story.homes[static_cast<std::size_t>(q.home)];
            if (q.making.valid()) {
                q.made = q.making.get();
                if (q.made->ok) house_list(q, p);
                else log::warn("houses: " + q.made->name + " could not be made");
            }
            if (!q.made || !q.made->ok) continue;
            // (the map's origin moves with the player)
            const float x = static_cast<float>(p.hx - tile_ox), y = static_cast<float>(p.hy - tile_oy);
            const bool moved = q.at._41 != x || q.at._42 != y;
            q.at._41 = x, q.at._42 = y;
            if (!q.todo.empty() && !built) built = true, house_build(q);
            const double d = away(p);
            const bool house_up = std::none_of(q.todo.begin(), q.todo.end(), [](const auto& t) { return t.kind < 2; });
            const int show = !house_up ? 0 : d < 45.0 ? 2 : 1;
            if (show != q.shown) {
                q.shown = show;
                for (const auto& part : q.parts) renderer.set_chunk_visible(part.chunk, show && (part.kind < 2 || show == 2));
                house_place(q, false);
            } else if (moved) house_place(q, false);
            if (house_up && !q.hid) { // (kept out by the distance cull itself: hidden from here it came back every few pictures)
                q.hid = true;
                game_hidden_ids.insert(static_cast<std::int32_t>(q.obj)), editor_visual_cull_cache_dirty = true;
                for (const auto& sp : scene_places)
                    if (sp.alive && (sp.object_id == q.obj || sp.parent_id == q.obj)) renderer.set_chunk_visible(sp.chunk, false);
            }
            bool turns = false;
            for (std::size_t k = 0; k < q.open.size(); ++k)
                if (q.open[k] != q.open_to[k]) {
                    const float step = dt * 1.6f;
                    q.open[k] = q.open[k] < q.open_to[k] ? (std::min)(q.open_to[k], q.open[k] + step) : (std::max)(q.open_to[k], q.open[k] - step);
                    turns = true;
                }
            if (turns) house_place(q, true);
        }
        // where one is, and what is within reach
        o.inside = o.room = -1, o.at = nullptr, o.door = o.item = -1;
        if (coop_walk_active && !play_shared.riding)
            for (const auto& up : o.here) {
                auto& q = *up;
                if (!q.made || !q.made->ok || q.shown < 1) continue;
                const auto at = refuse_in(q.at, walk.x, walk.y, walk.z);
                const auto& p = story.homes[static_cast<std::size_t>(q.home)];
                if (std::fabs(at.x) > p.w || std::fabs(at.y) > p.d || std::fabs(at.z) > 3.f) continue;
                for (std::size_t k = 0; k < q.made->h.rooms.size(); ++k)
                    if (const auto& r = q.made->h.rooms[k]; at.x >= r.x0 && at.x <= r.x1 && at.y >= r.y0 && at.y <= r.y1) o.inside = q.home, o.room = static_cast<int>(k);
                float best = 1.5f;
                for (std::size_t k = 0; k < q.made->h.doors.size(); ++k) {
                    const auto& d = q.made->h.doors[k];
                    const float a = d.closed / 57.29578f;
                    if (const float off = std::hypot(d.x + std::cos(a) * d.w * 0.5f - at.x, d.y + std::sin(a) * d.w * 0.5f - at.y); off < best) best = off, o.at = &q, o.door = static_cast<int>(k);
                }
                if (o.inside == q.home)
                    for (std::size_t k = 0; k < q.made->h.items.size(); ++k) {
                        const auto& it = q.made->h.items[k];
                        using U = omsi::house::Use;
                        if (it.use != U::Sleep && it.use != U::Cook && it.use != U::Food && it.use != U::Sit && it.use != U::Watch && it.use != U::Shower) continue;
                        if (const float off = std::hypot(it.at[0] - at.x, it.at[1] - at.y); off < (std::min)(best, 0.9f)) best = off, o.at = &q, o.item = static_cast<int>(k), o.door = -1;
                    }
                break;
            }
        play_shared.near_use = o.at != nullptr;
        const bool e = coop_walk_active && !play_shared.menu && !story.phone && !ImGui::GetIO().WantTextInput && glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS;
        if (e && !o.e_was && o.at) house_use(*o.at, now);
        o.e_was = e;
    };
    auto house_draw = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto& o = houses;
        if (!o.at || story.phone || play_shared.menu) return;
        const char* what = nullptr;
        if (o.door >= 0) what = o.at->open_to[static_cast<std::size_t>(o.door)] > 0.5f ? i18n::tr_lit("Cerrar la puerta") : i18n::tr_lit("Abrir la puerta");
        else
            switch (o.at->made->h.items[static_cast<std::size_t>(o.item)].use) {
            case omsi::house::Use::Sleep: what = i18n::tr_lit("Dormir ocho horas"); break;
            case omsi::house::Use::Cook:
            case omsi::house::Use::Food: what = i18n::tr_lit("Cocinar y comer"); break;
            case omsi::house::Use::Shower: what = i18n::tr_lit("Ducharte"); break;
            default: what = i18n::tr_lit("Sentarte un rato"); break;
            }
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const std::string t = std::string("E   ") + what;
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str()), at(vp->Pos.x + (vp->Size.x - ts.x) * 0.5f, vp->Pos.y + vp->Size.y * 0.6f);
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        dl->AddRectFilled(ImVec2(at.x - 12.f, at.y - 7.f), ImVec2(at.x + ts.x + 12.f, at.y + ts.y + 7.f), IM_COL32(20, 23, 30, 200), 8.f);
        dl->AddText(at, IM_COL32(255, 255, 255, 255), t.c_str());
    };
    // ----- what is paid by the day: instalments, what is rented besides the first one, and the rent of the houses let
    constexpr double kStoryDown = 0.3, kStoryDays = 20.0, kStoryMore = 1.1; // the part paid at once, the days, and what is paid in all
    const auto story_down = [](double price) { return std::ceil(price * kStoryDown); };
    const auto story_daily = [](double price) { return std::ceil((price * kStoryMore - std::ceil(price * kStoryDown)) / kStoryDays); };
    const auto story_debt_home = [](const StoryPlace& p) { return "h;" + p.map + ";" + std::to_string(static_cast<long long>(std::llround(p.x))) + ";" + std::to_string(static_cast<long long>(std::llround(p.y))); };
    auto story_debt = [&](const std::string& what) -> StoryDebt* {
        for (auto& d : story.debts)
            if (story_same(d.what, what)) return &d;
        return nullptr;
    };
    auto story_owe = [&](const std::string& what, const std::string& name, double left, double daily) {
        StoryDebt d;
        d.what = what, d.name = name, d.left = left, d.daily = daily;
        for (char& c : d.name)
            if (c == '|') c = ' ';
        story.debts.push_back(std::move(d)), story.dirty = true;
    };
    const auto story_let_pays = [](const StoryPlace& p) { return std::round((std::max)(p.price, 1000) * 0.004); };
    auto story_days_tick = [&](float dt) {
        namespace i18n = omsi::ui::i18n;
        auto& s = story;
        if (!s.on || dt <= 0.f) return;
        static float s_hour = -1.f; // (a night slept counts as well: 24 minutes are a day, as with the rent)
        const float h = panel.imgui_state().sim_hour;
        if (s_hour >= 0.f)
            if (const float jump = std::fmod(h - s_hour + 24.f, 24.f); jump > 0.2f && jump < 12.f) s.pay_t += jump * 60.0;
        s_hour = h;
        s.pay_t += dt;
        if (s.pay_t < 1440.0) return;
        s.pay_t = std::fmod(s.pay_t, 1440.0), s.dirty = true;
        double in = 0.0, out = 0.0;
        for (const auto& p : s.homes)
            if (p.mine && p.let) in += story_let_pays(p);
        s.money += in;
        for (std::size_t i = 0; i < s.debts.size();) {
            auto& d = s.debts[i];
            const bool rent = d.left < 0.0;
            const double pay = rent ? d.daily : (std::min)(d.daily, d.left);
            if (s.money >= pay) {
                s.money -= pay, out += pay, d.missed = 0;
                if (!rent && (d.left -= pay) < 0.5) {
                    story_note(std::string(i18n::tr_lit("Terminaste de pagar")) + ": " + d.name, 1);
                    s.debts.erase(s.debts.begin() + static_cast<std::ptrdiff_t>(i));
                    continue;
                }
            } else if (++d.missed < 3) {
                char b[256];
                std::snprintf(b, sizeof(b), i18n::tr_lit("No pudiste pagar %s. Con 3 días sin pagar se lo llevan: vas %d."), d.name.c_str(), d.missed);
                story_note(b, 2);
            } else {
                story_note(std::string(i18n::tr_lit("Se lo llevaron por falta de pago")) + ": " + d.name, 2);
                if (d.what.rfind("v;", 0) == 0) {
                    const std::string f = d.what.substr(2);
                    std::erase_if(s.owned, [&](const std::string& q) { return story_same(q, f); });
                    if (!story_owns(f)) story_forget(f);
                } else
                    for (std::size_t k = 0; k < s.homes.size(); ++k)
                        if (story_debt_home(s.homes[k]) == d.what) {
                            s.homes[k].mine = s.homes[k].let = false, s.homes[k].paint.clear();
                            for (auto& v : s.vehs)
                                if (v.home == static_cast<int>(k)) v.home = -1;
                        }
                s.debts.erase(s.debts.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            ++i;
        }
        if (in > 0.0) story_note(std::string(i18n::tr_lit("Alquiler de tus casas")) + "  +" + story_money(in), 1);
        if (out > 0.0) story_note(std::string(i18n::tr_lit("Cuotas y alquileres del día")) + "  -" + story_money(out), 0);
    };
