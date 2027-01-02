#include "omsi/omsi_cleaner.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <initializer_list>
#include <map>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace omsi::cleaner {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kTextures[] = {".dds", ".bmp", ".png", ".tga", ".jpg", ".jpeg"};
constexpr std::string_view kFollowed[] = {".sco", ".sli", ".o3d", ".x", ".cfg", ".osc", ".txt"};
// folders a season or the night keeps its own version of a texture in
constexpr std::string_view kSeasons[] = {"spring", "summer", "summerdry", "fall", "autumn", "winter", "wintersnow", "wintersnowfall", "night"};
// of .feditor: what was downloaded or listed there says nothing of a map
constexpr std::string_view kNotMaps[] = {"osm", "gtfs", "catalogo", "citygml", "lineas_viejas", "limpieza"};

template <class L> bool among(const L& list, std::string_view s) { return std::find(std::begin(list), std::end(list), s) != std::end(list); }

char low(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool word(char c) { return (c >= '0' && c <= '9') || (low(c) >= 'a' && low(c) <= 'z') || c == '_'; }

std::string utf8(const fs::path& p) {
    const auto u = p.generic_u8string();
    return {u.begin(), u.end()};
}
std::string_view ext_of(std::string_view key) {
    const auto slash = key.rfind('/'), dot = key.rfind('.');
    return dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash) ? std::string_view{} : key.substr(dot);
}
std::string_view name_of(std::string_view key) { return key.substr(key.rfind('/') + 1); } // (npos + 1 = 0)
std::string_view dir_of(std::string_view key) {
    const auto slash = key.rfind('/');
    return slash == std::string_view::npos ? std::string_view{} : key.substr(0, slash);
}
std::string_view without_ext(std::string_view key) { return key.substr(0, key.size() - ext_of(key).size()); }
std::string join(std::string_view a, std::string_view b) {
    std::string s(a);
    if (!s.empty() && !b.empty()) s += '/';
    return s.append(b);
}
std::string_view package_of(std::string_view key) { // "sceneryobjects/name"; a file right in there is its own
    const auto a = key.find('/');
    return a == std::string_view::npos ? key : key.substr(0, key.find('/', a + 1));
}

std::optional<std::string> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::string s;
    f.seekg(0, std::ios::end);
    const auto n = f.tellg();
    if (n < 0) return std::nullopt;
    f.seekg(0);
    try {
        s.resize(static_cast<std::size_t>(n));
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (n > 0 && !f.read(s.data(), n)) return std::nullopt;
    return s;
}
// Text of 16 bits becomes one byte a letter; any letter that is not English will do for the rest (path_key).
std::string plain(std::string s) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    if (s.size() < 4) return s;
    bool little = at(0) == 0xFF && at(1) == 0xFE, big = at(0) == 0xFE && at(1) == 0xFF;
    if (!little && !big) { // without its mark: text has no zeros of its own
        little = at(0) && !at(1) && at(2) && !at(3);
        big = !at(0) && at(1) && !at(2) && at(3);
    }
    if (!little && !big) return s;
    std::string o;
    o.reserve(s.size() / 2);
    for (std::size_t i = 0; i + 1 < s.size(); i += 2) {
        const unsigned c = little ? at(i) | at(i + 1) << 8 : at(i) << 8 | at(i + 1);
        o += c < 0x80 ? static_cast<char>(c) : static_cast<char>(0xFF);
    }
    return o;
}

struct File {
    fs::path rel;
    std::string key;
    std::uintmax_t bytes = 0;
    bool texture = false;
    bool listed = true; // false: reached through a link, it is not in this folder
    bool used = false;
};

// Everything under a folder, through links as well (a library is often kept on another disk); each real folder once.
struct Walk {
    std::function<void(const fs::directory_entry&, const fs::path& rel, bool linked)> file;
    std::function<void(const fs::path& rel)> unread;
    std::function<bool(const fs::path& rel, int depth)> enter; // false: not that one
    const std::atomic<bool>* stop = nullptr;
    std::unordered_set<std::string> links;

    void go(const fs::path& dir, const fs::path& rel, int depth = 0, bool linked = false) {
        if (depth > 40) return unread(rel);
        std::error_code ec;
        fs::directory_iterator it(dir, ec), end;
        if (ec) return unread(rel);
        while (it != end) {
            if (*stop) return;
            const auto& e = *it;
            const auto name = rel / e.path().filename();
            std::error_code e2;
            const auto st = fs::status(e.path(), e2);
            if (fs::is_directory(st)) {
                std::error_code e3;
                const bool link = fs::symlink_status(e.path(), e3).type() != fs::file_type::directory;
                bool in = !enter || enter(name, depth);
                if (in && link) {
                    const auto real = fs::canonical(e.path(), e3);
                    in = !e3 && links.insert(utf8(real)).second;
                    if (e3) unread(name);
                }
                if (in) go(e.path(), name, depth + 1, linked || link);
            } else if (fs::is_regular_file(st)) {
                file(e, name, linked || fs::symlink_status(e.path(), e2).type() != fs::file_type::regular);
            } else {
                unread(name);
            }
            it.increment(ec);
            if (ec) return unread(rel);
        }
    }
};

struct Scanner {
    const fs::path& root;
    Progress& p;
    Result out;
    std::vector<File> files;
    std::unordered_map<std::string, int> by_path;
    std::unordered_map<std::string, std::vector<int>> by_name;    // file name -> files
    std::unordered_map<std::string, std::vector<int>> by_picture; // folder/name without extension -> textures, its seasons too
    std::unordered_map<std::string, std::vector<int>> by_stem;    // name without extension -> textures
    std::unordered_set<std::string> asked;
    std::deque<int> queue;

    void unread(const std::string& show) {
        if (std::find(out.unread.begin(), out.unread.end(), show) == out.unread.end()) out.unread.push_back(show);
    }
    void use(int i) {
        File& f = files[static_cast<std::size_t>(i)];
        if (f.used) return;
        f.used = true;
        if (!f.texture) queue.push_back(i);
    }
    void use_all_in(std::string_view dir, bool only_textures) {
        const std::string head = std::string(dir) + "/";
        for (std::size_t i = 0; i < files.size(); ++i)
            if ((files[i].texture || !only_textures) && (files[i].key == dir || files[i].key.starts_with(head))) use(static_cast<int>(i));
    }

    void add_content(const fs::path& rel, std::uintmax_t bytes, bool linked) {
        File f;
        f.key = path_key(utf8(rel));
        const auto ext = ext_of(f.key);
        f.texture = among(kTextures, ext);
        if (f.key.empty() || (!f.texture && !among(kFollowed, ext))) return;
        f.rel = rel, f.bytes = bytes, f.listed = !linked;
        const int i = static_cast<int>(files.size());
        by_path.emplace(f.key, i); // (two names that only differ in letters that are not English: by_name has both)
        by_name[std::string(name_of(f.key))].push_back(i);
        if (f.texture) {
            // "a.bmp.dds" answers for "a.bmp" as well
            std::vector<std::string> stems{std::string(without_ext(name_of(f.key)))};
            if (among(kTextures, ext_of(stems[0]))) stems.push_back(std::string(without_ext(stems[0])));
            for (const auto& s : stems) {
                by_stem[s].push_back(i);
                // the folder it is in and, while that one is a season's or is inside "texture", the ones above
                for (std::string_view d = dir_of(f.key);;) {
                    by_picture[join(d, s)].push_back(i);
                    const auto up = dir_of(d);
                    const bool inside = (std::string("/") + std::string(up) + "/").find("/texture/") != std::string::npos;
                    if (up.empty() || !(inside || among(kSeasons, name_of(d)))) break;
                    d = up;
                }
            }
        }
        files.push_back(std::move(f));
    }

    bool found(const std::string& key, bool texture) {
        if (key.empty()) return false;
        if (texture) {
            const auto it = by_picture.find(std::string(without_ext(key)));
            if (it == by_picture.end()) return false;
            for (const int i : it->second) use(i);
            return true;
        }
        const auto it = by_path.find(key);
        if (it == by_path.end()) return false;
        // (twins: see add_content)
        for (const int i : by_name[std::string(name_of(key))])
            if (files[static_cast<std::size_t>(i)].key == key) use(i);
        return true;
    }
    // A name said by a file of that folder. Every place where it may be counts, not only the first. guess: one that is
    // nowhere keeps whatever is called the same.
    void name_said(std::string_view dir, const std::string& said, bool guess) {
        std::string s;
        for (const char c : said) s += c == '\\' ? '/' : low(c);
        while (!s.empty() && (s.front() == '/' || s.front() == ' ')) s.erase(s.begin());
        if (s.empty() || !asked.insert(std::string(dir) + '\n' + s).second) return;
        const auto ext = ext_of(s);
        const bool texture = among(kTextures, ext);
        bool any = false;
        for (std::string_view d = dir;; d = dir_of(d)) {
            for (const std::string_view sub : {"", "texture", "model", "script"}) any |= found(path_key(join(join(d, sub), s)), texture);
            if (d.empty()) break;
        }
        for (const std::string_view top : {"sceneryobjects/", "splines/"}) {
            any |= found(path_key(std::string(top) + s), texture);
            if (const auto at = s.find(top); at != std::string::npos && at) any |= found(path_key(std::string_view(s).substr(at)), texture); // (a whole path, with its disk)
        }
        if (any || !guess) return;
        const std::string name = path_key(name_of(s));
        if (name.empty()) return;
        const auto& names = texture ? by_stem : by_name;
        if (const auto it = names.find(texture ? std::string(without_ext(name)) : name); it != names.end())
            for (const int i : it->second) use(i);
    }

    void follow(const File f) { // (a copy: nothing here may move under it)
        const auto bytes = read_file(root / f.rel);
        ++p.files;
        // a mesh kept compressed: "xof 0303tzip", "bzip"
        const bool shut = bytes && ext_of(f.key) == ".x" && bytes->size() > 12 && bytes->substr(0, 3) == "xof" && bytes->substr(9, 3) == "zip";
        if (!bytes || shut) {
            unread(utf8(f.rel));
            use_all_in(package_of(f.key), false);
            return;
        }
        const std::string text = plain(*bytes);
        std::string_view dir = dir_of(f.key);
        for (const auto& s : names_in(text)) name_said(dir, s, true);

        // Textures whose names are put together while it runs: all those of the object
        std::string_view home = dir;
        while (among(std::initializer_list<std::string_view>{"model", "script", "texture", "sound"}, name_of(home)) && !dir_of(home).empty()) home = dir_of(home);
        bool made_up = false;
        const auto ext = ext_of(f.key);
        if (ext == ".sco" || ext == ".cfg" || ext == ".osc") {
            std::string l = text;
            for (char& c : l) c = low(c);
            made_up = l.find("[matl_freetex]") != std::string::npos || l.find("[ctc]") != std::string::npos || l.find("[ctctexture]") != std::string::npos;
            for (const auto t : kTextures) made_up = made_up || l.find("\"" + std::string(t)) != std::string::npos;
        }
        if (made_up) use_all_in(home, true);
    }

    // ---- what is not content: the maps, and whatever else may name an object ----
    struct Root {
        fs::path rel;
        bool map = false; // a map's (or a copy of one): what it says has to be known
    };
    std::vector<Root> roots;

    void find_roots() {
        static constexpr std::string_view text[] = {".map", ".cfg", ".txt", ".osc", ".sco", ".sli", ".bus", ".ovh", ".zug", ".hum", ".ttp", ".ttr", ".ttl", ".ini", ".xml", ".csv", ".json", ".lua"};
        Walk w;
        w.stop = &p.stop;
        const auto top_of = [](const fs::path& rel) { return rel.empty() ? std::string{} : path_key(utf8(*rel.begin())); };
        w.enter = [&](const fs::path& rel, int depth) {
            const auto top = top_of(rel);
            if (top == "sceneryobjects" || top == "splines" || top == "fonts" || top == "texture" || top == "sound") return false;
            return !(top == ".feditor" && depth == 1 && among(kNotMaps, path_key(utf8(rel.filename()))));
        };
        w.unread = [&](const fs::path& rel) {
            const auto top = top_of(rel);
            if (top == "maps" || top == ".feditor" || rel.empty()) out.map_unread = true;
            unread(rel.empty() ? std::string(".") : utf8(rel));
        };
        w.file = [&](const fs::directory_entry&, const fs::path& rel, bool) {
            const auto key = path_key(utf8(rel));
            const auto top = top_of(rel);
            const auto ext = ext_of(key);
            const bool deep = key.find('/') != std::string::npos;
            const bool map = top == "maps" || top == "template" || (top == ".feditor" && deep);
            if (map ? !(among(text, ext) || ext == ".bin") : !among(text, ext)) return; // (.bin: the restore points' copies)
            if (top == ".feditor" && std::count(key.begin(), key.end(), '/') < 2) return; // (Feditor's own lists, not a map)
            if (!deep && name_of(key).find("log") != std::string_view::npos) return; // (OMSI's log names what it did not find)
            roots.push_back({rel, map});
        };
        w.go(root, {});
    }

    void read_root(const Root& r, std::unordered_set<std::string>& maps) {
        const auto key = path_key(utf8(r.rel));
        const auto bytes = read_file(root / r.rel);
        ++p.files;
        const bool tile = ext_of(key) == ".map";
        std::string text = bytes ? plain(*bytes) : std::string{};
        // a tile full of zeros (the PC went off while it was being saved) says nothing of what was on it
        if (!bytes || (tile && !text.empty() && text.find('[') == std::string::npos)) {
            unread(utf8(r.rel));
            out.map_unread |= r.map;
            return;
        }
        if (tile && key.starts_with("maps/")) ++out.tiles, maps.insert(std::string(dir_of(key)));
        for (const auto& s : names_in(text)) name_said(dir_of(key), s, r.map);
    }

    void run(const std::function<bool(const std::string&)>& from_game) {
        p.stage = Progress::Listing;
        std::unordered_set<std::string> shut;
        for (const char* top : {"Sceneryobjects", "Splines"}) {
            // (as it is written on this disk)
            std::error_code ec;
            for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
                const auto name = it->path().filename();
                if (path_key(utf8(name)) != path_key(top)) continue;
                std::error_code e2;
                const bool link = fs::symlink_status(it->path(), e2).type() != fs::file_type::directory;
                Walk w;
                w.stop = &p.stop;
                w.unread = [&](const fs::path& rel) { unread(utf8(rel)), shut.insert(path_key(utf8(rel))); };
                w.file = [&](const fs::directory_entry& e, const fs::path& rel, bool linked) {
                    std::error_code e3;
                    const auto n = e.file_size(e3);
                    add_content(rel, e3 ? 0 : n, linked);
                    ++p.files;
                };
                w.go(it->path(), name, 0, link);
            }
        }
        find_roots();
        if (p.stop) return;
        for (const auto& s : shut) use_all_in(package_of(s), false);

        p.stage = Progress::Maps;
        p.files = 0;
        std::unordered_set<std::string> maps;
        for (std::size_t i = 0; i < roots.size(); ++i) {
            if (p.stop) return;
            p.frac = static_cast<float>(i) / static_cast<float>(roots.size());
            read_root(roots[i], maps);
        }
        out.maps = static_cast<int>(maps.size());
        if (out.map_unread || out.tiles == 0) return; // (with no map at all everything would be too much)

        p.stage = Progress::Following;
        for (std::size_t n = 1; !queue.empty(); ++n) {
            if (p.stop) return;
            const int i = queue.front();
            queue.pop_front();
            follow(files[static_cast<std::size_t>(i)]);
            p.frac = static_cast<float>(n) / static_cast<float>(n + queue.size());
        }

        std::map<std::string, std::uintmax_t> weight;
        for (const auto& f : files) {
            const auto ext = ext_of(f.key);
            if (f.used || !f.listed) continue;
            // a picture out of a "texture" folder may be anything (a photo of the author's, a menu): it is not for here to say
            if (f.texture ? f.key.find("/texture/") == std::string::npos : ext != ".sco" && ext != ".sli") continue;
            Item it;
            it.rel = f.rel, it.show = utf8(f.rel), it.bytes = f.bytes;
            it.package = std::string(package_of(it.show));
            it.kind = f.texture ? Kind::Texture : ext == ".sco" ? Kind::Object : Kind::Spline;
            if (from_game) {
                std::string l = it.show;
                for (char& c : l) c = c == '/' ? '\\' : low(c);
                it.from_game = from_game(l);
            }
            out.bytes += it.bytes;
            weight[it.package] += it.bytes;
            out.items.push_back(std::move(it));
        }
        std::sort(out.items.begin(), out.items.end(), [&](const Item& a, const Item& b) {
            if (a.package != b.package) {
                const auto x = weight[a.package], y = weight[b.package];
                return x != y ? x > y : a.package < b.package;
            }
            return a.bytes != b.bytes ? a.bytes > b.bytes : a.show < b.show;
        });
    }
};

fs::path store(const fs::path& root) { return root / ".feditor" / "limpieza"; }

// Only what scan() lists may be moved, whatever it is asked for
bool movable(const fs::path& rel) {
    const auto key = path_key(utf8(rel));
    if (rel.is_absolute() || rel.has_root_name() || (!key.starts_with("sceneryobjects/") && !key.starts_with("splines/"))) return false;
    const auto ext = ext_of(key);
    return ext == ".sco" || ext == ".sli" || among(kTextures, ext);
}

} // namespace

std::string path_key(std::string_view path) {
    std::string flat;
    bool odd = false;
    for (const char c : path) { // letters that are not English are written in as many ways as there are code pages: all one
        const bool o = static_cast<unsigned char>(c) >= 0x80;
        if (!o) flat += c == '\\' ? '/' : low(c);
        else if (!odd) flat += '?';
        odd = o;
    }
    while (!flat.empty() && flat.back() == ' ') flat.pop_back();
    std::vector<std::string_view> parts;
    const std::string_view v = flat;
    for (std::size_t a = 0; a <= v.size();) {
        const auto b = (std::min)(v.find('/', a), v.size());
        const auto part = v.substr(a, b - a);
        a = b + 1;
        if (part.empty() || part == ".") continue;
        if (part != "..") parts.push_back(part);
        else if (parts.empty()) return {};
        else parts.pop_back();
    }
    std::string out;
    for (const auto part : parts) out = join(out, part);
    return out;
}

std::vector<std::string> names_in(std::string_view b) {
    std::vector<std::string> out;
    const auto add = [&](std::string_view s) {
        while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
        if (!s.empty()) out.emplace_back(s);
    };
    for (std::size_t at = 0; at < b.size(); ++at) {
        const void* dot = std::memchr(b.data() + at, '.', b.size() - at);
        if (!dot) break;
        at = static_cast<std::size_t>(static_cast<const char*>(dot) - b.data());
        const auto here = [&](std::string_view ext) {
            if (b.size() - at < ext.size()) return false;
            for (std::size_t i = 1; i < ext.size(); ++i)
                if (low(b[at + i]) != ext[i]) return false;
            const std::size_t end = at + ext.size();
            const bool whole = end == b.size() || !word(b[end]);
            std::size_t from = at;
            while (from > 0 && at - from < 300 && static_cast<unsigned char>(b[from - 1]) >= 0x20 && b[from - 1] != '"') --from;
            // in a mesh the name has its length before it, and what comes next may look like a letter
            for (std::size_t i = from; i < at; ++i)
                if (i > 0 && static_cast<unsigned char>(b[i - 1]) == end - i) add(b.substr(i, end - i));
            if (!whole) return true;
            const auto line = b.substr(from, end - from);
            add(line);
            if (const auto cut = line.find_last_of("=,;|"); cut != std::string_view::npos) add(line.substr(cut + 1));
            return true;
        };
        for (const auto ext : kTextures) here(ext);
        for (const auto ext : kFollowed) here(ext);
    }
    return out;
}

Result scan(const fs::path& omsi_root, Progress& p, const std::function<bool(const std::string&)>& from_game) {
    Scanner s{omsi_root, p, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    s.run(from_game);
    if (p.stop) {
        s.out.items.clear();
        s.out.cancelled = true;
    }
    p.stage = Progress::Done;
    p.frac = 1.f;
    return std::move(s.out);
}

Moved set_aside(const fs::path& omsi_root, const std::vector<Item>& items, Progress& p) {
    Moved m;
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    char name[32];
    std::strftime(name, sizeof(name), "%Y%m%d_%H%M%S", &t);
    std::error_code ec;
    m.batch = store(omsi_root) / name;
    for (int i = 2; fs::exists(m.batch, ec); ++i) m.batch = store(omsi_root) / (std::string(name) + "_" + std::to_string(i));
    for (std::size_t i = 0; i < items.size() && !p.stop; ++i) {
        p.frac = static_cast<float>(i) / static_cast<float>(items.size());
        const auto& it = items[i];
        const auto from = omsi_root / it.rel, to = m.batch / it.rel;
        ec.clear();
        // another file than the one that was listed: it was written since
        bool ok = movable(it.rel) && fs::file_size(from, ec) == it.bytes && !ec;
        if (ok) fs::create_directories(to.parent_path(), ec), ok = !ec;
        if (ok) fs::rename(from, to, ec), ok = !ec; // (the same disk: nothing is copied)
        if (ok) m.done.push_back(i), m.bytes += it.bytes;
        else m.failed.push_back(it.show);
    }
    p.frac = 1.f;
    return m;
}

std::vector<Batch> batches(const fs::path& omsi_root) {
    std::vector<Batch> out;
    std::error_code ec;
    for (fs::directory_iterator it(store(omsi_root), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        Batch b;
        b.dir = it->path();
        const auto n = utf8(b.dir.filename());
        b.when = n.size() >= 15 ? n.substr(0, 4) + "-" + n.substr(4, 2) + "-" + n.substr(6, 2) + " " + n.substr(9, 2) + ":" + n.substr(11, 2) : n;
        for (fs::recursive_directory_iterator f(b.dir, e2), fe; !e2 && f != fe; f.increment(e2)) {
            std::error_code e3;
            if (f->is_regular_file(e3)) ++b.files, b.bytes += f->file_size(e3);
        }
        if (b.files) out.push_back(std::move(b));
    }
    std::sort(out.begin(), out.end(), [](const Batch& a, const Batch& b) { return a.dir > b.dir; });
    return out;
}

std::size_t put_back(const fs::path& omsi_root, const fs::path& batch, std::vector<std::string>* failed) {
    std::error_code ec;
    if (batch.lexically_normal().parent_path() != store(omsi_root).lexically_normal()) return 0;
    std::vector<fs::path> all, dirs{batch};
    for (fs::recursive_directory_iterator f(batch, ec), end; !ec && f != end; f.increment(ec)) {
        std::error_code e2;
        (f->is_directory(e2) ? dirs : all).push_back(f->path());
    }
    std::size_t n = 0;
    for (const auto& from : all) {
        const auto rel = from.lexically_relative(batch);
        const auto to = omsi_root / rel;
        std::error_code e2, e3;
        bool ok = movable(rel) && !fs::exists(to, e2) && !e2;
        if (ok) fs::create_directories(to.parent_path(), e2), fs::rename(from, to, e3), ok = !e3;
        if (ok) ++n;
        else if (failed) failed->push_back(utf8(rel));
    }
    // the folders that are empty now, the deepest first (one with something in it is not removed)
    std::sort(dirs.begin(), dirs.end(), [](const fs::path& a, const fs::path& b) { return a.native().size() > b.native().size(); });
    for (const auto& d : dirs) {
        std::error_code e2;
        if (fs::is_empty(d, e2) && !e2) fs::remove(d, e2);
    }
    return n;
}

} // namespace omsi::cleaner
