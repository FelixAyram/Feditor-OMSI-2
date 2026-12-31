    // ===== Nothing lost in a crash: what is not saved yet goes into the edit copy a moment after each change ==============
    // Written while the editor is well (never from a crash handler, where the lists may be broken): whatever ends it - a
    // crash, the driver, the task manager, the power - the copy in .feditor keeps all but the last few seconds, and the next
    // start offers it (stash_crashed_workspace). The live map is only written by a save. One tile a frame is put together
    // here; a worker writes it.
    struct KeepSig {
        std::uint64_t marks = 0;
        std::size_t undo = 0, redo = 0, terrain = 0;
        bool water = false, entry = false, tt = false;
        bool operator==(const KeepSig&) const = default;
    };
    KeepSig keep_seen, keep_done;
    double keep_change_t = 0.0, keep_first_t = -1.0, keep_full_t = 0.0;
    std::uint64_t keep_written_mark = 0, keep_round_mark = 0;
    std::vector<std::int64_t> keep_queue;
    std::vector<std::shared_ptr<map::MapTileData>> keep_away;
    bool keep_round = false;
    int render_lost_n = 0; // frames that failed one after another, since when and the last (map_editor_run_loop_04)
    double render_lost_from = 0.0, render_lost_last = -10.0;
    double keep_ms_max = 0.0;
    int keep_n = 0;
    const auto keep_sig = [&]() {
        KeepSig s;
        s.marks = keep_mark_n;
        s.undo = undo_stack.size();
        s.redo = redo_stack.size();
        s.terrain = terrain_dirty_tiles.size();
        s.water = std::any_of(water_tiles.begin(), water_tiles.end(), [](const auto& w) { return w.dirty; });
        s.entry = entrypoints_dirty;
        s.tt = omsi::tt::global_tt_man().dirty;
        return s;
    };
    const auto keep_write = [&](std::shared_ptr<map::MapTileData> tile) {
        const auto to = map::workspace_overlay_write_path(*cfg.workspace, tile->path);
        if (to.empty()) return;
        const auto from = map::workspace_tile_map_for_read(&*cfg.workspace, tile->path);
        keep_job = std::async(std::launch::async, [tile = std::move(tile), to, from, root = cfg.omsi_root] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                if (!map::write_tile_map_file(to, *tile, root, from)) log::warn("keep edits: not written " + omsi::path_text(to));
            } catch (const std::exception& e) {
                log::warn(std::string("keep edits: ") + e.what());
            }
        });
        ++keep_n;
    };
    auto pump_keep_edits = [&]() {
        static const bool off = [] {
            for (char** e = _environ; e && *e; ++e)
                if (std::strncmp(*e, "OMSI_TEST_", 10) == 0) return true;
            return false;
        }();
        if (off || view_only || cfg.beamng || !cfg.workspace || cfg.workspace->actual_dir.empty()) return;
        if (save_job_active || sa_pause_lists || stream_busy() || !map::active_chrono_dirs().empty() ||
            omsi::coop::Session::get().role() == omsi::coop::Role::Guest)
            return;
        if (keep_job.valid()) {
            if (keep_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            keep_job.get();
        }
        // (in the middle of a move, a stroke or a paste: what is there may still be cancelled)
        if (edit_mode != EditMode::None || group_grab_active || group_rotate_active || marquee.phase == MarqueePhase::Placing ||
            glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS)
            return;
        const double now = glfwGetTime();
        if (!keep_round) {
            const auto s = keep_sig();
            if (!(s == keep_seen)) {
                if (keep_first_t < 0.0) keep_first_t = now;
                keep_seen = s;
                keep_change_t = now;
            }
            if (s == keep_done) {
                keep_first_t = -1.0;
                return;
            }
            if (now - keep_change_t < 2.0 && now - keep_first_t < 15.0) return;
        }
        const auto t0 = std::chrono::steady_clock::now();
        if (!keep_round) {
            const bool full = keep_seen.redo != keep_done.redo || now - keep_full_t > 60.0;
            if (full) keep_full_t = now;
            flush_terrain_for_save();
            flush_entrypoints_to_disk_if_dirty();
            if (auto& tt = omsi::tt::global_tt_man(); tt.dirty) {
                if (tt.data.root.empty()) tt.data.root = cfg.global.root / "TTData";
                (void)tt.save();
            }
            mark_tiles_that_trade();
            keep_round_mark = keep_mark_n;
            keep_queue.clear();
            for (const auto k : dirty_tile_keys)
                if (const auto m = keep_marks.find(k); full || m == keep_marks.end() || m->second > keep_written_mark) keep_queue.push_back(k);
            keep_away.clear();
            if (!dirty_tile_keys.empty()) {
                auto held = std::move(away_save);
                collect_away_tiles();
                for (auto& t : away_save) keep_away.push_back(std::move(t));
                away_save = std::move(held);
            }
            keep_done = keep_sig();
            keep_seen = keep_done;
            keep_first_t = -1.0;
            keep_round = true;
            keep_n = 0;
            keep_ms_max = 0.0;
        } else if (!keep_away.empty()) {
            keep_write(std::move(keep_away.back()));
            keep_away.pop_back();
        } else if (!keep_queue.empty()) {
            const auto k = keep_queue.back();
            keep_queue.pop_back();
            for (const auto& t : world.tiles()) {
                if (tile_dirty_key(t.grid_x, t.grid_y) != k || !dirty_tile_keys.count(k)) continue; // (saved meanwhile)
                auto c = std::make_shared<map::MapTileData>(t); // (the tile itself stays as its file was: a save looks at that)
                sync_tile_lists_only(*c);
                keep_write(std::move(c));
                break;
            }
        } else {
            keep_round = false;
            keep_written_mark = keep_round_mark;
            log::info("keep edits: " + std::to_string(keep_n) + " tiles in the edit copy, longest frame " + std::to_string(keep_ms_max) + " ms");
        }
        keep_ms_max = (std::max)(keep_ms_max, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    };
    // After a recovery: its folder stays until the user, with the map on screen, says it may go.
    double recovered_ask_t = -1.0;
    auto pump_recovered_ask = [&]() {
        if (!map::g_recovered_ask_delete) return;
        const double now = glfwGetTime();
        if (stream_busy() || sa_pause_lists || world.tiles().empty()) {
            recovered_ask_t = now;
            return;
        }
        if (recovered_ask_t < 0.0) recovered_ask_t = now;
        if (now - recovered_ask_t < 3.0) return;
        const auto r = *map::g_recovered_ask_delete;
        map::g_recovered_ask_delete.reset();
        std::error_code ec;
        const bool used = std::filesystem::exists(r.dir / "used.txt", ec);
        const char* test = std::getenv("FEDITOR_TEST_RECOVER_DELETE");
        const std::wstring text =
            std::wstring(used ? omsi::ui::i18n::tr_litw(L"Tus cambios ya están en el editor. Revisalos y guardá con Ctrl+S.\n\n¿Borrar la copia de recuperación?")
                              : omsi::ui::i18n::tr_litw(L"El mapa se abrió como estaba guardado, sin los cambios recuperados.\n\n¿Borrar la copia de recuperación?")) +
            L"\n\n" + omsi::ui::i18n::tr_litw(L"Guardado en: ") + r.dir.wstring() + L"\n\n" +
            (used ? omsi::ui::i18n::tr_litw(L"Sí = borrarla\nNo = dejarla en esa carpeta")
                  : omsi::ui::i18n::tr_litw(L"Sí = borrarla (esos cambios se pierden)\nNo = dejarla y ofrecerla la próxima vez"));
        const bool yes = test ? *test == '1'
                              : omsi::ui::dark::message_box(glfwGetWin32Window(window), text.c_str(), omsi::ui::i18n::tr_litw(L"Feditor — Recuperar cambios"),
                                                            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
        if (yes) (void)map::delete_recovered_edits(r);
    };
