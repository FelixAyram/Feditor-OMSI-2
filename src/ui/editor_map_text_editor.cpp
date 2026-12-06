#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "omsi/fs_cow.hpp"
#include "ui/i18n.hpp"
#include "editor_map_text_editor.hpp"

#include "omsi/logger.hpp"
#include "omsi/utf8_win32.hpp"

#include <imgui.h>
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The .map viewer / editor, drawn in the editor's own ImGui frame (it was a separate Win32 window with an
// embedded HTML page that fell back to a plain white text box): the text with search and go-to-line, and an
// index of every block of the file ([object], [splineAttachement], [attachObj], [spline] ... with id and file)
// to jump to. Saving keeps the file's encoding (UTF-16LE with BOM, UTF-8, or ANSI).

namespace omsi::ui {
namespace {

using i18n::tr_lit;

bool path_is_under(const std::filesystem::path& file, const std::filesystem::path& root) {
    if (root.empty()) return true;
    std::error_code ec;
    const auto rel = std::filesystem::relative(file.lexically_normal(), root.lexically_normal(), ec);
    if (ec || rel.empty()) return false;
    for (const auto& part : rel) {
        if (part == "..") return false;
    }
    return true;
}

enum class Enc { Utf8, Utf16Le, Ansi };

// The file as UTF-8 text for editing, and how it was encoded.
bool load_file_for_edit(const std::filesystem::path& path, std::string& out_utf8, Enc& enc) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE) {
        enc = Enc::Utf16Le;
        const std::size_t wchar_count = (bytes.size() - 2) / 2;
        std::wstring ws(wchar_count, L'\0');
        if (wchar_count > 0) std::memcpy(ws.data(), bytes.data() + 2, wchar_count * 2);
        while (!ws.empty() && ws.back() == L'\0') ws.pop_back();
        out_utf8 = omsi::wide_to_utf8(ws);
        return true;
    }
    if (omsi::is_valid_utf8(bytes)) {
        enc = Enc::Utf8;
        out_utf8 = std::move(bytes);
    } else {
        enc = Enc::Ansi;
        out_utf8 = omsi::acp_to_utf8(bytes);
    }
    return true;
}

bool save_file(const std::filesystem::path& path, const std::string& utf8_text, Enc enc) {
    omsi::fsutil::break_link(path); // copy-on-write workspace: never write through a link
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    if (enc == Enc::Utf16Le) {
        const std::wstring wide = omsi::utf8_to_wide(utf8_text);
        out.put(static_cast<char>(0xFF));
        out.put(static_cast<char>(0xFE));
        for (const wchar_t c : wide) {
            out.put(static_cast<char>(c & 0xFF));
            out.put(static_cast<char>((c >> 8) & 0xFF));
        }
        return static_cast<bool>(out);
    }
    if (enc == Enc::Ansi) {
        const std::wstring wide = omsi::utf8_to_wide(utf8_text);
        const int n = WideCharToMultiByte(CP_ACP, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        std::string acp(static_cast<std::size_t>((std::max)(0, n)), '\0');
        if (n > 0) WideCharToMultiByte(CP_ACP, 0, wide.c_str(), static_cast<int>(wide.size()), acp.data(), n, nullptr, nullptr);
        out.write(acp.data(), static_cast<std::streamsize>(acp.size()));
        return static_cast<bool>(out);
    }
    out.write(utf8_text.data(), static_cast<std::streamsize>(utf8_text.size()));
    return static_cast<bool>(out);
}

struct Block {
    std::string tag;   // "[object]"
    std::string id;    // its id ("" none)
    std::string file;  // the .sco / .sli it places ("" none)
    int line = 0;      // 1-based line of the tag
    int offset = 0;    // byte offset of the tag line
};

struct State {
    bool open = false;
    bool first_frame = true;
    std::filesystem::path path;
    std::optional<std::filesystem::path> write_root;
    Enc enc = Enc::Utf8;
    std::string text;
    bool dirty = false;
    // jump requests (applied inside the text box's callback)
    int pending_cursor = -1, pending_sel_end = -1;
    bool want_focus = false;
    int cursor = 0; // the caret's byte offset (last frame)
    // search
    char query[128] = "";
    std::string last_query;
    std::vector<int> hits;
    int hit = -1;
    bool hits_dirty = true;
    // index
    std::vector<Block> blocks;
    bool blocks_dirty = true;
    double blocks_t = -10.0;
    char filter[96] = "";
    int goto_line = 1;
    std::string msg;
    bool msg_err = false;
    bool ask_close = false;
    float rect[4]{}; // window rect (ImGui coordinates), for map_text_editor_client_rect
    bool rect_ok = false;
};

std::unique_ptr<State> g_st;

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int line_offset(const std::string& t, int line) {
    if (line <= 1) return 0;
    int cur = 1;
    for (std::size_t i = 0; i < t.size(); ++i)
        if (t[i] == '\n' && ++cur == line) return static_cast<int>(i + 1);
    return static_cast<int>(t.size());
}

int line_of(const std::string& t, int off) {
    int n = 1;
    const int e = (std::min)(off, static_cast<int>(t.size()));
    for (int i = 0; i < e; ++i)
        if (t[static_cast<std::size_t>(i)] == '\n') ++n;
    return n;
}

void rebuild_blocks(State& st) {
    st.blocks.clear();
    std::vector<std::pair<int, std::string>> lines; // (offset, trimmed text)
    {
        std::size_t a = 0;
        while (a <= st.text.size()) {
            std::size_t b = st.text.find('\n', a);
            if (b == std::string::npos) b = st.text.size();
            lines.emplace_back(static_cast<int>(a), trim(st.text.substr(a, b - a)));
            if (b >= st.text.size()) break;
            a = b + 1;
        }
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& t = lines[i].second;
        if (t.size() < 3 || t.front() != '[' || t.back() != ']') continue;
        Block b;
        b.tag = t;
        b.line = static_cast<int>(i) + 1;
        b.offset = lines[i].first;
        const std::string lt = lower(t);
        // the block's fields (until the next tag / blank line)
        std::vector<std::string> f;
        for (std::size_t j = i + 1; j < lines.size() && f.size() < 6; ++j) {
            const std::string& v = lines[j].second;
            if (v.empty() || v.front() == '[') break;
            f.push_back(v);
        }
        int id_field = 0, file_field = 0;
        if (lt == "[object]" || lt == "[attachobj]" || lt == "[splineattachement]" || lt == "[splineattachment]" ||
            lt == "[spline]" || lt == "[spline_h]") {
            file_field = 2;
            id_field = 3;
        } else if (lt == "[splineattachement_repeater]" || lt == "[splineattachment_repeater]") {
            file_field = 4;
            id_field = 5;
        }
        if (file_field > 0 && file_field <= static_cast<int>(f.size())) {
            b.file = f[static_cast<std::size_t>(file_field - 1)];
            const auto slash = b.file.find_last_of("\\/");
            if (slash != std::string::npos) b.file = b.file.substr(slash + 1);
        }
        if (id_field > 0 && id_field <= static_cast<int>(f.size())) b.id = f[static_cast<std::size_t>(id_field - 1)];
        st.blocks.push_back(std::move(b));
    }
    st.blocks_dirty = false;
}

void rebuild_hits(State& st) {
    st.hits.clear();
    st.last_query = st.query;
    if (st.last_query.empty()) {
        st.hit = -1;
        st.hits_dirty = false;
        return;
    }
    const std::string q = lower(st.last_query);
    const std::string t = lower(st.text);
    for (std::size_t p = t.find(q); p != std::string::npos && st.hits.size() < 100000; p = t.find(q, p + 1))
        st.hits.push_back(static_cast<int>(p));
    if (st.hit >= static_cast<int>(st.hits.size())) st.hit = -1;
    st.hits_dirty = false;
}

void jump_to(State& st, int off, int len) {
    st.pending_cursor = (std::clamp)(off, 0, static_cast<int>(st.text.size()));
    st.pending_sel_end = (std::clamp)(off + len, 0, static_cast<int>(st.text.size()));
    st.want_focus = true;
}

void next_hit(State& st, int dir) {
    if (st.hits_dirty || st.last_query != st.query) rebuild_hits(st);
    if (st.hits.empty()) return;
    const int n = static_cast<int>(st.hits.size());
    if (st.hit < 0) {
        // the first match after the caret (or the last one before it)
        st.hit = 0;
        for (int i = 0; i < n; ++i)
            if (st.hits[static_cast<std::size_t>(i)] >= st.cursor) {
                st.hit = i;
                break;
            }
        if (dir < 0) st.hit = (st.hit - 1 + n) % n;
    } else {
        st.hit = (st.hit + dir + n) % n;
    }
    jump_to(st, st.hits[static_cast<std::size_t>(st.hit)], static_cast<int>(std::strlen(st.query)));
}

int text_callback(ImGuiInputTextCallbackData* d) {
    auto* st = static_cast<State*>(d->UserData);
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        st->text.resize(static_cast<std::size_t>(d->BufTextLen));
        d->Buf = st->text.data();
        return 0;
    }
    if (st->pending_cursor >= 0) {
        // the selection runs from its end back to its start, so the caret (and the scroll) lands on the start
        d->CursorPos = st->pending_cursor;
        d->SelectionStart = st->pending_sel_end;
        d->SelectionEnd = st->pending_cursor;
        st->pending_cursor = -1;
    }
    st->cursor = d->CursorPos;
    return 0;
}

bool do_save(State& st) {
    if (st.write_root && !path_is_under(st.path, *st.write_root)) {
        st.msg = tr_lit("Solo se puede guardar en la copia de edicion (*_actual), no en el mapa original.");
        st.msg_err = true;
        return false;
    }
    if (!save_file(st.path, st.text, st.enc)) {
        st.msg = tr_lit("No se pudo guardar.");
        st.msg_err = true;
        log::error("map text editor save failed " + st.path.string());
        return false;
    }
    st.dirty = false;
    st.msg = tr_lit("Archivo guardado.");
    st.msg_err = false;
    log::info("map text editor saved " + st.path.string());
    return true;
}

ImU32 tag_color(const std::string& lt) {
    if (lt == "[object]") return IM_COL32(120, 190, 255, 255);
    if (lt == "[spline]" || lt == "[spline_h]") return IM_COL32(150, 220, 130, 255);
    if (lt.rfind("[splineattach", 0) == 0) return IM_COL32(240, 180, 90, 255);
    if (lt == "[attachobj]") return IM_COL32(230, 140, 230, 255);
    return IM_COL32(170, 175, 185, 255);
}

} // namespace

void open_map_text_editor(HWND /*owner*/, const std::filesystem::path& path, int goto_line,
                          const std::filesystem::path* allowed_write_root) {
    if (path.empty() || !std::filesystem::exists(path)) return;
    const bool keep_edits = g_st && g_st->open && g_st->dirty && g_st->path == path;
    if (!keep_edits) {
        auto st = std::make_unique<State>();
        st->path = path;
        if (!load_file_for_edit(path, st->text, st->enc)) return;
        if (g_st) st->first_frame = false; // (stays where the user left it)
        g_st = std::move(st);
    }
    if (allowed_write_root && !allowed_write_root->empty()) g_st->write_root = *allowed_write_root;
    g_st->open = true;
    g_st->goto_line = (std::max)(goto_line, 1);
    jump_to(*g_st, line_offset(g_st->text, g_st->goto_line), 0);
    g_st->blocks_dirty = true;
    g_st->hits_dirty = true;
}

void draw_map_text_editor() {
    if (!g_st || !g_st->open) {
        if (g_st) g_st->rect_ok = false;
        return;
    }
    State& st = *g_st;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 sz((std::min)(1080.f, vp->WorkSize.x * 0.85f), (std::min)(700.f, vp->WorkSize.y * 0.85f));
    ImGui::SetNextWindowSize(sz, st.first_frame ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    if (st.first_frame)
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + (vp->WorkSize.x - sz.x) * 0.5f, vp->WorkPos.y + (vp->WorkSize.y - sz.y) * 0.5f));
    st.first_frame = false;
    const std::string fname = omsi::wide_to_utf8(st.path.filename().wstring());
    const std::string title = std::string(".map  ") + fname + (st.dirty ? "  *" : "") + "###map_text_editor";
    bool keep = true;
    if (!ImGui::Begin(title.c_str(), &keep, ImGuiWindowFlags_NoCollapse)) {
        st.rect_ok = false;
        ImGui::End();
        return;
    }
    {
        const ImVec2 p = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
        st.rect[0] = p.x;
        st.rect[1] = p.y;
        st.rect[2] = p.x + s.x;
        st.rect[3] = p.y + s.y;
        st.rect_ok = true;
    }
    if (!keep) {
        if (st.dirty) st.ask_close = true;
        else st.open = false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (focused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) do_save(st);
    const bool focus_find = focused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false);

    // ---- toolbar ----
    if (ImGui::Button(tr_lit("Guardar (Ctrl+S)"))) do_save(st);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Recargar"))) {
        if (load_file_for_edit(st.path, st.text, st.enc)) {
            st.dirty = false;
            st.blocks_dirty = st.hits_dirty = true;
            st.msg = tr_lit("Recargado del disco.");
            st.msg_err = false;
        }
    }
    ImGui::SameLine(0.f, 18.f);
    if (focus_find) ImGui::SetKeyboardFocusHere(0);
    ImGui::SetNextItemWidth(220.f);
    const bool enter = ImGui::InputTextWithHint("##mte_find", tr_lit("Buscar (Ctrl+F)..."), st.query, sizeof(st.query),
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    if (st.last_query != st.query) {
        st.hits_dirty = true;
        st.hit = -1;
    }
    if (enter) next_hit(st, io.KeyShift ? -1 : 1);
    ImGui::SameLine();
    if (ImGui::ArrowButton("##mte_prev", ImGuiDir_Up)) next_hit(st, -1);
    ImGui::SameLine();
    if (ImGui::ArrowButton("##mte_next", ImGuiDir_Down)) next_hit(st, 1);
    if (st.hits_dirty && st.query[0]) rebuild_hits(st);
    if (st.query[0]) {
        ImGui::SameLine();
        if (st.hits.empty()) ImGui::TextDisabled("%s", tr_lit("sin resultados"));
        else ImGui::TextDisabled("%d / %d", st.hit + 1, static_cast<int>(st.hits.size()));
    }
    ImGui::SameLine(0.f, 18.f);
    ImGui::TextUnformatted(tr_lit("Linea"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(80.f);
    if (ImGui::InputInt("##mte_line", &st.goto_line, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue))
        jump_to(st, line_offset(st.text, (std::max)(1, st.goto_line)), 0);
    ImGui::SameLine();
    if (ImGui::Button(tr_lit("Ir"))) jump_to(st, line_offset(st.text, (std::max)(1, st.goto_line)), 0);
    {
        // caret line and encoding, right aligned
        static const char* kEnc[] = {"UTF-8", "UTF-16LE", "ANSI"};
        char info[96];
        std::snprintf(info, sizeof(info), "%s %d  \xC2\xB7  %s", tr_lit("Linea"), line_of(st.text, st.cursor),
                      kEnc[static_cast<int>(st.enc)]);
        const float w = ImGui::CalcTextSize(info).x;
        ImGui::SameLine((std::max)(ImGui::GetCursorPosX() + 10.f, ImGui::GetWindowContentRegionMax().x - w));
        ImGui::TextDisabled("%s", info);
    }
    if (!st.msg.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, st.msg_err ? IM_COL32(255, 120, 110, 255) : IM_COL32(140, 220, 150, 255));
        ImGui::TextUnformatted(st.msg.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Separator();

    // ---- index of the blocks (left) ----
    if (st.blocks_dirty && ImGui::GetTime() - st.blocks_t > 0.5) {
        rebuild_blocks(st);
        st.blocks_t = ImGui::GetTime();
    }
    if (ImGui::BeginChild("##mte_index", ImVec2(310.f, 0.f), ImGuiChildFlags_Borders)) {
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##mte_filter", tr_lit("Filtrar bloques (tag, id, archivo)..."), st.filter, sizeof(st.filter));
        const std::string flt = lower(st.filter);
        std::vector<int> rows;
        rows.reserve(st.blocks.size());
        for (int i = 0; i < static_cast<int>(st.blocks.size()); ++i) {
            const Block& b = st.blocks[static_cast<std::size_t>(i)];
            if (!flt.empty() && lower(b.tag + " " + b.id + " " + b.file).find(flt) == std::string::npos) continue;
            rows.push_back(i);
        }
        ImGui::TextDisabled("%d %s", static_cast<int>(rows.size()), tr_lit("bloques"));
        const int cur_line = line_of(st.text, st.cursor);
        if (ImGui::BeginChild("##mte_index_list", ImVec2(0.f, 0.f))) {
            ImGuiListClipper clip;
            clip.Begin(static_cast<int>(rows.size()));
            while (clip.Step()) {
                for (int r = clip.DisplayStart; r < clip.DisplayEnd; ++r) {
                    const int bi = rows[static_cast<std::size_t>(r)];
                    const Block& b = st.blocks[static_cast<std::size_t>(bi)];
                    const int next_line =
                        bi + 1 < static_cast<int>(st.blocks.size()) ? st.blocks[static_cast<std::size_t>(bi + 1)].line : (1 << 30);
                    const bool here = cur_line >= b.line && cur_line < next_line;
                    ImGui::PushID(bi);
                    ImGui::PushStyleColor(ImGuiCol_Text, tag_color(lower(b.tag)));
                    ImGui::TextUnformatted(b.tag.c_str());
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    const std::string lab = b.id + "  " + b.file + "##blk";
                    if (ImGui::Selectable(lab.c_str(), here)) jump_to(st, b.offset, static_cast<int>(b.tag.size()));
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s  L%d", b.tag.c_str(), b.line);
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- the text (right) ----
    if (st.want_focus) {
        ImGui::SetKeyboardFocusHere(0);
        st.want_focus = false;
    }
    const ImGuiInputTextFlags fl =
        ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackAlways;
    if (ImGui::InputTextMultiline("##mte_text", st.text.data(), st.text.capacity() + 1, ImVec2(-FLT_MIN, -FLT_MIN), fl,
                                  text_callback, &st)) {
        st.dirty = true;
        st.blocks_dirty = st.hits_dirty = true;
    }
    ImGui::End();

    // ---- unsaved changes on close ----
    if (st.ask_close) {
        ImGui::OpenPopup("##mte_close");
        st.ask_close = false;
    }
    if (ImGui::BeginPopupModal("##mte_close", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextUnformatted(tr_lit("Hay cambios sin guardar. Cerrar sin guardar?"));
        if (ImGui::Button(tr_lit("Guardar y cerrar"))) {
            if (do_save(st)) st.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cerrar sin guardar"))) {
            st.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Cancelar"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

bool map_text_editor_client_rect(float& l, float& t, float& r, float& b) {
    if (!g_st || !g_st->open || !g_st->rect_ok) return false;
    l = g_st->rect[0];
    t = g_st->rect[1];
    r = g_st->rect[2];
    b = g_st->rect[3];
    return true;
}

void pump_map_text_editor() {} // (drawn in the ImGui frame: draw_map_text_editor)

bool map_text_editor_is_open() { return g_st && g_st->open; }

} // namespace omsi::ui
