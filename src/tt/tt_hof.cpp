#include "omsi/tt_hof.hpp"
#include "omsi/utf8_win32.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace omsi::tt {
namespace {

constexpr const char* kMark = "Made by Feditor from the timetable of the map";

std::vector<std::string> lines_of(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::vector<std::string> v;
    for (std::string s; std::getline(in, s);) {
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        v.push_back(std::move(s));
    }
    return v;
}

// The matrix displays have plain capitals only (the timetable is in Windows-1252)
std::string capitals(const std::string& s) {
    static const char* const kPlain = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsAAAAAAACEEEEIIIIDNOOOOO/OUUUUYTY"; // 0xC0..0xFF
    std::string o;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 0xC0) o += static_cast<char>(std::toupper(kPlain[c - 0xC0]));
        else if (c < 0x80) o += static_cast<char>(std::toupper(c));
    }
    return o;
}

std::string cut(std::string s, std::size_t n) {
    if (s.size() > n) s.resize(n);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

std::string centred(const std::string& s, std::size_t n) {
    const std::string c = cut(s, n);
    return std::string((n - c.size()) / 2, ' ') + c;
}

// on two lines of n characters, broken between words
std::pair<std::string, std::string> two_lines(const std::string& s, std::size_t n) {
    if (s.size() <= n) return {s, ""};
    std::size_t at = s.rfind(' ', n);
    if (at == std::string::npos || at == 0) return {cut(s, n), cut(s.substr(n), n)};
    return {s.substr(0, at), cut(s.substr(at + 1), n)};
}

struct Route {
    std::string line, terminus;
    std::vector<std::string> stops;
};

} // namespace

bool write_map_hof(const std::filesystem::path& map_dir, const std::filesystem::path& out, HofCount* count) {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(map_dir / "TTData", ec), end; !ec && it != end; it.increment(ec)) {
        std::string e = it->path().extension().string();
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (e == ".ttp") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());

    std::vector<Route> routes;
    for (const auto& f : files) {
        const auto l = lines_of(f);
        Route r;
        for (std::size_t i = 0; i < l.size(); ++i) {
            if (l[i] == "[trip]" && i + 3 < l.size()) {
                r.terminus = l[i + 2];
                r.line = l[i + 3];
                i += 3;
            } else if (l[i] == "[station]" && i + 3 < l.size()) {
                if (!l[i + 3].empty() && (r.stops.empty() || r.stops.back() != l[i + 3])) r.stops.push_back(l[i + 3]);
                i += 3;
            }
        }
        if (r.terminus.empty() && !r.stops.empty()) r.terminus = r.stops.back();
        if (r.terminus.empty()) continue;
        const bool twice = std::any_of(routes.begin(), routes.end(), [&](const Route& q) {
            return q.line == r.line && q.terminus == r.terminus && q.stops == r.stops;
        });
        if (!twice) routes.push_back(std::move(r));
    }
    if (routes.empty()) return false;

    if (std::filesystem::exists(out, ec)) {
        const auto l = lines_of(out);
        if (std::none_of(l.begin(), l.begin() + static_cast<std::ptrdiff_t>((std::min)(l.size(), std::size_t{4})),
                         [](const std::string& s) { return s.find(kMark) != std::string::npos; }))
            return false;
    }

    std::ostringstream o;
    const auto put = [&](const std::string& s) { o << s << "\r\n"; };
    const std::string name = omsi::path_text(out.stem());
    put(kMark);
    put("");
    put("[name]");
    put(name);
    put("");
    put("[servicetrip]");
    put("Betriebsfahrt");
    put("");
    put("[global_strings]");
    put("4");
    put(name);
    put("");
    put(name);
    put("4");
    put("");
    put("stringcount_terminus");
    put("8");
    put("");
    put("stringcount_busstop");
    put("4");
    put("");
    const auto terminus = [&](const char* key, int code, const std::string& ident, const std::string& text) {
        const std::string big = capitals(text);
        const auto [a, b] = two_lines(big, 16);
        put(key);
        put(std::to_string(code));
        put(ident);
        put(cut(big, 16));
        put(centred(a, 16));
        put(centred(b, 16));
        put(cut(big, 16));
        put("Blanko.tga");
        put(cut(text, 20));
        put("");
        put("");
        put("................");
        put("");
    };
    terminus("[addterminus_allexit]", 0, "Empty", "");
    terminus("[addterminus_allexit]", 13, "Betriebsfahrt", "Betriebsfahrt");

    std::map<std::string, int> code_of;
    std::vector<std::string> stops;
    std::map<std::string, bool> seen;
    for (const auto& r : routes) {
        if (code_of.emplace(r.terminus, 101 + static_cast<int>(code_of.size())).second)
            terminus("[addterminus]", code_of[r.terminus], r.terminus, r.terminus);
        for (const auto& s : r.stops)
            if (seen.emplace(s, true).second) stops.push_back(s);
    }
    for (const auto& s : stops) {
        const auto [a, b] = two_lines(s, 20);
        put("[addbusstop]");
        put(s);
        put(cut(capitals(s), 16));
        put(a);
        put(b);
        put(cut(s, 20));
        put("................");
        put("");
    }
    // the IBIS asks for the line (three figures) and the route (two)
    std::map<int, int> last;
    std::map<std::string, int> number_of;
    std::map<int, bool> taken;
    for (const auto& r : routes) {
        auto it = number_of.find(r.line);
        if (it == number_of.end()) {
            std::string d;
            for (const char c : r.line)
                if (std::isdigit(static_cast<unsigned char>(c)) && d.size() < 3) d += c;
            int n = d.empty() ? 900 : std::stoi(d);
            while (taken[n]) n = n >= 999 ? 1 : n + 1; // (100A and 100C: the next one free)
            taken[n] = true;
            it = number_of.emplace(r.line, n).first;
        }
        const int k = (std::min)(++last[it->second], 99);
        char code[16];
        std::snprintf(code, sizeof(code), "%03d%02d", it->second, k);
        put("[infosystem_trip]");
        put(code);
        put(cut(capitals(r.stops.empty() ? r.line : r.stops.front()), 12) + "-" + cut(capitals(r.terminus), 12));
        put(std::to_string(code_of[r.terminus]));
        put(r.line);
        put("");
        put("[infosystem_busstop_list]");
        put(std::to_string(r.stops.size()));
        for (const auto& s : r.stops) put(s);
        put("");
    }
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    f << o.str();
    f.close();
    if (count) *count = {static_cast<int>(code_of.size()), static_cast<int>(stops.size()), static_cast<int>(routes.size())};
    return static_cast<bool>(f);
}

} // namespace omsi::tt
