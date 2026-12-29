// "Ayuda" menu -> "Mandar registros de errores…": one text file with what is needed to look into a problem, on the
// clipboard as a file, and the page where it is sent. Nothing goes out by itself, and there is no key in here to do it with.
#include "omsi/editor_version.hpp"
#include "omsi/logger.hpp"
#include "ui/i18n.hpp"
#include "ui/map_editor_imgui_panel.hpp"
#include "ui/map_hub.hpp"
#include "ui/perf_panel.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace omsi::ui::map_hub {

namespace fs = std::filesystem;
using i18n::tr_lit;

namespace {

bool g_open = false, g_after_crash = false;
std::string g_said;

std::string utf8(const std::wstring& w) {
    std::string s(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}
fs::path exe_folder() {
    wchar_t p[1024]{};
    GetModuleFileNameW(nullptr, p, 1023);
    return fs::path(p).parent_path();
}
// the last n bytes of a file
std::string tail(const fs::path& f, std::streamoff n) {
    std::ifstream in(f, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto size = static_cast<std::streamoff>(in.tellg());
    in.seekg((std::max)(std::streamoff{0}, size - n));
    std::string s(static_cast<std::size_t>((std::min)(size, n)), '\0');
    in.read(s.data(), static_cast<std::streamsize>(s.size()));
    s.resize(static_cast<std::size_t>(in.gcount()));
    return s;
}
char low(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
std::string lower(std::string s) {
    for (char& c : s) c = low(c);
    return s;
}
void put_out(std::string& s, const std::string& what, const char* instead) {
    if (what.size() < 3) return;
    const std::string l = lower(s), w = lower(what);
    std::string o;
    std::size_t at = 0;
    for (std::size_t i; (i = l.find(w, at)) != std::string::npos; at = i + w.size()) o.append(s, at, i - at).append(instead);
    s = o.append(s, at, std::string::npos);
}

// Discord and GitHub are public: the Windows user, the PC's name, mail addresses and keys come out.
std::string clean(std::string s) {
    wchar_t n[256]{};
    DWORD k = 256;
    if (GetUserNameW(n, &k)) {
        put_out(s, utf8(n), "<usuario>");
        char a[256]{};
        DWORD ka = 256;
        if (GetUserNameA(a, &ka)) put_out(s, a, "<usuario>");
    }
    k = 256;
    if (GetComputerNameW(n, &k)) put_out(s, utf8(n), "<pc>");
    for (const char* users : {":\\users\\", ":/users/", ":\\\\users\\\\"}) { // (whatever the folder is called)
        const std::string u = users, l = lower(s);
        std::string o;
        std::size_t at = 0;
        for (std::size_t i; (i = l.find(u, at)) != std::string::npos;) {
            const std::size_t b = i + u.size(), e = (std::min)(s.find_first_of("\\/\"\r\n", b), s.size());
            o.append(s, at, b - at).append("<usuario>");
            at = e;
        }
        s = o.append(s, at, std::string::npos);
    }
    for (const char* key : {"key", "token", "session", "secret", "password", "signature", "authorization"}) {
        const std::string w = key, l = lower(s);
        std::string o;
        std::size_t at = 0, from = 0;
        for (std::size_t i; (i = l.find(w, from)) != std::string::npos;) {
            std::size_t b = i + w.size();
            from = b;
            if (b < s.size() && s[b] == '"') ++b;
            if (b >= s.size() || (s[b] != '=' && s[b] != ':')) continue;
            ++b;
            while (b < s.size() && (s[b] == ' ' || s[b] == '"')) ++b;
            if (l.compare(b, 7, "bearer ") == 0) b += 7;
            const std::size_t e = (std::min)(s.find_first_of("& \"'\r\n,;", b), s.size());
            if (e - b < 6) continue;
            o.append(s, at, b - at).append("<quitado>");
            at = from = e;
        }
        s = o.append(s, at, std::string::npos);
    }
    std::string o;
    const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+'; };
    std::size_t at = 0;
    for (std::size_t i; (i = s.find('@', at)) != std::string::npos;) {
        std::size_t b = i, e = i + 1;
        while (b > at && word(s[b - 1])) --b;
        while (e < s.size() && word(s[e])) ++e;
        const bool mail = b < i && e > i + 3 && std::isalpha(static_cast<unsigned char>(s[i + 1])) && s.substr(i, e - i).find('.') != std::string::npos;
        o.append(s, at, (mail ? b : e) - at);
        if (mail) o += "<correo>";
        at = e;
    }
    return o.append(s, at, std::string::npos);
}

std::string facts() {
    using Rtl = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    if (const HMODULE m = GetModuleHandleW(L"ntdll.dll"))
        if (const auto f = reinterpret_cast<Rtl>(reinterpret_cast<void*>(GetProcAddress(m, "RtlGetVersion")))) f(&v);
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    GlobalMemoryStatusEx(&mem);
    const auto card = graphics_card::info();
    std::error_code ec;
    const auto root = omsi_root_for_merge();
    const auto room = fs::space(root.empty() ? exe_folder() : root, ec);
    char b[700];
    std::snprintf(b, sizeof(b), "Feditor %s\r\nWindows %lu.%lu.%lu\r\nGPU %s, %llu MB\r\nRAM %llu MB\r\nFree disk (OMSI) %.1f GB\r\n", kEditorVersion, v.dwMajorVersion, v.dwMinorVersion,
                  v.dwBuildNumber, card.name.c_str(), static_cast<unsigned long long>(card.own_mb), static_cast<unsigned long long>(mem.ullTotalPhys >> 20),
                  ec ? 0.0 : static_cast<double>(room.available) / 1073741824.0);
    return std::string(b) + "Map " + (live_map_dir().empty() ? std::string("-") : utf8(live_map_dir().filename().wstring())) + "\r\n";
}

fs::path make_file() {
    const auto log = omsi::log::log_path();
    const auto to = (log.empty() ? exe_folder() : log.parent_path()) / L"feditor_registro.txt";
    std::string s = facts() + "\r\n===== crash_report.txt =====\r\n" + tail(exe_folder() / L"crash_report.txt", 200000) + "\r\n===== logfile.log =====\r\n" + tail(log, 3000000);
    s = clean(std::move(s));
    std::ofstream f(to, std::ios::binary | std::ios::trunc);
    f.write(s.data(), static_cast<std::streamsize>(s.size()));
    f.close();
    return f ? to : fs::path{};
}

bool copy_file_to_clipboard(const fs::path& f) {
    const std::wstring p = fs::absolute(f).wstring();
    const std::size_t bytes = sizeof(DROPFILES) + (p.size() + 2) * sizeof(wchar_t);
    const HGLOBAL h = GlobalAlloc(GHND, bytes);
    if (!h) return false;
    if (auto* d = static_cast<DROPFILES*>(GlobalLock(h))) {
        d->pFiles = sizeof(DROPFILES);
        d->fWide = TRUE;
        std::memcpy(reinterpret_cast<char*>(d) + sizeof(DROPFILES), p.data(), p.size() * sizeof(wchar_t));
        GlobalUnlock(h);
    }
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        const bool ok = SetClipboardData(CF_HDROP, h) != nullptr;
        CloseClipboard();
        if (ok) return true;
    }
    GlobalFree(h);
    return false;
}

std::wstring url(const std::string& s) {
    std::wstring o;
    for (const unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') o += static_cast<wchar_t>(c);
        else {
            wchar_t b[8];
            swprintf(b, 8, L"%%%02X", c);
            o += b;
        }
    }
    return o;
}

void send(const std::wstring& page) {
    const auto f = make_file();
    if (f.empty() || !copy_file_to_clipboard(f)) {
        g_said = tr_lit("No se pudo preparar el registro");
        return;
    }
    g_said = tr_lit("Archivo copiado: pegalo con Ctrl+V");
    ShellExecuteW(nullptr, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// Did the run before this one end in a crash? Every start leaves a line in crash_report.txt; what is between the last two is its own.
bool crashed_before() {
    const std::string s = tail(exe_folder() / L"crash_report.txt", 200000), mark = "crash_report: hooks installed";
    const auto last = s.rfind(mark);
    if (last == std::string::npos || last == 0) return false;
    const auto was = s.rfind(mark, last - 1);
    if (was == std::string::npos) return false;
    return s.find_first_not_of(" \r\n", was + mark.size()) < last;
}

} // namespace

void open_send_log_window() {
    g_open = true;
    g_after_crash = false;
    g_said.clear();
}

void draw_send_log_window() {
    static bool s_looked = false;
    if (!s_looked) {
        s_looked = true;
        if (crashed_before()) g_open = g_after_crash = true;
    }
    if (!g_open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin((std::string(tr_lit("Mandar registros de errores")) + "###feditor_send_log").c_str(), &g_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(480.f);
        if (g_after_crash) {
            ImGui::TextUnformatted(tr_lit("Feditor se cerró de golpe la última vez. ¿Mandás el registro para poder arreglarlo?"));
            ImGui::Spacing();
        }
        ImGui::TextUnformatted(tr_lit("Al tocar un botón se copia el archivo y se abre la página: pegalo en el mensaje con Ctrl+V (o arrastralo) y envialo."));
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::rgb(theme::muted));
        ImGui::TextUnformatted(tr_lit("Lleva el registro, el informe del error, la versión de Feditor y de Windows, la placa de video y el nombre del mapa. Se quitan tu usuario de Windows, los correos y las claves. Nada se manda solo; Discord y GitHub son públicos."));
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        const std::string what = std::string(tr_lit("Escribí acá qué estabas haciendo:")) + "\n\n\n";
        const std::string title = std::string("Feditor ") + kEditorVersion + ": ";
        if (ImGui::Button("Discord")) send(L"https://discord.gg/9TWQfXzUXG");
        ImGui::SameLine();
        if (ImGui::Button("GitHub")) send(L"https://github.com/FelixAyram/Feditor-OMSI-2/issues/new?title=" + url(title) + L"&body=" + url(what + clean(facts())));
        ImGui::SameLine();
        if (ImGui::Button("Gmail")) send(L"https://mail.google.com/mail/?view=cm&fs=1&to=felixayram33@gmail.com&su=" + url(title) + L"&body=" + url(what));
        ImGui::SameLine();
        if (ImGui::Button(tr_lit("Ver el archivo"))) {
            const auto f = make_file();
            if (f.empty()) g_said = tr_lit("No se pudo preparar el registro");
            else ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + fs::absolute(f).wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        }
        if (!g_said.empty()) ImGui::TextColored(theme::rgb(theme::accent), "%s", g_said.c_str());
    }
    ImGui::End();
}

} // namespace omsi::ui::map_hub
