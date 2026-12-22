// "Abrir .sco / .sli" and "Escanear carpeta": the picker with the search. Included by map_editor_imgui_panel.cpp.
// Nothing here reads the disk: the list comes from asset_search (worker threads), also while typing.

namespace catalog_picker_ui {

inline std::string kb(std::uint64_t n) {
    char b[32]{};
    if (n < 1024 * 1024) std::snprintf(b, sizeof(b), "%.0f KB", (std::max)(1.0, static_cast<double>(n) / 1024.0));
    else std::snprintf(b, sizeof(b), "%.1f MB", static_cast<double>(n) / (1024.0 * 1024.0));
    return b;
}

// small folder / file mark in front of a row
inline void mark(ImDrawList* dl, ImVec2 p, float h, bool dir) {
    const float w = h * 0.86f, y0 = p.y + h * 0.18f, y1 = p.y + h * 0.82f;
    if (dir) {
        const ImU32 c = ImGui::GetColorU32(theme::rgb(theme::accent));
        dl->AddRectFilled(ImVec2(p.x, y0), ImVec2(p.x + w * 0.45f, y1), c, 2.f);
        dl->AddRectFilled(ImVec2(p.x, y0 + h * 0.10f), ImVec2(p.x + w, y1), c, 2.f);
    } else {
        const ImU32 c = ImGui::GetColorU32(theme::rgb(theme::muted));
        dl->AddRect(ImVec2(p.x + w * 0.14f, y0), ImVec2(p.x + w * 0.76f, y1), c, 2.f, 0, 1.4f);
    }
}

inline void spinner(ImDrawList* dl, ImVec2 c, float r) {
    const float t = static_cast<float>(ImGui::GetTime());
    dl->AddCircle(c, r, IM_COL32(255, 255, 255, 40), 0, 3.f);
    dl->PathArcTo(c, r, t * 5.f, t * 5.f + 2.2f, 16);
    dl->PathStroke(ImGui::GetColorU32(theme::rgb(theme::accent)), 0, 3.f);
}

} // namespace catalog_picker_ui

void catalog_browser_draw_modal(EditorSidePanelImGuiState& st, const MapEditorImGuiArgs& args) {
    namespace as = omsi::ui::asset_search;
    if (!st.catalog_browser_open) return;
    const bool spline = st.catalog_browser_spline;

    ImGui::OpenPopup("###CatalogBrowser");
    ImGui::SetNextWindowSize(ImVec2(1080.f, 640.f), ImGuiCond_Appearing);
    const std::string title = std::string(st.catalog_browser_scan_dir ? i18n::tr_lit("Escanear carpeta de tipos")
                                                                      : i18n::tr_lit("Abrir .sco / .sli")) +
                              "###CatalogBrowser";
    if (!ImGui::BeginPopupModal(title.c_str(), &st.catalog_browser_open, ImGuiWindowFlags_NoCollapse)) return;
    const bool appearing = ImGui::IsWindowAppearing();
    constexpr float kCb3dW = 400.f;
    ImGui::BeginChild("##cb_main", ImVec2(-kCb3dW - 10.f, 0.f), ImGuiChildFlags_None);

    static std::filesystem::path s_root[2], s_root_of[2];
    const std::size_t kind = spline ? 1 : 0;
    if (s_root[kind].empty() || s_root_of[kind] != args.omsi_root) {
        s_root[kind] = catalog_browser_start_dir(args.omsi_root, spline);
        s_root_of[kind] = args.omsi_root;
    }
    if (st.catalog_browser_cwd.empty()) st.catalog_browser_cwd = s_root[kind];
    // a folder outside OMSI's (typed or remembered) is searched on its own
    std::filesystem::path root = s_root[kind];
    {
        const auto c = st.catalog_browser_cwd.lexically_normal().native(), r = root.lexically_normal().native();
        const bool inside = c.size() >= r.size() && _wcsnicmp(c.c_str(), r.c_str(), r.size()) == 0 &&
                            (c.size() == r.size() || c[r.size()] == L'\\' || c[r.size()] == L'/');
        if (!inside) root = st.catalog_browser_cwd;
    }

    // --- what a pick does
    bool close = false;
    auto pick = [&](const std::filesystem::path& p) {
        const bool sco = catalog_path_ext_ci(p, ".sco"), sli = catalog_path_ext_ci(p, ".sli");
        if (!sco && !sli) return;
        if (st.catalog_browser_to_spray) {
            if (!sco) return;
            if (st.spray_categories.empty()) st.spray_categories.push_back({i18n::tr_lit("Pasto"), {}, true, false});
            const int ci = (std::clamp)(st.spray_active_category, 0, static_cast<int>(st.spray_categories.size()) - 1);
            auto& cat = st.spray_categories[static_cast<std::size_t>(ci)];
            bool dup = false;
            for (const auto& it : cat.items)
                if (it.path == p) dup = true;
            if (!dup) cat.items.push_back({p, omsi::path_text(p.filename()), true, 1.f});
            save_editor_docks(st);
            st.catalog_browser_to_spray = false;
        } else if (st.catalog_browser_to_replace) {
            EditorSidePanelState rev{};
            rev.group_replace_apply = true;
            rev.group_replace_path = p;
            rev.group_replace_spline = sli;
            fire(*args.panel, rev);
            st.catalog_browser_to_replace = false;
        } else if (args.catalog_on_file_picked) {
            args.catalog_on_file_picked(p, spline);
        } else {
            return;
        }
        as::note_use(p, spline);
        close = true;
    };
    auto go = [&](const std::filesystem::path& d) {
        st.catalog_browser_cwd = d.lexically_normal();
        st.catalog_browser_selected.clear();
        st.catalog_browser_filter[0] = '\0';
    };

    // --- search
    if (appearing) ImGui::SetKeyboardFocusHere();
    const float refresh_w = ImGui::CalcTextSize(i18n::tr_lit("Actualizar")).x + ImGui::GetStyle().FramePadding.x * 2.f;
    ImGui::SetNextItemWidth(-refresh_w - 8.f);
    const bool enter = ImGui::InputTextWithHint("##cfil",
                                                spline ? i18n::tr_lit("Buscar .sli o carpeta...") : i18n::tr_lit("Buscar .sco o carpeta..."),
                                                st.catalog_browser_filter, IM_ARRAYSIZE(st.catalog_browser_filter),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    if (!ImGui::IsItemActive() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("%s", i18n::tr_lit("Busca por nombre de archivo y de carpeta. Varias palabras: tienen que estar todas.\n"
                                             "Enter abre el primer resultado."));
    ImGui::SameLine(0.f, 8.f);
    if (ImGui::Button(i18n::tr_lit("Actualizar"))) as::refresh(root);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        ImGui::SetTooltip("%s", i18n::tr_lit("Vuelve a leer las carpetas (si acabas de instalar objetos)."));

    // --- folders used most
    {
        static std::vector<std::filesystem::path> s_top[2];
        static double s_top_at[2] = {-10.0, -10.0};
        if (appearing || ImGui::GetTime() - s_top_at[kind] > 5.0) {
            s_top[kind] = as::top_folders(spline, 8);
            s_top_at[kind] = ImGui::GetTime();
        }
        const auto& top = s_top[kind];
        if (!top.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(i18n::tr_lit("Más usadas"));
            ImGui::PopStyleColor();
            const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            for (std::size_t i = 0; i < top.size(); ++i) {
                const std::string lab = path_utf8(top[i].filename());
                const float w = ImGui::CalcTextSize(lab.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.f;
                if (i == 0 || ImGui::GetItemRectMax().x + 5.f + w < right) ImGui::SameLine(0.f, i == 0 ? 8.f : 5.f);
                else break; // one row
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Button(lab.c_str())) go(top[i]);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", path_utf8(top[i]).c_str());
                ImGui::PopID();
            }
        }
    }

    // --- where we are: every folder of the path is a button
    {
        if (ImGui::ArrowButton("##cb_up", ImGuiDir_Up) && st.catalog_browser_cwd.has_parent_path())
            go(st.catalog_browser_cwd.parent_path());
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", i18n::tr_lit("Carpeta de arriba"));
        static bool s_edit = false;
        static char s_buf[1024]{};
        ImGui::SameLine(0.f, 6.f);
        if (s_edit) {
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::InputText("##cb_path", s_buf, sizeof(s_buf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                const std::filesystem::path p(omsi::utf8_to_wide(s_buf));
                std::error_code ec;
                if (std::filesystem::is_directory(p, ec)) go(p);
                s_edit = false;
            } else if (ImGui::IsItemDeactivated()) {
                s_edit = false;
            }
        } else {
            std::vector<std::filesystem::path> parts;
            const auto top = root.lexically_normal();
            for (auto p = st.catalog_browser_cwd.lexically_normal();; p = p.parent_path()) {
                parts.push_back(p);
                if (parts.size() > 12 || p.native().size() <= top.native().size() || !p.has_relative_path()) break;
            }
            for (std::size_t i = parts.size(); i-- > 0;) {
                ImGui::PushID(static_cast<int>(i));
                const auto nm = path_utf8(parts[i].filename());
                if (ImGui::SmallButton(nm.empty() ? path_utf8(parts[i]).c_str() : nm.c_str())) go(parts[i]);
                ImGui::PopID();
                ImGui::SameLine(0.f, 3.f);
                if (i > 0) {
                    ImGui::TextDisabled(">");
                    ImGui::SameLine(0.f, 3.f);
                }
            }
            if (ImGui::SmallButton("...##cb_edit")) {
                s_edit = true;
                std::snprintf(s_buf, sizeof(s_buf), "%s", path_utf8(st.catalog_browser_cwd).c_str());
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", i18n::tr_lit("Escribir una ruta"));
        }
    }

    // --- the answer
    as::Query q;
    q.root = root;
    q.cwd = st.catalog_browser_cwd;
    q.text = st.catalog_browser_filter;
    q.spline = spline;
    q.sort = st.catalog_browser_sort;
    q.desc = st.catalog_browser_sort_desc;
    bool pending = false;
    const auto res = as::query(q, pending);
    const auto stat = as::status(root);
    const bool typing = q.text.find_first_not_of(" \t") != std::string::npos;

    {
        const char* sort_labs[] = {typing ? i18n::tr_lit("Relevancia") : i18n::tr_lit("Nombre"), i18n::tr_lit("Fecha"),
                                   i18n::tr_lit("Tamano")};
        ImGui::SetNextItemWidth(140.f);
        ImGui::Combo("##cb_sort", &st.catalog_browser_sort, sort_labs, 3);
        ImGui::SameLine();
        ImGui::Checkbox(i18n::tr_lit("Invertir"), &st.catalog_browser_sort_desc);
        ImGui::SameLine(0.f, 14.f);
        ImGui::AlignTextToFramePadding();
        if (stat.scanning && stat.usable && stat.fraction >= 0.f)
            ImGui::TextDisabled(i18n::tr_lit("%d resultados  -  actualizando %d %%"), static_cast<int>(res->total),
                                static_cast<int>(stat.fraction * 100.f));
        else if (res->total > res->hits.size())
            ImGui::TextDisabled(i18n::tr_lit("%d resultados, los primeros %d"), static_cast<int>(res->total),
                                static_cast<int>(res->hits.size()));
        else
            ImGui::TextDisabled(i18n::tr_lit("%d resultados"), static_cast<int>(res->total));
    }

    // the first time the folders are read (minutes on an HDD): say so, with what is found already usable
    if (stat.scanning && stat.fraction < 0.f) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::rgb(theme::surface));
        ImGui::BeginChild("##cb_load", ImVec2(-1.f, 58.f), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        catalog_picker_ui::spinner(ImGui::GetWindowDrawList(), ImVec2(p.x + 16.f, p.y + 19.f), 12.f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 42.f);
        ImGui::BeginGroup();
        ImGui::Text(i18n::tr_lit("Preparando el buscador: %d carpetas, %d archivos"), static_cast<int>(stat.dirs),
                    static_cast<int>(stat.files));
        ImGui::TextDisabled("%s", i18n::tr_lit("Solo la primera vez. Podes buscar mientras tanto."));
        ImGui::EndGroup();
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    if (ImGui::BeginChild("cat_rows", ImVec2(-1.f, -ImGui::GetFrameHeightWithSpacing() - 4.f), true)) {
        const float h = ImGui::GetTextLineHeight();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        std::filesystem::path go_to;
        static std::string s_last_text;
        if (s_last_text != q.text) { // a new search starts at the top
            s_last_text = q.text;
            ImGui::SetScrollY(0.f);
        }
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(res->hits.size()));
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& it = res->hits[static_cast<std::size_t>(i)];
                ImGui::PushID(i);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float full = ImGui::GetContentRegionAvail().x;
                if (ImGui::Selectable("##row", it.path == st.catalog_browser_selected, ImGuiSelectableFlags_AllowDoubleClick)) {
                    if (it.dir) {
                        go_to = it.path;
                    } else {
                        st.catalog_browser_selected = it.path;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !st.catalog_browser_scan_dir) pick(it.path);
                    }
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", path_utf8(it.path).c_str());
                catalog_picker_ui::mark(dl, p, h, it.dir);
                const ImVec2 tp(p.x + h + 6.f, p.y);
                dl->AddText(tp, ImGui::GetColorU32(ImGuiCol_Text), it.name.c_str());
                const float name_end = tp.x + ImGui::CalcTextSize(it.name.c_str()).x + 14.f;
                std::string right;
                if (it.dir) right = it.files ? std::to_string(it.files) + (spline ? " .sli" : " .sco") : std::string();
                else if (it.size) right = catalog_picker_ui::kb(it.size);
                const float rx = p.x + full - ImGui::CalcTextSize(right.c_str()).x;
                const ImU32 dim = ImGui::GetColorU32(theme::rgb(theme::muted));
                if (!right.empty() && rx > name_end) dl->AddText(ImVec2(rx, p.y), dim, right.c_str());
                if (!it.where.empty() && rx - 14.f > name_end) {
                    dl->PushClipRect(ImVec2(name_end, p.y), ImVec2(rx - 14.f, p.y + h + 4.f), true);
                    dl->AddText(ImVec2(name_end, p.y), dim, it.where.c_str());
                    dl->PopClipRect();
                }
                ImGui::PopID();
            }
        }
        if (res->hits.empty()) {
            const char* m = pending || (stat.scanning && !stat.usable) ? i18n::tr_lit("Buscando...")
                            : typing                                   ? i18n::tr_lit("Nada con ese nombre.")
                                                                       : i18n::tr_lit("Esta carpeta no tiene archivos de este tipo.");
            ImGui::TextDisabled("%s", m);
        }
        if (!go_to.empty()) go(go_to);
    }
    ImGui::EndChild();

    // Enter waits for the answer to what was typed
    static bool s_enter_wait = false;
    if (appearing) s_enter_wait = false;
    if (enter) s_enter_wait = true;
    if (s_enter_wait && !pending) {
        s_enter_wait = false;
        const as::Hit* f = nullptr;
        for (const auto& x : res->hits)
            if (!x.dir && !st.catalog_browser_scan_dir) {
                f = &x;
                break;
            }
        if (f) pick(f->path);
        else if (!res->hits.empty()) go(res->hits.front().path);
    }

    const bool file_sel = !st.catalog_browser_selected.empty();
    if (st.catalog_browser_scan_dir) {
        if (primary_button(i18n::tr_lit("Escanear esta carpeta"))) {
            if (st.catalog_browser_to_spawn_random) {
                st.spawn_random_folder = st.catalog_browser_cwd;
                rebuild_spawn_random_folder_pool(st);
                st.spawn_random = true;
                st.spawn_random_mode = 2;
                if (args.panel) {
                    args.panel->set_status(i18n::tr_lit("Generar al azar: ") + std::to_string(st.spawn_random_folder_pool.size()) +
                                           i18n::tr_lit(" SCO en carpeta"));
                    EditorSidePanelState ev{};
                    ev.save_ui_settings = true;
                    fire(*args.panel, ev);
                }
                st.catalog_browser_to_spawn_random = false;
                close = true;
            } else if (st.catalog_browser_to_spray) {
                if (st.spray_categories.empty()) st.spray_categories.push_back({i18n::tr_lit("Pasto"), {}, true, false});
                const int ci = (std::clamp)(st.spray_active_category, 0, static_cast<int>(st.spray_categories.size()) - 1);
                auto& cat = st.spray_categories[static_cast<std::size_t>(ci)];
                std::unordered_set<std::wstring> have;
                for (const auto& e : cat.items) have.insert(e.path.native());
                int added = 0;
                for (const auto& p : catalog_sco_under(st.catalog_browser_cwd, 5000)) {
                    if (!have.insert(p.native()).second) continue;
                    cat.items.push_back({p, omsi::path_text(p.filename()), true, 1.f});
                    ++added;
                }
                save_editor_docks(st);
                if (args.panel)
                    args.panel->set_status(i18n::tr_lit("Aerosol: +") + std::to_string(added) + i18n::tr_lit(" SCO desde carpeta"));
                st.catalog_browser_to_spray = false;
                close = true;
            } else if (args.catalog_on_dir_picked) {
                args.catalog_on_dir_picked(st.catalog_browser_cwd, spline);
                as::note_use(st.catalog_browser_cwd / L"x", spline);
                close = true;
            }
        }
    } else {
        ImGui::BeginDisabled(!file_sel);
        if (primary_button(i18n::tr_lit("Abrir"))) pick(st.catalog_browser_selected);
        ImGui::EndDisabled();
    }
    ImGui::SameLine();
    if (ImGui::Button(i18n::tr_lit("Cancelar"))) {
        st.catalog_browser_to_spray = false;
        st.catalog_browser_to_spawn_random = false;
        st.catalog_browser_to_replace = false;
        close = true;
    }
    if (close) {
        st.catalog_browser_open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndChild();

    // right column: the selected .sco / .sli in live 3D (drag to orbit, wheel to zoom)
    ImGui::SameLine(0.f, 10.f);
    ImGui::BeginChild("##cb_3d", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
    if (file_sel && !st.catalog_browser_scan_dir) {
        if (ImFont* tf = ui_font_strong()) ImGui::PushFont(tf);
        ImGui::TextUnformatted(omsi::path_text(st.catalog_browser_selected.filename()).c_str());
        if (ui_font_strong()) ImGui::PopFont();
        Preview3DItem pi{};
        pi.path = st.catalog_browser_selected;
        pi.spline = spline;
        pi.length = spline ? 24.f : 20.f;
        preview3d_set(g_p3d_browser, omsi::path_text(pi.path.filename()), {pi});
        const ImVec2 av = ImGui::GetContentRegionAvail();
        preview3d_canvas(g_p3d_browser, args.omsi_root, ImVec2(av.x, av.y - ImGui::GetTextLineHeightWithSpacing()));
        ImGui::TextDisabled("%d tris  -  %s", g_p3d_browser.ntris, i18n::tr_lit("arrastrar: girar  rueda: zoom  der: mover"));
    } else {
        const ImVec2 av = ImGui::GetContentRegionAvail();
        const char* msg = st.catalog_browser_scan_dir ? i18n::tr_lit("Elegi una carpeta para escanear")
                                                      : i18n::tr_lit("Elegi un archivo para verlo en 3D");
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::SetCursorPos(ImVec2((std::max)(8.f, (av.x - ts.x) * 0.5f), av.y * 0.45f));
        ImGui::TextDisabled("%s", msg);
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}
