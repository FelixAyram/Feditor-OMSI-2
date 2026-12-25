    // ---------------------------------------------------------------------------------------------------------------
    // The traffic lights' timeline (tab "Semáforos" of the junction creator): a row per light over the cycle, its greens
    // as bars to drag, stretch, add and delete; a play head that holds the lights at a moment; and that moment on the map
    // (who may go, who waits). A light touched here keeps its own times (JunctionSignalParams::manual).
    // ---------------------------------------------------------------------------------------------------------------
    // timing only: the same junction written again with the new group (no rebuild)
    auto junc_replan = [&]() {
        if (!junc.have) return;
        auto& r = junc.last;
        if (junc_job) junc_job_again = true; // (an update running has the old timing: made again after it)
        editor::plan_junction_signals(r, junc.prm.signals);
        if (junc_put_preview(r) && junc_hist_pos >= 0 && static_cast<std::size_t>(junc_hist_pos) < junc_hist.size()) {
            junc_hist[static_cast<std::size_t>(junc_hist_pos)].prm = junc.prm;
            junc_hist[static_cast<std::size_t>(junc_hist_pos)].last = r;
        }
    };
    // a light's own entry, made from its automatic greens the first time
    auto junc_sig_own = [&](const editor::JunctionSignalLight& l) -> editor::JunctionSignalManual& {
        auto& v = junc.prm.signals.manual;
        const auto id = junc.last.arms[static_cast<std::size_t>(l.arm)].spline_id;
        for (auto& m : v)
            if (m.spline_id == id && m.kind == l.kind) return m;
        v.push_back({id, l.kind, editor::junction_greens(l, junc.last.signals.cycle)});
        return v.back();
    };
    auto junc_sig_name = [&](const editor::JunctionSignalLight& l) {
        namespace i18n = omsi::ui::i18n;
        char b[96];
        std::snprintf(b, sizeof b, l.kind == 3 ? i18n::tr_lit("Metrobús, calle %d") : l.kind == 2 ? i18n::tr_lit("Peatones, calle %d") : l.kind == 1 ? i18n::tr_lit("Giro, calle %d") : i18n::tr_lit("Calle %d"),
                      l.arm + 1);
        return std::string(b);
    };
    auto junc_phase_col = [](int ph, int a) {
        return ph == 6 ? IM_COL32(70, 200, 90, a) : ph == 9 ? IM_COL32(240, 150, 50, a) : ph == 3 ? IM_COL32(245, 215, 70, a) : IM_COL32(220, 60, 55, a);
    };
    // the moment on the map: at each light a box in its colour, and the ways of those that may go
    auto junc_draw_signal_map = [&](int only) {
        const auto& r = junc.last;
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl || r.signals.lights.empty()) return;
        float fw = 1.f, fh = 1.f, sx = 1.f, sy = 1.f, wvp[16]{};
        junc_screen(fw, fh, wvp, sx, sy);
        auto proj = [&](float x, float y, float z, ImVec2& out) {
            float a = 0.f, b = 0.f;
            if (!world_to_screen(r.cx + x, r.cy + y, r.cz + z, 0.f, 0.f, fw, fh, wvp, a, b)) return false;
            out = ImVec2(a * sx, b * sy);
            return true;
        };
        const editor::JunctionPath* head = nullptr;
        for (const auto& p : r.paths) {
            if (p.first) head = &p;
            else if (head && (p.typ != head->typ || p.from_arm != head->from_arm || p.from_sli != head->from_sli || p.to_spline != head->to_spline ||
                              p.to_sli != head->to_sli || p.ped_arm != head->ped_arm))
                head = nullptr;
            const int li = head ? head->tl : -1;
            if (li < 0 || static_cast<std::size_t>(li) >= r.signals.lights.size() || (only >= 0 && li != only)) continue;
            const int ph = junc_phase_now(r.signals.lights[static_cast<std::size_t>(li)], r.signals.cycle);
            const float h = p.heading_deg * 0.0174532925f;
            if (&p == head) { // the box, just before where it stops
                const float fx = std::sin(h), fy = std::cos(h), hw = 0.42f * p.width, dep = p.typ == 1 ? 0.8f : 2.f;
                ImVec2 q[4];
                bool ok = true;
                for (int k = 0; k < 4; ++k) {
                    const float a = k == 0 || k == 3 ? -hw : hw, b = k < 2 ? 0.f : -dep;
                    ok = ok && proj(p.x + fy * a + fx * b, p.y - fx * a + fy * b, p.z + 0.05f, q[k]);
                }
                if (ok) {
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], junc_phase_col(ph, 120));
                    dl->AddLine(q[0], q[1], junc_phase_col(ph, 255), 3.f);
                }
            }
            if (ph != 6 && only < 0) continue;
            const int n = p.radius == 0.f ? 2 : (std::clamp)(static_cast<int>(p.length / 1.5f) + 1, 2, 16);
            ImVec2 last{};
            bool have = false;
            for (int k = 0; k <= n; ++k) {
                const float s = p.length * static_cast<float>(k) / static_cast<float>(n);
                float x = p.x + std::sin(h) * s, y = p.y + std::cos(h) * s;
                if (p.radius != 0.f) {
                    const float a = h + s / p.radius;
                    x = p.x + p.radius * (std::cos(h) - std::cos(a));
                    y = p.y + p.radius * (std::sin(a) - std::sin(h));
                }
                ImVec2 c{};
                const bool ok = proj(x, y, p.z + p.grad_start * s + (p.grad_end - p.grad_start) * s * s / (2.f * (std::max)(p.length, 0.01f)) + 0.08f, c);
                if (ok && have) dl->AddLine(last, c, junc_phase_col(ph, 230), only >= 0 ? 5.f : 3.f);
                last = c;
                have = ok;
            }
        }
    };
    auto junc_draw_timeline = [&]() {
        namespace i18n = omsi::ui::i18n;
        namespace th = omsi::ui::theme;
        auto& r = junc.last;
        auto& sp = junc.prm.signals;
        const float cyc = r.signals.cycle;
        if (cyc <= 1.f || r.signals.lights.empty()) return;
        bool commit = false;
        auto& d = junc.sig_drag;
        // the clock: running, or held where the play head is put
        if (ImGui::Button(junc.sig_head >= 0.f ? i18n::tr_lit("Seguir") : i18n::tr_lit("Pausa"))) junc.sig_head = junc.sig_head >= 0.f ? -1.f : junc_clock(cyc);
        ImGui::SameLine();
        float now = junc_clock(cyc);
        ImGui::SetNextItemWidth(90.f);
        if (ImGui::DragFloat(i18n::tr_lit("Segundo"), &now, 0.1f, 0.f, cyc, "%.1f s")) junc.sig_head = (std::clamp)(now, 0.f, cyc - 0.01f);
        ImGui::SameLine();
        ImGui::TextDisabled(i18n::tr_lit("de un ciclo de %.0f s"), cyc);
        // rows
        const float fs = ImGui::GetFontSize(), lab = fs * 3.6f, rh = fs * 1.35f, rule = fs * 1.3f;
        const float w = (std::max)(120.f, ImGui::GetContentRegionAvail().x - lab - 4.f), ppx = w / cyc;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float x0 = o.x + lab;
        const auto mouse = ImGui::GetIO().MousePos;
        const float tm = (mouse.x - x0) / ppx;
        const ImU32 muted = ImGui::GetColorU32(th::rgb(th::muted)), line = ImGui::GetColorU32(th::rgb(th::line));
        ImGui::SetCursorScreenPos(ImVec2(x0, o.y));
        ImGui::InvisibleButton("##ruler", ImVec2(w, rule));
        if (ImGui::IsItemActive()) junc.sig_head = (std::clamp)(tm, 0.f, cyc - 0.01f);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Arrastrá para ver el cruce en ese segundo"));
        const float stepv = cyc > 100.f ? 20.f : cyc > 45.f ? 10.f : 5.f;
        const float bottom = o.y + rule + rh * static_cast<float>(r.signals.lights.size());
        for (float t = 0.f; t <= cyc + 0.01f; t += stepv) {
            const float x = x0 + t * ppx;
            dl->AddLine(ImVec2(x, o.y + rule - 4.f), ImVec2(x, bottom), line);
            char b[16];
            std::snprintf(b, sizeof b, "%.0f", t);
            if (x + ImGui::CalcTextSize(b).x < x0 + w + 4.f) dl->AddText(ImVec2(x + 2.f, o.y), muted, b);
        }
        int hover = -1;
        std::int32_t back_id = 0;
        int back_kind = -1;
        for (std::size_t i = 0; i < r.signals.lights.size(); ++i) {
            const auto& l = r.signals.lights[i];
            if (l.arm < 0 || static_cast<std::size_t>(l.arm) >= r.arms.size()) continue;
            const auto id = r.arms[static_cast<std::size_t>(l.arm)].spline_id;
            ImGui::PushID(static_cast<int>(i));
            const float y = o.y + rule + rh * static_cast<float>(i), mid = y + rh * 0.5f;
            // who: its colour now, a car / an arrow / a walker, the road's number
            const ImU32 ink = ImGui::GetColorU32(th::rgb(l.manual ? th::accent : th::text));
            dl->AddCircleFilled(ImVec2(o.x + fs * 0.35f, mid), fs * 0.27f, junc_phase_col(junc_phase_now(l, cyc), 255));
            const float ix = o.x + fs * 1.3f, u = fs * 0.1f;
            if (l.kind == 0) {
                dl->AddRectFilled(ImVec2(ix - 5 * u, mid - u), ImVec2(ix + 5 * u, mid + 2.5f * u), ink, 2.f);
                dl->AddRectFilled(ImVec2(ix - 3 * u, mid - 3.5f * u), ImVec2(ix + 2.5f * u, mid), ink, 2.f);
                dl->AddCircleFilled(ImVec2(ix - 3 * u, mid + 3 * u), 1.4f * u, ink);
                dl->AddCircleFilled(ImVec2(ix + 3 * u, mid + 3 * u), 1.4f * u, ink);
            } else if (l.kind == 1) {
                dl->AddLine(ImVec2(ix + 3 * u, mid + 4 * u), ImVec2(ix + 3 * u, mid - u), ink, 2.f);
                dl->AddLine(ImVec2(ix + 3 * u, mid - u), ImVec2(ix - 2 * u, mid - u), ink, 2.f);
                dl->AddTriangleFilled(ImVec2(ix - 5 * u, mid - u), ImVec2(ix - u, mid - 4 * u), ImVec2(ix - u, mid + 2 * u), ink);
            } else if (l.kind == 3) { // a bus from the front
                dl->AddRectFilled(ImVec2(ix - 3.5f * u, mid - 4.5f * u), ImVec2(ix + 3.5f * u, mid + 3.5f * u), ink, 2.f);
                dl->AddRectFilled(ImVec2(ix - 2.4f * u, mid - 3 * u), ImVec2(ix + 2.4f * u, mid), ImGui::GetColorU32(ImGuiCol_WindowBg));
                dl->AddRectFilled(ImVec2(ix - 3 * u, mid + 3.5f * u), ImVec2(ix - 1.4f * u, mid + 4.8f * u), ink);
                dl->AddRectFilled(ImVec2(ix + 1.4f * u, mid + 3.5f * u), ImVec2(ix + 3 * u, mid + 4.8f * u), ink);
            } else {
                dl->AddCircleFilled(ImVec2(ix, mid - 3.6f * u), 1.5f * u, ink);
                dl->AddLine(ImVec2(ix, mid - 2 * u), ImVec2(ix, mid + u), ink, 2.f);
                dl->AddLine(ImVec2(ix, mid + u), ImVec2(ix - 2 * u, mid + 4.5f * u), ink, 1.6f);
                dl->AddLine(ImVec2(ix, mid + u), ImVec2(ix + 2 * u, mid + 4.5f * u), ink, 1.6f);
            }
            char nb[8];
            std::snprintf(nb, sizeof nb, "%d", l.arm + 1);
            dl->AddText(ImVec2(o.x + fs * 2.0f, mid - fs * 0.5f), ink, nb);
            if (l.manual) {
                ImGui::SetCursorScreenPos(ImVec2(o.x + fs * 2.6f, mid - fs * 0.5f));
                if (ImGui::SmallButton("A")) back_id = id, back_kind = l.kind;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Volver a los tiempos automáticos"));
            }
            // its phases
            dl->AddRectFilled(ImVec2(x0, mid - 1.f), ImVec2(x0 + w, mid + 1.f), junc_phase_col(0, 110));
            float t = 0.f;
            for (const auto& [ph, len] : l.phases) {
                if (ph != 0) dl->AddRectFilled(ImVec2(x0 + t * ppx, y + 2.f), ImVec2(x0 + (std::min)(t + len, cyc) * ppx, y + rh - 2.f), junc_phase_col(ph, 235), ph == 6 ? 2.f : 0.f);
                t += len;
            }
            const auto greens = editor::junction_greens(l, cyc);
            // the bar under the mouse: 1 its start, 2 its end, 3 all of it
            int part = 0, span = -1;
            const float edge = 5.f / ppx;
            for (std::size_t k = 0; k < greens.size() && part == 0; ++k)
                for (const float s : {greens[k].first, greens[k].first - cyc}) {
                    const float e = s + greens[k].second;
                    if (tm < s - edge || tm > e + edge) continue;
                    span = static_cast<int>(k);
                    part = tm > e - edge ? 2 : tm < s + edge ? 1 : 3;
                    break;
                }
            ImGui::SetCursorScreenPos(ImVec2(x0, y));
            ImGui::InvisibleButton("##row", ImVec2(w, rh));
            const bool mine = d.kind == l.kind && d.id == id;
            if (ImGui::IsItemHovered() || mine) {
                hover = static_cast<int>(i);
                dl->AddRect(ImVec2(x0, y + 1.f), ImVec2(x0 + w, y + rh - 1.f), ImGui::GetColorU32(th::rgb(th::accent, 0.5f)), 3.f);
                ImGui::SetMouseCursor((mine ? d.part : part) == 3 ? ImGuiMouseCursor_Hand : (mine || part) ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Arrow);
                if (!mine && !ImGui::IsPopupOpen("##bar"))
                    ImGui::SetTooltip("%s: %.1f s\n%s", junc_sig_name(l).c_str(), l.green, i18n::tr_lit("Arrastrá la barra o sus puntas. Clic en la barra: tiempos exactos. Clic en un hueco: otro verde."));
            }
            if (ImGui::IsItemActivated()) {
                auto& m = junc_sig_own(l);
                m.greens = greens; // (as they are drawn)
                if (part == 0) {
                    m.greens.push_back({std::round(tm * 2.f) * 0.5f, 1.f});
                    span = static_cast<int>(m.greens.size()) - 1;
                }
                d.id = id;
                d.kind = l.kind;
                d.span = span;
                d.part = part == 0 ? 2 : part;
                d.fresh = part == 0;
                d.moved = false;
                d.t0 = tm;
                d.s0 = m.greens[static_cast<std::size_t>(span)].first;
                d.l0 = m.greens[static_cast<std::size_t>(span)].second;
            }
            if (mine && ImGui::IsItemActive()) {
                auto& m = junc_sig_own(l);
                if (static_cast<std::size_t>(d.span) < m.greens.size()) {
                    const float dt = std::round((tm - d.t0) * 2.f) * 0.5f;
                    if (dt != 0.f) d.moved = true;
                    if (d.moved) {
                        auto& g = m.greens[static_cast<std::size_t>(d.span)];
                        const float most = cyc - 1.f;
                        if (d.part == 3) g.first = std::fmod(d.s0 + dt + 2.f * cyc, cyc);
                        else if (d.part == 2) g.second = (std::clamp)(d.l0 + dt, 1.f, most);
                        else {
                            const float len = (std::clamp)(d.l0 - dt, 1.f, most);
                            g.first = std::fmod(d.s0 + d.l0 - len + 2.f * cyc, cyc);
                            g.second = len;
                        }
                        junc.sig_replan = true;
                    }
                }
            } else if (mine && ImGui::IsItemDeactivated()) {
                auto& m = junc_sig_own(l);
                if (d.fresh && !d.moved && static_cast<std::size_t>(d.span) < m.greens.size()) m.greens[static_cast<std::size_t>(d.span)].second = 8.f;
                if (!d.moved && !d.fresh) {
                    // a plain click: its times in numbers (nothing changed yet: an automatic light stays so)
                    if (!l.manual) std::erase_if(sp.manual, [&](const auto& q) { return q.spline_id == id && q.kind == l.kind; });
                    junc.sig_edit_span = d.span;
                    ImGui::OpenPopup("##bar");
                } else {
                    commit = true;
                }
                d = {};
            }
            if (ImGui::BeginPopup("##bar")) {
                hover = static_cast<int>(i);
                ImGui::TextUnformatted(junc_sig_name(l).c_str());
                if (junc.sig_edit_span >= 0 && static_cast<std::size_t>(junc.sig_edit_span) < greens.size()) {
                    auto g = greens[static_cast<std::size_t>(junc.sig_edit_span)];
                    float to = std::fmod(g.first + g.second, cyc);
                    bool c = false;
                    ImGui::SetNextItemWidth(110.f);
                    if (ImGui::InputFloat(i18n::tr_lit("Desde (s)"), &g.first, 0.5f, 5.f, "%.1f")) g.first = std::fmod(g.first + 2.f * cyc, cyc), c = true;
                    ImGui::SetNextItemWidth(110.f);
                    if (ImGui::InputFloat(i18n::tr_lit("Hasta (s)"), &to, 0.5f, 5.f, "%.1f")) g.second = std::fmod(to - g.first + 2.f * cyc, cyc), c = true;
                    ImGui::SetNextItemWidth(110.f);
                    c |= ImGui::InputFloat(i18n::tr_lit("Dura (s)"), &g.second, 0.5f, 5.f, "%.1f");
                    const bool del = ImGui::Button(i18n::tr_lit("Borrar este verde"));
                    if (c || del) {
                        auto& m = junc_sig_own(l);
                        m.greens = greens;
                        if (del) {
                            m.greens.erase(m.greens.begin() + junc.sig_edit_span);
                            ImGui::CloseCurrentPopup();
                        } else {
                            g.second = (std::clamp)(g.second, 1.f, cyc - 1.f);
                            m.greens[static_cast<std::size_t>(junc.sig_edit_span)] = g;
                        }
                        commit = true;
                    }
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        const float hx = x0 + junc_clock(cyc) * ppx;
        dl->AddLine(ImVec2(hx, o.y + rule * 0.5f), ImVec2(hx, bottom), IM_COL32(255, 255, 255, 220), 1.5f);
        dl->AddTriangleFilled(ImVec2(hx - 5.f, o.y + rule * 0.45f), ImVec2(hx + 5.f, o.y + rule * 0.45f), ImVec2(hx, o.y + rule), ImGui::GetColorU32(th::rgb(th::accent)));
        ImGui::SetCursorScreenPos(ImVec2(o.x, bottom));
        ImGui::Dummy(ImVec2(lab + w, 4.f));
        if (back_kind >= 0) {
            std::erase_if(sp.manual, [&](const auto& q) { return q.spline_id == back_id && q.kind == back_kind; });
            commit = true;
        }
        if (!sp.manual.empty() && ImGui::SmallButton(i18n::tr_lit("Todo automático otra vez"))) {
            sp.manual.clear();
            commit = true;
        }
        for (const auto& c : r.signals.clashes) {
            ImGui::PushStyleColor(ImGuiCol_Text, th::rgb(th::warning));
            ImGui::TextWrapped(i18n::tr_lit("Verde a la vez y se cruzan: %s y %s (%.1f s)"), junc_sig_name(r.signals.lights[static_cast<std::size_t>(c.a)]).c_str(),
                               junc_sig_name(r.signals.lights[static_cast<std::size_t>(c.b)]).c_str(), c.seconds);
            ImGui::PopStyleColor();
        }
        junc_draw_signal_map(hover);
        // (the bars follow the mouse; the group of the .sco is written when it is let go)
        if (commit) {
            junc.sig_replan = false;
            junc_replan();
        } else if (junc.sig_replan) {
            junc.sig_replan = false;
            editor::plan_junction_signals(r, sp);
        }
    };
