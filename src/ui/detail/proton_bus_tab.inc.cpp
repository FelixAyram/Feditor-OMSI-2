// The "Buses" tab of the Proton Bus window (proton_window.cpp, which includes this inside its own namespace): a bus from one
// game to the other, with what passes and what is lost said before doing it.

struct BusTab {
    int way = 0;                      // 0 from Proton to OMSI, 1 the other way
    std::vector<pb::BusFile> list[2];
    std::future<std::vector<pb::BusFile>> reading[2];
    bool asked_list[2]{};
    fs::path list_of;                 // the mods folder list[0] is of
    fs::path pick;
    pb::BusLook look;
    std::future<pb::BusLook> looking;
    fs::path looking_at;
    char find[64]{}, name[64]{};
    bool sounds = true, manual = false, zip = true;
    int job_way = 0;
};
BusTab& bus_tab() {
    static BusTab t;
    return t;
}

void bus_choose(const pb::BusFile& b) {
    auto& t = bus_tab();
    t.pick = b.file, t.look = {};
    std::snprintf(t.name, sizeof(t.name), "%s", pb::clean_name(path_utf8(b.file.stem())).c_str());
}

void draw_bus_tab(bool busy) {
    auto& s = st();
    auto& t = bus_tab();
    ImGui::BeginDisabled(busy);
    const int was = t.way;
    ImGui::RadioButton(tr_lit("De Proton Bus a OMSI"), &t.way, 0);
    ImGui::SameLine();
    ImGui::RadioButton(tr_lit("De OMSI a Proton Bus"), &t.way, 1);
    ImGui::EndDisabled();
    if (was != t.way) t.pick.clear(), t.look = {}, t.name[0] = 0;
    const auto way = static_cast<std::size_t>(t.way);
    const auto root = omsi_root_for_merge();
    draw_mods(busy);
    if (t.list_of != s.mods && !t.reading[0].valid()) t.asked_list[0] = false;
    if (!t.asked_list[way] && !t.reading[way].valid()) {
        t.asked_list[way] = true;
        if (t.way) t.reading[1] = std::async(std::launch::async, [root] { return pb::list_omsi_buses(root); });
        else t.list_of = s.mods, t.reading[0] = std::async(std::launch::async, [d = s.mods] { return pb::list_proton_buses(d); });
    }
    for (auto& r : t.reading)
        if (r.valid() && r.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                t.list[&r - t.reading] = r.get();
            } catch (const std::exception&) { // (a folder that cannot be read: no buses)
            }
        }
    ImGui::SetNextItemWidth(260.f);
    ImGui::InputTextWithHint("##find_bus", tr_lit("Buscar…"), t.find, sizeof(t.find));
    ImGui::BeginChild("##buses", ImVec2(0.f, 150.f), ImGuiChildFlags_Borders);
    if (t.reading[way].valid()) ImGui::TextUnformatted(tr_lit("Buscando buses…"));
    else if (t.list[way].empty()) ImGui::TextWrapped("%s", t.way ? tr_lit("No hay buses en la carpeta Vehicles.") : tr_lit("En esa carpeta no hay buses de Proton."));
    const auto low = [](std::string x) {
        for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    const auto want = low(t.find);
    int id = 0;
    for (const auto& b : t.list[way]) {
        ++id;
        if (!want.empty() && low(b.name).find(want) == std::string::npos && low(path_utf8(b.file.filename())).find(want) == std::string::npos) continue;
        ImGui::PushID(id);
        if (ImGui::Selectable(b.name.c_str(), t.pick == b.file) && !busy) bus_choose(b);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_utf8(b.file).c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    // what would become of it
    if (!t.looking.valid() && !t.pick.empty() && t.look.name.empty() && t.look.why.empty()) {
        t.looking_at = t.pick;
        if (t.way) t.looking = std::async(std::launch::async, [root, p = t.pick] { return pb::look_omsi_bus(root, p); });
        else t.looking = std::async(std::launch::async, [p = t.pick] { return pb::look_proton_bus(p); });
    }
    if (t.looking.valid() && t.looking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        pb::BusLook l;
        try {
            l = t.looking.get();
        } catch (const std::exception& e) {
            l.why = e.what();
        }
        if (t.looking_at == t.pick) {
            t.look = std::move(l);
            if (t.look.name.empty() && t.look.why.empty()) t.look.name = path_utf8(t.pick.stem());
        }
    }
    if (!t.pick.empty() && t.looking.valid()) ImGui::TextUnformatted(tr_lit("Mirando el bus…"));
    else if (!t.pick.empty() && !t.look.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", t.look.why.c_str());
        ImGui::PopStyleColor();
    } else if (!t.pick.empty()) {
        ImGui::TextColored(theme::rgb(theme::success), "%s", tr_lit("Se lleva:"));
        for (const auto& n : t.look.passes) ImGui::BulletText("%s", n.c_str());
        if (!t.look.lost.empty()) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Se pierde:"));
        for (const auto& n : t.look.lost) ImGui::BulletText("%s", n.c_str());
    }
    ImGui::SetNextItemWidth(300.f);
    ImGui::InputText(tr_lit("Nombre de la carpeta nueva"), t.name, sizeof(t.name));
    ImGui::Checkbox(tr_lit("Sonidos"), &t.sounds);
    if (!t.way && t.look.ok && t.look.can_manual) {
        ImGui::SameLine();
        ImGui::Checkbox(tr_lit("Caja manual"), &t.manual);
    }
    ImGui::Checkbox(tr_lit("Guardar también en un .zip para compartir, con un léeme"), &t.zip);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_utf8(pb::default_bus_zip_dir()).c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
    ImGui::TextWrapped("%s", tr_lit("El bus sigue siendo de su autor: para publicarlo hace falta su permiso. Lo que está protegido no se abre."));
    ImGui::PopStyleColor();
    const auto nm = pb::clean_name(t.name);
    std::error_code ec;
    const bool there = !nm.empty() && !busy && !(bus_job && s.job && s.job->done && s.job->ok) &&
                       (t.way ? [&] {
                           auto f = nm.substr(0, 48); // (as the converter names it)
                           std::replace(f.begin(), f.end(), ' ', '_');
                           return fs::exists(s.mods / "buses" / f, ec) || fs::exists(s.mods / "buses" / (f + ".ini"), ec);
                       }()
                              : fs::exists(root / "Vehicles" / nm, ec));
    if (there) ImGui::TextColored(theme::rgb(theme::warning), "%s", tr_lit("Ya existe una carpeta con ese nombre: elegí otro."));
    ImGui::BeginDisabled(busy || !t.look.ok || t.looking.valid() || nm.empty() || there || root.empty() || (t.way && s.mods.empty()));
    if (ImGui::Button(t.way ? tr_lit("Convertir a Proton Bus") : tr_lit("Convertir a OMSI"), ImVec2(-1.f, 32.f))) {
        if (t.way) {
            pb::BusExportOptions o;
            o.omsi_root = root, o.bus = t.pick, o.mods_dir = s.mods, o.name = nm, o.sounds = t.sounds;
            if (t.zip) o.zip_dir = pb::default_bus_zip_dir();
            start(true, [o](pb::Progress& p) { pb::run_bus_export(o, p); });
        } else {
            pb::BusImportOptions o;
            o.omsi_root = root, o.ini = t.pick, o.folder = nm, o.sounds = t.sounds, o.manual = t.manual || t.look.manual;
            if (t.zip) o.zip_dir = pb::default_bus_zip_dir();
            start(false, [o](pb::Progress& p) { pb::run_bus_import(o, p); });
        }
        bus_job = true, t.job_way = t.way;
    }
    ImGui::EndDisabled();
    if (!bus_job || !s.job || t.job_way != t.way) return;
    auto& p = *s.job;
    std::lock_guard<std::mutex> lk(p.mu);
    ImGui::Separator();
    if (!p.done) {
        ImGui::TextWrapped("%s", p.stage.c_str());
        ImGui::ProgressBar(p.frac, ImVec2(-1.f, 0.f));
        if (ImGui::Button(tr_lit("Detener"))) p.cancel = true;
        return;
    }
    if (!p.ok) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning));
        ImGui::TextWrapped("%s", p.cancel ? tr_lit("Cancelado") : p.error.c_str());
        ImGui::PopStyleColor();
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::success));
    ImGui::TextWrapped("%s", t.job_way ? tr_lit("Listo: el bus ya está en Proton Bus.") : tr_lit("Listo: el bus ya está en OMSI, en la lista de vehículos."));
    ImGui::PopStyleColor();
    for (const auto& n : p.notes) ImGui::BulletText("%s", n.c_str());
    if (ImGui::Button(tr_lit("Abrir carpeta"))) ShellExecuteW(nullptr, L"open", p.out.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (!p.zip.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Abrir la carpeta del .zip"))) ShellExecuteW(nullptr, L"open", p.zip.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        ImGui::TextWrapped("%s", path_utf8(p.zip).c_str());
    }
}
