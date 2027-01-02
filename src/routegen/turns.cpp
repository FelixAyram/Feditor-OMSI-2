// Which street leads into which at a crossing: the streets drawn between its nodes, their directions, and the turns
// OpenStreetMap forbids or prescribes (type=restriction relations). turn:lanes gives each lane its arrows.
#include <algorithm>

#include "routegen/graph.hpp"

namespace omsi::routegen {

TurnRules read_turn_rules(const OsmData& d) {
    TurnRules t;
    for (const auto& [id, r] : d.rels) {
        const std::string& type = tag(r.tags, "type");
        if (type != "restriction" && type.rfind("restriction:", 0) != 0) continue;
        const std::string* kind = &tag(r.tags, "restriction");
        if (kind->empty()) kind = &tag(r.tags, "restriction:motorcar");
        const bool no = kind->rfind("no_", 0) == 0, only = kind->rfind("only_", 0) == 0;
        if (!no && !only) continue; // (hgv only, by the hour...)
        const std::string& ex = tag(r.tags, "except");
        if (ex.find("motorcar") != std::string::npos || ex.find("motor_vehicle") != std::string::npos) continue;
        std::vector<std::int64_t> from, to, via_way;
        std::int64_t via = 0;
        for (const auto& m : r.members) {
            if (m.role == "from" && m.type == 'w') from.push_back(m.ref);
            else if (m.role == "to" && m.type == 'w') to.push_back(m.ref);
            else if (m.role == "via" && m.type == 'n') via = m.ref;
            else if (m.role == "via" && m.type == 'w') via_way.push_back(m.ref);
        }
        // A real restriction is 1 from x 1 to; a malformed relation with
        // thousands of each would emit millions of rules from a small input.
        if (from.size() > 64 || to.size() > 64) continue;
        for (const auto a : from)
            for (const auto b : to) {
                if (via) t.at_node[via].push_back({a, b, only});
                else if (via_way.size() == 1 && no) t.over_way[via_way[0]].push_back({a, b, false});
            }
        ++t.count;
    }
    return t;
}

std::vector<std::vector<int>> inner_edges(const Network& n) {
    std::vector<std::vector<int>> v(n.clusters.size());
    for (std::size_t i = 0; i < n.edges.size(); ++i)
        if (n.edges[i].inner && n.edges[i].a >= 0 && static_cast<std::size_t>(n.edges[i].a) < n.clusters.size())
            v[static_cast<std::size_t>(n.edges[i].a)].push_back(static_cast<int>(i));
    return v;
}

std::set<std::pair<int, int>> allowed_turns(const Network& n, int ci, const std::vector<int>& inner, const TurnRules& t,
                                            std::map<std::pair<int, int>, std::vector<int>>* via) {
    std::set<std::pair<int, int>> out;
    std::map<std::pair<int, int>, double> dist;
    const auto& c = n.clusters[static_cast<std::size_t>(ci)];
    struct End { // an edge's end at the crossing
        int edge;
        bool b;
        std::int64_t node, way;
        bool in, out;
    };
    std::vector<End> ends;
    for (const int ei : c.edges) {
        if (ei < 0 || static_cast<std::size_t>(ei) >= n.edges.size()) continue;
        const auto& e = n.edges[static_cast<std::size_t>(ei)];
        if (e.osm.empty()) continue;
        if (e.a == ci) ends.push_back({ei, false, e.osm.front(), e.way_a, !e.oneway, true});
        if (e.b == ci) ends.push_back({ei, true, e.osm.back(), e.way_b, true, !e.oneway});
    }
    std::sort(ends.begin(), ends.end(), [](const End& x, const End& y) { return std::tie(x.edge, x.b) < std::tie(y.edge, y.b); });
    ends.erase(std::unique(ends.begin(), ends.end(), [](const End& x, const End& y) { return x.edge == y.edge && x.b == y.b; }), ends.end());
    const auto denied = [&](std::int64_t before, std::int64_t from, std::int64_t node, std::int64_t to) {
        if (const auto it = t.at_node.find(node); it != t.at_node.end()) {
            bool only = false, named = false;
            for (const auto& r : it->second) {
                if (r.from != from) continue;
                if (!r.only && r.to == to && from != to) return true;
                if (r.only) only = true, named |= r.to == to;
            }
            if (only && !named) return true;
        }
        if (before)
            if (const auto it = t.over_way.find(from); it != t.over_way.end())
                for (const auto& r : it->second)
                    if (r.from == before && r.to == to) return true;
        return false;
    };
    // Inner streets by the node they touch: expanding a state used to scan
    // every inner street of the crossing, however far away it was.
    std::map<std::int64_t, std::vector<int>> inner_at;
    for (const int ii : inner) {
        if (ii < 0 || static_cast<std::size_t>(ii) >= n.edges.size()) continue;
        const auto& e = n.edges[static_cast<std::size_t>(ii)];
        if (e.osm.empty()) continue;
        inner_at[e.osm.front()].push_back(ii);
        if (e.osm.back() != e.osm.front()) inner_at[e.osm.back()].push_back(ii);
    }
    for (const auto& s : ends) {
        if (!s.in) continue;
        struct At {
            std::int64_t node, way, before;
            std::vector<int> used, way_used;
            double len = 0;
        };
        std::vector<At> q{{s.node, s.way, 0, {}, {}, 0}};
        for (std::size_t k = 0; k < q.size() && k < 400; ++k) {
            const At at = q[k];
            for (const auto& o : ends) {
                // (back into the same street only round a loop at its end)
                if (!o.out || o.node != at.node || (o.edge == s.edge && o.b == s.b && (ends.size() > 1 || at.used.empty()))) continue;
                if (denied(at.before, at.way, at.node, o.way)) continue;
                const std::pair<int, int> k{s.edge * 2 + s.b, o.edge * 2 + o.b};
                out.insert(k);
                if (!via) continue;
                if (const auto [it, fresh] = dist.try_emplace(k, at.len); fresh || at.len < it->second) it->second = at.len, (*via)[k] = at.way_used;
            }
            if (at.used.size() >= 8) continue;
            const auto touching = inner_at.find(at.node);
            if (touching == inner_at.end()) continue;
            for (const int ii : touching->second) {
                // The 400 cap bounds expansions, not memory: without a queue
                // cap a tangled crossing queues states without limit, each
                // carrying two heap vectors. Past the cap, stop enqueueing.
                if (q.size() >= 4000) break;
                if (std::find(at.used.begin(), at.used.end(), ii) != at.used.end()) continue;
                const auto& e = n.edges[static_cast<std::size_t>(ii)];
                for (int rev = 0; rev < (e.oneway ? 1 : 2); ++rev) {
                    if ((rev ? e.osm.back() : e.osm.front()) != at.node) continue;
                    const std::int64_t w0 = rev ? e.way_b : e.way_a, w1 = rev ? e.way_a : e.way_b;
                    if (denied(at.before, at.way, at.node, w0)) continue;
                    At nx{rev ? e.osm.front() : e.osm.back(), w1, w0 == w1 ? at.way : 0, at.used, at.way_used, at.len + e.length};
                    nx.used.push_back(ii);
                    nx.way_used.push_back(ii * 2 + rev);
                    q.push_back(std::move(nx));
                }
            }
        }
    }
    return out;
}

std::vector<std::uint8_t> turn_lanes(const Edge& e, bool against, bool left_hand) {
    const int n = against ? e.cls.back : e.cls.fwd;
    const std::string* s = &tag(e.tags, against ? "turn:lanes:backward" : "turn:lanes:forward");
    if (s->empty() && !against && e.oneway) s = &tag(e.tags, "turn:lanes");
    if (s->empty() || n <= 0) return {};
    std::vector<std::uint8_t> v;
    std::uint8_t cur = 0;
    std::size_t a = 0;
    const auto word = [&](std::string_view w) {
        const auto has = [&](std::string_view k) { return w.find(k) != std::string_view::npos; };
        if (has("merge")) return;
        if (w == "through") cur |= 2;
        else if (has("left") || w == "reverse") cur |= left_hand ? 1 : 4;
        else if (has("right")) cur |= left_hand ? 4 : 1;
    };
    for (std::size_t i = 0; i <= s->size(); ++i) {
        const char c = i < s->size() ? (*s)[i] : '|';
        if (c != '|' && c != ';') continue;
        word(std::string_view(*s).substr(a, i - a));
        a = i + 1;
        if (c == '|') v.push_back(cur), cur = 0;
    }
    // Budapest: "through|right|", the last one a bike lane that "lanes" does not count. Without it the arrows of all of them
    // were given up, and from any lane the cars turned anywhere.
    if (static_cast<int>(v.size()) > n) {
        const char* way = against ? ":backward" : ":forward";
        const auto list = [&](const char* key) {
            const std::string* q = &tag(e.tags, (std::string(key) + way).c_str());
            if (q->empty() && !against && e.oneway) q = &tag(e.tags, key);
            std::vector<std::string> out;
            for (std::size_t i = 0, from = 0; !q->empty() && i <= q->size(); ++i)
                if (i == q->size() || (*q)[i] == '|') out.push_back(q->substr(from, i - from)), from = i + 1;
            out.resize(v.size() == out.size() ? out.size() : 0);
            return out;
        };
        const auto bikes = list("bicycle:lanes"), buses = list("psv:lanes");
        for (std::size_t i = v.size(); i-- > 0 && static_cast<int>(v.size()) > n;) {
            const bool kerb = left_hand ? i == 0 : i + 1 == v.size();
            const bool bike = bikes.empty() ? kerb && v[i] == 0 : bikes[i] == "designated" && (buses.empty() || buses[i] != "designated");
            if (bike) v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    if (static_cast<int>(v.size()) != n) return {}; // (the tags speak of other lanes than the street got)
    if (!left_hand) std::reverse(v.begin(), v.end()); // (written from the left; here the kerb's lane first)
    return v;
}

} // namespace omsi::routegen
