    // The mode "animaciones de archivo": clips out of files of the internet (.glb, .fbx, .bvh) for what people do (ffi
    // clips/). The files are in assets/animaciones (ours) and in the user's own folder beside the preferences; one click
    // adds one and gives its clips to what their names say. Off: nothing is read and everybody moves as the game has it.
    struct Clips {
        enum : int { kActs = 10 }; // (a class inside a function has no static members; ffi clips/mod.rs, Act)
        struct One {
            std::string file, name; // file: path, UTF-8; empty: as the game has it
        };
        struct Known {
            std::string file, shown, name;
            int act = -1;
        };
        bool on = false, listed = false;
        std::array<One, kActs> use;
        std::vector<Known> known;
        std::string said;
        std::atomic<int> reading{0};
        std::atomic<bool> fresh{false}; // the poses many share are to be made anew
    } clips;
    const auto clips_path = []() { return options::editor_ui_prefs_path().parent_path(); };
    const auto clips_u8 = [](const std::filesystem::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); };
    const auto clips_ours = []() -> std::filesystem::path {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::error_code ec;
        for (const auto& d : {std::filesystem::path(exe).parent_path(), std::filesystem::path(OMSI_F4_SOURCE_DIR)})
            if (std::filesystem::is_directory(d / "assets" / "animaciones", ec)) return d / "assets" / "animaciones";
        return {};
    };
    // what is in a file, added to the list; how many. `said`: why not
    const auto clips_read = [&](const std::filesystem::path& file) -> int {
        std::vector<char> buf(64 * 1024);
        const std::string path = clips_u8(file);
        const int n = oo_clips_read(path.c_str(), buf.data(), buf.size());
        if (n <= 0) {
            clips.said = clips_u8(file.filename()) + ": " + buf.data();
            return 0;
        }
        std::istringstream in(buf.data());
        for (std::string l; std::getline(in, l);) {
            const auto a = l.find('|'), b = a == std::string::npos ? a : l.find('|', a + 1);
            if (b == std::string::npos) continue;
            const std::string name = l.substr(b + 1);
            clips.known.push_back({path, name + "  (" + clips_u8(file.filename()) + ", " + l.substr(a + 1, b - a - 1) + " s)", name, std::atoi(l.c_str())});
        }
        return n;
    };
    const auto clips_list = [&]() {
        clips.known.clear();
        for (const auto& d : {clips_ours(), clips_path() / "animaciones"}) {
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(d, ec))
                if (e.is_regular_file(ec)) {
                    const auto x = e.path().extension().wstring();
                    if (_wcsicmp(x.c_str(), L".glb") == 0 || _wcsicmp(x.c_str(), L".gltf") == 0 || _wcsicmp(x.c_str(), L".fbx") == 0 || _wcsicmp(x.c_str(), L".bvh") == 0) (void)clips_read(e.path());
                }
        }
        clips.listed = true;
    };
    // what is chosen given to the people, off the frame (a file can be some megabytes)
    const auto clips_send = [&]() {
        oo_clips_on(clips.on ? 1 : 0);
        if (!clips.on) {
            clips.fresh = true;
            return;
        }
        ++clips.reading;
        omsi::JobSystem::global().submit([&c = clips, use = clips.use]() {
            for (int k = 0; k < Clips::kActs; ++k) (void)oo_clips_set(k, use[k].file.empty() ? nullptr : use[k].file.c_str(), use[k].name.c_str());
            --c.reading;
            c.fresh = true;
        });
    };
    const auto clips_save = [&]() {
        std::ofstream f(clips_path() / "feditor_animaciones.txt", std::ios::trunc);
        f << "modo=" << (clips.on ? 1 : 0) << "\n";
        for (int k = 0; k < Clips::kActs; ++k) f << k << "=" << clips.use[k].file << "|" << clips.use[k].name << "\n";
    };
    // the first time: ours, for everything they have
    const auto clips_first = [&]() {
        if (!clips.listed) clips_list();
        const std::string ours = clips_u8(clips_ours());
        for (const auto& k : clips.known)
            if (k.act >= 0 && k.act < Clips::kActs && clips.use[k.act].file.empty() && !ours.empty() && k.file.starts_with(ours)) clips.use[k.act] = {k.file, k.name};
    };
    {
        std::ifstream f(clips_path() / "feditor_animaciones.txt");
        for (std::string l; std::getline(f, l);) {
            const auto eq = l.find('=');
            if (eq == std::string::npos) continue;
            if (l.starts_with("modo=")) clips.on = l[eq + 1] == '1';
            else if (const int k = std::atoi(l.c_str()); k >= 0 && k < Clips::kActs)
                if (const auto bar = l.find('|', eq); bar != std::string::npos) clips.use[k] = {l.substr(eq + 1, bar - eq - 1), l.substr(bar + 1)};
        }
        if (const char* e = std::getenv("FEDITOR_CLIPS"); e && *e) { // (test: 0 off, 1 on with ours)
            clips.on = *e == '1';
            if (clips.on) clips_first();
        }
        if (clips.on) clips_send();
    }
    auto clips_frame = [&]() {
        if (clips.fresh.exchange(false)) people_clear(); // (made again as they are needed)
    };
    clip_options_ref = [&]() {
        namespace i18n = omsi::ui::i18n;
        bool changed = false;
        const auto tip = [](const char* text) {
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", text);
        };
        ImGui::PushID("clips");
        if (ImGui::Checkbox(i18n::tr_lit("Animaciones de archivo"), &clips.on)) {
            if (clips.on && std::all_of(clips.use.begin(), clips.use.end(), [](const auto& u) { return u.file.empty(); })) clips_first();
            changed = true;
        }
        tip(i18n::tr_lit("La gente se mueve con animaciones bajadas de internet en vez de las de OMSI. Ya trae algunas."));
        if (clips.on) {
            if (!clips.listed) clips_list();
            if (ImGui::Button(i18n::tr_lit("Añadir animaciones…"))) {
                wchar_t picked[MAX_PATH * 4]{};
                OPENFILENAMEW o{};
                o.lStructSize = sizeof(o);
                o.hwndOwner = GetActiveWindow();
                o.lpstrFilter = L"*.fbx; *.glb; *.gltf; *.bvh\0*.fbx;*.glb;*.gltf;*.bvh\0";
                o.lpstrFile = picked;
                o.nMaxFile = MAX_PATH * 4;
                o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (GetOpenFileNameW(&o)) {
                    std::error_code ec;
                    const std::filesystem::path from = picked, to = clips_path() / "animaciones" / from.filename();
                    std::filesystem::create_directories(to.parent_path(), ec);
                    if (!std::filesystem::equivalent(from, to, ec)) std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
                    const std::string path = clips_u8(to);
                    std::erase_if(clips.known, [&](const auto& k) { return k.file == path; });
                    const std::size_t before = clips.known.size();
                    clips.said.clear();
                    if (const int n = clips_read(to); n > 0) {
                        int given = 0;
                        std::array<bool, Clips::kActs> has{};
                        for (std::size_t i = before; i < clips.known.size(); ++i)
                            if (const auto& k = clips.known[i]; k.act >= 0 && k.act < Clips::kActs && !std::exchange(has[k.act], true)) clips.use[k.act] = {k.file, k.name}, ++given;
                        char t[256];
                        std::snprintf(t, sizeof(t), i18n::tr_lit("%d animaciones en el archivo, %d puestas por su nombre. Las demás se eligen abajo."), n, given);
                        clips.said = t, changed = true;
                    } else
                        std::filesystem::remove(to, ec);
                }
            }
            tip(i18n::tr_lit("Un archivo .fbx (Mixamo), .glb o .bvh con una persona. Se copia y se usa según su nombre: walk, run, idle, sit, wave…"));
            ImGui::SameLine();
            if (ImGui::Button("Mixamo")) ShellExecuteW(nullptr, L"open", L"https://www.mixamo.com", nullptr, nullptr, SW_SHOWNORMAL);
            tip(i18n::tr_lit("Gratis con una cuenta de Adobe. Bajar como FBX, \"In Place\" donde se pueda."));
            ImGui::SameLine();
            if (ImGui::Button("Quaternius")) ShellExecuteW(nullptr, L"open", L"https://quaternius.com/packs/universalanimationlibrary.html", nullptr, nullptr, SW_SHOWNORMAL);
            tip(i18n::tr_lit("Gratis y sin cuenta (CC0)."));
            if (clips.reading > 0) ImGui::TextDisabled("%s", i18n::tr_lit("Cargando…"));
            else if (!clips.said.empty()) ImGui::TextWrapped("%s", clips.said.c_str());
            const char* const acts[Clips::kActs] = {i18n::tr_lit("Caminar"), i18n::tr_lit("Correr"), i18n::tr_lit("Esperar parado"), i18n::tr_lit("Ir sentado"), i18n::tr_lit("Hablar"),
                                                    i18n::tr_lit("Usar el teléfono"), i18n::tr_lit("Saludar o pedir que pares"), i18n::tr_lit("Cambiar una rueda"), i18n::tr_lit("Llevar algo"), i18n::tr_lit("Silla de ruedas")};
            for (int k = 0; k < Clips::kActs; ++k) {
                auto& u = clips.use[k];
                ImGui::PushID(k);
                ImGui::SetNextItemWidth(260.f);
                if (ImGui::BeginCombo(acts[k], u.file.empty() ? i18n::tr_lit("La de OMSI") : u.name.c_str())) {
                    if (ImGui::Selectable(i18n::tr_lit("La de OMSI"), u.file.empty())) u = {}, changed = true;
                    for (std::size_t i = 0; i < clips.known.size(); ++i) {
                        const auto& c = clips.known[i];
                        ImGui::PushID(static_cast<int>(i));
                        if (ImGui::Selectable(c.shown.c_str(), c.file == u.file && c.name == u.name)) u = {c.file, c.name}, changed = true;
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::PopID();
            }
        }
        ImGui::PopID();
        if (changed) clips_save(), clips_send();
    };
