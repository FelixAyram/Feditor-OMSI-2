#include "ui/assistant_window.hpp"

#include "ui/ai_link_panel.hpp"

#include "beamng/bng_json.hpp"
#include "omsi/assistant_model.hpp"
#include "omsi/map_assistant.hpp"
#include "omsi/mcp.hpp"
#include "ui/i18n.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <cstdio>

namespace omsi::ui {
namespace {

using i18n::tr_lit;

// To be clicked: they are requests, so they are in one of the languages it reads (English where the editor's is another).
constexpr int kExamples = 7;
const char* example(int i) {
    static constexpr const char* kEs[kExamples] = {"poné árboles a los dos lados de esta calle", "poné farolas cada 30 metros a la derecha", "agregá una parada acá llamada Plaza Mitre",
                                                   "llená esta manzana de casas", "borrá los objetos repetidos", "llevame a la estación", "generá la línea 102"};
    static constexpr const char* kEn[kExamples] = {"put trees on both sides of this street", "put street lights every 30 metres on the right", "add a bus stop here called Central Park",
                                                   "fill this block with houses", "delete duplicate objects", "take me to the station", "generate line 102"};
    static constexpr const char* kPt[kExamples] = {"coloque árvores dos dois lados desta rua", "coloque postes de luz a cada 30 metros à direita", "adicione um ponto aqui chamado Praça da Sé",
                                                   "preencha este quarteirão com casas", "apague os objetos repetidos", "me leve para a estação", "gere a linha 102"};
    static constexpr const char* kDe[kExamples] = {"Setze Bäume auf beiden Seiten dieser Straße", "Setze alle 30 Meter Laternen auf der rechten Seite", "Setze hier eine Haltestelle namens Rathausplatz",
                                                   "Fülle diesen Block mit Häusern", "Lösche doppelte Objekte", "Bring mich zum Bahnhof", "Erzeuge die Linie 102"};
    switch (i18n::language()) {
    case i18n::Lang::Es: return kEs[i];
    case i18n::Lang::Pt: return kPt[i];
    case i18n::Lang::De:
    case i18n::Lang::Lb: return kDe[i];
    default: return kEn[i];
    }
}

void wrapped(const char* text) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)), ImGui::TextWrapped("%s", text), ImGui::PopStyleColor(); }
void warns(const char* text) { ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning)), ImGui::TextWrapped("%s", text), ImGui::PopStyleColor(); }
void hint(const char* text) {
    if (!ImGui::IsItemHovered()) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}
bool field(const char* name, const char* id, std::string& v, bool secret = false) { // true: it was changed, and left
    char b[512];
    std::snprintf(b, sizeof b, "%s", v.c_str());
    ImGui::TextUnformatted(name);
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::InputText(id, b, sizeof b, secret ? ImGuiInputTextFlags_Password : 0)) v = b;
    return ImGui::IsItemDeactivatedAfterEdit();
}

// Letting an AI connect to the editor
void connection(const AssistantView& v) {
    auto& a = *v.ai;
    static double s_copied = -10.0;
    const auto copy = [](const std::string& what) { ImGui::SetClipboardText(what.c_str()), s_copied = ImGui::GetTime(); };
    wrapped(tr_lit("Claude, o cualquier programa de esta PC que hable MCP, puede mirar el mapa abierto y cambiarlo con las herramientas del editor."));
    if (ImGui::Checkbox(tr_lit("Permitir que una IA se conecte a Feditor"), &a.on) && v.ai_changed) v.ai_changed(true);
    if (v.ai_problem && !v.ai_problem->empty()) warns(v.ai_problem->c_str());
    if (!a.on) return;
    if (ImGui::Checkbox(tr_lit("Que cambie y guarde sin preguntarme"), &a.alone) && v.ai_changed) v.ai_changed(false);
    hint(tr_lit("Apagado, cada cambio espera acá a que toques Aplicar. Prendido, los hace solos; sólo borrar paradas se pregunta igual. Cada cambio se deshace con Ctrl+Z."));
    warns(tr_lit("Lo que lee del mapa, y las imágenes que pide de esta ventana, le llegan a esa IA y a la empresa que la hace."));
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const std::string exe = v.exe ? *v.exe : std::string{};
    if (ImGui::Button(tr_lit("Copiar para Claude Code"), ImVec2(half, 0.f))) copy("claude mcp add feditor -- \"" + exe + "\" --mcp");
    hint(tr_lit("Una orden para pegar en la terminal."));
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Copiar configuración (JSON)"), ImVec2(half, 0.f))) {
        using J = bng::JsonValue;
        J args = J::make_array(), one = J::make_object(), all = J::make_object(), top = J::make_object();
        args.push_back(J::make_string("--mcp"));
        one.set("command", J::make_string(exe)), one.set("args", std::move(args));
        all.set("feditor", std::move(one));
        top.set("mcpServers", std::move(all));
        copy(bng::json_write_pretty(top));
    }
    hint(tr_lit("Para los programas que guardan sus servidores MCP en un archivo."));
    if (ImGui::Button(tr_lit("Copiar dirección y llave"), ImVec2(half, 0.f))) copy("http://127.0.0.1:" + std::to_string(a.port) + "/mcp\nAuthorization: Bearer " + a.key);
    hint(tr_lit("Para los programas que se conectan por dirección. No le pases la llave a nadie."));
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Cambiar la llave"), ImVec2(half, 0.f)) && v.new_key) v.new_key();
    hint(tr_lit("Los que se conectan por dirección van a necesitar la nueva."));
    const double last = mcp::last_use();
    char b[200];
    if (ImGui::GetTime() - s_copied < 2.5) std::snprintf(b, sizeof b, "%s", tr_lit("Copiado al portapapeles"));
    else if (last < 0.0) std::snprintf(b, sizeof b, "%s", tr_lit("Todavía no se conectó ninguna."));
    else if (last < 120.0) std::snprintf(b, sizeof b, tr_lit("Conectada: último pedido hace %d s"), static_cast<int>(last));
    else std::snprintf(b, sizeof b, tr_lit("Conectada: último pedido hace %d min"), static_cast<int>(last / 60.0));
    wrapped(b);
}

// A model of one's own
void own_model(const AssistantView& v) {
    auto& a = *v.ai;
    bool changed = ImGui::Checkbox(tr_lit("Preguntarle a un modelo lo que el asistente no entienda"), &a.model);
    wrapped(tr_lit("Uno que tengas en esta PC (Ollama) o un servicio compatible con OpenAI, con tu propia clave."));
    if (a.model) {
        changed = field(tr_lit("Dirección"), "##model_url", a.model_url) || changed;
        const auto where = assistant::address_of(a.model_url);
        if (where == assistant::Address::open) warns(tr_lit("Tiene que empezar con https://, o ser de esta misma PC."));
        else if (where != assistant::Address::fine) warns(tr_lit("Esa dirección no sirve."));
        changed = field(tr_lit("Modelo"), "##model_name", a.model_name) || changed;
        changed = field(tr_lit("Clave (vacía si no hace falta)"), "##model_key", a.model_key, true) || changed;
        wrapped(tr_lit("Se manda sólo lo que escribís y cuántas cosas hay elegidas:"));
        ImGui::TextUnformatted(v.sent.c_str());
    }
    if (changed && v.ai_changed) v.ai_changed(false);
}

} // namespace

void draw_assistant_window(const AssistantView& v) {
    if (!v.open || !*v.open) return;
    static char s_text[assistant::kLongest + 1] = "";
    const float kWide = ImGui::GetFontSize() * 28.f;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.62f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.f));
    if (!ImGui::Begin((std::string(tr_lit("Asistente")) + "###feditor_assistant").c_str(), v.open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) return ImGui::End();
    ImGui::PushTextWrapPos(kWide);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const float button = ImGui::CalcTextSize(tr_lit("Preparar")).x + 28.f;
    ImGui::SetNextItemWidth(kWide - button - ImGui::GetStyle().ItemSpacing.x);
    const bool busy = v.done >= 0.f || v.thinking;
    bool go = ImGui::InputTextWithHint("##ask", tr_lit("¿Qué querés hacer en el mapa?"), s_text, sizeof s_text, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(busy || s_text[0] == '\0');
    go = ImGui::Button(tr_lit("Preparar"), ImVec2(button, 0.f)) || go;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr_lit("Muestra qué cambiaría. Todavía no cambia nada."));
    std::string asked;
    if (go && !busy && s_text[0] != '\0') asked = s_text;

    if (v.note && !v.note->empty()) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning)), ImGui::TextUnformatted(v.note->c_str()), ImGui::PopStyleColor();
    if (v.thinking) {
        if (ImGui::Button(tr_lit("Cancelar"), ImVec2(kWide, 0.f)) && v.cancel) v.cancel();
    } else if (busy) {
        ImGui::ProgressBar(v.done, ImVec2(kWide, 0.f));
    } else if (v.lines && !v.lines->empty()) {
        ImGui::Separator();
        if (v.foreign) ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::warning)), ImGui::TextUnformatted(tr_lit("Lo pide la IA conectada:")), ImGui::PopStyleColor();
        for (const auto& l : *v.lines) ImGui::Bullet(), ImGui::TextUnformatted(l.c_str());
        ImGui::TextDisabled("%s", tr_lit("Nada cambia hasta que toques Aplicar. Después se deshace con un solo Ctrl+Z."));
        const float half = (kWide - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ImGui::Button(tr_lit("Aplicar"), ImVec2(half, 32.f)) && v.apply) v.apply();
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"), ImVec2(half, 32.f)) && v.cancel) v.cancel();
    }
    if (v.examples && !busy) {
        ImGui::Separator();
        ImGui::TextDisabled("%s", tr_lit("Por ejemplo:"));
        for (int i = 0; i < kExamples; ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(example(i), false, 0, ImVec2(kWide, 0.f))) {
                std::snprintf(s_text, sizeof s_text, "%s", example(i));
                asked = s_text;
            }
            ImGui::PopID();
        }
        const bool alone = !v.ai || (!v.ai->on && !v.ai->model);
        ImGui::TextDisabled("%s", alone ? tr_lit("Entiende español, inglés, portugués y alemán. Funciona sin internet y no manda nada.") : tr_lit("Entiende español, inglés, portugués y alemán."));
    }
    if (v.ai) {
        ImGui::Dummy(ImVec2(kWide, 0.f)); // (the sections as wide as the rest)
        if (ImGui::CollapsingHeader(tr_lit("Conectar con una IA"))) ImGui::PushID("ai"), connection(v), ImGui::PopID();
        if (v.line) {
            if (ImGui::CollapsingHeader(tr_lit("Un enlace para ChatGPT, Gemini, Grok, Claude…"))) ImGui::PushID("link"), draw_ai_link(v.line), ImGui::PopID();
            if (ImGui::CollapsingHeader(tr_lit("Con cualquier IA gratis: copiar y pegar"))) ImGui::PushID("paste"), draw_ai_paste(v.line), ImGui::PopID();
        }
        if (ImGui::CollapsingHeader(tr_lit("Un modelo propio"))) ImGui::PushID("model"), own_model(v), ImGui::PopID();
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
    if (!asked.empty() && v.ask) v.ask(asked);
}

} // namespace omsi::ui
