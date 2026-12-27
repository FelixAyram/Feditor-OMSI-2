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

// What is ticked: files, and folders that go in whole. It stays while going from folder to folder and from one search
// to the next, until it is added or the window is closed.
struct Ticked {
    std::filesystem::path path;
    std::string name;
    bool dir = false;
    int files = 1;
};
struct Basket {
    std::vector<Ticked> v;
    std::unordered_set<std::wstring> keys;
    int rev = 0;                   // goes up with each change
    std::filesystem::path anchor;  // Shift + click: from here
    bool maps = false;             // "De otro mapa" page
    bool to_maps = false;          // the window opens on it
    std::filesystem::path map_dir; // the map looked at there (empty: the list of maps)
    std::string map_name;

    static std::wstring key(const std::filesystem::path& p) {
        std::wstring k = p.native();
        for (auto& c : k) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
        return k;
    }
    bool has(const std::filesystem::path& p) const { return !v.empty() && keys.count(key(p)) != 0; }
    void set(const Ticked& t, bool on) {
        auto k = key(t.path);
        if (on == (keys.count(k) != 0)) return;
        ++rev;
        if (on) {
            keys.insert(std::move(k));
            v.push_back(t);
        } else {
            keys.erase(k);
            std::erase_if(v, [&](const Ticked& x) { return key(x.path) == k; });
        }
    }
    int files() const {
        int n = 0;
        for (const auto& t : v) n += t.files;
        return n;
    }
    void clear() {
        v.clear();
        keys.clear();
        ++rev;
    }
    void reset(bool on_maps) {
        clear();
        anchor.clear();
        map_dir.clear();
        map_name.clear();
        maps = to_maps = on_maps;
    }
};
inline Basket& basket() {
    static Basket b;
    return b;
}

} // namespace catalog_picker_ui

// "De otro mapa": the maps of the game, and what the chosen one uses.
template <class Row, class Click, class All, class Pick>
void catalog_browser_maps_page(EditorSidePanelImGuiState& st, const MapEditorImGuiArgs& args, bool spline, bool appearing,
                               Row&& draw_row, Click&& tick_click, All&& tick_all, Pick&& pick) {
    namespace mo = omsi::ui::map_objects;
    auto& bk = catalog_picker_ui::basket();
    const bool in_map = !bk.map_dir.empty();
    if (appearing) ImGui::SetKeyboardFocusHere();
    const float refresh_w = ImGui::CalcTextSize(i18n::tr_lit("Actualizar")).x + ImGui::GetStyle().FramePadding.x * 2.f;
    ImGui::SetNextItemWidth(-refresh_w - 8.f);
    const char* hint = !in_map ? i18n::tr_lit("Buscar mapa...") : spline ? i18n::tr_lit("Buscar .sli o carpeta...") : i18n::tr_lit("Buscar .sco o carpeta...");
    const bool enter = ImGui::InputTextWithHint("##cfil_map", hint, st.catalog_browser_filter, IM_ARRAYSIZE(st.catalog_browser_filter),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine(0.f, 8.f);
    ImGui::BeginDisabled(in_map);
    const bool again = ImGui::Button(i18n::tr_lit("Actualizar"));
    ImGui::EndDisabled();
    // every word has to be in the name or in the folder
    std::vector<std::string> words;
    {
        std::istringstream in(st.catalog_browser_filter);
        for (std::string w; in >> w;) {
            for (auto& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            words.push_back(std::move(w));
        }
    }
    const auto fits = [&](const std::string& a, const std::string& b) {
        std::string t = a + "\n" + b;
        for (auto& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return std::all_of(words.begin(), words.end(), [&](const std::string& w) { return t.find(w) != std::string::npos; });
    };
    const float foot = -ImGui::GetFrameHeightWithSpacing() - 4.f;
    if (!in_map) {
        const auto m = mo::maps(args.omsi_root, again);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", i18n::tr_lit("Elegí un mapa para ver los objetos que usa"));
        if (ImGui::BeginChild("cat_maps", ImVec2(-1.f, foot), true)) {
            bool first = enter;
            for (const auto& r : m.rows) {
                if (!fits(r.name, r.folder)) continue;
                ImGui::PushID(r.folder.c_str());
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float full = ImGui::GetContentRegionAvail().x;
                if (ImGui::Selectable("##map", false) || first) {
                    bk.map_dir = r.dir;
                    bk.map_name = r.name;
                    bk.anchor.clear();
                    st.catalog_browser_filter[0] = '\0';
                    first = false;
                }
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddText(p, ImGui::GetColorU32(ImGuiCol_Text), r.name.c_str());
                const float rx = p.x + full - ImGui::CalcTextSize(r.folder.c_str()).x;
                if (rx > p.x + ImGui::CalcTextSize(r.name.c_str()).x + 14.f)
                    dl->AddText(ImVec2(rx, p.y), ImGui::GetColorU32(theme::rgb(theme::muted)), r.folder.c_str());
                ImGui::PopID();
            }
            if (m.reading) ImGui::TextDisabled("%s", i18n::tr_lit("Buscando..."));
        }
        ImGui::EndChild();
        return;
    }
    if (ImGui::ArrowButton("##cb_maps_back", ImGuiDir_Left)) {
        bk.map_dir.clear();
        bk.anchor.clear();
        st.catalog_browser_selected.clear();
        st.catalog_browser_filter[0] = '\0';
        return;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", i18n::tr_lit("Volver a los mapas"));
    ImGui::SameLine(0.f, 8.f);
    ImGui::AlignTextToFramePadding();
    if (ImFont* tf = ui_font_strong()) ImGui::PushFont(tf);
    ImGui::TextUnformatted(bk.map_name.c_str());
    if (ui_font_strong()) ImGui::PopFont();
    const auto used = mo::used_by(args.omsi_root, bk.map_dir, spline);
    if (!used.items) {
        if (ImGui::BeginChild("cat_map_rows", ImVec2(-1.f, foot), true)) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            catalog_picker_ui::spinner(ImGui::GetWindowDrawList(), ImVec2(p.x + 16.f, p.y + 16.f), 12.f);
            ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 42.f, ImGui::GetCursorPosY() + 8.f));
            ImGui::Text(i18n::tr_lit("Leyendo el mapa: %d de %d tiles"), used.done, used.total);
        }
        ImGui::EndChild();
        return;
    }
    static std::shared_ptr<const std::vector<mo::Item>> s_of;
    static std::string s_text;
    static std::vector<int> s_rows;
    if (s_of != used.items || s_text != st.catalog_browser_filter) {
        s_of = used.items;
        s_text = st.catalog_browser_filter;
        s_rows.clear();
        for (int i = 0; i < static_cast<int>(s_of->size()); ++i)
            if (fits((*s_of)[static_cast<std::size_t>(i)].name, (*s_of)[static_cast<std::size_t>(i)].where)) s_rows.push_back(i);
    }
    const int n = static_cast<int>(s_rows.size());
    const auto item = [&](int i) { // (one whose file is not there cannot be taken: 0 files)
        const auto& x = (*s_of)[static_cast<std::size_t>(s_rows[static_cast<std::size_t>(i)])];
        return catalog_picker_ui::Ticked{x.path, x.name, false, x.missing ? 0 : 1};
    };
    ImGui::PushID("map");
    tick_all(s_rows.data(), n, item);
    ImGui::PopID();
    ImGui::SameLine(0.f, 14.f);
    ImGui::TextDisabled(i18n::tr_lit("%d resultados"), n);
    if (ImGui::BeginChild("cat_map_rows", ImVec2(-1.f, foot), true)) {
        ImGuiListClipper clip;
        clip.Begin(n);
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& x = (*s_of)[static_cast<std::size_t>(s_rows[static_cast<std::size_t>(i)])];
                ImGui::PushID(i);
                const std::string right = x.missing ? std::string(i18n::tr_lit("no está instalado")) : "x" + std::to_string(x.count);
                const int what = draw_row(item(i), x.where, right, x.missing);
                if (!x.missing && tick_click(what, i, n, item)) {
                    if (what == 2) pick(x.path);
                    else st.catalog_browser_selected = x.path;
                }
                ImGui::PopID();
            }
        if (n == 0) ImGui::TextDisabled("%s", words.empty() ? i18n::tr_lit("Este mapa no usa archivos de este tipo.") : i18n::tr_lit("Nada con ese nombre."));
    }
    ImGui::EndChild();
    if (enter && n > 0 && !(*s_of)[static_cast<std::size_t>(s_rows[0])].missing) {
        bk.set(item(0), true);
        st.catalog_browser_filter[0] = '\0';
    }
}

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
    // several at once: for the catalogue and the aerosol ("replace" and the folder pickers take one)
    const bool multi = !st.catalog_browser_scan_dir && !st.catalog_browser_to_replace && !st.catalog_browser_to_spawn_random;
    auto& bk = catalog_picker_ui::basket();
    if (!multi) bk.maps = false;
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
    auto spray_add = [&](const std::vector<std::filesystem::path>& files) {
        if (st.spray_categories.empty()) st.spray_categories.push_back({i18n::tr_lit("Pasto"), {}, true, false});
        const int ci = (std::clamp)(st.spray_active_category, 0, static_cast<int>(st.spray_categories.size()) - 1);
        auto& cat = st.spray_categories[static_cast<std::size_t>(ci)];
        std::unordered_set<std::wstring> have;
        for (const auto& e : cat.items) have.insert(e.path.native());
        int added = 0;
        for (const auto& p : files) {
            if (!catalog_path_ext_ci(p, ".sco") || !have.insert(p.native()).second) continue;
            cat.items.push_back({p, omsi::path_text(p.filename()), true, 1.f});
            ++added;
        }
        save_editor_docks(st);
        st.catalog_browser_to_spray = false;
        return added;
    };
    auto pick = [&](const std::filesystem::path& p) {
        const bool sco = catalog_path_ext_ci(p, ".sco"), sli = catalog_path_ext_ci(p, ".sli");
        if (!sco && !sli) return;
        if (st.catalog_browser_to_spray) {
            if (!sco) return;
            spray_add({p});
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
    // everything ticked, in one go
    auto add_ticked = [&]() {
        std::vector<std::filesystem::path> files, dirs;
        for (const auto& t : bk.v) (t.dir ? dirs : files).push_back(t.path);
        if (files.empty() && dirs.empty()) return;
        std::unordered_set<std::wstring> from; // (each folder counts once for "Mas usadas")
        for (const auto& f : files)
            if (from.size() < 12 && from.insert(f.parent_path().native()).second) as::note_use(f, spline);
        for (const auto& d : dirs) as::note_use(d / L"x", spline);
        if (st.catalog_browser_to_spray) {
            for (const auto& d : dirs) {
                const auto in = catalog_sco_under(d, 5000);
                files.insert(files.end(), in.begin(), in.end());
            }
            const int added = spray_add(files);
            if (args.panel)
                args.panel->set_status(i18n::tr_lit("Aerosol: +") + std::to_string(added) + i18n::tr_lit(" SCO desde carpeta"));
        } else if (args.catalog_on_many_picked) {
            args.catalog_on_many_picked(std::move(files), std::move(dirs), spline);
        } else {
            return;
        }
        bk.clear();
        close = true;
    };
    auto go = [&](const std::filesystem::path& d) {
        st.catalog_browser_cwd = d.lexically_normal();
        st.catalog_browser_selected.clear();
        st.catalog_browser_filter[0] = '\0';
    };

    // one line of a list: tick, mark, name, where it is, and a note on the right.
    // 0 nothing, 1 click, 2 double click, 3 the tick
    auto draw_row = [&](const catalog_picker_ui::Ticked& t, const std::string& where, const std::string& right, bool off) {
        const float h = ImGui::GetTextLineHeight();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        int what = 0;
        bool on = multi && bk.has(t.path);
        if (multi) {
            ImGui::BeginDisabled(off);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
            if (ImGui::Checkbox("##tick", &on)) what = 3;
            ImGui::PopStyleVar();
            ImGui::EndDisabled();
            ImGui::SameLine(0.f, 8.f);
        }
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float full = ImGui::GetContentRegionAvail().x;
        if (ImGui::Selectable("##row", on || t.path == st.catalog_browser_selected, ImGuiSelectableFlags_AllowDoubleClick))
            what = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) ? 2 : 1;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", path_utf8(t.path).c_str());
        catalog_picker_ui::mark(dl, p, h, t.dir);
        const ImU32 dim = ImGui::GetColorU32(theme::rgb(theme::muted));
        const ImVec2 tp(p.x + h + 6.f, p.y);
        dl->AddText(tp, off ? dim : ImGui::GetColorU32(ImGuiCol_Text), t.name.c_str());
        const float name_end = tp.x + ImGui::CalcTextSize(t.name.c_str()).x + 14.f;
        const float rx = p.x + full - ImGui::CalcTextSize(right.c_str()).x;
        if (!right.empty() && rx > name_end) dl->AddText(ImVec2(rx, p.y), dim, right.c_str());
        if (!where.empty() && rx - 14.f > name_end) {
            dl->PushClipRect(ImVec2(name_end, p.y), ImVec2(rx - 14.f, p.y + h + 4.f), true);
            dl->AddText(ImVec2(name_end, p.y), dim, where.c_str());
            dl->PopClipRect();
        }
        return what;
    };
    // what a click on line i of n does (item(k): line k). True: a plain click, for the list to open or show it
    auto tick_click = [&](int what, int i, int n, auto&& item) {
        if (!multi || what == 0) return what != 0;
        const auto t = item(i);
        const auto& io = ImGui::GetIO();
        if (io.KeyShift && !bk.anchor.empty()) {
            for (int j = 0; j < n; ++j) {
                if (item(j).path != bk.anchor) continue;
                for (int k = (std::min)(i, j); k <= (std::max)(i, j); ++k)
                    if (const auto x = item(k); x.files > 0) bk.set(x, true);
                return false;
            }
        }
        bk.anchor = t.path;
        if (what == 3 || io.KeyCtrl) {
            bk.set(t, !bk.has(t.path));
            if (!t.dir) st.catalog_browser_selected = t.path;
            return false;
        }
        if (what == 2 && !t.dir && !bk.v.empty()) { // (with others ticked, a double click is one more, not the only one)
            bk.set(t, true);
            return false;
        }
        return true;
    };
    // "Todos": the tick of every file of a list
    auto tick_all = [&](const void* list, int n, auto&& item) {
        static const void* s_list = nullptr;
        static int s_rev = -1, s_n = -1;
        static int s_files = 0, s_on = 0, s_frame = -1000;
        // (counted again now and then too: a new list can take the place in memory of the last one)
        if (s_list != list || s_rev != bk.rev || s_n != n || ImGui::GetFrameCount() - s_frame > 20) {
            s_frame = ImGui::GetFrameCount();
            s_list = list;
            s_rev = bk.rev;
            s_n = n;
            s_files = s_on = 0;
            for (int i = 0; i < n; ++i) {
                const auto t = item(i);
                if (t.dir || t.files <= 0) continue;
                ++s_files;
                if (bk.has(t.path)) ++s_on;
            }
        }
        bool all = s_files > 0 && s_on == s_files;
        ImGui::BeginDisabled(s_files == 0);
        ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, s_on > 0 && !all);
        if (ImGui::Checkbox((std::string(i18n::tr_lit("Todos")) + "##cb_all").c_str(), &all)) {
            for (int i = 0; i < n; ++i)
                if (const auto t = item(i); !t.dir && t.files > 0) bk.set(t, all);
        }
        ImGui::PopItemFlag();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", i18n::tr_lit("Tilda todos los archivos de esta lista"));
    };

    // --- where from: the folders of the game, or what another map uses
    if (multi) {
        const bool was = bk.maps;
        if (ImGui::BeginTabBar("##cb_from")) {
            if (ImGui::BeginTabItem(i18n::tr_lit("Carpetas"), nullptr, bk.to_maps ? 0 : (appearing ? ImGuiTabItemFlags_SetSelected : 0))) {
                if (!bk.to_maps) bk.maps = false;
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(i18n::tr_lit("De otro mapa"), nullptr, bk.to_maps ? ImGuiTabItemFlags_SetSelected : 0)) {
                bk.maps = true;
                bk.to_maps = false;
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        if (was != bk.maps) {
            st.catalog_browser_filter[0] = '\0';
            bk.anchor.clear();
        }
    }

    if (bk.maps) {
        catalog_browser_maps_page(st, args, spline, appearing, draw_row, tick_click, tick_all, pick);
    } else {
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
    const int n_hits = static_cast<int>(res->hits.size());
    const auto hit = [&](int i) {
        const auto& x = res->hits[static_cast<std::size_t>(i)];
        return catalog_picker_ui::Ticked{x.path, x.name, x.dir, x.dir ? static_cast<int>(x.files) : 1};
    };

    {
        const char* sort_labs[] = {typing ? i18n::tr_lit("Relevancia") : i18n::tr_lit("Nombre"), i18n::tr_lit("Fecha"),
                                   i18n::tr_lit("Tamano")};
        if (multi) {
            tick_all(res.get(), n_hits, hit);
            ImGui::SameLine(0.f, 14.f);
        }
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
                std::string right;
                if (it.dir) right = it.files ? std::to_string(it.files) + (spline ? " .sli" : " .sco") : std::string();
                else if (it.size) right = catalog_picker_ui::kb(it.size);
                const int what = draw_row(hit(i), it.where, right, it.dir && it.files == 0);
                if (tick_click(what, i, n_hits, hit)) {
                    if (it.dir) go_to = it.path;
                    else if (what == 2 && !st.catalog_browser_scan_dir) pick(it.path);
                    else st.catalog_browser_selected = it.path;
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
        if (f && !bk.v.empty()) { // others are ticked already: this one joins them, ready for the next search
            bk.set({f->path, f->name, false, 1}, true);
            st.catalog_browser_selected = f->path;
            st.catalog_browser_filter[0] = '\0';
        } else if (f) {
            pick(f->path);
        } else if (!res->hits.empty()) {
            go(res->hits.front().path);
        }
    }
    } // (folders page)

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
                const int added = spray_add(catalog_sco_under(st.catalog_browser_cwd, 5000));
                if (args.panel)
                    args.panel->set_status(i18n::tr_lit("Aerosol: +") + std::to_string(added) + i18n::tr_lit(" SCO desde carpeta"));
                close = true;
            } else if (args.catalog_on_dir_picked) {
                args.catalog_on_dir_picked(st.catalog_browser_cwd, spline);
                as::note_use(st.catalog_browser_cwd / L"x", spline);
                close = true;
            }
        }
    } else if (multi) {
        const int n = bk.files();
        char lab[96]{};
        if (n > 0) std::snprintf(lab, sizeof(lab), spline ? i18n::tr_lit("Agregar %d splines") : i18n::tr_lit("Agregar %d objetos"), n);
        else std::snprintf(lab, sizeof(lab), "%s", i18n::tr_lit("Agregar"));
        std::strncat(lab, "###cb_add", sizeof(lab) - std::strlen(lab) - 1);
        ImGui::BeginDisabled(n == 0 && !file_sel);
        if (primary_button(lab)) {
            if (n > 0) add_ticked();
            else pick(st.catalog_browser_selected);
        }
        ImGui::EndDisabled();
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
    if (multi) {
        ImGui::SameLine(0.f, 12.f);
        ImGui::AlignTextToFramePadding();
        const char* how = i18n::tr_lit("Tildá varios, o Ctrl / Shift + clic. Una carpeta tildada entra completa.");
        if (ImGui::CalcTextSize(how).x <= ImGui::GetContentRegionAvail().x) {
            ImGui::TextDisabled("%s", how);
        } else { // (long in some languages: cut, it said half of it)
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", how);
        }
    }
    if (close) {
        st.catalog_browser_open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndChild();

    // right column: the selected .sco / .sli in live 3D (drag to orbit, wheel to zoom)
    ImGui::SameLine(0.f, 10.f);
    ImGui::BeginChild("##cb_3d", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders);
    const float ticked_h = multi && !bk.v.empty() ? ImGui::GetContentRegionAvail().y * 0.45f : 0.f;
    const float ticked_y = ImGui::GetCursorPosY() + ImGui::GetContentRegionAvail().y - ticked_h;
    if (file_sel && !st.catalog_browser_scan_dir) {
        if (ImFont* tf = ui_font_strong()) ImGui::PushFont(tf);
        ImGui::TextUnformatted(omsi::path_text(st.catalog_browser_selected.filename()).c_str());
        if (ui_font_strong()) ImGui::PopFont();
        Preview3DItem pi{};
        pi.path = st.catalog_browser_selected;
        pi.spline = spline;
        pi.length = spline ? 24.f : 20.f;
        preview3d_set(g_p3d_browser, omsi::path_text(pi.path.filename()), {pi});
        const ImVec2 av(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - ticked_h);
        preview3d_canvas(g_p3d_browser, args.omsi_root, ImVec2(av.x, av.y - ImGui::GetTextLineHeightWithSpacing()));
        ImGui::TextDisabled("%d tris  -  %s", g_p3d_browser.ntris, i18n::tr_lit("arrastrar: girar  rueda: zoom  der: mover"));
    } else {
        const ImVec2 av(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - ticked_h);
        const char* msg = st.catalog_browser_scan_dir ? i18n::tr_lit("Elegi una carpeta para escanear")
                                                      : i18n::tr_lit("Elegi un archivo para verlo en 3D");
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::SetCursorPos(ImVec2((std::max)(8.f, (av.x - ts.x) * 0.5f), av.y * 0.45f));
        ImGui::TextDisabled("%s", msg);
    }
    if (ticked_h > 0.f) { // what is ticked, from any folder or map
        ImGui::SetCursorPosY(ticked_y + 6.f);
        ImGui::Separator();
        ImGui::AlignTextToFramePadding();
        ImGui::Text(i18n::tr_lit("Elegidos: %d"), bk.files());
        const char* none = i18n::tr_lit("Quitar todos");
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(none).x - ImGui::GetStyle().FramePadding.x * 2.f);
        if (ImGui::Button(none)) bk.clear();
        if (ImGui::BeginChild("##cb_ticked", ImVec2(0.f, 0.f), ImGuiChildFlags_None)) {
            int out = -1;
            ImGuiListClipper clip;
            clip.Begin(static_cast<int>(bk.v.size()));
            while (clip.Step())
                for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                    const auto& t = bk.v[static_cast<std::size_t>(i)];
                    ImGui::PushID(i);
                    if (ImGui::SmallButton("x")) out = i;
                    ImGui::SameLine(0.f, 8.f);
                    if (t.dir) ImGui::Text("%s  (%d)", t.name.c_str(), t.files);
                    else ImGui::TextUnformatted(t.name.c_str());
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", path_utf8(t.path).c_str());
                    ImGui::PopID();
                }
            if (out >= 0) bk.set(catalog_picker_ui::Ticked(bk.v[static_cast<std::size_t>(out)]), false);
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}
