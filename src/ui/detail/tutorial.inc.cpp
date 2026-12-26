// The guided tour (Ayuda > Tutorial guiado): short lessons that open what they talk about and point at it, each to be
// done again whenever wanted. The bubble and the frame are the guide's of news_window.inc.cpp (Try::Lesson), which
// includes this. Which ones were done is kept with the settings (gfx.tutorial_done, a bit for each id).

struct Lesson {
    int id; // its bit in gfx.tutorial_done: never reused
    const char* title;
    const char* text;
    int tab; // the tool tab whose "?" starts it, -1 = none
    std::vector<Step> steps;
};

inline const char* const kPanel = "###Editor OMSI";

inline void open_tab(const MapEditorImGuiArgs& a, EditorTool t) { a.panel->queue_imgui_tool_tab(static_cast<int>(t)); }
inline void open_settings(const MapEditorImGuiArgs& a, int page) {
    a.panel->imgui_state().options_editor_open = true;
    g_settings_page_request = page;
}

inline std::vector<Lesson> lessons() {
    using i18n::tr_lit;
    using A = const MapEditorImGuiArgs&;
    std::vector<Lesson> v;
    v.push_back({0, tr_lit("Moverte por el mapa"), tr_lit("Girar, acercar, viajar y ver el mapa a pie."), -1,
                 {{"", "", tr_lit("Girá la vista arrastrando con el botón del medio (la rueda apretada). Probalo ahora."), nullptr},
                  {"", "", tr_lit("Acercá y alejá arrastrando con el botón derecho, hacia arriba o hacia abajo."), nullptr},
                  {"", "", tr_lit("Un clic derecho corto sobre el suelo te lleva a ese lugar. Así se viaja por el mapa."), nullptr},
                  {"menu_view", "", tr_lit("Con F7 bajás a la calle y caminás con W A S D. Otra vez F7 para salir. También está en este menú."), nullptr}}});
    v.push_back({1, tr_lit("La pantalla"), tr_lit("Qué hay en cada parte de la ventana."), -1,
                 {{"", "##tool_bar", tr_lit("Estas pestañas son las herramientas: objetos, calles (splines), terreno, tráfico y horarios."), nullptr},
                  {"", kPanel, tr_lit("Acá aparece lo de la herramienta elegida: la lista para elegir y los datos de lo que seleccionaste."), nullptr},
                  {"menu_tools", "", tr_lit("Acá están las herramientas especiales: cruces, mallas, materiales y más."), nullptr},
                  {"menu_view", "", tr_lit("Qué se ve: hora, clima, caminos, tráfico, Street View y pantalla completa."), nullptr},
                  {"menu_help", "", tr_lit("Este tutorial se repite cuando quieras desde acá. En la barra de herramientas, el botón ? explica la pestaña abierta."), nullptr}}});
    v.push_back({2, tr_lit("Objetos"), tr_lit("Poner, mover, girar, copiar y borrar."), static_cast<int>(EditorTool::Object),
                 {{"tab_tool1", "", tr_lit("Esta es la pestaña de objetos: casas, árboles, carteles, semáforos."), nullptr, [](A a) { open_tab(a, EditorTool::Object); }},
                  {"", kPanel, tr_lit("Buscá uno por nombre y elegilo. Con N aparece en el mapa y lo ubicás con el mouse; un clic lo deja."), nullptr},
                  {"", "", tr_lit("Un clic izquierdo selecciona un objeto. G lo mueve, R lo gira y Z cambia la altura mientras lo movés."), nullptr},
                  {"", "", tr_lit("Ctrl+C y Ctrl+V copian y pegan, Supr borra, Ctrl+Z deshace. Esc cancela lo que estés haciendo."), nullptr}}});
    v.push_back({3, tr_lit("Calles y veredas (splines)"), tr_lit("Trazar una calle, continuarla y cortarla."), static_cast<int>(EditorTool::Spline),
                 {{"tab_tool2", "", tr_lit("Las calles, veredas, vías y cordones son splines. Se editan en esta pestaña."), nullptr, [](A a) { open_tab(a, EditorTool::Spline); }},
                  {"", kPanel, tr_lit("Elegí una de la lista: la miniatura muestra sus carriles. Con N empezás a trazarla en el mapa."), nullptr},
                  {"", "", tr_lit("Seleccioná una calle y arrastrá sus puntas para cambiar el largo y la curva. Con Ctrl se engancha al carril de otra."), nullptr},
                  {"", kPanel, tr_lit("Abajo están los números exactos: largo, radio, pendiente e inclinación. Ctrl+R corta la calle en dos."), nullptr}}});
    v.push_back({4, tr_lit("Cruces"), tr_lit("Unir calles con veredas, semáforos y caminos."), -1,
                 {{"", "", tr_lit("Seleccioná dos o más calles que terminen cerca, con Ctrl y clic."), nullptr, [](A a) { open_tab(a, EditorTool::Spline); }},
                  {"menu_tools", "", tr_lit("Después abrí este menú y elegí Crear cruce / rotonda. Se arma con veredas, cordones y caminos."), nullptr},
                  {"", kPanel, tr_lit("Para cambiarlo más tarde, hacé clic en el cruce y tocá Editar cruce. Ahí también se ajustan los semáforos."), nullptr}}});
    v.push_back({5, tr_lit("Terreno y agua"), tr_lit("Subir, bajar, pintar el suelo y crear agua."), static_cast<int>(EditorTool::Terrain),
                 {{"tab_tool3", "", tr_lit("Acá se cambia la altura del suelo, se pinta y se agrega agua."), nullptr, [](A a) { open_tab(a, EditorTool::Terrain); }},
                  {"", kPanel, tr_lit("Elegí Subir o Bajar y mantené el clic sobre el suelo. La rueda del mouse cambia el tamaño del pincel."), nullptr},
                  {"", kPanel, tr_lit("La solapa Capas pinta pasto, tierra o asfalto. La solapa Agua crea ríos y lagos."), nullptr}}});
    v.push_back({6, tr_lit("Foto aérea y alturas"), tr_lit("Ver la foto del lugar real debajo del mapa."), static_cast<int>(EditorTool::Tile),
                 {{"tile_photo", kPanel, tr_lit("Elegí de dónde sale la foto aérea y bajala. Sirve de guía para calcar las calles."), nullptr, [](A a) { open_tab(a, EditorTool::Tile); }},
                  {"", kPanel, tr_lit("Más abajo se bajan las alturas reales del terreno. Hace falta que el mapa tenga coordenadas del mundo real."), nullptr}}});
    v.push_back({7, tr_lit("Tráfico"), tr_lit("Autos, caminos y reglas."), static_cast<int>(EditorTool::TrafficRules),
                 {{"menu_view", "", tr_lit("Con Tráfico IA, en este menú, los autos circulan mientras editás. Rails path muestra los caminos que siguen."), nullptr},
                  {"tab_tool4", kPanel, tr_lit("En esta pestaña se pintan reglas: qué vehículos pasan por un carril y qué prioridad tiene."), nullptr, [](A a) { open_tab(a, EditorTool::TrafficRules); }}}});
    v.push_back({8, tr_lit("Líneas y horarios"), tr_lit("Recorridos, viajes y salidas."), static_cast<int>(EditorTool::TracksTrips),
                 {{"tab_tool5", "", tr_lit("Acá se arman los recorridos y horarios de los colectivos."), nullptr, [](A a) { open_tab(a, EditorTool::TracksTrips); }},
                  {"", kPanel, tr_lit("Un track es el camino, un trip es ese camino con sus paradas, y una línea junta los trips con sus horas de salida."), nullptr}}});
    v.push_back({9, tr_lit("Mapa desde una línea"), tr_lit("Crear un mapa entero desde una línea de colectivo real."), -1,
                 {{"menu_maps", "", tr_lit("Está en este menú, junto con crear y explorar mapas."), nullptr},
                  {"route_search", "###feditor_route", tr_lit("Elegí el país y después buscá la línea por número o por nombre. Seguí los pasos hasta generar."), nullptr, [](A) { map_hub::open_route_import(); }}}});
    v.push_back({10, tr_lit("Manejar un bus"), tr_lit("Ponerlo en el mapa, arrancar, cámaras y suspensión."), -1,
                 {{"menu_buses", "", tr_lit("Con este botón ponés buses, elegís cuál manejar, los movés y los quitás."), nullptr},
                  {"", "###buses_window", tr_lit("Tocá Agregar bus y elegí uno. Aparece donde estás mirando y arranca solo."), nullptr, [](A a) { a.panel->imgui_state().buses_window = true; }},
                  {"", "", tr_lit("Se maneja con las teclas de OMSI: 8 acelera, 2 frena, 4 y 6 doblan (teclado numérico) o las flechas. Con O se maneja con el mouse."), nullptr},
                  {"", "", tr_lit("F1 a F4 cambian la cámara, P pausa y Esc vuelve al editor. El bus queda donde lo dejaste."), nullptr}}});
    v.push_back({11, tr_lit("Gráficos y rendimiento"), tr_lit("Que se vea bien y ande fluido en tu PC."), -1,
                 {{"quality_auto", "###feditor_settings", tr_lit("Este botón elige la calidad que le conviene a tu PC."), nullptr, [](A a) { open_settings(a, 0); }},
                  {"speed_test", "###feditor_settings", tr_lit("Y esta prueba recorre el mapa unos 25 segundos para medirlo de verdad."), nullptr},
                  {"perf_button", "", tr_lit("Tocando los FPS ves cuánto trabajan el procesador y la placa de video."), nullptr}}});
    v.push_back({12, tr_lit("Guardar y compartir"), tr_lit("Guardar los cambios, volver atrás y pasarle el mapa a alguien."), -1,
                 {{"menu_file", "", tr_lit("Ctrl+S guarda los cambios. En este menú también está Empaquetar mapa, que junta todo en un .zip para compartir."), nullptr},
                  {"menu_maps", "", tr_lit("Los puntos de restauración, en este menú, te dejan volver a una versión anterior del mapa."), nullptr}}});
    return v;
}

inline void start_lesson(const MapEditorImGuiArgs& args, int id) {
    stop_guide();
    g.tour_open = g.open = false;
    g.guide = Try::Lesson;
    g.lesson = id;
    g.step = g.lost = 0;
    g.entered = -1;
    (void)args;
}

// Ayuda > Tutorial guiado
inline void open_tour() {
    stop_guide();
    g.tour_open = g.tour_focus = true;
}

inline void draw_tour(const MapEditorImGuiArgs& args) {
    auto& gfx = args.panel->imgui_state().gfx;
    const auto all = lessons();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    if (g.tour_focus) ImGui::SetNextWindowFocus(), g.tour_focus = false;
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fs * 40.f, (std::min)(fs * 42.f, vp->Size.y - 60.f)), ImGuiCond_Appearing);
    int start = -1;
    if (ImGui::Begin((std::string(i18n::tr_lit("Tutorial guiado")) + "###feditor_tour").c_str(), &g.tour_open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextWrapped("%s", i18n::tr_lit("Lecciones cortas que te muestran en pantalla dónde tocar. Hacelas en orden o elegí la que necesites, y repetilas cuando quieras."));
        ImGui::Spacing();
        int first = -1;
        for (const auto& l : all)
            if (first < 0 && !(gfx.tutorial_done >> l.id & 1)) first = l.id;
        if (first >= 0) {
            if (primary_button(gfx.tutorial_done ? i18n::tr_lit("Seguir donde quedé") : i18n::tr_lit("Empezar desde el principio"))) start = first;
        } else {
            ImGui::TextUnformatted(i18n::tr_lit("Ya hiciste todas las lecciones."));
        }
        ImGui::Spacing();
        if (ImGui::BeginChild("##lessons", ImVec2(0.f, -ImGui::GetFrameHeightWithSpacing() - 4.f))) {
            for (const auto& l : all) {
                const bool done = gfx.tutorial_done >> l.id & 1;
                ImGui::PushID(l.id);
                const float bw = fs * 7.f, y = ImGui::GetCursorPosY();
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const ImVec2 c(p.x + fs * 0.7f, p.y + fs * 1.1f);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (done) {
                    const ImU32 col = ImGui::GetColorU32(theme::rgb(theme::accent));
                    dl->AddCircleFilled(c, fs * 0.5f, col, 20);
                    const ImVec2 tick[3] = {ImVec2(c.x - fs * 0.22f, c.y), ImVec2(c.x - fs * 0.05f, c.y + fs * 0.18f), ImVec2(c.x + fs * 0.24f, c.y - fs * 0.16f)};
                    dl->AddPolyline(tick, 3, ImGui::GetColorU32(theme::rgb(theme::crust)), 0, 2.f);
                } else {
                    dl->AddCircle(c, fs * 0.5f, ImGui::GetColorU32(theme::rgb(theme::muted)), 20, 1.5f);
                }
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + fs * 1.9f);
                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - bw - fs);
                ImGui::TextUnformatted(l.title);
                ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
                ImGui::TextUnformatted(l.text);
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
                ImGui::EndGroup();
                const float y1 = ImGui::GetCursorPosY();
                ImGui::SetCursorPos(ImVec2(ImGui::GetContentRegionMax().x - bw, y + fs * 0.3f));
                if (ImGui::Button(done ? i18n::tr_lit("Repetir") : i18n::tr_lit("Empezar"), ImVec2(bw, 0.f))) start = l.id;
                ImGui::SetCursorPosY((std::max)(y1, ImGui::GetCursorPosY()));
                ImGui::Dummy(ImVec2(1.f, fs * 0.2f)); // (a cursor moved with nothing after it is an error to ImGui)
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (ImGui::Button(i18n::tr_lit("Cerrar##news"))) g.tour_open = false;
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(i18n::tr_lit("Lo encontrás siempre en Ayuda > Tutorial guiado."));
        ImGui::PopStyleColor();
    }
    ImGui::End();
    if (start >= 0) start_lesson(args, start);
}
