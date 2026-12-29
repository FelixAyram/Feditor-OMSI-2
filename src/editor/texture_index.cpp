#include "editor/texture_index.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <mutex>
#include <thread>

namespace omsi::editor {
namespace {
std::mutex g_mx;
std::vector<TextureEntry> g_all;
std::atomic<bool> g_started{false};
std::atomic<bool> g_ready{false};
std::atomic<unsigned> g_gen{0};

std::string utf8(const std::filesystem::path& p) {
    try {
        const auto u = p.u8string();
        return std::string(reinterpret_cast<const char*>(u.data()), u.size());
    } catch (const std::exception&) {
        return {};
    }
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool is_picture(const std::filesystem::path& p) {
    const auto e = lower(utf8(p.extension()));
    return e == ".bmp" || e == ".png" || e == ".dds" || e == ".tga" || e == ".jpg" || e == ".jpeg";
}
TextureEntry make_entry(const std::filesystem::path& p, const std::filesystem::path& root) {
    TextureEntry t;
    t.path = p;
    t.label = utf8(p.filename());
    std::error_code ec;
    const auto rel = root.empty() ? p.filename() : p.lexically_relative(root);
    t.key = lower(utf8(rel));
    return t;
}
} // namespace

void texture_index_start(const std::filesystem::path& root) {
    if (root.empty() || g_started.exchange(true)) return;
    std::thread([root] {
        const auto by_name = [](const TextureEntry& a, const TextureEntry& b) { return a.label < b.label; };
        // Last session's list first: a search answers at once while the disk is read again.
        const auto cache = root / ".feditor" / "texture_index.txt";
        {
            std::vector<TextureEntry> old;
            std::ifstream in(cache, std::ios::binary);
            std::string line;
            while (std::getline(in, line))
                if (!line.empty()) old.push_back(make_entry(root / std::filesystem::path(reinterpret_cast<const char8_t*>(line.c_str())), root));
            if (!old.empty()) {
                std::lock_guard lk(g_mx);
                g_all = std::move(old);
                ++g_gen;
            }
        }
        // One job per folder, several at once.
        std::vector<std::filesystem::path> jobs;
        std::vector<TextureEntry> all;
        for (const char* sub : {"Texture", "Sceneryobjects", "Splines"}) {
            std::vector<std::filesystem::path> dirs;
            std::vector<TextureEntry> files;
            texture_index_list(root / sub, dirs, files);
            jobs.insert(jobs.end(), dirs.begin(), dirs.end());
            for (auto& f : files) all.push_back(make_entry(f.path, root));
        }
        std::atomic<std::size_t> next{0};
        std::mutex mx;
        const bool first_time = g_gen == 0;
        auto work = [&] {
            for (;;) {
                const std::size_t j = next++;
                if (j >= jobs.size()) return;
                std::vector<TextureEntry> found;
                std::error_code ec;
                std::filesystem::recursive_directory_iterator it(
                    jobs[j], std::filesystem::directory_options::skip_permission_denied, ec);
                const std::filesystem::recursive_directory_iterator end;
                while (!ec && it != end) {
                    try {
                        std::error_code fe;
                        if (is_picture(it->path()) && !it->is_directory(fe)) found.push_back(make_entry(it->path(), root));
                    } catch (const std::exception&) {
                    }
                    it.increment(ec);
                }
                if (first_time && !found.empty()) { // no list yet: what is read so far can be searched already
                    std::lock_guard lk(g_mx);
                    g_all.insert(g_all.end(), found.begin(), found.end());
                    ++g_gen;
                }
                std::lock_guard lk(mx);
                for (auto& t : found) all.push_back(std::move(t));
            }
        };
        std::vector<std::thread> pool;
        for (int i = 0; i < 6; ++i) pool.emplace_back(work);
        for (auto& t : pool) t.join();
        std::sort(all.begin(), all.end(), by_name);
        {
            std::error_code ec;
            std::filesystem::create_directories(cache.parent_path(), ec);
            std::ofstream out(cache, std::ios::binary | std::ios::trunc);
            for (const auto& t : all) out << utf8(t.path.lexically_relative(root)) << '\n';
        }
        {
            std::lock_guard lk(g_mx);
            g_all = std::move(all);
        }
        ++g_gen;
        g_ready = true;
    }).detach();
}

bool texture_index_ready() { return g_ready; }
unsigned texture_index_generation() { return g_gen; }

std::vector<TextureEntry> texture_index_search(const std::string& words, std::size_t limit) {
    std::vector<std::string> w;
    std::string cur;
    for (const char c : lower(words) + " ") {
        if (c == ' ') {
            if (!cur.empty()) w.push_back(std::move(cur));
            cur.clear();
        } else {
            cur += c == '/' ? '\\' : c;
        }
    }
    std::vector<TextureEntry> first, rest;
    if (w.empty()) return first;
    std::lock_guard lk(g_mx);
    for (const auto& t : g_all) {
        bool ok = true;
        for (const auto& s : w)
            if (t.key.find(s) == std::string::npos) {
                ok = false;
                break;
            }
        if (!ok) continue;
        const auto slash = t.key.find_last_of('\\');
        const bool starts = t.key.compare(slash == std::string::npos ? 0 : slash + 1, w[0].size(), w[0]) == 0;
        (starts ? first : rest).push_back(t);
    }
    // The folders are read by several threads: always the same order, and the season copies (snow...) after the normal ones.
    const auto season = [](const TextureEntry& t) {
        for (const char* f : {"\\winter", "\\spring", "\\summer", "\\autumn", "\\herbst", "\\fr\xc3\xbchling"})
            if (t.key.find(f) != std::string::npos) return true;
        return false;
    };
    for (auto* v : {&first, &rest})
        std::sort(v->begin(), v->end(), [&](const TextureEntry& a, const TextureEntry& b) {
            const bool sa = season(a), sb = season(b);
            return sa != sb ? sb : a.key < b.key;
        });
    if (first.size() > limit) first.resize(limit);
    for (auto& t : rest) {
        if (first.size() >= limit) break;
        first.push_back(std::move(t));
    }
    return first;
}

void texture_index_list(const std::filesystem::path& dir, std::vector<std::filesystem::path>& dirs,
                        std::vector<TextureEntry>& files) {
    dirs.clear();
    files.clear();
    std::error_code ec;
    std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::directory_iterator end;
    while (!ec && it != end) {
        try {
            std::error_code fe;
            if (it->is_directory(fe)) dirs.push_back(it->path());
            else if (is_picture(it->path())) files.push_back(make_entry(it->path(), {}));
        } catch (const std::exception&) {
        }
        it.increment(ec);
    }
    std::sort(dirs.begin(), dirs.end());
    std::sort(files.begin(), files.end(), [](const TextureEntry& a, const TextureEntry& b) { return a.label < b.label; });
}
} // namespace omsi::editor
