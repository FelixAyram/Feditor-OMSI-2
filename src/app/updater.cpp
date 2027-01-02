#include "ui/win32_dark.hpp"
#include "omsi/updater.hpp"
#include "ui/i18n.hpp"
#include "ui/loading_screen.hpp"

#include "omsi/editor_version.hpp"
#include "omsi/logger.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace omsi::updater {
namespace {

std::mutex g_mu;
Status g_status;
std::string g_notes_raw;            // the whole release text; Status::notes is the part in the user's language
int g_notes_lang = -1;
bool g_news = false;
std::string g_zip_url;
std::filesystem::path g_zip_path;
std::atomic<bool> g_started{false};
std::atomic<bool> g_dismissed{false};
std::atomic<unsigned long long> g_asked_at{0}; // when GitHub last answered (0: not yet)
int g_alone = -1;                            // the user's "download by itself" (-1: not read yet)

void set_state(State s, const std::string& err = {}) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_status.state = s;
    if (!err.empty()) g_status.error = err;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// GET over HTTPS (redirects followed). body_out or file_out; progress 0..1 when the length is known.
bool http_get(const std::string& url, std::string* body_out, const std::filesystem::path* file_out) {
    const std::wstring wurl = widen(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{}, path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2047;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return false;
    // (a generic agent: GitHub's API refuses requests without one; nothing about the user is sent)
    HINTERNET ses = WinHttpOpen(L"Feditor-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    bool ok = false;
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                        : nullptr;
    if (req) {
        const wchar_t* hdr = L"Accept: application/vnd.github+json, application/octet-stream\r\n";
        if (WinHttpSendRequest(req, hdr, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            DWORD code = 0, sz = sizeof(code);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &code, &sz, WINHTTP_NO_HEADER_INDEX);
            DWORD total = 0;
            sz = sizeof(total);
            WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &total, &sz, WINHTTP_NO_HEADER_INDEX);
            if (code == 200) {
                std::ofstream f;
                if (file_out) f.open(*file_out, std::ios::binary | std::ios::trunc);
                std::vector<char> buf(1 << 16);
                std::uint64_t got = 0;
                ok = !file_out || static_cast<bool>(f);
                for (;;) {
                    DWORD avail = 0, read = 0;
                    if (!WinHttpQueryDataAvailable(req, &avail)) {
                        ok = false;
                        break;
                    }
                    if (avail == 0) break;
                    if (avail > buf.size()) buf.resize(avail);
                    if (!WinHttpReadData(req, buf.data(), avail, &read)) {
                        ok = false;
                        break;
                    }
                    if (body_out) body_out->append(buf.data(), read);
                    if (file_out) f.write(buf.data(), read);
                    if (file_out && !f) { // (the disk is full: half a package was taken for a whole one)
                        ok = false;
                        break;
                    }
                    got += read;
                    if (total > 0) {
                        std::lock_guard<std::mutex> lk(g_mu);
                        g_status.progress = static_cast<float>(static_cast<double>(got) / total);
                    }
                }
                if (total > 0 && got != total) ok = false; // (cut short)
                if (file_out) {
                    f.close();
                    if (!f) ok = false;
                }
            }
        }
        WinHttpCloseHandle(req);
    }
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

// The latest release's tag without GitHub's API (60 requests / hour per IP when not signed in: a shared IP
// - CGNAT, a school, a cyber - runs out): github.com/<repo>/releases/latest answers with a redirect to
// .../releases/tag/<tag>; the redirect is not followed, its Location read.
std::string latest_tag_from_web() {
    HINTERNET ses = WinHttpOpen(L"Feditor-updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return {};
    std::string tag;
    HINTERNET con = WinHttpConnect(ses, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    const std::wstring path = L"/" + widen(kRepo) + L"/releases/latest";
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                        : nullptr;
    if (req) {
        DWORD no_redirect = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &no_redirect, sizeof(no_redirect));
        if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr)) {
            wchar_t loc[2048]{};
            DWORD sz = sizeof(loc);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &sz,
                                    WINHTTP_NO_HEADER_INDEX)) {
                const std::wstring l(loc);
                const auto at = l.rfind(L"/tag/");
                if (at != std::wstring::npos)
                    for (const wchar_t ch : l.substr(at + 5))
                        if (ch < 128 && ch > 32 && ch != L'/' && ch != L'?' && ch != L'#') tag += static_cast<char>(ch);
                        else break;
            }
        }
        WinHttpCloseHandle(req);
    }
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return tag;
}

// the string value of "key": "..." after position `from` (JSON escapes \" \\ \n handled)
std::string json_str(const std::string& j, const std::string& key, std::size_t from = 0, std::size_t* at = nullptr) {
    const std::string k = "\"" + key + "\"";
    std::size_t p = j.find(k, from);
    if (p == std::string::npos) return {};
    p = j.find(':', p + k.size());
    if (p == std::string::npos) return {};
    p = j.find('"', p);
    if (p == std::string::npos) return {};
    std::string out;
    for (std::size_t i = p + 1; i < j.size(); ++i) {
        const char ch = j[i];
        if (ch == '\\' && i + 1 < j.size()) {
            const char e = j[++i];
            out += e == 'n' ? '\n' : e == 'r' ? '\r' : e == 't' ? '\t' : e;
            continue;
        }
        if (ch == '"') {
            if (at) *at = i;
            break;
        }
        out += ch;
    }
    return out;
}

std::vector<int> version_parts(std::string v) {
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
    std::vector<int> out;
    int cur = -1;
    for (const char ch : v) {
        if (ch >= '0' && ch <= '9') {
            cur = (cur < 0 ? 0 : cur) * 10 + (ch - '0');
        } else if (ch == '.') {
            out.push_back(cur < 0 ? 0 : cur);
            cur = -1;
        } else {
            break;
        }
    }
    if (cur >= 0) out.push_back(cur);
    return out;
}

bool newer(const std::string& a, const std::string& b) { // a > b
    const auto x = version_parts(a), y = version_parts(b);
    for (std::size_t i = 0; i < (std::max)(x.size(), y.size()); ++i) {
        const int u = i < x.size() ? x[i] : 0, w = i < y.size() ? y[i] : 0;
        if (u != w) return u > w;
    }
    return false;
}

std::filesystem::path exe_path() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

// The version this build compares with. Testing the update path: FEDITOR_UPDATE_TEST_VERSION pretends an older
// build, only while update_test.flag sits beside the .exe (the installer deletes it, so the restarted editor
// is the real version and does not update again).
std::string local_version() {
    if (const char* e = std::getenv("FEDITOR_UPDATE_TEST_VERSION"); e && *e) {
        std::error_code ec;
        if (std::filesystem::exists(exe_path().parent_path() / L"update_test.flag", ec)) return e;
    }
    return kEditorVersion;
}

// The release text has one "## <language>" part per language: the user's, else English, else all of it. Bold marks and
// images go; cut at the end of a line where it can be, never inside a letter.
std::string notes_for(const std::string& all, omsi::ui::i18n::Lang lang) {
    const auto part = [&](const char* name) -> std::string {
        const std::string h = std::string("## ") + name;
        std::size_t p = all.rfind(h, 0) == 0 ? 0 : all.find("\n" + h);
        if (p == std::string::npos) return {};
        p = all.find('\n', p + 1);
        if (p == std::string::npos) return {};
        std::size_t e = all.find("\n## ", p);
        return all.substr(p + 1, e == std::string::npos ? e : e - p - 1);
    };
    std::string t = part(omsi::ui::i18n::lang_name(static_cast<int>(lang)));
    if (t.empty()) t = part("English");
    if (t.empty()) t = all;
    std::string out;
    for (std::size_t i = 0; i < t.size();) {
        std::size_t e = t.find('\n', i);
        if (e == std::string::npos) e = t.size();
        std::string l = t.substr(i, e - i);
        i = e + 1;
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.rfind("![", 0) == 0 || l.rfind("<", 0) == 0) continue;
        for (std::size_t b; (b = l.find("**")) != std::string::npos;) l.erase(b, 2);
        if (l.empty() && (out.empty() || out.back() != '\n')) continue;
        out += l + "\n";
    }
    while (!out.empty() && out.back() == '\n') out.pop_back();
    constexpr std::size_t kMax = 600;
    if (out.size() <= kMax) return out;
    std::size_t cut = out.rfind('\n', kMax);
    if (cut == std::string::npos || cut < kMax / 2) {
        cut = kMax;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
    }
    return out.substr(0, cut) + "\n...";
}

// Is this the first run of a new version over an older one? The first version with this file has no older one to read:
// settings beside the .exe say that the editor was used before.
void look_for_news() {
    std::error_code ec;
    const auto dir = exe_path().parent_path();
    std::string had;
    if (std::ifstream f(dir / L"feditor_version.txt"); f) std::getline(f, had);
    while (!had.empty() && (had.back() == '\r' || had.back() == ' ')) had.pop_back();
    if (had == kEditorVersion) return;
    const bool used = !had.empty() ? newer(kEditorVersion, had) : std::filesystem::exists(dir / L"omsi_f4_editor.cfg", ec);
    if (used && !newer(kNewsVersion, kEditorVersion) && (had.empty() || newer(kNewsVersion, had))) { // (a later update tells it too)
        g_news = true; // (written down when it is shown)
        return;
    }
    std::ofstream(dir / L"feditor_version.txt", std::ios::trunc) << kEditorVersion << "\n";
}

// How many people use Feditor: a small text of the project's "contador" release is downloaded once per Windows user, ever,
// and GitHub shows how many times it was. Nothing about the person, the PC or the maps is sent, and no id is made.
// FEDITOR_NO_COUNT=1 turns it off.
void count_me_once() {
    if (const char* e = std::getenv("FEDITOR_NO_COUNT"); e && *e && *e != '0') return;
    wchar_t base[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    const auto dir = std::filesystem::path(base) / L"Feditor"; // (not beside the .exe: a second copy is the same person)
    const auto mark = dir / L"contado.txt";
    std::error_code ec;
    if (std::filesystem::exists(mark, ec)) return;
    std::filesystem::create_directories(dir, ec);
    { // (written first: with no way to remember it, it would count again at every start)
        std::ofstream f(mark, std::ios::trunc);
        if (!(f << "Feditor already counted this user once (see README, User counter).\n")) return;
    }
    std::thread([mark] {
        std::string body;
        if (http_get(std::string("https://github.com/") + kRepo + "/releases/download/contador/usuarios.txt", &body, nullptr)) {
            log::info("updater: counted once as a user (README, User counter)");
            return;
        }
        std::error_code e2;
        std::filesystem::remove(mark, e2); // (no internet: another day)
    }).detach();
}

} // namespace

bool news_pending() { return g_news; }

void news_seen() {
    if (!g_news) return;
    g_news = false;
    std::ofstream(exe_path().parent_path() / L"feditor_version.txt", std::ios::trunc) << kEditorVersion << "\n";
}

bool map_thanks_pending() {
    std::string had;
    if (std::ifstream f(exe_path().parent_path() / L"feditor_gracias.txt"); f) std::getline(f, had);
    while (!had.empty() && (had.back() == '\r' || had.back() == ' ')) had.pop_back();
    return had != kEditorVersion;
}

void map_thanks_seen() { std::ofstream(exe_path().parent_path() / L"feditor_gracias.txt", std::ios::trunc) << kEditorVersion << "\n"; }

namespace {
// A package downloaded while the editor was in use, kept beside the program for the next start: whole, or it would still
// have its ".part" name
std::filesystem::path kept_zip(const std::string& version) {
    for (const char c : version)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-') return {};
    return version.empty() ? std::filesystem::path{} : exe_path().parent_path() / ("feditor_update_" + version + ".zip");
}

void drop_kept_zips(const std::string& but) {
    std::error_code ec;
    std::vector<std::filesystem::path> old;
    for (std::filesystem::directory_iterator it(exe_path().parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        const auto n = it->path().filename().wstring();
        if (n.rfind(L"feditor_update_", 0) != 0) continue;
        if (!n.ends_with(L".zip") && !n.ends_with(L".zip.part")) continue;
        if (but.empty() || it->path() != kept_zip(but)) old.push_back(it->path());
    }
    for (const auto& p : old) std::filesystem::remove(p, ec);
}

std::filesystem::path auto_file() { return exe_path().parent_path() / L"feditor_bajar_solo.txt"; }

void ask_github() {
        g_asked_at = GetTickCount64();
        std::string body;
        const std::string url = std::string("https://api.github.com/repos/") + kRepo + "/releases/latest";
        std::string tag;
        if (http_get(url, &body, nullptr) && !body.empty()) tag = json_str(body, "tag_name");
        if (tag.empty()) {
            // (the API refused - rate limit - or is unreachable: the release page's redirect, and the zip by its
            // fixed name, as package_release.ps1 uploads it)
            body.clear();
            tag = latest_tag_from_web();
            if (tag.empty()) {
                log::warn("updater: could not reach GitHub");
                {
                    std::lock_guard<std::mutex> lk(g_mu);
                    if (!g_status.latest.empty()) { // (asked again in the middle of a session: nothing to tell)
                        g_status.state = State::UpToDate;
                        return;
                    }
                }
                set_state(State::Failed, omsi::ui::i18n::tr_lit("no se pudo consultar GitHub"));
                return;
            }
            const std::string v = (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
            body = "{\"browser_download_url\": \"https://github.com/" + std::string(kRepo) + "/releases/download/" + tag +
                   "/Feditor-" + v + ".zip\"}";
        }
        // the release's zip (the first .zip asset)
        std::string zip;
        std::size_t pos = 0;
        for (;;) {
            std::size_t at = 0;
            const std::string u = json_str(body, "browser_download_url", pos, &at);
            if (u.empty()) break;
            if (u.size() > 4 && u.compare(u.size() - 4, 4, ".zip") == 0) {
                zip = u;
                break;
            }
            pos = at + 1;
        }
        std::string notes = json_str(body, "body");
        std::lock_guard<std::mutex> lk(g_mu);
        g_status.latest = (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) ? tag.substr(1) : tag;
        g_notes_raw = std::move(notes);
        g_notes_lang = -1;
        g_zip_url = zip;
        const std::string mine = local_version();
        g_status.state = (!tag.empty() && !zip.empty() && newer(tag, mine)) ? State::Available : State::UpToDate;
        log::info("updater: latest release " + tag + " (this build " + mine + ")" +
                  (g_status.state == State::Available ? " - update available" : ""));
}
} // namespace

void start_check() {
    if (g_started.exchange(true)) return;
    if (const char* e = std::getenv("FEDITOR_NO_UPDATE_CHECK"); e && *e && *e != '0') return;
    look_for_news();
    count_me_once();
    set_state(State::Checking);
    std::thread([] {
        ask_github();
        const Status s = status();
        drop_kept_zips(s.state == State::Available ? s.latest : std::string());
    }).detach();
}

void check_again() {
    if (const char* e = std::getenv("FEDITOR_NO_UPDATE_CHECK"); e && *e && *e != '0') return;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state != State::UpToDate && g_status.state != State::Failed) return;
        const auto at = g_asked_at.load();
        if (at == 0 || GetTickCount64() - at < 3ull * 3600ull * 1000ull) return;
        g_asked_at = GetTickCount64();
        g_status.state = State::Checking;
        g_status.error.clear();
    }
    std::thread([] { ask_github(); }).detach();
}

bool downloads_alone() {
    static std::error_code ec;
    return g_alone < 0 ? (g_alone = std::filesystem::exists(auto_file(), ec) ? 1 : 0) == 1 : g_alone == 1;
}

void set_downloads_alone(const bool on) {
    std::error_code ec;
    g_alone = on ? 1 : 0;
    if (on) std::ofstream(auto_file(), std::ios::trunc) << "1\n";
    else std::filesystem::remove(auto_file(), ec);
}

Status status() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (const int l = static_cast<int>(omsi::ui::i18n::language()); l != g_notes_lang) {
        g_notes_lang = l;
        g_status.notes = notes_for(g_notes_raw, omsi::ui::i18n::language());
    }
    return g_status;
}

void start_download_and_install() {
    std::string url, version;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state != State::Available) return;
        g_status.state = State::Downloading;
        g_status.progress = 0.f;
        url = g_zip_url;
        version = g_status.latest;
    }
    std::thread([url, version] {
        std::error_code ec;
        auto zip = kept_zip(version);
        if (!zip.empty() && std::filesystem::exists(zip, ec)) { // (downloaded the other day)
            std::lock_guard<std::mutex> lk(g_mu);
            g_zip_path = zip;
            g_status.progress = 1.f;
            g_status.state = State::ReadyToRestart;
            return;
        }
        // beside the program; where nothing can be written there, in the temporary folder as always
        bool ok = false;
        if (!zip.empty()) {
            const auto part = std::filesystem::path(zip).concat(L".part");
            ok = http_get(url, nullptr, &part);
            if (ok) {
                std::filesystem::rename(part, zip, ec);
                ok = !ec;
            }
            if (!ok) std::filesystem::remove(part, ec);
        }
        if (!ok) {
            wchar_t tmp[MAX_PATH]{};
            GetTempPathW(MAX_PATH, tmp);
            zip = std::filesystem::path(tmp) / L"feditor_update.zip";
            ok = http_get(url, nullptr, &zip);
            if (!ok) std::filesystem::remove(zip, ec);
        }
        if (!ok) {
            set_state(State::Failed, omsi::ui::i18n::tr_lit("la descarga fallo"));
            return;
        }
        std::lock_guard<std::mutex> lk(g_mu);
        g_zip_path = zip;
        g_status.state = State::ReadyToRestart;
    }).detach();
}

bool launch_installer() {
    std::filesystem::path zip;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state != State::ReadyToRestart) return false;
        zip = g_zip_path;
    }
    const auto exe = exe_path();
    const auto dir = exe.parent_path();
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    const auto script = std::filesystem::path(tmp) / L"feditor_update.ps1";
    const DWORD pid = GetCurrentProcessId();
    // A small window with a progress bar while the zip is unpacked entry by entry (.NET ZipFile, much faster
    // than Expand-Archive), then the editor is started again. Paths go in single-quoted literals ('' escaped).
    auto lit = [](const std::wstring& s) {
        std::wstring o = L"'";
        for (const wchar_t c : s) {
            if (c == L'\'') o += L"''";
            else o += c;
        }
        return o + L"'";
    };
    {
        std::ofstream f(script, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        const std::wstring ps =
            L"$ErrorActionPreference='Stop'\r\n"
            L"$zip=" + lit(zip.wstring()) + L"; $dir=" + lit(dir.wstring()) + L"; $exe=" + lit(exe.wstring()) +
            L"; $flag=" + lit((dir / L"update_test.flag").wstring()) + L"\r\n"
            L"Add-Type -AssemblyName System.Windows.Forms, System.Drawing, System.IO.Compression.FileSystem\r\n"
            L"[System.Windows.Forms.Application]::EnableVisualStyles()\r\n"
            L"trap { [void][System.Windows.Forms.MessageBox]::Show('" +
            widen(omsi::ui::i18n::tr_lit("No se pudo instalar la actualizacion:")) +
            L" ' + $_.Exception.Message, 'Feditor'); Start-Process -FilePath $exe -WorkingDirectory $dir; exit 1 }\r\n"
            L"$f=New-Object System.Windows.Forms.Form; $f.Text='Feditor - " + widen(omsi::ui::i18n::tr_lit("Actualizando")) +
            L"'; $f.Width=460; $f.Height=140; $f.StartPosition='CenterScreen'; $f.FormBorderStyle='FixedDialog';"
            L" $f.MaximizeBox=$false; $f.MinimizeBox=$false; $f.TopMost=$true; $f.BackColor='#211D19'; $f.ForeColor='#EDE4D8'\r\n"
            L"$l=New-Object System.Windows.Forms.Label; $l.Left=16; $l.Top=14; $l.Width=410; $l.Text='" +
            widen(omsi::ui::i18n::tr_lit("Esperando que se cierre el editor...")) + L"'; $f.Controls.Add($l)\r\n"
            L"$b=New-Object System.Windows.Forms.Panel; $b.BackColor='#3E362E'; $b.Left=16; $b.Top=44; $b.Width=410; $b.Height=8;"
            L" $bi=New-Object System.Windows.Forms.Panel; $bi.BackColor='#D8A657'; $bi.Height=8; $bi.Width=0; $b.Controls.Add($bi); $f.Controls.Add($b)\r\n"
            L"$f.Show(); [System.Windows.Forms.Application]::DoEvents()\r\n"
            L"while (Get-Process -Id " + std::to_wstring(pid) + L" -ErrorAction SilentlyContinue)"
            L" { Start-Sleep -Milliseconds 200; [System.Windows.Forms.Application]::DoEvents() }\r\n"
            L"$l.Text='" + widen(omsi::ui::i18n::tr_lit("Instalando la version nueva...")) + L"'\r\n"
            L"$root=[System.IO.Path]::GetFullPath($dir).TrimEnd('\\') + '\\'\r\n"
            // (what an update before this one had to set aside)
            L"Get-ChildItem -LiteralPath $dir -Filter '*.feditor_viejo' -Force -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue\r\n"
            L"$z=[System.IO.Compression.ZipFile]::OpenRead($zip)\r\n"
            L"try { $n=$z.Entries.Count; $i=0\r\n"
            L" foreach ($e in $z.Entries) { $i++\r\n"
            L"  $t=[System.IO.Path]::GetFullPath([System.IO.Path]::Combine($root, $e.FullName))\r\n"
            L"  if (-not $t.StartsWith($root, [System.StringComparison]::OrdinalIgnoreCase)) { continue }\r\n"
            L"  if ($e.FullName.EndsWith('/') -or $e.FullName.EndsWith('\\')) { [void][System.IO.Directory]::CreateDirectory($t); continue }\r\n"
            L"  [void][System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName($t))\r\n"
            // (the editor hides its DLLs / docs: an overwrite of a hidden file is refused)
            L"  if ([System.IO.File]::Exists($t)) { [System.IO.File]::SetAttributes($t, 'Normal') }\r\n"
            L"  for ($r=0; $r -lt 20; $r++) { try { [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, $t, $true); break }"
            // (in use: an AI's program may have a Feditor of its own running, "--mcp"; what runs cannot be written over, but
            //  it can change its name)
            L" catch { if ($r -eq 19) { throw }; if ($r -eq 4) { try { [System.IO.File]::Move($t, $t + '.' + $PID + '.feditor_viejo') } catch { } };"
            L" Start-Sleep -Milliseconds 250 } }\r\n"
            L"  if (($i % 8) -eq 0 -or $i -eq $n) { $bi.Width=[int](410*$i/$n); $l.Text=('" +
            widen(omsi::ui::i18n::tr_lit("Instalando la version nueva...")) +
            L" {0}/{1}' -f $i,$n); [System.Windows.Forms.Application]::DoEvents() } }\r\n"
            L"} finally { $z.Dispose() }\r\n"
            L"Remove-Item -LiteralPath $flag -ErrorAction SilentlyContinue\r\n"
            L"$l.Text='" + widen(omsi::ui::i18n::tr_lit("Listo, abriendo Feditor...")) +
            L"'; [System.Windows.Forms.Application]::DoEvents()\r\n"
            L"Start-Process -FilePath $exe -WorkingDirectory $dir\r\n"
            L"$f.Close()\r\n";
        // UTF-8 with BOM: Windows PowerShell 5.1 reads a BOM-less script as the ANSI code page
        const int n = WideCharToMultiByte(CP_UTF8, 0, ps.data(), static_cast<int>(ps.size()), nullptr, 0, nullptr, nullptr);
        std::string u8(static_cast<std::size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, ps.data(), static_cast<int>(ps.size()), u8.data(), n, nullptr, nullptr);
        f << "\xEF\xBB\xBF" << u8;
        if (!f) return false;
    }
    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
                       script.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    _putenv_s("FEDITOR_NO_CONSOLE_HOLD", "1");
    log::info("updater: installer started, closing the editor");
    return true;
}

// The version whose installation was begun last. Still an older one when the editor opens again: it could not be put in
// place (a folder that cannot be written, an antivirus...), and nobody is to be left without the editor for that.
static std::filesystem::path tried_file() {
    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    return std::filesystem::path(tmp) / L"feditor_update_tried.txt";
}

// A newer version has to be installed to go on. Only with no internet (or GitHub out of reach), or when it was tried and it
// failed, does the editor open as it is.
bool run_startup_update() {
    start_check();
    if (status().state == State::Idle) return false; // (turned off by FEDITOR_NO_UPDATE_CHECK)
    omsi::ui::LoadingScreen ls{};
    // a quick answer shows no window at all; a slow network shows "buscando" (at most ~15 s, then the editor goes on)
    const auto t0 = GetTickCount64();
    bool shown = false;
    while (status().state == State::Checking && GetTickCount64() - t0 < 15000) {
        if (!shown && GetTickCount64() - t0 > 300) {
            ls.open(omsi::ui::i18n::tr_litw(L"Feditor"));
            ls.update(0.f, omsi::ui::i18n::tr_lit("Buscando actualizaciones..."));
            shown = true;
        }
        if (shown) ls.pump_messages();
        Sleep(30);
    }
    if (shown) ls.close();
    Status st = status();
    if (st.state != State::Available) return false;
    std::string msg = std::string(omsi::ui::i18n::tr_lit("Hay una version nueva de Feditor:")) + " " + st.latest + "  (" +
                      omsi::ui::i18n::tr_lit("tenes") + " " + kEditorVersion + ")\n\n";
    if (!st.notes.empty()) msg += st.notes + "\n\n";
    std::string tried;
    std::ifstream(tried_file()) >> tried;
    const bool must = tried != st.latest;
    msg += must ? omsi::ui::i18n::tr_lit("Para seguir usando Feditor hay que actualizarlo. Se descarga, se instala y se vuelve a abrir solo.\n\nSí = actualizar ahora\nNo = cerrar Feditor")
                : omsi::ui::i18n::tr_lit("¿Actualizar ahora? Se descarga, se instala y Feditor se vuelve a abrir.");
    if (omsi::ui::dark::message_box(nullptr, widen(msg).c_str(), L"Feditor", MB_YESNO | MB_ICONINFORMATION | MB_TOPMOST) != IDYES) {
        if (must) {
            log::info("updater: not updated, closing");
            return true;
        }
        dismiss();
        return false;
    }
    start_download_and_install();
    ls.open(omsi::ui::i18n::tr_litw(L"Feditor — Actualizando"));
    for (;;) {
        st = status();
        if (st.state != State::Downloading) break;
        ls.update(st.progress * 0.95f, std::string(omsi::ui::i18n::tr_lit("Descargando")) + " " + st.latest + "... " +
                                         std::to_string(static_cast<int>(st.progress * 100.f + 0.5f)) + "%");
        ls.pump_messages();
        Sleep(30);
    }
    if (st.state == State::ReadyToRestart) {
        ls.update(0.97f, omsi::ui::i18n::tr_lit("Instalando..."));
        std::ofstream(tried_file(), std::ios::trunc) << st.latest << "\n";
        if (launch_installer()) {
            ls.close();
            return true;
        }
        st.error = omsi::ui::i18n::tr_lit("no se pudo iniciar el instalador");
    }
    ls.close();
    omsi::ui::dark::message_box(nullptr,
                widen(std::string(omsi::ui::i18n::tr_lit("No se pudo actualizar:")) + " " + st.error + "\n\n" +
                      omsi::ui::i18n::tr_lit("Podés seguir con esta versión; se vuelve a intentar la próxima vez que lo abras.")).c_str(), L"Feditor",
                MB_OK | MB_ICONWARNING | MB_TOPMOST);
    dismiss();
    return false;
}

void dismiss() { g_dismissed = true; }
bool dismissed() { return g_dismissed; }

} // namespace omsi::updater
