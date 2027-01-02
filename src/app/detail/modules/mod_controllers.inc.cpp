    // ===== Wheels, pedals, joysticks and gamepads (Feditor 1.38) =============================================
    // openOMSI's omsi-input through the DLL (ffi controllers.rs) reads them on a thread of its own and pushes the
    // wheel. Here: what a frame gives it and takes from it, the actions of the buttons, editing the map with a pad
    // or a joystick, and the page in Ajustes. Switched off nothing runs; with nothing connected a frame costs one
    // call. Preferences in feditor_controles.txt, the devices' set-up in feditor_controles.cfg (OMSI's own
    // gamectrler.cfg is read the first time and never written).
    struct PadPrefs {
        bool on = true, ff = true, edit = true;
        bool wheel = false;                             // driving with them (K): never together with the mouse (O)
        bool wheel_told = false;                        // somebody has said so, or it was switched on by itself once
        bool hold_mouse = true, hints = true;           // driving: the pointer stays in the window; the reminders
        bool rest_away = true;                          // another program in front: paused, nothing drawn
        float gain = 60.f, road = 100.f, engine = 60.f; // %
        float dz = 0.f, pad_dz = 8.f;                   // %
        float lock = 100.f;                             // % of the wheel's turn that is the bus's full lock
        float thr = 1.f, brk = 1.f;                     // pedal curves
        float cam = 100.f, pointer = 100.f;             // % editing speeds
        std::vector<std::string> off;                   // devices left alone
    } pad_prefs;
    const auto pad_file = [](const char* name) { return options::editor_ui_prefs_path().parent_path() / name; };
    const char* const pad_sim = std::getenv("FEDITOR_SIM_CONTROLS"); // tests: no hardware; a script's path or 1
    if (!pad_sim) {
        std::ifstream f(pad_file("feditor_controles.txt"));
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
            auto& p = pad_prefs;
            const auto num = [&](float lo, float hi) {
                const float v = static_cast<float>(std::atoi(val.c_str()));
                return std::clamp(v, lo, hi);
            };
            if (key == "usar") p.on = val != "0";
            else if (key == "editar") p.edit = val != "0";
            else if (key == "volante") p.wheel = val != "0", p.wheel_told |= p.wheel;
            else if (key == "volante_elegido") p.wheel_told |= val != "0";
            else if (key == "mouse_adentro") p.hold_mouse = val != "0";
            else if (key == "recordatorios") p.hints = val != "0";
            else if (key == "pausa_afuera") p.rest_away = val != "0";
            else if (key == "fuerza") p.ff = val != "0";
            else if (key == "intensidad") p.gain = num(0.f, 100.f);
            else if (key == "calle") p.road = num(0.f, 200.f);
            else if (key == "motor") p.engine = num(0.f, 200.f);
            else if (key == "zona_muerta") p.dz = num(0.f, 30.f);
            else if (key == "zona_muerta_mando") p.pad_dz = num(0.f, 40.f);
            else if (key == "giro") p.lock = num(25.f, 100.f);
            else if (key == "acelerador") p.thr = num(50.f, 200.f) * 0.01f;
            else if (key == "freno") p.brk = num(50.f, 200.f) * 0.01f;
            else if (key == "camara") p.cam = num(20.f, 300.f);
            else if (key == "puntero") p.pointer = num(20.f, 300.f);
            else if (key == "sin_usar" && !val.empty()) p.off.push_back(val);
        }
    }
    if (pad_sim) pad_prefs.wheel = true; // (the scripts drive with it)
    const auto pad_save = [&]() {
        if (pad_sim) return;
        std::ofstream f(pad_file("feditor_controles.txt"), std::ios::trunc);
        const auto& p = pad_prefs;
        const auto pc = [](float v) { return std::lround(v); };
        f << "usar=" << p.on << "\neditar=" << p.edit << "\nvolante=" << p.wheel << "\nvolante_elegido=" << p.wheel_told << "\nmouse_adentro=" << p.hold_mouse
          << "\nrecordatorios=" << p.hints << "\npausa_afuera=" << p.rest_away << "\nfuerza=" << p.ff << "\nintensidad=" << pc(p.gain) << "\ncalle=" << pc(p.road)
          << "\nmotor=" << pc(p.engine) << "\nzona_muerta=" << pc(p.dz) << "\nzona_muerta_mando=" << pc(p.pad_dz) << "\ngiro=" << pc(p.lock)
          << "\nacelerador=" << pc(p.thr * 100.f) << "\nfreno=" << pc(p.brk * 100.f) << "\ncamara=" << pc(p.cam)
          << "\npuntero=" << pc(p.pointer) << "\n";
        for (const auto& d : p.off) f << "sin_usar=" << d << "\n";
    };

    // One device as the DLL lists it.
    struct PadDevice {
        std::string name;
        bool gamepad = false, ff = false, set_up = false, off = false, here = false;
        struct Axis { int slot = 0; float v = 0.f; int func = -1; bool inv = false; int flags = 0; };
        struct Button { int n = 0; bool repeat = false, latch = false; std::string action; };
        std::vector<Axis> axes;
        std::vector<Button> buttons;
        float force[8]{1.f, 1.f, 1.f, 1.f, 1.f, 0.f, 0.f, 0.f}; // steering, vibration, the five of the tuning, inverted
    };
    // Started and stopped with the editor's window; the destructor is for the ways out that forget it.
    struct PadLink {
        std::thread starter; // the DLL is read and the devices are opened away from the picture
        std::atomic<int> state{0}; // 0 not started, 1 starting, 2 running, -1 no DLL
        void stop() {
            if (starter.joinable()) starter.join();
            if (state.exchange(0) == 2) oo_ctl_stop();
        }
        ~PadLink() { stop(); }
    } pad_link;
    struct PadState {
        OoCtlOut out{};
        bool sent = false;      // the settings are there
        bool ff_sent = false;   // ... with the forces on
        double list_t = -1.0;
        std::vector<PadDevice> devices;
        std::string page;       // the device shown on the page
        std::string capture;    // waiting for a button of this one
        int captured = -1;      // the button that came: its action is being chosen
        char other[64]{};
        std::string note;       // the last test's result
        // editing
        bool lmb = false;
        struct Tap { WORD vk; double up_at; };
        std::vector<Tap> taps;
        float dpad[4]{};        // up right down left, seconds held
        bool dpad_on[4]{};
        float look_hold[4]{};   // view_look_* of a button: left right up down
        float vx = 0.f, vy = 0.f; // the camera's own speed, eased
        double px = -1.0, py = -1.0; // the pointer, finer than whole pixels
        // the test's script
        std::vector<std::pair<double, std::string>> script;
        std::size_t script_i = 0;
        double script_t0 = -1.0;
        int bad = 0;
        float mark[2]{}; // where the walker stood
    } pad;

    const auto pad_start = [&]() {
        if (pad_link.state != 0) return;
        if (pad_link.starter.joinable()) pad_link.starter.join();
        pad_link.state = 1;
        pad.sent = false;
        const auto u8 = [](const std::filesystem::path& p) {
            const auto s = p.u8string();
            return std::string(s.begin(), s.end());
        };
        pad_link.starter = std::thread([&link = pad_link, root = u8(cfg.omsi_root), own = u8(pad_file("feditor_controles.cfg")),
                                        hwnd = glfwGetWin32Window(window)]() {
            // (checked first: a delay-loaded DLL that is missing is an SEH exception)
            if (!LoadLibraryW(L"omsi_vehicle_ffi.dll")) {
                link.state = -1;
                return;
            }
            const OoLogFn logfn = +[](int32_t level, const char* msg) {
                if (level >= 2) log::error(msg);
                else if (level == 1) log::warn(msg);
                else log::info(msg);
            };
            link.state = oo_ctl_start(root.c_str(), own.c_str(), hwnd, logfn) == 1 ? 2 : -1;
        });
    };
    const auto pad_send_settings = [&]() {
        const auto& p = pad_prefs;
        OoCtlSettings s{};
        s.enabled = p.on;
        // (driving with the keys or the mouse the wheel is left alone)
        pad.ff_sent = p.ff && (p.wheel || !bus_drive_active);
        s.ff_enabled = pad.ff_sent;
        s.ff_gain = p.gain * 0.01f;
        s.ff_road = p.road * 0.01f;
        s.ff_engine = p.engine * 0.01f;
        s.deadzone = p.dz * 0.01f;
        s.pad_deadzone = p.pad_dz * 0.01f;
        s.steer_gain = 100.f / (std::max)(p.lock, 25.f);
        s.pedal_throttle = 1.f / p.thr; // (openOMSI's strength goes the other way: more = a harder pedal)
        s.pedal_brake = 1.f / p.brk;
        oo_ctl_settings(&s);
        if (!pad.sent)
            for (const auto& d : p.off) oo_ctl_set(d.c_str(), "off", 0, "");
        pad.sent = true;
    };

    // One way of driving at a time: the keys, the mouse (O) or the wheel and pedals, gamepad or joystick (K).
    const auto wheel_drive_set = [&](bool on) {
        namespace i18n = omsi::ui::i18n;
        if (on && pad_link.state == 2 && pad.out.devices == 0) {
            panel.set_status(i18n::tr_lit("No hay ningún volante ni mando conectado. Se configura en Ajustes > Controles."));
            return;
        }
        pad_prefs.wheel = on;
        pad_prefs.wheel_told = true;
        if (on) pad_prefs.on = true, mouse_drive.on = false;
        if (omsi_bus && omsi_bus->oo && !autopilot.on && (on || !mouse_drive.on)) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
        if (pad_link.state == 2) pad_send_settings();
        pad_save();
        panel.set_status(on ? i18n::tr_lit("Manejo con volante o mando (K). El mouse no toca el bus.") : i18n::tr_lit("Volante apagado (K): manejo con teclado"));
        log::info(std::string("omsi bus: wheel driving ") + (on ? "ON" : "OFF"));
    };
    // The pointer kept inside the window while a bus is driven (another monitor beside it): let go in pause, with
    // Escape and when another program comes to the front.
    struct PointerHold {
        bool on = false;
        void set(HWND w, bool want) {
            RECT r{};
            if (want && w && GetClientRect(w, &r) && r.right > 8 && r.bottom > 8) {
                POINT a{r.left, r.top}, b{r.right, r.bottom};
                ClientToScreen(w, &a);
                ClientToScreen(w, &b);
                r = {a.x, a.y, b.x, b.y};
                RECT now{};
                // (Windows forgets it by itself with every change of window)
                if (!on || !GetClipCursor(&now) || !EqualRect(&now, &r)) ClipCursor(&r);
                on = true;
            } else if (on) {
                ClipCursor(nullptr);
                on = false;
            }
        }
        ~PointerHold() { set(nullptr, false); }
    } pointer_hold;
    // Every frame: K, the pointer, and what reminds the player of the keys (drive_hint, drawn with the picture).
    struct DriveHint {
        bool was_driving = false, drove = false;
        double from = -1.0, next = 0.0; // shown since; the next one
    } drive_hint;
    const auto drive_mode_frame = [&]() {
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        static bool s_k_was = false;
        const bool k = driving && editor_keys_live_for_bus() && glfwGetKey(window, GLFW_KEY_K) == GLFW_PRESS &&
                       glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) != GLFW_PRESS && glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) != GLFW_PRESS &&
                       glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) != GLFW_PRESS && glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) != GLFW_PRESS;
        if (k && !s_k_was) wheel_drive_set(!pad_prefs.wheel);
        s_k_was = k;
        if (mouse_drive.on && pad_prefs.wheel) { // (O: the mouse has it now)
            pad_prefs.wheel = false;
            pad_save();
        }
        if (pad_link.state == 2 && pad.sent && pad.ff_sent != (pad_prefs.ff && (pad_prefs.wheel || !bus_drive_active))) pad_send_settings();
        const HWND hwnd = glfwGetWin32Window(window);
        pointer_hold.set(hwnd, driving && !sim_paused && pad_prefs.hold_mouse && !pad_sim && !ui::ui_auto_active() && GetForegroundWindow() == hwnd);
        const double now = glfwGetTime();
        if (driving != drive_hint.was_driving) {
            drive_hint.drove |= driving;
            drive_hint.next = now;
            drive_hint.from = -1.0;
        }
        drive_hint.was_driving = driving;
        if (now >= drive_hint.next) drive_hint.from = now, drive_hint.next = now + 300.0;
    };

    // --- keys and the pointer's button for the editor -------------------------------------------------------------
    // A pad's button becomes the key or the click the editor already knows, so every tool, window and shortcut takes
    // it as it is. Only while the editor's window is the one in front; what is down goes up when it leaves.
    const auto pad_can_press = [&]() {
        return !pad_sim && !ui::ui_auto_active() && GetForegroundWindow() == glfwGetWin32Window(window);
    };
    const auto pad_input = [&](WORD vk, bool down) {
        INPUT in{};
        if (vk == VK_LBUTTON || vk == VK_RBUTTON) {
            // (the buttons swapped in Windows: what is sent is the other one)
            const bool left = (vk == VK_LBUTTON) != (GetSystemMetrics(SM_SWAPBUTTON) != 0);
            in.type = INPUT_MOUSE;
            in.mi.dwFlags = left ? (down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP) : (down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP);
        } else {
            in.type = INPUT_KEYBOARD;
            in.ki.wVk = vk;
            in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
            in.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (vk == VK_DELETE ? KEYEVENTF_EXTENDEDKEY : 0);
        }
        SendInput(1, &in, sizeof(in));
    };
    const auto pad_tap = [&](WORD vk) {
        if (!vk || !pad_can_press()) return;
        for (const auto& t : pad.taps)
            if (t.vk == vk) return; // (still down)
        pad_input(vk, true);
        pad.taps.push_back({vk, glfwGetTime() + 0.06});
    };
    const auto pad_chord = [&](ui::EditorAction a) {
        if (ImGui::GetIO().WantTextInput) return; // (it would be typed)
        const auto& c = editor_shortcuts.chords[static_cast<std::size_t>(a)];
        if (c.ctrl) pad_tap(VK_CONTROL);
        if (c.shift) pad_tap(VK_SHIFT);
        if (c.alt) pad_tap(VK_MENU);
        pad_tap(static_cast<WORD>(c.vk));
    };
    const auto pad_let_go = [&](bool all) {
        const double now = glfwGetTime();
        for (std::size_t i = pad.taps.size(); i-- > 0;) // (the key before its Ctrl)
            if (all || now >= pad.taps[i].up_at) {
                pad_input(pad.taps[i].vk, false);
                pad.taps.erase(pad.taps.begin() + static_cast<std::ptrdiff_t>(i));
            }
        if (all && pad.lmb) pad_input(VK_LBUTTON, false), pad.lmb = false;
        if (all)
            for (int i = 0; i < 4; ++i) pad.dpad_on[i] = false, pad.dpad[i] = 0.f;
    };

    const auto pad_edit_button = [&](const std::string& b, bool down) {
        static const char* kDirs[4] = {"DPadUp", "DPadRight", "DPadDown", "DPadLeft"};
        for (int i = 0; i < 4; ++i)
            if (b == kDirs[i]) {
                if (down) glfwGetCursorPos(window, &pad.px, &pad.py); // (from where the pointer is)
                pad.dpad_on[i] = down;
                pad.dpad[i] = 0.f;
                return;
            }
        if (b == "South") { // choose, confirm, drag while held
            if (down && !pad.lmb && pad_can_press()) pad_input(VK_LBUTTON, true), pad.lmb = true;
            else if (!down && pad.lmb) pad_input(VK_LBUTTON, false), pad.lmb = false;
            return;
        }
        if (!down) return;
        if (b == "East") pad_tap(VK_ESCAPE);
        else if (b == "LeftTrigger") history_step_wanted = -1;
        else if (b == "RightTrigger") history_step_wanted = 1;
        else if (b == "West") pad_chord(ui::EditorAction::Grab);
        else if (b == "North") pad_chord(ui::EditorAction::Rotate);
        else if (b == "Start") pad_tap(VK_RETURN);
        else if (b == "Select") {
            ui::g_settings_page_request = 6;
            panel.imgui_state().options_editor_open = true;
        } else if (b == "RightThumb") pad_tap(VK_RBUTTON); // the camera goes to the pointer, as a right click
        else if (b == "LeftThumb") {
            int w = 1, h = 1;
            glfwGetWindowSize(window, &w, &h);
            if (pad_can_press()) glfwSetCursorPos(window, w * 0.5, h * 0.5);
        }
    };

    // On foot (F7): A jumps, Y gets on and off the bus, the left stick pressed in runs. Start, Back and the cross are the
    // menu's and the phone's (mod_play_mode, mod_phone).
    const auto pad_walk_button = [&](const std::string& b, bool down) {
        if (b == "LeftThumb") walk_pad.run = down;
        else if (!down || play_shared.menu || play_shared.phone_keys || ImGui::GetIO().WantTextInput) return;
        else if (b == "South") pad_tap(VK_SPACE);
        else if (b == "North") pad_tap(VK_F7);
    };

    // --- the bus ---------------------------------------------------------------------------------------------------
    const auto pad_bus_action = [&](const std::string& name, bool down, bool repeat) {
        std::string n = name;
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // (the pad is the phone's or the menu's: mod_play_mode. What was held is let go all the same, and the menu opens)
        if (down && (play_shared.phone_keys || play_shared.menu) && n != "open_menu" && n != "open_mainmenue") return;
        static const char* kLook[4] = {"view_look_left", "view_look_right", "view_look_up", "view_look_down"};
        for (int i = 0; i < 4; ++i)
            if (n == kLook[i]) {
                pad.look_hold[i] = down ? 1.f : 0.f;
                return;
            }
        const bool view = n.rfind("view_", 0) == 0;
        if (!view && n != "sim_pause" && n != "open_menu" && n != "open_mainmenue" && n != "get_up" && n != "toggel_ctrler" &&
            n != "toggel_mouse_ctrl") {
            if (omsi_bus && omsi_bus->oo) oo_ctl_action(omsi_bus->oo, name.c_str(), down ? 1 : 0, repeat ? 1 : 0);
            else if (omsi_bus && !repeat) bus_key(*omsi_bus, name, down);
            return;
        }
        if (!down || repeat || !omsi_bus) return;
        const int n_drv = static_cast<int>(omsi_bus->doc.driver_cameras.size()), n_pax = static_cast<int>(omsi_bus->doc.passenger_cameras.size());
        const int mode_was = bus_cam_mode;
        if (n == "view_toggle_interior") bus_cam_mode = bus_cam_mode == 1 ? 2 : 1;
        else if (n == "view_toggle_viewpoint") bus_cam_mode = bus_cam_mode == 1 ? 3 : bus_cam_mode == 3 ? 2 : bus_cam_mode == 2 ? 4 : 1;
        else if (n == "view_toggle_viewpoint_inverse") bus_cam_mode = bus_cam_mode == 1 ? 4 : bus_cam_mode == 4 ? 2 : bus_cam_mode == 2 ? 3 : 1;
        else if (n == "view_set_driver" || n == "view_driver") bus_cam_mode = 1;
        else if (n == "view_set_passenger" || n == "view_passenger") bus_cam_mode = 3;
        else if (n == "view_set_outside" || n == "view_outside") bus_cam_mode = 2;
        else if (n == "view_set_map") bus_cam_mode = 4;
        else if (n == "view_interiorcam_plus" || n == "view_interiorcam_minus") {
            const int k = bus_cam_mode == 3 ? n_pax : n_drv, step = n == "view_interiorcam_plus" ? 1 : -1;
            int& i = bus_cam_mode == 3 ? bus_cam_pax_idx : bus_cam_driver_idx;
            if (k > 0 && (bus_cam_mode == 1 || bus_cam_mode == 3)) i = ((i + step) % k + k) % k, bus_cam_need_snap = true;
        } else if (n == "view_reset_direction") bus_cam_need_snap = true;
        else if (n == "view_reset_all_directions") {
            bus_cam_driver_idx = (std::max)(0, omsi_bus->doc.std_driver_camera_index);
            bus_cam_pax_idx = 0;
            bus_cam_need_snap = true;
        } else if (n == "sim_pause") {
            namespace i18n = omsi::ui::i18n;
            if (coop.role() != omsi::coop::Role::None) panel.set_status(i18n::tr_lit("En línea no se puede pausar."));
            else {
                set_sim_paused(!sim_paused);
                drive_resume.valid = false;
                panel.set_status(sim_paused ? i18n::tr_lit("PAUSA") : i18n::tr_lit("Simulación en marcha"));
            }
        } else if (n == "toggel_ctrler") {
            wheel_drive_set(!pad_prefs.wheel);
        } else if (n == "toggel_mouse_ctrl") {
            mouse_drive.on = !mouse_drive.on;
            mouse_drive.fade = 1.f;
            if (!mouse_drive.on && omsi_bus->oo) oo_set_analog(omsi_bus->oo, 0, 0.f, 0.f, 0.f);
        } else if (n == "open_menu" || n == "open_mainmenue" || n == "get_up") pad_tap(VK_ESCAPE); // whatever Escape does there
        if (mode_was != bus_cam_mode) bus_cam_need_snap = true;
    };

    // --- moving the editor's camera -------------------------------------------------------------------------------
    const auto pad_camera = [&](float dt) {
        const auto& o = pad.out;
        const float ease = 1.f - std::exp(-dt / 0.07f);
        pad.vx += (o.left[0] - pad.vx) * ease;
        pad.vy += (o.left[1] - pad.vy) * ease;
        const float speed = pad_prefs.cam * 0.01f;
        if (std::fabs(pad.vx) + std::fabs(pad.vy) > 0.002f) {
            // across the ground, as far a second as the view is wide: near things slowly, a town at once. The view's own
            // right comes from two of its rays: the picture may be mirrored
            const auto l = camera.make_pick_ray(400.f, 500.f, 1000.f, 1000.f), r = camera.make_pick_ray(600.f, 500.f, 1000.f, 1000.f);
            const float fx = -std::cos(camera.theta), fy = -std::sin(camera.theta);
            float rx = l && r ? r->dir.x - l->dir.x : fy, ry = l && r ? r->dir.y - l->dir.y : -fx;
            if (const float n = std::hypot(rx, ry); n > 1e-6f) rx /= n, ry /= n;
            const float reach = camera.fly_mode ? camera.fly_speed : (std::max)(6.f, camera.radius * 1.1f);
            const float k = reach * speed * dt;
            // (a little push is a fine move)
            const float push = (std::min)(1.f, std::hypot(pad.vx, pad.vy));
            camera.target_x += (fx * pad.vy + rx * pad.vx) * push * k;
            camera.target_y += (fy * pad.vy + ry * pad.vx) * push * k;
            if (!camera.fly_mode && camera.ground_follow && camera.sample_ground_xy)
                if (const auto z = camera.sample_ground_xy(camera.target_x, camera.target_y)) {
                    camera.target_z += (*z - camera.target_z) * (1.f - std::exp(-dt / 0.12f));
                    camera.ground_z = camera.target_z;
                }
        } else pad.vx = pad.vy = 0.f;
        const float turn = 1.9f * speed * dt; // radians a second at the end of the stick
        const auto curve = [](float v) { return v * std::fabs(v); };
        if (o.right[0] != 0.f || o.right[1] != 0.f) {
            const float th = camera.theta + (camera.mirror_x ? 1.f : -1.f) * curve(o.right[0]) * turn;
            const float ph = std::clamp(camera.phi + curve(o.right[1]) * turn * 0.7f, 0.1f, 3.14159265f - 0.1f);
            if (camera.fly_mode) camera.set_fly_look(th - 3.14159265f, ph - 1.57079633f);
            else camera.theta = th, camera.phi = ph;
        }
        if (const float z = o.triggers[1] - o.triggers[0]; std::fabs(z) > 0.02f) {
            if (camera.fly_mode) { // (flying there is no distance to what is looked at: along the view, up and down with it)
                const float k = camera.fly_speed * speed * z * dt, sp = std::sin(camera.phi);
                camera.target_x -= sp * std::cos(camera.theta) * k;
                camera.target_y -= sp * std::sin(camera.theta) * k;
                camera.target_z -= std::cos(camera.phi) * k;
            } else camera.radius = std::clamp(camera.radius * std::exp(-1.6f * z * speed * dt), camera.min_radius, camera.max_radius);
        }
        // the cross moves the pointer: a pixel at a tap, faster the longer it is held
        float mx = 0.f, my = 0.f;
        // (the mouse moved meanwhile: it is the mouse's until the cross is let go)
        if (pad.dpad_on[0] || pad.dpad_on[1] || pad.dpad_on[2] || pad.dpad_on[3]) {
            double cx = 0.0, cy = 0.0;
            glfwGetCursorPos(window, &cx, &cy);
            if (std::fabs(cx - pad.px) > 2.0 || std::fabs(cy - pad.py) > 2.0)
                for (bool& on : pad.dpad_on) on = false;
        }
        for (int i = 0; i < 4; ++i) {
            if (!pad.dpad_on[i]) continue;
            const bool first = pad.dpad[i] == 0.f;
            pad.dpad[i] += dt;
            const float v = first ? 1.f : pad.dpad[i] < 0.18f ? 0.f : (std::min)(1100.f, 90.f + 900.f * (pad.dpad[i] - 0.18f)) * pad_prefs.pointer * 0.01f * dt;
            if (i == 0) my -= v;
            else if (i == 1) mx += v;
            else if (i == 2) my += v;
            else mx -= v;
        }
        if ((mx != 0.f || my != 0.f) && pad_can_press()) {
            int w = 1, h = 1;
            glfwGetWindowSize(window, &w, &h);
            pad.px = std::clamp(pad.px + mx, 0.0, static_cast<double>(w - 1));
            pad.py = std::clamp(pad.py + my, 0.0, static_cast<double>(h - 1));
            glfwSetCursorPos(window, pad.px, pad.py);
        }
    };

    // --- the simulated devices' script (FEDITOR_SIM_CONTROLS=<file>): "<seconds> <command>" a line ------------------
    // Commands: those of oo_ctl_sim (wheel, axis wheel 0 0.5, button pad 1 1, ...); `page` opens Ajustes > Controles;
    // `drive` / `leave` the bus; `pause`; `log`; `expect <what> <from> <to>`; `end` closes the editor.
    if (pad_sim && std::strcmp(pad_sim, "1") != 0) {
        std::ifstream f{std::filesystem::path(pad_sim)};
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            char* end = nullptr;
            const double t = std::strtod(line.c_str(), &end);
            if (end == line.c_str() || !*end) continue;
            pad.script.emplace_back(t, std::string(end + 1));
        }
        log::info("CONTROLS_TEST script lines=" + std::to_string(pad.script.size()));
    }
    const auto pad_value = [&](const std::string& what) -> float {
        OoStatus st{};
        if (omsi_bus && omsi_bus->oo) oo_status(omsi_bus->oo, &st);
        const auto& o = pad.out;
        if (what == "devices") return static_cast<float>(o.devices);
        if (what == "used") return static_cast<float>(o.used);
        if (what == "steering") return o.steering;
        if (what == "throttle") return o.throttle;
        if (what == "brake") return o.brake;
        if (what == "force") return o.force;
        if (what == "kmh") return std::fabs(st.speed_kmh);
        if (what == "engine") return static_cast<float>(st.engine_running);
        if (what == "driving") return bus_drive_active ? 1.f : 0.f;
        if (what == "paused") return sim_paused ? 1.f : 0.f;
        if (what == "view") return static_cast<float>(bus_cam_mode);
        if (what == "cam_x") return camera.target_x;
        if (what == "cam_y") return camera.target_y;
        if (what == "radius") return camera.radius;
        if (what == "walking") return coop_walk_active ? 1.f : 0.f;
        if (what == "walk_x") return walk.x;
        if (what == "walk_y") return walk.y;
        if (what == "walk_yaw") return walk.yaw;
        if (what == "moved") return std::hypot(walk.x - pad.mark[0], walk.y - pad.mark[1]); // since `mark`
        if (what == "undo") return static_cast<float>(undo_stack.size());
        if (what == "redo") return static_cast<float>(redo_stack.size());
        return std::numeric_limits<float>::quiet_NaN();
    };
    const auto pad_script = [&]() {
        const double now = glfwGetTime();
        if (pad.script_t0 < 0.0) {
            if (stream_phase != StreamPhase::Idle) return; // (from when the map is there)
            pad.script_t0 = now;
        }
        while (pad.script_i < pad.script.size() && now - pad.script_t0 >= pad.script[pad.script_i].first) {
            const std::string cmd = pad.script[pad.script_i++].second;
            std::istringstream in(cmd);
            std::string word, what;
            in >> word;
            if (word == "expect") {
                float lo = 0.f, hi = 0.f;
                in >> what >> lo >> hi;
                const float v = pad_value(what);
                const bool good = v >= lo && v <= hi;
                if (!good) ++pad.bad;
                log::info(std::string("CONTROLS_TEST ") + (good ? "ok " : "FAIL ") + cmd + " is " + std::to_string(v));
                continue;
            }
            log::info("CONTROLS_TEST " + cmd);
            if (word == "page") {
                ui::g_settings_page_request = 6;
                panel.imgui_state().options_editor_open = true;
            } else if (word == "drive") {
                if (omsi_bus && !bus_drive_active) {
                    bus_drive_active = true;
                    camera.editor_nav = false;
                    bus_cam_mode = 1;
                    bus_cam_need_snap = true;
                    apply_bus_camera(*omsi_bus);
                }
            } else if (word == "leave") exit_bus_drive();
            else if (word == "view") bus_cam_mode = 2, bus_cam_need_snap = true; // (from outside)
            else if (word == "pause") set_sim_paused(!sim_paused);
            else if (word == "foot") { coop_walk_active ? coop_walk_exit() : coop_walk_enter(); }
            else if (word == "mark") pad.mark[0] = walk.x, pad.mark[1] = walk.y;
            else if (word == "log") {
                std::string t;
                for (const char* k : {"devices", "used", "steering", "throttle", "brake", "force", "kmh", "engine", "driving", "paused", "view", "cam_x",
                                      "cam_y", "radius", "walking", "walk_x", "walk_y", "walk_yaw", "undo", "redo"})
                    t += std::string(" ") + k + "=" + std::to_string(pad_value(k));
                log::info("CONTROLS_TEST state" + t);
            } else if (word == "end") {
                log::info("CONTROLS_TEST end failed=" + std::to_string(pad.bad));
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            } else oo_ctl_sim(cmd.c_str());
        }
    };

    // Every frame, before the bus's tick and the camera's.
    const auto pad_frame = [&](float dt) {
        drive_mode_frame();
        if (pad_link.state == 0) {
            if (pad_prefs.on) pad_start();
            return;
        }
        walk_pad.on = false;
        if (pad_link.state != 2) return;
        if (!pad_prefs.on) { // off: the bus has its keys back and the thread goes too
            OoCtlFrame none{};
            (void)oo_ctl_frame(omsi_bus ? omsi_bus->oo : nullptr, &none, &pad.out);
            pad_let_go(true);
            pad_link.stop();
            pad.out = OoCtlOut{};
            pad.capture.clear();
            pad.captured = -1;
            return;
        }
        // (the page went away while it waited for a button)
        if ((!pad.capture.empty() || pad.captured >= 0) && !panel.imgui_state().options_editor_open) pad.capture.clear(), pad.captured = -1;
        if (!pad.sent) pad_send_settings();
        const bool focused = pad_sim || glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        const bool driving = bus_drive_active && omsi_bus && omsi_bus->oo;
        // Who has a wheel ready on the desk drives with it, the first time too: the keys and the mouse are for who has none.
        // (the list of what is connected is only made once somebody has asked for it: a few seconds of asking)
        static bool s_drove = false;
        static double s_look_until = -1.0;
        if (driving && !s_drove) s_look_until = glfwGetTime() + 6.0;
        if (driving && glfwGetTime() < s_look_until && !pad_prefs.wheel && !pad_prefs.wheel_told && !mouse_drive.on && pad.out.devices > 0) {
            std::string all(16384, '\0');
            all.resize((std::min)(all.size(), static_cast<std::size_t>(oo_ctl_devices(all.data(), all.size()))));
            std::istringstream in(all);
            for (std::string l; std::getline(in, l);) { // D name gamepad ff buttons set_up off
                std::vector<std::string> w;
                std::istringstream row(l);
                for (std::string c; std::getline(row, c, '\t');) w.push_back(c);
                if (w.size() < 7 || w[0] != "D" || w[2] != "0" || w[3] == "0" || w[4].starts_with('-') || w[5] == "0" || w[6][0] != '0') continue;
                wheel_drive_set(true);
                s_look_until = -1.0;
                break;
            }
        }
        s_drove = driving;
        OoCtlFrame f{};
        f.dt = std::clamp(dt, 0.f, 0.1f);
        f.focused = focused;
        f.driving = driving;
        f.paused = sim_paused;
        f.analog = pad_prefs.wheel && !autopilot.on && !mouse_drive.on;
        f.capture = !pad.capture.empty() || pad.captured >= 0;
        duty_place.pad_pedal = 0.f;
        if (!oo_ctl_frame(omsi_bus ? omsi_bus->oo : nullptr, &f, &pad.out)) return;
        if (f.analog) duty_place.pad_pedal = (std::max)(pad.out.throttle, pad.out.brake);
        char name[256];
        int32_t down = 0;
        for (int i = 0; i < 64; ++i) {
            const int kind = oo_ctl_event(name, sizeof(name), &down);
            if (!kind) break;
            namespace i18n = omsi::ui::i18n;
            if (kind == 1 || kind == 2) pad_bus_action(name, down != 0, kind == 2);
            else if (kind == 3) {
                if (coop_walk_active && !bus_drive_active) pad_walk_button(name, down != 0);
                if (!down || (pad_prefs.edit && !coop_walk_active && !bus_drive_active)) pad_edit_button(name, down != 0);
            } else if (kind == 4) {
                const std::string s = name;
                const auto tab = s.find('\t');
                if (tab != std::string::npos && !pad.capture.empty() && s.compare(0, tab, pad.capture) == 0)
                    pad.captured = std::atoi(s.c_str() + tab + 1), pad.capture.clear();
            } else if (kind == 5) panel.set_status(std::string(i18n::tr_lit("Control nuevo, listo para manejar: ")) + name + i18n::tr_lit(" (manejando, K lo prende; se ajusta en Ajustes > Controles)"));
            else if (kind == 6) panel.set_status(std::string(i18n::tr_lit("Control sin configurar: ")) + name + i18n::tr_lit(" (asigná sus ejes en Ajustes > Controles)"));
            else if (kind == 7) pad.note = down ? i18n::tr_lit("Listo: el volante empuja para el lado correcto.")
                                               : i18n::tr_lit("No se pudo medir. Soltá el volante cerca del centro y probá de nuevo.");
        }
        if (!focused) pad_let_go(true);
        else if (!pad.taps.empty()) pad_let_go(false); // (a tap lasts some frames: the keys are read once in each)
        if (driving) {
            // the right stick, an axis or a button that looks round: the head turns, 120 degrees a second at the most
            const float lx = std::clamp(pad.out.look[0] + pad.look_hold[1] - pad.look_hold[0], -1.f, 1.f);
            const float ly = std::clamp(pad.out.look[1] + pad.look_hold[3] - pad.look_hold[2], -1.f, 1.f);
            if (lx != 0.f || ly != 0.f) bus_cam_look_dth -= lx * 2.1f * f.dt, bus_cam_look_dph -= ly * 1.4f * f.dt;
        } else {
            for (auto& v : pad.look_hold) v = 0.f;
            if (pad.out.pad && pad_prefs.edit && camera.editor_nav && !bus_drive_active && !coop_walk_active) pad_camera(f.dt);
        }
        if (!coop_walk_active) walk_pad.run = false;
        else if (!driving && pad.out.pad) {
            // (the arrows and the pad are the phone's while it is open: mod_phone)
            const bool idle = play_shared.phone_keys || play_shared.menu;
            walk_pad.on = true;
            walk_pad.side = idle ? 0.f : pad.out.left[0], walk_pad.ahead = idle ? 0.f : pad.out.left[1];
            walk_pad.turn = idle ? 0.f : pad.out.right[0], walk_pad.look = idle ? 0.f : pad.out.right[1];
        }
        if (pad.script_i < pad.script.size()) pad_script();
    };

    // --- Ajustes > Controles ---------------------------------------------------------------------------------------
    const auto pad_read_list = [&]() {
        if (pad_link.state != 2 || glfwGetTime() - pad.list_t < 0.05) return;
        pad.list_t = glfwGetTime();
        static std::string buf;
        if (buf.size() < 4096) buf.resize(4096);
        const std::size_t need = oo_ctl_devices(buf.data(), buf.size());
        if (need >= buf.size()) { // (the next one has the room)
            buf.resize(need + 1024);
            return;
        }
        std::vector<PadDevice> out;
        std::istringstream in(std::string(buf.data(), need));
        std::string line;
        while (std::getline(in, line)) {
            std::vector<std::string> w;
            for (std::size_t a = 0;;) {
                const auto b = line.find('\t', a);
                w.push_back(line.substr(a, b == std::string::npos ? b : b - a));
                if (b == std::string::npos) break;
                a = b + 1;
            }
            const auto num = [&](std::size_t i) { return i < w.size() ? std::atoi(w[i].c_str()) : 0; };
            if (w[0] == "D" && w.size() >= 7) {
                PadDevice d;
                d.name = w[1];
                d.gamepad = num(2) != 0, d.ff = num(3) != 0, d.here = num(4) >= 0, d.set_up = num(5) != 0, d.off = num(6) != 0;
                out.push_back(std::move(d));
            } else if (out.empty()) continue;
            else if (w[0] == "A" && w.size() >= 6) out.back().axes.push_back({num(1), static_cast<float>(std::atof(w[2].c_str())), num(3), num(4) != 0, num(5)});
            else if (w[0] == "B" && w.size() >= 5) out.back().buttons.push_back({num(1), num(2) != 0, num(3) != 0, w[4]});
            else if (w[0] == "F")
                for (std::size_t i = 1; i < w.size() && i <= 8; ++i) out.back().force[i - 1] = static_cast<float>(std::atof(w[i].c_str()));
        }
        pad.devices = std::move(out);
    };
    struct PadAction { const char* action; const char* label; };
    static const PadAction kPadActions[] = {
        {"doors_all", "Todas las puertas"}, {"door_1", "Puerta 1"}, {"door_2", "Puerta 2"}, {"door_3", "Puerta 3"},
        {"doors_release", "Habilitar puertas"}, {"blinker_left_toggle", "Giro a la izquierda"}, {"blinker_right_toggle", "Giro a la derecha"},
        {"blinker_left_set", "Palanca de giro: izquierda"}, {"blinker_right_set", "Palanca de giro: derecha"}, {"blinker_off", "Palanca de giro: centro"},
        {"blinker_warn_toggle", "Balizas"}, {"horn", "Bocina"}, {"parking_brake_toggle", "Freno de mano"},
        {"kw_m_enginestart", "Arrancar el motor"}, {"cp_batterietrennschalter_toggle", "Batería"},
        {"automatic_D", "Automática: D"}, {"automatic_N", "Automática: N"}, {"automatic_R", "Automática: R"},
        {"gear_up", "Subir un cambio"}, {"gear_down", "Bajar un cambio"},
        {"kw_s_R_fest", "Palanca de cambios: R"}, {"kw_s_1_fest", "Palanca de cambios: 1"}, {"kw_s_2_fest", "Palanca de cambios: 2"},
        {"kw_s_3_fest", "Palanca de cambios: 3"}, {"kw_s_4_fest", "Palanca de cambios: 4"}, {"kw_s_5_fest", "Palanca de cambios: 5"},
        {"kw_s_6_fest", "Palanca de cambios: 6"},
        {"kw_standlicht_toggle", "Luces de posición"}, {"kw_scheinwerfer_toggle", "Luces bajas"}, {"kw_fernlicht_toggle", "Luces altas"},
        {"kw_wipermode_up", "Limpiaparabrisas"}, {"cp_licht_unterdeck_toggle", "Luces del salón"}, {"cp_fahrerlicht_toggle", "Luz del chofer"},
        {"ticket_give", "Dar el boleto"},
        {"view_toggle_interior", "Vista: cabina o afuera"}, {"view_toggle_viewpoint", "Vista siguiente"},
        {"view_interiorcam_plus", "Cámara siguiente de la cabina"}, {"view_interiorcam_minus", "Cámara anterior de la cabina"},
        {"view_look_left", "Mirar a la izquierda"}, {"view_look_right", "Mirar a la derecha"}, {"view_look_up", "Mirar arriba"},
        {"view_look_down", "Mirar abajo"}, {"view_reset_direction", "Mirar al frente"},
        {"sim_pause", "Pausa"}, {"open_menu", "Escape"}, {"toggel_mouse_ctrl", "Manejar con el mouse"},
        {"toggel_ctrler", "Manejar con volante o mando"},
    };
    const auto pad_page = [&]() {
        namespace i18n = omsi::ui::i18n;
        const auto T = [](const char* s) { return i18n::tr_lit(s); };
        auto& p = pad_prefs;
        bool save = false;
        ImGui::PushID("pads");
        const auto head = [&](const char* t) {
            ImGui::Spacing();
            ImGui::SeparatorText(t);
        };
        const auto tip = [&](const char* t) {
            if (!t || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(380.f);
            ImGui::TextUnformatted(t);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        };
        const auto left = [&](const char* t, const char* help) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(t);
            tip(help);
            ImGui::SameLine(230.f);
            ImGui::SetNextItemWidth(250.f);
        };
        const auto tick = [&](const char* t, bool* v, const char* help = nullptr) {
            ImGui::PushID(t);
            left(t, help);
            const bool c = ImGui::Checkbox("##v", v);
            tip(help);
            ImGui::PopID();
            save |= c;
            return c;
        };
        // (live while it is dragged, saved when it is let go)
        const auto bar = [&](const char* t, float* v, float lo, float hi, const char* fmt, const char* help = nullptr) {
            ImGui::PushID(t);
            left(t, help);
            if (ImGui::SliderFloat("##v", v, lo, hi, fmt, ImGuiSliderFlags_AlwaysClamp) && pad_link.state == 2) pad_send_settings();
            const bool done = ImGui::IsItemDeactivatedAfterEdit();
            tip(help);
            ImGui::PopID();
            save |= done;
            return done;
        };

        pad_read_list();
        tick(T("Usar volantes, mandos y joysticks"), &p.on, T("El teclado y el mouse siguen andando igual. Apagado no se lee ningún control."));
        if (pad_link.state == -1) ImGui::TextColored(ImVec4(1.f, 0.6f, 0.3f, 1.f), "%s", T("Falta omsi_vehicle_ffi.dll al lado del editor."));
        if (!p.on || pad_link.state != 2) pad.devices.clear();
        {
            // (long names: written after the box)
            const auto box = [&](const char* t, bool* v, const char* help) {
                const bool c = ImGui::Checkbox(t, v);
                tip(help);
                save |= c;
                return c;
            };
            bool w = p.wheel;
            if (box(T("Manejar con volante o mando (K)"), &w, T("Manejando, K lo prende y lo apaga. El mouse (O) y el volante nunca van juntos: al prender uno se apaga el otro.")))
                wheel_drive_set(w);
            box(T("El mouse no sale de la ventana al manejar"), &p.hold_mouse, T("Para cuando hay más de un monitor. Se suelta con Escape, en pausa y al cambiar de programa."));
            box(T("Recordar las teclas al manejar"), &p.hints, T("Cada cinco minutos, unos segundos: cómo dejar de manejar y cómo volver."));
            box(T("Pausar al cambiar de ventana"), &p.rest_away, T("Con otro programa adelante todo queda en pausa y casi no usa la placa de video ni el procesador. Al volver sigue solo. En línea no se pausa."));
        }
        static int s_tab = 0; // 0 the wheel and its force, 1 axes and buttons, 2 editing
        ImGui::Spacing();
        if (ImGui::BeginTabBar("##ctl_tabs")) {
            const char* tabs[3] = {T("Volante y fuerza"), T("Ejes y botones"), T("Editar con mando")};
            for (int i = 0; i < 3; ++i)
                if (ImGui::BeginTabItem(tabs[i])) {
                    s_tab = i;
                    ImGui::EndTabItem();
                }
            ImGui::EndTabBar();
        }
        if (s_tab != 1 && (!pad.capture.empty() || pad.captured >= 0)) pad.capture.clear(), pad.captured = -1;

        if (s_tab != 2) head(T("Conectados"));
        if (s_tab != 2 && pad.devices.empty()) ImGui::TextDisabled("%s", T("Nada conectado. Al enchufar un control aparece solo, sin reiniciar."));
        if (s_tab != 2 && !pad.devices.empty()) {
            auto it = std::find_if(pad.devices.begin(), pad.devices.end(), [&](const PadDevice& d) { return d.name == pad.page; });
            if (it == pad.devices.end()) it = pad.devices.begin(), pad.page = it->name;
            ImGui::SetNextItemWidth(-1.f);
            const auto text = [&](const PadDevice& d) { return d.here ? d.name : d.name + "  " + T("(desconectado)"); };
            if (ImGui::BeginCombo("##dev", text(*it).c_str())) {
                for (std::size_t i = 0; i < pad.devices.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Selectable(text(pad.devices[i]).c_str(), pad.devices[i].name == pad.page))
                        pad.page = pad.devices[i].name, pad.capture.clear(), pad.captured = -1, pad.note.clear();
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            it = std::find_if(pad.devices.begin(), pad.devices.end(), [&](const PadDevice& d) { return d.name == pad.page; });
            const PadDevice d = *it; // (a copy: the list is read again meanwhile)
            const char* const dn = d.name.c_str();
            ImGui::PushID(dn);
            const auto set = [&](const char* what, int i, const std::string& v) { oo_ctl_set(dn, what, i, v.c_str()); };
            bool used = !d.off;
            if (tick(T("Usar este control"), &used)) {
                set(used ? "on" : "off", 0, "");
                std::erase(p.off, d.name);
                if (!used) p.off.push_back(d.name);
            }
            if (s_tab == 1) {
            if (d.gamepad && std::none_of(d.axes.begin(), d.axes.end(), [](const PadDevice::Axis& a) { return a.func >= 0; })) {
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("%s", T("Un mando ya viene listo: palanca izquierda dobla, gatillos aceleran y frenan. Si asignás un eje o un botón, "
                                            "cuentan sólo los que asignes."));
                ImGui::PopTextWrapPos();
            }
            static const char* kAxes[8] = {"Eje X", "Eje Y", "Eje Z", "Rotación X", "Rotación Y", "Rotación Z", "Deslizador 1", "Deslizador 2"};
            const char* funcs[] = {T("Nada"), T("Volante"), T("Acelerador"), T("Freno"), T("Embrague"), T("Acelerador y freno"), T("Mirar a los lados"), T("Mirar arriba y abajo")};
            static const int kCurve[] = {0, 8, 4, 8 | 16, 4 | 16};
            const char* curves[] = {T("Recta"), T("Suave al principio"), T("Suave al final"), T("Suave en el centro"), T("Suave en las puntas")};
            if (!d.axes.empty() && ImGui::BeginTable("##axes", 5, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn(T("Eje"), 0, 1.0f);
                ImGui::TableSetupColumn(T("Ahora"), 0, 1.2f);
                ImGui::TableSetupColumn(T("Qué hace"), 0, 1.7f);
                ImGui::TableSetupColumn(T("Curva"), 0, 1.6f);
                ImGui::TableSetupColumn(T("Invertir"), 0, 0.7f);
                ImGui::TableHeadersRow();
                for (const auto& a : d.axes) {
                    ImGui::PushID(a.slot);
                    const auto put = [&](int func, bool inv, int flags) {
                        set("axis", a.slot, std::to_string(func) + " " + (inv ? "1" : "0") + " " + std::to_string(flags));
                    };
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(T(kAxes[std::clamp(a.slot, 0, 7)]));
                    ImGui::TableNextColumn();
                    char v[16];
                    std::snprintf(v, sizeof(v), "%+.2f", static_cast<double>(a.v));
                    ImGui::ProgressBar(d.here ? (a.v + 1.f) * 0.5f : 0.f, ImVec2(-1.f, 0.f), d.here ? v : "");
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-1.f);
                    int func = std::clamp(a.func + 1, 0, 7);
                    if (ImGui::Combo("##f", &func, funcs, 8)) put(func - 1, a.inv, a.flags);
                    ImGui::BeginDisabled(a.func < 0);
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-1.f);
                    int c = 0;
                    for (int i = 0; i < 5; ++i)
                        if ((a.flags & (4 | 8 | 16)) == kCurve[i]) c = i;
                    if (ImGui::Combo("##c", &c, curves, 5)) put(a.func, a.inv, (a.flags & ~(4 | 8 | 16)) | kCurve[c]);
                    ImGui::TableNextColumn();
                    bool inv = a.inv;
                    if (ImGui::Checkbox("##i", &inv)) put(a.func, inv, a.flags);
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }

            head(T("Botones"));
            const auto button_name = [&](int n) -> std::string {
                if (n < 128) return std::string(T("Botón ")) + std::to_string(n + 1);
                static const char* kHat[4] = {"Cruz: arriba", "Cruz: derecha", "Cruz: abajo", "Cruz: izquierda"};
                return std::string(T(kHat[n % 4])) + (n >= 132 ? " " + std::to_string((n - 128) / 4 + 1) : "");
            };
            const auto action_name = [&](const std::string& a) -> std::string {
                for (const auto& k : kPadActions)
                    if (a == k.action) return T(k.label);
                return a;
            };
            for (const auto& b : d.buttons) {
                ImGui::PushID(b.n);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(button_name(b.n).c_str());
                ImGui::SameLine(130.f);
                if (ImGui::Button((action_name(b.action) + "###a").c_str(), ImVec2(230.f, 0.f))) pad.captured = b.n, pad.capture.clear();
                tip(T("Cambiar lo que hace"));
                ImGui::SameLine();
                bool rep = b.repeat, lat = b.latch;
                if (ImGui::Checkbox(T("Repetir"), &rep)) set("repeat", b.n, rep ? "1" : "0");
                tip(T("Apretado, se repite hasta soltarlo."));
                ImGui::SameLine();
                if (ImGui::Checkbox(T("Palanca"), &lat)) set("latch", b.n, lat ? "1" : "0");
                tip(T("Para llaves que quedan puestas: al salir de su lugar vuelve atrás lo que hizo."));
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) set("button", b.n, "");
                tip(T("Quitar"));
                ImGui::PopID();
            }
            ImGui::BeginDisabled(!d.here || d.off || !p.on);
            if (pad.capture.empty()) {
                if (ImGui::Button(T("Asignar un botón…"))) pad.capture = d.name, pad.captured = -1;
            } else {
                ImGui::TextColored(ImVec4(1.f, 0.75f, 0.35f, 1.f), "%s", T("Apretá el botón en el control…"));
                ImGui::SameLine();
                if (ImGui::Button(T("Cancelar"))) pad.capture.clear();
            }
            ImGui::EndDisabled();
            if (pad.captured >= 0) {
                ImGui::OpenPopup("##action");
                ImGui::SetNextWindowSize(ImVec2(340.f, 420.f));
                bool open = true;
                if (ImGui::BeginPopupModal("##action", &open, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) {
                    ImGui::Text(T("%s hace:"), button_name(pad.captured).c_str());
                    std::string pick;
                    if (ImGui::BeginChild("##list", ImVec2(0.f, -72.f), ImGuiChildFlags_Borders))
                        for (const auto& k : kPadActions)
                            if (ImGui::Selectable((std::string(T(k.label)) + "##" + k.action).c_str())) pick = k.action;
                    ImGui::EndChild();
                    ImGui::SetNextItemWidth(-90.f);
                    ImGui::InputTextWithHint("##other", T("Otra: nombre del trigger del bus"), pad.other, sizeof(pad.other));
                    tip(T("Cualquier acción de keyboard.cfg o trigger de los scripts del bus."));
                    ImGui::SameLine();
                    if (ImGui::Button(T("Usar"), ImVec2(-1.f, 0.f)) && pad.other[0]) pick = pad.other;
                    if (ImGui::Button(T("Cancelar"), ImVec2(-1.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) open = false;
                    if (!pick.empty()) {
                        set("button", pad.captured, pick);
                        pad.other[0] = 0;
                        open = false;
                    }
                    if (!open) {
                        pad.captured = -1;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
            }

            } // (axes and buttons)
            if (s_tab == 0 && d.ff && !d.gamepad) {
                head(T("Fuerza de este volante"));
                static float s_f[8]{};
                static bool s_held = false; // (a slider in the hand: what the device says waits)
                if (!s_held) std::copy(std::begin(d.force), std::end(d.force), s_f);
                s_held = false;
                const auto part = [&](const char* t, int i, float hi, const char* help) {
                    ImGui::PushID(i);
                    left(t, help);
                    float v = s_f[i] * 100.f;
                    if (ImGui::SliderFloat("##v", &v, 0.f, hi * 100.f, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) s_f[i] = v * 0.01f;
                    s_held |= ImGui::IsItemActive();
                    const bool done = ImGui::IsItemDeactivatedAfterEdit();
                    tip(help);
                    ImGui::PopID();
                    if (!done) return;
                    std::string s;
                    for (int k = i < 2 ? 0 : 2; k < (i < 2 ? 2 : 7); ++k) s += (s.empty() ? "" : " ") + std::to_string(s_f[k]);
                    set(i < 2 ? "ff" : "tune", 0, s);
                    s_held = true; // (one more frame: the list still has the old one)
                };
                part(T("Dirección"), 0, 2.f, T("Lo que tira hacia el centro y lo que cuesta doblar parado."));
                part(T("Vibración"), 1, 2.f, T("Golpes, empedrado, motor y lo que sacuden los scripts del bus."));
                if (ImGui::TreeNode(T("Ajuste fino"))) {
                    part(T("Vuelta al centro"), 2, 2.f, nullptr);
                    part(T("Amortiguación"), 3, 3.f, T("Si el volante suelto se pasa del centro y oscila, subila."));
                    part(T("Peso parado"), 4, 2.f, nullptr);
                    part(T("Fuerza mínima"), 5, 0.2f, T("Para volantes a correa o engranajes que no sienten las fuerzas chicas."));
                    ImGui::TreePop();
                }
                bool inv = d.force[7] > 0.5f;
                if (tick(T("Fuerza al revés"), &inv, T("Prendelo si el volante se escapa del centro en vez de volver."))) set("invert", 0, inv ? "1" : "0");
                ImGui::BeginDisabled(!d.here || bus_drive_active || !p.ff);
                if (ImGui::Button(T("Probar la dirección de la fuerza"))) pad.note = T("Soltá el volante: va a dar dos empujones cortos…"), oo_ctl_test(dn);
                ImGui::EndDisabled();
                tip(T("Con las manos afuera del volante. Mide para qué lado empuja y lo corrige solo."));
                if (!pad.note.empty()) ImGui::TextWrapped("%s", pad.note.c_str());
            }
            if (s_tab == 1 && d.set_up) {
                ImGui::Spacing();
                if (ImGui::Button(T("Olvidar lo asignado a este control"))) set("forget", 0, "");
            }
            ImGui::PopID();
        }

        if (s_tab == 0) {
        head(T("Manejo"));
        bar(T("Zona muerta del volante"), &p.dz, 0.f, 30.f, "%.0f %%", T("Cuánto se mueve sin que doble, en el centro. En los pedales, al principio."));
        bar(T("Tope del bus"), &p.lock, 25.f, 100.f, "%.0f %%",
            T("Qué parte del giro del volante es todo el giro del bus. Con menos de 100 %, al llegar se siente un tope."));
        bar(T("Curva del acelerador"), &p.thr, 0.5f, 2.f, "%.2f", T("1 es directo. Más: más suave al principio."));
        bar(T("Curva del freno"), &p.brk, 0.5f, 2.f, "%.2f", T("1 es directo. Más: más suave al principio."));
        head(T("Fuerza en el volante"));
        tick(T("Fuerza y vibración"), &p.ff, T("Se corta sola en pausa, al cambiar de ventana, al bajarte del bus y si el editor se traba."));
        ImGui::BeginDisabled(!p.ff);
        bar(T("Intensidad"), &p.gain, 0.f, 100.f, "%.0f %%");
        bar(T("Calle"), &p.road, 0.f, 200.f, "%.0f %%", T("El grano del asfalto y el empedrado."));
        bar(T("Motor"), &p.engine, 0.f, 200.f, "%.0f %%");
        ImGui::EndDisabled();
        car_works_options();
        } else if (s_tab == 2) {
        head(T("Editar con mando o joystick"));
        tick(T("Mover la cámara y editar"), &p.edit,
             T("Palanca izquierda: mover. Derecha: girar. Gatillos: alejar y acercar. Cruz: puntero.\nA: elegir y arrastrar. B: cancelar. X: mover (G). Y: rotar (R).\n"
               "LB: deshacer. RB: rehacer. Start: Enter. Select: esta página.\nPalanca izquierda apretada: puntero al centro. Derecha apretada: ir al puntero."));
        ImGui::BeginDisabled(!p.edit);
        bar(T("Velocidad de la cámara"), &p.cam, 20.f, 300.f, "%.0f %%");
        bar(T("Velocidad del puntero"), &p.pointer, 20.f, 300.f, "%.0f %%");
        ImGui::EndDisabled();
        bar(T("Zona muerta de las palancas"), &p.pad_dz, 0.f, 40.f, "%.0f %%");
        }
        ImGui::PopID();
        if (save) {
            if (pad_link.state == 2) pad_send_settings();
            pad_save();
        }
    };
    ui::set_options_controls_section([&]() { pad_page(); });
