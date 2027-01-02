#include "beamng_convert/signals.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "beamng/bng_json.hpp"
#include "o3d/o3d_loader.hpp"
#include "omsi/crossing_height_deform.hpp"
#include "omsi/path_utf8.hpp"
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::beamng_map {

using bng::JsonValue;

namespace {

void push(Cycle& c, Show w, double seconds) {
    if (seconds <= 1e-6) return;
    if (!c.empty() && c.back().what == w) c.back().seconds += seconds;
    else c.push_back({w, seconds});
}
// c as seen `by` seconds later: what it showed at 0 is shown at `by`
Cycle later(const Cycle& c, double by, double whole) {
    by = std::fmod(std::fmod(by, whole) + whole, whole);
    Cycle r;
    double from = whole - by; // second of c that comes first
    for (int turn = 0; turn < 2; ++turn) {
        double t = 0;
        for (const auto& q : c) {
            const double a = (std::max)(t, turn ? 0.0 : from), b = (std::min)(t + q.seconds, turn ? from : whole);
            push(r, q.what, b - a);
            t += q.seconds;
        }
    }
    return r;
}

const char* const kState[] = {"redTrafficLight", "redYellowTrafficLight", "greenTrafficLight", "yellowTrafficLight", "offTrafficLight"};

JsonValue str(const std::string& s) { return JsonValue::make_string(s); }
JsonValue num(double v) { return JsonValue::make_number_text(number(v, 6)); }

} // namespace

bool waits_for_a_train(const sco::ScoTrafficLightsGroup& g) {
    return std::any_of(g.lights.begin(), g.lights.end(), [](const auto& l) { return has_any(lower(l.name), {"rail", "bahn", "zug", "bue", "schranke"}); });
}

LightGroup group_of(const sco::ScoTrafficLightsGroup& g) {
    LightGroup r;
    r.cycle = g.cycle;
    if (!(r.cycle > 0.5))
        for (const auto& l : g.lights) {
            double t = 0;
            for (const auto& p : l.phases) t += p.duration;
            r.cycle = (std::max)(r.cycle, t);
        }
    if (!(r.cycle > 0.5)) r.cycle = 60;
    for (const auto& l : g.lights) {
        Cycle c;
        double t = 0;
        Show w = Show::off;
        for (const auto& p : l.phases) {
            w = p.phase < 0 || p.phase > 11 ? Show::off : p.phase < 3 ? Show::red : p.phase < 6 ? Show::red_yellow : p.phase < 9 ? Show::green : Show::yellow;
            const double d = (std::clamp)(static_cast<double>(p.duration), 0.0, r.cycle - t);
            push(c, w, d), t += d;
        }
        push(c, w, r.cycle - t); // (the last one stays until the cycle begins again)
        r.lights.push_back(std::move(c));
    }
    return r;
}

Show shown_at(const Cycle& c, double second) {
    double t = 0;
    for (const auto& q : c)
        if ((t += q.seconds) > second) return q.what;
    return c.empty() ? Show::off : c.back().what;
}

Signals read_signals(const JsonValue& j, const JsonValue& definitions) {
    Signals r;
    const auto& states = definitions.get("states");
    const auto show_of = [&](const std::string& state) {
        std::string n = lower(state);
        const auto& d = states.get(state);
        const auto word = [&](const JsonValue& v) {
            for (std::size_t i = 0; i < v.size(); ++i) n += " " + lower(v[i].as_string());
        };
        bool flash = n.find("flash") != std::string::npos;
        if (d.is_object()) { // what the level itself says of it
            n.clear();
            word(d.get("lights"));
            if (const auto& f = d.get("flashingLights"); f.size()) {
                flash = true;
                for (std::size_t i = 0; i < f.size(); ++i) word(f[i]);
            }
        }
        const bool red = has_any(n, {"red"}), yellow = has_any(n, {"yellow", "amber"}), green = has_any(n, {"green", "cyan"});
        // (one that flashes red is a stop, one that flashes yellow lets pass)
        if (flash) ++r.flashing;
        if (flash && yellow && !red) return Show::green;
        return red && yellow ? Show::red_yellow : red ? Show::red : green ? Show::green : yellow ? Show::yellow : Show::off;
    };
    std::map<int, const JsonValue*> controllers;
    const auto& cs = j.get("controllers");
    for (std::size_t i = 0; i < cs.size(); ++i) controllers[cs[i].get("id").as_int()] = &cs[i];
    std::map<int, std::pair<int, std::map<int, int>>> seqs; // id -> its group, and of each controller its light there
    const auto& ss = j.get("sequences");
    for (std::size_t i = 0; i < ss.size(); ++i) {
        const auto& s = ss[i];
        const auto flag = [&](const char* k) { return s.get(k).is_bool() && s.get(k).as_bool(); };
        if (flag("startDisabled") || flag("ignoreTimer")) continue;
        struct Run {
            int id = 0;
            double from = 0;
            Cycle c;
        };
        std::vector<Run> runs;
        double at = 0, whole = 0;
        const auto& phases = s.get("phases");
        for (std::size_t p = 0; p < phases.size(); ++p) {
            if (phases[p].get("startTime").is_number()) at = (std::max)(0.0, phases[p].get("startTime").as_number());
            double longest = 0;
            const auto& ids = phases[p].get("controllerIds");
            for (std::size_t q = 0; q < ids.size(); ++q) {
                const auto c = controllers.find(ids[q].as_int());
                if (c == controllers.end()) continue;
                Run u;
                u.id = c->first, u.from = at;
                double t = 0;
                const auto& of = c->second->get("states");
                for (std::size_t k = 0; k < of.size(); ++k) {
                    const std::string n = of[k].get("state").as_string();
                    double d = of[k].get("duration").as_number_lenient(states.get(n).get("duration").as_number_lenient(-1));
                    const Show w = show_of(n);
                    if (k + 1 == of.size() || d < 0) { // (the last one stays)
                        u.c.push_back({w, (std::max)(d, 0.0)}), t += (std::max)(d, 0.0);
                        break;
                    }
                    u.c.push_back({w, d}), t += d;
                }
                longest = (std::max)(longest, t);
                if (!u.c.empty()) runs.push_back(std::move(u));
            }
            at += longest, whole = (std::max)(whole, at);
        }
        if (whole < 1 || runs.empty()) continue;
        LightGroup g;
        g.cycle = whole;
        auto& mine = seqs[s.get("id").as_int()];
        mine.first = static_cast<int>(r.groups.size());
        // (one may be started by several phases, before it has come to its end: it begins anew)
        std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.from < b.from; });
        for (std::size_t first = 0; first < runs.size(); ++first) {
            if (!mine.second.emplace(runs[first].id, static_cast<int>(g.lights.size())).second) continue;
            Cycle c;
            for (std::size_t i = first; i < runs.size();) {
                std::size_t n = i + 1;
                while (n < runs.size() && runs[n].id != runs[first].id) ++n;
                const double room = (n < runs.size() ? runs[n].from : runs[first].from + whole) - runs[i].from;
                double t = 0;
                for (const auto& q : runs[i].c) {
                    const double d = (std::min)(q.seconds, room - t);
                    push(c, q.what, d), t += d;
                }
                push(c, runs[i].c.back().what, room - t);
                i = n;
            }
            g.lights.push_back(later(c, runs[first].from + s.get("startTime").as_number_lenient(0), whole));
        }
        r.groups.push_back(std::move(g));
    }
    const auto& is = j.get("instances");
    for (std::size_t i = 0; i < is.size(); ++i) {
        const auto& o = is[i];
        const auto v = [&](const char* k) {
            const auto& q = o.get(k);
            return q.size() >= 3 ? V3{q[0].as_number(), q[1].as_number(), q[2].as_number()} : V3{};
        };
        SignalPoint p;
        p.name = o.get("name").as_string(), p.group = o.get("group").as_string(), p.pos = v("pos"), p.dir = v("dir");
        const double l = std::hypot(p.dir.x, p.dir.y);
        if (o.get("pos").size() < 3) continue;
        const auto s = seqs.find(o.get("sequenceId").as_int());
        const bool off = o.get("startDisabled").is_bool() && o.get("startDisabled").as_bool();
        if (s != seqs.end() && !off && l > 1e-6)
            if (const auto c = s->second.second.find(o.get("controllerId").as_int()); c != s->second.second.end()) p.seq = s->second.first, p.light = c->second;
        if (p.seq < 0) {
            const auto c = controllers.find(o.get("controllerId").as_int());
            const std::string type = c == controllers.end() ? std::string() : lower(c->second->get("type").as_string());
            ++(has_any(type, {"light"}) ? r.still : r.signs);
        }
        if (l > 1e-6) p.dir = {p.dir.x / l, p.dir.y / l, 0};
        r.points.push_back(std::move(p));
    }
    return r;
}

std::pair<std::string, std::string> write_signals(const Signals& s) {
    JsonValue out = JsonValue::make_object(), cs = JsonValue::make_array(), qs = JsonValue::make_array(), is = JsonValue::make_array();
    int id = 0;
    bool more = false; // states the game does not bring
    std::map<std::pair<int, int>, int> controller;
    std::vector<int> sequence;
    for (std::size_t g = 0; g < s.groups.size(); ++g) {
        // every light runs through its own whole cycle, all at once: one phase
        JsonValue ids = JsonValue::make_array();
        for (std::size_t l = 0; l < s.groups[g].lights.size(); ++l) {
            if (std::none_of(s.points.begin(), s.points.end(), [&](const auto& p) { return p.seq == static_cast<int>(g) && p.light == static_cast<int>(l); })) continue;
            JsonValue c = JsonValue::make_object(), st = JsonValue::make_array();
            bool own = false;
            for (const auto& q : s.groups[g].lights[l]) {
                own = own || q.what == Show::red_yellow || q.what == Show::off;
                JsonValue e = JsonValue::make_object();
                e.set("state", str(kState[static_cast<int>(q.what)])), e.set("duration", num(std::round(q.seconds * 1000) / 1000));
                st.push_back(e);
            }
            more = more || own;
            c.set("id", num(++id)), c.set("name", str("luz_" + std::to_string(g + 1) + "_" + std::to_string(l))), c.set("type", str(own ? "lightsOmsi" : "lightsBasic")), c.set("states", st);
            controller[{static_cast<int>(g), static_cast<int>(l)}] = id;
            ids.push_back(num(id)), cs.push_back(c);
        }
        sequence.push_back(0);
        if (!ids.size()) continue;
        JsonValue q = JsonValue::make_object(), ph = JsonValue::make_array(), one = JsonValue::make_object();
        one.set("controllerIds", ids), ph.push_back(one);
        q.set("id", num(++id)), q.set("name", str("ciclo_" + std::to_string(g + 1))), q.set("startTime", num(0)), q.set("startDisabled", JsonValue::make_bool(false)), q.set("ignoreTimer", JsonValue::make_bool(false)), q.set("phases", ph);
        sequence.back() = id, qs.push_back(q);
    }
    for (const auto& p : s.points) {
        const auto v = [](const V3& a) {
            JsonValue r = JsonValue::make_array();
            for (const double c : {a.x, a.y, a.z}) r.push_back(num(std::round(c * 10000) / 10000));
            return r;
        };
        JsonValue o = JsonValue::make_object();
        o.set("id", num(++id)), o.set("name", str(p.name)), o.set("controllerId", num(controller[{p.seq, p.light}])), o.set("sequenceId", num(sequence[static_cast<std::size_t>(p.seq)]));
        o.set("pos", v(p.pos)), o.set("dir", v(p.dir)), o.set("group", str(p.group)), o.set("startDisabled", JsonValue::make_bool(false));
        is.push_back(o);
    }
    out.set("controllers", cs), out.set("instances", is), out.set("sequences", qs);
    if (!more) return {bng::json_write_pretty(out) + "\n", {}};
    // (what the game's own file says stays; these are added to it)
    return {bng::json_write_pretty(out) + "\n", R"({
  "states": {
    "redYellowTrafficLight": {"name": "Red and yellow", "action": "stop", "duration": 1, "lights": ["red", "yellow", "black"]},
    "offTrafficLight": {"name": "Off", "duration": 1, "lights": ["black", "black", "black"]}
  },
  "types": {
    "lightsOmsi": {"name": "OMSI", "states": ["redTrafficLight", "redYellowTrafficLight", "greenTrafficLight", "yellowTrafficLight", "offTrafficLight"], "defaultIndex": 1, "isSimple": false}
  }
}
)"};
}

// ---- lenses ----
std::vector<Lamp> lamps_of(const sco::SceneryObject& sc) {
    std::vector<Lamp> r;
    const auto light = [](const std::string& var) {
        const std::string v = lower(var);
        return v == "red" || v == "rot" ? 0 : v == "yellow" || v == "gelb" ? 1 : v == "green" || v == "gruen" || v == "gr\xFCn" ? 2 : -1;
    };
    for (const auto& l : sc.lights) {
        const int k = light(l.variable);
        if (k < 0) continue;
        V3 d{l.direction.x, l.direction.y, l.direction.z};
        const double n = length(d);
        d = n > 1e-6 ? d * (1 / n) : V3{0, 1, 0};
        r.push_back({k, {l.position.x, l.position.y, l.position.z}, d, (std::clamp)(l.size / 2.4, 0.05, 0.2)}); // (its glow is wider than the lens)
    }
    for (const auto& v : sc.visible_links) { // no glow: where the mesh is that only shows when it is lit
        const int k = light(v.var_name);
        if (k < 0 || v.value == 0 || v.mesh_index < 0 || static_cast<std::size_t>(v.mesh_index) >= sc.meshes.size()) continue;
        if (std::any_of(r.begin(), r.end(), [&](const Lamp& l) { return l.light == k; })) continue;
        const auto& ref = sc.meshes[static_cast<std::size_t>(v.mesh_index)];
        if (!ref.is_o3d) continue;
        const auto o = o3d::load_mapped_shared(sco::resolve_sco_o3d(sc.sco_path.parent_path(), path_utf8(ref.mesh_file)));
        if (!o || !o->valid() || o->mesh().encrypted) continue;
        V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
        const auto turn = o3d::o3d_mesh_draw_matrix(o->mesh());
        for (const auto& w : o->mesh().vertex_span()) {
            const auto at = o3d::transform_vertex_with_ma4(w, turn);
            const auto& p = at.position;
            lo = V3{(std::min)(lo.x, static_cast<double>(p[0])), (std::min)(lo.y, static_cast<double>(p[1])), (std::min)(lo.z, static_cast<double>(p[2]))};
            hi = V3{(std::max)(hi.x, static_cast<double>(p[0])), (std::max)(hi.y, static_cast<double>(p[1])), (std::max)(hi.z, static_cast<double>(p[2]))};
        }
        if (lo.x > hi.x) continue;
        r.push_back({k, {(lo.x + hi.x) / 2, hi.y, (lo.z + hi.z) / 2}, {0, 1, 0}, (std::clamp)((std::min)(hi.x - lo.x, hi.z - lo.z) / 2, 0.05, 0.2)});
    }
    return r;
}

std::string lamps_text(const std::vector<Lamp>& v) {
    std::string s;
    for (const auto& l : v) {
        s += (s.empty() ? "" : ";") + std::to_string(l.light);
        for (const double c : {l.at.x, l.at.y, l.at.z, l.dir.x, l.dir.y, l.dir.z, l.r}) s += " " + number(c);
    }
    return s;
}
std::vector<Lamp> lamps_from(const std::string& s) {
    std::vector<Lamp> r;
    std::istringstream all(s);
    for (std::string one; std::getline(all, one, ';') && r.size() < 64;) {
        std::istringstream in(one);
        in.imbue(std::locale::classic());
        Lamp l;
        if (in >> l.light >> l.at.x >> l.at.y >> l.at.z >> l.dir.x >> l.dir.y >> l.dir.z >> l.r && l.light >= 0 && l.light < 3 && l.r > 0 && l.r < 2 && length(l.dir) > 0.5) r.push_back(l);
    }
    return r;
}

Part lamp_disc(const Lamp& l) {
    static constexpr const char* kName[] = {"semaforo_rojo", "semaforo_amarillo", "semaforo_verde"};
    Part p;
    p.material = kName[l.light];
    const V3 n = l.dir, side0 = std::fabs(n.z) > 0.9 ? V3{1, 0, 0} : cross({0, 0, 1}, n), side = side0 * (1 / length(side0)), up = cross(n, side), c = l.at + n * 0.015; // (before the head's own dark glass)
    constexpr int N = 16;
    for (int i = 0; i < N; ++i) {
        const double w = 2 * kPi * i / N;
        const V3 q = c + side * (std::cos(w) * l.r) + up * (std::sin(w) * l.r);
        p.v.push_back({static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z)});
        p.n.push_back({static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)});
        p.uv.push_back({static_cast<float>(0.5 + std::cos(w) * 0.5), static_cast<float>(0.5 - std::sin(w) * 0.5)});
        if (i > 1) p.t.push_back({0, static_cast<std::uint32_t>(i - 1), static_cast<std::uint32_t>(i)});
    }
    return p;
}

} // namespace omsi::beamng_map
