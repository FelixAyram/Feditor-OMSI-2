#include "omsi/workshop.hpp"

#include "omsi/editor_version.hpp"
#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_share.hpp"
#include "omsi/options.hpp"
#include "omsi/path_utf8.hpp"
#include "routegen/json_lite.hpp"
#include "ui/i18n.hpp"

#include "../../third_party/miniz/miniz.h"

#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>

#pragma comment(lib, "bcrypt.lib")

namespace omsi::workshop {
namespace fs = std::filesystem;
using ui::i18n::tr_lit;
namespace {

std::wstring wide(const std::string& ascii) { return {ascii.begin(), ascii.end()}; }
std::string for_url(const std::string& s) {
    std::string o;
    char b[4];
    for (const unsigned char c : s)
        if (std::isalnum(c)) o += static_cast<char>(c);
        else std::snprintf(b, sizeof(b), "%%%02X", c), o += b;
    return o;
}

// This PC's key. Who has it is that profile, so it goes nowhere but to the server.
std::mutex g_key_mu;
fs::path key_file() { return options::editor_ui_prefs_path().parent_path() / "workshop_key.txt"; }
std::string own_key() {
    std::ifstream f(key_file());
    std::string k;
    std::getline(f, k);
    return k.size() == 64 && k.find_first_not_of("0123456789abcdef") == std::string::npos ? k : std::string();
}
std::wstring with_key(const std::string& k) { return k.empty() ? std::wstring() : L"Authorization: Bearer " + wide(k) + L"\r\n"; }

std::string said(const http::HttpResponse& r) { return {r.body.begin(), r.body.end()}; }
std::string field(const std::string& json, const std::string& name) {
    std::string v;
    routegen::Json j{json.data(), json.data() + json.size()};
    j.object([&](const std::string& k) {
        if (k == name && j.next_is('"')) v = j.text();
        else j.skip();
    });
    return j.bad ? std::string() : v;
}
std::string trouble(const http::HttpResponse& r) { // ("" none)
    if (r.status == 200) return {};
    const auto why = field(said(r), "error");
    log::warn("workshop: status " + std::to_string(r.status) + " " + (r.error.empty() ? why : r.error));
    if (r.status == 0) return tr_lit("No se pudo conectar con el Workshop. Revisá tu conexión y probá de nuevo.");
    if (why == "taken") return tr_lit("Ese nombre ya está usado: probá con otro.");
    if (why == "name") return tr_lit("El nombre lleva de 3 a 24 letras o números.");
    if (why == "there already") return tr_lit("Este mapa ya está compartido.");
    if (why == "wait") return tr_lit("Llegaste al límite de hoy: probá mañana.");
    if (why == "blocked") return tr_lit("Este perfil no puede publicar.");
    if (r.status == 404) return tr_lit("Ya no está en el Workshop.");
    return tr_lit("El Workshop no pudo hacerlo. Probá más tarde.");
}

http::HttpResponse ask(const std::string& path) { return http::http_get(wide(server() + "/v1/" + path), with_key(own_key())); }
std::string post(const std::string& path, const std::string& body, std::string* answer = nullptr) {
    std::string key;
    {
        std::lock_guard<std::mutex> lk(g_key_mu); // (two at once would make two)
        key = own_key();
        if (key.empty()) {
            const auto r = http::http_post(wide(server() + "/v1/users"), "{}", {});
            if (const auto t = trouble(r); !t.empty()) return t;
            key = field(said(r), "token");
            std::error_code ec;
            fs::create_directories(key_file().parent_path(), ec);
            std::ofstream f(key_file(), std::ios::trunc);
            f << key << '\n';
            f.close();
            if (f.fail() || own_key().empty()) return tr_lit("No se pudo guardar tu perfil en esta PC.");
        }
    }
    const auto r = http::http_post(wide(server() + "/v1/" + path), body, with_key(key));
    if (answer) *answer = said(r);
    return trouble(r);
}

std::string sha256_of(const fs::path& file) {
    BCRYPT_ALG_HANDLE a = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    std::string o;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return o;
    if (BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        std::ifstream f(file, std::ios::binary);
        std::vector<char> b(1 << 20);
        bool ok = static_cast<bool>(f);
        while (ok && f) {
            f.read(b.data(), static_cast<std::streamsize>(b.size()));
            if (f.gcount() > 0) ok = BCryptHashData(h, reinterpret_cast<PUCHAR>(b.data()), static_cast<ULONG>(f.gcount()), 0) == 0;
        }
        UCHAR d[32];
        if (ok && BCryptFinishHash(h, d, sizeof(d), 0) == 0)
            for (const auto c : d) {
                char x[3];
                std::snprintf(x, sizeof(x), "%02x", c);
                o += x;
            }
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(a, 0);
    return o;
}

// A bus's file comes closed (AES-256-CBC, its first 16 bytes start the chain), so that it is installed from here; the server
// gives the key. "false": it does not open.
bool open_file(const fs::path& from, const fs::path& to, const std::string& key_hex) {
    if (key_hex.size() != 64 || key_hex.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    UCHAR key[32], iv[16];
    for (int k = 0; k < 32; ++k) key[k] = static_cast<UCHAR>(std::stoi(key_hex.substr(static_cast<std::size_t>(k) * 2, 2), nullptr, 16));
    std::error_code ec;
    const auto size = fs::file_size(from, ec);
    if (ec || size < 32 || size % 16) return false;
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!in.read(reinterpret_cast<char*>(iv), 16) || !out) return false;
    BCRYPT_ALG_HANDLE a = nullptr;
    BCRYPT_KEY_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = BCryptSetProperty(a, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)), sizeof(BCRYPT_CHAIN_MODE_CBC), 0) == 0 &&
              BCryptGenerateSymmetricKey(a, &h, nullptr, 0, key, sizeof(key), 0) == 0;
    std::vector<UCHAR> b(1 << 20), c(1 << 20);
    for (auto left = size - 16; ok && left > 0;) {
        const auto n = static_cast<ULONG>((std::min)(left, static_cast<decltype(left)>(b.size())));
        left -= n;
        ULONG got = 0;
        ok = in.read(reinterpret_cast<char*>(b.data()), n) && BCryptDecrypt(h, b.data(), n, nullptr, iv, sizeof(iv), c.data(), static_cast<ULONG>(c.size()), &got, left ? 0 : BCRYPT_BLOCK_PADDING) == 0;
        if (ok) out.write(reinterpret_cast<const char*>(c.data()), got);
    }
    if (h) BCryptDestroyKey(h);
    BCryptCloseAlgorithmProvider(a, 0);
    out.close();
    return ok && !out.fail();
}

} // namespace

std::string server() {
    const char* const test = std::getenv("FEDITOR_TEST_WORKSHOP");
    return test && *test ? test : kServer;
}

std::string quoted(const std::string& s) {
    std::string o = "\"";
    char b[8];
    for (const char c : s)
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (static_cast<unsigned char>(c) < 32) std::snprintf(b, sizeof(b), "\\u%04x", c), o += b;
        else o += c;
    return o + '"';
}

Page read_page(const std::string& t) {
    Page p;
    routegen::Json j{t.data(), t.data() + t.size()};
    const auto whole = [&] { // (a number out of its place is no reason to fall)
        const double v = j.number();
        return v > 0 && v < 2e9 ? static_cast<int>(v) : 0;
    };
    j.object([&](const std::string& k) {
        if (k == "more") return void(p.more = j.number() != 0);
        if (k != "items") return j.skip();
        j.array([&] {
            Item i;
            j.object([&](const std::string& f) {
                if (f == "id") i.id = whole();
                else if (f == "kind") i.bus = j.text() == "bus";
                else if (f == "title") i.title = j.text();
                else if (f == "about") i.about = j.text();
                else if (f == "line") i.line = j.text();
                else if (f == "place") i.place = j.text();
                else if (f == "cc") i.cc = j.text();
                else if (f == "version") i.version = j.text();
                else if (f == "url") i.url = j.text();
                else if (f == "sha256") i.sha256 = j.text();
                else if (f == "author") i.author = j.text();
                else if (f == "km") i.km = j.number();
                else if (f == "rating") i.rating = (std::clamp)(j.number(), 0.0, 5.0);
                else if (f == "bytes") i.bytes = static_cast<std::uint64_t>((std::clamp)(j.number(), 0.0, 1e15));
                else if (f == "tiles") i.tiles = whole();
                else if (f == "stops") i.stops = whole();
                else if (f == "downloads") i.downloads = whole();
                else if (f == "votes") i.votes = whole();
                else if (f == "mine") i.mine = (std::min)(whole(), 10);
                else if (f == "got") i.got = whole() != 0;
                else if (f == "user") i.user = whole();
                else j.skip();
            });
            if (i.id) p.items.push_back(std::move(i));
        });
    });
    if (j.bad) p = {}, p.error = tr_lit("El Workshop no pudo hacerlo. Probá más tarde.");
    return p;
}

Page list(const Query& q) {
    static const char* const kSort[] = {"downloads", "stars", "new"};
    const auto r = ask(std::string("items?kind=") + (q.buses ? "bus" : "map") + "&sort=" + kSort[(std::clamp)(q.sort, 0, 2)] + "&page=" + std::to_string(q.page) +
                       (q.user ? "&user=" + std::to_string(q.user) : "") + (q.text.empty() ? "" : "&q=" + for_url(q.text)));
    Page p;
    p.error = trouble(r);
    return p.error.empty() ? read_page(said(r)) : p;
}

Profile profile(int user) {
    Profile p;
    if (!user && own_key().empty()) return p;
    const auto r = ask("users/" + (user ? std::to_string(user) : std::string("me")));
    p.error = trouble(r);
    if (!p.error.empty()) return p;
    const auto t = said(r);
    routegen::Json j{t.data(), t.data() + t.size()};
    j.object([&](const std::string& k) {
        if (k == "name") p.name = j.text();
        else if (k == "id") p.id = static_cast<int>(j.number());
        else if (k == "items") p.items = static_cast<int>(j.number());
        else if (k == "downloads") p.downloads = static_cast<int>(j.number());
        else if (k == "votes") p.votes = static_cast<int>(j.number());
        else if (k == "rating") p.rating = j.number();
        else j.skip();
    });
    return p;
}

std::string set_name(const std::string& name) { return post("users/me/name", "{\"name\":" + quoted(name) + "}"); }

std::string publish(const routegen::SharedMap& m, const std::string& title, const std::string& about) {
    char n[160];
    std::snprintf(n, sizeof(n), ",\"km\":%d.%d,\"tiles\":%d,\"stops\":%d,\"bytes\":%llu", static_cast<int>(m.km), static_cast<int>(m.km * 10) % 10, m.tiles, m.stops, static_cast<unsigned long long>(m.bytes));
    return post("items", "{\"title\":" + quoted(title) + ",\"about\":" + quoted(about) + ",\"line\":" + quoted(m.line) + ",\"place\":" + quoted(m.place) + ",\"cc\":" + quoted(m.cc) +
                             ",\"version\":" + quoted(kEditorVersion) + n + ",\"recipe\":" + quoted(m.recipe) + "}");
}

std::string recipe(const Item& i, std::string& err) {
    const auto r = ask("items/" + std::to_string(i.id) + "/recipe");
    err = trouble(r);
    return err.empty() ? said(r) : std::string();
}

std::string mark_got(int item) { return post("items/" + std::to_string(item) + "/got", "{}"); }
std::string rate(int item, int half) { return post("items/" + std::to_string(item) + "/stars", "{\"half\":" + std::to_string((std::clamp)(half, 1, 10)) + "}"); }
std::string report(int item, const std::string& why) { return post("items/" + std::to_string(item) + "/report", "{\"why\":" + quoted(why) + "}"); }
std::string remove(int item) { return post("items/" + std::to_string(item) + "/delete", "{}"); }

bool bus_path(const std::string& name) {
    if (name.empty() || name.size() > 240 || name.find_first_of("\\:*?\"<>|") != std::string::npos || name.front() == '/') return false;
    std::vector<std::string> v{""};
    for (const char c : name) {
        if (static_cast<unsigned char>(c) < 32) return false;
        if (c == '/') v.emplace_back();
        else v.back() += c;
    }
    for (const auto& p : v)
        if (p.empty() || p.back() == '.' || p.back() == ' ') return false; // ("..", and the names Windows would change)
    std::string ext = fs::path(v.back()).extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* no : {".exe", ".dll", ".bat", ".cmd", ".com", ".scr", ".ps1", ".vbs", ".js", ".lnk", ".msi", ".url", ".hta", ".pif", ".reg"})
        if (ext == no) return false;
    return (v[0] == "Vehicles" && v.size() >= 3) || (v[0] == "Fonts" && v.size() == 2);
}

std::string install_bus(const Item& i, const fs::path& root, std::atomic<float>& progress, const std::atomic<bool>& stop) {
    // (whatever the server says: only the releases of Feditor's author)
    if (i.url.rfind("https://github.com/FelixAyram/", 0) != 0 || i.sha256.size() != 64) return tr_lit("El archivo de este bus no es del autor de Feditor: no se baja.");
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root / "Vehicles", ec)) return tr_lit("No se encontró la carpeta de OMSI 2.");
    const auto data = root / ".feditor";
    fs::create_directories(data, ec);
    const fs::path file = data / ("workshop_" + std::to_string(i.id) + ".zip"), closed = data / ("workshop_" + std::to_string(i.id) + ".feditorbus");
    struct Gone { // (the file goes, however this ends)
        const fs::path& f;
        ~Gone() {
            std::error_code e;
            fs::remove(f, e);
        }
    } gone{file}, gone_closed{closed};
    const auto r = http::http_get_file(wide(i.url), closed, [&](std::uint64_t got, std::uint64_t all) {
        if (all > 0) progress = static_cast<float>(static_cast<double>(got) / static_cast<double>(all)) * 0.9f;
        return !stop;
    });
    if (stop) return tr_lit("Cancelado");
    if (r.status != 200 || !r.error.empty()) return tr_lit("No se pudo bajar el bus. Probá de nuevo.");
    if (sha256_of(closed) != i.sha256) return tr_lit("El archivo bajó dañado: no se instaló nada. Probá de nuevo.");
    std::string answer;
    if (auto e = post("items/" + std::to_string(i.id) + "/key", "{}", &answer); !e.empty()) return e;
    if (!open_file(closed, file, field(answer, "key"))) return tr_lit("No se pudo abrir lo que se bajó.");
    FILE* h = nullptr;
    if (_wfopen_s(&h, file.c_str(), L"rb") || !h) return tr_lit("No se pudo abrir lo que se bajó.");
    mz_zip_archive z{};
    bool ok = mz_zip_reader_init_cfile(&z, h, 0, 0) != 0;
    const mz_uint n = ok ? mz_zip_reader_get_num_files(&z) : 0;
    ok = ok && n > 0;
    for (mz_uint k = 0; ok && k < n; ++k) { // all of it looked at before anything is written
        mz_zip_archive_file_stat st{};
        ok = mz_zip_reader_file_stat(&z, k, &st) != 0 && st.m_uncomp_size < (512ull << 20) && (mz_zip_reader_is_file_a_directory(&z, k) || bus_path(st.m_filename));
    }
    if (!ok) {
        mz_zip_reader_end(&z);
        std::fclose(h);
        return tr_lit("El archivo del bus tiene algo que no corresponde: no se instaló nada.");
    }
    int failed = 0;
    for (mz_uint k = 0; k < n; ++k) {
        progress = 0.9f + 0.1f * static_cast<float>(k) / static_cast<float>(n);
        if (mz_zip_reader_is_file_a_directory(&z, k)) continue;
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&z, k, &st)) {
            ++failed;
            continue;
        }
        const fs::path to = root / fs::u8path(st.m_filename);
        if (std::string(st.m_filename).rfind("Fonts/", 0) == 0 && fs::exists(to, ec)) continue;
        std::size_t size = 0;
        void* const m = mz_zip_reader_extract_to_heap(&z, k, &size, 0);
        if (!m && st.m_uncomp_size != 0) {
            ++failed;
            continue;
        }
        fs::create_directories(to.parent_path(), ec);
        std::ofstream f(to, std::ios::binary | std::ios::trunc);
        if (m) f.write(static_cast<const char*>(m), static_cast<std::streamsize>(size));
        f.close();
        failed += f.fail();
        mz_free(m);
    }
    mz_zip_reader_end(&z);
    std::fclose(h);
    log::info("workshop: bus " + std::to_string(i.id) + ": " + std::to_string(n) + " files, " + std::to_string(failed) + " not written");
    return failed ? tr_lit("Algunos archivos del bus no se pudieron escribir. Cerrá OMSI 2 y probá de nuevo.") : "";
}

} // namespace omsi::workshop
