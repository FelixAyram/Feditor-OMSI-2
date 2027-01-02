#include "ui/ai_link_panel.hpp"

#include "omsi/ai_link.hpp"
#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <cstdio>
#include <string>

namespace omsi::ui {
namespace {

using i18n::tr_lit;
namespace link = omsi::ai_link;

double s_copied = -10.0;

void quiet(const char* text) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)), ImGui::TextWrapped("%s", text), ImGui::PopStyleColor(); }
void warns(const char* text) { ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning)), ImGui::TextWrapped("%s", text), ImGui::PopStyleColor(); }
void copy(const std::string& what) { ImGui::SetClipboardText(what.c_str()), s_copied = ImGui::GetTime(); }
void copied() {
    if (ImGui::GetTime() - s_copied < 2.5) quiet(tr_lit("Copiado al portapapeles"));
}

// What it may do: what only looks and adds is open, the rest is opened one by one
void may() {
    bool alone = link::alone();
    if (ImGui::Checkbox(tr_lit("Que cambie el mapa sin preguntarme cada vez"), &alone)) link::let_alone(alone);
    if (!ImGui::TreeNode(tr_lit("Qué puede hacer"))) return;
    quiet(tr_lit("Lo marcado vale hasta que cierres Feditor. Lo que borra, guarda, crea archivos o sale del mapa abierto viene cerrado."));
    bool closed = false;
    for (const auto& t : link::tools()) {
        if (!t.open && !closed) closed = true, ImGui::Separator();
        bool yes = link::allowed(t.name);
        ImGui::PushID(t.name);
        if (ImGui::Checkbox(link::label(t.name), &yes)) link::allow(t.name, yes);
        ImGui::PopID();
    }
    quiet(tr_lit("Si cambiás esto con una IA ya conectada, actualizá en ella las herramientas del conector."));
    ImGui::TreePop();
}

} // namespace

void draw_ai_link(const LineToEditor& line) {
    static int s_hours = 1; // of kHours
    static constexpr int kHours[] = {1, 4, 12};
    static std::string s_relay = link::relay();
    static bool s_bad = false;
    const auto st = link::state();
    const float wide = ImGui::GetContentRegionAvail().x, half = (wide - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

    quiet(tr_lit("Una IA del navegador o del celular trabaja en el mapa abierto, mientras Feditor está abierto. Sirve donde se puede agregar un conector MCP por dirección."));
    if (st.is == link::Is::off || st.is == link::Is::failed) {
        if (!st.status.empty()) warns(st.status.c_str());
        warns(tr_lit("Quien tenga el enlace puede usarlo: no lo publiques. Lo que la IA lee del mapa, y las fotos de esta ventana, le llegan a la empresa que la hace."));
        ImGui::TextUnformatted(tr_lit("Dura (horas)"));
        for (int i = 0; i < 3; ++i) ImGui::SameLine(), ImGui::RadioButton(std::to_string(kHours[i]).c_str(), &s_hours, i);
        ImGui::BeginDisabled(s_bad);
        if (ImGui::Button(tr_lit("Crear el enlace"), ImVec2(wide, 0.f)))
            if (auto l = line()) link::start(std::move(l), kHours[s_hours]);
        ImGui::EndDisabled();
        if (ImGui::TreeNode(tr_lit("Usar otro servidor"))) {
            char b[300];
            std::snprintf(b, sizeof b, "%s", s_relay.c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::InputTextWithHint("##relay", "https://", b, sizeof b)) s_relay = b;
            if (ImGui::IsItemDeactivatedAfterEdit()) s_bad = !link::set_relay(s_relay);
            if (s_bad) warns(tr_lit("Tiene que empezar con https://, o ser de esta misma PC."));
            quiet(tr_lit("Vacío usa el túnel gratis de Cloudflare, sin cuenta. Para tener uno propio: carpeta «relay» del proyecto."));
            ImGui::TreePop();
        }
    } else if (st.is == link::Is::opening) {
        quiet(st.status.empty() ? tr_lit("Preparando el enlace…") : st.status.c_str());
        if (ImGui::Button(tr_lit("Cancelar"), ImVec2(wide, 0.f))) link::stop();
    } else {
        char b[300];
        if (!st.status.empty()) warns(st.status.c_str());
        std::snprintf(b, sizeof b, tr_lit("Enlace abierto: le quedan %d min"), st.minutes);
        ImGui::TextUnformatted(b);
        // (the link itself is not written: it would be in the pictures of this window)
        if (st.moved) warns(tr_lit("La dirección del túnel cambió: el enlace anterior ya no sirve. Copiá el nuevo y cambialo en el conector de la IA."));
        ImGui::BeginDisabled(st.link.empty());
        if (ImGui::Button(st.moved ? tr_lit("Copiar el enlace nuevo") : tr_lit("Copiar el enlace"), ImVec2(half, 0.f))) copy(st.link), link::copied();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cortar ahora"), ImVec2(half, 0.f))) link::stop();
        copied();
        if (st.since < 0.0) {
            quiet(tr_lit("Todavía no se conectó ninguna."));
            quiet(tr_lit("En la IA, buscá «Conectores» o «Aplicaciones», agregá uno personalizado (MCP) y pegá el enlace. Sin inicio de sesión. Si no lo encuentra, esperá un minuto y probá de nuevo."));
        } else {
            std::snprintf(b, sizeof b, tr_lit("Se presenta como: %s"), st.who.empty() ? "?" : st.who.c_str());
            ImGui::TextUnformatted(b);
            std::snprintf(b, sizeof b, tr_lit("Pedidos: %d. El último, hace %d s"), st.asked, static_cast<int>(st.since));
            quiet(b);
            if (!st.tool.empty()) quiet(link::label(st.tool));
        }
    }
    may();
}

void draw_ai_paste(const LineToEditor& line) {
    const auto p = link::plan();
    const float wide = ImGui::GetContentRegionAvail().x, half = (wide - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    quiet(tr_lit("Para ChatGPT gratis, Gemini, Meta AI y las que no aceptan un enlace. No se conecta nada: vos llevás y traés los textos."));
    ImGui::BeginDisabled(p.running);
    if (ImGui::Button(tr_lit("1. Copiar el texto para la IA"), ImVec2(wide, 0.f)))
        if (auto l = line()) link::write_prompt(std::move(l));
    quiet(tr_lit("Pegalo en la IA, escribí al final qué querés y mandalo."));
    if (ImGui::Button(tr_lit("2. Pegar lo que contestó"), ImVec2(wide, 0.f))) {
        const char* t = ImGui::GetClipboardText();
        link::read_plan(t ? t : "");
    }
    ImGui::EndDisabled();
    copied();
    if (!p.problem.empty()) warns(p.problem.c_str());
    if (!p.steps.empty()) {
        bool begun = false;
        for (std::size_t i = 0; i < p.steps.size(); ++i) {
            const auto& k = p.steps[i];
            begun = begun || k.is != 0;
            const auto color = k.is == 2 ? theme::success : k.is < 0 ? theme::danger : k.is == 1 ? theme::accent : theme::text;
            ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(color));
            ImGui::TextWrapped("%d. %s", static_cast<int>(i) + 1, link::label(k.tool));
            ImGui::PopStyleColor();
            if (k.is < 0) quiet(k.result.substr(0, 300).c_str());
        }
        if (p.running) {
            if (ImGui::Button(tr_lit("Parar"), ImVec2(wide, 0.f))) link::drop_plan();
        } else {
            if (!begun) {
                if (ImGui::Button(tr_lit("3. Hacerlo"), ImVec2(half, 0.f)))
                    if (auto l = line()) link::run_plan(std::move(l));
            } else if (ImGui::Button(tr_lit("Copiar el resultado para la IA"), ImVec2(half, 0.f))) copy(link::results());
            ImGui::SameLine();
            if (ImGui::Button(tr_lit("Descartar"), ImVec2(half, 0.f))) link::drop_plan();
        }
    }
    may();
}

void ai_link_frame(bool& assistant_open) {
    if (std::string t; link::take_text(t)) copy(t);
    const auto st = link::state();
    if (st.is != link::Is::on) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y - 12.f), ImGuiCond_Always, ImVec2(0.5f, 1.f));
    if (ImGui::Begin("###feditor_ai_link_notice", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
        const bool now = st.since >= 0.0 && st.since < 10.0;
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(now ? theme::accent_hi : theme::warning));
        ImGui::TextUnformatted(st.moved ? tr_lit("El enlace para la IA cambió: hay que pegar el nuevo") : st.link.empty() ? tr_lit("Enlace para una IA: volviendo a conectar…") : st.since < 0.0 ? tr_lit("Enlace para una IA: abierto") : now ? tr_lit("Una IA de internet está usando el mapa") : tr_lit("Una IA de internet está conectada"));
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (st.moved) {
            if (ImGui::SmallButton(tr_lit("Copiar el enlace nuevo"))) copy(st.link), link::copied();
            ImGui::SameLine();
        }
        if (ImGui::SmallButton(tr_lit("Ver"))) assistant_open = true;
        ImGui::SameLine();
        if (ImGui::SmallButton(tr_lit("Cortar"))) link::stop();
    }
    ImGui::End();
}

} // namespace omsi::ui
