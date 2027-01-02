// ---- The session's tab: making a game, coming into one, who is in it ------------------------------------------------
// Included inside run_map_editor_app (setup_06), after mod_online_play. Takes the place of the tab mod_coop draws
// (online_lobby); the room itself is omsi::coop::Session, what a code says and what went wrong omsi/online/lobby.hpp.
    const auto net_trouble = [](omsi::online::Trouble t) -> const char* {
        namespace i18n = omsi::ui::i18n;
        using T = omsi::online::Trouble;
        switch (t) {
        case T::bad_code: return i18n::tr_lit("Ese código no es de esta partida. Pedile a tu amigo que te lo copie de nuevo.");
        case T::no_answer: return i18n::tr_lit("La partida no contesta. Fijate que tu amigo la tenga abierta; si están en casas distintas, que elija «Por internet».");
        case T::refused: return i18n::tr_lit("En esa computadora no hay ninguna partida abierta ahora.");
        case T::old_code: return i18n::tr_lit("Ese código ya venció: cada partida tiene uno nuevo. Pedile el de ahora.");
        case T::full: return i18n::tr_lit("La partida está llena: entran hasta 8 personas.");
        case T::other_version: return i18n::tr_lit("Tienen versiones distintas de Feditor. Actualicen los dos a la última.");
        case T::too_many_tries: return i18n::tr_lit("Se probó demasiadas veces con un código equivocado. Esperá un minuto.");
        case T::kicked: return i18n::tr_lit("El anfitrión te sacó de la partida.");
        case T::host_left: return i18n::tr_lit("El anfitrión cerró la partida.");
        case T::lost: return i18n::tr_lit("Se cortó la conexión y no volvió.");
        case T::port_taken: return i18n::tr_lit("Otro programa está usando ese puerto. Cerralo o cambiá el número en «Más opciones».");
        case T::taken: return i18n::tr_lit("Ya hay alguien con tu perfil en la partida.");
        default: return nullptr;
        }
    };
    struct NetLobby {
        std::string code;
        bool home = false;       // making one: only for this house's network
        std::string err;
    } net_lobby;
    online_lobby = [&]() -> bool {
        namespace i18n = omsi::ui::i18n;
        auto& u = net_lobby;
        auto& cu = *coop_ui;
        auto& prof = coop.profile();
        if (!cu.profile_loaded) {
            std::snprintf(cu.name, sizeof(cu.name), "%s", prof.name.c_str());
            std::memcpy(cu.color, prof.color, sizeof(cu.color));
            cu.profile_loaded = true;
        }
        const auto role = coop.role();
        const ImVec4 red(1.f, 0.5f, 0.42f, 1.f), green(0.38f, 0.85f, 0.5f, 1.f), yellow(1.f, 0.8f, 0.35f, 1.f);
        const auto said = [](const ImVec4& c, const std::string& t) {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextColored(c, "%s", t.c_str());
            ImGui::PopTextWrapPos();
        };
        const auto dull = [](const char* t) {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("%s", t);
            ImGui::PopTextWrapPos();
        };
        const auto go = [&](const std::string& code) {
            u.err.clear();
            if (!coop.network_consent()) return void(cu.intro_step = 2);
            std::string err;
            if (!coop.join(code, cfg.omsi_root, err)) u.err = err;
        };
        const auto input = [](const char* id, const char* hint, std::string& s, std::size_t most) {
            static std::string s_buf;
            s_buf.assign(s);
            s_buf.resize(most, '\0');
            if (ImGui::InputTextWithHint(id, hint, s_buf.data(), s_buf.size())) {
                s.assign(s_buf.c_str());
                return true;
            }
            return false;
        };

        // --- me ---
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
        bool me = ImGui::InputTextWithHint("##me", i18n::tr_lit("Tu nombre"), cu.name, sizeof(cu.name));
        me = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SameLine();
        if (ImGui::ColorEdit3(i18n::tr_lit("Tu color"), cu.color, ImGuiColorEditFlags_NoInputs)) std::memcpy(prof.color, cu.color, sizeof(prof.color));
        me |= ImGui::IsItemDeactivatedAfterEdit();
        if (me) prof.name = omsi::online::chat_name(cu.name), coop.save_profile();
        ImGui::Separator();

        double next = 0.0;
        int tries = 0;
        if (coop.retrying(&next, &tries)) {
            char b[200];
            std::snprintf(b, sizeof(b), i18n::tr_lit("Se cortó la conexión. Vuelvo a intentar en %d s (intento %d)."), (std::max)(0, static_cast<int>(std::ceil(next))), tries + 1);
            said(yellow, b);
            dull(i18n::tr_lit("Podés seguir: lo que hagas en el mapa se manda al volver."));
            if (ImGui::Button(i18n::tr_lit("Dejar de intentar"))) coop.stop_retrying();
            return true;
        }
        if (coop.connecting()) {
            static const char* dots[4] = {"", ".", "..", "..."};
            said(yellow, std::string(i18n::tr_lit("Entrando a la partida")) + dots[static_cast<int>(ImGui::GetTime() * 2.0) % 4]);
            if (ImGui::Button(i18n::tr_lit("Cancelar"))) coop.leave();
            return true;
        }

        if (role == omsi::coop::Role::None) {
            if (!u.err.empty()) said(red, u.err);
            else if (const char* t = net_trouble(coop.trouble())) said(red, t);

            // --- into one ---
            ImGui::SeparatorText(i18n::tr_lit("Entrar a una partida"));
            const float bw = ImGui::CalcTextSize(i18n::tr_lit("Pegar")).x + 24.f;
            ImGui::SetNextItemWidth(-bw - 8.f);
            input("##code", i18n::tr_lit("El código, o el mensaje entero"), u.code, 2000);
            ImGui::SameLine();
            if (ImGui::Button(i18n::tr_lit("Pegar"), ImVec2(bw, 0.f)))
                if (const char* c = ImGui::GetClipboardText()) u.code = std::string(c).substr(0, 1900);
            const auto code = omsi::online::read_code(u.code);
            using Is = omsi::online::Code::Is;
            const bool good = code.is == Is::direct || code.is == Is::tunnel;
            if (code.is == Is::bad) said(red, i18n::tr_lit("Ahí no hay ningún código de Feditor."));
            else if (code.is == Is::half) dull(i18n::tr_lit("Al código le falta una parte."));
            else if (code.is == Is::tunnel) said(green, i18n::tr_lit("Código por internet: nadie ve tu dirección IP."));
            else if (code.is == Is::direct && code.nearby) said(green, i18n::tr_lit("Código de tu misma red o VPN."));
            else if (code.is == Is::direct) said(yellow, i18n::tr_lit("Código directo por internet: el anfitrión va a ver tu dirección IP."));
            ImGui::BeginDisabled(!good);
            if (ImGui::Button(i18n::tr_lit("Entrar"), ImVec2(-1.f, 0.f))) go(code.text);
            ImGui::EndDisabled();

            const auto lan = coop.lan_peers();
            bool any = false;
            for (const auto& p : lan) {
                if (p.code.empty()) continue;
                if (!std::exchange(any, true)) ImGui::TextUnformatted(i18n::tr_lit("En tu red"));
                ImGui::PushID(p.guid.c_str());
                if (ImGui::SmallButton(i18n::tr_lit("Entrar"))) go(p.code);
                ImGui::SameLine();
                ImGui::Text("%s%s%s", omsi::online::chat_name(p.name).c_str(), p.map.empty() ? "" : "  -  ", omsi::online::clean_text(p.map, 60).c_str());
                ImGui::PopID();
            }
            const auto last = coop.recents();
            if (!last.empty()) ImGui::TextUnformatted(i18n::tr_lit("Recientes"));
            for (std::size_t i = 0; i < last.size() && i < 6; ++i) {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton(i18n::tr_lit("Entrar"))) go(last[i].code);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Sirve mientras el anfitrión no haya cerrado esa partida."));
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) {
                    coop.forget_recent(i);
                    ImGui::PopID();
                    break;
                }
                ImGui::SameLine();
                std::tm tm{};
                const std::time_t tt = static_cast<std::time_t>(last[i].when);
                char day[24] = "";
                if (localtime_s(&tm, &tt) == 0) std::strftime(day, sizeof(day), "%d/%m %H:%M", &tm);
                ImGui::Text("%s  -  %s  %s", last[i].name.c_str(), last[i].map.c_str(), day);
                ImGui::PopID();
            }

            // --- one of mine ---
            ImGui::SeparatorText(i18n::tr_lit("Crear una partida"));
            dull(i18n::tr_lit("Con el mapa que tenés abierto. Vos ponés la hora, el clima y el tránsito."));
            if (ImGui::RadioButton(i18n::tr_lit("Por internet"), !u.home)) u.home = false;
            ImGui::SameLine();
            if (ImGui::RadioButton(i18n::tr_lit("En mi casa o por VPN"), u.home)) u.home = true;
            if (ImGui::Button(i18n::tr_lit("Crear partida"), ImVec2(-1.f, 0.f))) {
                if (!coop.network_consent()) cu.intro_step = 2;
                else {
                    std::filesystem::path live = cfg.workspace && !cfg.workspace->actual_dir.empty() ? map::workspace_live_map_dir(*cfg.workspace) : map::live_map_dir_from_folder(cfg.global.root);
                    if (live.empty()) live = cfg.global.root;
                    u.err.clear();
                    std::string err;
                    if (!coop.host(cfg.omsi_root, live, static_cast<std::uint16_t>(cu.port), err)) u.err = err;
                    cu.share_mode = u.home ? 0 : 1;
                }
            }
            if (ImGui::TreeNode(i18n::tr_lit("Más opciones"))) {
                ImGui::SetNextItemWidth(130.f);
                ImGui::InputInt(i18n::tr_lit("Puerto"), &cu.port);
                cu.port = (std::clamp)(cu.port, 1024, 65535);
                ImGui::TreePop();
            }
        } else {
            const bool host = role == omsi::coop::Role::Host;
            ImGui::TextColored(green, "%s", host ? i18n::tr_lit("Tu partida está abierta") : i18n::tr_lit("Estás en la partida"));
            ImGui::Text("%s: %s", i18n::tr_lit("Mapa"), coop.map_name().c_str());
            if (const auto a = coop.assets_status(); !a.empty()) dull(a.c_str());
            if (coop.editing_in_ram()) dull(i18n::tr_lit("El mapa del anfitrión está sólo en la memoria: el tuyo no se toca."));
            else if (coop.editing_host_copy()) dull(i18n::tr_lit("Es una copia del mapa del anfitrión: los cambios se guardan en el suyo."));

            if (host) {
                ImGui::SeparatorText(i18n::tr_lit("Invitar"));
                if (ImGui::RadioButton(i18n::tr_lit("Por internet"), cu.share_mode != 0)) cu.share_mode = 1;
                ImGui::SameLine();
                if (ImGui::RadioButton(i18n::tr_lit("En mi casa o por VPN"), cu.share_mode == 0)) cu.share_mode = 0;
                std::string code, open;
                for (const auto& a : coop.local_addresses()) {
                    const bool tunnel = a.rfind("tunel:", 0) == 0;
                    if (cu.share_mode == 0 ? !tunnel && a != coop.public_address() : tunnel) {
                        code = coop.invite_code(a);
                        break;
                    }
                }
                if (!code.empty()) {
                    ImGui::SetNextItemWidth(-1.f);
                    ImGui::InputText("##mine", code.data(), code.size() + 1, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);
                } else if (cu.share_mode == 0) said(yellow, i18n::tr_lit("Esta computadora no está en ninguna red."));
                else {
                    said(yellow, i18n::tr_lit("Preparando la conexión por internet..."));
                    dull(coop.internet_status().c_str());
                }
                ImGui::BeginDisabled(code.empty());
                if (ImGui::Button(i18n::tr_lit("Copiar invitación"))) {
                    ImGui::SetClipboardText((std::string(i18n::tr_lit("Te invito a jugar en Feditor. Mapa")) + ": " + coop.map_name() + "\n" + i18n::tr_lit("Abrí Feditor, pestaña Sesión, pegá este mensaje entero y tocá Entrar:") + "\n" + code).c_str());
                    panel.set_status(i18n::tr_lit("Invitación copiada: pegala en el chat de tu amigo"));
                }
                ImGui::SameLine();
                if (ImGui::Button(i18n::tr_lit("Sólo el código"))) ImGui::SetClipboardText(code.c_str()), panel.set_status(i18n::tr_lit("Código copiado"));
                ImGui::EndDisabled();
                bool lan = coop.shown_on_lan();
                if (ImGui::Checkbox(i18n::tr_lit("Que me vean en mi red"), &lan)) coop.show_on_lan(lan);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i18n::tr_lit("Cualquiera conectado a tu misma red puede entrar sin que le pases el código."));
            }

            ImGui::SeparatorText(i18n::tr_lit("Quién está"));
            const auto users = coop.users();
            const int mine = coop.my_id();
            for (const auto& p : users) {
                ImGui::PushID(p.id);
                ImGui::ColorButton("##c", ImVec4(p.color[0], p.color[1], p.color[2], 1.f), ImGuiColorEditFlags_NoTooltip, ImVec2(14.f, 14.f));
                ImGui::SameLine();
                ImGui::Text("%s%s%s", p.name.c_str(), p.host ? i18n::tr_lit("  (anfitrión)") : "", p.id == mine ? i18n::tr_lit("  (vos)") : "");
                if (p.id != mine) {
                    if (p.ping > 0) {
                        ImGui::SameLine();
                        ImGui::TextColored(p.ping < 90 && p.loss < 2 ? green : p.ping < 220 && p.loss < 6 ? yellow : red, "%d ms   %d %%", p.ping, p.loss);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s\n%s", i18n::tr_lit("Lo que tarda un mensaje en ir y volver, y cuántos se pierden."),
                                              p.direct ? i18n::tr_lit("Los movimientos van por el camino rápido (UDP).") : i18n::tr_lit("Los movimientos van por la misma conexión que el resto (TCP): con pérdida se atrasa más."));
                    }
                    if (!p.plays) ImGui::SameLine(), ImGui::TextDisabled("%s", i18n::tr_lit("versión vieja"));
                    else if (const auto v = net_play.vehs.find(p.id); v != net_play.vehs.end() && v->second.placed) {
                        const char* how = v->second.how == omsi::online::Match::same ? "" : v->second.how == omsi::online::Match::other ? i18n::tr_lit("  (tu copia es distinta: ves su forma)") : i18n::tr_lit("  (no lo tenés: ves su forma)");
                        ImGui::TextDisabled("    %s%s", v->second.what.name.c_str(), how);
                    }
                    ImGui::Dummy(ImVec2(14.f, 1.f));
                    ImGui::SameLine();
                    if (ImGui::SmallButton(i18n::tr_lit("Mensaje"))) open_dm(p.guid);
                    ImGui::SameLine();
                    if (ImGui::SmallButton(p.muted ? i18n::tr_lit("Volver a leer") : i18n::tr_lit("Silenciar"))) coop.mute(p.guid, !p.muted);
                    if (!coop.is_friend(p.guid)) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton(i18n::tr_lit("Agregar amigo"))) coop.add_friend(p.guid, p.name, p.color);
                    }
                    if (host) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton(i18n::tr_lit("Expulsar"))) ImGui::OpenPopup("##out");
                        if (ImGui::BeginPopup("##out")) {
                            ImGui::TextUnformatted(i18n::tr_lit("No va a poder volver a esta partida."));
                            if (ImGui::Button(i18n::tr_lit("Expulsar"))) coop.kick(p.id), ImGui::CloseCurrentPopup();
                            ImGui::EndPopup();
                        }
                    }
                }
                ImGui::PopID();
            }
            if (users.size() < 2) dull(i18n::tr_lit("Todavía estás solo: pasale la invitación a alguien."));

            ImGui::SeparatorText(i18n::tr_lit("Al jugar"));
            if (host) ImGui::Checkbox(i18n::tr_lit("Compartir mi hora, mi clima y mi tránsito"), &net_play.share);
            else dull(i18n::tr_lit("La hora, el clima y el tránsito los pone el anfitrión; tu plata y tu avance son tuyos. Al salir vuelve lo que tenías."));
            ImGui::Checkbox(i18n::tr_lit("Chocar con los demás"), &net_play.hit);
            ImGui::Checkbox(i18n::tr_lit("Nombres sobre los vehículos"), &net_play.tags);
            if (ImGui::Button(coop_walk_active ? i18n::tr_lit("Dejar de caminar") : i18n::tr_lit("Caminar por el mapa"))) coop_walk_active ? coop_walk_exit() : coop_walk_enter();
            ImGui::SameLine();
            if (ImGui::Button(i18n::tr_lit("Salir de la partida"))) {
                if (coop_walk_active && !play_shared.on) coop_walk_exit();
                coop.leave();
            }
        }

        if (ImGui::CollapsingHeader(i18n::tr_lit("¿Quién ve mi dirección IP?"))) {
            dull(i18n::tr_lit("Por internet: nadie de la partida. Todo pasa por un túnel de Cloudflare, que es quien ve las dos."));
            dull(i18n::tr_lit("Con un código directo: la del anfitrión va adentro del código y él ve la de quien entra. Los invitados no se ven entre ellos."));
            dull(i18n::tr_lit("En tu casa: sólo direcciones de tu propia red, que no sirven desde afuera."));
        }
        if (ImGui::CollapsingHeader(i18n::tr_lit("Amigos"))) {
            const auto all = coop.friends();
            if (all.empty()) dull(i18n::tr_lit("Agregalos desde la lista de quién está en una partida."));
            for (const auto& f : all) {
                ImGui::PushID(f.guid.c_str());
                const bool on = coop.friend_online(f.guid);
                ImGui::TextColored(on ? green : ImVec4(0.55f, 0.55f, 0.55f, 1.f), "%s  %s", f.name.c_str(), on ? i18n::tr_lit("(en línea)") : "");
                ImGui::SameLine();
                if (ImGui::SmallButton(i18n::tr_lit("Mensaje"))) open_dm(f.guid);
                ImGui::SameLine();
                if (ImGui::SmallButton(i18n::tr_lit("Borrar"))) coop.remove_friend(f.guid);
                ImGui::PopID();
            }
            const auto docs = std::filesystem::path(cfg.omsi_root) / "F4_perfil_coop";
            if (ImGui::SmallButton(i18n::tr_lit("Exportar perfil")) && coop.export_profile(docs)) panel.set_status(i18n::tr_lit("Perfil exportado a ") + omsi::path_text(docs));
            ImGui::SameLine();
            if (ImGui::SmallButton(i18n::tr_lit("Importar perfil")) && coop.import_profile(docs)) cu.profile_loaded = false, panel.set_status(i18n::tr_lit("Perfil importado"));
        }
        return true;
    };
