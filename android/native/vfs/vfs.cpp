#include "vfs/vfs.hpp"

#include "omsi/logger.hpp"
#include "omsi/utf8_win32.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "miniz/miniz.h"

// the real calls (wrap.cpp diverts the plain names)
extern "C" {
int __real_open(const char*, int, ...);
DIR* __real_opendir(const char*);
dirent* __real_readdir(DIR*);
int __real_closedir(DIR*);
int __real_stat(const char*, struct stat*);
int __real_mkdir(const char*, mode_t);
int __real_unlink(const char*);
int __real_rmdir(const char*);
int __real_rename(const char*, const char*);
}

namespace feditor::vfs {
namespace {

constexpr std::uint32_t k_dir = 1, k_zip_entry = 2, k_zip_root = 4, k_written = 8, k_own_id = 16, k_gone = 32;

struct Node {
    NodeId parent = k_none, first = k_none, next = k_none;
    std::uint32_t name = 0;  // in Tree::text
    std::uint32_t id = 0;    // in Tree::text (k_own_id), or index of ZipEntry (k_zip_entry), or of Tree::zips (k_zip_root)
    std::uint32_t flags = 0;
    NodeId src = k_none;     // merged tree: the raw node behind it
    std::uint32_t mtime = 0;
    std::uint64_t size = 0;
};
struct ZipEntry {
    std::uint64_t at = 0, packed = 0;
    std::uint32_t zip = 0;
    std::uint16_t method = 0;
};
struct Key {
    NodeId parent;
    std::uint64_t hash;
    bool operator==(const Key&) const = default;
};
struct KeyHash {
    std::size_t operator()(const Key& k) const { return k.hash ^ (std::uint64_t{k.parent} * 0x9E3779B97F4A7C15ull); }
};
std::uint64_t hash_of(std::string_view s) {
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

struct Tree {
    mutable std::shared_mutex mu;
    std::shared_ptr<Provider> provider;
    std::string root_id;
    std::vector<Node> n;
    std::string text; // names, each with its end
    std::unordered_map<Key, NodeId, KeyHash> by_name;
    std::vector<ZipEntry> zip_entries;
    std::vector<NodeId> zips; // the .zip files themselves (raw nodes)
    NodeId raw = k_none, omsi = k_none;

    const char* name(NodeId i) const { return text.data() + n[i].name; }
    std::uint32_t put(std::string_view s) {
        const auto at = static_cast<std::uint32_t>(text.size());
        text.append(s), text.push_back('\0');
        return at;
    }
    NodeId find(NodeId dir, std::string_view folded) const {
        const auto it = by_name.find({dir, hash_of(folded)});
        return it == by_name.end() ? k_none : it->second;
    }
    NodeId make(NodeId dir, std::string_view nm, std::uint32_t flags) { // (the caller looked: it is not there)
        const auto i = static_cast<NodeId>(n.size());
        Node x;
        x.parent = dir, x.name = put(nm), x.flags = flags;
        if (dir != k_none) {
            x.next = n[dir].first;
            by_name[{dir, hash_of(fold(nm))}] = i;
        }
        n.push_back(x);
        if (dir != k_none) n[dir].first = i;
        return i;
    }
    void drop(NodeId i) {
        Node& x = n[i];
        by_name.erase({x.parent, hash_of(fold(name(i)))});
        if (x.parent != k_none) {
            NodeId* at = &n[x.parent].first;
            while (*at != k_none && *at != i) at = &n[*at].next;
            if (*at == i) *at = x.next;
        }
        x.flags |= k_gone;
    }
    std::string id_of(NodeId i) const { // the provider's id of a raw node
        if (i == raw) return root_id;
        if (n[i].flags & k_own_id) return text.data() + n[i].id;
        return provider->child_id(id_of(n[i].parent), name(i));
    }
    NodeId walk(std::string_view path) const;
};

// "/feditor/omsi/a/../b\c" -> its parts
std::vector<std::string> parts_of(std::string_view path) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < path.size();) {
        while (i < path.size() && (path[i] == '/' || path[i] == '\\')) ++i;
        const std::size_t a = i;
        while (i < path.size() && path[i] != '/' && path[i] != '\\') ++i;
        const auto p = path.substr(a, i - a);
        if (p.empty() || p == ".") continue;
        if (p == "..") {
            if (!out.empty()) out.pop_back();
        } else out.emplace_back(p);
    }
    return out;
}
NodeId Tree::walk(std::string_view path) const {
    const auto parts = parts_of(path);
    NodeId at = 0;
    for (std::size_t k = 1; k < parts.size() && at != k_none; ++k) at = find(at, fold(parts[k]));
    return at;
}

std::shared_mutex g_mu;
std::shared_ptr<Tree> g_tree;
std::string g_cache = "/tmp";
std::atomic<std::uint64_t> g_opens{0}, g_open_us{0};

std::shared_ptr<Tree> tree() {
    std::shared_lock lk(g_mu);
    return g_tree;
}

int temp_file() {
    std::string p = g_cache + "/zXXXXXX";
    const int fd = ::mkstemp(p.data()); // (mkostemp: only from Android 6 on)
    if (fd >= 0) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (fd >= 0) __real_unlink(p.c_str()); // (gone when closed)
    return fd;
}

// ---- .zip ----
std::uint16_t le16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t le32(const std::uint8_t* p) { return le16(p) | (std::uint32_t{le16(p + 2)} << 16); }
std::uint64_t le64(const std::uint8_t* p) { return le32(p) | (std::uint64_t{le32(p + 4)} << 32); }
bool pread_all(int fd, void* to, std::size_t size, std::uint64_t at) {
    auto* p = static_cast<char*>(to);
    while (size) {
        const ssize_t k = ::pread(fd, p, size, static_cast<off_t>(at));
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k, size -= static_cast<std::size_t>(k), at += static_cast<std::uint64_t>(k);
    }
    return true;
}
bool write_all(int fd, const void* from, std::size_t size) {
    const auto* p = static_cast<const char*>(from);
    while (size) {
        const ssize_t k = ::write(fd, p, size);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k, size -= static_cast<std::size_t>(k);
    }
    return true;
}
// names without the UTF-8 mark are of the PC's old page (437; its letters with accents are those of 850)
std::string zip_name(const std::string& s, bool utf8) {
    if (utf8 || omsi::is_valid_utf8(s)) return s;
    static constexpr std::uint16_t k[64] = {
        0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5, 0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2,
        0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xF8, 0xA3, 0xD8, 0xD7, 0x192, 0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0xAE, 0xAC, 0xBD,
        0xBC, 0xA1, 0xAB, 0xBB, '_', '_', '_', '_', '_', 0xC1, 0xC2, 0xC0, 0xA9, '_', '_', '_', '_', 0xA2, 0xA5, '_'};
    std::string o;
    for (const char c : s) {
        const auto b = static_cast<unsigned char>(c);
        if (b < 0x80) o += c;
        else if (b < 0xC0) omsi::detail::put_utf8(o, k[b - 0x80]);
        else omsi::detail::put_utf8(o, b == 0xE1 ? 0xDFu : b == 0xE4 ? 0xF5u : static_cast<unsigned>('_'));
    }
    return o;
}

bool open_zip(Tree& t, NodeId file) {
    const int fd = t.provider->open(t.id_of(file), "r");
    if (fd < 0) return false;
    struct Close {
        int fd;
        ~Close() { ::close(fd); }
    } closer{fd};
    struct stat st{};
    if (::fstat(fd, &st) != 0 || st.st_size < 22) return false;
    const auto size = static_cast<std::uint64_t>(st.st_size);
    const std::size_t tail = static_cast<std::size_t>((std::min)(size, std::uint64_t{65557 + 20}));
    std::vector<std::uint8_t> b(tail);
    if (!pread_all(fd, b.data(), tail, size - tail)) return false;
    std::size_t e = tail - 22;
    while (le32(&b[e]) != 0x06054b50) {
        if (e == 0) return false;
        --e;
    }
    std::uint64_t n = le16(&b[e + 10]), dir_size = le32(&b[e + 12]), dir_at = le32(&b[e + 16]);
    if ((n == 0xFFFF || dir_at == 0xFFFFFFFFu) && e >= 20 && le32(&b[e - 20]) == 0x07064b50) {
        std::uint8_t z[56];
        if (!pread_all(fd, z, sizeof z, le64(&b[e - 20 + 8])) || le32(z) != 0x06064b50) return false;
        n = le64(z + 32), dir_size = le64(z + 40), dir_at = le64(z + 48);
    }
    if (dir_at + dir_size > size || dir_size > (256u << 20) || n > 2'000'000) return false;
    std::vector<std::uint8_t> d(static_cast<std::size_t>(dir_size));
    if (!pread_all(fd, d.data(), d.size(), dir_at)) return false;

    std::string inner = std::string(t.name(file)) + "!";
    const NodeId parent = t.n[file].parent;
    if (t.find(parent, fold(inner)) != k_none) return true;
    const NodeId top = t.make(parent, inner, k_dir | k_zip_root);
    const auto zip_no = static_cast<std::uint32_t>(t.zips.size());
    t.zips.push_back(file);
    t.n[top].id = zip_no, t.n[top].mtime = t.n[file].mtime;
    std::size_t locked = 0, files = 0;
    for (std::size_t p = 0, k = 0; k < n && p + 46 <= d.size(); ++k) {
        const std::uint8_t* h = &d[p];
        if (le32(h) != 0x02014b50) break;
        const std::size_t ln = le16(h + 28), lx = le16(h + 30), lc = le16(h + 32);
        if (p + 46 + ln + lx + lc > d.size()) break;
        const std::uint16_t flag = le16(h + 8), method = le16(h + 10);
        std::uint64_t packed = le32(h + 20), full = le32(h + 24), at = le32(h + 42);
        for (std::size_t x = 46 + ln; x + 4 <= 46 + ln + lx;) { // (zip64's sizes)
            const std::size_t tag = le16(h + x), len = le16(h + x + 2);
            if (x + 4 + len > 46 + ln + lx) break;
            if (tag == 1) {
                std::size_t q = x + 4;
                const auto take = [&](std::uint64_t& v) {
                    if (v == 0xFFFFFFFFu && q + 8 <= x + 4 + len) v = le64(h + q), q += 8;
                };
                take(full), take(packed), take(at);
            }
            x += 4 + len;
        }
        const std::string said = zip_name(std::string(reinterpret_cast<const char*>(h + 46), ln), (flag & 0x800) != 0);
        const bool is_dir = !said.empty() && (said.back() == '/' || said.back() == '\\');
        const auto parts = parts_of(said);
        p += 46 + ln + lx + lc;
        if (parts.empty()) continue;
        if (!is_dir) ++files;
        if (!is_dir && ((flag & 1) || (method != 0 && method != 8))) {
            ++locked;
            continue;
        }
        NodeId dir = top;
        for (std::size_t q = 0; q + (is_dir ? 0 : 1) < parts.size(); ++q) {
            NodeId c = t.find(dir, fold(parts[q]));
            if (c == k_none) c = t.make(dir, parts[q], k_dir), t.n[c].mtime = t.n[file].mtime;
            dir = c;
        }
        if (is_dir || t.find(dir, fold(parts.back())) != k_none) continue;
        const NodeId f = t.make(dir, parts.back(), k_zip_entry);
        t.n[f].id = static_cast<std::uint32_t>(t.zip_entries.size());
        t.n[f].size = full, t.n[f].mtime = t.n[file].mtime;
        t.zip_entries.push_back({at, packed, zip_no, method});
    }
    return files == 0 || locked < files;
}

int unpack(const std::string& zip_id, Provider& prov, const ZipEntry& z, std::uint64_t full) {
    const int fd = prov.open(zip_id, "r");
    if (fd < 0) return -1;
    std::uint8_t h[30];
    int out = -1;
    bool ok = pread_all(fd, h, sizeof h, z.at) && le32(h) == 0x04034b50;
    if (ok) ok = (out = temp_file()) >= 0;
    if (ok) {
        std::uint64_t at = z.at + 30 + le16(h + 26) + le16(h + 28), left = z.packed, made = 0;
        std::vector<std::uint8_t> in(1u << 16);
        if (z.method == 0) {
            while (ok && left) {
                const auto k = static_cast<std::size_t>((std::min)(left, std::uint64_t{in.size()}));
                ok = pread_all(fd, in.data(), k, at) && write_all(out, in.data(), k);
                at += k, left -= k, made += k;
            }
        } else {
            std::vector<std::uint8_t> win(TINFL_LZ_DICT_SIZE);
            auto inf = std::make_unique<tinfl_decompressor>();
            tinfl_init(inf.get());
            std::size_t have = 0, used = 0, w = 0;
            for (tinfl_status s = TINFL_STATUS_NEEDS_MORE_INPUT; ok && s != TINFL_STATUS_DONE;) {
                if (used == have && left) {
                    have = static_cast<std::size_t>((std::min)(left, std::uint64_t{in.size()}));
                    ok = pread_all(fd, in.data(), have, at);
                    at += have, left -= have, used = 0;
                }
                std::size_t ni = have - used, no = win.size() - w;
                s = tinfl_decompress(inf.get(), in.data() + used, &ni, win.data(), win.data() + w, &no, left ? TINFL_FLAG_HAS_MORE_INPUT : 0);
                used += ni;
                ok = ok && write_all(out, win.data() + w, no) && s >= TINFL_STATUS_DONE;
                w = (w + no) & (win.size() - 1);
                made += no;
                if (made > full) ok = false; // (it says another size than it has)
            }
        }
        ok = ok && made == full && ::lseek(out, 0, SEEK_SET) == 0;
    }
    ::close(fd);
    if (!ok && out >= 0) ::close(out), out = -1;
    if (!ok) errno = EIO;
    return out;
}

// ---- finding what there is ----
bool ends(std::string_view s, std::string_view e) { return s.size() >= e.size() && s.substr(s.size() - e.size()) == e; }

// how much of an OMSI a folder holds; 0: none. Its folders have to hold what they say ("Texture" alone means nothing).
int omsi_score(const Tree& t, NodeId dir) {
    const auto has_sub_with = [&](const char* sub, std::initializer_list<std::string_view> ext, int depth) {
        const NodeId d = t.find(dir, sub);
        if (d == k_none || !(t.n[d].flags & k_dir)) return false;
        std::vector<std::pair<NodeId, int>> todo{{d, 0}};
        for (std::size_t k = 0; k < todo.size() && k < 4000; ++k)
            for (NodeId c = t.n[todo[k].first].first; c != k_none; c = t.n[c].next) {
                if (t.n[c].flags & k_dir) {
                    if (todo[k].second < depth) todo.emplace_back(c, todo[k].second + 1);
                } else {
                    const auto f = fold(t.name(c));
                    for (const auto e : ext)
                        if (ends(f, e)) return true;
                }
            }
        return false;
    };
    int s = 0;
    if (has_sub_with("maps", {"global.cfg"}, 1)) s += 4;
    if (has_sub_with("vehicles", {".bus", ".ovh", ".hum"}, 2)) s += 3;
    if (has_sub_with("sceneryobjects", {".sco"}, 4)) s += 3;
    if (has_sub_with("splines", {".sli"}, 4)) s += 3;
    if (has_sub_with("humans", {".hum"}, 2)) s += 1;
    if (has_sub_with("fonts", {".oft"}, 1)) s += 1;
    if (s && t.find(dir, "omsi.exe") != k_none) s += 100;
    return s;
}

void merge(Tree& t, NodeId into, NodeId from) {
    for (NodeId c = t.n[from].first; c != k_none; c = t.n[c].next) {
        if (t.n[c].flags & k_zip_root) continue;
        const std::string nm = t.name(c);
        const auto f = fold(nm);
        const bool dir = t.n[c].flags & k_dir;
        NodeId m = t.find(into, f);
        if (m == k_none) {
            m = t.make(into, nm, dir ? k_dir : 0u);
            t.n[m].src = c, t.n[m].size = t.n[c].size, t.n[m].mtime = t.n[c].mtime;
        } else if (!dir || !(t.n[m].flags & k_dir)) {
            continue; // (the first one stays: the game's own, then the add-ons in the order of their names)
        }
        if (dir) merge(t, m, c);
    }
}

} // namespace

std::string fold(std::string_view s) {
    std::string o(s);
    bool high = false;
    for (char& c : o) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        high = high || static_cast<unsigned char>(c) >= 0x80;
    }
    if (!high) return o;
    const std::string v = omsi::is_valid_utf8(o) ? o : omsi::acp_to_utf8(o);
    o.clear();
    for (std::size_t i = 0; i < v.size();) {
        char32_t c = omsi::detail::next_utf8(v, i);
        if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) c += 32;
        else if (c >= 0x400 && c <= 0x40F) c += 80;
        else if (c >= 0x100 && c <= 0x137 && c != 0x130 && c != 0x131) c |= 1;
        else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) c += c & 1;
        else if (c >= 0x14A && c <= 0x177) c |= 1;
        omsi::detail::put_utf8(o, c);
    }
    return o;
}

// ---- the folder by path ----
namespace {
struct Posix final : Provider {
    int open(const std::string& id, const char* mode) override {
        const int f = mode[0] == 'r' && mode[1] == 'w' ? O_RDWR : mode[0] == 'w' ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY;
        return __real_open(id.c_str(), f | O_CLOEXEC, 0664);
    }
    std::string create(const std::string& parent, const std::string& name, bool dir) override {
        const std::string p = parent + "/" + name;
        if (dir) return __real_mkdir(p.c_str(), 0775) == 0 || errno == EEXIST ? p : std::string();
        const int fd = __real_open(p.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0664);
        if (fd < 0) return {};
        ::close(fd);
        return p;
    }
    bool remove(const std::string& id) override { return __real_unlink(id.c_str()) == 0 || __real_rmdir(id.c_str()) == 0; }
    std::string rename(const std::string& id, const std::string& name) override {
        const std::string to = id.substr(0, id.find_last_of('/') + 1) + name;
        return __real_rename(id.c_str(), to.c_str()) == 0 ? to : std::string();
    }
    std::string child_id(const std::string& p, const std::string& name) override { return p + "/" + name; }
};
} // namespace
std::shared_ptr<Provider> posix_provider() { return std::make_shared<Posix>(); }

// ---- building ----
struct Builder {
    std::shared_ptr<Tree> t = std::make_shared<Tree>();
};
std::shared_ptr<Builder> begin(std::shared_ptr<Provider> provider, std::string root_id) {
    auto b = std::make_shared<Builder>();
    Tree& t = *b->t;
    t.provider = std::move(provider), t.root_id = std::move(root_id);
    t.make(k_none, "feditor", k_dir);
    t.raw = t.make(0, "raw", k_dir);
    return b;
}
NodeId root(Builder& b) { return b.t->raw; }
std::size_t count(Builder& b) {
    std::shared_lock lk(b.t->mu);
    return b.t->n.size();
}
std::vector<std::pair<NodeId, std::string>> add(Builder& b, NodeId dir, const std::vector<Listed>& entries) {
    Tree& t = *b.t;
    std::unique_lock lk(t.mu);
    std::vector<std::pair<NodeId, std::string>> dirs;
    for (const auto& e : entries) {
        if (e.name.empty() || e.name == "." || e.name == ".." || t.find(dir, fold(e.name)) != k_none) continue;
        const NodeId i = t.make(dir, e.name, e.dir ? k_dir : 0u);
        t.n[i].size = e.size, t.n[i].mtime = static_cast<std::uint32_t>((std::max)(std::int64_t{0}, e.mtime));
        if (!e.id.empty()) {
            const auto own = t.put(e.id);
            t.n[i].id = own, t.n[i].flags |= k_own_id;
        }
        if (e.dir) dirs.emplace_back(i, t.id_of(i));
    }
    return dirs;
}
void scan_posix(Builder& b) {
    std::vector<std::pair<NodeId, std::string>> todo{{root(b), b.t->root_id}};
    while (!todo.empty()) {
        const auto [node, path] = todo.back();
        todo.pop_back();
        DIR* d = __real_opendir(path.c_str());
        if (!d) continue;
        std::vector<Listed> l;
        while (const dirent* e = __real_readdir(d)) {
            const std::string nm = e->d_name;
            if (nm == "." || nm == "..") continue;
            struct stat st{};
            if (__real_stat((path + "/" + nm).c_str(), &st) != 0) continue;
            l.push_back({nm, {}, S_ISDIR(st.st_mode), static_cast<std::uint64_t>(st.st_size), static_cast<std::int64_t>(st.st_mtime)});
        }
        __real_closedir(d);
        for (auto& x : add(b, node, l)) todo.push_back(std::move(x));
    }
}

// The list as it was the last time: shown at once, while the folder is listed again behind it.
bool save_index(Builder& b, const std::string& file) {
    const Tree& t = *b.t;
    std::shared_lock lk(t.mu);
    const int fd = __real_open((file + ".new").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    const std::uint64_t head[4] = {0x3156465346444546ull, t.n.size(), t.text.size(), t.root_id.size()};
    const bool ok = write_all(fd, head, sizeof head) && write_all(fd, t.root_id.data(), t.root_id.size()) &&
                    write_all(fd, t.text.data(), t.text.size()) && write_all(fd, t.n.data(), t.n.size() * sizeof(Node));
    ::close(fd);
    return ok && __real_rename((file + ".new").c_str(), file.c_str()) == 0;
}
bool load_index(Builder& b, const std::string& file) {
    Tree& t = *b.t;
    std::unique_lock lk(t.mu);
    const int fd = __real_open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct Close {
        int fd;
        ~Close() { ::close(fd); }
    } closer{fd};
    std::uint64_t head[4]{};
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !pread_all(fd, head, sizeof head, 0) || head[0] != 0x3156465346444546ull || head[1] < 2 ||
        head[1] > 5'000'000 || head[2] > (1u << 30) || head[3] > 65536 ||
        sizeof head + head[3] + head[2] + head[1] * sizeof(Node) != static_cast<std::uint64_t>(st.st_size))
        return false;
    std::string id(head[3], '\0'), text(head[2], '\0');
    std::vector<Node> n(head[1]);
    std::uint64_t at = sizeof head;
    if (!pread_all(fd, id.data(), id.size(), at) || id != t.root_id) return false; // (another folder's)
    at += id.size();
    if (!pread_all(fd, text.data(), text.size(), at) || text.empty() || text.back() != '\0') return false;
    at += text.size();
    if (!pread_all(fd, n.data(), n.size() * sizeof(Node), at)) return false;
    for (std::size_t i = 0; i < n.size(); ++i) {
        const Node& x = n[i];
        if (x.name >= text.size() || (i > 0 && x.parent >= i) || (x.first != k_none && x.first >= n.size()) ||
            (x.next != k_none && x.next >= n.size()) || ((x.flags & k_own_id) && x.id >= text.size()))
            return false;
    }
    t.n = std::move(n), t.text = std::move(text);
    t.by_name.clear(), t.by_name.reserve(t.n.size());
    for (NodeId i = 1; i < t.n.size(); ++i) t.by_name[{t.n[i].parent, hash_of(fold(t.name(i)))}] = i;
    return true;
}

Found publish(std::shared_ptr<Builder> b) {
    Found out;
    auto t = b->t;
    {
        std::unique_lock lk(t->mu);
        const auto path_of = [&](NodeId i) {
            std::string s;
            for (; i != k_none && i != t->raw; i = t->n[i].parent) s = "/" + std::string(t->name(i)) + s;
            return std::string(k_raw) + s;
        };
        // the .zip files (not those inside the game's own folders: nobody keeps an add-on there)
        const std::size_t listed = t->n.size();
        for (NodeId i = 2; i < listed; ++i) {
            if (t->n[i].flags & k_dir) {
                ++out.folders;
                continue;
            }
            ++out.files;
            const auto f = fold(t->name(i));
            if (ends(f, ".zip")) (open_zip(*t, i) ? out.zips_opened : out.zips_bad).push_back(path_of(i));
            else if (ends(f, ".rar") || ends(f, ".7z")) out.other_archives.push_back(path_of(i));
        }
        // the OMSIs: from the top, and not looking into one already found
        struct Hit {
            NodeId node;
            int score;
            std::string path;
        };
        std::vector<Hit> hits;
        std::vector<std::pair<NodeId, int>> todo{{t->raw, 0}};
        for (std::size_t k = 0; k < todo.size(); ++k) {
            const auto [d, depth] = todo[k];
            if (const int s = omsi_score(*t, d)) {
                hits.push_back({d, s, path_of(d)});
                // (add-ons kept beside the game's own folders, in .zip files or folders of any name)
                static const std::unordered_set<std::string> own{"maps", "vehicles", "sceneryobjects", "splines", "texture", "fonts", "humans", "sound", "trains",
                                                                "money", "ticketpacks", "drivers", "weather", "addons", "template", "scripts", "inputs", "gui", "sdk"};
                for (NodeId c = t->n[d].first; c != k_none; c = t->n[c].next)
                    if ((t->n[c].flags & k_dir) && depth < 6 && !own.count(fold(t->name(c)))) todo.emplace_back(c, depth + 1);
                continue;
            }
            if (depth < 6)
                for (NodeId c = t->n[d].first; c != k_none; c = t->n[c].next)
                    if (t->n[c].flags & k_dir) todo.emplace_back(c, depth + 1);
        }
        std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b2) { return a.path < b2.path; });
        // the game first: the one with Omsi.exe, else the most complete one
        if (const auto best = std::max_element(hits.begin(), hits.end(), [](const Hit& a, const Hit& b2) { return a.score < b2.score; }); best != hits.end())
            std::rotate(hits.begin(), best, best + 1);
        // Proton Bus: its maps and buses are described by <name>.map.txt / .bus.txt
        for (NodeId i = 2; i < t->n.size(); ++i) {
            if (t->n[i].flags & k_dir) continue;
            const auto f = fold(t->name(i));
            if (ends(f, ".map.txt")) out.proton_maps.push_back(path_of(i));
            else if (ends(f, ".bus.txt") || (ends(f, ".ini") && fold(t->name(t->n[i].parent)) == "buses")) out.proton_buses.push_back(path_of(i));
        }
        t->omsi = t->make(0, "omsi", k_dir);
        t->n[t->omsi].src = hits.empty() ? t->raw : hits.front().node;
        for (const auto& h : hits) {
            merge(*t, t->omsi, h.node);
            out.roots.push_back({h.path, &h == &hits.front() && h.score >= 7});
        }
    }
    std::unique_lock lk(g_mu);
    g_tree = std::move(t);
    return out;
}
void unmount() {
    std::unique_lock lk(g_mu);
    g_tree.reset();
}
void set_cache_dir(const std::string& dir) { g_cache = dir; }

// ---- asking ----
bool is_ours(std::string_view p) {
    return p.size() >= k_mount.size() && p.substr(0, k_mount.size()) == k_mount &&
           (p.size() == k_mount.size() || p[k_mount.size()] == '/' || p[k_mount.size()] == '\\');
}
namespace {
NodeId behind(const Tree& t, NodeId i) { return t.n[i].src != k_none ? t.n[i].src : i; }
Entry entry_of(const Tree& t, NodeId i) {
    const Node& x = t.n[i];
    return {t.name(i), (x.flags & k_dir) != 0, x.size, x.mtime};
}
} // namespace
bool stat(std::string_view path, Entry& out) {
    const auto t = tree();
    if (!t) return errno = ENOENT, false;
    std::string id;
    {
        std::shared_lock lk(t->mu);
        const NodeId i = t->walk(path);
        if (i == k_none) return errno = ENOENT, false;
        out = entry_of(*t, i);
        if (!(t->n[i].flags & k_written)) return true;
        id = t->id_of(behind(*t, i));
    }
    // written in this session: what it is now
    if (const int fd = t->provider->open(id, "r"); fd >= 0) {
        struct stat st{};
        if (::fstat(fd, &st) == 0) out.size = static_cast<std::uint64_t>(st.st_size), out.mtime = st.st_mtime;
        ::close(fd);
    }
    return true;
}
bool list(std::string_view path, std::vector<Entry>& out) {
    const auto t = tree();
    if (!t) return errno = ENOENT, false;
    std::shared_lock lk(t->mu);
    const NodeId i = t->walk(path);
    if (i == k_none) return errno = ENOENT, false;
    if (!(t->n[i].flags & k_dir)) return errno = ENOTDIR, false;
    for (NodeId c = t->n[i].first; c != k_none; c = t->n[c].next) out.push_back(entry_of(*t, c));
    // (the order they came in, as they are put in front)
    std::reverse(out.begin(), out.end());
    return true;
}
bool read_only(std::string_view path) {
    const auto t = tree();
    if (!t) return true;
    std::shared_lock lk(t->mu);
    NodeId i = t->walk(path);
    if (i == k_none) return false;
    for (i = behind(*t, i); i != k_none; i = t->n[i].parent)
        if (t->n[i].flags & (k_zip_root | k_zip_entry)) return true;
    return false;
}
std::string real_location(std::string_view path) {
    const auto t = tree();
    if (!t) return {};
    std::shared_lock lk(t->mu);
    NodeId i = t->walk(path);
    if (i == k_none) return {};
    std::string s;
    for (i = behind(*t, i); i != k_none && i != t->raw; i = t->n[i].parent) s = (s.empty() ? std::string(t->name(i)) : std::string(t->name(i)) + "/" + s);
    return s;
}

// ---- opening and changing ----
namespace {
bool zipped(const Tree& t, NodeId raw) {
    for (; raw != k_none; raw = t.n[raw].parent)
        if (t.n[raw].flags & (k_zip_root | k_zip_entry)) return true;
    return false;
}
// The raw folder where something new of the merged folder `m` is written. Of a .zip: the same folder in the game's own
// (the first root), made when it is not there. Called with t.mu held for writing.
NodeId writable_dir(Tree& t, NodeId m) {
    if (t.n[m].src == k_none) return zipped(t, m) ? k_none : m; // (the raw tree itself)
    const NodeId s = t.n[m].src;
    if (!zipped(t, s)) return s;
    NodeId up;
    if (m == t.omsi) up = k_none;
    else up = writable_dir(t, t.n[m].parent);
    if (m == t.omsi) return t.n[m].src = t.raw; // (only .zip files: the chosen folder itself becomes the OMSI)
    if (up == k_none) return k_none;
    const std::string nm = t.name(m);
    NodeId d = t.find(up, fold(nm));
    if (d == k_none) {
        const std::string id = t.provider->create(t.id_of(up), nm, true);
        if (id.empty()) return k_none;
        d = t.make(up, nm, k_dir | k_own_id);
        const auto own = t.put(id);
        t.n[d].id = own;
    }
    return t.n[m].src = d;
}
NodeId create(Tree& t, NodeId dir, const std::string& name, bool is_dir) {
    const NodeId rd = writable_dir(t, dir);
    if (rd == k_none) return errno = EROFS, k_none;
    const std::string id = t.provider->create(t.id_of(rd), name, is_dir);
    if (id.empty()) return errno = EACCES, k_none;
    const auto now = static_cast<std::uint32_t>(std::time(nullptr));
    const auto put = [&](NodeId at, NodeId src) {
        NodeId i = t.find(at, fold(name));
        if (i == k_none) i = t.make(at, name, 0);
        t.n[i].flags = (is_dir ? k_dir : k_written);
        t.n[i].src = src, t.n[i].mtime = now, t.n[i].size = 0;
        return i;
    };
    const NodeId r = put(rd, k_none);
    const auto own = t.put(id);
    t.n[r].id = own, t.n[r].flags |= k_own_id;
    return rd == dir ? r : put(dir, r);
}
} // namespace

int open(std::string_view path, int flags) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto t = tree();
    if (!t) return errno = ENOENT, -1;
    const bool write = (flags & O_ACCMODE) != O_RDONLY;
    std::string id;
    ZipEntry z;
    bool zip = false;
    std::uint64_t full = 0;
    if (!write) {
        std::shared_lock lk(t->mu);
        const NodeId i = t->walk(path);
        if (i == k_none) return errno = ENOENT, -1;
        if (t->n[i].flags & k_dir) return errno = EISDIR, -1;
        const NodeId r = behind(*t, i);
        if (t->n[r].flags & k_zip_entry) {
            z = t->zip_entries[t->n[r].id], zip = true, full = t->n[r].size;
            id = t->id_of(t->zips[z.zip]);
        } else id = t->id_of(r);
    } else {
        std::unique_lock lk(t->mu);
        NodeId i = t->walk(path);
        if (i != k_none && (t->n[i].flags & k_dir)) return errno = EISDIR, -1;
        if (i != k_none && (flags & O_CREAT) && (flags & O_EXCL)) return errno = EEXIST, -1;
        if (i == k_none || zipped(*t, behind(*t, i))) {
            if (i == k_none && !(flags & O_CREAT)) return errno = ENOENT, -1;
            if (i != k_none && !(flags & O_TRUNC)) return errno = EROFS, -1; // (a change inside a .zip: whole files only)
            const auto cut = path.find_last_of("/\\");
            const NodeId dir = t->walk(path.substr(0, cut));
            if (dir == k_none || !(t->n[dir].flags & k_dir)) return errno = ENOENT, -1;
            i = create(*t, dir, std::string(path.substr(cut + 1)), false);
            if (i == k_none) return -1;
        }
        const NodeId r = behind(*t, i);
        t->n[i].flags |= k_written, t->n[r].flags |= k_written;
        id = t->id_of(r);
    }
    int fd = -1;
    if (zip) fd = unpack(id, *t->provider, z, full);
    else {
        fd = t->provider->open(id, !write ? "r" : (flags & O_TRUNC) ? "w" : "rw");
        if (fd >= 0 && write && (flags & O_TRUNC)) (void)::ftruncate(fd, 0);
        if (fd >= 0 && (flags & O_APPEND)) ::lseek(fd, 0, SEEK_END);
        if (fd < 0) errno = EACCES;
    }
    g_opens.fetch_add(1, std::memory_order_relaxed);
    g_open_us.fetch_add(static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count()),
                        std::memory_order_relaxed);
    return fd;
}
std::uint64_t opens() { return g_opens.load(); }
double open_ms() { return static_cast<double>(g_open_us.load()) / 1000.0; }

int mkdir(std::string_view path) {
    const auto t = tree();
    if (!t) return errno = ENOENT, -1;
    while (!path.empty() && (path.back() == '/' || path.back() == '\\')) path.remove_suffix(1);
    std::unique_lock lk(t->mu);
    if (t->walk(path) != k_none) return errno = EEXIST, -1;
    const auto cut = path.find_last_of("/\\");
    const NodeId dir = t->walk(path.substr(0, cut));
    if (dir == k_none) return errno = ENOENT, -1;
    return create(*t, dir, std::string(path.substr(cut + 1)), true) == k_none ? -1 : 0;
}
int remove(std::string_view path, bool dir) {
    const auto t = tree();
    if (!t) return errno = ENOENT, -1;
    std::unique_lock lk(t->mu);
    const NodeId i = t->walk(path);
    if (i == k_none) return errno = ENOENT, -1;
    if (dir != ((t->n[i].flags & k_dir) != 0)) return errno = dir ? ENOTDIR : EISDIR, -1;
    if (dir && t->n[i].first != k_none) return errno = ENOTEMPTY, -1;
    const NodeId r = behind(*t, i);
    if (zipped(*t, r)) return errno = EROFS, -1;
    if (dir && t->n[r].first != k_none) return errno = ENOTEMPTY, -1;
    if (!t->provider->remove(t->id_of(r))) return errno = EACCES, -1;
    t->drop(i);
    if (r != i) t->drop(r);
    return 0;
}
int rename(std::string_view from, std::string_view to) {
    const auto t = tree();
    if (!t) return errno = ENOENT, -1;
    std::unique_lock lk(t->mu);
    const NodeId i = t->walk(from);
    const auto cut = to.find_last_of("/\\");
    const NodeId dir = t->walk(to.substr(0, cut));
    if (i == k_none || dir == k_none) return errno = ENOENT, -1;
    const NodeId r = behind(*t, i);
    // only inside one folder; anybody who gets EXDEV copies the file and removes the old one
    if (t->n[i].parent != dir || (t->n[i].flags & k_dir) || zipped(*t, r)) return errno = EXDEV, -1;
    const std::string name(to.substr(cut + 1));
    if (const NodeId old = t->walk(to); old != k_none && old != i) {
        const NodeId ro = behind(*t, old);
        if (zipped(*t, ro)) return errno = EXDEV, -1;
        if (!t->provider->remove(t->id_of(ro))) return errno = EACCES, -1;
        t->drop(old);
        if (ro != old) t->drop(ro);
    }
    const std::string id = t->provider->rename(t->id_of(r), name);
    if (id.empty()) return errno = EACCES, -1;
    const auto again = [&](NodeId was, NodeId src) {
        const Node old = t->n[was];
        t->drop(was);
        const NodeId now = t->make(old.parent, name, old.flags);
        t->n[now].size = old.size, t->n[now].mtime = old.mtime, t->n[now].src = src, t->n[now].id = old.id;
        return now;
    };
    const NodeId nr = again(r, k_none);
    const auto own = t->put(id);
    t->n[nr].id = own, t->n[nr].flags |= k_own_id;
    if (r != i) again(i, nr);
    return 0;
}

} // namespace feditor::vfs
