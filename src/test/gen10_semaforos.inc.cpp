// Traffic lights: what each country's are like (signal_looks.hpp), where their posts stand (junction_posts.hpp), the objects
// (signal_models.hpp) and their scripts. Part of the self test.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "editor/junction_posts.hpp"
#include "omsi/junction_gen.hpp"
#include "omsi/script/osc_vm.hpp"
#include "omsi/script/var_registry.hpp"
#include "routegen/art.hpp"
#include "routegen/signal_looks.hpp"
#include "routegen/signal_models.hpp"

namespace gen10_semaforos {
namespace fs = std::filesystem;
using namespace omsi;
using namespace omsi::routegen;

// Four streets that meet at right angles (the first two lie east and west), 11 m from the middle; `none`: without the one to the west.
inline editor::JunctionResult crossing(const fs::path& to, const SignalLook& l, const RoadClass& ew, const RoadClass& ns, bool left, bool none = false) {
    const auto dir = to / (left ? "izquierda" : "derecha"); // (a .sli is read once)
    write_road(dir, ew, {0}, {}, left), write_road(dir, ns, {0}, {}, left);
    std::vector<map::SplineInst> s;
    const double a = 5 + ns.half(), b = 5 + ew.half();
    const auto road = [&](const RoadClass& c, double x, double y, float h, int id) {
        map::SplineInst q{};
        q.sli_path = dir / (c.stem() + ".sli"), q.id = id, q.heading_deg = h, q.length = 40.f;
        q.position = {static_cast<float>(x), static_cast<float>(y), 0.f, 0.f};
        s.push_back(q);
    };
    road(ew, a, 0, 90, 901);
    if (!none) road(ew, -a, 0, 270, 902);
    road(ns, 0, b, 0, 903), road(ns, 0, -b, 180, 904);
    editor::JunctionParams p{};
    p.quiet = true, p.crossings = true;
    p.signals.enabled = p.signals.poles = p.signals.by_axis = true, p.signals.turn_arrows = false;
    ask_signals(l, p.signals);
    return editor::build_junction(s, dir, p);
}
struct Seen {
    int near_ = 0, far_ = 0, back = 0, other = 0, arms = 0, heads = 0; // by JunctionPole::place; heads: on arms
    int lights = 0, without = 0, before = 0, asphalt = 0, tight = 0, turned = 0, close = 0, walkers = 0, middle = 0;
};
inline Seen look_at(const editor::JunctionResult& r) {
    Seen s;
    for (std::size_t i = 0; i < r.signals.lights.size(); ++i) {
        if (r.signals.lights[i].kind != 0) continue;
        ++s.lights;
        s.without += std::none_of(r.signals.poles.begin(), r.signals.poles.end(), [&](const auto& p) { return p.light == static_cast<int>(i); });
    }
    const auto dep = [](const editor::JunctionArmInfo& a, float x, float y) { return -((x - a.mouth_x) * a.dir_x + (y - a.mouth_y) * a.dir_y); };
    const auto lat = [](const editor::JunctionArmInfo& a, float x, float y) { return (x - a.mouth_x) * a.dir_y - (y - a.mouth_y) * a.dir_x; };
    for (const auto& p : r.signals.poles) {
        const auto& a = r.arms[static_cast<std::size_t>(p.arm)];
        const float d = dep(a, p.x, p.y), u = lat(a, p.x, p.y);
        if (p.kind == 2) ++s.walkers, s.middle += p.host < 0 && std::fabs(d - a.zebra_dep) < a.zebra_half - 0.3f && a.zebra_dep > 0; // (where they walk)
        if (p.kind == 0) {
            (p.place == 1 ? s.near_ : p.place == 2 ? s.other : p.place == 3 ? s.far_ : s.back) += 1;
            const float want = std::atan2(a.dir_x, a.dir_y) * 57.29578f;
            s.turned += std::fabs(std::remainder(p.heading_deg - want, 360.f)) > 1.f; // (it looks at who comes)
            s.before += p.place <= 2 && d < a.stop_dep + 0.35f;
            s.arms += !p.over.empty(), s.heads += static_cast<int>(p.over.size());
        }
        if (p.host >= 0) continue;
        for (const auto& b : r.arms) { // on the roads' own asphalt, as far as they keep their kerbs
            const float e = dep(b, p.x, p.y), v = lat(b, p.x, p.y);
            if (e < 1.f && e > -20.f && v > b.u_l - 0.1f && v < b.u_r + 0.1f && !b.median) ++s.asphalt;
        }
        if (d < 1.f && p.place == 1) { // room left to walk by
            const float walk = u > 0 ? a.sidewalk_right : a.sidewalk_left, off = u > 0 ? u - a.u_r : a.u_l - u;
            s.tight += walk > 1.7f && walk - off < 1.2f;
        }
        for (const auto& q : r.signals.poles) s.close += &q < &p && q.host < 0 && std::hypot(q.x - p.x, q.y - p.y) < 1.f;
    }
    return s;
}
// A script's variables after so many seconds of a light that is green, yellow and red by turns.
struct Play {
    script::VarRegistry reg;
    std::vector<float> v;
    script::OscVM vm;
    bool ok = false;
    float now = 36000.f;
    Play(const fs::path& dir, const std::string& prog) {
        (void)reg.merge_bus_lists(dir, {fs::path("script") / (prog + "_varlist.txt")}, {});
        reg.ensure_float("TrafficLightPhase");
        ok = vm.load(dir, {fs::path("script") / (prog + ".osc")}, reg) && vm.unsupported().empty();
        v.assign(reg.float_var_count(), 0.f);
        vm.bind_vars(&v, &reg);
        step(0, 0);
        vm.run_init();
    }
    void step(float dt, float phase) {
        now += dt;
        script::OscSystemState s{};
        s.time = s.get_time = now, s.timegap = dt;
        vm.set_system_state(s);
        set("TrafficLightPhase", phase);
        if (dt > 0) vm.run_frame(dt);
    }
    void run(float secs, float phase) {
        for (float t = 0; t < secs - 0.01f; t += 0.1f) step(0.1f, phase);
    }
    void set(const char* k, float x) {
        if (const auto i = reg.float_index(k); i && static_cast<std::size_t>(*i) < v.size()) v[static_cast<std::size_t>(*i)] = x;
    }
    float get(const char* k) const {
        const auto i = reg.float_index(k);
        return i && static_cast<std::size_t>(*i) < v.size() ? v[static_cast<std::size_t>(*i)] : -99.f;
    }
};
} // namespace gen10_semaforos

static void checks_semaforos(const std::function<void(const char*, bool)>& check) {
    using namespace gen10_semaforos;
    const auto look = [](const char* cc, double la = 0, double lo = 0) { return signal_look(cc, la, lo); };
    { // the countries
        const auto de = look("DE"), gb = look("GB"), us = look("US", 41.9, -87.6), ar = look("ar", -34.6, -58.4), cn = look("CN"), au = look("AU"), jp = look("JP"), fr = look("FR"), es = look("ES"), none = look("");
        check("luces: Europa continental de este lado", de.place.real && de.place.near_side && de.place.beyond == 0 && de.red_yellow == 1.f && none.place.near_side);
        check("luces: Gran Bretana e Irlanda, la segunda de espaldas y placa de borde claro", gb.place.near_side && gb.place.beyond == 2 && gb.board == SignalLook::edged && gb.red_yellow == 2.f && look("IE").place.beyond == 2 && look("IE").red_yellow == 0.f);
        check("luces: Estados Unidos solo del otro lado, una cabeza por carril", !us.place.near_side && us.place.beyond == 1 && us.place.per_lane && us.place.arm_lanes == 1 && us.walker == SignalLook::hand && us.count == 1);
        check("luces: Los Angeles y Nueva York no son iguales", us.box.r > 200 && look("US", 34, -118).box.r < 60 && look("US", 40.7, -74).board == SignalLook::no_board);
        check("luces: Argentina de los dos lados, brazo desde tres carriles, algunas viejas", ar.place.near_side && ar.place.beyond == 1 && ar.place.arm_lanes == 3 && ar.place.arm_far && ar.old_ones > 0 && ar.old_ones < 0.6f && ar.walker == SignalLook::white_man);
        check("luces: China con brazo y cuenta para todos", cn.place.beyond == 1 && !cn.place.near_side && cn.count == 2);
        check("luces: Australia, las dos; Japon acostadas y grises", au.place.near_side && au.place.beyond == 2 && jp.lying && jp.box.r > 150 && jp.count == 0);
        check("luces: Francia y Espana con la chica a la altura de los ojos", fr.low && es.low && es.place.beyond == 1 && es.place.far_lanes == 2 && !de.low);
        int bad = 0, old = 0;
        for (const char* cc : {"AR", "BR", "CL", "US", "CA", "MX", "DE", "AT", "CH", "FR", "BE", "NL", "LU", "ES", "PT", "IT", "PL", "CZ", "HU", "RO", "GR", "SE", "NO", "DK", "FI", "GB", "IE", "RU", "UA", "TR", "CN", "JP", "KR", "TW", "HK", "SG", "IN", "TH", "AU", "NZ", "ZA", "EG", "AE", "XX"}) {
            const auto l = look(cc);
            bad += !l.place.real || (!l.place.near_side && l.place.beyond == 0) || l.yellow < 2.5f || l.yellow > 5.f || l.count < 0 || l.count > 2;
        }
        check("luces: en todo pais hay al menos una para cada calle", bad == 0);
        for (int i = 0; i < 1000; ++i) old += old_signals(ar, 1000000 + i * 37);
        check("luces: las viejas son su parte, siempre las mismas", old > 200 && old < 400 && old_signals(ar, 77) == old_signals(ar, 77) && !old_signals(de, 77));
    }
    { // the numbers
        using namespace omsi::editor;
        bool room = true;
        for (float w = 1.65f; w < 5; w += 0.1f) room = room && w - post_off(w) - 0.07f >= 1.199f && post_off(w) >= 0.34f;
        check("luces: el poste deja 1,2 m de vereda", room && post_off(3) == 0.6f && post_off(1.3f) > 1.f);
        check("luces: pasando la linea y antes de la senda", post_depth(0.45f, 2.3f) > 0.9f && post_depth(0.45f, 2.3f) < 2.3f && post_depth(0.45f, 0.6f) > 0.9f && post_depth(0.45f, 0) > 2);
        check("luces: cabezas en el brazo", heads_over({2, 5, 8}, false) == std::vector<float>{5} && heads_over({8, 2, 5}, true).size() == 3 && heads_over({2, 5}, false) == std::vector<float>{3.5f} && heads_over({0.5f}, true).empty() &&
                                                heads_over({2, 5, 8, 11, 14}, true).back() <= 9.5f && heads_over({12}, false).size() == 1);
    }
    { // the stop line where the map has the light
        const auto at = [](double from, int way, bool crossing) { return std::vector<LitNode>{{from, way, crossing}}; };
        check("luces: la linea de pare va hasta el nodo", std::fabs(stop_cut(10, at(14, 1, false), false) - 14.45) < 1e-6 && stop_cut(10, at(20, 1, false), false) == 10 && stop_cut(10, at(16.5, 1, false), false) == 16);
        check("luces: nunca hacia adentro, ni por la de los que se van", stop_cut(10, at(6, 1, false), false) == 10 && stop_cut(10, at(14, -1, false), false) == 10 && stop_cut(10, at(1, 1, false), false) == 10);
        check("luces: sin direccion, solo en calles de una mano o donde cruza gente", stop_cut(10, at(14, 0, false), false) == 10 && stop_cut(10, at(14, 0, false), true) > 14 && std::fabs(stop_cut(10, at(11, 0, true), false) - 14.05) < 1e-6);
        std::vector<V2d> some(6, V2d{300, 0});
        check("luces: donde estan mapeadas no se inventan", lights_mapped(some, {0, 0}) && !lights_mapped(some, {1200, 0}) && !lights_mapped({}, {0, 0}));
        OsmData d;
        d.ways[5].nodes = {1, 2, 3, 4};
        d.nodes[2].tags = {{"highway", "traffic_signals"}, {"traffic_signals:direction", "forward"}};
        d.nodes[3].tags = {{"highway", "traffic_signals"}, {"direction", "backward"}};
        Edge e;
        e.way = 5, e.osm = {1, 2, 3, 4};
        Edge b = e;
        std::reverse(b.osm.begin(), b.osm.end());
        check("luces: para quien es la luz de un nodo", light_for(d, e, 2, true) == 1 && light_for(d, e, 2, false) == -1 && light_for(d, e, 3, true) == -1 && light_for(d, b, 2, false) == 1 && light_for(d, b, 3, true) == 1 && light_for(d, e, 1, true) == 0);
    }
    std::error_code ec;
    const auto dir = fs::temp_directory_path(ec) / "f4_semaforos_test";
    fs::remove_all(dir, ec);
    { // crossings
        RoadClass two, avenue, narrow;
        two.lane_dm = 32, two.side_l_dm = two.side_r_dm = 30;
        avenue.fwd = avenue.back = 3, avenue.lane_dm = 32, avenue.side_l_dm = avenue.side_r_dm = 40, avenue.rank = 2;
        narrow = two, narrow.side_l_dm = narrow.side_r_dm = 12;
        bool sound = true, sides = true;
        std::map<std::string, Seen> v;
        for (const char* cc : {"DE", "GB", "US", "AR", "CN", "JP", "FR", "AU"}) {
            const bool left = std::string(cc) == "GB" || std::string(cc) == "JP" || std::string(cc) == "AU";
            const auto l = look(cc, cc[0] == 'U' ? 41.9 : 0, cc[0] == 'U' ? -87.6 : 0);
            const auto r = crossing(dir, l, avenue, two, left);
            const auto s = v[cc] = look_at(r);
            const bool fine = r.error.empty() && s.lights == 4 && s.without == 0 && r.signals.dark == 0 && s.before == 0 && s.asphalt == 0 && s.tight == 0 && s.turned == 0 && s.close == 0 && s.middle == 0 && s.walkers >= 8;
            if (!fine) std::printf("   %s: %s luces %d sin %d oscuras %d antes %d asfalto %d paso %d giradas %d juntas %d en la senda %d peatones %d\n", cc, r.error.c_str(), s.lights, s.without, r.signals.dark, s.before, s.asphalt, s.tight, s.turned, s.close, s.middle, s.walkers);
            sound = sound && fine;
            for (const auto& p : r.signals.poles) { // at the line: on the side they drive on
                const auto& a = r.arms[static_cast<std::size_t>(p.arm)];
                if (p.kind == 0 && p.place == 1) sides = sides && ((p.x - a.mouth_x) * a.dir_y - (p.y - a.mouth_y) * a.dir_x) * (left ? 1.f : -1.f) > 0;
            }
        }
        check("luces: pasando la linea, en la vereda, con lugar para pasar, mirando al que llega", sound);
        check("luces: del lado por donde se maneja", sides);
        check("luces: cada pais en su lugar", v["DE"].near_ == 4 && v["DE"].far_ == 0 && v["DE"].arms == 2 && v["GB"].near_ == 4 && v["GB"].back == 4 && v["GB"].arms == 0 && v["US"].near_ == 0 && v["US"].far_ == 4 && v["US"].arms == 4 && v["US"].heads == 8 &&
                                                  v["AR"].near_ == 4 && v["AR"].far_ == 4 && v["AR"].arms == 2 && v["CN"].near_ == 0 && v["CN"].far_ == 4 && v["AU"].back == 4 && v["AU"].arms == 2);
        const auto t = look_at(crossing(dir, look("AR"), two, two, false, true));
        check("luces: donde la calle termina, enfrente", t.lights == 3 && t.without == 0 && t.asphalt == 0 && t.far_ + t.other >= 3 && t.before == 0);
        const auto k = look_at(crossing(dir, look("DE"), narrow, narrow, false));
        check("luces: vereda angosta, al fondo", k.lights == 4 && k.without == 0 && k.asphalt == 0);
        RoadClass one = avenue;
        one.fwd = 0, one.back = 3;
        const auto w = look_at(crossing(dir, look("DE"), one, two, false));
        check("luces: tres carriles de una mano, de los dos lados", w.other >= 1 && w.without == 0 && w.before == 0 && w.asphalt == 0);
        { // two streets that come in side by side, each with its own times: two posts, or heads that do not hang in each other
            std::vector<map::SplineInst> f;
            const auto d = dir / "derecha";
            write_road(d, two, {0}, {}, false);
            int id = 950;
            for (const float h : {10.f, 175.f, 208.f}) {
                map::SplineInst q{};
                const double w = h * 3.14159265358979 / 180;
                q.sli_path = d / (two.stem() + ".sli"), q.id = id++, q.heading_deg = h, q.length = 40.f;
                q.position = {static_cast<float>(26 * std::sin(w)), static_cast<float>(26 * std::cos(w)), 0.f, 0.f};
                f.push_back(q);
            }
            bool apart = true;
            for (const char* cc : {"AR", "GB", "DE"}) {
                editor::JunctionParams p{};
                p.quiet = true, p.crossings = true;
                p.signals.enabled = p.signals.poles = p.signals.by_axis = true, p.signals.turn_arrows = false;
                ask_signals(look(cc), p.signals);
                const auto y = editor::build_junction(f, d, p);
                const auto s = look_at(y);
                apart = apart && y.error.empty() && y.signals.dark == 0 && s.close == 0;
                const auto& P = y.signals.poles;
                for (std::size_t i = 0; i < P.size(); ++i)
                    for (std::size_t j = 0; j < i; ++j)
                        if (P[i].kind == 0 && P[j].kind == 0 && std::hypot(P[i].x - P[j].x, P[i].y - P[j].y) < 1.f) apart = apart && std::fabs(std::remainder(P[i].heading_deg - P[j].heading_deg, 360.f)) >= 45.f;
            }
            check("luces: dos calles que entran juntas, sin encimarse", apart);
        }
        editor::JunctionSignalParams plain;
        check("luces: sin pedirlo, todo como antes", !plain.place.real);
    }
    { // the objects and their scripts
        bool files = true, plays = true, counts = true;
        for (const char* cc : {"DE", "GB", "US", "AR", "CN", "JP"}) {
            const auto l = look(cc, cc[0] == 'U' ? 41.9 : 0, cc[0] == 'U' ? -87.6 : 0);
            const auto d = dir / cc;
            std::vector<SignalObject> all(5);
            for (int i = 0; i < 5; ++i) all[static_cast<std::size_t>(i)].kind = static_cast<SignalObject::Kind>(i);
            all[2].over = {2.5f, 5.5f};
            for (const auto& o : all) {
                files = files && write_signal_sco(d, l, o);
                const auto stem = signal_stem(l, o);
                std::ifstream f(d / (stem + ".sco"));
                const std::string s{std::istreambuf_iterator<char>(f), {}};
                files = files && s.find("[trafficlight]") != std::string::npos && s.find("[absheight]") != std::string::npos && s.find("[visible]\nRed\n1") != std::string::npos && fs::exists(d / "model" / (signal_lens(l, o) + "_verde.o3d"), ec);
                for (std::size_t at = s.find("[mesh]\n"); at != std::string::npos; at = s.find("[mesh]\n", at + 1)) files = files && fs::exists(d / "model" / s.substr(at + 7, s.find('\n', at + 7) - at - 7), ec);
            }
            files = files && fs::exists(d / "texture" / "f4_luces.dds", ec);
            for (const std::string prog : {std::string("luz_peaton"), std::string(l.count == 2 ? "luz_autos" : "luz_auto")}) {
                Play p(d, prog);
                const bool walk = prog == "luz_peaton";
                bool ok = p.ok;
                for (int turn = 0; turn < 3; ++turn) {
                    p.run(1, 6), ok = ok && p.get("Green") == 1 && p.get("Red") == 0;
                    p.run(18, 7);
                    if (turn == 2 && (l.count == 2 || (walk && l.count == 1))) { // 20 s of green, as the ones before: 1 left
                        const float n = p.get("Ones"), z = p.get("Tens");
                        counts = counts && z == -1 && n >= 1 && n <= 2;
                        if (!(z == -1 && n >= 1 && n <= 2)) std::printf("   cuenta %s %s: %g %g\n", cc, prog.c_str(), z, n);
                    }
                    p.run(1, 8);
                    p.run(3, 9), ok = ok && (walk ? p.get("Red") == 1 : p.get("Yellow") == 1 && p.get("Red") == 0) && p.get("Green") == 0;
                    p.run(26, 0), ok = ok && p.get("Red") == 1 && p.get("Green") == 0;
                    if (turn == 2 && l.count == 2 && !walk) counts = counts && p.get("Tens") == -1 && p.get("Ones") >= 1 && p.get("Ones") <= 2;
                    p.run(1, 0);
                }
                if (!ok) std::printf("   guion %s %s: rojo %g amarillo %g verde %g cargo %d\n", cc, prog.c_str(), p.get("Red"), p.get("Yellow"), p.get("Green"), p.ok);
                plays = plays && ok;
            }
        }
        check("luces: objetos completos, atados al cruce", files);
        check("luces: el guion sigue la fase", plays);
        check("luces: la cuenta termina con la luz", counts);
        const auto a = signal_mesh(look("US", 41.9, -87.6), {SignalObject::arm, false, false, {3.f, 6.f}, false}, SignalPart::body);
        float low = 99, far_ = 0;
        for (const auto& q : a.vertices)
            if (q.position[0] > 1.5f) low = (std::min)(low, q.position[2]), far_ = (std::max)(far_, q.position[0]);
        check("luces: el brazo deja pasar un micro de dos pisos y llega hasta su carril", low > 4.6f && far_ > 6.f && far_ < 7.f);
    }
    fs::remove_all(dir, ec);
}
