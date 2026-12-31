#include "omsi/tt_hof.hpp"
#include "omsi/game_text.hpp"
#include "omsi/utf8_win32.hpp"
#include "ui/i18n.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace omsi::tt {
namespace fs = std::filesystem;
namespace {

constexpr const char* kMark = "Made by Feditor from the timetable of the map";

std::string to_cp(const std::wstring& w, unsigned cp) {
    std::string o(static_cast<std::size_t>(WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), o.data(), static_cast<int>(o.size()), nullptr, nullptr);
    return o;
}
std::wstring from_cp(const std::string& s, unsigned cp) {
    std::wstring o(static_cast<std::size_t>(MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), o.data(), static_cast<int>(o.size()));
    return o;
}

// A file of the game's, in UTF-8 whatever it was written in
std::string read_text(const fs::path& p, unsigned usual = 0, text::Coding* how = nullptr) {
    std::ifstream in(p, std::ios::binary);
    return text::decode(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), how, usual);
}
std::vector<std::string> lines_of(const fs::path& p, bool keep_blanks = false, unsigned usual = 0) {
    std::istringstream in(read_text(p, usual));
    std::vector<std::string> v;
    for (std::string s; std::getline(in, s);) {
        while (!s.empty() && (s.back() == '\r' || (!keep_blanks && (s.back() == ' ' || s.back() == '\t')))) s.pop_back();
        v.push_back(std::move(s));
    }
    return v;
}
std::string trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    s.erase(0, (std::min)(s.find_first_not_of(" \t"), s.size()));
    return s;
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string ext_of(const fs::path& p) { return lower(path_text(p.extension())); }

// The matrix displays: capitals, the umlauts they have, no other accents, the other alphabets in Latin letters
std::string capitals(const std::string& s) {
    std::string o;
    std::string some; // what stands between two umlauts
    const auto end = [&] {
        for (const char c : text::to_latin(some)) o += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        some.clear();
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) == 0xC3 && i + 1 < s.size()) {
            const auto c = static_cast<unsigned char>(s[i + 1]);
            if (c == 0x84 || c == 0x96 || c == 0x9C || c == 0xA4 || c == 0xB6 || c == 0xBC) { // Ä Ö Ü, ä ö ü
                end();
                o += '\xC3', o += static_cast<char>(c >= 0xA0 ? c - 0x20 : c), ++i;
                continue;
            }
        }
        some += s[i];
    }
    end();
    return o;
}
// letters, not bytes
std::size_t letters(const std::string& s) {
    return static_cast<std::size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}
std::size_t byte_of(const std::string& s, std::size_t n) { // where the letter n begins
    std::size_t i = 0;
    for (; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && n-- == 0) break;
    return i;
}
std::string cut(std::string s, std::size_t n) {
    s.resize(byte_of(s, n));
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
std::string centred(const std::string& s, std::size_t n) {
    const std::string c = cut(s, n);
    return std::string((n - letters(c)) / 2, ' ') + c;
}

// Short enough for a display: the usual abbreviations first, one at a time, then without its small words, then cut
std::string fit(const std::string& s, std::size_t n) {
    if (letters(s) <= n) return s;
    static const std::pair<const char*, const char*> kShort[] = {
        {"hauptbahnhof", "Hbf."}, {"bahnhof", "Bhf."}, {"krankenhaus", "Krkhs."}, {"friedhof", "Frdhf."}, {"strasse", "Str."}, {"stra\xC3\x9F" "e", "Str."},
        {"platz", "Pl."}, {"avenida", "Av."}, {"calle", "C."}, {"estaci\xC3\xB3n", "Est."}, {"estacion", "Est."}, {"terminal", "Term."},
        {"hospital", "Hosp."}, {"plaza", "Pza."}, {"plazoleta", "Plta."}, {"general", "Gral."}, {"presidente", "Pte."}, {"universidad", "Univ."},
        {"escuela", "Esc."}, {"piazza", "P.za"}, {"piazzale", "P.le"}, {"viale", "V.le"}, {"stazione", "Staz."}, {"ospedale", "Osp."},
        {"capolinea", "Cap."}, {"supermercato", "Superm."}, {"cimitero", "Cim."}, {"cimiteri", "Cim."}, {"strada", "Str."}, {"avenue", "Av."},
        {"boulevard", "Bd."}, {"station", "Stn."}, {"street", "St."}, {"road", "Rd."}, {"square", "Sq."}, {"rua", "R."}, {"industrial", "Ind."}};
    std::vector<std::string> w;
    std::istringstream in(s);
    for (std::string q; in >> q;) w.push_back(q);
    const auto joined = [&] {
        std::string o;
        for (const auto& q : w)
            if (!q.empty()) o += (o.empty() ? "" : " ") + q;
        return o;
    };
    const bool caps = std::none_of(s.begin(), s.end(), [](char c) { return c >= 'a' && c <= 'z'; });
    for (auto& q : w) {
        const std::string l = lower(q);
        for (const auto& [a, b] : kShort) {
            const std::string x = a;
            const bool whole = l == x;
            const bool tail = !whole && l.size() > x.size() + 2 && l.compare(l.size() - x.size(), x.size(), x) == 0 && (x == "strasse" || x == "stra\xC3\x9F" "e" || x == "platz" || x == "bahnhof");
            if (!whole && !tail) continue;
            std::string y = b;
            if (tail) y = lower(y);
            q = (whole ? std::string() : q.substr(0, q.size() - x.size())) + (caps ? capitals(y) : y);
            break;
        }
        if (const auto o = joined(); letters(o) <= n) return o;
    }
    static const std::set<std::string> kSmall{"de", "del", "la", "las", "los", "el", "di", "della", "dello", "dei", "delle", "der", "die", "das", "am", "an", "y", "e", "da", "do", "of", "the"};
    for (auto& q : w) {
        if (!kSmall.count(lower(q))) continue;
        q.clear();
        if (const auto o = joined(); letters(o) <= n) return o;
    }
    return cut(joined(), n);
}

// on two lines of n characters, broken between words, the two as even as they get
std::pair<std::string, std::string> two_lines(const std::string& s, std::size_t n) {
    const std::size_t all = letters(s);
    if (all <= n) return {s, ""};
    std::size_t best = std::string::npos;
    const auto before = [&](std::size_t at) { return letters(s.substr(0, at)); };
    const auto worse = [&](std::size_t at) { return (std::max)(before(at), all - before(at) - 1); };
    for (auto at = s.find(' '); at != std::string::npos; at = s.find(' ', at + 1)) {
        if (worse(at) > n) continue;
        if (best == std::string::npos || worse(at) < worse(best)) best = at;
    }
    if (best != std::string::npos) return {s.substr(0, best), s.substr(best + 1)};
    const std::string f = fit(s, 2 * n);
    if (letters(f) <= n) return {f, ""};
    std::size_t at = f.rfind(' ', byte_of(f, n));
    if (at == std::string::npos || at == 0) at = byte_of(f, n);
    return {cut(f.substr(0, at), n), cut(trim(f.substr(at)), n)};
}

// for finding a name among files: letters and figures only, without accents
std::string plain(const std::string& s) {
    std::string o;
    for (const char c : capitals(s))
        if (std::isalnum(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80) o += c;
    return o;
}
std::string plain_stem(const fs::path& p) { return plain(to_cp(p.stem().wstring(), CP_UTF8)); }

int number(const std::string& s) { return std::atoi(s.c_str()); }

std::vector<std::string> split_tabs(const std::string& s) {
    std::vector<std::string> v(1);
    for (const char c : s) {
        if (c == '\t') v.emplace_back();
        else v.back() += c;
    }
    return v;
}

fs::path blind_dir(const fs::path& root) { return root / "Vehicles" / "Anzeigen" / "Rollband_SD79"; }

} // namespace

bool read_hof(const fs::path& file, Hof& h) {
    const auto l = lines_of(file, true);
    h = {};
    h.service_trip.clear();
    h.terminus_texts = 6;
    const auto at = [&](std::size_t i) { return i < l.size() ? l[i] : std::string(); };
    for (std::size_t i = 0; i < l.size(); ++i) {
        // (a key begins its line: the examples in the files' own notes stand behind a tab)
        if (l[i].empty() || (l[i][0] != '[' && l[i][0] != 's')) continue;
        const std::string k = trim(l[i]);
        if (k == "[name]") h.name = trim(at(++i));
        else if (k == "[servicetrip]") h.service_trip = trim(at(++i));
        else if (k == "[global_strings]") {
            const int n = (std::clamp)(number(at(++i)), 0, 40);
            for (int j = 0; j < n; ++j) h.globals.push_back(trim(at(++i)));
        } else if (k == "stringcount_terminus") h.terminus_texts = (std::clamp)(number(at(++i)), 1, 40);
        else if (k == "stringcount_busstop") h.stop_texts = (std::clamp)(number(at(++i)), 1, 40);
        else if (k == "[addterminus]" || k == "[addterminus_allexit]") {
            HofTerminus t;
            t.all_exit = k != "[addterminus]";
            t.code = number(at(++i));
            t.ident = trim(at(++i));
            for (int j = 0; j < h.terminus_texts; ++j) t.text.push_back(at(++i));
            h.termini.push_back(std::move(t));
        } else if (k == "[addterminus_list]") {
            for (++i; i < l.size() && trim(l[i]) != "[end]"; ++i) {
                const auto c = split_tabs(l[i]);
                if (c.size() < 3 || trim(c[1]).empty()) continue;
                HofTerminus t;
                t.all_exit = !trim(c[0]).empty();
                t.code = number(c[1]);
                t.ident = trim(c[2]);
                for (std::size_t j = 3; j < 3 + static_cast<std::size_t>(h.terminus_texts); ++j) t.text.push_back(j < c.size() ? c[j] : "");
                h.termini.push_back(std::move(t));
            }
        } else if (k == "[addbusstop]") {
            HofStop s;
            s.ident = trim(at(++i));
            for (int j = 0; j < h.stop_texts; ++j) s.text.push_back(at(++i));
            h.stops.push_back(std::move(s));
        } else if (k == "[addbusstop_list]") {
            for (++i; i < l.size() && trim(l[i]) != "[end]"; ++i) {
                const auto c = split_tabs(l[i]);
                if (trim(c[0]).empty()) continue;
                HofStop s;
                s.ident = trim(c[0]);
                for (std::size_t j = 1; j < 1 + static_cast<std::size_t>(h.stop_texts); ++j) s.text.push_back(j < c.size() ? c[j] : "");
                h.stops.push_back(std::move(s));
            }
        } else if (k == "[infosystem_trip]") {
            HofTrip t;
            t.code = number(at(i + 1));
            t.name = trim(at(i + 2));
            t.terminus = number(at(i + 3));
            t.line = trim(at(i + 4));
            i += 4;
            h.trips.push_back(std::move(t));
        } else if (k == "[infosystem_busstop_list]" && !h.trips.empty()) {
            const int n = (std::clamp)(number(at(++i)), 0, 2000);
            for (int j = 0; j < n; ++j) h.trips.back().stops.push_back(trim(at(++i)));
        }
    }
    return !h.termini.empty() || !h.stops.empty();
}

bool read_hof_map(const fs::path& map_dir, HofMap& m) {
    m = {};
    m.dir = map_dir;
    std::error_code ec;
    std::map<int, std::string> stop_of; // the stop objects by their number
    std::vector<fs::path> files;
    text::Coding how; // (its list of stops has the letters to tell the alphabet of all of them)
    (void)read_text(map_dir / "TTData" / "Busstops.cfg", 0, &how);
    const unsigned page = how.kind == text::Coding::ansi ? how.page : 0;
    for (fs::directory_iterator it(map_dir / "TTData", ec), end; !ec && it != end; it.increment(ec)) {
        if (ext_of(it->path()) == ".ttp") files.push_back(it->path());
        if (lower(path_text(it->path().filename())) != "busstops.cfg") continue;
        const auto l = lines_of(it->path(), false, page);
        for (std::size_t i = 0; i + 3 < l.size(); ++i)
            if (l[i] == "[busstop]") stop_of[number(l[i + 3])] = l[i + 1], i += 3;
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        const auto l = lines_of(f, false, page);
        HofMap::Route r;
        const auto stop = [&](const std::string& n) {
            if (!n.empty() && (r.stops.empty() || r.stops.back() != n)) r.stops.push_back(n);
        };
        for (std::size_t i = 0; i < l.size(); ++i) {
            if (l[i] == "[trip]" && i + 3 < l.size()) r.terminus = l[i + 2], r.line = l[i + 3], i += 3;
            else if (l[i] == "[station]" && i + 3 < l.size()) stop(l[i + 3]), i += 3;
            else if (l[i] == "[station_typ2]" && i + 1 < l.size()) {
                if (const auto it = stop_of.find(number(l[++i])); it != stop_of.end()) stop(it->second);
            }
        }
        if (r.terminus.empty() && !r.stops.empty()) r.terminus = r.stops.back();
        if (r.terminus.empty()) continue;
        const bool twice = std::any_of(m.routes.begin(), m.routes.end(), [&](const HofMap::Route& q) { return q.line == r.line && q.terminus == r.terminus && q.stops == r.stops; });
        if (!twice) m.routes.push_back(std::move(r));
    }
    std::set<std::string> seen, seen_t;
    for (const auto& r : m.routes) {
        if (seen_t.insert(r.terminus).second) m.termini.push_back(r.terminus);
        for (const auto& s : r.stops)
            if (seen.insert(s).second) m.stops.push_back(s);
    }
    std::map<std::string, int> uses;
    const auto l = lines_of(map_dir / "ailists.cfg", false, page);
    for (std::size_t i = 0; i + 2 < l.size(); ++i)
        if (l[i] == "[aigroup_depot]" && !trim(l[i + 2]).empty()) {
            const auto n = trim(l[i + 2]);
            if (!uses[n]++) m.depots.push_back(n);
        }
    std::stable_sort(m.depots.begin(), m.depots.end(), [&](const std::string& a, const std::string& b) { return uses[a] > uses[b]; });
    return !m.routes.empty();
}

std::vector<HofBase> find_hof_bases(const fs::path& root, const HofMap& map, const std::atomic<bool>& stop) {
    std::vector<fs::path> files;
    std::set<std::pair<std::wstring, std::uintmax_t>> seen; // (the same file is in every bus)
    std::error_code ec;
    const auto look = [&](const fs::path& dir) {
        std::error_code e2;
        for (fs::directory_iterator it(dir, e2), end; !e2 && it != end; it.increment(e2)) {
            if (ext_of(it->path()) != ".hof") continue;
            std::error_code e3;
            if (seen.insert({it->path().filename().wstring(), it->file_size(e3)}).second) files.push_back(it->path());
        }
    };
    look(root / "HOFS");
    for (fs::directory_iterator it(root / "Vehicles", ec), end; !ec && it != end && !stop; it.increment(ec))
        if (std::error_code e2; it->is_directory(e2)) look(it->path());
    const std::set<std::string> names(map.stops.begin(), map.stops.end()), ends(map.termini.begin(), map.termini.end());
    std::vector<HofBase> v;
    for (const auto& f : files) {
        if (stop) break;
        Hof h;
        if (made_by_feditor(f) || !read_hof(f, h)) continue;
        HofBase b{f, h.name, 0, std::find(map.depots.begin(), map.depots.end(), h.name) != map.depots.end()};
        std::set<std::string> had;
        for (const auto& s : h.stops)
            if (names.count(s.ident) && had.insert(s.ident).second) ++b.known;
        had.clear();
        for (const auto& t : h.termini)
            if (ends.count(t.ident) && had.insert(t.ident).second) ++b.known;
        if (b.known * 5 >= static_cast<int>(names.size() + ends.size()) || (b.same_name && b.known > 0)) v.push_back(std::move(b));
    }
    std::stable_sort(v.begin(), v.end(), [](const HofBase& a, const HofBase& b) { return std::pair(a.same_name, a.known) > std::pair(b.same_name, b.known); });
    if (v.size() > 40) v.resize(40);
    return v;
}

namespace {
std::vector<HofFolder> by_matches(const fs::path& dir, const std::vector<std::string>& names, bool deep) {
    std::set<std::string> want;
    for (const auto& n : names)
        if (const auto p = plain(n); !p.empty()) want.insert(p);
    std::vector<HofFolder> v;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        std::set<std::string> had;
        const auto one = [&](const fs::path& f) {
            auto s = plain_stem(f);
            if (s.size() > 8 && s.compare(s.size() - 8, 8, "TERMINUS") == 0) s.resize(s.size() - 8); // ("Krankenhaus_#terminus.wav")
            for (const auto& w : want)
                if (s == w || (!deep && s.size() > w.size() && s.size() <= w.size() + 5 && s.compare(s.size() - w.size(), w.size(), w) == 0)) had.insert(w);
        };
        int left = 6000;
        if (deep)
            for (fs::recursive_directory_iterator f(it->path(), e2), fe; !e2 && f != fe && --left > 0; f.increment(e2)) one(f->path());
        else
            for (fs::directory_iterator f(it->path(), e2), fe; !e2 && f != fe && --left > 0; f.increment(e2)) one(f->path());
        if (!had.empty()) v.push_back({to_cp(it->path().filename().wstring(), CP_UTF8), static_cast<int>(had.size())});
    }
    std::stable_sort(v.begin(), v.end(), [](const HofFolder& a, const HofFolder& b) { return a.matches > b.matches; });
    return v;
}
} // namespace

std::vector<HofFolder> find_announcements(const fs::path& root, const HofMap& map) { return by_matches(root / "Vehicles" / "Announcements", map.stops, true); }
std::vector<HofFolder> find_blinds(const fs::path& root, const HofMap& map) { return by_matches(blind_dir(root), map.termini, false); }

Hof suggest_hof(const fs::path& root, const HofMap& map, const Hof* base, const std::string& announcements, const std::string& blinds) {
    Hof h;
    if (base) h = *base;
    // the name the map's timetable asks for: another one and no tour finds its depot. (A map made by Feditor leaves its AI
    // buses at Grundorf's: two files of that name in the game's list would be one too many)
    std::vector<std::string> asked = map.depots;
    const std::string own = to_cp(map.dir.filename().wstring(), CP_UTF8);
    if (own.find("Grundorf") == std::string::npos) std::erase(asked, "Grundorf");
    if (!base || h.name.empty() || (!asked.empty() && std::find(asked.begin(), asked.end(), h.name) == asked.end())) h.name = asked.empty() ? own : asked.front();
    // (the same destination more than once in the file)
    {
        std::vector<HofTerminus> once;
        for (auto& t : h.termini)
            if (std::none_of(once.begin(), once.end(), [&](const HofTerminus& o) { return o.code == t.code && o.ident == t.ident; })) once.push_back(std::move(t));
        h.termini = std::move(once);
    }
    if (h.service_trip.empty()) h.service_trip = "Betriebsfahrt";
    if (!base) h.terminus_texts = 8, h.stop_texts = 4;
    if (h.globals.size() < 4) h.globals.resize(4);
    if (!announcements.empty()) h.globals[0] = announcements;
    if (h.globals[0].empty()) h.globals[0] = h.name;
    if (!blinds.empty()) h.globals[1] = blinds;
    if (h.globals[2].empty()) h.globals[2] = h.name;
    if (h.globals[3].empty()) h.globals[3] = "4"; // (as the game's own files)

    // the blind's pictures of that folder, for the destinations that have one
    std::map<std::string, std::string> picture;
    if (!h.globals[1].empty()) {
        std::error_code ec;
        for (fs::directory_iterator it(blind_dir(root) / from_cp(h.globals[1], CP_UTF8), ec), end; !ec && it != end; it.increment(ec))
            if (const auto e = ext_of(it->path()); e == ".tga" || e == ".bmp" || e == ".jpg" || e == ".dds") picture[plain_stem(it->path())] = to_cp(it->path().filename().wstring(), CP_UTF8);
    }
    const auto picture_of = [&](const std::string& name) {
        const std::string w = plain(name);
        if (w.empty()) return std::string("Blanko.tga");
        if (const auto it = picture.find(w); it != picture.end()) return it->second;
        for (const auto& [s, f] : picture) // ("Gru_Saganoallee.tga")
            if (s.size() > w.size() && s.size() <= w.size() + 5 && s.compare(s.size() - w.size(), w.size(), w) == 0) return f;
        return std::string("Blanko.tga");
    };
    std::set<int> codes;
    std::map<std::string, int> code_of;
    for (const auto& t : h.termini) codes.insert(t.code), code_of.emplace(t.ident, t.code);
    const auto add_terminus = [&](int code, const std::string& ident, const std::string& text, bool all_exit) {
        HofTerminus t;
        t.code = code, t.ident = ident, t.all_exit = all_exit;
        const std::string big = capitals(text);
        const auto [a, b] = two_lines(big, 16);
        t.text = {fit(big, 16), b.empty() ? std::string() : centred(a, 16), centred(b.empty() ? a : b, 16), centred(fit(big, 16), 16), picture_of(text), fit(text, 20)};
        if (ident == "Empty") t.text = {"LEERFELD", "", "", "", "Blanko.tga", "Leerfeld"};
        t.text.resize(static_cast<std::size_t>(h.terminus_texts));
        h.termini.push_back(std::move(t));
        codes.insert(code);
        code_of.emplace(ident, code);
    };
    if (!code_of.count("Empty") && !codes.count(0)) add_terminus(0, "Empty", "", true);
    const auto free_code = [&](int from) {
        while (codes.count(from)) ++from;
        return from;
    };
    if (!code_of.count(h.service_trip)) add_terminus(free_code(13), h.service_trip, h.service_trip, true);
    for (const auto& t : map.termini)
        if (!code_of.count(t)) add_terminus(free_code(101), t, t, false);

    std::set<std::string> had;
    for (const auto& s : h.stops) had.insert(s.ident);
    for (const auto& s : map.stops) {
        if (!had.insert(s).second) continue;
        const auto [a, b] = two_lines(s, 20);
        HofStop q{s, {fit(capitals(s), 16), a, b, fit(s, 20)}};
        q.text.resize(static_cast<std::size_t>(h.stop_texts));
        h.stops.push_back(std::move(q));
    }

    // the IBIS asks for the line (three figures) and the route (two): the line's own number, and one free for one that is
    // another's already or has none
    std::set<int> trips, numbers;
    std::map<std::string, int> number_of;
    for (const auto& t : h.trips) trips.insert(t.code), numbers.insert(t.code / 100), number_of.emplace(t.line, t.code / 100);
    for (const auto& r : map.routes) {
        if (r.stops.empty()) continue;
        const int to = code_of.at(r.terminus);
        if (std::any_of(h.trips.begin(), h.trips.end(), [&](const HofTrip& t) { return t.terminus == to && t.stops == r.stops && (t.line == r.line || base); })) continue;
        auto it = number_of.find(r.line);
        if (it == number_of.end()) {
            std::string d;
            for (const char c : r.line)
                if (std::isdigit(static_cast<unsigned char>(c)) && d.size() < 3) d += c;
            int n = d.empty() || number(d) == 0 ? 900 : number(d);
            while (numbers.count(n)) n = n >= 999 ? 1 : n + 1;
            numbers.insert(n);
            it = number_of.emplace(r.line, n).first;
        }
        int k = 1;
        while (k < 99 && trips.count(it->second * 100 + k)) ++k;
        HofTrip t;
        t.code = it->second * 100 + k;
        t.name = fit(capitals(r.stops.front()), 14) + "-" + fit(capitals(r.terminus), 14);
        t.terminus = to;
        t.line = r.line;
        t.stops = r.stops;
        trips.insert(t.code);
        h.trips.push_back(std::move(t));
    }
    return h;
}

std::vector<std::string> check_hof(const Hof& h) {
    std::vector<std::string> v;
    const auto say = [&](const char* f, const std::string& s) {
        char b[400];
        std::snprintf(b, sizeof(b), f, s.c_str());
        v.emplace_back(b);
    };
    using omsi::ui::i18n::tr_lit;
    if (h.name.empty()) v.emplace_back(tr_lit("El .hof no tiene nombre"));
    std::set<int> codes, trips;
    std::set<std::string> stops;
    for (const auto& s : h.stops) stops.insert(s.ident);
    for (const auto& t : h.termini) {
        if (!codes.insert(t.code).second && !t.all_exit) say(tr_lit("El código de destino %s está repetido"), std::to_string(t.code) + " (" + t.ident + ")");
        if (t.ident.empty()) say(tr_lit("El destino %s no tiene nombre"), std::to_string(t.code));
    }
    for (const auto& t : h.trips) {
        if (!trips.insert(t.code).second) say(tr_lit("El código de recorrido %s está repetido"), std::to_string(t.code));
        if (!codes.count(t.terminus)) say(tr_lit("El recorrido %s va a un destino que no existe"), std::to_string(t.code));
        for (const auto& s : t.stops)
            if (!stops.count(s)) {
                say(tr_lit("El recorrido %s tiene una parada que no está en la lista"), std::to_string(t.code) + " (" + s + ")");
                break;
            }
    }
    if (h.trips.empty()) v.emplace_back(tr_lit("El .hof no tiene ningún recorrido"));
    return v;
}

bool made_by_feditor(const fs::path& hof) {
    std::ifstream in(hof, std::ios::binary);
    std::string s(400, '\0');
    in.read(s.data(), 400);
    std::erase(s, '\0'); // (in UTF-16 too: the mark is ASCII)
    return s.find(kMark) != std::string::npos;
}

bool write_hof(const Hof& h, const fs::path& out, bool replace) {
    std::error_code ec;
    if (fs::exists(out, ec) && !made_by_feditor(out)) {
        if (!replace) return false;
        const fs::path bak(out.wstring() + L".bak");
        if (!fs::exists(bak, ec) && !fs::copy_file(out, bak, ec)) return false;
    }
    std::ostringstream o;
    const auto put = [&](const std::string& s) { o << s << "\r\n"; };
    const auto title = [&](const std::string& s) {
        put("===============================================================================");
        put("\t" + s);
        put("===============================================================================");
        put("");
    };
    put(kMark);
    put("");
    put("[name]");
    put(h.name);
    put("");
    put("[servicetrip]");
    put(h.service_trip);
    put("");
    put("\tGlobal strings / Globale Strings:");
    put("\t0: Announcements subdirectory / Ansagen-Unterordner");
    put("\t1: Roller blind subdirectory / Rollband-Unterordner");
    put("\t2: Side sign subdirectory / Seitenschild-Unterordner");
    put("\t3: IBIS special code for 900");
    put("");
    put("[global_strings]");
    put(std::to_string(h.globals.size()));
    for (const auto& s : h.globals) put(s);
    put("");
    put("stringcount_terminus");
    put(std::to_string(h.terminus_texts));
    put("");
    put("\tstring0:\tIBIS-Display");
    put("\tstring1:\tAnnax (Front, 1. Zeile)");
    put("\tstring2:\tAnnax (Front, 2. Zeile)");
    put("\tstring3:\tAnnax (Seite)");
    put("\tstring4:\tRollbandtextur");
    put("\tstring5:\tIBIS2-Display, max 20");
    if (h.terminus_texts > 6) put("\tstring6:\tZusatzschild");
    if (h.terminus_texts > 7) put("\tstring7:\tKrueger-Bitmap");
    put("");
    put("stringcount_busstop");
    put(std::to_string(h.stop_texts));
    put("");
    title("Termini");
    for (const auto& t : h.termini) {
        put(t.all_exit ? "[addterminus_allexit]" : "[addterminus]");
        put(std::to_string(t.code));
        put(t.ident);
        for (std::size_t i = 0; i < static_cast<std::size_t>(h.terminus_texts); ++i) put(i < t.text.size() ? t.text[i] : "");
        put("................");
        put("");
    }
    title("Bus stops");
    for (const auto& s : h.stops) {
        put("[addbusstop]");
        put(s.ident);
        for (std::size_t i = 0; i < static_cast<std::size_t>(h.stop_texts); ++i) put(i < s.text.size() ? s.text[i] : "");
        put("................");
        put("");
    }
    std::string line = "\x01";
    for (const auto& t : h.trips) {
        if (t.line != line) title("Line " + (line = t.line));
        put("[infosystem_trip]");
        put(std::to_string(t.code));
        put(t.name);
        put(std::to_string(t.terminus));
        put(t.line);
        put("");
        put("[infosystem_busstop_list]");
        put(std::to_string(t.stops.size()));
        for (const auto& s : t.stops) put(s);
        put("");
    }
    fs::create_directories(out.parent_path(), ec);
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    // Byte by byte the game takes each as the letter of that number, right only for the western ones; with the mark of
    // UTF-16 it reads any.
    const std::string t = o.str();
    bool latin1 = true;
    for (const wchar_t c : from_cp(t, CP_UTF8)) latin1 = latin1 && (c < 0x80 || (c >= 0xA0 && c < 0x100));
    f << text::encode(t, latin1 ? text::Coding{text::Coding::ansi, 1252} : text::Coding{text::Coding::utf16, 0});
    f.close();
    return static_cast<bool>(f);
}

bool write_map_hof(const fs::path& map_dir, const fs::path& out, HofCount* count) {
    HofMap m;
    if (!read_hof_map(map_dir, m)) return false;
    Hof h = suggest_hof(map_dir.parent_path().parent_path(), m, nullptr, "", "");
    if (!write_hof(h, out)) return false;
    if (count) *count = h.count();
    return true;
}

// ---- the buses ----
namespace {
// "AI" or "KI" as a word of its own ("BA_AI_Bus", "HHStadtbus_HHA_AI", "AiBusses", not "Naim")
bool says_ai(const std::string& s) {
    const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; };
    for (std::size_t i = 0; i + 1 < s.size(); ++i) {
        const char a = s[i], b = s[i + 1];
        if ((a != 'A' && a != 'K' && a != 'a' && a != 'k') || (b != 'I' && b != 'i')) continue;
        const bool from = i == 0 || !letter(s[i - 1]);
        const bool to = i + 2 >= s.size() || !letter(s[i + 2]) || (a == 'A' && b == 'i' && std::isupper(static_cast<unsigned char>(s[i + 2])));
        if (from && to) return true;
    }
    return false;
}
} // namespace

std::vector<VehicleDir> find_vehicles(const fs::path& root, const std::atomic<bool>& stop) {
    std::vector<VehicleDir> v;
    std::error_code ec;
    for (fs::directory_iterator it(root / "Vehicles", ec), end; !ec && it != end && !stop; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        VehicleDir d;
        d.dir = it->path();
        d.name = to_cp(d.dir.filename().wstring(), CP_UTF8);
        const bool dir_ai = says_ai(d.name);
        std::vector<fs::path> buses;
        for (fs::directory_iterator f(d.dir, e2), fe; !e2 && f != fe; f.increment(e2)) {
            const auto e = ext_of(f->path());
            if (e == ".hof") ++d.hofs;
            if (e == ".bus") buses.push_back(f->path());
        }
        for (const auto& f : buses) {
            if (stop) break;
            const auto l = lines_of(f);
            bool cabin = false, trailer = false;
            int scripts = 0;
            std::string name;
            for (std::size_t i = 0; i < l.size(); ++i) {
                if (l[i].empty() || l[i][0] != '[') continue;
                if (l[i] == "[passengercabin]") cabin = true;
                else if (l[i] == "[coupling_front]") trailer = true;
                else if (l[i] == "[script]" && i + 1 < l.size()) scripts = number(l[i + 1]);
                else if (l[i] == "[friendlyname]" && i + 2 < l.size()) name = trim(l[i + 1]) + " " + trim(l[i + 2]);
            }
            if (trailer || !cabin) continue;
            // a bus one drives: it has a name in the game's list, a cabin, and the many scripts of a real dashboard
            const bool drives = !name.empty() && scripts >= 8 && !dir_ai && !says_ai(name) && !says_ai(to_cp(f.stem().wstring(), CP_UTF8));
            if (drives || d.model.empty()) d.model = name;
            d.kind = drives ? VehicleKind::bus : VehicleKind::ai;
            if (drives) break;
        }
        if (!buses.empty()) v.push_back(std::move(d));
    }
    std::sort(v.begin(), v.end(), [](const VehicleDir& a, const VehicleDir& b) { return std::pair(static_cast<int>(a.kind), lower(a.name)) < std::pair(static_cast<int>(b.kind), lower(b.name)); });
    return v;
}

HofInstall install_hof(const fs::path& hof, const std::vector<fs::path>& dirs, bool replace) {
    HofInstall r;
    for (const auto& d : dirs) {
        const auto to = d / hof.filename();
        std::error_code ec;
        if (fs::exists(to, ec) && !made_by_feditor(to)) {
            if (!replace) {
                ++r.kept;
                continue;
            }
            const fs::path bak(to.wstring() + L".bak");
            if (!fs::exists(bak, ec) && !fs::copy_file(to, bak, ec)) {
                ++r.failed;
                continue;
            }
        }
        ec.clear();
        ++(fs::copy_file(hof, to, fs::copy_options::overwrite_existing, ec) && !ec ? r.done : r.failed);
    }
    return r;
}

} // namespace omsi::tt
