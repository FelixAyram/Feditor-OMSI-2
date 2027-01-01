    // ---------------------------------------------------------------------------------------------------------------
    // Herramientas > Editar bus: the spawned bus's .bus edited live - its cab / passenger / mirror cameras, the
    // bounding box, the axles (suspension) and mass - plus the lights of its model.cfg listed (and tried). The
    // edits act on the running bus at once (cameras, mirrors, box); the physics goes to openOMSI with "Aplicar
    // fisica" (the bus put up again where it stands). Leaving asks whether to write the values to the .bus:
    // the file keeps its encoding (ANSI / UTF-8 / UTF-8 BOM / UTF-16) and line ends, only the changed number
    // lines are rewritten, and a .bak of it is made first.
    // ---------------------------------------------------------------------------------------------------------------
    struct BusEdLight {
        std::string tag;   // [light_enh] / [light_enh_2] / [spotlight] / [interiorlight]
        std::string var;   // the variable that switches it ("" none)
        float pos[3]{};
        float rgb[3]{};
        float size = 0.f;  // size / range
        int line = 0;      // its tag's line in the model.cfg (1-based)
        float pos_orig[3]{}; // as the file has it
        int src = -1;        // a new one: the light (index) it was copied from, written after its block
    };
    // a text file kept as it was written: its encoding, every line's own end
    struct BusEdTextFile {
        int enc = 0; // 0 8-bit (ANSI / UTF-8, kept byte for byte), 1 UTF-8 with BOM, 2 UTF-16LE BOM, 3 UTF-16LE raw
        std::vector<std::string> lines;
        std::vector<char> cr; // the line ended in \r\n
        bool final_eol = true;
    };
    struct BusEditorState {
        bool active = false;
        std::string pending_paint;      // a repaint picked in the tab: put on at the next frame (re-spawn)
        bool pending_save_lights = false; // "Guardar luces": at the next frame (it re-spawns the bus)
        std::string bus_file;           // the bus the snapshot belongs to
        omsi::bus::BusDocument orig;    // the values when the mode was entered / last saved
        omsi::bus::BusDocument applied; // the physics openOMSI runs with now (entered, or the last "Aplicar fisica")
        float bbox[6]{};                // [boundingbox] as written: size x y z, centre x y z
        float bbox_orig[6]{};
        bool has_bbox = false;
        std::vector<BusEdLight> lights;
        int sel_kind = 0; // 1 driver cam, 2 passenger cam, 3 mirror cam, 4 light, 5 axle
        int sel_idx = -1;
        int drag_axis = -1; // the gizmo arrow held (0 x, 1 y, 2 z), -1 none
        int light_test = -1;
        bool show_overlay = true;
        bool ask_close = false; // leaving with changes: the save question is up
        bool ask_save = false;  // "Guardar en .bus" pressed
        std::string msg;
        bool msg_err = false;
    };
    BusEditorState bus_ed;
    bool bus_ed_owns_lmb = false; // the pointer is on a gizmo arrow / a mark: the left button is the bus editor's

    auto bus_ed_read_text = [](const std::filesystem::path& p, BusEdTextFile& out) -> bool {
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;
        std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        out = {};
        std::string text;
        if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE) {
            out.enc = 2;
        } else if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
                   static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF) {
            out.enc = 1;
            text = bytes.substr(3);
        } else {
            // UTF-16LE without BOM: most odd bytes zero in ASCII text
            std::size_t zeros = 0, n = (std::min)(bytes.size(), static_cast<std::size_t>(4096));
            for (std::size_t i = 1; i < n; i += 2) zeros += bytes[i] == 0 ? 1 : 0;
            out.enc = (n >= 8 && zeros * 4 > n) ? 3 : 0;
            if (out.enc == 0) text = std::move(bytes);
        }
        if (out.enc >= 2) {
            const std::size_t start = out.enc == 2 ? 2 : 0;
            std::wstring w;
            w.reserve((bytes.size() - start) / 2);
            for (std::size_t i = start; i + 1 < bytes.size(); i += 2)
                w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(bytes[i]) |
                                                 (static_cast<unsigned char>(bytes[i + 1]) << 8)));
            text = omsi::wide_to_utf8(w);
        }
        std::size_t a = 0;
        while (true) {
            const std::size_t b = text.find('\n', a);
            if (b == std::string::npos) {
                std::string last = text.substr(a);
                if (!last.empty()) {
                    const bool r = last.back() == '\r';
                    if (r) last.pop_back();
                    out.lines.push_back(std::move(last));
                    out.cr.push_back(r ? 1 : 0);
                    out.final_eol = false;
                }
                break;
            }
            std::string ln = text.substr(a, b - a);
            const bool r = !ln.empty() && ln.back() == '\r';
            if (r) ln.pop_back();
            out.lines.push_back(std::move(ln));
            out.cr.push_back(r ? 1 : 0);
            a = b + 1;
        }
        return true;
    };
    auto bus_ed_write_text = [](const std::filesystem::path& p, const BusEdTextFile& t) -> bool {
        std::string text;
        for (std::size_t i = 0; i < t.lines.size(); ++i) {
            text += t.lines[i];
            if (i + 1 < t.lines.size() || t.final_eol) text += t.cr[i] ? "\r\n" : "\n";
        }
        std::string bytes;
        if (t.enc == 1) bytes = "\xEF\xBB\xBF" + text;
        else if (t.enc == 0) bytes = std::move(text);
        else {
            if (t.enc == 2) bytes = "\xFF\xFE";
            const std::wstring w = omsi::utf8_to_wide(text);
            for (const wchar_t c : w) {
                bytes.push_back(static_cast<char>(c & 0xFF));
                bytes.push_back(static_cast<char>((c >> 8) & 0xFF));
            }
        }
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(f);
    };
    auto bus_ed_trim = [](std::string s) {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
        std::size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        return s.substr(i);
    };
    auto bus_ed_num = [&](const std::string& line, float* out) -> bool {
        const std::string t = bus_ed_trim(line);
        if (t.empty()) return false;
        char* end = nullptr;
        const float v = std::strtof(t.c_str(), &end);
        if (end == t.c_str()) return false;
        while (*end == ' ' || *end == '\t') ++end;
        if (*end != 0) return false;
        if (out) *out = v;
        return true;
    };
    auto bus_ed_fmt = [](float v) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(v));
        std::string s(buf);
        if (s.find('.') != std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        if (s == "-0") s = "0";
        return s;
    };

    // the edits written into the .bus's lines: only the number lines whose value changed (the rest stays as written)
    auto bus_ed_apply_to_lines = [&](BusEdTextFile& t, const omsi::bus::BusDocument& d, const float* bbox, int& changed) {
        changed = 0;
        auto set_line = [&](std::size_t idx, float v) {
            if (idx >= t.lines.size()) return;
            float old = 0.f;
            if (!bus_ed_num(t.lines[idx], &old)) return; // (not a number line: left alone)
            if (std::fabs(old - v) <= 1e-5f * (std::max)(1.f, std::fabs(v))) return;
            t.lines[idx] = bus_ed_fmt(v);
            ++changed;
        };
        auto write_cam = [&](std::size_t i, const omsi::bus::BusCamera& c) {
            const float v[7] = {c.pos_x, c.pos_y, c.pos_z, c.rotation_centre_offset, c.fov_deg, c.yaw_deg, c.pitch_deg};
            std::size_t n = 0;
            while (n < 7 && i + 1 + n < t.lines.size() && bus_ed_num(t.lines[i + 1 + n], nullptr)) ++n;
            for (std::size_t k = 0; k < n; ++k) set_line(i + 1 + k, v[k]);
            if (n == 6 && std::fabs(c.pitch_deg) > 1e-4f) { // (the pitch line was left out: added)
                t.lines.insert(t.lines.begin() + static_cast<std::ptrdiff_t>(i + 7), bus_ed_fmt(c.pitch_deg));
                t.cr.insert(t.cr.begin() + static_cast<std::ptrdiff_t>(i + 7), t.cr[i + 6]);
                ++changed;
            }
        };
        std::size_t nd = 0, np = 0, nr = 0, na = 0;
        for (std::size_t i = 0; i < t.lines.size(); ++i) {
            const std::string tag = bus_ed_trim(t.lines[i]);
            if (tag.empty() || tag[0] != '[') continue;
            if (tag == "[add_camera_driver]") {
                if (nd < d.driver_cameras.size()) write_cam(i, d.driver_cameras[nd]);
                ++nd;
            } else if (tag == "[add_camera_pax]") {
                if (np < d.passenger_cameras.size()) write_cam(i, d.passenger_cameras[np]);
                ++np;
            } else if (tag == "[add_camera_reflexion]" || tag == "[add_camera_reflexion_2]") {
                if (nr < d.reflexion_cameras.size()) write_cam(i, d.reflexion_cameras[nr]);
                ++nr;
            } else if (tag == "[boundingbox]" && bbox) {
                for (std::size_t k = 0; k < 6; ++k) set_line(i + 1 + k, bbox[k]);
            } else if (tag == "[set_camera_outside_center]") {
                set_line(i + 1, d.outside_center_x);
                set_line(i + 2, d.outside_center_y);
                set_line(i + 3, d.outside_center_z);
            } else if (tag == "[set_camera_std]") {
                set_line(i + 1, static_cast<float>(d.std_driver_camera_index));
            } else if (tag == "[mass]") {
                set_line(i + 1, d.mass_t);
            } else if (tag == "[schwerpunkt]") {
                set_line(i + 1, d.schwerpunkt_m);
            } else if (tag == "[rollwiderstand]") {
                set_line(i + 1, d.rollwiderstand_N);
            } else if (tag == "[rot_pnt_long]") {
                set_line(i + 1, d.rot_pnt_long_m);
            } else if (tag == "[inv_min_turnradius]") {
                set_line(i + 1, d.inv_min_turnradius);
            } else if (tag == "[newachse]") {
                if (na < d.axles.size()) {
                    const auto& ax = d.axles[na];
                    // (to the next tag: stock .bus files put blank lines and comments between the pairs)
                    for (std::size_t j = i + 1; j + 1 < t.lines.size(); ++j) {
                        const std::string key = bus_ed_trim(t.lines[j]);
                        if (!key.empty() && key[0] == '[') break;
                        float v = 0.f;
                        bool known = true;
                        if (key == "achse_long") v = ax.long_m;
                        else if (key == "achse_maxwidth") v = ax.maxwidth;
                        else if (key == "achse_minwidth") v = ax.minwidth;
                        else if (key == "achse_raddurchmesser") v = ax.raddurchmesser_m;
                        else if (key == "achse_feder") v = ax.feder_kNm;
                        else if (key == "achse_maxforce") v = ax.maxforce_kN;
                        else if (key == "achse_daempfer") v = ax.daempfer;
                        else if (key == "achse_antrieb") v = ax.antrieb ? 1.f : 0.f;
                        else known = false;
                        if (known) {
                            set_line(j + 1, v);
                            ++j;
                        }
                    }
                }
                ++na;
            }
        }
        // cameras added in the editor: new blocks at the end of the file
        const char eol_cr = t.cr.empty() ? 1 : t.cr.front();
        auto add_line = [&](std::string s) {
            t.lines.push_back(std::move(s));
            t.cr.push_back(eol_cr);
        };
        auto append_cams = [&](const char* tag, const std::vector<omsi::bus::BusCamera>& list, std::size_t have) {
            for (std::size_t k = have; k < list.size(); ++k) {
                const auto& c = list[k];
                if (!t.lines.empty() && !t.final_eol) t.final_eol = true;
                add_line("");
                add_line(tag);
                for (const float v : {c.pos_x, c.pos_y, c.pos_z, c.rotation_centre_offset, c.fov_deg, c.yaw_deg, c.pitch_deg})
                    add_line(bus_ed_fmt(v));
                ++changed;
            }
        };
        append_cams("[add_camera_driver]", d.driver_cameras, nd);
        append_cams("[add_camera_pax]", d.passenger_cameras, np);
        append_cams("[add_camera_reflexion]", d.reflexion_cameras, nr);
    };

    // the bus's own .bus path (the u8 text bus_file holds)
    auto bus_ed_path = [&](const std::string& bus_file) -> std::filesystem::path {
        return omsi::is_valid_utf8(bus_file) ? std::filesystem::path(omsi::utf8_to_wide(bus_file))
                                             : std::filesystem::path(bus_file);
    };

    auto bus_ed_load_extra = [&]() {
        // [boundingbox] as written (size x y z, centre x y z) and the model.cfg's lights
        bus_ed.has_bbox = false;
        bus_ed.lights.clear();
        if (!omsi_bus) return;
        const auto lines = omsi::cfg::read_cfg_lines(bus_ed_path(omsi_bus->bus_file));
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (bus_ed_trim(lines[i]) != "[boundingbox]") continue;
            bus_ed.has_bbox = true;
            for (std::size_t k = 0; k < 6; ++k) {
                bus_ed.bbox[k] = 0.f;
                if (i + 1 + k < lines.size()) bus_ed_num(lines[i + 1 + k], &bus_ed.bbox[k]);
            }
            break;
        }
        std::copy(std::begin(bus_ed.bbox), std::end(bus_ed.bbox), std::begin(bus_ed.bbox_orig));
        const auto ml = omsi::cfg::read_cfg_lines(omsi_bus->model.cfg_path);
        for (std::size_t i = 0; i < ml.size(); ++i) {
            const std::string tag = bus_ed_trim(ml[i]);
            if (tag != "[light_enh]" && tag != "[light_enh_2]" && tag != "[spotlight]" && tag != "[interiorlight]") continue;
            BusEdLight L;
            L.tag = tag;
            L.line = static_cast<int>(i) + 1;
            std::vector<float> nums;
            for (std::size_t j = i + 1; j < ml.size() && j < i + 40; ++j) {
                const std::string s = bus_ed_trim(ml[j]);
                if (s.empty() || s[0] == '[') break;
                float v = 0.f;
                if (bus_ed_num(s, &v)) nums.push_back(v);
                else if (L.var.empty()) {
                    L.var = s;
                    if (tag != "[interiorlight]") break; // (light_enh: the variable ends what is read)
                }
            }
            auto n = [&](std::size_t k) { return k < nums.size() ? nums[k] : 0.f; };
            if (tag == "[light_enh]") {
                L.pos[0] = n(0), L.pos[1] = n(1), L.pos[2] = n(2);
                L.rgb[0] = n(3), L.rgb[1] = n(4), L.rgb[2] = n(5);
                L.size = n(6);
            } else if (tag == "[light_enh_2]") {
                L.pos[0] = n(0), L.pos[1] = n(1), L.pos[2] = n(2);
                L.rgb[0] = n(11), L.rgb[1] = n(12), L.rgb[2] = n(13);
                L.size = n(14);
            } else if (tag == "[spotlight]") {
                L.pos[0] = n(0), L.pos[1] = n(1), L.pos[2] = n(2);
                L.rgb[0] = n(6), L.rgb[1] = n(7), L.rgb[2] = n(8);
                L.size = n(9);
            } else { // [interiorlight]: variable, range, r g b, x y z
                L.size = n(0);
                L.rgb[0] = n(1), L.rgb[1] = n(2), L.rgb[2] = n(3);
                L.pos[0] = n(4), L.pos[1] = n(5), L.pos[2] = n(6);
            }
            std::copy(std::begin(L.pos), std::end(L.pos), std::begin(L.pos_orig));
            bus_ed.lights.push_back(std::move(L));
        }
    };

    auto bus_ed_cam_eq = [](const omsi::bus::BusCamera& a, const omsi::bus::BusCamera& b) {
        return a.pos_x == b.pos_x && a.pos_y == b.pos_y && a.pos_z == b.pos_z &&
               a.rotation_centre_offset == b.rotation_centre_offset && a.fov_deg == b.fov_deg && a.yaw_deg == b.yaw_deg &&
               a.pitch_deg == b.pitch_deg;
    };
    auto bus_ed_cams_eq = [&](const std::vector<omsi::bus::BusCamera>& a, const std::vector<omsi::bus::BusCamera>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (!bus_ed_cam_eq(a[i], b[i])) return false;
        return true;
    };
    auto bus_ed_physics_differ = [](const omsi::bus::BusDocument& d, const omsi::bus::BusDocument& o) {
        if (d.mass_t != o.mass_t || d.schwerpunkt_m != o.schwerpunkt_m || d.rollwiderstand_N != o.rollwiderstand_N ||
            d.rot_pnt_long_m != o.rot_pnt_long_m || d.inv_min_turnradius != o.inv_min_turnradius || d.axles.size() != o.axles.size())
            return true;
        for (std::size_t i = 0; i < d.axles.size(); ++i) {
            const auto &a = d.axles[i], &b = o.axles[i];
            if (a.long_m != b.long_m || a.maxwidth != b.maxwidth || a.minwidth != b.minwidth ||
                a.raddurchmesser_m != b.raddurchmesser_m || a.feder_kNm != b.feder_kNm || a.maxforce_kN != b.maxforce_kN ||
                a.daempfer != b.daempfer || a.antrieb != b.antrieb)
                return true;
        }
        return false;
    };
    auto bus_ed_physics_dirty = [&]() { return omsi_bus && bus_ed_physics_differ(omsi_bus->doc, bus_ed.orig); };
    auto bus_ed_dirty = [&]() {
        if (!omsi_bus) return false;
        const auto& d = omsi_bus->doc;
        const auto& o = bus_ed.orig;
        if (!bus_ed_cams_eq(d.driver_cameras, o.driver_cameras) || !bus_ed_cams_eq(d.passenger_cameras, o.passenger_cameras) ||
            !bus_ed_cams_eq(d.reflexion_cameras, o.reflexion_cameras))
            return true;
        if (d.std_driver_camera_index != o.std_driver_camera_index || d.outside_center_x != o.outside_center_x ||
            d.outside_center_y != o.outside_center_y || d.outside_center_z != o.outside_center_z)
            return true;
        for (int k = 0; k < 6; ++k)
            if (bus_ed.bbox[k] != bus_ed.bbox_orig[k]) return true;
        return bus_ed_physics_dirty();
    };
    // lights moved / added (they live in the model.cfg: written by their own button)
    auto bus_ed_lights_dirty = [&]() {
        for (const auto& L : bus_ed.lights)
            if (L.src >= 0 || L.pos[0] != L.pos_orig[0] || L.pos[1] != L.pos_orig[1] || L.pos[2] != L.pos_orig[2]) return true;
        return false;
    };

    auto bus_ed_enter = [&]() {
        if (!omsi_bus) return;
        bus_ed = {};
        bus_ed.active = true;
        bus_ed.bus_file = omsi_bus->bus_file;
        bus_ed.orig = omsi_bus->doc;
        bus_ed.applied = omsi_bus->doc;
        bus_ed_load_extra();
        log::info("bus editor: " + omsi_bus->bus_file + " cams=" + std::to_string(omsi_bus->doc.driver_cameras.size()) + "/" +
                  std::to_string(omsi_bus->doc.passenger_cameras.size()) + "/" +
                  std::to_string(omsi_bus->doc.reflexion_cameras.size()) + " lights=" + std::to_string(bus_ed.lights.size()));
    };
    // undo every live edit (back to the values of the file)
    auto bus_ed_revert = [&]() {
        if (!omsi_bus || omsi_bus->bus_file != bus_ed.bus_file) return;
        auto& d = omsi_bus->doc;
        const bool phys = bus_ed_physics_dirty();
        const auto keep_path = d.bus_path;
        d = bus_ed.orig;
        d.bus_path = keep_path;
        std::copy(std::begin(bus_ed.bbox_orig), std::end(bus_ed.bbox_orig), std::begin(bus_ed.bbox));
        std::erase_if(bus_ed.lights, [](const BusEdLight& L) { return L.src >= 0; });
        for (auto& L : bus_ed.lights) std::copy(std::begin(L.pos_orig), std::end(L.pos_orig), std::begin(L.pos));
        if (bus_ed.sel_kind == 4 && bus_ed.sel_idx >= static_cast<int>(bus_ed.lights.size())) bus_ed.sel_idx = -1;
        (void)phys; // (openOMSI keeps the physics it was put up with; a respawn there was "Aplicar fisica")
    };

    // the box into the document as the loader keeps it (half sizes, centre): collisions and cameras use it at once
    auto bus_ed_bbox_to_doc = [&]() {
        if (!omsi_bus || !bus_ed.has_bbox) return;
        auto& d = omsi_bus->doc;
        d.bbox_half_x = (std::max)(bus_ed.bbox[0], 0.f) * 0.5f;
        d.bbox_half_y = (std::max)(bus_ed.bbox[1], 0.f) * 0.5f;
        d.bbox_half_z = (std::max)(bus_ed.bbox[2], 0.f) * 0.5f;
        d.bbox_center_x = bus_ed.bbox[3];
        d.bbox_offset_y = bus_ed.bbox[4];
        d.bbox_center_z = bus_ed.bbox[5];
    };

    auto bus_ed_save = [&]() -> bool {
        if (!omsi_bus) return false;
        const auto path = bus_ed_path(omsi_bus->bus_file);
        BusEdTextFile t;
        if (!bus_ed_read_text(path, t)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo leer ") + omsi::path_text(path.filename());
            bus_ed.msg_err = true;
            return false;
        }
        int changed = 0;
        bus_ed_apply_to_lines(t, omsi_bus->doc, bus_ed.has_bbox ? bus_ed.bbox : nullptr, changed);
        if (changed == 0) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("Sin cambios que escribir.");
            bus_ed.msg_err = false;
            bus_ed.orig = omsi_bus->doc;
            std::copy(std::begin(bus_ed.bbox), std::end(bus_ed.bbox), std::begin(bus_ed.bbox_orig));
            return true;
        }
        // the .bak first: <file>.bak, or (one there already: the first original is kept) <file>.<time>.bak
        std::error_code ec;
        std::filesystem::path bak = path;
        bak += L".bak";
        if (std::filesystem::exists(bak, ec)) {
            const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm tmv{};
            localtime_s(&tmv, &now);
            wchar_t ts[32];
            std::wcsftime(ts, 32, L".%Y%m%d-%H%M%S.bak", &tmv);
            bak = path;
            bak += ts;
        }
        std::filesystem::copy_file(path, bak, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo crear el .bak (") + ec.message() + omsi::ui::i18n::tr_lit("): no se guardo nada.");
            bus_ed.msg_err = true;
            return false;
        }
        if (!bus_ed_write_text(path, t)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo escribir ") + omsi::path_text(path.filename()) + omsi::ui::i18n::tr_lit(" (el .bak quedo en su lugar).");
            bus_ed.msg_err = true;
            return false;
        }
        static const char* kEnc[] = {"8-bit (ANSI/UTF-8)", "UTF-8 BOM", "UTF-16LE BOM", "UTF-16LE"};
        bus_ed.msg = omsi::ui::i18n::tr_lit("Guardado: ") + std::to_string(changed) + omsi::ui::i18n::tr_lit(" valores en ") + omsi::path_text(path.filename()) + " (" +
                     kEnc[t.enc] + omsi::ui::i18n::tr_lit("), copia en ") + omsi::path_text(bak.filename());
        bus_ed.msg_err = false;
        bus_ed.orig = omsi_bus->doc;
        std::copy(std::begin(bus_ed.bbox), std::end(bus_ed.bbox), std::begin(bus_ed.bbox_orig));
        log::info("bus editor: saved " + std::to_string(changed) + " values to " + omsi::path_text(path) + " enc=" +
                  std::to_string(t.enc) + " bak=" + omsi::path_text(bak));
        return true;
    };

    // the physics (axles, mass) to openOMSI: a copy of the .bus with the edits, next to it (its relative paths
    // hold), the bus put up again from it where it stands, the copy removed
    auto bus_ed_apply_physics = [&]() {
        if (!omsi_bus) return;
        const auto path = bus_ed_path(omsi_bus->bus_file);
        BusEdTextFile t;
        if (!bus_ed_read_text(path, t)) return;
        int changed = 0;
        bus_ed_apply_to_lines(t, omsi_bus->doc, bus_ed.has_bbox ? bus_ed.bbox : nullptr, changed);
        auto tmp = path;
        tmp.replace_filename(path.stem().wstring() + L"~feditor_tmp.bus");
        if (!bus_ed_write_text(tmp, t)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo escribir la copia temporal junto al .bus.");
            bus_ed.msg_err = true;
            return;
        }
        const std::string orig_file = omsi_bus->bus_file;
        const auto edited = omsi_bus->doc;
        const bool was_driving = bus_drive_active;
        const int keep_mode = bus_cam_mode, keep_drv = bus_cam_driver_idx, keep_pax = bus_cam_pax_idx;
        bus_pre_pose = std::array<float, 4>{omsi_bus->x, omsi_bus->y, omsi_bus->z, omsi_bus->heading_deg};
        if (omsi_bus->wset_dirty) bus_wheels_carry = omsi_bus->wset;
        const auto tu8 = tmp.u8string();
        try_spawn_omsi_bus(std::string(tu8.begin(), tu8.end()));
        bus_wheels_carry.clear(); // (it did not come up: not for the next one)
        bus_pre_pose.reset();
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        if (omsi_bus) {
            omsi_bus->bus_file = orig_file;
            const auto keep_path = edited.bus_path;
            omsi_bus->doc = edited;
            omsi_bus->doc.bus_path = keep_path;
            bus_ed_bbox_to_doc();
            if (!was_driving) exit_bus_drive();
            bus_cam_mode = keep_mode;
            bus_cam_driver_idx = keep_drv;
            bus_cam_pax_idx = keep_pax;
            bus_cam_need_snap = true;
            bus_ed.applied = edited;
            bus_ed.msg = omsi::ui::i18n::tr_lit("Fisica aplicada (") + std::to_string(changed) + omsi::ui::i18n::tr_lit(" valores): el bus se volvio a poner donde estaba.");
            bus_ed.msg_err = false;
        } else {
            bus_ed.msg = omsi::ui::i18n::tr_lit("openOMSI no pudo cargar la copia con los cambios (ver log).");
            bus_ed.msg_err = true;
        }
    };

    // another repaint: the bus is put up again where it stands with it (openOMSI applies a scheme's [setvar]s and
    // textures when the vehicle is made)
    auto bus_ed_respawn_here = [&](const std::string& done_msg) {
        if (!omsi_bus) return;
        const std::string orig_file = omsi_bus->bus_file;
        const auto keep_doc = omsi_bus->doc;
        const bool was_driving = bus_drive_active;
        const int keep_mode = bus_cam_mode, keep_drv = bus_cam_driver_idx, keep_pax = bus_cam_pax_idx;
        bus_pre_pose = std::array<float, 4>{omsi_bus->x, omsi_bus->y, omsi_bus->z, omsi_bus->heading_deg};
        if (omsi_bus->wset_dirty) bus_wheels_carry = omsi_bus->wset;
        try_spawn_omsi_bus(orig_file);
        bus_wheels_carry.clear();
        bus_pre_pose.reset();
        if (omsi_bus) {
            omsi_bus->doc = keep_doc;
            bus_ed_bbox_to_doc();
            if (!was_driving) exit_bus_drive();
            bus_cam_mode = keep_mode;
            bus_cam_driver_idx = keep_drv;
            bus_cam_pax_idx = keep_pax;
            bus_cam_need_snap = true;
            bus_ed.msg = done_msg;
            bus_ed.msg_err = false;
        }
    };
    auto bus_ed_set_paint = [&](const std::string& label) {
        omsi_bus_paint_pick = "\n" + label;
        bus_ed_respawn_here(omsi::ui::i18n::tr_lit("Repintado: ") + label);
    };
    // a copy of a file before it is written: <file>.bak, or (one there already: the first original is kept)
    // <file>.<time>.bak
    auto bus_ed_make_bak = [](const std::filesystem::path& path, std::filesystem::path& bak) -> bool {
        std::error_code ec;
        bak = path;
        bak += L".bak";
        if (std::filesystem::exists(bak, ec)) {
            const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm tmv{};
            localtime_s(&tmv, &now);
            wchar_t ts[32];
            std::wcsftime(ts, 32, L".%Y%m%d-%H%M%S.bak", &tmv);
            bak = path;
            bak += ts;
        }
        std::filesystem::copy_file(path, bak, std::filesystem::copy_options::overwrite_existing, ec);
        return !ec;
    };
    // the lights to the model.cfg: moved ones get their position lines rewritten, new ones (copies) a block
    // after the light they came from (same mesh, same variable); then the bus is put up again with them
    auto bus_ed_save_lights = [&]() -> bool {
        if (!omsi_bus) return false;
        const auto path = omsi_bus->model.cfg_path;
        BusEdTextFile t;
        if (!bus_ed_read_text(path, t)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo leer ") + omsi::path_text(path.filename());
            bus_ed.msg_err = true;
            return false;
        }
        struct Blk {
            std::size_t tag = 0, last = 0;
            std::string kind;
            std::vector<std::size_t> nums;
        };
        std::vector<Blk> blks;
        for (std::size_t i = 0; i < t.lines.size(); ++i) {
            const std::string tag = bus_ed_trim(t.lines[i]);
            if (tag != "[light_enh]" && tag != "[light_enh_2]" && tag != "[spotlight]" && tag != "[interiorlight]") continue;
            Blk b;
            b.tag = b.last = i;
            b.kind = tag;
            std::string var;
            for (std::size_t j = i + 1; j < t.lines.size() && j < i + 40; ++j) { // (as bus_ed_load_extra reads it)
                const std::string s = bus_ed_trim(t.lines[j]);
                if (s.empty() || s[0] == '[') break;
                if (bus_ed_num(s, nullptr)) {
                    b.nums.push_back(j);
                    b.last = j;
                } else if (var.empty()) {
                    var = s;
                    b.last = j;
                    if (tag != "[interiorlight]") break;
                }
            }
            blks.push_back(std::move(b));
        }
        std::vector<int> exist;
        for (int k = 0; k < static_cast<int>(bus_ed.lights.size()); ++k)
            if (bus_ed.lights[static_cast<std::size_t>(k)].src < 0) exist.push_back(k);
        if (exist.size() != blks.size()) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("El model.cfg cambio desde que se abrio el editor: no se guardaron las luces.");
            bus_ed.msg_err = true;
            return false;
        }
        auto pos_line = [](const Blk& b, int c) -> std::size_t {
            const std::size_t k = static_cast<std::size_t>(b.kind == "[interiorlight]" ? 4 + c : c);
            return k < b.nums.size() ? b.nums[k] : std::size_t(-1);
        };
        int changed = 0;
        for (std::size_t e = 0; e < exist.size(); ++e) {
            const auto& L = bus_ed.lights[static_cast<std::size_t>(exist[e])];
            for (int c = 0; c < 3; ++c) {
                const std::size_t li = pos_line(blks[e], c);
                if (li == std::size_t(-1) || L.pos[c] == L.pos_orig[c]) continue;
                t.lines[li] = bus_ed_fmt(L.pos[c]);
                ++changed;
            }
        }
        struct Ins {
            std::size_t at;
            std::vector<std::string> lines;
            char cr;
        };
        std::vector<Ins> ins;
        for (const auto& L : bus_ed.lights) {
            if (L.src < 0) continue;
            const auto it = std::find(exist.begin(), exist.end(), L.src);
            if (it == exist.end()) continue;
            const Blk& b = blks[static_cast<std::size_t>(it - exist.begin())];
            Ins in{b.last + 1, {""}, t.cr.empty() ? char(1) : t.cr[b.last]};
            for (std::size_t j = b.tag; j <= b.last; ++j) in.lines.push_back(t.lines[j]);
            for (int c = 0; c < 3; ++c) {
                const std::size_t li = pos_line(b, c);
                if (li != std::size_t(-1)) in.lines[1 + li - b.tag] = bus_ed_fmt(L.pos[c]);
            }
            ins.push_back(std::move(in));
            ++changed;
        }
        std::stable_sort(ins.begin(), ins.end(), [](const Ins& a, const Ins& b) { return a.at > b.at; });
        for (const auto& in : ins) {
            t.lines.insert(t.lines.begin() + static_cast<std::ptrdiff_t>(in.at), in.lines.begin(), in.lines.end());
            t.cr.insert(t.cr.begin() + static_cast<std::ptrdiff_t>(in.at), in.lines.size(), in.cr);
        }
        if (changed == 0) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("Sin cambios en las luces.");
            bus_ed.msg_err = false;
            return true;
        }
        std::filesystem::path bak;
        if (!bus_ed_make_bak(path, bak)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo crear el .bak del model.cfg: no se guardo nada.");
            bus_ed.msg_err = true;
            return false;
        }
        if (!bus_ed_write_text(path, t)) {
            bus_ed.msg = omsi::ui::i18n::tr_lit("No se pudo escribir ") + omsi::path_text(path.filename());
            bus_ed.msg_err = true;
            return false;
        }
        log::info("bus editor: lights saved (" + std::to_string(changed) + ") to " + omsi::path_text(path) + " bak=" + omsi::path_text(bak));
        // the bus again from the files, the lights read anew (the box being edited kept)
        float keep_bb[6], keep_bbo[6];
        std::copy(std::begin(bus_ed.bbox), std::end(bus_ed.bbox), keep_bb);
        std::copy(std::begin(bus_ed.bbox_orig), std::end(bus_ed.bbox_orig), keep_bbo);
        bus_ed_respawn_here(omsi::ui::i18n::tr_lit("Luces guardadas en ") + omsi::path_text(path.filename()) + " (" +
                            std::to_string(changed) + omsi::ui::i18n::tr_lit(" cambios), copia en ") + omsi::path_text(bak.filename()));
        bus_ed_load_extra();
        std::copy(keep_bb, keep_bb + 6, bus_ed.bbox);
        std::copy(keep_bbo, keep_bbo + 6, bus_ed.bbox_orig);
        bus_ed_bbox_to_doc();
        return true;
    };

    auto bus_ed_set_active = [&](bool on) {
        if (on) {
            if (omsi_bus && !omsi::bus::is_train(bus_ed_path(omsi_bus->bus_file))) bus_ed_enter();
            return;
        }
        if (!bus_ed.active) return;
        if (bus_ed_dirty()) {
            bus_ed.ask_close = true; // the question decides
            return;
        }
        bus_ed.active = false;
        bus_ed.light_test = -1;
    };

    // look through camera k of a kind (1 driver, 2 passenger): the bus's cab view
    auto bus_ed_view_cam = [&](int kind, int k) {
        if (!omsi_bus) return;
        bus_drive_active = true;
        camera.editor_nav = false;
        bus_cam_mode = kind == 1 ? 1 : 3;
        (kind == 1 ? bus_cam_driver_idx : bus_cam_pax_idx) = k;
        bus_cam_need_snap = true;
    };

    auto bus_ed_draw_tab = [&]() {
        if (!omsi_bus) {
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("No hay bus."));
            return;
        }
        if (omsi::bus::is_train(bus_ed_path(omsi_bus->bus_file))) { // (its cars are files other trains use as well)
            bus_ed.active = false;
            ImGui::TextWrapped("%s", omsi::ui::i18n::tr_lit("Un tren no se edita acá: se arma con varios vagones."));
            return;
        }
        if (omsi_bus->bus_file != bus_ed.bus_file) bus_ed_enter(); // (another bus came)
        auto& b = *omsi_bus;
        auto& d = b.doc;
        ImGui::TextUnformatted(omsi::path_text(bus_ed_path(b.bus_file).filename()).c_str());
        ImGui::TextDisabled("%s", omsi::path_text(b.model.cfg_path.filename()).c_str());
        ImGui::Checkbox(omsi::ui::i18n::tr_lit("Ver en 3D (caja, camaras, luces, ejes)"), &bus_ed.show_overlay);
        const bool dirty = bus_ed_dirty();
        const bool phys_dirty = bus_ed_physics_differ(d, bus_ed.applied); // (new physics openOMSI does not run yet)
        if (!dirty) ImGui::BeginDisabled();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Guardar en .bus..."))) bus_ed.ask_save = true;
        ImGui::SameLine();
        if (ImGui::Button(omsi::ui::i18n::tr_lit("Deshacer cambios"))) bus_ed_revert();
        if (!dirty) ImGui::EndDisabled();
        if (!bus_ed.msg.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, bus_ed.msg_err ? IM_COL32(255, 120, 110, 255) : IM_COL32(140, 220, 150, 255));
            ImGui::TextWrapped("%s", bus_ed.msg.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::Separator();

        // --- cameras ---
        auto cam_list = [&](const char* title, std::vector<omsi::bus::BusCamera>& list, int kind) {
            if (!ImGui::CollapsingHeader(title, ImGuiTreeNodeFlags_DefaultOpen)) return;
            const std::size_t in_file = kind == 1 ? bus_ed.orig.driver_cameras.size()
                                        : kind == 2 ? bus_ed.orig.passenger_cameras.size()
                                                    : bus_ed.orig.reflexion_cameras.size();
            ImGui::PushID(kind * 1000 + 999);
            if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("+ Anadir camara"))) {
                // a copy of the one selected here (else the last; else one at the driver's place) - then moved
                // with its gizmo
                omsi::bus::BusCamera nc{};
                if (bus_ed.sel_kind == kind && bus_ed.sel_idx >= 0 && bus_ed.sel_idx < static_cast<int>(list.size()))
                    nc = list[static_cast<std::size_t>(bus_ed.sel_idx)];
                else if (!list.empty())
                    nc = list.back();
                else {
                    nc.pos_z = 2.f;
                    nc.fov_deg = 60.f;
                }
                nc.pos_x += 0.2f;
                list.push_back(nc);
                bus_ed.sel_kind = kind;
                bus_ed.sel_idx = static_cast<int>(list.size()) - 1;
            }
            ImGui::PopID();
            if (list.empty()) {
                ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("(ninguna)"));
                return;
            }
            for (int k = 0; k < static_cast<int>(list.size()); ++k) {
                auto& c = list[static_cast<std::size_t>(k)];
                ImGui::PushID(kind * 1000 + k);
                const bool sel = bus_ed.sel_kind == kind && bus_ed.sel_idx == k;
                char lab[96];
                std::snprintf(lab, sizeof(lab), "#%d  (%.2f, %.2f, %.2f)  fov %.0f%s", k, c.pos_x, c.pos_y, c.pos_z, c.fov_deg,
                              kind == 1 && k == d.std_driver_camera_index ? "  [std]" : "");
                if (ImGui::Selectable(lab, sel)) {
                    bus_ed.sel_kind = kind;
                    bus_ed.sel_idx = k;
                    if (kind != 3) bus_ed_view_cam(kind, k);
                }
                if (sel) {
                    ImGui::Indent();
                    ImGui::DragFloat3(omsi::ui::i18n::tr_lit("Posicion x/y/z"), &c.pos_x, 0.005f, -50.f, 50.f, "%.3f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Distancia pivote"), &c.rotation_centre_offset, 0.005f, 0.f, 20.f, "%.3f");
                    ImGui::DragFloat("FOV", &c.fov_deg, 0.1f, 5.f, 150.f, "%.1f");
                    ImGui::DragFloat("Yaw", &c.yaw_deg, 0.2f, -360.f, 360.f, "%.1f");
                    ImGui::DragFloat("Pitch", &c.pitch_deg, 0.2f, -90.f, 90.f, "%.1f");
                    if (kind != 3) {
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Ver por esta camara"))) bus_ed_view_cam(kind, k);
                        if (kind == 1) {
                            ImGui::SameLine();
                            if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Hacer estandar"))) d.std_driver_camera_index = k;
                        }
                    } else {
                        ImGui::TextDisabled(omsi::ui::i18n::tr_lit("Espejo reflexion%d: se ve en vivo en el espejo."), k);
                    }
                    ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Gizmo en 3D: arrastra las flechas (X rojo, Y verde, Z azul)."));
                    if (static_cast<std::size_t>(k) >= in_file) { // (only the added ones: the file's stay where they are)
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Quitar"))) {
                            list.erase(list.begin() + k);
                            bus_ed.sel_idx = -1;
                            ImGui::Unindent();
                            ImGui::PopID();
                            break;
                        }
                    }
                    ImGui::Unindent();
                }
                ImGui::PopID();
            }
        };
        cam_list(omsi::ui::i18n::tr_lit("Camaras conductor [add_camera_driver]"), d.driver_cameras, 1);
        cam_list(omsi::ui::i18n::tr_lit("Camaras pasajero [add_camera_pax]"), d.passenger_cameras, 2);
        cam_list(omsi::ui::i18n::tr_lit("Espejos [add_camera_reflexion]"), d.reflexion_cameras, 3);
        if (ImGui::CollapsingHeader(omsi::ui::i18n::tr_lit("Camara exterior [set_camera_outside_center]")))
            ImGui::DragFloat3(omsi::ui::i18n::tr_lit("Centro"), &d.outside_center_x, 0.01f, -30.f, 30.f, "%.3f");

        // --- bounding box ---
        // --- repaint ---
        if (omsi_bus->oo && oo_paint_count(omsi_bus->oo) > 0 &&
            ImGui::CollapsingHeader(omsi::ui::i18n::tr_lit("Skin / repintado (.cti)"), ImGuiTreeNodeFlags_DefaultOpen)) {
            auto pname = [&](int k) {
                std::string s(256, '\0');
                s.resize((std::min)(oo_paint_name(omsi_bus->oo, k, s.data(), s.size()), s.size()));
                return s;
            };
            const std::string cur = pname(-1);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##bus_paint", cur.empty() ? "-" : cur.c_str())) {
                const int np = oo_paint_count(omsi_bus->oo);
                std::string want;
                for (int k = 0; k < np; ++k) {
                    const std::string nm = pname(k);
                    ImGui::PushID(k);
                    if (ImGui::Selectable(nm.c_str(), nm == cur)) want = nm;
                    ImGui::PopID();
                }
                ImGui::EndCombo();
                if (!want.empty() && want != cur) bus_ed.pending_paint = want; // (the bus is made again: not mid-draw)
            }
        }
        if (ImGui::CollapsingHeader("Bounding box [boundingbox]", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (!bus_ed.has_bbox) {
                ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("El .bus no tiene [boundingbox]."));
            } else {
                bool ch = ImGui::DragFloat3(omsi::ui::i18n::tr_lit("Tamano x/y/z"), &bus_ed.bbox[0], 0.005f, 0.f, 60.f, "%.3f");
                ch |= ImGui::DragFloat3(omsi::ui::i18n::tr_lit("Centro x/y/z"), &bus_ed.bbox[3], 0.005f, -30.f, 30.f, "%.3f");
                if (ch) bus_ed_bbox_to_doc();
            }
        }

        // --- physics ---
        if (ImGui::CollapsingHeader(omsi::ui::i18n::tr_lit("Suspension y ejes [newachse]"), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::DragFloat(omsi::ui::i18n::tr_lit("Masa (t)"), &d.mass_t, 0.05f, 0.5f, 80.f, "%.2f");
            ImGui::DragFloat(omsi::ui::i18n::tr_lit("Centro de gravedad z (m)"), &d.schwerpunkt_m, 0.01f, 0.f, 5.f, "%.3f");
            ImGui::DragFloat(omsi::ui::i18n::tr_lit("Resistencia rodadura (N)"), &d.rollwiderstand_N, 5.f, 0.f, 10000.f, "%.0f");
            ImGui::DragFloat(omsi::ui::i18n::tr_lit("Punto de giro long (m)"), &d.rot_pnt_long_m, 0.01f, -20.f, 20.f, "%.3f");
            ImGui::DragFloat(omsi::ui::i18n::tr_lit("1 / radio giro min"), &d.inv_min_turnradius, 0.001f, 0.f, 1.f, "%.4f");
            for (int k = 0; k < static_cast<int>(d.axles.size()); ++k) {
                auto& ax = d.axles[static_cast<std::size_t>(k)];
                ImGui::PushID(5000 + k);
                char lab[64];
                std::snprintf(lab, sizeof(lab), omsi::ui::i18n::tr_lit("Eje %d  (y %.2f)%s"), k, ax.long_m, ax.antrieb ? omsi::ui::i18n::tr_lit("  motriz") : "");
                const bool open = ImGui::TreeNode(lab);
                if (ImGui::IsItemClicked()) {
                    bus_ed.sel_kind = 5;
                    bus_ed.sel_idx = k;
                }
                if (open) {
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Posicion long (y)"), &ax.long_m, 0.01f, -30.f, 30.f, "%.3f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Ancho max"), &ax.maxwidth, 0.005f, 0.f, 5.f, "%.3f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Ancho min"), &ax.minwidth, 0.005f, 0.f, 5.f, "%.3f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Diametro rueda"), &ax.raddurchmesser_m, 0.005f, 0.1f, 3.f, "%.3f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Muelle (kN/m)"), &ax.feder_kNm, 1.f, 0.f, 5000.f, "%.1f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Fuerza max (kN)"), &ax.maxforce_kN, 1.f, 0.f, 5000.f, "%.1f");
                    ImGui::DragFloat(omsi::ui::i18n::tr_lit("Amortiguador (kNs/m)"), &ax.daempfer, 0.1f, 0.f, 500.f, "%.2f");
                    ImGui::Checkbox(omsi::ui::i18n::tr_lit("Motriz"), &ax.antrieb);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            {
                auto& g = panel.imgui_state().gfx;
                ImGui::SeparatorText(omsi::ui::i18n::tr_lit("Suspensión y ruedas"));
                ImGui::Checkbox(omsi::ui::i18n::tr_lit("Tope de suspensión"), &g.bus_susp_limit);
                if (b.vol && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Con ruedas con volumen siempre hay un tope de goma que frena de a poco. "
                                                                  "Apagado: el recorrido de un bus real (9 cm adelante, 10 cm atrás)."));
                ImGui::SliderFloat(omsi::ui::i18n::tr_lit("Recorrido hasta el tope"), &g.bus_susp_cm, 2.f, 25.f, "%.0f cm");
                if (b.vol && b.wset_own) ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("(este bus usa el recorrido propio de abajo)"));
                ImGui::Checkbox(omsi::ui::i18n::tr_lit("Ver el bus en el tope"), &g.bus_susp_preview);
                ImGui::Checkbox(omsi::ui::i18n::tr_lit("Ver ruedas en 3D"), &g.bus_wheel_view);
                for (int k = 0; b.oo && b.susp_known && !b.vol && k < static_cast<int>(d.axles.size()) && k < 4; ++k)
                    for (int s = 0; s < 2; ++s) {
                        const int w = k * 2 + s;
                        const float full = (std::max)(0.01f, b.susp_rest[w] + g.bus_susp_cm * 0.01f);
                        char t[64];
                        std::snprintf(t, sizeof(t), "%d%s  %.1f / %.1f cm", k, s ? "R" : "L", b.susp_c[w] * 100.f, full * 100.f);
                        ImGui::ProgressBar((std::clamp)(b.susp_c[w] / full, 0.f, 1.f), ImVec2(-1.f, 0.f), t);
                    }
                bus_wheels_panel(b);
            }
            if (!phys_dirty) ImGui::BeginDisabled();
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Aplicar fisica (re-spawn en el sitio)"))) bus_ed_apply_physics();
            if (!phys_dirty) ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("openOMSI lee la suspension al cargar el bus: se vuelve a poner con los valores nuevos "
                                        "donde esta (el motor queda apagado). El .bus no se toca hasta Guardar."));
        }

        // --- lights ---
        char lh[64];
        std::snprintf(lh, sizeof(lh), omsi::ui::i18n::tr_lit("Luces del model.cfg (%zu)"), bus_ed.lights.size());
        if (ImGui::CollapsingHeader(lh)) {
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Click (aqui o en 3D): seleccionarla y moverla con el gizmo. Probar: fuerza su variable a 1."));
            const bool ldirty = bus_ed_lights_dirty();
            if (!ldirty) ImGui::BeginDisabled();
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Guardar luces en model.cfg (re-spawn)"))) bus_ed.pending_save_lights = true;
            if (!ldirty) ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", omsi::ui::i18n::tr_lit("Escribe las posiciones movidas y las luces duplicadas en el model.cfg (con .bak) "
                                        "y vuelve a poner el bus donde esta para verlas."));
            for (int k = 0; k < static_cast<int>(bus_ed.lights.size()); ++k) {
                auto& L = bus_ed.lights[static_cast<std::size_t>(k)];
                ImGui::PushID(8000 + k);
                const ImVec4 col(L.rgb[0] / 255.f, L.rgb[1] / 255.f, L.rgb[2] / 255.f, 1.f);
                ImGui::ColorButton("##c", col, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder, ImVec2(12, 12));
                ImGui::SameLine();
                char lab[200];
                std::snprintf(lab, sizeof(lab), "%s %s  (%.2f, %.2f, %.2f)  l.%d", L.tag.c_str(),
                              L.var.empty() ? "-" : L.var.c_str(), L.pos[0], L.pos[1], L.pos[2], L.line);
                if (ImGui::Selectable(lab, bus_ed.sel_kind == 4 && bus_ed.sel_idx == k, 0,
                                      ImVec2(ImGui::GetContentRegionAvail().x - 60.f, 0.f))) {
                    bus_ed.sel_kind = 4;
                    bus_ed.sel_idx = k;
                }
                ImGui::SameLine();
                if (L.var.empty() || !b.oo) ImGui::BeginDisabled();
                const bool on = bus_ed.light_test == k;
                if (ImGui::SmallButton(on ? omsi::ui::i18n::tr_lit("Apagar") : omsi::ui::i18n::tr_lit("Probar"))) bus_ed.light_test = on ? -1 : k;
                if (L.var.empty() || !b.oo) ImGui::EndDisabled();
                if (bus_ed.sel_kind == 4 && bus_ed.sel_idx == k) {
                    ImGui::Indent();
                    ImGui::DragFloat3(omsi::ui::i18n::tr_lit("Posicion x/y/z"), L.pos, 0.005f, -50.f, 50.f, "%.3f");
                    if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Duplicar luz"))) {
                        BusEdLight n = L;
                        n.src = L.src >= 0 ? L.src : k;
                        n.line = 0;
                        n.pos[0] = -n.pos[0]; // (the other side: most lights come in pairs)
                        if (std::fabs(n.pos[0]) < 0.05f) n.pos[0] += 0.3f;
                        bus_ed.lights.push_back(std::move(n));
                        bus_ed.sel_idx = static_cast<int>(bus_ed.lights.size()) - 1;
                    }
                    if (L.src >= 0) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton(omsi::ui::i18n::tr_lit("Quitar"))) {
                            bus_ed.lights.erase(bus_ed.lights.begin() + k);
                            bus_ed.sel_idx = -1;
                            if (bus_ed.light_test >= static_cast<int>(bus_ed.lights.size())) bus_ed.light_test = -1;
                            ImGui::Unindent();
                            ImGui::PopID();
                            break;
                        }
                    }
                    ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Se ve en el bus al guardar las luces."));
                    ImGui::Unindent();
                }
                ImGui::PopID();
            }
        }
    };

    // every frame (inside the ImGui frame): the 3D marks, the light test, the save question
    auto bus_ed_frame = [&]() {
        bus_ed_owns_lmb = false;
        if (!bus_ed.active) return;
        if (!omsi_bus) { // the bus went: nothing left to edit
            bus_ed.active = false;
            bus_ed.ask_close = bus_ed.ask_save = false;
            return;
        }
        if (bus_ed.pending_save_lights) {
            bus_ed.pending_save_lights = false;
            bus_ed_save_lights();
            if (!omsi_bus) return;
        }
        if (!bus_ed.pending_paint.empty()) {
            const std::string pl = std::move(bus_ed.pending_paint);
            bus_ed.pending_paint.clear();
            bus_ed_set_paint(pl);
            if (!omsi_bus) return;
        }
        auto& b = *omsi_bus;
        if (bus_ed.light_test >= 0 && bus_ed.light_test < static_cast<int>(bus_ed.lights.size()) && b.oo) {
            const auto& v = bus_ed.lights[static_cast<std::size_t>(bus_ed.light_test)].var;
            if (!v.empty()) oo_set_var(b.oo, v.c_str(), 1.f);
        }
        // --- the save question ---
        if (bus_ed.ask_close || bus_ed.ask_save) ImGui::OpenPopup(omsi::ui::i18n::tr_lit("Actualizar bus##bused"));
        if (ImGui::BeginPopupModal(omsi::ui::i18n::tr_lit("Actualizar bus##bused"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(omsi::ui::i18n::tr_lit("Actualizar el bus con los nuevos valores?"));
            ImGui::TextDisabled("%s", omsi::path_text(bus_ed_path(b.bus_file)).c_str());
            ImGui::TextDisabled("%s", omsi::ui::i18n::tr_lit("Se crea un .bak y se respeta la codificacion del archivo."));
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Si, guardar"), ImVec2(130.f, 0.f))) {
                const bool ok = bus_ed_save();
                if (ok && bus_ed.ask_close) {
                    bus_ed.active = false;
                    bus_ed.light_test = -1;
                }
                bus_ed.ask_close = bus_ed.ask_save = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (bus_ed.ask_close) {
                if (ImGui::Button(omsi::ui::i18n::tr_lit("No, descartar"), ImVec2(130.f, 0.f))) {
                    bus_ed_revert();
                    bus_ed.active = false;
                    bus_ed.light_test = -1;
                    bus_ed.ask_close = bus_ed.ask_save = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
            }
            if (ImGui::Button(omsi::ui::i18n::tr_lit("Cancelar"), ImVec2(110.f, 0.f))) {
                bus_ed.ask_close = bus_ed.ask_save = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (!bus_ed.active || !bus_ed.show_overlay) return;
        // --- 3D marks ---
        XMMATRIX body = omsi_object_rotation_matrix(b.heading_deg, b.pitch_deg, b.roll_deg) * XMMatrixTranslation(b.x, b.y, b.z);
        if (b.oo) {
            XMFLOAT4X4 m{};
            std::memcpy(&m, b.oo_body, sizeof(m));
            body = XMLoadFloat4x4(&m);
        }
        int pw = 1, ph = 1;
        glfwGetFramebufferSize(window, &pw, &ph);
        const float fw = static_cast<float>((std::max)(1, pw)), fh = static_cast<float>((std::max)(1, ph));
        float wvp[16]{};
        camera.build_world_view_proj(fw / fh, wvp);
        const ImGuiIO& io = ImGui::GetIO();
        const float sx_k = io.DisplaySize.x > 1.f ? io.DisplaySize.x / fw : 1.f;
        const float sy_k = io.DisplaySize.y > 1.f ? io.DisplaySize.y / fh : 1.f;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        auto proj = [&](float lx, float ly, float lz, ImVec2& out) {
            XMFLOAT3 w{};
            XMStoreFloat3(&w, XMVector3TransformCoord(XMVectorSet(lx, ly, lz, 1.f), body));
            float sx = 0.f, sy = 0.f;
            if (!world_xy_to_screen(w.x, w.y, w.z, fw, fh, wvp, sx, sy)) return false;
            out = ImVec2(sx * sx_k, sy * sy_k);
            return true;
        };
        auto line3 = [&](float ax, float ay, float az, float bx, float by, float bz, ImU32 col, float th) {
            ImVec2 a, c;
            if (proj(ax, ay, az, a) && proj(bx, by, bz, c)) dl->AddLine(a, c, col, th);
        };
        if (bus_ed.has_bbox) {
            const float* q = bus_ed.bbox;
            const float hx = q[0] * 0.5f, hy = q[1] * 0.5f, hz = q[2] * 0.5f;
            float c[8][3];
            for (int k = 0; k < 8; ++k) {
                c[k][0] = q[3] + ((k & 1) ? hx : -hx);
                c[k][1] = q[4] + ((k & 2) ? hy : -hy);
                c[k][2] = q[5] + ((k & 4) ? hz : -hz);
            }
            const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
            for (const auto& ed : e)
                line3(c[ed[0]][0], c[ed[0]][1], c[ed[0]][2], c[ed[1]][0], c[ed[1]][1], c[ed[1]][2], IM_COL32(90, 200, 255, 200), 1.5f);
        }
        constexpr float kDeg = 3.14159265f / 180.f;
        float eye_x = 0.f, eye_y = 0.f, eye_z = 0.f;
        camera.eye_position(eye_x, eye_y, eye_z);
        // every mark on screen, for a click on it (kind as sel_kind, index)
        struct Pick {
            ImVec2 p;
            int kind, idx;
        };
        std::vector<Pick> picks;
        int pick_kind = 0, pick_idx = -1; // (set by cam_mark's caller below)
        auto cam_mark = [&](const omsi::bus::BusCamera& c, ImU32 col, bool sel) {
            XMFLOAT3 w{};
            XMStoreFloat3(&w, XMVector3TransformCoord(XMVectorSet(c.pos_x, c.pos_y, c.pos_z, 1.f), body));
            const float ddx = w.x - eye_x, ddy = w.y - eye_y, ddz = w.z - eye_z;
            if (ddx * ddx + ddy * ddy + ddz * ddz < 0.36f) return; // (the camera looked through: in the eye)
            ImVec2 p;
            if (!proj(c.pos_x, c.pos_y, c.pos_z, p)) return;
            picks.push_back({p, pick_kind, pick_idx});
            dl->AddCircleFilled(p, sel ? 6.f : 4.f, col);
            const float y = c.yaw_deg * kDeg, pt = c.pitch_deg * kDeg, len = sel ? 0.8f : 0.4f;
            line3(c.pos_x, c.pos_y, c.pos_z, c.pos_x + std::sin(y) * std::cos(pt) * len, c.pos_y + std::cos(y) * std::cos(pt) * len,
                  c.pos_z + std::sin(pt) * len, col, sel ? 2.5f : 1.5f);
        };
        const auto& d = b.doc;
        for (int k = 0; k < static_cast<int>(d.driver_cameras.size()); ++k) {
            pick_kind = 1, pick_idx = k;
            cam_mark(d.driver_cameras[static_cast<std::size_t>(k)], IM_COL32(255, 210, 60, 230), bus_ed.sel_kind == 1 && bus_ed.sel_idx == k);
        }
        for (int k = 0; k < static_cast<int>(d.passenger_cameras.size()); ++k) {
            pick_kind = 2, pick_idx = k;
            cam_mark(d.passenger_cameras[static_cast<std::size_t>(k)], IM_COL32(120, 255, 140, 230), bus_ed.sel_kind == 2 && bus_ed.sel_idx == k);
        }
        for (int k = 0; k < static_cast<int>(d.reflexion_cameras.size()); ++k) {
            pick_kind = 3, pick_idx = k;
            cam_mark(d.reflexion_cameras[static_cast<std::size_t>(k)], IM_COL32(255, 120, 255, 230), bus_ed.sel_kind == 3 && bus_ed.sel_idx == k);
        }
        // axles: the wheel contact line and both wheels (a cross at each)
        for (int k = 0; k < static_cast<int>(d.axles.size()); ++k) {
            const auto& ax = d.axles[static_cast<std::size_t>(k)];
            const bool sel = bus_ed.sel_kind == 5 && bus_ed.sel_idx == k;
            const ImU32 col = sel ? IM_COL32(255, 160, 40, 255) : IM_COL32(255, 160, 40, 150);
            const float r = ax.raddurchmesser_m * 0.5f, w = (ax.maxwidth + ax.minwidth) * 0.25f;
            line3(-w, ax.long_m, r, w, ax.long_m, r, col, sel ? 2.5f : 1.5f);
            if (b.vol && static_cast<std::size_t>(k) * 2u + 1u < b.wset.size()) { // (as they are: rubber, disc, what they stand on)
                for (int i = k * 2; i < k * 2 + 2; ++i) {
                    const bool mine = bus_wheel_scope == 2 || (bus_wheel_scope == 1 ? i / 2 == bus_wheel_sel / 2 : i == bus_wheel_sel);
                    if ((bus_wheel_faces && mine) || !panel.imgui_state().gfx.bus_wheel_view) bus_wheel_mark(b, i, bus_wheel_faces && mine);
                    ImVec2 p;
                    if (proj((i & 1) ? w : -w, ax.long_m, r, p)) picks.push_back({p, 6, i});
                }
                continue;
            }
            for (const float sx : {-w, w}) {
                for (int s = 0; s < 12; ++s) {
                    const float a0 = s * 3.14159265f / 6.f, a1 = (s + 1) * 3.14159265f / 6.f;
                    line3(sx, ax.long_m + std::cos(a0) * r, r + std::sin(a0) * r, sx, ax.long_m + std::cos(a1) * r,
                          r + std::sin(a1) * r, col, 1.5f);
                }
            }
        }
        // the lights: a small dot each (their colour), the selected one ringed and named
        for (int k = 0; k < static_cast<int>(bus_ed.lights.size()); ++k) {
            const auto& L = bus_ed.lights[static_cast<std::size_t>(k)];
            ImVec2 p;
            if (!proj(L.pos[0], L.pos[1], L.pos[2], p)) continue;
            const ImU32 col = IM_COL32(static_cast<int>((std::min)(L.rgb[0], 255.f)), static_cast<int>((std::min)(L.rgb[1], 255.f)),
                                       static_cast<int>((std::min)(L.rgb[2], 255.f)), 255);
            picks.push_back({p, 4, k});
            if (bus_ed.sel_kind == 4 && bus_ed.sel_idx == k) {
                dl->AddCircleFilled(p, 7.f, col);
                dl->AddCircle(p, 11.f, IM_COL32(255, 255, 255, 220), 20, 2.f);
                dl->AddText(ImVec2(p.x + 13.f, p.y - 8.f), IM_COL32(255, 255, 255, 230), L.var.empty() ? L.tag.c_str() : L.var.c_str());
            } else {
                dl->AddCircleFilled(p, 3.5f, col);
                dl->AddCircle(p, 4.5f, IM_COL32(0, 0, 0, 160), 10, 1.f);
            }
        }

        // --- the gizmo of the selected camera / light: three arrows on the bus's axes (x red, y green, z blue);
        //     a drag along one moves it that way, as far as the pointer goes along the arrow on screen
        float* gp = nullptr;
        {
            auto& md = b.doc;
            const int si = bus_ed.sel_idx;
            auto cam_at = [&](std::vector<omsi::bus::BusCamera>& l) -> float* {
                return si >= 0 && si < static_cast<int>(l.size()) ? &l[static_cast<std::size_t>(si)].pos_x : nullptr;
            };
            if (bus_ed.sel_kind == 1) gp = cam_at(md.driver_cameras);
            else if (bus_ed.sel_kind == 2) gp = cam_at(md.passenger_cameras);
            else if (bus_ed.sel_kind == 3) gp = cam_at(md.reflexion_cameras);
            else if (bus_ed.sel_kind == 4 && si >= 0 && si < static_cast<int>(bus_ed.lights.size()))
                gp = bus_ed.lights[static_cast<std::size_t>(si)].pos;
        }
        const bool ui_mouse = io.WantCaptureMouse;
        const ImVec2 mp = io.MousePos;
        auto seg_dist = [](ImVec2 p, ImVec2 a, ImVec2 c) {
            const float vx = c.x - a.x, vy = c.y - a.y, l2 = vx * vx + vy * vy;
            float u = l2 > 1e-6f ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / l2 : 0.f;
            u = std::clamp(u, 0.f, 1.f);
            const float dx = p.x - (a.x + vx * u), dy = p.y - (a.y + vy * u);
            return std::sqrt(dx * dx + dy * dy);
        };
        bool owns = false;
        int hot = -1;
        ImVec2 o{}, tip[3]{};
        bool tip_ok[3]{};
        constexpr float kArrow = 0.45f; // m
        if (gp && proj(gp[0], gp[1], gp[2], o)) {
            for (int a = 0; a < 3; ++a) {
                float q[3] = {gp[0], gp[1], gp[2]};
                q[a] += kArrow;
                tip_ok[a] = proj(q[0], q[1], q[2], tip[a]);
            }
            if (bus_ed.drag_axis < 0 && !ui_mouse) {
                float best = 9.f;
                for (int a = 0; a < 3; ++a)
                    if (tip_ok[a]) {
                        const float dd = seg_dist(mp, o, tip[a]);
                        if (dd < best) best = dd, hot = a;
                    }
            }
            static const ImU32 kAx[3] = {IM_COL32(235, 70, 60, 255), IM_COL32(80, 220, 90, 255), IM_COL32(70, 140, 255, 255)};
            for (int a = 0; a < 3; ++a) {
                if (!tip_ok[a]) continue;
                const bool lit = a == hot || a == bus_ed.drag_axis;
                const ImU32 col = lit ? IM_COL32(255, 240, 120, 255) : kAx[a];
                dl->AddLine(o, tip[a], col, lit ? 4.5f : 3.f);
                dl->AddCircleFilled(tip[a], lit ? 6.f : 4.5f, col);
            }
            dl->AddCircle(o, 7.f, IM_COL32(255, 255, 255, 230), 16, 2.f);
            if (bus_ed.drag_axis >= 0) {
                owns = true;
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    bus_ed.drag_axis = -1;
                } else if (tip_ok[bus_ed.drag_axis]) {
                    const int a = bus_ed.drag_axis;
                    const float vx = tip[a].x - o.x, vy = tip[a].y - o.y, l2 = vx * vx + vy * vy;
                    if (l2 > 4.f) gp[a] += (io.MouseDelta.x * vx + io.MouseDelta.y * vy) / l2 * kArrow;
                }
            } else if (hot >= 0) {
                owns = true;
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) bus_ed.drag_axis = hot;
            }
        } else if (bus_ed.drag_axis >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            bus_ed.drag_axis = -1;
        }
        // a click on a mark selects it (cameras: the list opens on it; lights: the light list)
        if (!owns && !ui_mouse && bus_ed.drag_axis < 0) {
            int best = -1;
            float bd = 10.f;
            for (int k = 0; k < static_cast<int>(picks.size()); ++k) {
                const float dx = picks[static_cast<std::size_t>(k)].p.x - mp.x, dy = picks[static_cast<std::size_t>(k)].p.y - mp.y;
                const float dd = std::sqrt(dx * dx + dy * dy);
                if (dd < bd) bd = dd, best = k;
            }
            if (best >= 0) {
                owns = true;
                const auto& pk = picks[static_cast<std::size_t>(best)];
                dl->AddCircle(pk.p, 10.f, IM_COL32(255, 255, 255, 200), 16, 1.5f);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    bus_ed.sel_kind = pk.kind == 6 ? 5 : pk.kind;
                    bus_ed.sel_idx = pk.kind == 6 ? pk.idx / 2 : pk.idx;
                    if (pk.kind == 6) bus_wheel_sel = pk.idx;
                }
            }
        }
        bus_ed_owns_lmb = owns;
    };
