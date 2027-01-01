#include <unordered_map>
#include "omsi/path_utf8.hpp"
#include "omsi/vfs_overlay.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/texture/internal.hpp"
#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "omsi/disk_stats.hpp"
#include "omsi/logger.hpp"
#include "omsi/texture_season.hpp"
#include "omsi/utf8_win32.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace omsi::gfx::dx12 {
namespace {

// ---- the folders' listings. Finding one texture is up to a dozen questions (season folders, .dds or the name as it
// is, beside the model, in the game's own folder), nearly all answered no, and each was a look at the disk: 50-430 ms an
// object on a hard disk, on the main thread. One read of the folder answers them all.
using clk = std::chrono::steady_clock;
struct FolderList {
    std::unordered_map<std::wstring, bool> names; // lower case
    std::uint64_t stamp = 0;                      // when Windows says it last changed; 0: no such folder
    bool readable = true;
    bool tells = true;                            // (stamps_tell)
    std::atomic<clk::rep> looked{0}; // when the stamp was last asked for
};
std::shared_mutex g_folders_mu;
std::unordered_map<std::wstring, std::shared_ptr<FolderList>> g_folders;

std::uint64_t folder_stamp(const std::wstring& dir) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(dir.c_str(), GetFileExInfoStandard, &a) || !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    const std::uint64_t t = (static_cast<std::uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
    return t != 0 ? t : 1u;
}
// (only NTFS and ReFS put a new time on a folder when a file comes into it)
bool stamps_tell(const std::wstring& dir) {
    static std::mutex mu;
    static std::unordered_map<std::wstring, bool> known;
    wchar_t root[MAX_PATH]{};
    if (!GetVolumePathNameW(dir.c_str(), root, MAX_PATH)) return false;
    std::lock_guard<std::mutex> lk(mu);
    if (const auto it = known.find(root); it != known.end()) return it->second;
    wchar_t fs[32]{};
    const bool ok = GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, nullptr, fs, 32) &&
                    (::_wcsicmp(fs, L"NTFS") == 0 || ::_wcsicmp(fs, L"ReFS") == 0);
    known.emplace(root, ok);
    return ok;
}
std::shared_ptr<FolderList> read_folder(const std::wstring& dir) {
    const std::filesystem::path said(dir);
    const texture_detail::MainDiskWatch watch("folder", said);
    auto l = std::make_shared<FolderList>();
    l->stamp = folder_stamp(dir); // (before it is read: what comes meanwhile gives it another one)
    l->looked.store(clk::now().time_since_epoch().count());
    if (l->stamp == 0) return l;
    l->tells = stamps_tell(dir);
    WIN32_FIND_DATAW fd{};
    const HANDLE h = FindFirstFileExW((dir.back() == L'\\' ? dir + L"*" : dir + L"\\*").c_str(), FindExInfoBasic, &fd,
                                      FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        l->readable = false;
        return l;
    }
    do {
        std::wstring n = fd.cFileName;
        CharLowerBuffW(n.data(), static_cast<DWORD>(n.size()));
        l->names.emplace(std::move(n), true);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return l;
}
std::shared_ptr<FolderList> folder_of(const std::wstring& dir, const bool anew) {
    if (!anew) {
        std::shared_lock<std::shared_mutex> lk(g_folders_mu);
        if (const auto it = g_folders.find(dir); it != g_folders.end()) return it->second;
    }
    auto l = read_folder(dir);
    std::unique_lock<std::shared_mutex> lk(g_folders_mu);
    if (g_folders.size() > 20000) g_folders.clear();
    g_folders[dir] = l;
    return l;
}
} // namespace

namespace texture_detail {
MainDiskWatch::~MainDiskWatch() {
    if (std::this_thread::get_id() != omsi::disk_stats::g_main_thread) return;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms <= 3.0) return;
    try {
        omsi::log::warn(std::string("MAIN_DISK ms=") + std::to_string(ms) + " " + what + " " + omsi::path_text(path));
    } catch (...) {
    }
}

bool listed_exists(const std::filesystem::path& path) {
    if (path.empty()) return false;
    if (is_virtual_path(path) || omsi::vfs::active()) return path_exists(path);
    std::wstring p = path.native();
    for (wchar_t& c : p)
        if (c == L'/') c = L'\\';
    if (p.find(L"\\.") != std::wstring::npos || p.find(L"\\\\", 1) != std::wstring::npos) p = std::filesystem::path(p).lexically_normal().native();
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    const auto cut = p.find_last_of(L'\\');
    if (cut == std::wstring::npos || cut == 0 || cut + 1 >= p.size()) return path_exists(path); // (a bare name, a drive)
    CharLowerBuffW(p.data(), static_cast<DWORD>(p.size()));
    const std::wstring name = p.substr(cut + 1);
    std::wstring dir = p.substr(0, cut);
    if (dir.back() == L':') dir += L'\\';
    auto l = folder_of(dir, false);
    if (!l->readable) return path_exists(path);
    if (l->names.count(name)) return true;
    // Not in it: something may have been put there since (a texture the editor has just made).
    const auto now = clk::now().time_since_epoch().count();
    auto was = l->looked.load();
    if (now - was < std::chrono::duration_cast<clk::duration>(std::chrono::milliseconds(50)).count() ||
        !l->looked.compare_exchange_strong(was, now))
        return false;
    const std::uint64_t stamp = folder_stamp(dir);
    if (stamp == l->stamp) return stamp != 0 && !l->tells && path_exists(path);
    l = folder_of(dir, true);
    return l->readable ? l->names.count(name) != 0 : path_exists(path);
}
} // namespace texture_detail

namespace {

bool ieq_ascii_path(const std::filesystem::path& name, const wchar_t* lit) {
    const auto w = name.wstring();
    const auto n = std::wcslen(lit);
    if (w.size() != n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        if (::towlower(w[i]) != ::towlower(lit[i])) return false;
    }
    return true;
}

// .sco/.sli → parent; .o3d → walk up to owner with texture/ (vehicle root, sco dir, …).
std::filesystem::path texture_owner_dir(const std::filesystem::path& base_file_path) {
    const auto dir = base_file_path.parent_path();
    const auto ext = base_file_path.extension().wstring();
    auto is_ext = [&](const wchar_t* e3) {
        return ext.size() == 4 && ext[0] == L'.' && ::towlower(ext[1]) == e3[0] && ::towlower(ext[2]) == e3[1] &&
               ::towlower(ext[3]) == e3[2];
    };
    if (is_ext(L"sco") || is_ext(L"sli")) return dir;

    for (auto p = dir; !p.empty(); p = p.parent_path()) {
        if (texture_detail::listed_exists(p / L"texture")) return p;
        if (ieq_ascii_path(p.filename(), L"model")) return p.parent_path();
        if (!p.has_parent_path() || p.parent_path() == p) break;
    }
    return dir;
}

std::optional<std::filesystem::path> try_one_tex_dir(const std::filesystem::path& tex_dir,
                                                     const std::filesystem::path& filename) {
    if (tex_dir.empty() || filename.empty()) return std::nullopt;
    const auto stem = filename.stem().wstring();
    const auto dds = (tex_dir / (stem + L".dds")).lexically_normal();
    if (texture_detail::listed_exists(dds)) return dds;
    const auto orig = (tex_dir / filename).lexically_normal();
    if (texture_detail::listed_exists(orig)) return orig;
    return std::nullopt;
}

// Albedo resolve: season folders + base texture\. Never texture\night (OMSI nightmaps).
std::optional<std::filesystem::path> try_texture_folder_albedo(const std::filesystem::path& owner_dir,
                                                               const std::filesystem::path& filename,
                                                               bool use_season) {
    if (owner_dir.empty() || filename.empty()) return std::nullopt;
    std::string season;
    if (use_season) {
        std::lock_guard<std::mutex> lk(omsi::gfx::texture_season_mu());
        season = omsi::gfx::texture_season_state().season_dir;
    }
    const auto chain = use_season ? omsi::gfx::season_folder_chain(season) : std::vector<std::string>{};
    for (const wchar_t* folder : {L"texture", L"Texture"}) {
        const auto tex_root = owner_dir / folder;
        for (const auto& sub : chain) {
            if (sub.empty()) continue;
            if (auto hit = try_one_tex_dir(tex_root / sub, filename)) return hit;
        }
        if (auto hit = try_one_tex_dir(tex_root, filename)) return hit;
    }
    return std::nullopt;
}

std::filesystem::path guess_omsi_root(const std::filesystem::path& from) {
    std::filesystem::path p = from;
    for (int i = 0; i < 16; ++i) {
        if (texture_detail::listed_exists(p / "texture") && texture_detail::listed_exists(p / "maps")) return p;
        const auto parent = p.parent_path();
        if (parent.empty() || parent == p) break;
        p = parent;
    }
    return {};
}

// Beside the model or in its own texture folder; then in the game's.
std::optional<std::filesystem::path> resolve_near(const std::filesystem::path& base_file_path, std::string_view texture_name, bool use_season);
std::optional<std::filesystem::path> resolve_in_root(const std::filesystem::path& base_file_path, std::string_view texture_name,
                                                     const std::filesystem::path& omsi_root, bool use_season);

// An answer already given. What was not found is looked for again after a while (out of the listings, so it costs next
// to nothing): it was "no" for the rest of the day for a texture made a moment later.
struct Answers {
    struct One {
        std::optional<std::filesystem::path> hit;
        clk::time_point at;
    };
    std::mutex mu;
    std::unordered_map<std::wstring, One> known;
    bool find(const std::wstring& key, std::optional<std::filesystem::path>& out) {
        std::lock_guard<std::mutex> lk(mu);
        const auto it = known.find(key);
        if (it == known.end() || (!it->second.hit && clk::now() - it->second.at > std::chrono::seconds(2))) return false;
        out = it->second.hit;
        return true;
    }
    void keep(std::wstring key, const std::optional<std::filesystem::path>& hit) {
        std::lock_guard<std::mutex> lk(mu);
        if (known.size() > 300000) known.clear();
        known[std::move(key)] = {hit, clk::now()};
    }
};

// [PERF] The answer per (folder + extension of the base file, texture name, season), and for the game's own folder per
// (root, name, season). The two apart: a worker asked with the root and the main thread, creating the object
// (upload_mesh_gpu), without it - two questions for one answer, and the second one went to the disk after all.
// The name as the West reads its bytes, where Windows' own page is another ("Stra\xDF" "e.bmp" is two Chinese signs in a
// Chinese one). "": it is the same.
std::string western_name(std::string_view name) {
    std::string b(name);
    if (GetACP() == 1252 || std::all_of(b.begin(), b.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) return {};
    if (omsi::is_valid_utf8(b)) { // (a .cfg's, read with Windows' page already: back to its bytes)
        if (GetACP() == CP_UTF8) return {};
        const std::wstring w = omsi::utf8_to_wide(b);
        BOOL bad = FALSE;
        const int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, &bad);
        if (n <= 0 || bad) return {};
        b.resize(static_cast<std::size_t>(n));
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), b.data(), n, nullptr, nullptr);
    }
    std::wstring w(b.size(), L'\0');
    w.resize(static_cast<std::size_t>((std::max)(0, MultiByteToWideChar(1252, 0, b.data(), static_cast<int>(b.size()), w.data(), static_cast<int>(w.size())))));
    return omsi::wide_to_utf8(w);
}

std::optional<std::filesystem::path> resolve_texture_path_named(const std::filesystem::path& base_file_path,
                                                                std::string_view texture_name,
                                                                const std::filesystem::path& omsi_root,
                                                                bool use_season);
std::optional<std::filesystem::path> resolve_texture_path_impl(const std::filesystem::path& base_file_path,
                                                               std::string_view texture_name,
                                                               const std::filesystem::path& omsi_root,
                                                               bool use_season) {
    if (auto hit = resolve_texture_path_named(base_file_path, texture_name, omsi_root, use_season)) return hit;
    if (const auto west = western_name(texture_name); !west.empty()) return resolve_texture_path_named(base_file_path, west, omsi_root, use_season);
    return std::nullopt;
}
std::optional<std::filesystem::path> resolve_texture_path_named(const std::filesystem::path& base_file_path,
                                                                std::string_view texture_name,
                                                                const std::filesystem::path& omsi_root,
                                                                bool use_season) {
    if (texture_name.empty() || base_file_path.empty()) return std::nullopt;
    if (omsi::vfs::active()) {
        if (auto hit = resolve_near(base_file_path, texture_name, use_season)) return hit;
        return resolve_in_root(base_file_path, texture_name, omsi_root, use_season);
    }
    static Answers s_near, s_root;
    std::wstring what(1, L'|'); // name and season
    what.append(texture_name.begin(), texture_name.end());
    what += L'|';
    if (use_season) {
        std::lock_guard<std::mutex> lk(omsi::gfx::texture_season_mu());
        const auto& sd = omsi::gfx::texture_season_state().season_dir;
        what.append(sd.begin(), sd.end());
    } else {
        what += L'-';
    }
    std::wstring key = base_file_path.parent_path().native();
    key += L'|';
    key += base_file_path.extension().native();
    key += what;
    std::optional<std::filesystem::path> out;
    if (!s_near.find(key, out)) {
        out = resolve_near(base_file_path, texture_name, use_season);
        s_near.keep(std::move(key), out);
    }
    if (out) return out;
    // (without a root it is guessed from where the file lies: kept by that folder)
    key = omsi_root.empty() ? L"?" + base_file_path.parent_path().native() : omsi_root.native();
    key += what;
    if (!s_root.find(key, out)) {
        out = resolve_in_root(base_file_path, texture_name, omsi_root, use_season);
        s_root.keep(std::move(key), out);
    }
    return out;
}

std::optional<std::filesystem::path> resolve_near(const std::filesystem::path& base_file_path, std::string_view texture_name,
                                                  const bool use_season) {
    {
        const std::filesystem::path abs = omsi::text_path(texture_name);
        if (abs.is_absolute() && texture_detail::listed_exists(abs)) return abs.lexically_normal();
    }

    const auto rel = texture_detail::texture_path_from_name(texture_name);
    const auto filename = rel.filename();
    if (filename.empty()) return std::nullopt;

    if (auto hit = try_texture_folder_albedo(texture_owner_dir(base_file_path), filename, use_season)) return hit;
    {
        const auto owner = texture_owner_dir(base_file_path);
        const auto beside = (owner / filename).lexically_normal();
        if (texture_detail::listed_exists(beside)) return beside;
        const auto dds = (owner / (filename.stem().wstring() + L".dds")).lexically_normal();
        if (texture_detail::listed_exists(dds)) return dds;
    }
    if (rel.has_parent_path()) {
        if (auto hit = try_texture_folder_albedo(texture_owner_dir(base_file_path), rel, use_season)) return hit;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> resolve_in_root(const std::filesystem::path& base_file_path, std::string_view texture_name,
                                                     const std::filesystem::path& omsi_root, const bool use_season) {
    const auto filename = texture_detail::texture_path_from_name(texture_name).filename();
    if (filename.empty()) return std::nullopt;
    auto root = omsi_root;
    if (root.empty()) root = guess_omsi_root(base_file_path);
    if (!root.empty()) {
        if (auto hit = try_texture_folder_albedo(root, filename, use_season)) return hit;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::filesystem::path> resolve_season_rebind(const std::filesystem::path& current_resolved) {
    if (current_resolved.empty()) return std::nullopt;
    const auto filename = current_resolved.filename();
    if (filename.empty()) return std::nullopt;
    auto dir = current_resolved.parent_path();
    auto is_season_or_night = [](const std::filesystem::path& name) {
        return ieq_ascii_path(name, L"night") || ieq_ascii_path(name, L"Night") ||
               ieq_ascii_path(name, L"Spring") || ieq_ascii_path(name, L"Fall") ||
               ieq_ascii_path(name, L"Winter") || ieq_ascii_path(name, L"WinterSnow") ||
               ieq_ascii_path(name, L"WinterSnowfall") || ieq_ascii_path(name, L"SummerDry") ||
               ieq_ascii_path(name, L"Summer");
    };
    // A night map (texture\night\...) stays: peeled and re-resolved it became the day albedo, and that added at
    // night lit everything up after a month change in the dark.
    if (ieq_ascii_path(dir.filename(), L"night")) return std::nullopt;
    // Peel season so we re-resolve from owner; never pick night for albedo.
    if (is_season_or_night(dir.filename())) dir = dir.parent_path();
    if (ieq_ascii_path(dir.filename(), L"texture") || ieq_ascii_path(dir.filename(), L"Texture")) {
        return try_texture_folder_albedo(dir.parent_path(), filename, true);
    }
    return try_texture_folder_albedo(dir, filename, true);
}

std::optional<std::filesystem::path> resolve_texture_path(const std::filesystem::path& base_file_path,
                                                          std::string_view texture_name,
                                                          const std::filesystem::path& omsi_root) {
    return resolve_texture_path_impl(base_file_path, texture_name, omsi_root, true);
}

std::optional<std::filesystem::path> resolve_texture_path_day(const std::filesystem::path& base_file_path,
                                                              std::string_view texture_name,
                                                              const std::filesystem::path& omsi_root) {
    // Catalog thumbs / fixed previews: base texture\ only (no season, no night).
    return resolve_texture_path_impl(base_file_path, texture_name, omsi_root, false);
}

std::optional<std::filesystem::path> resolve_object_texture(const std::filesystem::path& mesh, const std::filesystem::path& sco,
                                                            std::string_view texture_name) {
    if (auto hit = resolve_texture_path(mesh, texture_name)) return hit;
    if (sco.empty() || texture_name.empty()) return std::nullopt;
    if (auto hit = resolve_texture_path(sco, texture_name)) return hit;
    auto beside = (sco.parent_path() / texture_detail::texture_path_from_name(texture_name)).lexically_normal();
    if (beside.has_filename() && texture_detail::listed_exists(beside)) return beside;
    return std::nullopt;
}

} // namespace omsi::gfx::dx12
