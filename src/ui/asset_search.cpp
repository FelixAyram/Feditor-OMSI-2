#include "ui/asset_search.hpp"

#include "omsi/options.hpp"
#include "omsi/logger.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

namespace omsi::ui::asset_search {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kMaxHits = 600;

std::string to_u8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>((std::max)(n, 0)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring from_u8(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>((std::max)(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// lower case, without accents: a street name with umlauts is found typing it without them
std::wstring fold(const std::wstring& in) {
    bool ascii = true;
    for (const wchar_t c : in)
        if (c >= 0x80) ascii = false;
    if (ascii) {
        std::wstring o = in;
        for (wchar_t& c : o)
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
        return o;
    }
    std::wstring d(in.size() * 4 + 4, L'\0');
    const int n = FoldStringW(MAP_COMPOSITE, in.data(), static_cast<int>(in.size()), d.data(), static_cast<int>(d.size()));
    if (n > 0) d.resize(static_cast<std::size_t>(n));
    else d = in;
    CharLowerBuffW(d.data(), static_cast<DWORD>(d.size()));
    std::wstring o;
    o.reserve(d.size());
    for (const wchar_t c : d) {
        if (c >= 0x300 && c <= 0x36F) continue; // combining accent
        if (c == 0xDF) o += L"ss";
        else if (c == 0x131) o += L'i'; // the Turkish dotless i (the dotted capital is an I with an accent)
        else if (c == 0x142) o += L'l'; // the Polish l with a stroke is no accent either
        else o += c;
    }
    return o;
}

// "D:/Games/OMSI 2/Splines/" and "d:\games\omsi 2\splines" are the same key
std::wstring path_key(const fs::path& p) {
    std::wstring s = p.lexically_normal().native();
    for (wchar_t& c : s)
        if (c == L'/') c = L'\\';
    while (s.size() > 3 && s.back() == L'\\') s.pop_back();
    CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

struct Dir {
    std::int32_t parent = -1;
    std::wstring name; // the root's is empty
    std::int64_t mtime = 0;
    // filled by finish()
    std::wstring rel;
    std::wstring name_f, rel_f;
    std::uint32_t files[2]{0, 0}; // .sco / .sli here and below
};

struct File {
    std::uint32_t dir = 0;
    std::wstring name;
    std::uint64_t size = 0;
    std::int64_t mtime = 0;
    bool spline = false;
    std::wstring name_f;
};

struct Index {
    fs::path root;
    std::wstring key;
    std::vector<Dir> dirs; // parents before children
    std::vector<File> files;

    void finish() {
        for (auto& d : dirs) {
            d.files[0] = d.files[1] = 0;
            if (d.parent >= 0) {
                const auto& p = dirs[static_cast<std::size_t>(d.parent)];
                d.rel = p.rel.empty() ? d.name : p.rel + L"\\" + d.name;
            }
            d.name_f = fold(d.name);
            d.rel_f = fold(d.rel);
        }
        for (auto& f : files) {
            f.name_f = fold(f.name);
            ++dirs[f.dir].files[f.spline ? 1 : 0];
        }
        for (std::size_t i = dirs.size(); i-- > 1;) {
            auto& p = dirs[static_cast<std::size_t>(dirs[i].parent)];
            p.files[0] += dirs[i].files[0];
            p.files[1] += dirs[i].files[1];
        }
    }

    std::int32_t find_dir(const fs::path& p) const {
        const std::wstring k = path_key(p);
        if (k == key) return 0;
        if (key.empty() || k.size() <= key.size() || k.compare(0, key.size(), key) != 0) return -1;
        const std::size_t from = key.back() == L'\\' ? key.size() : key.size() + 1;
        if (k[from - 1] != L'\\') return -1;
        const std::wstring rel = fold(k.substr(from));
        for (std::size_t i = 1; i < dirs.size(); ++i)
            if (dirs[i].rel_f == rel) return static_cast<std::int32_t>(i);
        return -1;
    }
};

fs::path data_dir() { return omsi::options::editor_ui_prefs_path().parent_path(); }

fs::path cache_path(const std::wstring& key) {
    std::uint64_t h = 1469598103934665603ull;
    for (const wchar_t c : key) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ull;
    }
    wchar_t buf[48]{};
    swprintf_s(buf, L"asset_index_%016llx.bin", static_cast<unsigned long long>(h));
    return data_dir() / buf;
}

constexpr char kMagic[8] = {'F', 'A', 'S', 'I', 'D', 'X', '0', '2'};

struct Writer {
    std::string b;
    template <class T>
    void pod(const T& v) {
        b.append(reinterpret_cast<const char*>(&v), sizeof(T));
    }
    void str(const std::wstring& s) {
        const std::size_t n = (std::min)(s.size(), std::size_t{65535});
        pod(static_cast<std::uint16_t>(n));
        b.append(reinterpret_cast<const char*>(s.data()), n * sizeof(wchar_t));
    }
};

struct Reader {
    const std::string& b;
    std::size_t at = 0;
    bool ok = true;
    template <class T>
    T pod() {
        T v{};
        if (at + sizeof(T) > b.size()) {
            ok = false;
            return v;
        }
        std::memcpy(&v, b.data() + at, sizeof(T));
        at += sizeof(T);
        return v;
    }
    std::wstring str() {
        const std::size_t n = pod<std::uint16_t>();
        if (!ok || at + n * sizeof(wchar_t) > b.size()) {
            ok = false;
            return {};
        }
        std::wstring s(n, L'\0');
        std::memcpy(s.data(), b.data() + at, n * sizeof(wchar_t));
        at += n * sizeof(wchar_t);
        return s;
    }
};

void save_index(const Index& ix) {
    Writer w;
    w.b.reserve(ix.files.size() * 64 + ix.dirs.size() * 48);
    w.b.append(kMagic, 8);
    w.str(ix.key);
    w.pod(static_cast<std::uint32_t>(ix.dirs.size()));
    w.pod(static_cast<std::uint32_t>(ix.files.size()));
    for (const auto& d : ix.dirs) {
        w.pod(d.parent);
        w.pod(d.mtime);
        w.str(d.name);
    }
    for (const auto& f : ix.files) {
        w.pod(f.dir);
        w.pod(f.size);
        w.pod(f.mtime);
        w.str(f.name);
    }
    std::error_code ec;
    fs::create_directories(data_dir(), ec);
    const auto p = cache_path(ix.key);
    auto tmp = p;
    tmp += L".tmp";
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return;
        o.write(w.b.data(), static_cast<std::streamsize>(w.b.size()));
        if (!o) return;
    }
    MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::shared_ptr<Index> load_index(const fs::path& root, const std::wstring& key) {
    std::ifstream in(cache_path(key), std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamoff len = in.tellg();
    if (len < 16) return {};
    std::string b(static_cast<std::size_t>(len), '\0');
    in.seekg(0);
    in.read(b.data(), static_cast<std::streamsize>(len));
    if (!in || std::memcmp(b.data(), kMagic, 8) != 0) return {};
    Reader r{b, 8};
    if (r.str() != key) return {};
    const auto nd = r.pod<std::uint32_t>();
    const auto nf = r.pod<std::uint32_t>();
    if (!r.ok || nd == 0 || nd > b.size() || nf > b.size()) return {};
    auto ix = std::make_shared<Index>();
    ix->root = root;
    ix->key = key;
    ix->dirs.reserve(nd);
    ix->files.reserve(nf);
    for (std::uint32_t i = 0; i < nd && r.ok; ++i) {
        Dir d;
        d.parent = r.pod<std::int32_t>();
        d.mtime = r.pod<std::int64_t>();
        d.name = r.str();
        const bool good = i == 0 ? d.parent == -1 : (d.parent >= 0 && d.parent < static_cast<std::int32_t>(i));
        if (!good) return {};
        ix->dirs.push_back(std::move(d));
    }
    for (std::uint32_t i = 0; i < nf && r.ok; ++i) {
        File f;
        f.dir = r.pod<std::uint32_t>();
        f.size = r.pod<std::uint64_t>();
        f.mtime = r.pod<std::int64_t>();
        f.name = r.str();
        if (f.dir >= nd || f.name.empty()) return {};
        f.spline = f.name.back() == L'i' || f.name.back() == L'I'; // .sli / .sco
        ix->files.push_back(std::move(f));
    }
    if (!r.ok) return {};
    ix->finish();
    return ix;
}

std::int64_t file_time(const FILETIME& t) {
    return static_cast<std::int64_t>((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime);
}

// folders of an object that never hold a .sco / .sli: not read at all (most of the seeks on an HDD)
bool skip_dir(const wchar_t* n) {
    static const wchar_t* const kSkip[] = {L"texture", L"textures", L"model", L"models", L"sound", L"sounds", L"script", L"scripts"};
    for (const wchar_t* s : kSkip)
        if (_wcsicmp(n, s) == 0) return true;
    return false;
}

struct UsedDir {
    std::wstring path;
    std::wstring key;
    bool spline = false;
    double score = 0.0; // halves every 30 days
    std::int64_t last = 0;
};

std::atomic<bool> s_hold{false};

class Hub {
public:
    ~Hub() {
        {
            std::lock_guard<std::mutex> l(mu_);
            stop_ = true;
        }
        cv_scan_.notify_all();
        cv_find_.notify_all();
        if (scan_th_.joinable()) scan_th_.join();
        if (find_th_.joinable()) find_th_.join();
    }

    std::shared_ptr<const Results> query(const Query& q, bool& pending) {
        const std::wstring rk = path_key(q.root);
        std::lock_guard<std::mutex> l(mu_);
        start_locked();
        want_root_locked(q.root, rk, false);
        const bool same = have_req_ && req_.text == q.text && req_.spline == q.spline && req_.sort == q.sort && req_.desc == q.desc &&
                          req_.cwd == q.cwd && req_key_ == rk;
        if (!same) {
            req_ = q;
            req_key_ = rk;
            have_req_ = true;
            ++req_id_;
            cv_find_.notify_one();
        }
        pending = done_id_ != req_id_;
        return res_;
    }

    Status status(const fs::path& root) {
        const std::wstring rk = path_key(root);
        std::lock_guard<std::mutex> l(mu_);
        Status s;
        const auto it = roots_.find(rk);
        if (it == roots_.end()) return s;
        const bool now = scanning_key_ == rk;
        s.usable = it->second.index != nullptr;
        s.scanning = it->second.queued || now;
        if (now) {
            s.dirs = n_dirs_.load();
            s.files = n_files_.load();
            if (expect_dirs_ > 0)
                s.fraction = (std::min)(0.99f, static_cast<float>(s.dirs) / static_cast<float>(expect_dirs_));
        } else if (it->second.index) {
            s.dirs = static_cast<std::uint32_t>(it->second.index->dirs.size());
            s.files = static_cast<std::uint32_t>(it->second.index->files.size());
        }
        return s;
    }

    void refresh(const fs::path& root) {
        const std::wstring rk = path_key(root);
        std::lock_guard<std::mutex> l(mu_);
        start_locked();
        want_root_locked(root, rk, true);
    }

    bool files_under(const fs::path& dir, bool spline, std::size_t max, std::vector<fs::path>& out) {
        std::vector<std::shared_ptr<const Index>> all;
        {
            std::lock_guard<std::mutex> l(mu_);
            for (const auto& kv : roots_)
                if (kv.second.index && kv.second.complete) all.push_back(kv.second.index);
        }
        for (const auto& ix : all) {
            const std::int32_t d = ix->find_dir(dir);
            if (d < 0) continue;
            std::vector<char> in(ix->dirs.size(), 0);
            in[static_cast<std::size_t>(d)] = 1;
            for (std::size_t i = static_cast<std::size_t>(d) + 1; i < ix->dirs.size(); ++i)
                in[i] = in[static_cast<std::size_t>(ix->dirs[i].parent)];
            for (const auto& f : ix->files) {
                if (f.spline != spline || !in[f.dir]) continue;
                out.push_back(ix->root / ix->dirs[f.dir].rel / f.name);
                if (out.size() >= max) break;
            }
            return true;
        }
        return false;
    }

    void note_use(const fs::path& file, bool spline) {
        const fs::path dir = file.parent_path();
        if (dir.empty()) return;
        std::string text;
        {
            std::lock_guard<std::mutex> l(mu_);
            load_used_locked();
            const std::wstring k = path_key(dir);
            const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
            auto it = std::find_if(used_.begin(), used_.end(), [&](const UsedDir& u) { return u.key == k && u.spline == spline; });
            if (it == used_.end()) {
                used_.push_back({dir.lexically_normal().native(), k, spline, 0.0, now});
                it = used_.end() - 1;
            }
            it->score = decayed(*it, now) + 1.0;
            it->last = now;
            std::sort(used_.begin(), used_.end(),
                      [now](const UsedDir& a, const UsedDir& b) { return decayed(a, now) > decayed(b, now); });
            if (used_.size() > 200) used_.resize(200);
            for (const auto& u : used_)
                text += std::string(u.spline ? "1" : "0") + '\t' + std::to_string(u.score) + '\t' + std::to_string(u.last) + '\t' +
                        to_u8(u.path) + '\n';
        }
        std::error_code ec;
        fs::create_directories(data_dir(), ec);
        std::ofstream o(data_dir() / L"asset_folders.txt", std::ios::binary | std::ios::trunc);
        o << text;
    }

    std::vector<fs::path> top_folders(bool spline, std::size_t n) {
        std::lock_guard<std::mutex> l(mu_);
        load_used_locked();
        std::vector<fs::path> r;
        for (const auto& u : used_) {
            if (u.spline != spline) continue;
            r.emplace_back(u.path);
            if (r.size() >= n) break;
        }
        return r;
    }

private:
    struct Root {
        fs::path path;
        std::shared_ptr<const Index> index;
        bool complete = false; // not a part of a first scan
        bool queued = false;
        bool tried_cache = false;
        bool ever = false;
        Clock::time_point scanned{};
    };

    static double decayed(const UsedDir& u, std::int64_t now) {
        return u.score * std::pow(0.5, static_cast<double>((std::max)(std::int64_t{0}, now - u.last)) / (30.0 * 86400.0));
    }

    void load_used_locked() {
        if (used_loaded_) return;
        used_loaded_ = true;
        std::ifstream in(data_dir() / L"asset_folders.txt", std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            const auto a = line.find('\t');
            if (a == std::string::npos) continue;
            const auto b = line.find('\t', a + 1);
            if (b == std::string::npos) continue;
            const auto c = line.find('\t', b + 1);
            if (c == std::string::npos) continue;
            UsedDir u;
            u.spline = line[0] == '1';
            u.score = std::atof(line.c_str() + a + 1);
            u.last = std::atoll(line.c_str() + b + 1);
            u.path = from_u8(line.substr(c + 1));
            while (!u.path.empty() && u.path.back() == L'\r') u.path.pop_back();
            if (u.path.empty()) continue;
            u.key = path_key(u.path);
            used_.push_back(std::move(u));
        }
    }

    void start_locked() {
        if (started_) return;
        started_ = true;
        scan_th_ = std::thread([this] { scan_loop(); });
        find_th_ = std::thread([this] { find_loop(); });
    }

    void want_root_locked(const fs::path& root, const std::wstring& rk, bool force) {
        if (root.empty()) return;
        auto& r = roots_[rk];
        if (r.path.empty()) r.path = root.lexically_normal();
        if (r.queued || scanning_key_ == rk) return;
        const bool stale = !r.ever || Clock::now() - r.scanned > std::chrono::minutes(10);
        if (!force && !stale) return;
        r.queued = true;
        scan_q_.push_back(rk);
        cv_scan_.notify_one();
    }

    void publish(const std::wstring& rk, std::shared_ptr<const Index> ix, bool complete) {
        std::lock_guard<std::mutex> l(mu_);
        auto& r = roots_[rk];
        r.index = std::move(ix);
        r.complete = complete;
        if (have_req_ && req_key_ == rk) {
            ++req_id_; // same question, new data
            cv_find_.notify_one();
        }
    }

    void scan_loop() {
        for (;;) {
            std::wstring rk;
            fs::path root;
            bool try_cache = false;
            std::shared_ptr<const Index> old;
            {
                std::unique_lock<std::mutex> l(mu_);
                cv_scan_.wait(l, [&] { return stop_ || !scan_q_.empty(); });
                if (stop_) return;
                rk = scan_q_.front();
                scan_q_.erase(scan_q_.begin());
                auto& r = roots_[rk];
                r.queued = false;
                scanning_key_ = rk;
                root = r.path;
                try_cache = !r.tried_cache;
                r.tried_cache = true;
                if (r.complete) old = r.index;
                n_dirs_ = 0;
                n_files_ = 0;
                expect_dirs_ = old ? old->dirs.size() : 0;
            }
            try {
                if (try_cache && !old) {
                    if (auto c = load_index(root, rk)) {
                        old = c;
                        {
                            std::lock_guard<std::mutex> l(mu_);
                            expect_dirs_ = c->dirs.size();
                        }
                        publish(rk, c, true);
                    }
                }
                scan(root, rk, old);
            } catch (const std::exception& e) {
                omsi::log::warn(std::string("asset search: ") + e.what());
            }
            std::lock_guard<std::mutex> l(mu_);
            auto& r = roots_[rk];
            r.ever = true;
            r.scanned = Clock::now();
            scanning_key_.clear();
        }
    }

    void scan(const fs::path& root, const std::wstring& rk, const std::shared_ptr<const Index>& old) {
        const auto t0 = Clock::now();
        // an update of an index that already answers yields to everything else that reads the disk
        struct Background {
            bool on;
            explicit Background(bool want) : on(want && SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN)) {}
            void end() {
                if (on) SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
                on = false;
            }
            ~Background() { end(); }
        } background(old != nullptr);
        auto ix = std::make_shared<Index>();
        ix->root = root;
        ix->key = rk;
        ix->dirs.push_back({});
        struct Todo {
            std::uint32_t dir;
            std::wstring path;
            int depth;
        };
        std::vector<Todo> todo;
        todo.push_back({0, root.native(), 0});
        auto shown = t0;
        bool opened_root = false;
        int held = 0; // (never for more than two minutes in all)
        while (!todo.empty() && !stop_) {
            if (s_hold.load(std::memory_order_relaxed) && held < 2400) {
                ++held;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            const Todo t = std::move(todo.back());
            todo.pop_back();
            WIN32_FIND_DATAW fd{};
            const HANDLE h = FindFirstFileExW((t.path + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                              FIND_FIRST_EX_LARGE_FETCH);
            if (h == INVALID_HANDLE_VALUE) continue;
            if (t.depth == 0) opened_root = true;
            const std::size_t first = todo.size();
            do {
                const wchar_t* n = fd.cFileName;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
                    if (t.depth >= 24 || skip_dir(n)) continue;
                    Dir d;
                    d.parent = static_cast<std::int32_t>(t.dir);
                    d.name = n;
                    d.mtime = file_time(fd.ftLastWriteTime);
                    todo.push_back({static_cast<std::uint32_t>(ix->dirs.size()), t.path + L"\\" + n, t.depth + 1});
                    ix->dirs.push_back(std::move(d));
                } else {
                    const std::size_t len = std::wcslen(n);
                    if (len < 5) continue;
                    const bool sli = _wcsicmp(n + len - 4, L".sli") == 0;
                    if (!sli && _wcsicmp(n + len - 4, L".sco") != 0) continue;
                    File f;
                    f.dir = t.dir;
                    f.name.assign(n, len);
                    f.size = (static_cast<std::uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
                    f.mtime = file_time(fd.ftLastWriteTime);
                    f.spline = sli;
                    ix->files.push_back(std::move(f));
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
            // in the order of the folder (closest to the order on the disk)
            std::reverse(todo.begin() + static_cast<std::ptrdiff_t>(first), todo.end());
            ++n_dirs_;
            n_files_ = static_cast<std::uint32_t>(ix->files.size());
            // first time: what was read so far can be searched already
            if (!old && Clock::now() - shown > std::chrono::milliseconds(600)) {
                auto part = std::make_shared<Index>(*ix);
                part->finish();
                publish(rk, part, false);
                shown = Clock::now();
            }
        }
        background.end();
        if (stop_ || (!opened_root && old)) return; // the drive is gone: keep what there is
        ix->finish();
        const bool same = old && old->dirs.size() == ix->dirs.size() && old->files.size() == ix->files.size() &&
                          std::equal(ix->files.begin(), ix->files.end(), old->files.begin(), [](const File& a, const File& b) {
                              return a.dir == b.dir && a.size == b.size && a.mtime == b.mtime && a.name == b.name;
                          });
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        omsi::log::info("asset search: " + std::to_string(ix->files.size()) + " files in " + std::to_string(ix->dirs.size()) +
                        " folders, read in " + std::to_string(ms) + " ms" + (same ? " (no change)" : ""));
        if (same) return;
        publish(rk, ix, true);
        if (opened_root) save_index(*ix);
    }

    void find_loop() {
        std::uint64_t done = 0;
        for (;;) {
            Query q;
            std::shared_ptr<const Index> ix;
            std::uint64_t id = 0;
            std::vector<std::pair<std::wstring, double>> used;
            {
                std::unique_lock<std::mutex> l(mu_);
                cv_find_.wait(l, [&] { return stop_ || req_id_ != done; });
                if (stop_) return;
                id = req_id_;
                q = req_;
                const auto it = roots_.find(req_key_);
                if (it != roots_.end()) ix = it->second.index;
                load_used_locked();
                const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
                for (const auto& u : used_)
                    if (u.spline == q.spline) used.emplace_back(u.key, decayed(u, now));
            }
            std::shared_ptr<Results> res;
            try {
                res = run(q, ix.get(), used, id);
            } catch (const std::exception& e) {
                omsi::log::warn(std::string("asset search: ") + e.what());
                res = std::make_shared<Results>();
            }
            done = id;
            if (!res) continue; // a newer text came in
            std::lock_guard<std::mutex> l(mu_);
            res_ = std::move(res);
            done_id_ = id;
        }
    }

    // how well `name` has `tok` in it: 0 = not at all
    static int match(const std::wstring& name, const std::wstring& tok) {
        const std::size_t at = name.find(tok);
        if (at == std::wstring::npos) return 0;
        if (at == 0) return name.size() == tok.size() || name[tok.size()] == L'.' ? 100 : 80;
        for (std::size_t p = at; p != std::wstring::npos; p = name.find(tok, p + 1))
            if (!std::iswalnum(name[p - 1])) return 60; // start of a word: "str_line"
        return 30;
    }

    static Hit hit_dir(const Index& ix, std::size_t i, bool spline) {
        const Dir& d = ix.dirs[i];
        Hit h;
        h.dir = true;
        h.path = ix.root / d.rel;
        h.name = to_u8(d.name);
        if (d.parent > 0) h.where = to_u8(ix.dirs[static_cast<std::size_t>(d.parent)].rel);
        h.mtime = d.mtime;
        h.files = d.files[spline ? 1 : 0];
        return h;
    }

    static Hit hit_file(const Index& ix, const File& f) {
        Hit h;
        h.path = ix.root / ix.dirs[f.dir].rel / f.name;
        h.name = to_u8(f.name);
        h.where = to_u8(ix.dirs[f.dir].rel);
        h.size = f.size;
        h.mtime = f.mtime;
        return h;
    }

    // Null when a newer question came in meanwhile.
    std::shared_ptr<Results> run(const Query& q, const Index* ix, const std::vector<std::pair<std::wstring, double>>& used,
                                 std::uint64_t id) {
        auto res = std::make_shared<Results>();
        std::vector<std::wstring> toks;
        {
            std::wstring cur;
            for (const wchar_t c : fold(from_u8(q.text)) + L" ") {
                if (c == L' ' || c == L'\t' || c == L'\\' || c == L'/') {
                    if (!cur.empty()) toks.push_back(cur);
                    cur.clear();
                } else {
                    cur += c;
                }
            }
        }
        const std::size_t kind = q.spline ? 1 : 0;
        if (toks.empty()) {
            list_folder(q, ix, *res);
            return res;
        }
        res->searching = true;
        if (!ix) return res;
        struct Cand {
            int score;
            std::uint32_t i;
        };
        const int nt = static_cast<int>(toks.size());
        std::vector<Cand> cd, cf;
        std::vector<int> boost(ix->dirs.size(), 0);
        for (const auto& [k, s] : used) {
            const std::int32_t d = ix->find_dir(fs::path(k));
            if (d >= 0) boost[static_cast<std::size_t>(d)] = (std::min)(25, 5 + static_cast<int>(s * 4.0));
        }
        for (std::size_t i = 1; i < ix->dirs.size(); ++i) {
            const Dir& d = ix->dirs[i];
            if (d.files[kind] == 0) continue;
            int s = 0;
            bool own = false; // a word is in its own name (when only a parent has it, the parent is listed)
            for (const auto& t : toks) {
                const int m = match(d.name_f, t);
                if (m) {
                    own = true;
                } else if (d.rel_f.find(t) == std::wstring::npos) {
                    own = false;
                    break;
                }
                s += m ? m : 10;
            }
            if (own) cd.push_back({s / nt + boost[i], static_cast<std::uint32_t>(i)});
        }
        for (std::size_t i = 0; i < ix->files.size(); ++i) {
            if ((i & 4095) == 0 && newer(id)) return {};
            const File& f = ix->files[i];
            if (f.spline != q.spline) continue;
            int s = 0;
            const std::wstring& rel = ix->dirs[f.dir].rel_f;
            for (const auto& t : toks) {
                const int m = match(f.name_f, t);
                if (!m && rel.find(t) == std::wstring::npos) {
                    s = -1;
                    break;
                }
                s += m ? m : 2; // only its folder is called like that: after the files that are
            }
            if (s >= 0) cf.push_back({s / nt + boost[f.dir], static_cast<std::uint32_t>(i)});
        }
        res->total = cd.size() + cf.size();
        const auto by_name = [](const std::wstring& a, const std::wstring& b, const Cand& x, const Cand& y) {
            const int c = a.compare(b);
            return c != 0 ? c < 0 : x.i < y.i;
        };
        const auto dir_before = [&](const Cand& a, const Cand& b) {
            const Dir &x = ix->dirs[a.i], &y = ix->dirs[b.i];
            if (q.sort == 1 && x.mtime != y.mtime) return q.desc ? x.mtime > y.mtime : x.mtime < y.mtime;
            if (q.sort != 1 && a.score != b.score) return a.score > b.score;
            return by_name(x.name_f, y.name_f, a, b);
        };
        const auto file_before = [&](const Cand& a, const Cand& b) {
            const File &x = ix->files[a.i], &y = ix->files[b.i];
            if (q.sort == 1 && x.mtime != y.mtime) return q.desc ? x.mtime > y.mtime : x.mtime < y.mtime;
            if (q.sort == 2 && x.size != y.size) return q.desc ? x.size > y.size : x.size < y.size;
            if (q.sort == 0 && a.score != b.score) return a.score > b.score;
            return by_name(x.name_f, y.name_f, a, b);
        };
        // folders first, but never so many that the files are pushed out
        const std::size_t kd = (std::min)(cd.size(), std::size_t{60});
        const std::size_t kf = (std::min)(cf.size(), kMaxHits - kd);
        std::partial_sort(cd.begin(), cd.begin() + static_cast<std::ptrdiff_t>(kd), cd.end(), dir_before);
        std::partial_sort(cf.begin(), cf.begin() + static_cast<std::ptrdiff_t>(kf), cf.end(), file_before);
        res->hits.reserve(kd + kf);
        for (std::size_t i = 0; i < kd; ++i) res->hits.push_back(hit_dir(*ix, cd[i].i, q.spline));
        for (std::size_t i = 0; i < kf; ++i) res->hits.push_back(hit_file(*ix, ix->files[cf[i].i]));
        return res;
    }

    static void list_folder(const Query& q, const Index* ix, Results& res) {
        const std::size_t kind = q.spline ? 1 : 0;
        const std::int32_t at = ix ? ix->find_dir(q.cwd) : -1;
        if (at >= 0) {
            for (std::size_t i = 1; i < ix->dirs.size(); ++i)
                if (ix->dirs[i].parent == at && ix->dirs[i].files[kind] > 0) res.hits.push_back(hit_dir(*ix, i, q.spline));
            for (const auto& f : ix->files)
                if (f.dir == static_cast<std::uint32_t>(at) && f.spline == q.spline) res.hits.push_back(hit_file(*ix, f));
            for (auto& h : res.hits) h.where.clear(); // the folder shown is named above the list
        } else {
            // not in the index (yet): this one folder from the disk
            WIN32_FIND_DATAW fd{};
            const HANDLE h = FindFirstFileExW((q.cwd.native() + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                              nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    const std::wstring n = fd.cFileName;
                    const bool dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    if (n == L"." || n == L"..") continue;
                    if (!dir && (n.size() < 5 || _wcsicmp(n.c_str() + n.size() - 4, q.spline ? L".sli" : L".sco") != 0)) continue;
                    Hit x;
                    x.dir = dir;
                    x.path = q.cwd / n;
                    x.name = to_u8(n);
                    x.size = (static_cast<std::uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
                    x.mtime = file_time(fd.ftLastWriteTime);
                    res.hits.push_back(std::move(x));
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        }
        std::sort(res.hits.begin(), res.hits.end(), [&](const Hit& a, const Hit& b) {
            if (a.dir != b.dir) return a.dir;
            if (q.sort == 1 && a.mtime != b.mtime) return q.desc ? a.mtime > b.mtime : a.mtime < b.mtime;
            if (q.sort == 2 && a.size != b.size) return q.desc ? a.size > b.size : a.size < b.size;
            const int c = _stricmp(a.name.c_str(), b.name.c_str());
            return q.sort == 0 && q.desc ? c > 0 : c < 0;
        });
        res.total = res.hits.size();
    }

    bool newer(std::uint64_t id) {
        std::lock_guard<std::mutex> l(mu_);
        return stop_ || req_id_ != id;
    }

    std::mutex mu_;
    std::condition_variable cv_scan_, cv_find_;
    std::thread scan_th_, find_th_;
    bool started_ = false;
    std::atomic<bool> stop_{false};
    std::unordered_map<std::wstring, Root> roots_;
    std::vector<std::wstring> scan_q_;
    std::wstring scanning_key_;
    std::size_t expect_dirs_ = 0;
    std::atomic<std::uint32_t> n_dirs_{0}, n_files_{0};

    Query req_;
    std::wstring req_key_;
    bool have_req_ = false;
    std::uint64_t req_id_ = 0, done_id_ = 0;
    std::shared_ptr<const Results> res_ = std::make_shared<Results>();

    std::vector<UsedDir> used_;
    bool used_loaded_ = false;
};

Hub& hub() {
    static Hub h;
    return h;
}

} // namespace

std::shared_ptr<const Results> query(const Query& q, bool& pending) { return hub().query(q, pending); }
Status status(const std::filesystem::path& root) { return hub().status(root); }
void refresh(const std::filesystem::path& root) { hub().refresh(root); }
void hold(bool on) { s_hold.store(on, std::memory_order_relaxed); }
bool files_under(const std::filesystem::path& dir, bool spline, std::size_t max, std::vector<std::filesystem::path>& out) {
    return hub().files_under(dir, spline, max, out);
}
void note_use(const std::filesystem::path& file, bool spline) { hub().note_use(file, spline); }
std::vector<std::filesystem::path> top_folders(bool spline, std::size_t n) { return hub().top_folders(spline, n); }

} // namespace omsi::ui::asset_search
