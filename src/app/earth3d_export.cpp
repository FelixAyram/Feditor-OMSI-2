#include "earth3d_export.hpp"

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"
#include "omsi/updater.hpp"
#include "omsi/utf8_win32.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace omsi::app::earth3d {
namespace {

namespace fs = std::filesystem;
using Kind = ExportState::Kind;

constexpr const wchar_t* kTmp = L".feditor_tmp"; // files are written under this name and renamed at the end

constexpr const char* kNotice =
    "# The 3D mesh and its images belong to Google and its data providers (Google Earth / Google Maps).\n"
    "# Personal and educational use only, as a reference. Do NOT redistribute, sell or include it in published maps.\n"
    "# La malla 3D y sus imagenes son de Google y sus proveedores. Solo uso personal y educativo, como referencia.\n"
    "# NO redistribuir, vender ni incluir en mapas publicados. Exportacion no oficial, sin relacion con Google.\n";

std::string part_no(std::size_t i) {
    char b[24];
    std::snprintf(b, sizeof(b), "%04zu", i + 1);
    return b;
}

fs::path photo_dir(const fs::path& folder, const std::string& name) { return folder / (name + "_fotos"); }

void put(std::string& s, double v, int decimals) {
    char b[64];
    const auto r = std::to_chars(b, b + sizeof(b), v, std::chars_format::fixed, decimals);
    s.append(b, r.ptr);
}

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) out = p;
    CoTaskMemFree(p);
    return out;
}

fs::path star_file() {
    const auto base = known_folder(FOLDERID_LocalAppData);
    return base.empty() ? fs::path{} : base / L"OMSI_F4" / L"g3_export_star.txt";
}

int read_stars() {
    try {
        // (the time in the address: no stale copy from a cache on the way)
        const std::string url = std::string("https://api.github.com/repos/") + omsi::updater::kRepo + "?t=" +
                                std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        const auto r = omsi::http::http_get(std::wstring(url.begin(), url.end()),
                                            L"Accept: application/vnd.github+json\r\nCache-Control: no-cache\r\nPragma: no-cache\r\n");
        if (r.status != 200) return -1;
        const std::string b(r.body.begin(), r.body.end());
        const std::string key = "\"stargazers_count\"";
        auto p = b.find(key);
        if (p == std::string::npos) return -1;
        p += key.size();
        while (p < b.size() && (b[p] == ':' || b[p] == ' ')) ++p;
        int v = -1;
        const auto res = std::from_chars(b.data() + p, b.data() + b.size(), v);
        return res.ec == std::errc{} && v >= 0 ? v : -1;
    } catch (...) {
        return -1;
    }
}

} // namespace

// ---- export ----
Exporter::~Exporter() {
    stop_ = true;
    if (th_.joinable()) th_.join();
}

ExportState Exporter::state() const {
    std::lock_guard lk(mu_);
    return st_;
}

bool Exporter::start(ExportJob job) {
    if (state().kind == Kind::Running) return false;
    if (th_.joinable()) th_.join();
    stop_ = false;
    {
        std::lock_guard lk(mu_);
        st_ = {};
        st_.kind = Kind::Running;
        st_.parts = job.parts.size();
        st_.folder = job.folder;
    }
    th_ = std::thread([this, j = std::move(job)] { run(j); });
    return true;
}

void Exporter::run(const ExportJob& job) {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<fs::path> made;       // final names whose temporary file was written by this export
    std::vector<fs::path> fresh;      // renamed ones that did not exist before
    bool made_folder = false, made_photos = false;
    const fs::path photos = photo_dir(job.folder, job.name);
    std::size_t verts = 0, tris = 0, no_photo = 0;
    std::string detail;
    Kind result = Kind::Failed;

    auto tmp_of = [](const fs::path& p) { return fs::path(p.native() + kTmp); };
    auto progress = [&](float f) {
        std::lock_guard lk(mu_);
        st_.progress = f;
    };
    auto fail = [&](const fs::path& p) {
        detail = omsi::wide_to_utf8(p.native());
        return Kind::Failed;
    };

    auto work = [&]() -> Kind {
        std::error_code ec;
        made_folder = fs::create_directories(job.folder, ec);
        made_photos = fs::create_directories(photos, ec);
        if (!fs::is_directory(photos, ec)) return fail(photos);

        // Which way round the triangles are: seen from above the ground covers a positive area.
        double up = 0.0;
        for (const auto& p : job.parts)
            for (std::size_t t = 0; t + 2 < p->tris.size(); t += 3) {
                const float *a = &p->xyz[3 * p->tris[t]], *b = &p->xyz[3 * p->tris[t + 1]], *c = &p->xyz[3 * p->tris[t + 2]];
                up += (double(b[0]) - a[0]) * (double(c[1]) - a[1]) - (double(b[1]) - a[1]) * (double(c[0]) - a[0]);
            }
        const bool flip = up < 0.0;

        const fs::path obj = job.folder / (job.name + ".obj"), mtl = job.folder / (job.name + ".mtl");
        made.push_back(obj);
        std::ofstream o(tmp_of(obj), std::ios::binary | std::ios::trunc);
        made.push_back(mtl);
        std::ofstream m(tmp_of(mtl), std::ios::binary | std::ios::trunc);
        if (!o) return fail(obj);
        if (!m) return fail(mtl);
        char h[400];
        std::snprintf(h, sizeof(h),
                      "# Metres, Z up, X east, Y north. Origin = the anchor: map x %.3f y %.3f, lat %.7f lon %.7f; z = map height.\n"
                      "# Import with Up = Z, Forward = Y.\n",
                      job.anchor_x, job.anchor_y, job.lat, job.lon);
        o << kNotice << h << "mtllib " << job.name << ".mtl\n";
        m << kNotice;

        const double r = job.rot_deg * 0.017453292519943295, cs = std::cos(r), sn = std::sin(r);
        std::size_t base = 1; // (OBJ counts from 1 through the whole file)
        std::string s;
        for (std::size_t i = 0; i < job.parts.size(); ++i) {
            if (stop_) return Kind::Cancelled;
            const ExportPart& p = *job.parts[i];
            const std::string no = part_no(i);
            const std::size_t n = p.xyz.size() / 3;

            m << "\nnewmtl g3d_" << no << "\nKa 1 1 1\nKd 1 1 1\nKs 0 0 0\nillum 1\n";
            if (fs::is_regular_file(p.texture, ec)) {
                const fs::path jpg = photos / (no + ".jpg");
                made.push_back(jpg);
                if (!fs::copy_file(p.texture, tmp_of(jpg), fs::copy_options::overwrite_existing, ec) || ec) return fail(jpg);
                m << "map_Kd " << job.name << "_fotos/" << no << ".jpg\n";
            } else {
                ++no_photo;
            }

            s.clear();
            s += "\no g3d_" + no + "\nusemtl g3d_" + no + "\n";
            for (std::size_t k = 0; k < n; ++k) {
                const double x = p.xyz[3 * k], y = p.xyz[3 * k + 1];
                s += "v ";
                put(s, x * cs - y * sn + job.dx, 4);
                s += ' ';
                put(s, x * sn + y * cs + job.dy, 4);
                s += ' ';
                put(s, p.xyz[3 * k + 2] + job.dz, 4);
                s += '\n';
            }
            for (std::size_t k = 0; k < n; ++k) {
                s += "vt ";
                put(s, p.uv[2 * k], 6);
                s += ' ';
                put(s, 1.0 - p.uv[2 * k + 1], 6); // (OBJ: v up)
                s += '\n';
            }
            for (std::size_t t = 0; t + 2 < p.tris.size(); t += 3) {
                s += 'f';
                for (const std::size_t c : {std::size_t{0}, flip ? std::size_t{2} : std::size_t{1}, flip ? std::size_t{1} : std::size_t{2}}) {
                    const std::string v = std::to_string(base + p.tris[t + c]);
                    s += ' ';
                    s += v;
                    s += '/';
                    s += v;
                }
                s += '\n';
            }
            o.write(s.data(), static_cast<std::streamsize>(s.size()));
            if (!o) return fail(obj);
            base += n;
            verts += n;
            tris += p.tris.size() / 3;
            progress(static_cast<float>(i + 1) / static_cast<float>(job.parts.size()));
        }
        o.close();
        m.close();
        if (!o) return fail(obj);
        if (!m) return fail(mtl);
        if (stop_) return Kind::Cancelled;
        // All written: now the real names, the .obj (made[0]) last. An older export stays whole until here.
        for (std::size_t i = made.size(); i-- > 0;) {
            const bool had = fs::exists(made[i], ec);
            fs::rename(tmp_of(made[i]), made[i], ec);
            if (ec) return fail(made[i]);
            if (!had) fresh.push_back(made[i]);
        }
        return Kind::Done;
    };
    try {
        result = work();
    } catch (const std::exception& e) {
        result = Kind::Failed;
        detail = e.what();
    }
    if (result != Kind::Done) { // only what this export wrote; the folders only if it made them and they are empty
        std::error_code ec;
        for (const auto& p : made) fs::remove(tmp_of(p), ec);
        for (const auto& p : fresh) fs::remove(p, ec);
        if (made_photos) fs::remove(photos, ec);
        if (made_folder) fs::remove(job.folder, ec);
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    omsi::log::info("G3_EXPORT parts=" + std::to_string(job.parts.size()) + " verts=" + std::to_string(verts) +
                    " tris=" + std::to_string(tris) + " no_photo=" + std::to_string(no_photo) + " ms=" + std::to_string(ms) +
                    " ok=" + (result == Kind::Done ? "1" : "0") + (result == Kind::Cancelled ? " cancelled" : "") +
                    (detail.empty() ? "" : " error=" + detail));
    std::lock_guard lk(mu_);
    st_.kind = result;
    st_.no_photo = no_photo;
    st_.detail = detail;
}

std::string export_name(const std::string& map_folder) {
    std::string s;
    for (const char c : map_folder) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (ok) s += c;
        else if (!s.empty() && s.back() != '_') s += '_';
        if (s.size() >= 48) break;
    }
    while (!s.empty() && s.back() == '_') s.pop_back();
    return (s.empty() ? std::string("mapa") : s) + "_google3d";
}

bool export_exists(const fs::path& folder, const std::string& name, std::size_t parts) {
    std::error_code ec;
    if (fs::exists(folder / (name + ".obj"), ec) || fs::exists(folder / (name + ".mtl"), ec)) return true;
    for (std::size_t i = 0; i < parts; ++i)
        if (fs::exists(photo_dir(folder, name) / (part_no(i) + ".jpg"), ec)) return true;
    return false;
}

bool path_inside(const fs::path& p, const fs::path& dir) {
    if (p.empty() || dir.empty()) return false;
    auto norm = [](const fs::path& x) {
        std::error_code ec;
        fs::path c = fs::weakly_canonical(x, ec);
        if (ec) c = x.lexically_normal();
        std::wstring w = c.make_preferred().native();
        while (!w.empty() && w.back() == L'\\') w.pop_back();
        CharLowerBuffW(w.data(), static_cast<DWORD>(w.size()));
        return w + L'\\';
    };
    return norm(p).starts_with(norm(dir));
}

std::optional<fs::path> pick_export_folder(void* owner_hwnd) {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<fs::path> out;
    std::error_code ec;
    fs::path def = known_folder(FOLDERID_Documents);
    bool made = false;
    if (!def.empty()) {
        def /= L"Feditor Google 3D";
        made = fs::create_directories(def, ec);
    }
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IShellItem* it = nullptr;
        if (!def.empty() && SUCCEEDED(SHCreateItemFromParsingName(def.c_str(), nullptr, IID_PPV_ARGS(&it)))) {
            d->SetFolder(it);
            it->Release();
            it = nullptr;
        }
        if (SUCCEEDED(d->Show(static_cast<HWND>(owner_hwnd))) && SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = fs::path(p);
                CoTaskMemFree(p);
            }
            it->Release();
        }
        d->Release();
    }
    if (made && (!out || !path_inside(*out, def))) fs::remove(def, ec); // (only goes if empty)
    if (SUCCEEDED(co)) CoUninitialize();
    return out;
}

// ---- star ----
bool star_asked() {
    std::error_code ec;
    const auto f = star_file();
    return !f.empty() && fs::exists(f, ec);
}

void set_star_asked() {
    const auto f = star_file();
    if (f.empty()) return;
    std::error_code ec;
    fs::create_directories(f.parent_path(), ec);
    std::ofstream(f, std::ios::trunc) << "asked=1\n";
}

void StarCount::start(int above) {
    s_ = std::make_shared<S>();
    std::thread([s = s_, above] {
        int v = read_stars();
        if (above >= 0 && v <= above) {
            std::this_thread::sleep_for(std::chrono::seconds(5));
            v = (std::max)(v, read_stars());
        }
        s->value = v;
        s->busy = false;
    }).detach();
}

} // namespace omsi::app::earth3d
