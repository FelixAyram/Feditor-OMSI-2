// Maps whose files are on another disk (include/omsi/map_elsewhere.hpp).
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#else
#include <sys/stat.h>
#endif

#include "omsi/map_elsewhere.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#ifdef _WIN32
#include "ui/i18n.hpp"
#endif

namespace omsi::map::elsewhere {
namespace fs = std::filesystem;
namespace {

#ifdef _WIN32
using ui::i18n::tr_lit;
#else
const char* tr_lit(const char* s) { return s; }
#endif

constexpr const char* kNotes = "mapas_en_otro_disco.txt";
constexpr const char* kMoving = "mudanza";           // of .feditor: maps/<name> while it is changed for its link, and back
constexpr const char* kComing = ".trayendo_";        // ... and the copy that is not whole yet
constexpr const char* kEditing = ".feditor_edicion"; // beside the maps of the other disk
constexpr std::uintmax_t kSpare = 100u << 20;

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path whole(const fs::path& p) { // absolute, without the last bar
    std::error_code ec;
    auto a = fs::absolute(p, ec);
    a = (ec ? p : a).lexically_normal();
    return a.has_filename() || a == a.root_path() ? a : a.parent_path();
}
std::string key_of(const fs::path& p) {
    const auto g = whole(p).generic_u8string();
    std::string s(g.begin(), g.end());
#ifdef _WIN32
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
#endif
    return s;
}
fs::path real_of(const fs::path& p) {
    std::error_code ec;
    const auto c = fs::weakly_canonical(p, ec);
    return ec || c.empty() ? whole(p) : c;
}
bool inside(const fs::path& p, const fs::path& dir) { // or the same
    auto a = key_of(p), b = key_of(dir);
    if (!b.empty() && b.back() != '/') b += '/';
    return (a + "/").compare(0, b.size(), b) == 0;
}
bool there(const fs::path& p) { // something has that name, a link that leads nowhere too
    std::error_code ec;
    return fs::symlink_status(p, ec).type() != fs::file_type::not_found || is_link(p);
}
bool move_dir(const fs::path& a, const fs::path& b) {
    for (int i = 0; i < 20; ++i) { // (an indexer or a virus scanner may have a file for a moment)
        std::error_code ec;
        fs::rename(a, b, ec);
        if (!ec) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}
fs::path free_name(const fs::path& dir, const fs::path& name) {
    for (int k = 1;; ++k) {
        fs::path n = name;
        if (k > 1) n += " (" + std::to_string(k) + ")";
        fs::path part = dir / n;
        part += ".copiando";
        if (!there(dir / n) && !there(part)) return dir / n;
    }
}

// ---- what is written down ----
struct Notes {
    fs::path home;
    std::vector<fs::path> made;
};
std::mutex g_notes_mu, g_moving;

fs::path notes_file(const fs::path& root) { return root / ".feditor" / kNotes; }
Notes read_notes(const fs::path& root) {
    Notes n;
    std::ifstream in(notes_file(root), std::ios::binary);
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const auto path = [&](std::size_t from) { return fs::path(std::u8string(l.begin() + static_cast<std::ptrdiff_t>(from), l.end())); };
        try {
            if (l.rfind("nuevos\t", 0) == 0) n.home = path(7);
            else if (l.rfind("carpeta\t", 0) == 0 && l.size() > 8) n.made.push_back(path(8));
        } catch (const std::system_error&) { // (not UTF-8: not written here)
        }
    }
    return n;
}
bool write_notes(const fs::path& root, const Notes& n) {
    std::error_code ec;
    const auto f = notes_file(root);
    fs::create_directories(f.parent_path(), ec);
    fs::path part = f;
    part += ".part";
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        if (!n.home.empty()) o << "nuevos\t" << u8(n.home) << "\n";
        for (const auto& m : n.made) o << "carpeta\t" << u8(m) << "\n";
        o.close();
        if (!o) return fs::remove(part, ec), false;
    }
    fs::rename(part, f, ec);
    return !ec;
}
bool remember(const fs::path& root, const fs::path& made) {
    std::lock_guard lk(g_notes_mu);
    auto n = read_notes(root);
    n.made.push_back(whole(made));
    return write_notes(root, n);
}
void forget(const fs::path& root, const fs::path& made) {
    std::lock_guard lk(g_notes_mu);
    auto n = read_notes(root);
    const auto k = key_of(made);
    if (std::erase_if(n.made, [&](const fs::path& m) { return key_of(m) == k; })) (void)write_notes(root, n);
}
bool ours(const fs::path& root, const fs::path& dir) {
    std::lock_guard lk(g_notes_mu);
    const auto n = read_notes(root);
    const auto k = key_of(dir);
    return std::any_of(n.made.begin(), n.made.end(), [&](const fs::path& m) { return key_of(m) == k; });
}

// ---- disks ----
#ifdef _WIN32
std::wstring volume_of(const fs::path& p) {
    wchar_t b[MAX_PATH + 1]{};
    return GetVolumePathNameW(whole(p).c_str(), b, MAX_PATH) ? std::wstring(b) : std::wstring();
}
UINT kind_of_disk(const fs::path& p) {
    const auto v = volume_of(p);
    return v.empty() ? DRIVE_UNKNOWN : GetDriveTypeW(v.c_str());
}
bool takes_links(const fs::path& p) {
    DWORD flags = 0;
    const auto v = volume_of(p);
    return v.empty() || !GetVolumeInformationW(v.c_str(), nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) || (flags & FILE_SUPPORTS_REPARSE_POINTS) != 0;
}
bool same_disk(const fs::path& a, const fs::path& b) {
    DWORD serial[2]{};
    int i = 0;
    for (const auto* p : {&a, &b}) {
        const HANDLE h = CreateFileW(p->c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION f{};
        const BOOL ok = GetFileInformationByHandle(h, &f);
        CloseHandle(h);
        if (!ok) return false;
        serial[i++] = f.dwVolumeSerialNumber;
    }
    return serial[0] == serial[1];
}
#else
bool same_disk(const fs::path& a, const fs::path& b) {
    struct stat x {}, y {};
    return stat(a.c_str(), &x) == 0 && stat(b.c_str(), &y) == 0 && x.st_dev == y.st_dev;
}
#endif

// ---- copying ----
struct Entry {
    std::uintmax_t size = 0;
    fs::file_time_type when;
    bool operator==(const Entry&) const = default;
};
using Listing = std::map<fs::path, Entry>; // by its path from the map's folder
bool list_of(const fs::path& dir, Listing& out, std::set<fs::path>& dirs, std::uintmax_t& bytes, std::string& why) {
    out.clear(), dirs.clear(), bytes = 0;
    const std::function<bool(const fs::path&, const fs::path&)> go = [&](const fs::path& d, const fs::path& rel) {
        std::error_code ec;
        fs::directory_iterator it(d, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const auto p = it->path(), r = rel / p.filename();
            std::error_code e;
            const auto st = fs::status(p, e);
            if (is_link(p)) return why = std::string(tr_lit("La carpeta del mapa tiene adentro un enlace a otra carpeta: movela a mano.")) + " " + u8(r), false;
            if (fs::is_directory(st)) {
                dirs.insert(r);
                if (!go(p, r)) return false;
            } else if (fs::is_regular_file(st)) {
                Entry f;
                f.size = fs::file_size(p, e);
                if (!e) f.when = fs::last_write_time(p, e);
                if (e) break;
                bytes += f.size;
                out.emplace(r, f);
            } else break;
        }
        if (ec || it != end) {
            if (why.empty()) why = std::string(tr_lit("No se pudo leer la carpeta del mapa:")) + " " + u8(d);
            return false;
        }
        return true;
    };
    return go(dir, {});
}
std::string copy_checked(const fs::path& from, const fs::path& to, const Listing& files, const std::set<fs::path>& dirs, std::uintmax_t bytes, Progress& p) {
    const auto stopped = [] { return std::string(tr_lit("Cancelado: el mapa quedó donde estaba.")); };
    std::error_code ec;
    fs::create_directories(to, ec);
    for (const auto& d : dirs) fs::create_directories(to / d, ec);
    std::vector<char> a(1 << 20), b(1 << 20);
    double done = 0;
    const double all = std::max(1.0, 2.0 * static_cast<double>(bytes));
    for (const auto& [rel, e] : files) {
        std::ifstream in(from / rel, std::ios::binary);
        std::ofstream out(to / rel, std::ios::binary | std::ios::trunc);
        std::uintmax_t n = 0;
        while (in && out) {
            if (p.stop) return stopped();
            in.read(a.data(), static_cast<std::streamsize>(a.size()));
            out.write(a.data(), in.gcount());
            n += static_cast<std::uintmax_t>(in.gcount());
            done += static_cast<double>(in.gcount()), p.at = static_cast<float>(done / all);
        }
        out.close();
        if (in.bad() || !out || n != e.size) return std::string(tr_lit("No se pudo copiar")) + " " + u8(rel) + ". " + tr_lit("Fijate si hay espacio en el disco. El mapa quedó donde estaba.");
        fs::last_write_time(to / rel, e.when, ec);
    }
    for (const auto& [rel, e] : files) { // (read again from the disk, both of them)
        std::ifstream x(from / rel, std::ios::binary), y(to / rel, std::ios::binary);
        bool same = static_cast<bool>(x) && static_cast<bool>(y);
        while (same && x && y) {
            if (p.stop) return stopped();
            x.read(a.data(), static_cast<std::streamsize>(a.size()));
            y.read(b.data(), static_cast<std::streamsize>(b.size()));
            same = x.gcount() == y.gcount() && std::memcmp(a.data(), b.data(), static_cast<std::size_t>(x.gcount())) == 0;
            done += static_cast<double>(x.gcount()), p.at = static_cast<float>(done / all);
        }
        if (!same || x.bad() || y.bad()) return std::string(tr_lit("La copia no salió igual al original:")) + " " + u8(rel) + ". " + tr_lit("El mapa quedó donde estaba.");
    }
    return {};
}
std::string enough(const fs::path& where, std::uintmax_t bytes) {
    const auto r = room(where);
    if (!r || *r >= bytes + kSpare) return {};
    const auto mb = [](std::uintmax_t b) { return std::to_string(b >> 20) + " MB"; };
    return std::string(tr_lit("No alcanza el espacio en ese disco. Hace falta:")) + " " + mb(bytes + kSpare) + ". " + tr_lit("Libre:") + " " + mb(*r) + ".";
}
const char* kChanged() { return tr_lit("El mapa cambió mientras se copiaba: cerralo en OMSI y en Feditor y probá de nuevo. Quedó donde estaba."); }
const char* kBusy() { return tr_lit("No se pudo mover la carpeta del mapa: cerrá OMSI y lo que la esté usando y probá de nuevo. Quedó donde estaba."); }

} // namespace

// ---- links ----
#ifdef _WIN32
bool is_link(const fs::path& p) {
    WIN32_FIND_DATAW f{};
    const DWORD at = GetFileAttributesW(p.c_str());
    if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_REPARSE_POINT) || !(at & FILE_ATTRIBUTE_DIRECTORY)) return false;
    const HANDLE h = FindFirstFileW(p.c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return f.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT || f.dwReserved0 == IO_REPARSE_TAG_SYMLINK; // (OneDrive's folders have another)
}
std::optional<fs::path> target_of(const fs::path& link) {
    if (!is_link(link)) return std::nullopt;
    const HANDLE h = CreateFileW(link.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return std::nullopt;
    std::vector<unsigned char> b(MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    DWORD got = 0;
    const BOOL ok = DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, nullptr, 0, b.data(), static_cast<DWORD>(b.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok || got < 20) return std::nullopt;
    DWORD tag = 0, flags = 0;
    USHORT off = 0, len = 0;
    std::memcpy(&tag, b.data(), 4), std::memcpy(&off, b.data() + 8, 2), std::memcpy(&len, b.data() + 10, 2);
    std::size_t at = 16;
    if (tag == IO_REPARSE_TAG_SYMLINK) std::memcpy(&flags, b.data() + 16, 4), at = 20;
    if (at + off + len > got) return std::nullopt;
    std::wstring s(len / sizeof(wchar_t), L'\0');
    std::memcpy(s.data(), b.data() + at + off, s.size() * sizeof(wchar_t));
    if (flags & 1) return (link.parent_path() / s).lexically_normal(); // (written from where the link is)
    if (s.rfind(L"\\??\\UNC\\", 0) == 0) s = L"\\\\" + s.substr(8);
    else if (s.rfind(L"\\??\\Volume{", 0) == 0) s = L"\\\\?\\" + s.substr(4);
    else if (s.rfind(L"\\??\\", 0) == 0) s = s.substr(4);
    return s.empty() ? std::nullopt : std::optional<fs::path>(whole(s));
}
std::string make_link(const fs::path& link, const fs::path& to) {
    const fs::path target = whole(to);
    if (there(link)) return tr_lit("Ya hay una carpeta con ese nombre en OMSI.");
    if (!reachable(target)) return std::string(tr_lit("Esa carpeta no existe:")) + " " + u8(target);
    if (!takes_links(link.parent_path())) return tr_lit("El disco de OMSI no permite enlaces a otras carpetas: tiene que tener formato NTFS.");
    std::string why;
    const auto code = [](DWORD e) { return " (" + std::to_string(e) + ")"; };
    if (kind_of_disk(target) == DRIVE_REMOTE || target.wstring().rfind(L"\\\\", 0) == 0) {
        if (!CreateSymbolicLinkW(link.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | 0x2 /* ..._ALLOW_UNPRIVILEGED_CREATE */)) {
            const DWORD e = GetLastError();
            return e == ERROR_PRIVILEGE_NOT_HELD ? std::string(tr_lit("Para usar una carpeta de red, Windows pide el modo de desarrollador o abrir Feditor como administrador. Un disco de esta PC no lo necesita."))
                                                 : tr_lit("Windows no dejó hacer el enlace a esa carpeta.") + code(e);
        }
    } else {
        const std::wstring print = target.wstring(), sub = L"\\??\\" + print;
        const std::size_t text = (sub.size() + 1 + print.size() + 1) * sizeof(wchar_t);
        std::vector<unsigned char> b(16 + text, 0);
        if (b.size() > MAXIMUM_REPARSE_DATA_BUFFER_SIZE) return tr_lit("Esa ruta es demasiado larga.");
        const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
        const USHORT n[5] = {0, static_cast<USHORT>(sub.size() * 2), static_cast<USHORT>((sub.size() + 1) * 2), static_cast<USHORT>(print.size() * 2), static_cast<USHORT>(8 + text)};
        std::memcpy(b.data(), &tag, 4), std::memcpy(b.data() + 4, &n[4], 2), std::memcpy(b.data() + 8, n, 8);
        std::memcpy(b.data() + 16, sub.c_str(), (sub.size() + 1) * 2), std::memcpy(b.data() + 16 + n[2], print.c_str(), (print.size() + 1) * 2);
        if (!CreateDirectoryW(link.c_str(), nullptr)) return tr_lit("Windows no dejó hacer el enlace a esa carpeta.") + code(GetLastError());
        const HANDLE h = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        DWORD got = 0, e = 0;
        if (h == INVALID_HANDLE_VALUE) e = GetLastError();
        else {
            if (!DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, b.data(), static_cast<DWORD>(b.size()), nullptr, 0, &got, nullptr)) e = GetLastError();
            CloseHandle(h);
        }
        if (e) {
            RemoveDirectoryW(link.c_str()); // (empty: it was just made)
            return tr_lit("Windows no dejó hacer el enlace a esa carpeta.") + code(e);
        }
    }
    std::error_code ec; // (a letter made with "subst", say, is not there for a junction)
    if (fs::equivalent(link, target, ec) && !ec) return {};
    drop_link(link);
    return tr_lit("El enlace no llega a esa carpeta. Elegí otra.");
}
bool drop_link(const fs::path& link) { return is_link(link) && RemoveDirectoryW(link.c_str()) != 0; }
#else
bool is_link(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_symlink(fs::symlink_status(p, ec))) return false;
    const auto st = fs::status(p, ec);
    return fs::is_directory(st) || st.type() == fs::file_type::not_found;
}
std::optional<fs::path> target_of(const fs::path& link) {
    std::error_code ec;
    if (!is_link(link)) return std::nullopt;
    const auto t = fs::read_symlink(link, ec);
    if (ec) return std::nullopt;
    return whole(t.is_absolute() ? t : link.parent_path() / t);
}
std::string make_link(const fs::path& link, const fs::path& to) {
    std::error_code ec;
    if (there(link)) return tr_lit("Ya hay una carpeta con ese nombre en OMSI.");
    if (!reachable(to)) return std::string(tr_lit("Esa carpeta no existe:")) + " " + u8(to);
    fs::create_directory_symlink(whole(to), link, ec);
    return ec ? ec.message() : std::string();
}
bool drop_link(const fs::path& link) {
    std::error_code ec;
    return is_link(link) && fs::remove(link, ec);
}
#endif

bool reachable(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_directory(fs::status(p, ec))) return false;
    const fs::directory_iterator it(p, ec);
    return !ec;
}

void each_file(const fs::path& dir, const std::function<void(const fs::directory_entry&)>& file, const std::function<void(const fs::path&)>& lost) {
    std::set<std::string> been;
    const std::function<void(const fs::path&, int)> go = [&](const fs::path& d, int deep) {
        std::error_code ec;
        fs::directory_iterator it(d, ec), end;
        if (ec || deep > 40) {
            if (lost) lost(d);
            return;
        }
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code e;
            const auto p = it->path();
            const auto st = fs::status(p, e);
            if (is_link(p)) {
                if (!reachable(p)) {
                    if (lost) lost(p);
                } else if (been.insert(key_of(real_of(p))).second) go(p, deep + 1);
            } else if (fs::is_directory(st)) go(p, deep + 1);
            else if (fs::is_regular_file(st)) file(*it);
        }
        if (ec && lost) lost(d);
    };
    std::error_code ec;
    if (fs::exists(dir, ec) || is_link(dir)) been.insert(key_of(real_of(dir))), go(dir, 0);
}
std::uintmax_t bytes_of(const fs::path& dir) {
    std::uintmax_t n = 0;
    each_file(dir, [&](const fs::directory_entry& e) {
        std::error_code ec;
        if (const auto s = fs::file_size(e.path(), ec); !ec) n += s;
    });
    return n;
}
std::vector<fs::path> missing(const fs::path& root) {
    std::vector<fs::path> v;
    std::error_code ec;
    for (fs::directory_iterator it(root / "maps", ec), end; !ec && it != end; it.increment(ec))
        if (is_link(it->path()) && !reachable(it->path())) v.push_back(it->path());
    return v;
}

// ---- where new maps go ----
fs::path home(const fs::path& root) {
    std::lock_guard lk(g_notes_mu);
    return read_notes(root).home;
}
bool set_home(const fs::path& root, const fs::path& dir) {
    std::lock_guard lk(g_notes_mu);
    auto n = read_notes(root);
    n.home = dir.empty() ? fs::path() : whole(dir);
    return write_notes(root, n);
}
std::string problem(const fs::path& root, const fs::path& dir) {
    if (!dir.is_absolute() || !reachable(dir)) return std::string(tr_lit("Esa carpeta no está, o su disco no está conectado:")) + " " + u8(dir);
    if (inside(real_of(dir), real_of(root))) return tr_lit("Esa carpeta está dentro de la de OMSI: elegí una de afuera.");
#ifdef _WIN32
    if (!takes_links(root / "maps")) return tr_lit("El disco de OMSI no permite enlaces a otras carpetas: tiene que tener formato NTFS.");
#endif
    // (the only way to know whether it can be written in)
    const auto probe = dir / (".feditor_prueba_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    if (!fs::create_directory(probe, ec) || ec) return tr_lit("En esa carpeta no se puede escribir: elegí otra.");
    fs::remove(probe, ec);
    return {};
}
std::string hint(const fs::path& root, const fs::path& dir) {
#ifdef _WIN32
    const UINT k = kind_of_disk(dir);
    if (k == DRIVE_REMOVABLE) return tr_lit("Es un disco que se puede sacar: sin él, sus mapas no están.");
    if (k == DRIVE_REMOTE) return tr_lit("Es una carpeta de red: Windows pide el modo de desarrollador o abrir Feditor como administrador, y el mapa puede andar lento.");
#endif
    if (same_disk(root, dir)) return tr_lit("Está en el mismo disco que OMSI: no ahorra espacio.");
    return {};
}
std::optional<std::uintmax_t> room(const fs::path& dir) {
    std::error_code ec;
    fs::path d = dir;
    while (!fs::exists(d, ec) && d.has_relative_path()) d = d.parent_path(); // (one that is yet to be made)
    const auto s = fs::space(d, ec);
    return ec ? std::nullopt : std::optional<std::uintmax_t>(s.available);
}

static bool place(const fs::path& root, const fs::path& link, const fs::path& real, std::string& why) {
    std::error_code ec;
    const bool had = fs::exists(real.parent_path(), ec);
    fs::create_directories(real, ec);
    if (ec) return why = tr_lit("En esa carpeta no se puede escribir: elegí otra."), false;
    fs::create_directories(link.parent_path(), ec);
    if (!remember(root, real)) why = tr_lit("No se pudo escribir en la carpeta de OMSI.");
    else why = make_link(link, real);
    if (why.empty()) return true;
    forget(root, real);
    fs::remove(real, ec); // (empty, both of them)
    if (!had) fs::remove(real.parent_path(), ec);
    return false;
}
bool prepare(const fs::path& root, const fs::path& live, std::string& why) {
    const auto to = home(root);
    if (to.empty() || there(live)) return true;
    why = problem(root, to);
    return why.empty() && place(root, live, free_name(to, live.filename()), why);
}
void beside(const fs::path& root, const fs::path& live, const fs::path& copy) {
    const auto t = target_of(live);
    if (is_link(copy) && !reachable(copy)) drop_link(copy);
    if (!t || there(copy) || same_disk(root, *t)) return;
    std::string why; // (it cannot be: the copy is made where it always was)
    (void)place(root, copy, free_name(t->parent_path() / kEditing, copy.filename()), why);
}

// ---- deleting ----
std::vector<fs::path> remove_tree(const fs::path& root, const fs::path& p, std::error_code& ec) {
    std::vector<fs::path> left;
    ec.clear();
    const std::function<void(const fs::path&, int)> links_of = [&](const fs::path& dir, int deep) {
        const auto one = [&](const fs::path& link) {
            const auto t = target_of(link);
            const bool gone = t && !reachable(link);
            if (t && !gone && ours(root, *t) && *t != t->root_path() && !inside(real_of(root), *t)) {
                if (deep < 8) links_of(*t, deep + 1);
                std::error_code e;
                fs::remove_all(*t, e);
                if (e) { // (the link stays, for another try)
                    if (!ec) ec = e;
                    return;
                }
                forget(root, *t);
                if (t->parent_path().filename() == kEditing) fs::remove(t->parent_path(), e); // (only when empty)
            } else if (t) left.push_back(*t);
            if (!drop_link(link) && !ec) ec = std::make_error_code(std::errc::device_or_resource_busy);
        };
        if (is_link(dir)) return one(dir);
        std::vector<fs::path> links;
        const std::function<void(const fs::path&)> go = [&](const fs::path& d) {
            std::error_code e;
            for (fs::directory_iterator it(d, e), end; !e && it != end; it.increment(e)) {
                std::error_code e2;
                if (is_link(it->path())) links.push_back(it->path());
                else if (fs::is_directory(fs::symlink_status(it->path(), e2))) go(it->path());
            }
        };
        go(dir);
        for (const auto& l : links) one(l);
    };
    links_of(p, 0);
    if (!ec && there(p)) fs::remove_all(p, ec);
    return left;
}

// ---- moving ----
std::string move_out(const fs::path& root, const fs::path& live, const fs::path& to, Progress& p) {
    std::lock_guard lk(g_moving);
    if (is_link(live)) return tr_lit("Ese mapa ya está en otra carpeta.");
    if (auto why = problem(root, to); !why.empty()) return why;
    Listing before, after;
    std::set<fs::path> dirs, dirs2;
    std::uintmax_t bytes = 0, bytes2 = 0;
    std::string why;
    std::error_code ec;
    if (!list_of(live, before, dirs, bytes, why)) return why;
    if (why = enough(to, bytes); !why.empty()) return why;
    const auto away = root / ".feditor" / kMoving / live.filename();
    if (there(away)) return std::string(tr_lit("Quedó el original de otra mudanza de este mapa. Borralo desde «Liberar espacio en el disco»:")) + " " + u8(away);
    const auto real = free_name(to, live.filename());
    fs::path part = real;
    part += ".copiando";
    why = copy_checked(live, part, before, dirs, bytes, p);
    if (why.empty() && (!list_of(live, after, dirs2, bytes2, why) || after != before || dirs2 != dirs)) why = kChanged();
    if (why.empty() && !move_dir(part, real)) why = kBusy();
    if (!why.empty()) return fs::remove_all(part, ec), why;
    const auto undo = [&](std::string w) {
        forget(root, real);
        fs::remove_all(real, ec);
        return w;
    };
    if (!remember(root, real)) return undo(tr_lit("No se pudo escribir en la carpeta de OMSI."));
    fs::create_directories(away.parent_path(), ec);
    if (!move_dir(live, away)) return undo(kBusy());
    why = make_link(live, real);
    if (why.empty() && (!list_of(live, after, dirs2, bytes2, why) || after.size() != before.size() || bytes2 != bytes)) {
        drop_link(live);
        why = tr_lit("El enlace no llega a esa carpeta. Elegí otra.");
    }
    if (!why.empty()) {
        if (!move_dir(away, live)) return why + " " + tr_lit("El mapa entero está en:") + " " + u8(away); // (recover puts it back)
        return undo(why);
    }
    fs::remove_all(away, ec);
    if (there(away)) p.left = away;
    else fs::remove(away.parent_path(), ec);
    p.at = 1.f;
    return {};
}
std::string bring_back(const fs::path& root, const fs::path& live, Progress& p) {
    std::lock_guard lk(g_moving);
    const auto real = target_of(live);
    if (!real) return tr_lit("Ese mapa ya está en la carpeta de OMSI.");
    if (!reachable(live)) return std::string(tr_lit("Esa carpeta no está, o su disco no está conectado:")) + " " + u8(*real);
    Listing before, after;
    std::set<fs::path> dirs, dirs2;
    std::uintmax_t bytes = 0, bytes2 = 0;
    std::string why;
    std::error_code ec;
    if (!list_of(live, before, dirs, bytes, why)) return why;
    if (why = enough(root, bytes); !why.empty()) return why;
    const auto away = root / ".feditor" / kMoving / live.filename();
    if (there(away)) return std::string(tr_lit("Quedó el original de otra mudanza de este mapa. Borralo desde «Liberar espacio en el disco»:")) + " " + u8(away);
    fs::path name = kComing;
    name += live.filename();
    const auto part = away.parent_path() / name;
    fs::remove_all(part, ec);
    why = copy_checked(live, part, before, dirs, bytes, p);
    if (why.empty() && (!list_of(live, after, dirs2, bytes2, why) || after != before || dirs2 != dirs)) why = kChanged();
    if (why.empty() && !move_dir(part, away)) why = kBusy();
    if (!why.empty()) return fs::remove_all(part, ec), why;
    if (!drop_link(live)) return fs::remove_all(away, ec), std::string(kBusy());
    if (!move_dir(away, live)) { // (if the link cannot be made again either, recover puts the copy in its place)
        if (make_link(live, *real).empty()) fs::remove_all(away, ec);
        return kBusy();
    }
    fs::remove(away.parent_path(), ec);
    if (ours(root, *real)) {
        fs::remove_all(*real, ec);
        if (there(*real)) p.left = *real;
        else forget(root, *real);
    } else p.left = *real;
    p.at = 1.f;
    return {};
}
void recover(const fs::path& root) {
    const std::unique_lock lk(g_moving, std::try_to_lock);
    if (!lk) return; // (one is under way here)
    std::error_code ec;
    std::vector<fs::path> v;
    for (fs::directory_iterator it(root / ".feditor" / kMoving, ec), end; !ec && it != end; it.increment(ec))
        if (u8(it->path().filename()).rfind(kComing, 0) != 0) v.push_back(it->path());
    for (const auto& d : v)
        if (!there(root / "maps" / d.filename())) fs::rename(d, root / "maps" / d.filename(), ec);
}

} // namespace omsi::map::elsewhere
