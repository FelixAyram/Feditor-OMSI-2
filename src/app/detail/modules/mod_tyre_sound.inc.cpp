    // ===== What the driven bus's tyres roll on, for their sound (ffi tyre_sound.rs) =============================
    // (included by mod_bus_wheels.inc.cpp.) Under each wheel: the texture of the street's strip, of the crossing's
    // face, or the terrain. What a texture is to roll on is worked out once, on a worker: OMSI's own [surface] of its
    // .cfg, else its name; how coarse and pitted, out of its height map (_height, _disp), its .surf (OMSI's own relief
    // for the wheels) or, without any, its light and dark.
    struct TyreGround {
        std::atomic<bool> done{false};
        int kind = 0;                    // [surface]: 0 asphalt 1 concrete 2 cobbles 3 dirt 4 grass 5 gravel 6 snow 7 deep snow; 8 metal 9 wood
        float coarse = 0.35f, holes = 0.f; // 0..1
    };
    std::unordered_map<std::string, std::shared_ptr<TyreGround>> tyre_grounds;
    // -1: the name says nothing
    static const auto tyre_kind_named = [](std::string n) -> int {
        for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const auto has = [&](std::initializer_list<const char*> words) {
            return std::any_of(words.begin(), words.end(), [&](const char* w) { return n.find(w) != std::string::npos; });
        };
        if (has({"schnee", "snow", "nieve"})) return 6;
        if (has({"schotter", "gravel", "kies", "ripio", "grava", "ballast", "gleisbett"})) return 5;
        if (has({"adoquin", "kopfstein", "pflaster", "cobble", "empedrad", "klpfl", "paving", "brick", "setts"})) return 2;
        if (has({"gras", "wiese", "cesped", "pasto", "lawn"})) return 4;
        if (has({"tierra", "feldweg", "dirt", "erde", "sand", "arena", "mud", "barro", "waldweg"})) return 3;
        if (has({"metal", "stahl", "steel", "gitter", "schiene", "rail", "chapa", "gully", "eisen"})) return 8;
        if (has({"holz", "wood", "madera", "planke", "plank"})) return 9;
        if (has({"beton", "concrete", "hormigon", "platten", "slab"})) return 1;
        if (has({"asph", "tarmac", "asfalto", "strasse", "road", "street", "calle"})) return 0;
        return -1;
    };
    // How coarse (fine ups and downs) and how full of holes (small spots well under what is round them) a picture is
    static const auto tyre_relief_of = [](const std::filesystem::path& file, bool heights, float& coarse, float& holes) -> bool {
        const auto img = gfx::dx12::load_image_cpu_rgba(file);
        if (!img || img->width < 8 || img->height < 8) return false;
        constexpr int N = 128; // (a piece of the middle, pixel by pixel: made smaller, the grain would be gone)
        const int W = static_cast<int>(img->width), H = static_cast<int>(img->height);
        const int step = (std::max)(1, (std::min)(W, H) / 512);
        const int w = (std::min)(N, W / step), h = (std::min)(N, H / step);
        const int x0 = (W - w * step) / 2, y0 = (H - h * step) / 2;
        std::vector<float> v(static_cast<std::size_t>(w * h));
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto* p = &img->rgba[(static_cast<std::size_t>(y0 + y * step) * W + x0 + x * step) * 4];
                v[static_cast<std::size_t>(y * w + x)] = (0.3f * p[0] + 0.59f * p[1] + 0.11f * p[2]) / 255.f;
            }
        constexpr int R = 4;
        double sum2 = 0.0;
        std::vector<float> d(v.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float s = 0.f;
                int n = 0;
                for (int j = -R; j <= R; j += 2)
                    for (int i = -R; i <= R; i += 2) {
                        s += v[static_cast<std::size_t>(((y + j + h) % h) * w + (x + i + w) % w)];
                        ++n;
                    }
                const float e = v[static_cast<std::size_t>(y * w + x)] - s / n;
                d[static_cast<std::size_t>(y * w + x)] = e;
                sum2 += e * e;
            }
        const float dev = static_cast<float>(std::sqrt(sum2 / d.size()));
        const float deep = (std::max)(2.2f * dev, 0.05f);
        const auto low = std::count_if(d.begin(), d.end(), [&](float e) { return e < -deep; });
        const float share = static_cast<float>(low) / d.size();
        // (light and dark is a guess at what stands out: a stain is no hole)
        coarse = std::clamp(dev * (heights ? 11.f : 8.f), 0.f, 1.f);
        holes = std::clamp(share * (heights ? 22.f : 12.f) * (std::min)(1.f, dev * 14.f), 0.f, heights ? 1.f : 0.6f);
        return true;
    };
    static const auto tyre_ground_read = [](TyreGround& g, const std::filesystem::path& base, const std::string& texture,
                                            const std::filesystem::path& root, const std::vector<std::filesystem::path>& folders) {
        namespace fs = std::filesystem;
        const int named = tyre_kind_named(omsi::path_utf8(omsi::text_path(texture).stem()));
        g.kind = named >= 0 ? named : (std::max)(tyre_kind_named(omsi::path_text(base.stem())), 0);
        const auto file = gfx::dx12::resolve_texture_path_day(base, texture, root);
        if (!file) return;
        if (const fs::path side(file->wstring() + L".cfg"); omsi::vfs::exists(side)) {
            const auto lines = cfg::read_cfg_lines(side);
            for (std::size_t i = 0; i + 1 < lines.size(); ++i) {
                std::string l = lines[i];
                while (!l.empty() && std::isspace(static_cast<unsigned char>(l.back()))) l.pop_back();
                for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (l != "[surface]") continue;
                const int k = std::atoi(lines[i + 1].c_str());
                // (many authors leave 0 on everything: what the name says of a rougher one is kept)
                if (k > 0 && k <= 7) g.kind = k;
            }
        }
        std::error_code ec;
        std::vector<fs::path> where{file->parent_path()};
        where.insert(where.end(), folders.begin(), folders.end());
        for (const auto& dir : where)
            for (const wchar_t* map : {L"_height", L"_disp"})
                for (const wchar_t* e : {L".png", L".dds", L".tga", L".bmp", L".jpg"})
                    if (const auto p = dir / (file->stem().wstring() + map + e); fs::exists(p, ec) && tyre_relief_of(p, true, g.coarse, g.holes)) return;
        if (const fs::path surf(file->wstring() + L".surf"); fs::exists(surf, ec) && tyre_relief_of(surf, true, g.coarse, g.holes)) return;
        (void)tyre_relief_of(*file, false, g.coarse, g.holes);
    };
    std::optional<std::vector<std::filesystem::path>> tyre_map_folders; // (those of the material maps, one a line)
    auto tyre_ground = [&](const std::filesystem::path& base, const std::string& texture) -> std::shared_ptr<const TyreGround> {
        const auto u8 = base.parent_path().u8string();
        auto& g = tyre_grounds[std::string(u8.begin(), u8.end()) + "|" + texture];
        if (g) return g;
        if (!tyre_map_folders) {
            tyre_map_folders.emplace();
            std::ifstream f(options::editor_ui_prefs_path().parent_path() / "feditor_material_folders.txt", std::ios::binary);
            for (std::string l; std::getline(f, l);) {
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                if (!l.empty()) tyre_map_folders->emplace_back(std::u8string(l.begin(), l.end()));
            }
        }
        g = std::make_shared<TyreGround>();
        omsi::JobSystem::global().submit([g = g, base, texture, root = cfg.omsi_root, folders = *tyre_map_folders] {
            try {
                tyre_ground_read(*g, base, texture, root, folders);
            } catch (...) {
            }
            g->done.store(true, std::memory_order_release);
        }, omsi::JobSystem::Priority::Low);
        return g;
    };
    std::vector<std::shared_ptr<const TyreGround>> tyre_on; // each wheel's; null: the terrain
    int tyre_next = 0;
    // The face under (x, y) at the wheel's height, and its texture; false: none, so the terrain
    auto tyre_texture_at = [&](const BusGroundScene& s, float x, float y, float z, std::filesystem::path& base, std::string& texture) -> bool {
        float best = -1.f; // (the wider of two at one height: a painted line is no surface of its own)
        for (const auto& r : s.roads) {
            if (x < r.x0 || x > r.x1 || y < r.y0 || y > r.y1) continue;
            float along = 0.f, lat = 0.f;
            if (!spline::world_xy_to_spline_local(r.sp, x, y, along, lat) || along < -0.05f || along > r.sp.length + 0.05f) continue;
            const float at = spline::evaluate_spline(r.sp, std::clamp(along, 0.f, (std::max)(r.sp.length, 0.01f)), 0.f, 0.f).z;
            for (const auto& pr : r.def->profiles)
                for (std::size_t k = 0; k + 1 < pr.size(); ++k) {
                    const auto &a = pr[k], &b = pr[k + 1];
                    const float lo = (std::min)(a.x, b.x), hi = (std::max)(a.x, b.x);
                    if (lat < lo || lat > hi || hi - lo < 0.02f) continue;
                    const float h = at + a.z + (b.z - a.z) * (lat - a.x) / (b.x - a.x);
                    const auto m = static_cast<std::size_t>(a.material_id);
                    if (std::fabs(h - z) > 0.12f || a.material_id < 0 || m >= r.def->textures.size()) continue;
                    const float w = hi - lo - (m < r.def->texture_alpha.size() && r.def->texture_alpha[m] ? 100.f : 0.f) + 1000.f;
                    if (w <= best) continue;
                    best = w;
                    base = r.def->sli_path;
                    texture = r.def->textures[m];
                }
        }
        if (best > 0.f) return true;
        float off = 0.12f;
        for (const auto& si : s.surfaces) {
            if (std::fabs(x - si.x) > si.shape->reach + 0.5f || std::fabs(y - si.y) > si.shape->reach + 0.5f) continue;
            surface_inst_tris(si, x, y, [&](float h, std::uint32_t t) {
                if (std::fabs(h - z) >= off || t >= si.shape->tex_of.size() || si.shape->tex_of[t] >= si.shape->tex.size()) return;
                off = std::fabs(h - z);
                base = si.shape->file;
                texture = si.shape->tex[si.shape->tex_of[t]];
            });
        }
        return off < 0.12f;
    };
    // Every frame before the bus's step: two of its wheels are looked under (all of them ten times a second and more)
    auto bus_tyres_frame = [&](OmsiBusInst& b, bool driven) {
        if (!b.oo) return;
        bus_wprefs_read();
        const bool in_cab = driven && bus_drive_active && (bus_cam_mode == 1 || bus_cam_mode == 3);
        const bool on = driven && (b.vol || b.car_works) && bus_wprefs.tyre_sound;
        oo_tyre_sound(b.oo, on ? 1 : 0, bus_wprefs.tyre_volume * 0.01f, in_cab ? 1.f : 0.f, in_cab ? bus_var(b, "Snd_OutsideVol", 0.15f) : 1.f);
        // (a car's grip goes by what is under its tyres, heard or not)
        if (!(on || (driven && b.car_works)) || !b.ground_mt) return;
        const auto& scene = static_cast<BusGroundShared*>(b.ground_mt.get())->made;
        const int n = b.car_works ? 4 : static_cast<int>(b.wset.size());
        if (!scene || n == 0) return;
        if (static_cast<int>(tyre_on.size()) != n) tyre_on.assign(static_cast<std::size_t>(n), nullptr);
        static const bool tell = std::getenv("FEDITOR_TYRE_LOG") != nullptr;
        for (int k = 0; k < (std::min)(2, n); ++k) {
            const int i = tyre_next = (tyre_next + 1) % n;
            OoWheelState st{};
            if (!oo_wheel_state(b.oo, i, &st) || !st.on_ground) continue;
            std::filesystem::path base;
            std::string texture;
            auto& now = tyre_on[static_cast<std::size_t>(i)];
            std::shared_ptr<const TyreGround> g;
            if (tyre_texture_at(*scene, static_cast<float>(st.point[0]), static_cast<float>(st.point[1]), static_cast<float>(st.point[2]), base, texture)) {
                g = tyre_ground(base, texture);
                if (!g->done.load(std::memory_order_acquire)) continue; // (as it was until it is known)
            }
            const int kind = g ? g->kind : 4;
            // (the material's relief taken out: each surface as it usually is)
            static constexpr float kUsual[10] = {0.35f, 0.2f, 0.6f, 0.5f, 0.4f, 0.7f, 0.3f, 0.4f, 0.3f, 0.4f};
            const bool pbr = g && bus_wprefs.tyre_pbr;
            oo_tyre_surface(b.oo, i, kind, pbr ? 0.35f * kUsual[kind] + 0.65f * g->coarse : kUsual[kind], pbr ? g->holes : 0.f);
            if (tell && (now != g || !g)) {
                static int told = 0;
                float temp = 0.f;
                int sounds = 0;
                (void)oo_tyre_state(b.oo, i, &temp, &sounds);
                if ((g || told % 40 == 0) && told < 4000)
                    log::info("tyre " + std::to_string(i) + ": " + (g ? texture : std::string("terrain")) + " kind=" + std::to_string(kind) +
                              " coarse=" + std::to_string(g ? g->coarse : 0.f).substr(0, 4) + " holes=" + std::to_string(g ? g->holes : 0.f).substr(0, 4) +
                              " temp=" + std::to_string(temp).substr(0, 4) + " sounds=" + std::to_string(sounds));
                ++told;
            }
            now = std::move(g);
        }
    };
    // The options, in Ajustes > Sonido and with the wheels
    auto bus_tyre_sound_options = [&]() {
        using omsi::ui::i18n::tr_lit;
        bus_wprefs_read();
        ImGui::PushID("sonido_gomas");
        bool save = ImGui::Checkbox(tr_lit("Sonido realista de las gomas"), &bus_wprefs.tyre_sound);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Cada goma suena según la velocidad, el piso (asfalto, adoquín, ripio, pasto, metal, agua, nieve), la presión, "
                                           "la temperatura, la carga y los golpes. Se suma al sonido propio del bus."));
        ImGui::BeginDisabled(!bus_wprefs.tyre_sound);
        ImGui::SetNextItemWidth(240.f);
        ImGui::SliderInt(tr_lit("Volumen de las gomas"), &bus_wprefs.tyre_volume, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp);
        save = ImGui::IsItemDeactivatedAfterEdit() || save;
        save = ImGui::Checkbox(tr_lit("El material del piso cambia el sonido"), &bus_wprefs.tyre_pbr) || save;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr_lit("Lee el relieve de la textura (su mapa PBR de altura si tiene): los pozos y la rugosidad se escuchan. "
                                           "Apagado: cada tipo de piso suena parejo."));
        ImGui::EndDisabled();
        if (save) bus_wprefs_write();
        ImGui::PopID();
    };
