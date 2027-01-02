// Several tiles out of a map (map_tiles_delete.hpp).
#include "omsi/map_tiles_delete.hpp"

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>

#include "omsi/logger.hpp"
#include "omsi/map_restore_points.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

namespace omsi::map {
namespace fs = std::filesystem;
using omsi::ui::i18n::tr_lit;
namespace {

std::optional<std::string> bytes_of(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::string(std::istreambuf_iterator<char>(f), {});
}
bool put_bytes(const fs::path& p, const std::string& b) { // (beside it first: a full disk leaves the one there was)
    const auto tmp = fs::path(p).concat(L".nuevo");
    std::error_code ec;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(b.data(), static_cast<std::streamsize>(b.size()));
        f.close();
        if (!f) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, p, ec);
    if (!ec) return true;
    fs::remove(tmp, ec);
    return false;
}

// A text file by its lines, ANSI or UTF-16 LE, each as it is written: what is not changed stays byte for byte.
struct Lines {
    bool wide = false;
    std::vector<std::u16string> v;
    explicit Lines(const std::string& b) {
        wide = b.size() >= 2 && b[0] == '\xFF' && b[1] == '\xFE';
        std::u16string l;
        for (std::size_t i = wide ? 2 : 0, w = wide ? 2 : 1; i + w <= b.size(); i += w) {
            const auto c = static_cast<char16_t>(static_cast<unsigned char>(b[i]) | (wide ? static_cast<unsigned char>(b[i + 1]) << 8 : 0));
            if (c == u'\n') v.push_back(std::move(l)), l.clear();
            else l += c;
        }
        v.push_back(std::move(l));
    }
    [[nodiscard]] std::string bytes() const {
        std::string o = wide ? "\xFF\xFE" : "";
        const auto put = [&](char16_t c) {
            o += static_cast<char>(c & 0xFF);
            if (wide) o += static_cast<char>(c >> 8);
        };
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (i) put(u'\n');
            for (const auto c : v[i]) put(c);
        }
        return o;
    }
    [[nodiscard]] std::u16string text(std::size_t i) const { // without the blanks round it
        if (i >= v.size()) return {};
        const auto blank = [](char16_t c) { return c == u' ' || c == u'\t' || c == u'\r'; };
        std::size_t a = 0, b = v[i].size();
        while (b > a && blank(v[i][b - 1])) --b;
        while (a < b && blank(v[i][a])) ++a;
        return v[i].substr(a, b - a);
    }
    [[nodiscard]] std::optional<int> number(std::size_t i) const {
        const auto t = text(i);
        const std::size_t sign = !t.empty() && t[0] == u'-';
        if (t.size() == sign || t.size() > 9 + sign || t.find_first_not_of(u"0123456789", sign) != std::u16string::npos) return {};
        return std::atoi(std::string(t.begin(), t.end()).c_str());
    }
    void set(std::size_t i, int n) {
        const bool cr = !v[i].empty() && v[i].back() == u'\r';
        v[i].clear();
        for (const char c : std::to_string(n)) v[i] += static_cast<char16_t>(c);
        if (cr) v[i] += u'\r';
    }
    // from `at` up to the next line that begins a section
    [[nodiscard]] std::size_t next_tag(std::size_t at) const {
        for (++at; at < v.size(); ++at)
            if (const auto t = text(at); !t.empty() && t[0] == u'[') return at;
        return v.size();
    }
    void cut(std::size_t a, std::size_t b) { v.erase(v.begin() + static_cast<std::ptrdiff_t>(a), v.begin() + static_cast<std::ptrdiff_t>((std::min)(b, v.size()))); }
};

std::u16string lower_case(std::u16string s) {
    for (auto& c : s)
        if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
    return s;
}
std::u16string small_name(const fs::path& p) { return lower_case(p.u16string()); }

struct Change {
    fs::path rel;
    std::optional<std::string> was, is; // no `is`: the file goes
};
struct Plan {
    TilesGone say;
    std::vector<Change> files;
};

Plan plan_of(const fs::path& dir, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles) {
    Plan p;
    const auto bad = [&](const char* why) {
        p.say = {}, p.files.clear();
        p.say.error = why;
        return p;
    };
    const auto cfg = bytes_of(dir / "global.cfg");
    if (!cfg) return bad(tr_lit("No se pudo leer el global.cfg del mapa"));
    const std::set<std::pair<std::int32_t, std::int32_t>> out(tiles.begin(), tiles.end());
    Lines g(*cfg);
    // the list: what number each one has now and then
    std::vector<int> now;
    std::vector<fs::path> gone;
    int left = 0, version = 14;
    std::pair<int, int> first{0, 0};
    for (std::size_t l = 0; l < g.v.size();) {
        const auto tag = g.text(l);
        if (tag == u"[version]") version = g.number(l + 1).value_or(version);
        const auto x = g.number(l + 1), y = g.number(l + 2);
        if (tag != u"[map]" || !x || !y) {
            ++l;
            continue;
        }
        if (!out.count({*x, *y})) {
            if (left == 0) first = {*x, *y};
            now.push_back(left++);
            l += 4;
            continue;
        }
        now.push_back(-1);
        gone.push_back(fs::path(g.text(l + 3)));
        std::size_t end = l + 4;
        while (end < g.v.size() && g.text(end).empty() && end + 1 < g.v.size()) ++end;
        g.cut(l, end);
    }
    if (gone.empty()) return bad(tr_lit("Esos tiles no están en el mapa."));
    if (left == 0) return bad(tr_lit("No se pueden borrar todos los tiles: tiene que quedar al menos uno."));
    p.say.tiles = static_cast<int>(gone.size());
    const auto then = [&](std::optional<int> n) -> std::optional<int> { // nothing: it names none of the list
        if (!n || *n < 0 || *n >= static_cast<int>(now.size())) return {};
        return now[static_cast<std::size_t>(*n)];
    };
    for (std::size_t l = 0; l < g.v.size(); ++l) {
        const auto tag = g.text(l);
        if (tag == u"[mapcam]") { // where the game's own editor opens it
            const auto x = g.number(l + 1), y = g.number(l + 2);
            if (x && y && out.count({*x, *y})) g.set(l + 1, first.first), g.set(l + 2, first.second);
        } else if (tag == u"[entrypoints]") { // how many, and twelve lines each: type, id, ..., tile, name
            const int n = g.number(l + 1).value_or(0);
            int kept = 0;
            std::size_t at = l + 2;
            for (int k = 0; k < n && at + 11 < g.v.size(); ++k) {
                const auto t = then(g.number(at + 10));
                if (t && *t < 0) {
                    g.cut(at, at + 12);
                    ++p.say.entries;
                    continue;
                }
                if (t) g.set(at + 10, *t);
                ++kept, at += 12;
            }
            if (p.say.entries) g.set(l + 1, kept);
        }
    }
    p.files.push_back({"global.cfg", cfg, g.bytes()});

    // the timetables, those of its other dates as well
    std::error_code ec;
    std::vector<fs::path> folders;
    for (const auto& d : fs::directory_iterator(dir, ec))
        if (const auto n = small_name(d.path().filename()); n == u"ttdata") folders.push_back(d.path().filename());
        else if (n == u"chrono")
            for (const auto& c : fs::directory_iterator(d.path(), ec))
                for (const auto& t : fs::directory_iterator(c.path(), ec))
                    if (small_name(t.path().filename()) == u"ttdata") folders.push_back(d.path().filename() / c.path().filename() / t.path().filename());
    if (version >= 11) // (before that they say no tile)
        for (const auto& folder : folders) {
            std::vector<fs::path> ttr, ttp, ttl, lists;
            for (const auto& f : fs::directory_iterator(dir / folder, ec)) {
                const auto x = small_name(f.path().extension()), n = small_name(f.path().filename());
                const auto rel = folder / f.path().filename();
                if (x == u".ttr") ttr.push_back(rel);
                else if (x == u".ttp") ttp.push_back(rel);
                else if (x == u".ttl") ttl.push_back(rel);
                else if (n == u"stnlinks.cfg" || n == u"busstops.cfg") lists.push_back(rel);
            }
            std::sort(ttr.begin(), ttr.end()), std::sort(ttp.begin(), ttp.end()), std::sort(ttl.begin(), ttl.end());
            std::sort(lists.begin(), lists.end()); // (the stops before what joins them)
            // the tile `down` lines after each `tag`: put right; false: it is one of those that go
            const auto put_right = [&](Lines& t, std::u16string_view tag, std::size_t down) {
                bool all = true;
                for (std::size_t l = 0; l < t.v.size(); ++l) {
                    if (t.text(l) != tag) continue;
                    const auto n = then(t.number(l + down));
                    if (n && *n < 0) all = false;
                    else if (n) t.set(l + down, *n);
                }
                return all;
            };
            const auto change = [&](const fs::path& rel, const std::string& was, const Lines& t) {
                if (auto is = t.bytes(); is != was) p.files.push_back({rel, was, std::move(is)});
            };
            std::set<std::u16string> no_track, no_trip;
            for (const auto& rel : ttr) {
                const auto was = bytes_of(dir / rel);
                if (!was) return bad(tr_lit("No se pudieron leer los horarios del mapa."));
                Lines t(*was);
                if (put_right(t, u"[track_entry]", 3)) change(rel, *was, t);
                else no_track.insert(small_name(rel.stem())), p.files.push_back({rel, was, {}});
            }
            for (const auto& rel : ttp) {
                const auto was = bytes_of(dir / rel);
                if (!was) return bad(tr_lit("No se pudieron leer los horarios del mapa."));
                Lines t(*was);
                bool runs = put_right(t, u"[station]", 4);
                for (std::size_t l = 0; l < t.v.size(); ++l)
                    if (t.text(l) == u"[trip]" && no_track.count(lower_case(t.text(l + 1)))) runs = false;
                if (runs) change(rel, *was, t);
                else no_trip.insert(small_name(rel.stem())), p.files.push_back({rel, was, {}}), ++p.say.trips;
            }
            for (const auto& rel : ttl) {
                if (no_trip.empty()) break;
                const auto was = bytes_of(dir / rel);
                if (!was) return bad(tr_lit("No se pudieron leer los horarios del mapa."));
                Lines t(*was);
                for (std::size_t l = 0; l < t.v.size();)
                    if (t.text(l) == u"[addtrip]" && no_trip.count(lower_case(t.text(l + 1)))) t.cut(l, t.v.size() > l + 4 && t.text(l + 4).empty() && l + 5 < t.v.size() ? l + 5 : l + 4);
                    else ++l;
                if (t.bytes() == *was) continue;
                bool any = false; // (a tour left without trips goes; a line without tours too)
                for (std::size_t l = 0; l < t.v.size();) {
                    if (t.text(l) != u"[newtour]") {
                        ++l;
                        continue;
                    }
                    const auto next = t.next_tag(l);
                    if (next < t.v.size() && t.text(next) == u"[addtrip]") any = true, l = next;
                    else t.cut(l, next);
                }
                if (any) change(rel, *was, t);
                else p.files.push_back({rel, was, {}});
            }
            std::set<int> no_stop;
            for (const auto& rel : lists) {
                const auto was = bytes_of(dir / rel);
                if (!was) return bad(tr_lit("No se pudieron leer los horarios del mapa."));
                Lines t(*was);
                for (std::size_t l = 0; l < t.v.size();) {
                    const auto tag = t.text(l);
                    if (tag == u"[busstop]") {
                        const auto n = then(t.number(l + 2));
                        if (n && *n < 0) {
                            if (const auto id = t.number(l + 3)) no_stop.insert(*id);
                            t.cut(l, t.next_tag(l)), ++p.say.stops;
                            continue;
                        }
                        if (n) t.set(l + 2, *n);
                    } else if (tag == u"[StnLink]") { // from one stop to another: its streets follow it
                        std::size_t end = t.next_tag(l);
                        bool runs = !no_stop.count(t.number(l + 2).value_or(-1)) && !no_stop.count(t.number(l + 3).value_or(-1));
                        for (; end < t.v.size() && t.text(end) == u"[StnLink_entry]"; end = t.next_tag(end)) {
                            const auto n = then(t.number(end + 3));
                            if (n && *n < 0) runs = false;
                            else if (n) t.set(end + 3, *n);
                        }
                        if (!runs) {
                            t.cut(l, end);
                            continue;
                        }
                    }
                    ++l;
                }
                change(rel, *was, t);
            }
        }

    // their files: all that is called as the tile is
    std::set<std::u16string> names;
    for (const auto& t : gone) names.insert(small_name(t.filename()));
    for (const auto& f : fs::directory_iterator(dir, ec)) {
        const auto n = small_name(f.path().filename());
        const auto at = n.find(u".map");
        std::error_code e2;
        if (at == std::u16string::npos || (n.size() > at + 4 && n[at + 4] != u'.') || !names.count(n.substr(0, at + 4)) || !f.is_regular_file(e2)) continue;
        p.files.push_back({f.path().filename(), {}, {}});
    }
    return p;
}

} // namespace

TilesGone look_at_tiles_gone(const fs::path& live_map_dir, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles) {
    return plan_of(live_map_dir, tiles).say;
}

TilesGone delete_map_tiles(const fs::path& live_map_dir, const std::vector<std::pair<std::int32_t, std::int32_t>>& tiles) {
    auto p = plan_of(live_map_dir, tiles);
    if (!p.say.error.empty()) return p.say;
    const auto bad = [&](const std::string& why) {
        p.say = {};
        p.say.error = why;
        return p.say;
    };
    const char* const no_point = tr_lit("No se pudo guardar el punto de restauración: no se cambió nada");
    for (const auto& f : p.files)
        if (!restore_track_before_write(live_map_dir, f.rel)) return bad(no_point);
    const auto point = restore_create_point(live_map_dir, tr_lit("Antes de borrar tiles"), true);
    if (point.empty()) return bad(no_point);
    for (const auto& f : p.files) { // (global.cfg first: with the list as it is to be, a file left over does no harm)
        std::error_code ec;
        if (f.is ? put_bytes(live_map_dir / f.rel, *f.is) : (fs::remove(live_map_dir / f.rel, ec), !ec)) continue;
        std::string why;
        const bool back = restore_apply_point(live_map_dir, point, nullptr, &why);
        log::warn("delete tiles: " + path_utf8(f.rel) + " could not be changed; put back: " + (back ? "yes" : why));
        return bad(std::string(tr_lit("No se pudo escribir ")) + path_utf8(f.rel));
    }
    log::info("deleted " + std::to_string(p.say.tiles) + " tiles of " + path_utf8(live_map_dir.filename()) + ", with " + std::to_string(p.say.trips) + " trips, " + std::to_string(p.say.stops) + " stops, " + std::to_string(p.say.entries) + " entry points");
    return p.say;
}

} // namespace omsi::map
