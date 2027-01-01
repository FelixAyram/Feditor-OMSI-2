#include "ets2/archive.hpp"

#include "omsi/path_utf8.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>

extern "C" {
std::size_t ZSTD_decompress(void* dst, std::size_t dst_capacity, const void* src, std::size_t size);
unsigned ZSTD_isError(std::size_t code);
}

namespace omsi::ets2 {
namespace fs = std::filesystem;

std::string clean_path(std::string_view p) {
    std::string s;
    for (char c : p) {
        if (c == '\\') c = '/';
        if (c == '/' && (s.empty() || s.back() == '/')) continue;
        s += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

bool read_disk(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
bool write_disk(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(s.data(), static_cast<std::streamsize>(s.size()));
    f.flush();
    return static_cast<bool>(f);
}

namespace {

constexpr u64 kBig = 1ull << 30; // no file of a map, a model or a picture is larger: a broken size never takes the memory

// zlib (header) or bare deflate
std::optional<std::string> inflate_all(const std::string& in, std::size_t size, bool header) {
    std::string out(size, '\0');
    const std::size_t n = tinfl_decompress_mem_to_mem(out.data(), out.size(), in.data(), in.size(), header ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0);
    if (n == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED || n != size) return std::nullopt;
    return out;
}

// "3nK": a .sii with every byte changed by a number that goes up one by one
std::string unscramble(std::string s) {
    if (s.size() < 6 || s.rfind("3nK", 0) != 0) return s;
    u32 k = static_cast<u8>(s[5]);
    std::string out = s.substr(6);
    for (char& c : out) {
        const u32 a = k++ & 255, b = (a << 2) ^ ~a;
        c = static_cast<char>(static_cast<u8>(c) ^ static_cast<u8>((b << 3) ^ a));
    }
    return out;
}

// What an archive without its list of files has: tried by name, and the definitions by what they say.
struct Hidden {
    std::map<std::string, std::vector<DirEntry>> dirs;
    std::unordered_map<std::string, u64> files; // names given here -> the entry

    template <class Has>
    void maps(const std::vector<std::string>& names, const Has& has) {
        for (const auto& m : names) {
            auto& in = dirs["map/" + m];
            if (!in.empty()) continue;
            for (int x = -250; x <= 250; ++x)
                for (int z = -250; z <= 250; ++z) {
                    char b[32];
                    std::snprintf(b, sizeof b, "sec%+05d%+05d.base", x, z);
                    if (has("map/" + m + "/" + b)) in.push_back({b, false});
                }
            if (!in.empty()) dirs["map"].push_back({m, true});
            else dirs.erase("map/" + m);
        }
    }
    void def(u64 key, const std::string& text) {
        const std::string t = unscramble(text.substr(0, 1 << 16));
        const auto at = t.find("SiiNunit");
        if (at > 3) return;
        static constexpr const char* kKinds[][2] = {{"road_look", "road_look"}, {"prefab_model", "prefab"}, {"model_def", "model"}, {"sign_model", "sign"}};
        for (const auto& k : kKinds) {
            const auto i = t.find(k[0]);
            if (i == std::string::npos || i == 0 || !std::strchr(" \t\r\n{}", t[i - 1])) continue;
            const auto c = t.find_first_not_of(" \t\r\n", i + std::strlen(k[0]));
            if (c == std::string::npos || t[c] != ':') continue;
            const std::string name = std::string(k[1]) + ".hidden" + std::to_string(files.size()) + ".sii";
            dirs["def/world"].push_back({name, false});
            files["def/world/" + name] = key;
            return;
        }
    }
    [[nodiscard]] std::optional<std::vector<DirEntry>> list(const std::string& p) const {
        const auto it = dirs.find(p);
        if (it == dirs.end()) return std::nullopt;
        return it->second;
    }
};
constexpr u32 kMostText = 8u << 20; // no definition is larger

struct Disk {
    std::ifstream f;
    u64 size = 0;
    explicit Disk(const fs::path& p) : f(p, std::ios::binary) {
        if (!f) return;
        f.seekg(0, std::ios::end);
        size = static_cast<u64>(f.tellg());
    }
    std::optional<std::string> at(u64 off, u64 n) {
        if (n > kBig || off > size || n > size - off) return std::nullopt;
        std::string s(static_cast<std::size_t>(n), '\0');
        f.clear();
        f.seekg(static_cast<std::streamoff>(off));
        f.read(s.data(), static_cast<std::streamsize>(n));
        if (static_cast<u64>(f.gcount()) != n) return std::nullopt;
        return s;
    }
};

class HashFs1 final : public Archive {
public:
    Disk d;
    u16 salt = 0;
    struct E {
        u64 off;
        u32 flags, size, packed;
    };
    std::unordered_map<u64, E> es;
    Hidden hidden;
    [[nodiscard]] u64 key(const std::string& p) const {
        const auto it = hidden.files.find(p);
        return it == hidden.files.end() ? path_hash(p, salt) : it->second;
    }

    HashFs1(const fs::path& p, u16 s, u32 n, u32 start) : d(p), salt(s) {
        const auto t = d.at(start, static_cast<u64>(n) * 32);
        if (!t) throw std::runtime_error("table");
        Reader r(*t);
        for (u32 i = 0; i < n; ++i) {
            const u64 h = r.get<u64>(), off = r.get<u64>();
            const u32 flags = r.get<u32>();
            r.get<u32>(); // crc
            const u32 size = r.get<u32>(), packed = r.get<u32>();
            es[h] = {off, flags, size, packed};
        }
    }
    std::optional<std::string> raw(const std::string& path, bool want_dir) { return raw(key(path), want_dir); }
    std::optional<std::string> raw(u64 k, bool want_dir) {
        const auto it = es.find(k);
        if (it == es.end() || ((it->second.flags & 1) != 0) != want_dir) return std::nullopt;
        const E& e = it->second;
        if (e.flags & 8) {
            ++locked;
            return std::nullopt;
        }
        auto s = d.at(e.off, (e.flags & 2) ? e.packed : e.size);
        if (!s || !(e.flags & 2)) return s;
        return e.size > kBig ? std::nullopt : inflate_all(*s, e.size, true);
    }
    void find_hidden(const std::vector<std::string>& maps) override {
        if (!list("map")) hidden.maps(maps, [&](const std::string& p) { return has(p); });
        if (list("def/world")) return;
        for (const auto& [k, e] : es)
            if (!(e.flags & 9) && e.size < kMostText)
                if (const auto s = raw(k, false)) hidden.def(k, *s);
    }
    std::optional<std::string> read(const std::string& p) override { return raw(p, false); }
    bool has(const std::string& p) override {
        const auto it = es.find(key(p));
        return it != es.end() && !(it->second.flags & 1);
    }
    std::optional<std::vector<DirEntry>> list(const std::string& p) override {
        const auto s = raw(p, true);
        if (!s) return hidden.list(p);
        std::vector<DirEntry> out;
        for (std::size_t i = 0; i < s->size();) {
            std::size_t e = s->find('\n', i);
            if (e == std::string::npos) e = s->size();
            std::string n = s->substr(i, e - i);
            i = e + 1;
            if (!n.empty() && n.back() == '\r') n.pop_back();
            if (n.empty()) continue;
            const bool dir = n[0] == '*';
            out.push_back({dir ? n.substr(1) : n, dir});
        }
        return out;
    }
};

class HashFs2 final : public Archive {
public:
    Disk d;
    u16 salt = 0;
    struct E {
        u32 meta;
        u16 count;
        u8 flags;
    };
    std::unordered_map<u64, E> es;
    std::vector<u32> meta;
    Hidden hidden;
    [[nodiscard]] u64 key(const std::string& p) const {
        const auto it = hidden.files.find(p);
        return it == hidden.files.end() ? path_hash(p, salt) : it->second;
    }
    void find_hidden(const std::vector<std::string>& maps) override {
        if (!list("map")) hidden.maps(maps, [&](const std::string& p) { return has(p); });
        if (list("def/world")) return;
        for (const auto& [k, e] : es) {
            const u32* m = (e.flags & 1) ? nullptr : part(e, 128, 4);
            if (!m || (m[1] & 0x0fffffff) >= kMostText) continue;
            if (const auto s = plain(m)) hidden.def(k, *s);
        }
    }

    explicit HashFs2(const fs::path& p) : d(p) {
        const auto h = d.at(0, 53);
        if (!h) throw std::runtime_error("header");
        Reader r(*h);
        r.skip(6);
        salt = r.get<u16>();
        r.skip(4);
        const u32 n = r.get<u32>(), tab = r.get<u32>(), nm = r.get<u32>(), mtab = r.get<u32>();
        const u64 at = r.get<u64>(), mat = r.get<u64>();
        const auto table = [&](u64 off, u32 packed, u64 size) {
            auto s = d.at(off, packed);
            if (!s || size > kBig) throw std::runtime_error("table");
            if (packed == size) return *s;
            auto u = inflate_all(*s, static_cast<std::size_t>(size), true);
            if (!u) throw std::runtime_error("table");
            return *u;
        };
        const std::string et = table(at, tab, static_cast<u64>(n) * 16), mt = table(mat, mtab, static_cast<u64>(nm) * 4);
        meta.resize(nm);
        std::memcpy(meta.data(), mt.data(), mt.size());
        Reader e(et);
        for (u32 i = 0; i < n; ++i) {
            const u64 hash = e.get<u64>();
            const u32 m = e.get<u32>();
            const u16 c = e.get<u16>();
            const u8 f = e.get<u8>();
            e.get<u8>();
            es[hash] = {m, c, f};
        }
    }
    // where the values of one kind of metadata of an entry are
    const u32* part(const E& e, u8 kind, std::size_t n) const {
        for (u32 i = 0; i < e.count; ++i) {
            const u64 k = static_cast<u64>(e.meta) + i;
            if (k >= meta.size()) return nullptr;
            const u32 v = meta[static_cast<std::size_t>(k)];
            if ((v >> 24) != kind) continue;
            const u32 at = v & 0xffffff;
            return static_cast<u64>(at) + n <= meta.size() ? &meta[at] : nullptr;
        }
        return nullptr;
    }
    std::optional<std::string> plain(const u32* m) {
        const u32 packed = m[0] & 0x0fffffff, how = m[0] >> 28, size = m[1] & 0x0fffffff;
        const u64 off = static_cast<u64>(m[3]) * 16;
        auto s = d.at(off, how ? packed : size);
        if (!s || how == 0) return s;
        if (how == 1) return inflate_all(*s, size, true);
        if (how == 2) return inflate_all(*s, size, false);
        if (how == 4) {
            std::string out(size, '\0');
            const std::size_t n = ZSTD_decompress(out.data(), out.size(), s->data(), s->size());
            if (ZSTD_isError(n) || n != size) return std::nullopt;
            return out;
        }
        return std::nullopt; // GDeflate
    }
    std::optional<std::string> read(const std::string& p) override {
        const auto it = es.find(key(p));
        if (it == es.end() || (it->second.flags & 1)) return std::nullopt;
        const u32* m = part(it->second, 128, 4);
        return m ? plain(m) : std::nullopt;
    }
    std::optional<PackedTexture> texture(const std::string& p) override {
        const auto it = es.find(path_hash(p, salt));
        if (it == es.end()) return std::nullopt;
        const u32* img = part(it->second, 1, 2);
        if (!img) return std::nullopt;
        PackedTexture t;
        t.width = (img[0] & 0xffff) + 1;
        t.height = (img[0] >> 16) + 1;
        t.mips = 1 + (img[1] & 15);
        t.dxgi = (img[1] >> 4) & 255;
        for (const u8 kind : {u8(130), u8(131), u8(132)}) { // whole, or only the small ones at the end: what there is
            const u32* m = part(it->second, kind, 4);
            if (!m || !t.pixels.empty()) continue;
            if (kind != 132) break; // (split in several: not put together)
            if (auto s = plain(m)) t.pixels = std::move(*s);
        }
        return t;
    }
    bool has(const std::string& p) override {
        const auto it = es.find(key(p));
        return it != es.end() && !(it->second.flags & 1);
    }
    std::optional<std::vector<DirEntry>> list(const std::string& p) override {
        const auto it = es.find(path_hash(p, salt));
        if (it == es.end() || !(it->second.flags & 1)) return hidden.list(p);
        const u32* m = part(it->second, 129, 4);
        if (!m) return std::nullopt;
        const auto s = plain(m);
        if (!s) return std::nullopt;
        std::vector<DirEntry> out;
        try {
            Reader r(*s);
            const u32 n = r.count(1);
            std::vector<u8> len(n);
            for (auto& l : len) l = r.get<u8>();
            for (const u8 l : len) {
                std::string name(l, '\0');
                for (char& c : name) c = r.get<char>();
                const bool dir = !name.empty() && name[0] == '/';
                out.push_back({dir ? name.substr(1) : name, dir});
            }
        } catch (const std::exception&) {}
        return out;
    }
};

// A .zip or a folder: its names are known, so what is in each folder comes from them.
class Named : public Archive {
public:
    std::map<std::string, std::vector<DirEntry>> dirs;
    void name(const std::string& p) {
        std::string at = p;
        bool dir = false;
        for (;;) {
            const auto cut = at.rfind('/');
            const std::string up = cut == std::string::npos ? std::string() : at.substr(0, cut), last = cut == std::string::npos ? at : at.substr(cut + 1);
            const bool seen = dirs.count(up) > 0;
            auto& d = dirs[up];
            if (!dir || std::none_of(d.begin(), d.end(), [&](const DirEntry& e) { return e.name == last; })) d.push_back({last, dir});
            if (seen || up.empty()) break;
            at = up;
            dir = true;
        }
    }
    std::optional<std::vector<DirEntry>> list(const std::string& p) override {
        const auto it = dirs.find(p);
        if (it == dirs.end()) return std::nullopt;
        return it->second;
    }
};

class Zip final : public Named {
public:
    Disk d;
    mz_zip_archive z{};
    std::unordered_map<std::string, mz_uint> at;

    static size_t pull(void* me, mz_uint64 off, void* buf, size_t n) {
        auto& f = static_cast<Disk*>(me)->f;
        f.clear();
        f.seekg(static_cast<std::streamoff>(off));
        f.read(static_cast<char*>(buf), static_cast<std::streamsize>(n));
        return static_cast<size_t>(f.gcount());
    }
    explicit Zip(const fs::path& p) : d(p) {
        z.m_pRead = pull;
        z.m_pIO_opaque = &d;
        if (!mz_zip_reader_init(&z, d.size, 0)) throw std::runtime_error("zip");
        for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); ++i) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&z, i, &st) || st.m_is_directory) continue;
            const std::string n = clean_path(st.m_filename);
            if (n.empty() || n.find("..") != std::string::npos || !at.emplace(n, i).second) continue;
            name(n);
        }
    }
    ~Zip() override { mz_zip_reader_end(&z); }
    std::optional<std::string> read(const std::string& p) override {
        const auto it = at.find(p);
        if (it == at.end()) return std::nullopt;
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, it->second, &st) || st.m_uncomp_size > kBig) return std::nullopt;
        if (st.m_is_encrypted) {
            auto s = unlock ? marked_only(st) : std::nullopt;
            if (!s) ++locked;
            return s;
        }
        std::string s(static_cast<std::size_t>(st.m_uncomp_size), '\0');
        if (!s.empty() && !mz_zip_reader_extract_to_mem(&z, it->second, s.data(), s.size(), 0)) return std::nullopt;
        return s;
    }
    // Marked as if it had a password, with its bytes as they are: one that has it is 12 bytes longer, or does not unpack.
    std::optional<std::string> marked_only(const mz_zip_archive_file_stat& st) {
        const auto h = d.at(st.m_local_header_ofs, 30);
        if (!h || h->compare(0, 4, "PK\x03\x04") != 0) return std::nullopt;
        Reader r(*h);
        r.skip(26);
        const u64 name = r.get<u16>(), extra = r.get<u16>();
        auto s = d.at(st.m_local_header_ofs + 30 + name + extra, st.m_comp_size);
        if (!s) return std::nullopt;
        if (st.m_method == 0) return st.m_comp_size == st.m_uncomp_size ? s : std::nullopt;
        return st.m_method == 8 ? inflate_all(*s, static_cast<std::size_t>(st.m_uncomp_size), false) : std::nullopt;
    }
    bool has(const std::string& p) override { return at.count(p) > 0; }
};

class Folder final : public Named {
public:
    std::unordered_map<std::string, fs::path> at;
    explicit Folder(const fs::path& root) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            const std::string n = clean_path(path_utf8(it->path().lexically_relative(root)));
            if (at.emplace(n, it->path()).second) name(n);
        }
    }
    std::optional<std::string> read(const std::string& p) override {
        const auto it = at.find(p);
        std::string s;
        if (it == at.end() || !read_disk(it->second, s)) return std::nullopt;
        return s;
    }
    bool has(const std::string& p) override { return at.count(p) > 0; }
};

} // namespace

bool Files::add(const fs::path& p, bool game, std::string& why) {
    const std::size_t before = mounts_.size();
    if (!open(p, game, why)) return false;
    if (!unlock || game || mounts_.size() == before) return true;
    Archive& a = *mounts_.back().a;
    a.unlock = true;
    // the names a map may have: the game's own, and the words of the file's name
    std::vector<std::string> names{"europe", "usa"};
    const std::string stem = lower(path_utf8(p.stem()));
    names.push_back(stem);
    std::string word, joined;
    for (const char c : stem + " ") {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            word += c;
            continue;
        }
        if (word.empty()) continue;
        joined += (joined.empty() ? "" : "_") + word;
        names.push_back(word);
        names.push_back(joined);
        word.clear();
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    a.find_hidden(names);
    return true;
}
bool Files::open(const fs::path& p, bool game, std::string& why) {
    std::error_code ec;
    try {
        if (fs::is_directory(p, ec)) {
            mounts_.push_back({std::make_unique<Folder>(p), game});
            return true;
        }
        std::ifstream f(p, std::ios::binary);
        char h[20]{};
        f.read(h, sizeof h);
        if (!f) {
            why = "El archivo no se pudo leer o está cortado.";
            return false;
        }
        if (std::memcmp(h, "SCS#", 4) != 0) {
            mounts_.push_back({std::make_unique<Zip>(p), game});
            return true;
        }
        Reader r(h, sizeof h);
        r.skip(4);
        const u16 version = r.get<u16>(), salt = r.get<u16>();
        if (r.get<u32>() != 0x59544943u) { // "CITY"
            why = "El archivo usa una protección que no se abre.";
            return false;
        }
        if (version == 1) {
            const u32 n = r.get<u32>(), start = r.get<u32>();
            mounts_.push_back({std::make_unique<HashFs1>(p, salt, n, start), game});
        } else if (version == 2) {
            mounts_.push_back({std::make_unique<HashFs2>(p), game});
        } else {
            why = "El archivo .scs es de una versión que no se conoce.";
            return false;
        }
        return true;
    } catch (const std::exception&) {
        why = "El archivo está dañado, cifrado o protegido: no se abre.";
        return false;
    }
}

std::optional<std::string> Files::read(const std::string& path, bool* game) {
    const std::string p = clean_path(path);
    for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it) {
        if (!it->a->has(p)) continue;
        if (game) *game = it->game;
        auto s = it->a->read(p);
        if (s && it->a->unlock) return unscramble(std::move(*s));
        return s;
    }
    return std::nullopt;
}
std::optional<PackedTexture> Files::texture(const std::string& path, bool* game) {
    const std::string p = clean_path(path);
    for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it) {
        if (!it->a->has(p)) continue;
        if (game) *game = it->game;
        return it->a->texture(p);
    }
    return std::nullopt;
}
bool Files::has(const std::string& path, bool* game) {
    const std::string p = clean_path(path);
    for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it)
        if (it->a->has(p)) {
            if (game) *game = it->game;
            return true;
        }
    return false;
}
std::vector<DirEntry> Files::list(const std::string& path) {
    const std::string p = clean_path(path);
    std::vector<DirEntry> out;
    std::unordered_set<std::string> seen;
    for (auto& m : mounts_)
        if (const auto l = m.a->list(p))
            for (const auto& e : *l)
                if (seen.insert(lower(e.name)).second) out.push_back({lower(e.name), e.dir});
    return out;
}
int Files::locked() const {
    int n = 0;
    for (const auto& m : mounts_) n += m.a->locked;
    return n;
}

} // namespace omsi::ets2
