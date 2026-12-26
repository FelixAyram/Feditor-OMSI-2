// MOD: undo — aislado (push/pop/clear snapshots).

    std::vector<EditorSnapshot> undo_stack;
    std::vector<EditorSnapshot> redo_stack;
    std::vector<EditorSnapshot> redo_kept;        // what the last push took away: back again if that edit is cancelled
    std::optional<EditorSnapshot> undo_cancelled; // the step of a cancelled edit, until the map is seen to be as it was
    bool undo_grab_open = false;                  // the newest step is the one of the move going on
    int history_step_wanted = 0;                  // a button asked for: -1 undo, 1 redo
    struct CameraSnapshot {
        float target_x = 0.f;
        float target_y = 0.f;
        float target_z = 0.f;
        float radius = 0.f;
    };
    std::deque<CameraSnapshot> camera_undo_stack;
    std::deque<CameraSnapshot> camera_redo_stack;
    CameraSnapshot camera_track_last{};
    bool camera_track_init = false;
    bool camera_apply_silent = false;
    std::chrono::steady_clock::time_point camera_undo_last_push{};
    bool camera_undo_last_push_valid = false;
    // Unlimited undo/redo (user request). Snapshots are shifted on tile stream.
    constexpr std::size_t kMaxUndo = 32; // cap: large maps make unlimited undo very slow
    auto snap_brief = [](const EditorSnapshot& s) -> std::string {
        return "obj=" + std::to_string(s.objects.size()) + " spl=" + std::to_string(s.splines.size()) +
               " tr_obj=" + std::to_string(s.transient_objects.size()) +
               " tr_spl=" + std::to_string(s.transient_splines.size());
    };
    auto edit_mode_name = [](EditMode m) -> const char* {
        switch (m) {
        case EditMode::None: return "None";
        case EditMode::Grab: return "Grab";
        case EditMode::GrabLength: return "GrabLength";
        case EditMode::GrabHeight: return "GrabHeight";
        case EditMode::Radius: return "Radius";
        case EditMode::Rotate: return "Rotate";
        case EditMode::SplineFollow: return "SplineFollow";
        case EditMode::NewGrab: return "NewGrab";
        case EditMode::NewFollow: return "NewFollow";
        case EditMode::NewScoFollow: return "NewScoFollow";
        case EditMode::TrimSpline: return "TrimSpline";
        case EditMode::AttachPickParent: return "AttachPickParent";
        case EditMode::AttachPickSpline: return "AttachPickSpline";
        case EditMode::CompleteSpline: return "CompleteSpline";
        case EditMode::PickSplineGrad: return "PickSplineGrad";
        case EditMode::EditSplineGrad: return "EditSplineGrad";
        case EditMode::Mesh: return "Mesh";
        default: return "?";
        }
    };
    auto marquee_phase_name = [](MarqueePhase p) -> const char* {
        switch (p) {
        case MarqueePhase::None: return "None";
        case MarqueePhase::Select: return "Select";
        case MarqueePhase::Placing: return "Placing";
        default: return "?";
        }
    };
    auto session_state = [&]() -> std::string {
        std::string s = "mode=";
        s += edit_mode_name(edit_mode);
        s += " marquee=";
        s += marquee_phase_name(marquee.phase);
        s += " undo=" + std::to_string(undo_stack.size());
        s += " redo=" + std::to_string(redo_stack.size());
        s += " sel_obj=" + std::to_string(selected_object);
        s += " sel_spl=" + std::to_string(selected_spline);
        s += " grp=" + std::to_string(group_sel_obj.size()) + "+" + std::to_string(group_sel_spl.size());
        if (shift_s_move.active)
            s += " ss_move=" + std::to_string(shift_s_move.items.size());
        return s;
    };
    auto fill_snapshot_focus = [&](EditorSnapshot& snap) {
        // Record what the user is editing NOW — the mutation that follows this push
        // will touch these IDs. Undo/redo then remeshes only them (not the whole map).
        snap.focus_spline_ids.clear();
        snap.focus_object_ids.clear();
        auto push_spl_id = [&](std::int32_t id) {
            if (id == 0) return;
            if (std::find(snap.focus_spline_ids.begin(), snap.focus_spline_ids.end(), id) ==
                snap.focus_spline_ids.end())
                snap.focus_spline_ids.push_back(id);
        };
        auto push_obj_id = [&](std::int32_t id) {
            if (id == 0) return;
            if (std::find(snap.focus_object_ids.begin(), snap.focus_object_ids.end(), id) ==
                snap.focus_object_ids.end())
                snap.focus_object_ids.push_back(id);
        };
        if (selected_spline >= 0 && static_cast<std::size_t>(selected_spline) < edit_splines.size())
            push_spl_id(edit_splines[static_cast<std::size_t>(selected_spline)].id);
        for (int gi : group_sel_spl) {
            if (gi >= 0 && static_cast<std::size_t>(gi) < edit_splines.size())
                push_spl_id(edit_splines[static_cast<std::size_t>(gi)].id);
        }
        // Stick-chain / fill-chain: walk next_id AND prev_id so undo remeshes
        // every neighbor adapted during grab (L/R/pos).
        {
            std::unordered_set<std::int32_t> seen;
            std::vector<std::int32_t> seeds = snap.focus_spline_ids;
            auto lookup = [&](std::int32_t sid) -> const map::SplineInst* {
                for (const auto& x : edit_splines)
                    if (x.id == sid) return &x;
                return nullptr;
            };
            for (std::int32_t seed : seeds) {
                std::int32_t sid = seed;
                for (int hop = 0; hop < 256; ++hop) {
                    if (sid == 0 || !seen.insert(sid).second) break;
                    push_spl_id(sid);
                    const map::SplineInst* cur = lookup(sid);
                    if (!cur) break;
                    sid = cur->next_id;
                }
                sid = seed;
                for (int hop = 0; hop < 256; ++hop) {
                    const map::SplineInst* cur = lookup(sid);
                    if (!cur || cur->prev_id == 0) break;
                    sid = cur->prev_id;
                    if (!seen.insert(sid).second) break;
                    push_spl_id(sid);
                }
            }
        }
        if (selected_object >= 0 && static_cast<std::size_t>(selected_object) < edit_objects.size())
            push_obj_id(edit_objects[static_cast<std::size_t>(selected_object)].id);
        for (int gi : group_sel_obj) {
            if (gi >= 0 && static_cast<std::size_t>(gi) < edit_objects.size())
                push_obj_id(edit_objects[static_cast<std::size_t>(gi)].id);
        }
    };
    // Steps that go: let go of on a worker (each is a copy of all the objects and streets loaded)
    const auto undo_let_go = [](auto& old) {
        auto p = std::make_shared<std::decay_t<decltype(old)>>(std::move(old));
        omsi::JobSystem::global().submit([p = std::move(p)]() mutable { p.reset(); }, omsi::JobSystem::Priority::Low);
    };
    auto push_undo = [&](const char* reason) {
        omsi::editor::CommandManager::Get().Note(reason ? reason : "push_undo", session_state());
        undo_stack.push_back(capture_editor_snapshot());
        undo_stack.back().action = reason ? reason : "";
        fill_snapshot_focus(undo_stack.back());
        if (kMaxUndo > 0 && undo_stack.size() > kMaxUndo) {
            undo_let_go(undo_stack.front());
            undo_stack.erase(undo_stack.begin());
        }
        if (!redo_kept.empty()) undo_let_go(redo_kept);
        redo_kept = std::move(redo_stack);
        redo_stack.clear();
        undo_cancelled.reset();
        undo_grab_open = undo_stack.back().action == "grab_g_start";
        editor_log::event("UNDO_PUSH", std::string(reason) + " | " + session_state() +
                                             " snap=" + snap_brief(undo_stack.back()) +
                                             " focus_s=" + std::to_string(undo_stack.back().focus_spline_ids.size()));
    };
    auto pop_undo = [&](const char* reason) {
        const std::size_t before = undo_stack.size();
        if (undo_stack.empty()) {
            editor_log::event("UNDO_POP_SKIP", std::string(reason) + " empty | " + session_state());
            return;
        }
        if (!redo_kept.empty()) undo_cancelled = std::move(undo_stack.back());
        undo_stack.pop_back();
        undo_grab_open = false;
        editor_log::event("UNDO_POP",
                          std::string(reason) + " " + std::to_string(before) + "->" +
                              std::to_string(undo_stack.size()) + " | " + session_state());
    };
    auto clear_undo = [&](const char* reason) {
        editor_log::event("UNDO_CLEAR", std::string(reason) + " was undo=" + std::to_string(undo_stack.size()) +
                                             " redo=" + std::to_string(redo_stack.size()) + " | " + session_state());
        for (auto* v : {&undo_stack, &redo_stack, &redo_kept}) {
            if (!v->empty()) undo_let_go(*v);
            v->clear();
        }
        undo_cancelled.reset();
        undo_grab_open = false;
    };
    // Shows in the panel what the restored map has selected (one item: its properties).
    auto undo_reselect = [&]() {
        selected_object = selected_spline = -1;
        if (group_sel_obj.size() == 1 && group_sel_spl.empty()) {
            selected_object = group_sel_obj.front();
            show_object_at(static_cast<std::size_t>(selected_object));
        } else if (group_sel_spl.size() == 1 && group_sel_obj.empty()) {
            selected_spline = group_sel_spl.front();
            show_spline_at(static_cast<std::size_t>(selected_spline));
        } else {
            panel.clear_selection_props();
        }
    };
    // A cancelled move of one item: its step goes, and what moved along with it (the neighbours of a joint, the links it
    // let go of) is put back from it - only the item itself was.
    auto undo_grab_restore = [&]() {
        if (!undo_grab_open || undo_stack.empty()) return;
        const auto id_of = [](const auto& v, int i) { return i >= 0 && static_cast<std::size_t>(i) < v.size() ? v[static_cast<std::size_t>(i)].id : 0; };
        const std::int32_t obj = id_of(edit_objects, selected_object), spl = id_of(edit_splines, selected_spline);
        apply_editor_snapshot_safe(undo_stack.back());
        pop_undo("grab_cancel");
        for (std::size_t i = 0; obj != 0 && i < edit_objects.size(); ++i)
            if (edit_objects[i].id == obj) {
                selected_object = static_cast<int>(i);
                show_object_at(i);
                return;
            }
        for (std::size_t i = 0; spl != 0 && i < edit_splines.size(); ++i)
            if (edit_splines[i].id == spl) {
                selected_spline = static_cast<int>(i);
                show_spline_at(i);
                return;
            }
        undo_reselect();
    };
    // Once a frame: a cancelled edit that left the map as it was gives back the steps to redo.
    auto undo_keep_redo_after_cancel = [&]() {
        if (edit_mode != EditMode::None) return;
        undo_grab_open = false;
        if (!undo_cancelled) return;
        const EditorSnapshot was = std::move(*undo_cancelled);
        undo_cancelled.reset();
        bool same = redo_stack.empty() && was.objects.size() == edit_objects.size() && was.splines.size() == edit_splines.size() &&
                    was.sco_paths.size() == sco_path_edit.paths.size() && was.sco_path_active == sco_path_edit.active;
        for (std::size_t i = 0; same && i < edit_objects.size(); ++i) same = object_geom_equal(was.objects[i], edit_objects[i]);
        for (std::size_t i = 0; same && i < edit_splines.size(); ++i) same = spline_geom_equal(was.splines[i], edit_splines[i]);
        if (same) redo_stack = std::move(redo_kept);
        redo_kept.clear();
        editor_log::event("REDO_KEPT", std::string(same ? "back " : "no ") + std::to_string(redo_stack.size()));
    };