// See bus_lines.hpp. Ported from OpenAgus src/bus_lines.rs (AGPL-3.0, see NOTICE.md).
#include "routegen/bus_lines.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <tuple>

#include "routegen/osm_data.hpp"
#include "ui/i18n.hpp"

namespace omsi::routegen {
namespace {
using ui::i18n::tr_lit;

std::string low(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string digits_at(const std::string& s, std::size_t i) {
    std::string o;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) o += s[i++];
    const auto k = o.find_first_not_of('0');
    return k == std::string::npos ? std::string() : o.substr(k);
}

// "Línea 236 ramal A: ..." says it better than a ref like "236A" or "A"
std::string number_of(const LineVariant& v) {
    const std::string n = low(v.name);
    for (const char* w : {"línea ", "linea ", "lÍnea "})
        if (const auto at = n.find(w); at != std::string::npos)
            if (auto d = digits_at(n, at + std::string(w).size()); !d.empty()) return d;
    return digits_at(v.ref, 0);
}

using Bounds = std::array<double, 4>; // s w n e

// id -> bounds: they come right after the id, before the tags
std::map<std::int64_t, Bounds> read_bounds(const std::string& t) {
    std::map<std::int64_t, Bounds> out;
    const auto num = [&](const char* k, std::size_t from) {
        const auto p = t.find(k, from);
        if (p == std::string::npos) return 0.0;
        const auto c = t.find(':', p);
        return c == std::string::npos ? 0.0 : std::strtod(t.c_str() + c + 1, nullptr);
    };
    for (std::size_t p = 0; (p = t.find("\"bounds\"", p)) != std::string::npos; p += 8) {
        const auto i = t.rfind("\"id\"", p);
        if (i == std::string::npos) continue;
        const auto c = t.find(':', i);
        out[std::strtoll(t.c_str() + c + 1, nullptr, 10)] = {num("\"minlat\"", p), num("\"minlon\"", p), num("\"maxlat\"", p), num("\"maxlon\"", p)};
    }
    return out;
}

const char* side_of(double la, double lo) { // where a municipal line runs, roughly
    if (la < -34.83 && lo > -58.10) return "La Plata";
    if (la > -34.705 && la < -34.53 && lo > -58.53 && lo < -58.33) return "Ciudad de Buenos Aires";
    if (la > -34.60) return "zona norte";
    if (lo < -58.55 || (la > -34.72 && lo < -58.50)) return "zona oeste";
    return "zona sur";
}
} // namespace

std::vector<LineVariant> read_buenos_aires(const std::string& reply, std::string& err) {
    std::vector<LineVariant> out;
    err.clear();
    OsmData d;
    // (a reply cut short says so in its remark: half a list would look like the whole one)
    const auto rem = reply.find("\"remark\"");
    if (!parse_osm_json(reply, d) || (rem != std::string::npos && low(reply.substr(rem, 300)).find("error") != std::string::npos)) {
        err = tr_lit("Respuesta ilegible de OpenStreetMap");
        return out;
    }
    const auto bounds = read_bounds(reply);
    struct Set { // one line: its ways, the land it covers
        Bounds b{};
        std::string op;
        std::vector<std::size_t> at;
    };
    std::map<int, std::vector<Set>> lines;
    std::map<int, std::vector<LineVariant>> ways;
    for (const auto& [id, r] : d.rels) {
        LineVariant v;
        v.osm_id = id;
        v.ref = tag(r.tags, "ref"), v.name = tag(r.tags, "name");
        v.from = tag(r.tags, "from"), v.to = tag(r.tags, "to");
        v.op = tag(r.tags, "operator"), v.network = tag(r.tags, "network");
        const auto no = number_of(v);
        if (no.empty()) continue;
        if (v.name.empty()) v.name = v.ref + ": " + v.from + " → " + v.to;
        const int n = std::atoi(no.c_str());
        if (n <= 0) continue;
        v.ref = no;
        v.cc = "AR";
        if (const auto b = bounds.find(id); b != bounds.end()) {
            v.lat = (b->second[0] + b->second[2]) * 0.5;
            v.lon = (b->second[1] + b->second[3]) * 0.5;
        }
        ways[n].push_back(std::move(v));
    }
    for (auto& [n, v] : ways) {
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return std::tie(a.name, a.osm_id) < std::tie(b.name, b.osm_id); });
        auto& sets = lines[n];
        for (std::size_t i = 0; i < v.size(); ++i) {
            const auto it = bounds.find(v[i].osm_id);
            const Bounds b = it == bounds.end() ? Bounds{} : it->second;
            const std::string op = low(v[i].op);
            Set* s = nullptr;
            // (from 500 on every town numbers its own: the same line only where they share land and company)
            for (auto& q : sets) {
                const bool over = b[0] < q.b[2] && b[2] > q.b[0] && b[1] < q.b[3] && b[3] > q.b[1];
                if (n < 500 || (over && (op.empty() || q.op.empty() || op == q.op))) {
                    s = &q;
                    break;
                }
            }
            if (!s) {
                sets.push_back({b, op, {i}});
                continue;
            }
            s->b = {(std::min)(s->b[0], b[0]), (std::min)(s->b[1], b[1]), (std::max)(s->b[2], b[2]), (std::max)(s->b[3], b[3])};
            if (s->op.empty()) s->op = op;
            s->at.push_back(i);
        }
        for (const auto& s : sets) {
            std::string op;
            for (const auto i : s.at)
                if (op.empty()) op = v[i].op;
            const std::string where = side_of((s.b[0] + s.b[2]) * 0.5, (s.b[1] + s.b[3]) * 0.5);
            for (const auto i : s.at) {
                auto l = v[i];
                l.op = op; // (one line, one company: the ways that do not say it go with the others)
                l.place = n < 500 ? "Buenos Aires" : where + ", Buenos Aires";
                out.push_back(std::move(l));
            }
        }
    }
    if (out.empty()) err = tr_lit("OpenStreetMap no devolvió ninguna línea de Buenos Aires: probá de nuevo en un rato");
    return out;
}

std::vector<LineVariant> lines_of_buenos_aires(const std::string& line, std::string& err) {
    const std::string kind = "rel[\"type\"=\"route\"][\"route\"~\"^(bus|trolleybus|minibus)$\"]";
    const auto t = overpass_quick("[out:json][timeout:140];(" + kind + "(-34.75,-59.15,-34.20,-58.20);" + kind + "(-35.15,-59.15,-34.60,-57.75););out tags bb;", err);
    if (t.empty()) return {};
    auto v = read_buenos_aires(t, err);
    std::string want;
    for (std::size_t i = 0; i < line.size() && want.empty(); ++i) want = digits_at(line, i);
    if (want.empty()) return v;
    std::erase_if(v, [&](const LineVariant& l) { return l.ref != want; });
    if (v.empty() && err.empty()) err = tr_lit("Esa línea no está en OpenStreetMap: vaciá el número para ver todas las de Buenos Aires");
    return v;
}

} // namespace omsi::routegen
