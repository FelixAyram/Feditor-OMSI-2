// Google 3D del tile > Exportar malla (.obj): the button, the star question (once ever on this PC, never in the way of
// the export), the folder, the overwrite question and the progress. The work is in app/earth3d_export.cpp.
struct G3ExportUi {
    enum class Step { None, Star, Pick, Picking, Overwrite };
    // Windows' folder window runs on a thread of its own: on the editor's, everything stood still while it was open, and
    // for good when it opened behind or a program that adds itself to it hung.
    struct Asked {
        std::optional<std::filesystem::path> folder;
        std::atomic<bool> done{false};
    };
    std::shared_ptr<Asked> asked;
    Step step = Step::None;
    app::earth3d::Exporter exporter;
    app::earth3d::StarCount before, after;
    bool star_shown = false; // (this run, in case the note of it cannot be written)
    bool star_checked = false;
    bool in_map = false;     // the folder chosen was the map's
    bool shown = false;      // a result to tell
    std::filesystem::path folder;
};
static G3ExportUi s_g3x;

auto g3_export_name = [&]() { return app::earth3d::export_name(omsi::path_utf8(map::live_map_dir_from_folder(cfg.global.root).filename())); };

auto g3_export_in_map = [&](const std::filesystem::path& f) {
    if (app::earth3d::path_inside(f, cfg.global.root)) return true;
    return cfg.workspace && (app::earth3d::path_inside(f, cfg.workspace->original_dir) ||
                             app::earth3d::path_inside(f, cfg.workspace->actual_dir));
};

auto g3_export_start = [&](const std::filesystem::path& folder) {
    app::earth3d::ExportJob j;
    j.parts = s_g3.kept;
    j.folder = folder;
    j.name = g3_export_name();
    j.rot_deg = geo_settings.g3_rot_deg; // (as g3_world)
    j.dx = geo_settings.g3_off_e;
    j.dy = geo_settings.g3_off_n;
    j.dz = s_g3.href + s_g3.offset + geo_settings.g3_off_z;
    j.anchor_x = s_g3.ax;
    j.anchor_y = s_g3.ay;
    j.lat = s_g3.req_lat;
    j.lon = s_g3.req_lon;
    s_g3x.shown = s_g3x.exporter.start(std::move(j)) || s_g3x.shown;
};

// In the Google 3D window.
auto draw_g3_export_section = [&]() {
    using omsi::ui::i18n::tr_lit;
    using Kind = app::earth3d::ExportState::Kind;
    const auto es = s_g3x.exporter.state();
    if (es.kind == Kind::Running) {
        ImGui::ProgressBar(es.progress, ImVec2(-90.f, 0.f));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar##g3export"), ImVec2(-1.f, 0.f))) s_g3x.exporter.cancel();
    } else {
        ImGui::BeginDisabled(s_g3.kept.empty() || s_g3x.step != G3ExportUi::Step::None);
        const bool nothing = s_g3.kept.empty();
        if (ImGui::Button((std::string(nothing ? tr_lit("Exportar malla: primero bajá el 3D") : tr_lit("Exportar malla (.obj)")) + "###g3export").c_str(), ImVec2(-1.f, 0.f))) {
            s_g3x.shown = s_g3x.in_map = false;
            if (!s_g3x.star_shown && !app::earth3d::star_asked()) {
                s_g3x.star_shown = true;
                app::earth3d::set_star_asked();
                s_g3x.before.start();
                s_g3x.step = G3ExportUi::Step::Star;
            } else {
                s_g3x.step = G3ExportUi::Step::Pick;
            }
        }
        ImGui::EndDisabled();
        omsi::ui::guide_mark("g3_export");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", nothing ? tr_lit("Está apagado porque todavía no hay nada para guardar: tocá «Bajar 3D del tile actual», esperá a que aparezca y volvé acá.") : tr_lit("Guarda lo que ya está en la escena (.obj, .mtl y las fotos), en metros y con Z hacia arriba, para abrirlo en Blender u otro programa. No baja nada más."));
    }
    ImGui::TextWrapped("%s", tr_lit("Las imágenes y el 3D son de Google. Solo uso personal y educativo, como referencia: no los redistribuyas ni los incluyas en mapas publicados."));
    if (s_g3x.in_map)
        ImGui::TextWrapped("%s", tr_lit("Elegí una carpeta fuera del mapa: así el 3D de Google no se publica con él por error."));
    if (!s_g3x.shown || es.kind == Kind::Running || es.kind == Kind::Idle) return;
    if (es.kind == Kind::Done) {
        ImGui::TextWrapped(tr_lit("Exportado: %zu partes."), es.parts);
        if (es.no_photo) ImGui::TextWrapped(tr_lit("%zu partes quedaron sin foto: bajá el 3D otra vez y repetí."), es.no_photo);
        if (ImGui::Button(tr_lit("Abrir la carpeta##g3export")))
            ShellExecuteW(nullptr, L"open", es.folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (es.kind == Kind::Cancelled) {
        ImGui::TextWrapped("%s", tr_lit("Exportación cancelada, no quedó nada a medias."));
    } else {
        ImGui::TextWrapped("%s", tr_lit("No se pudo exportar. Fijate si hay espacio en el disco y si se puede escribir en esa carpeta."));
        if (!es.detail.empty()) ImGui::TextWrapped("%s", es.detail.c_str());
    }
};

// Every frame, with the Google 3D window open or not.
auto draw_g3_export_dialogs = [&]() {
    using omsi::ui::i18n::tr_lit;
    using Step = G3ExportUi::Step;

    // (test: FEDITOR_TEST_G3EXPORT=<folder>, with OMSI_GOOGLE3D=1: exports once the whole mesh is in, without questions)
    static const wchar_t* s_test = _wgetenv(L"FEDITOR_TEST_G3EXPORT");
    if (s_test && *s_test) {
        static int s_still = 0;
        s_still = !s_g3.loader.busy() && s_g3.pending.empty() && !s_g3.kept.empty() ? s_still + 1 : 0;
        if (s_still >= 60) {
            const std::filesystem::path f = s_test;
            s_test = nullptr;
            if (g3_export_in_map(f)) omsi::log::warn("G3_EXPORT ok=0 error=the folder is inside the map");
            else g3_export_start(f);
        }
    }

    auto begin = [&](const std::string& title, bool* open) {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float w = ImGui::GetFontSize() * 27.f;
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.4f), ImGuiCond_Appearing,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, vp->Size.y));
        return ImGui::Begin(title.c_str(), open,
                            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    };

    if (s_g3x.step == Step::Star) {
        bool open = true, go = false;
        if (begin(std::string(tr_lit("¿Una estrella para Feditor?")) + "###feditor_g3_star", &open)) {
            ImGui::TextWrapped("%s", tr_lit("Feditor es gratis. Si te sirve, una estrella en GitHub ayuda a que más gente lo encuentre. Es opcional y se pregunta una sola vez: la exportación sigue igual."));
            ImGui::Spacing();
            const int b = s_g3x.before.value();
            if (s_g3x.before.busy()) ImGui::TextDisabled("%s", tr_lit("Leyendo las estrellas del proyecto..."));
            else if (b >= 0) ImGui::Text(tr_lit("Estrellas ahora: %d"), b);
            else ImGui::TextDisabled("%s", tr_lit("Ahora no se pudo leer la cuenta de estrellas, no pasa nada."));
            const bool checking = s_g3x.star_checked && s_g3x.after.busy();
            bool thanked = false;
            if (checking) {
                ImGui::TextDisabled("%s", tr_lit("Contando otra vez, tarda unos segundos..."));
            } else if (s_g3x.star_checked) {
                const int a = s_g3x.after.value();
                thanked = b >= 0 && a > b;
                if (thanked) ImGui::TextWrapped(tr_lit("¡Gracias! Estrellas: %d -> %d"), b, a);
                else if (a >= 0) ImGui::TextWrapped(tr_lit("¡Gracias por el apoyo! La cuenta dice %d: GitHub a veces tarda en actualizarla, o la estrella ya estaba de antes."), a);
                else ImGui::TextWrapped("%s", tr_lit("¡Gracias por el apoyo! No se pudo leer la cuenta (sin conexión o límite de GitHub), no pasa nada."));
            }
            ImGui::Spacing();
            const float gap = ImGui::GetStyle().ItemSpacing.x, bw = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
            if (s_g3x.star_checked && !checking) {
                if (ImGui::Button(tr_lit("Seguir con la exportación"), ImVec2(-1.f, 0.f))) go = true;
            } else {
                if (ImGui::Button(tr_lit("Dar una estrella"), ImVec2(bw, 0.f)))
                    ShellExecuteW(nullptr, L"open", L"https://github.com/FelixAyram/Feditor-OMSI-2", nullptr, nullptr, SW_SHOWNORMAL);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr_lit("Abre la página del proyecto en GitHub."));
                ImGui::SameLine(0.f, gap);
                ImGui::BeginDisabled(checking || s_g3x.before.busy());
                if (ImGui::Button(tr_lit("Ya la di"), ImVec2(bw, 0.f))) {
                    s_g3x.star_checked = true;
                    s_g3x.after.start(b);
                }
                ImGui::EndDisabled();
                if (ImGui::Button(tr_lit("Seguir sin estrella"), ImVec2(-1.f, 0.f))) go = true;
            }
        }
        ImGui::End();
        if (go || !open) s_g3x.step = Step::Pick; // (closing it does not stop the export either)
    } else if (s_g3x.step == Step::Pick) {
        s_g3x.asked = std::make_shared<G3ExportUi::Asked>();
        s_g3x.step = Step::Picking;
        std::thread([a = s_g3x.asked, over = glfwGetWin32Window(window)] {
            a->folder = app::earth3d::pick_export_folder(over);
            a->done = true;
        }).detach();
    } else if (s_g3x.step == Step::Picking && s_g3x.asked && s_g3x.asked->done) {
        const auto f = s_g3x.asked->folder;
        s_g3x.asked.reset();
        s_g3x.step = Step::None;
        if (f && !s_g3.kept.empty()) {
            s_g3x.folder = *f;
            s_g3x.in_map = g3_export_in_map(*f);
            if (s_g3x.in_map) panel.imgui_state().google3d_open = true;
            else if (app::earth3d::export_exists(*f, g3_export_name(), s_g3.kept.size())) s_g3x.step = Step::Overwrite;
            else g3_export_start(*f);
        }
    } else if (s_g3x.step == Step::Overwrite) {
        bool open = true;
        if (begin(std::string(tr_lit("Ya hay una exportación ahí")) + "###feditor_g3_over", &open)) {
            ImGui::TextWrapped("%s", tr_lit("En esa carpeta ya hay una exportación de este mapa. ¿Reemplazarla?"));
            ImGui::TextDisabled("%s", omsi::wide_to_utf8(s_g3x.folder.native()).c_str());
            ImGui::Spacing();
            if (ImGui::Button(tr_lit("Reemplazar##g3export"))) {
                s_g3x.step = Step::None;
                if (!s_g3.kept.empty()) g3_export_start(s_g3x.folder);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Elegir otra carpeta##g3export"))) s_g3x.step = Step::Pick;
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Cancelar##g3export"))) open = false;
        }
        ImGui::End();
        if (!open) s_g3x.step = Step::None;
    }
};
