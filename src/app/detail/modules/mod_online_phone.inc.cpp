// ---- The room's talk in the phone: its Mensajes app, and the balloon that comes down also while it is put away --------
// Included inside run_map_editor_app (setup_06), after mod_online_lobby. What may be written and read, how long and how
// often, is the session's (omsi/online/chat.hpp).
    struct NetTalk {
        bool in = false;      // a talk is open (else the list of them)
        std::string with;     // "" the room's, else a player's
        char text[1300] = {}; // (300 letters, of up to 4 bytes)
        bool focus = false, low = true;
        std::size_t lines = 0;
        omsi::online::Balloons balloons;
    } net_talk;
    const auto net_name_of = [&](const std::string& guid) {
        if (guid.empty()) return std::string(omsi::ui::i18n::tr_lit("Todos"));
        for (const auto& u : coop.users())
            if (u.guid == guid) return u.name;
        for (const auto& f : coop.friends())
            if (f.guid == guid) return f.name;
        return std::string("?");
    };
    online_unread = [&] {
        const bool in = coop.role() != omsi::coop::Role::None;
        int n = in ? coop.unread("") : 0;
        for (const auto& u : coop.users()) n += u.id == coop.my_id() ? 0 : coop.unread(u.guid);
        return in || coop.retrying() ? n : -1;
    };
    online_page = [&](const OnlinePage& s) {
        namespace i18n = omsi::ui::i18n;
        auto& t = net_talk;
        const float fs = s.fs;
        ImDrawList* d = ImGui::GetWindowDrawList();
        const auto fade = [](ImU32 c) { return ImGui::GetColorU32(c); };
        if (!t.in) {
            const auto row = [&](const std::string& guid, const std::string& name, ImU32 dot) {
                const auto lines = coop.chat(guid);
                const int un = coop.unread(guid);
                const float w = ImGui::GetContentRegionAvail().x, h = fs * 3.6f;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::PushID(guid.c_str());
                const bool go = ImGui::InvisibleButton("##talk", ImVec2(w, h));
                ImGui::PopID();
                d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fade(ImGui::IsItemHovered() || ImGui::IsItemFocused() ? s.soft : s.card), fs * 0.8f);
                d->AddCircleFilled(ImVec2(p.x + fs * 1.5f, p.y + h * 0.5f), fs * 0.9f, fade(dot));
                d->PushClipRect(p, ImVec2(p.x + w - fs * (un ? 2.4f : 0.8f), p.y + h), true);
                d->AddText(s.strong, fs, ImVec2(p.x + fs * 2.9f, p.y + fs * 0.65f), fade(s.ink), name.c_str());
                std::string last;
                for (auto it = lines.rbegin(); it != lines.rend() && last.empty(); ++it)
                    if (!it->system) last = omsi::online::chat_short((guid.empty() ? it->from_name + ": " : std::string()) + it->text, 60);
                d->AddText(s.plain, fs * 0.82f, ImVec2(p.x + fs * 2.9f, p.y + fs * 2.f), fade(s.faint), last.empty() ? i18n::tr_lit("Todavía no hay mensajes") : last.c_str());
                d->PopClipRect();
                if (un > 0) {
                    const std::string n = std::to_string((std::min)(un, 99));
                    const ImVec2 c(p.x + w - fs * 1.3f, p.y + h * 0.5f), z = s.strong->CalcTextSizeA(fs * 0.75f, FLT_MAX, 0.f, n.c_str());
                    d->AddCircleFilled(c, fs * 0.72f, fade(IM_COL32(232, 56, 52, 255)));
                    d->AddText(s.strong, fs * 0.75f, ImVec2(c.x - z.x * 0.5f, c.y - z.y * 0.5f), fade(IM_COL32_WHITE), n.c_str());
                }
                if (go) t.in = true, t.with = guid, t.low = true, t.text[0] = 0;
            };
            row("", i18n::tr_lit("Todos"), s.accent);
            const int me = coop.my_id();
            for (const auto& u : coop.users())
                if (u.id != me) row(u.guid, u.muted ? u.name + "  " + i18n::tr_lit("(silenciado)") : u.name, ImGui::ColorConvertFloat4ToU32(ImVec4(u.color[0], u.color[1], u.color[2], 1.f)));
            return;
        }
        // --- one talk ---
        if (ImGui::Button("<##list")) return void(t.in = false);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(net_name_of(t.with).c_str());
        if (!t.with.empty()) {
            const bool off = coop.muted(t.with);
            const char* l = off ? i18n::tr_lit("Volver a leer") : i18n::tr_lit("Silenciar");
            ImGui::SameLine((std::max)(0.f, ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(l).x - fs * 1.4f));
            if (ImGui::Button(l)) coop.mute(t.with, !off);
        }
        const auto lines = coop.chat(t.with);
        if (ImGui::BeginChild("##lines", ImVec2(0.f, -fs * 4.2f), 0, ImGuiWindowFlags_NoNavInputs)) {
            const std::string me = coop.profile().guid;
            const float w = ImGui::GetContentRegionAvail().x, most = w * 0.78f;
            ImDrawList* b = ImGui::GetWindowDrawList();
            for (std::size_t i = lines.size() > 120 ? lines.size() - 120 : 0; i < lines.size(); ++i) {
                const auto& l = lines[i];
                const bool mine = !l.system && l.from_guid == me, head = !l.system && !mine && t.with.empty() && (i == 0 || lines[i - 1].from_guid != l.from_guid);
                const std::string body = omsi::text::on_screen(l.text), when = fmt_time(l.t);
                const ImVec2 z = s.plain->CalcTextSizeA(fs * 0.92f, FLT_MAX, most - fs * 1.2f, body.c_str());
                const float bw = (std::max)(z.x, fs * 2.4f) + fs * 1.2f, bh = z.y + fs * (l.system ? 0.3f : 1.55f), x = l.system ? (w - bw) * 0.5f : mine ? w - bw : 0.f;
                ImVec2 p = ImGui::GetCursorScreenPos();
                if (head) b->AddText(s.strong, fs * 0.78f, ImVec2(p.x + fs * 0.4f, p.y), fade(s.accent), l.from_name.c_str());
                if (head) p.y += fs;
                p.x += x;
                if (!l.system) b->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh), fade(mine ? s.accent : s.card), fs * 0.8f);
                const ImU32 ink = l.system ? s.faint : mine ? IM_COL32_WHITE : s.ink;
                b->AddText(s.plain, fs * (l.system ? 0.8f : 0.92f), ImVec2(p.x + fs * 0.6f, p.y + fs * 0.3f), fade(ink), body.c_str(), nullptr, most - fs * 1.2f);
                if (!l.system) b->AddText(s.plain, fs * 0.65f, ImVec2(p.x + bw - fs * 2.3f, p.y + bh - fs * 0.85f), fade((ink & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 170)), when.c_str());
                ImGui::Dummy(ImVec2(w, bh + (head ? fs : 0.f)));
            }
            if (t.low || (lines.size() != t.lines && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - fs * 6.f)) ImGui::SetScrollHereY(1.f);
            t.low = false, t.lines = lines.size();
        }
        ImGui::EndChild();
        coop.mark_read(t.with), t.balloons.gone(t.with);
        const bool room = coop.role() != omsi::coop::Role::None && coop.my_id() >= 0;
        const double wait = coop.chat_wait();
        const float bw = fs * 3.4f;
        ImGui::BeginDisabled(!room);
        if (std::exchange(t.focus, false)) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-bw - fs * 0.5f);
        const bool enter = ImGui::InputTextWithHint("##say", room ? i18n::tr_lit("Mensaje") : i18n::tr_lit("Sin conexión"), t.text, sizeof(t.text), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0.f, fs * 0.5f);
        ImGui::BeginDisabled(!t.text[0] || wait > 0.0);
        const bool send = ImGui::Button(">##send", ImVec2(bw, 0.f));
        ImGui::EndDisabled();
        if ((enter || send) && t.text[0]) {
            if (coop.send_chat(t.with, t.text)) t.text[0] = 0, t.low = true;
            t.focus = true;
        }
        ImGui::EndDisabled();
        const std::size_t letters = static_cast<std::size_t>(ImTextCountCharsFromUtf8(t.text, nullptr));
        char b[96];
        if (wait > 0.0 && t.text[0]) std::snprintf(b, sizeof(b), i18n::tr_lit("Esperá %.0f s para escribir de nuevo"), std::ceil(wait));
        else if (letters > omsi::online::kChatLong) std::snprintf(b, sizeof(b), i18n::tr_lit("Muy largo: se mandan %d letras"), static_cast<int>(omsi::online::kChatLong));
        else b[0] = 0;
        ImGui::PushStyleColor(ImGuiCol_Text, s.faint);
        ImGui::TextUnformatted(b);
        ImGui::PopStyleColor();
    };
    // every picture, after the phone: who wrote, and the balloon
    auto online_ui = [&] {
        auto& t = net_talk;
        online_tags();
        const double now = omsi::coop::Session::clock();
        const bool reading = story.phone && story.app == 20 && t.in;
        for (const auto& n : coop.take_news()) {
            if (reading && t.with == n.channel) continue;
            t.balloons.said(n.channel, n.name, n.text, now);
            if (play_shared.on || story.on) story_sound(omsi::editor::SfxCue::PhoneNotice);
        }
        if (!net_playing()) return; // (in the editor the chat's own window blinks)
        const auto* b = t.balloons.now(now);
        if (!b || !phone_ui.notices) return;
        const float fs = ImGui::GetFontSize(), k = static_cast<float>(t.balloons.seen(now)), w = fs * 20.f;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImFont* const plain = ImGui::GetFont();
        ImFont* const strong = ui::ui_font_strong() ? ui::ui_font_strong() : plain;
        const std::string text = omsi::text::on_screen(omsi::online::chat_short(b->text, 110));
        std::string name = b->name;
        if (b->channel.empty()) name += std::string("  ") + omsi::ui::i18n::tr_lit("(a todos)");
        if (b->more > 0) name += "  +" + std::to_string(b->more);
        const float tw = w - fs * 3.8f;
        const ImVec2 z = plain->CalcTextSizeA(fs * 0.92f, FLT_MAX, tw, text.c_str());
        const float h = z.y + fs * 2.3f;
        // (beside the phone while it is out: its left; else where it would be)
        const float right = story_shared.phone_x > 0.f ? story_shared.phone_x - fs * 0.8f : vp->Pos.x + vp->Size.x - 24.f;
        const ImVec2 p(right - w + (1.f - k) * fs * 3.f, vp->Pos.y + fs * 5.f);
        ImDrawList* d = ImGui::GetForegroundDrawList();
        const auto a = [&](int r, int g, int q, int o) { return IM_COL32(r, g, q, static_cast<int>(static_cast<float>(o) * k)); };
        d->AddRectFilled(ImVec2(p.x, p.y + 2.f), ImVec2(p.x + w, p.y + h + 3.f), a(0, 0, 0, 90), fs * 1.1f);
        d->AddRectFilled(p, ImVec2(p.x + w, p.y + h), a(36, 39, 48, 245), fs * 1.1f);
        // a speech balloon
        const ImVec2 c(p.x + fs * 1.6f, p.y + fs * 1.5f);
        d->AddRectFilled(ImVec2(c.x - fs * 0.8f, c.y - fs * 0.65f), ImVec2(c.x + fs * 0.8f, c.y + fs * 0.45f), a(66, 190, 110, 255), fs * 0.4f);
        d->AddTriangleFilled(ImVec2(c.x - fs * 0.45f, c.y + fs * 0.3f), ImVec2(c.x + fs * 0.1f, c.y + fs * 0.4f), ImVec2(c.x - fs * 0.55f, c.y + fs * 0.9f), a(66, 190, 110, 255));
        d->AddText(strong, fs * 0.92f, ImVec2(p.x + fs * 3.f, p.y + fs * 0.65f), a(240, 242, 248, 255), name.c_str());
        d->AddText(plain, fs * 0.92f, ImVec2(p.x + fs * 3.f, p.y + fs * 1.8f), a(210, 214, 224, 255), text.c_str(), nullptr, tw);
    };
