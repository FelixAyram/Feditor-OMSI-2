#include "omsi/utf8_win32.hpp"
#include "ui/map_objects.hpp"

#include "omsi/options.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string_view>
#include <thread>
#include <unordered_map>

namespace omsi::ui::map_objects {
namespace {

namespace fs = std::filesystem;

std::string utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>((std::max)(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// OMSI's text files: UTF-16 with its mark, UTF-8 with its mark, or the Windows code page
std::wstring read_text(const fs::path& p, std::size_t max = static_cast<std::size_t>(-1)) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::string b;
    if (max == static_cast<std::size_t>(-1)) {
        b.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    } else {
        b.resize(max);
        f.read(b.data(), static_cast<std::streamsize>(max));
        b.resize(static_cast<std::size_t>(f.gcount()));
    }
    const auto at = [&](std::size_t i) { return i < b.size() ? static_cast<unsigned char>(b[i]) : 0u; };
    std::wstring w;
    if (at(0) == 0xFF && at(1) == 0xFE) {
        w.resize((b.size() - 2) / 2);
        if (!w.empty()) std::memcpy(w.data(), b.data() + 2, w.size() * 2);
        return w;
    }
    const bool u8 = at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF;
    const char* s = b.data() + (u8 ? 3 : 0);
    const int len = static_cast<int>(b.size() - (u8 ? 3 : 0));
    if (len <= 0) return w;
    const int n = MultiByteToWideChar(u8 ? CP_UTF8 : omsi::text_page(), 0, s, len, nullptr, 0);
    w.resize(static_cast<std::size_t>((std::max)(0, n)));
    if (n > 0) MultiByteToWideChar(u8 ? CP_UTF8 : omsi::text_page(), 0, s, len, w.data(), n);
    return w;
}

std::wstring_view trim(std::wstring_view s) {
    const auto sp = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\0'; };
    while (!s.empty() && sp(s.front())) s.remove_prefix(1);
    while (!s.empty() && sp(s.back())) s.remove_suffix(1);
    return s;
}

std::wstring lower(std::wstring_view s) {
    std::wstring o(s);
    for (auto& c : o) c = static_cast<wchar_t>(std::towlower(c));
    return o;
}

// f(tag, value, k): the k-th line that is not empty after each [tag]
template <class F>
void walk(std::wstring_view text, F&& f) {
    std::wstring tag;
    int k = 0;
    while (!text.empty()) {
        const auto nl = text.find(L'\n');
        const auto t = trim(text.substr(0, nl));
        text = nl == std::wstring_view::npos ? std::wstring_view{} : text.substr(nl + 1);
        if (t.empty()) continue;
        if (t.size() > 2 && t.front() == L'[' && t.back() == L']') {
            tag = lower(t);
            k = 0;
            continue;
        }
        if (!tag.empty()) f(tag, t, k++);
    }
}

// which value of a block of a tile is its file (-1: none)
int path_field(const std::wstring& tag, bool spline) {
    if (spline) return tag == L"[spline]" || tag == L"[spline_h]" ? 1 : -1;
    if (tag == L"[object]" || tag == L"[attachobj]" || tag == L"[splineattachement]" || tag == L"[splineattachment]") return 1;
    if (tag == L"[splineattachement_repeater]" || tag == L"[splineattachment_repeater]") return 3;
    return -1;
}

std::vector<fs::path> tiles_of(const fs::path& dir) {
    std::vector<fs::path> out;
    walk(read_text(dir / "global.cfg"), [&](const std::wstring& tag, std::wstring_view v, int k) {
        if (tag == L"[map]" && k == 2) out.push_back(dir / fs::path(std::wstring(v)));
    });
    return out;
}

std::vector<Item> read_used_counted(const fs::path& root, const fs::path& dir, bool spline, std::atomic<int>* done,
                                    std::atomic<int>* total, const std::atomic<bool>* stop) {
    const auto tiles = tiles_of(dir);
    if (total) total->store(static_cast<int>(tiles.size()));
    const std::wstring ext = spline ? L".sli" : L".sco";
    std::unordered_map<std::wstring, std::size_t> seen;
    std::vector<Item> out;
    std::vector<std::wstring> rel;
    for (const auto& t : tiles) {
        if (stop && stop->load()) return {};
        walk(read_text(t), [&](const std::wstring& tag, std::wstring_view v, int k) {
            if (path_field(tag, spline) != k) return;
            auto key = lower(v);
            std::replace(key.begin(), key.end(), L'/', L'\\');
            if (key.size() <= ext.size() || key.compare(key.size() - ext.size(), ext.size(), ext) != 0) return;
            const auto [it, fresh] = seen.emplace(std::move(key), out.size());
            if (fresh) {
                out.emplace_back();
                rel.emplace_back(v);
            }
            ++out[it->second].count;
        });
        if (done) done->fetch_add(1);
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (stop && stop->load()) return {};
        const fs::path r(rel[i]);
        auto& o = out[i];
        o.path = (r.is_absolute() ? r : root / r).lexically_normal();
        o.name = utf8(r.filename().native());
        o.where = utf8(r.parent_path().native());
        o.missing = GetFileAttributesW(o.path.c_str()) == INVALID_FILE_ATTRIBUTES;
    }
    std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) {
        if (a.missing != b.missing) return b.missing;
        const int c = _stricmp(a.name.c_str(), b.name.c_str());
        return c != 0 ? c < 0 : a.where < b.where;
    });
    return out;
}

struct MapsJob {
    std::mutex mu;
    std::vector<MapRow> rows;
    std::atomic<bool> done{false};
};

struct UsedJob {
    fs::path dir;
    bool spline = false;
    std::atomic<int> tiles_done{0}, tiles{0};
    std::atomic<bool> stop{false}, done{false};
    std::shared_ptr<const std::vector<Item>> items; // written before `done`
};

} // namespace

std::vector<Item> read_used(const fs::path& omsi_root, const fs::path& map_dir, bool spline) {
    return read_used_counted(omsi_root, map_dir, spline, nullptr, nullptr, nullptr);
}

Maps maps(const fs::path& omsi_root, bool again) {
    static std::shared_ptr<MapsJob> s_job;
    static fs::path s_root;
    if (!omsi_root.empty() && (!s_job || s_root != omsi_root || (again && s_job->done.load()))) {
        s_root = omsi_root;
        s_job = std::make_shared<MapsJob>();
        std::thread([job = s_job, dir = omsi_root / "maps"] {
            std::error_code ec;
            for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code e2;
                if (!fs::is_directory(it->path(), e2)) continue; // (a link to another disk as well)
                const auto folder = it->path().filename().native();
                const auto lf = lower(folder);
                if (lf.size() > 7 && lf.compare(lf.size() - 7, 7, L"_actual") == 0) continue; // (the editor's working copies)
                const auto text = read_text(it->path() / "global.cfg", 16384);
                if (text.empty()) continue;
                MapRow r{it->path(), {}, utf8(folder)};
                std::string plain;
                walk(text, [&](const std::wstring& tag, std::wstring_view v, int k) {
                    if (k != 0) return;
                    if (tag == L"[friendlyname]" && r.name.empty()) r.name = utf8(v);
                    if (tag == L"[name]" && plain.empty()) plain = utf8(v);
                });
                if (r.name.empty()) r.name = plain.empty() ? r.folder : plain;
                std::lock_guard<std::mutex> lk(job->mu);
                const auto pos = std::lower_bound(job->rows.begin(), job->rows.end(), r, [](const MapRow& a, const MapRow& b) {
                    return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
                });
                job->rows.insert(pos, std::move(r));
            }
            job->done.store(true);
        }).detach();
    }
    Maps m;
    if (!s_job) return m;
    std::lock_guard<std::mutex> lk(s_job->mu);
    m.rows = s_job->rows;
    m.reading = !s_job->done.load();
    return m;
}

Used used_by(const fs::path& omsi_root, const fs::path& map_dir, bool spline) {
    static std::vector<std::shared_ptr<UsedJob>> s_jobs; // the last ones, so going back to a map is at once
    for (const auto& j : s_jobs) {
        if (j->dir != map_dir || j->spline != spline || j->stop.load()) continue;
        Used u;
        u.done = j->tiles_done.load();
        u.total = j->tiles.load();
        if (j->done.load()) u.items = j->items;
        return u;
    }
    // (only the map looked at is read: one that was left half way stops)
    for (const auto& j : s_jobs)
        if (!j->done.load()) j->stop.store(true);
    std::erase_if(s_jobs, [](const auto& j) { return j->stop.load(); });
    if (s_jobs.size() >= 6) s_jobs.erase(s_jobs.begin());
    auto job = std::make_shared<UsedJob>();
    job->dir = map_dir;
    job->spline = spline;
    s_jobs.push_back(job);
    std::thread([job, omsi_root] {
        job->items = std::make_shared<const std::vector<Item>>(
            read_used_counted(omsi_root, job->dir, job->spline, &job->tiles_done, &job->tiles, &job->stop));
        job->done.store(true);
    }).detach();
    return {};
}

} // namespace omsi::ui::map_objects
