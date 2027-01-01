    // ===== The editor's own cars (the vehicle pack, omsi/vehicle_pack.hpp; tools/own_cars; ffi own_cars.rs) ======
    // No brands, no scripts. They go into the game's Vehicles/Feditor_Coches as the two-wheelers do, on a worker, once
    // the traffic or the story asks for them; from then on they drive in the traffic, stand in the parking spaces and
    // are for sale (mod_story). Included by mod_ai_traffic.inc.cpp after mod_two_wheels; mod_parked_cars calls the rest.
    struct OwnCars {
        int mode = 1;      // 0 the game's cars, 1 mixed, 2 only ours (lorries and buses stay the map's)
        double told = 0.0; // when the traffic was last told (it may be another one by now)
        const OoTraffic* told_to = nullptr;
        std::future<int> put; // the files on their way into the game
        double next = 0.0; // not again before
        std::atomic<bool> there{false};
        bool failed = false; // the last try to put them there
        std::vector<std::string> parked; // their .sco files, from the game's folder
        bool getting = false; // the pack is on its way
        bool renewing = false; // ... in the place of an older one
        double waited = -1.0; // since when nothing of the map's is put meanwhile
    } own_cars;
    const auto own_cars_file = [&]() { return options::editor_ui_prefs_path().parent_path() / "feditor_coches_propios.txt"; };
    {
        std::ifstream f(own_cars_file());
        int m = 0;
        if (f >> m) own_cars.mode = std::clamp(m, 0, 2);
    }
    const auto own_cars_assets = []() -> std::string {
        namespace fs = std::filesystem;
        if (omsi::vehicle_pack::status().state != omsi::vehicle_pack::State::Ready) return {}; // (a download of its own)
        const auto u8 = omsi::vehicle_pack::folder().u8string();
        return std::string(u8.begin(), u8.end());
    };
    // Puts them into the game the first time they are wanted (what is there already is left as it is).
    auto own_cars_put = [&](double now) {
        auto& o = own_cars;
        if (o.there.load() || cfg.omsi_root.empty()) return;
        if (!o.put.valid() && omsi::vehicle_pack::status().state != omsi::vehicle_pack::State::Ready) {
            o.failed = true; // (no pack: the map's cars)
            return;
        }
        // (nothing can be put anywhere before the simulation is up: a try too early was followed by 30 s without them)
        if (oo_state <= 0) {
            o.failed = oo_state < 0;
            return;
        }
        if (o.put.valid()) {
            if (o.put.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            if (o.put.get() < 0) {
                o.failed = true;
                o.next = now + 30.0; // (a file is held open, or they are not beside the editor)
                return;
            }
            for (std::int32_t i = 0, n = oo_own_cars_count(); i < n; ++i) {
                OoOwnCar q{};
                if (oo_own_cars_info(i, &q) <= 0) continue;
                std::string sco = std::string("Vehicles\\Feditor_Coches\\") + q.file;
                sco.replace(sco.size() - 4, 4, ".sco");
                // (a sports car or a classic now and then, the others by the handful)
                const std::string kind = q.kind;
                o.parked.insert(o.parked.end(), kind == "recolector" || kind == "grua" ? 0u : kind == "deportivo" || kind == "clasico" || kind == "ambulancia" || kind == "patrullero" ? 1u : kind == "furgoneta" || kind == "taxi" || kind == "pickup" ? 2u : 5u, sco);
            }
            o.failed = false;
            o.there = true;
            return;
        }
        if (now < o.next) return;
        o.put = std::async(std::launch::async, [from = own_cars_assets()]() { return from.empty() ? -1 : static_cast<int>(oo_own_cars_install(from.c_str())); });
    };
    // Only ours are wanted, and they will be there in a moment: no car of the map's meanwhile.
    // (10 s at most: from a slow disk they took minutes, and the streets emptied)
    const auto own_cars_wait = [&]() {
        auto& o = own_cars;
        if (o.mode != 2 || o.there.load() || o.failed || cfg.omsi_root.empty()) {
            o.waited = -1.0;
            return false;
        }
        if (o.waited < 0.0) o.waited = glfwGetTime();
        return glfwGetTime() - o.waited < 10.0;
    };
    // The download is over: asked by the traffic, and by its panel where there is no traffic.
    const auto own_cars_got = [&]() {
        auto& o = own_cars;
        if (o.getting && omsi::vehicle_pack::status().state != omsi::vehicle_pack::State::Downloading) {
            o.getting = false;
            if (omsi::vehicle_pack::status().state == omsi::vehicle_pack::State::Ready) {
                o.next = 0.0, o.failed = false;
                if (!o.renewing) { // (whoever downloads them wants to see them)
                    o.mode = 2;
                    std::ofstream(own_cars_file(), std::ios::trunc) << o.mode << "\n";
                } else if (!o.put.valid()) { // (the new files over the old ones)
                    o.there = false;
                    o.parked.clear();
                }
                if (!cfg.omsi_root.empty()) omsi_bus_catalog_scan(); // (the metro and the rest, into the game and the list)
            }
        }
    };
    // With the traffic at rest, before its next step.
    auto own_cars_step = [&](double now) {
        auto& o = own_cars;
        static bool test = std::getenv("FEDITOR_TEST_PACK") != nullptr; // (as if its button had been pressed)
        if (test) test = false, o.getting = true, omsi::vehicle_pack::download();
        own_cars_got();
        if (o.mode != 0) own_cars_put(now);
        const int want = o.there.load() ? o.mode : own_cars_wait() ? 3 : 0;
        OoTraffic* const sim = ai_traffic;
        if (!sim || (o.told_to == sim && now - o.told < 0.5)) return;
        o.told = now;
        o.told_to = sim;
        oo_traffic_set_own_cars(sim, want);
    };
    // The car for a parking space with hash `h` (its .sco from the game's folder); "": the map's own list says.
    auto own_cars_parked = [&](std::uint64_t h) -> std::string {
        const auto& o = own_cars;
        if (o.mode == 0 || !o.there.load() || o.parked.empty()) return {};
        const std::uint64_t k = (h ^ 0x5bd1e995u) * 0x9E3779B97F4A7C15ull >> 24;
        if (o.mode == 1 && (k & 1u)) return {};
        return o.parked[static_cast<std::size_t>((k >> 1) % o.parked.size())];
    };
    std::function<void()> bins_options_ref = [] {}; // (set where the bins of the streets are, mod_street_bins)
    auto own_cars_options = [&]() {
        namespace i18n = omsi::ui::i18n;
        ImGui::PushID("own_cars");
        ImGui::TextUnformatted(i18n::tr_lit("Coches"));
        namespace pack = omsi::vehicle_pack;
        own_cars_got();
        if (const auto st = pack::status(); st.state != pack::State::Ready) {
            if (st.state == pack::State::Downloading) {
                ImGui::ProgressBar(st.progress, ImVec2(260.f, 0.f));
            } else {
                const std::string get = std::string(i18n::tr_lit("Bajar el pack de vehículos")) + " (" + std::to_string(pack::kMegabytes) + " MB)";
                if (ImGui::Button(get.c_str())) own_cars.getting = true, own_cars.renewing = false, pack::download();
                if (st.state == pack::State::Failed)
                    ImGui::TextColored(ImVec4(1.f, 0.6f, 0.3f, 1.f), "%s", i18n::tr_lit("No se pudo bajar. Revisá la conexión y probá de nuevo."));
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380.f);
                ImGui::TextDisabled("%s", i18n::tr_lit("Es opcional: 37 coches de Feditor, sin marcas, que reemplazan a los del tráfico del mapa."));
                ImGui::TextDisabled("%s", i18n::tr_lit("También trae un subte, un tren, un trolebús y un trambus para manejar o poner en los horarios."));
                ImGui::PopTextWrapPos();
            }
            ImGui::PopID();
            return;
        }
        if (pack::outdated()) {
            const std::string get = std::string(i18n::tr_lit("Actualizar el pack de vehículos")) + " (" + std::to_string(pack::kMegabytes) + " MB)";
            if (ImGui::Button(get.c_str())) own_cars.getting = own_cars.renewing = true, pack::download();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380.f);
            ImGui::TextDisabled("%s", i18n::tr_lit("El tuyo es de una versión anterior. El nuevo trae coches corregidos, vehículos de servicio, un subte, un tren, un trolebús y un trambus."));
            ImGui::PopTextWrapPos();
        }
        const char* const names[] = {i18n::tr_lit("Los de OMSI"), i18n::tr_lit("Mezclados"), i18n::tr_lit("Sólo los de Feditor")};
        ImGui::SetNextItemWidth(260.f);
        if (ImGui::Combo("##mode", &own_cars.mode, names, 3)) {
            std::ofstream f(own_cars_file(), std::ios::trunc);
            f << own_cars.mode << "\n";
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(i18n::tr_lit("Los coches de Feditor no son de ninguna marca. Abren las puertas, se ve quién va adentro y pesan poco. "
                                                "Vale para el tráfico y para los estacionados que aparezcan desde ahora. Los camiones y los buses "
                                                "siguen siendo los del mapa."));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    };
