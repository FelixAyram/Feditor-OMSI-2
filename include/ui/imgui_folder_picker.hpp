#pragma once

// "Where to save" folder picker drawn with ImGui inside the editor.
// (Explorer's own folder dialog never finished opening in the editor's process - created hidden, its Show()
//  never returned and the editor froze on every "where to save" - so the editor picks folders itself, as it
//  already does for the catalog.)
//
// request() opens it; draw() every frame inside the ImGui frame; the callback runs when a folder is chosen.
#include "imgui.h"
#include "omsi/path_utf8.hpp"
#include "omsi/utf8_win32.hpp"
#include "ui/i18n.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace omsi::ui {

struct FolderPicker {
    struct Place {
        std::string label;
        std::filesystem::path dir;
    };

    bool want_open = false;
    bool open = false;
    std::string title;
    std::filesystem::path cur;
    std::vector<std::filesystem::path> dirs;
    std::vector<std::filesystem::path> files; // file mode: the files of `exts` in the folder
    std::vector<std::wstring> exts;           // lower case with the dot (".o3d"); empty = folder mode
    std::vector<Place> places;
    bool dirty = true;
    char path_buf[1024] = "";
    char new_name[128] = "";
    std::string err;
    std::filesystem::path picked_file;
    std::function<void(const std::filesystem::path&)> on_pick;
    std::function<void()> on_cancel;

    // start: the folder it opens in (its nearest existing parent when it is missing)
    void request(std::string window_title, const std::filesystem::path& start, std::vector<Place> quick,
                 std::function<void(const std::filesystem::path&)> picked, std::function<void()> cancelled = {}) {
        title = std::move(window_title);
        places = std::move(quick);
        on_pick = std::move(picked);
        on_cancel = std::move(cancelled);
        exts.clear();
        go(start);
        new_name[0] = '\0';
        err.clear();
        want_open = true;
    }

    // open a file instead (Explorer's open dialog froze the editor the same way): a click on a file picks it
    void request_file(std::string window_title, const std::filesystem::path& start, std::vector<Place> quick,
                      std::vector<std::wstring> extensions, std::function<void(const std::filesystem::path&)> picked,
                      std::function<void()> cancelled = {}) {
        request(std::move(window_title), start, std::move(quick), std::move(picked), std::move(cancelled));
        exts = std::move(extensions);
        dirty = true;
    }

    void go(std::filesystem::path p) {
        std::error_code ec;
        while (!p.empty() && !std::filesystem::is_directory(p, ec)) {
            const auto parent = p.parent_path();
            if (parent == p) break;
            p = parent;
        }
        if (p.empty() || !std::filesystem::is_directory(p, ec)) p = std::filesystem::current_path(ec);
        cur = p.lexically_normal();
        dirty = true;
        std::snprintf(path_buf, sizeof(path_buf), "%s", omsi::path_utf8(cur).c_str());
    }

    void refresh() {
        dirty = false;
        dirs.clear();
        files.clear();
        std::error_code ec;
        for (std::filesystem::directory_iterator it(cur, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_directory(ec2)) {
                if (exts.empty() || !it->is_regular_file(ec2)) continue;
                std::wstring e = it->path().extension().wstring();
                for (auto& c : e) c = static_cast<wchar_t>(std::towlower(c));
                if (std::find(exts.begin(), exts.end(), e) != exts.end() && files.size() < 20000) files.push_back(it->path());
                continue;
            }
            const DWORD attr = GetFileAttributesW(it->path().c_str());
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
            dirs.push_back(it->path());
            if (dirs.size() >= 20000) break;
        }
        const auto by_name = [](const std::filesystem::path& a, const std::filesystem::path& b) {
            const auto x = a.filename().wstring(), y = b.filename().wstring();
            return std::lexicographical_compare(x.begin(), x.end(), y.begin(), y.end(), [](wchar_t c1, wchar_t c2) {
                return std::towlower(c1) < std::towlower(c2);
            });
        };
        std::sort(dirs.begin(), dirs.end(), by_name);
        std::sort(files.begin(), files.end(), by_name);
    }

    void close() {
        open = false;
        want_open = false;
        ImGui::CloseCurrentPopup();
    }

    void draw() {
        namespace i18n = omsi::ui::i18n;
        const std::string id = title + "###f4_folder_picker";
        if (want_open) {
            ImGui::OpenPopup(id.c_str());
            want_open = false;
            open = true;
        }
        if (!open) return;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                                ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(720.f, 540.f), ImGuiCond_Appearing);
        bool keep = true;
        if (!ImGui::BeginPopupModal(id.c_str(), &keep, ImGuiWindowFlags_NoSavedSettings)) {
            // closed from outside (its x): a cancel
            open = false;
            if (on_cancel) {
                auto cb = on_cancel;
                cb();
            }
            return;
        }
        if (dirty) refresh();
        std::function<void()> after; // the callback runs after EndPopup

        // path line: typed path + Enter (or "Ir") goes there
        ImGui::SetNextItemWidth(-60.f);
        const bool typed = ImGui::InputText("##fp_path", path_buf, sizeof(path_buf), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button(i18n::tr_lit("Ir")) || typed) go(std::filesystem::path(omsi::utf8_to_wide(path_buf)));

        // up, quick places, drives
        const auto parent = cur.parent_path();
        ImGui::BeginDisabled(parent.empty() || parent == cur);
        if (ImGui::Button(i18n::tr_lit("Carpeta de arriba"))) go(parent);
        ImGui::EndDisabled();
        for (const auto& pl : places) {
            std::error_code ec;
            if (pl.dir.empty() || !std::filesystem::is_directory(pl.dir, ec)) continue;
            ImGui::SameLine();
            if (ImGui::Button(pl.label.c_str())) go(pl.dir);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", omsi::path_utf8(pl.dir).c_str());
        }
        {
            const DWORD drives = GetLogicalDrives();
            for (int d = 0; d < 26; ++d) {
                if (!(drives & (1u << d))) continue;
                const char label[4] = {static_cast<char>('A' + d), ':', '\0', '\0'};
                const UINT type = GetDriveTypeA((std::string(label) + "\\").c_str());
                if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN || type == DRIVE_CDROM) continue;
                ImGui::SameLine();
                if (ImGui::SmallButton(label)) go(std::filesystem::path(std::wstring(1, static_cast<wchar_t>(L'A' + d)) + L":\\"));
            }
        }

        // the subfolders: a click goes in
        const float foot = ImGui::GetFrameHeightWithSpacing() * 3.f + ImGui::GetStyle().ItemSpacing.y * 2.f;
        if (ImGui::BeginChild("##fp_list", ImVec2(0.f, -foot), ImGuiChildFlags_Borders)) {
            if (dirs.empty() && files.empty()) ImGui::TextDisabled("%s", i18n::tr_lit("(sin subcarpetas)"));
            std::filesystem::path enter;
            ImGuiListClipper clip;
            const int nd = static_cast<int>(dirs.size());
            clip.Begin(nd + static_cast<int>(files.size()));
            while (clip.Step())
                for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                    ImGui::PushID(i);
                    if (i < nd) {
                        const std::string name = omsi::path_utf8(dirs[static_cast<std::size_t>(i)].filename());
                        if (ImGui::Selectable(("[ ] " + name).c_str())) enter = dirs[static_cast<std::size_t>(i)];
                    } else {
                        const auto& fp = files[static_cast<std::size_t>(i - nd)];
                        if (ImGui::Selectable(omsi::path_utf8(fp.filename()).c_str())) picked_file = fp;
                    }
                    ImGui::PopID();
                }
            if (!enter.empty()) go(enter);
        }
        ImGui::EndChild();
        if (!picked_file.empty()) {
            const auto f = picked_file;
            picked_file.clear();
            auto cb = on_pick;
            after = [cb, f]() {
                if (cb) cb(f);
            };
            close();
        }
        if (!exts.empty()) {
            // file mode: no new folder / "save here", only the way out
            ImGui::TextDisabled("%s", i18n::tr_lit("Clic en un archivo para abrirlo"));
            if (ImGui::Button(i18n::tr_lit("Cancelar"), ImVec2(120.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                !keep) {
                auto cb = on_cancel;
                after = [cb]() {
                    if (cb) cb();
                };
                close();
            }
            ImGui::EndPopup();
            if (after) after();
            return;
        }

        // new folder inside the current one
        ImGui::SetNextItemWidth(260.f);
        const bool mk_enter = ImGui::InputTextWithHint("##fp_new", i18n::tr_lit("Nombre de la carpeta nueva"), new_name,
                                                       sizeof(new_name), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((ImGui::Button(i18n::tr_lit("Crear carpeta")) || mk_enter) && new_name[0]) {
            std::string nm = new_name;
            for (char& c : nm)
                if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                    c = '_';
            const auto nd = cur / std::filesystem::path(omsi::utf8_to_wide(nm));
            std::error_code ec;
            std::filesystem::create_directories(nd, ec);
            if (ec) {
                err = std::string(i18n::tr_lit("No se pudo crear la carpeta: ")) + ec.message();
            } else {
                err.clear();
                new_name[0] = '\0';
                go(nd);
            }
        }
        if (!err.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "%s", err.c_str());
        }

        // where it goes + choose / cancel
        ImGui::TextDisabled(i18n::tr_lit("Se guarda en: %s"), omsi::path_utf8(cur).c_str());
        if (ImGui::Button(i18n::tr_lit("Guardar aquí"), ImVec2(160.f, 0.f))) {
            const auto dir = cur;
            auto cb = on_pick;
            after = [cb, dir]() {
                if (cb) cb(dir);
            };
            close();
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n::tr_lit("Cancelar"), ImVec2(120.f, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape) || !keep) {
            auto cb = on_cancel;
            after = [cb]() {
                if (cb) cb();
            };
            close();
        }
        ImGui::EndPopup();
        if (after) after();
    }
};

} // namespace omsi::ui
