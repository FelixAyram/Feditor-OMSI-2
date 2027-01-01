// online_test: what playing together is made of (omsi/online/*.hpp), without network nor editor. A simulated network delays,
// disorders, loses, repeats and damages what the players tell each other. Prints each failure and a table of what can be
// expected; 0 = all well.   online_test [table.md]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <queue>
#include <random>
#include <string>
#include <vector>

#include "omsi/online/chat.hpp"
#include "omsi/online/lobby.hpp"
#include "omsi/online/play.hpp"
#include "omsi/online/shape.hpp"
#include "omsi/online/tail.hpp"
#include "omsi/online/smooth.hpp"
#include "omsi/online/wire.hpp"

using namespace omsi::online;

static int s_bad = 0, s_done = 0;
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL: %s %s\n", what, got.substr(0, 300).c_str());
}

// ---- texts, paths ----
static void texts() {
    const auto rel = [](std::string_view s) { return safe_rel(s, "Vehicles", {".bus", ".ovh"}); };
    is(rel("Vehicles/MAN_SD202/SD202.bus") == "Vehicles\\MAN_SD202\\SD202.bus", "ruta buena");
    is(rel("vehicles\\Ñandú\\a.BUS") == "vehicles\\Ñandú\\a.BUS", "ruta con letras de afuera del inglés");
    for (const char* p : {"", "C:\\x\\a.bus", "\\\\pc\\x\\a.bus", "/etc/a.bus", "Vehicles\\..\\..\\a.bus", "Vehicles\\.\\a.bus", "Vehicles\\a.exe", "Maps\\a.bus", "Vehicles\\con\\a.bus", "Vehicles\\a\\nul.bus",
                          "Vehicles\\a.bus:x.bus", "Vehicles\\\\a.bus", "Vehicles\\a \\b.bus", "a.bus", "Vehicles\\a\n.bus", "Vehicles\\\xff.bus", "Vehicles\\COM1.x.bus", "Vehicles\\\xE2\x80\xAE\\a.bus"})
        is(rel(p).empty(), "ruta mala aceptada", p);
    is(rel(std::string_view("Vehicles\\a\0.bus", 15)).empty(), "ruta con un cero");
    is(clean_text("  hola\x01\x1b[31m   che \r\n", 100) == "hola[31m che", "texto con códigos", clean_text("  hola\x01\x1b[31m   che \r\n", 100));
    is(clean_text("a\xE2\x80\xAE" "b\xE2\x80\x8B" "c", 100) == "abc", "texto que se da vuelta");
    is(clean_text("\xff\xfe", 9) == "??", "texto que no es UTF-8");
    is(clean_text("ñandú", 3) == "ñan", "corte por letras");
    is(clean_text("a\n\n\n\nb", 99, true) == "a\n\nb", "renglones");
    is(chat_text(std::string(5000, 'x')).size() == kChatLong, "largo del chat");
    is(chat_name("\x01\x02") == "?" && chat_short("ñandúes", 3) == "ñan\xE2\x80\xA6" && chat_short("ab", 2) == "ab", "nombres");
    is(safe_id("a1b2c3d4e5") && !safe_id("..\\..\\x12345") && !safe_id("abc") && !safe_id(std::string(65, 'a')), "identidad");
}

static void talk() {
    Often o;
    int n = 0;
    for (int i = 0; i < 100; ++i) n += o.may(10.0 + i * 0.01);
    is(n == 5, "ráfaga del chat", std::to_string(n));
    is(o.wait(11.0) > 0.5 && o.may(12.6), "vuelve a poder");
    n = 0;
    for (int i = 0; i < 600; ++i) n += o.may(20.0 + i * 0.1);
    is(n > 38 && n < 48, "uno cada 1,5 s", std::to_string(n));
    Hush h, g;
    h.set("abcdef12345", true), h.set("../../..", true);
    g.read(h.write() + "\r\n../x\n");
    is(g.has("abcdef12345") && !g.has("../x") && !g.has("../../.."), "silenciados");
    Balloons b;
    is(!b.now(1), "sin globo");
    b.said("a", "Ana", "hola", 1), b.said("a", "Ana", "¿venís?", 1.1), b.said("b", "Beto", "dale", 1.2);
    is(b.now(1.3) && b.now(1.3)->name == "Ana" && b.now(1.3)->more == 1, "globo junto");
    is(b.now(9) && b.now(9)->name == "Beto", "el siguiente");
    b.gone("b");
    is(!b.now(9.1), "se fue al abrirlo");
    for (int i = 0; i < 100; ++i) b.said(std::to_string(i), "x", "y", 20);
    int shown = 0;
    for (double t = 20; t < 200; t += 0.5) shown += b.now(t) != nullptr;
    is(shown < 80, "no se juntan globos sin fin");
}

static void codes() {
    // (192.168.0.10:47123, secret 1: made as coop_session does)
    const auto enc = [](std::vector<std::uint8_t> d) {
        static constexpr char k[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
        std::string s;
        std::uint32_t b = 0;
        int n = 0;
        for (const auto v : d) {
            b = b << 8 | v, n += 8;
            while (n >= 5) s += k[b >> (n - 5) & 31], n -= 5;
        }
        if (n) s += k[b << (5 - n) & 31];
        return s;
    };
    const auto raw = enc({192, 168, 0, 10, 47123 >> 8, 47123 & 255, 1, 2, 3, 4});
    const std::string code = "F4-" + raw.substr(0, 4) + "-" + raw.substr(4, 4) + "-" + raw.substr(8, 4) + "-" + raw.substr(12);
    auto c = read_code(code);
    is(c.is == Code::Is::direct && c.host == "192.168.0.10" && c.port == 47123 && c.secret == 0x04030201 && c.nearby && c.text == code, "código", c.text + " " + c.host);
    std::string lower = code;
    for (char& k : lower) k = static_cast<char>(std::tolower(k));
    is(read_code("¡Jugá conmigo!\n  \"" + lower + "\" ¡dale!").text == code, "código pegado con la frase");
    is(read_code(code.substr(0, 12)).is == Code::Is::half && read_code("").is == Code::Is::empty && read_code("hola").is == Code::Is::bad, "a medio escribir");
    const auto t = read_code("F4T~Blue-Cat-Runs-Far~" + enc({1, 2, 3, 4}));
    is(t.is == Code::Is::tunnel && t.host == "blue-cat-runs-far" && t.secret == 0x04030201, "código de túnel", t.host);
    for (const char* s : {"F4T~evil.com/x~0102030", "F4T~a@b~0102030", "F4T~~0102030", "F4T~-a~0102030"}) is(read_code(s).is != Code::Is::tunnel, "túnel malo", s);
    is(read_code("F4-" + enc({0, 1, 2, 3, 4, 5, 6, 7, 8, 9})).is == Code::Is::bad && read_code("F4-" + enc({239, 1, 2, 3, 4, 5, 6, 7, 8, 9})).is == Code::Is::bad, "dirección que no es de nadie");
    is(hide_address("81.44.3.2") == "81.44.x.x" && !near_address("81.44.3.2") && near_address("10.1.1.1") && near_address("100.64.0.1") && !near_address("100.128.0.1"), "direcciones");

    const auto f = std::filesystem::temp_directory_path() / "feditor_online_test_recents.tsv";
    Recents r;
    r.add({code, "Ana\tx", "Berlin\nSpandau", 5, false}), r.add({"zzz", "no", "no", 6, false});
    for (int i = 0; i < 20; ++i) r.add({"F4T~sala-" + std::string(1, static_cast<char>('a' + i)) + "~" + enc({1, 2, 3, 4}), "N" + std::to_string(i), "M", i, false});
    is(r.all().size() == 12 && r.all()[0].name == "N19", "recientes");
    r.add({code, "Ana", "Berlin", 7, true});
    is(r.save(f), "guardar recientes");
    Recents q;
    q.load(f);
    is(q.all().size() == 12 && q.all()[0].code == code && q.all()[0].mine && q.all()[0].when == 7 && q.all()[1].name == "N19", "recientes leídas");
    std::ofstream(f, std::ios::binary) << "basura\n\t\t\t\t\t\t\nF4-x\t1\t0\ta\tb\n";
    q.load(f);
    is(q.all().empty(), "recientes rotas");
    std::filesystem::remove(f);

    Again a;
    a.lost(100);
    std::string when;
    int tries = 0;
    for (double x = 100; x < 400 && a.on(); x += 0.1)
        if (a.due(x)) ++tries, a.failed(x + 0.05);
    is(tries >= 12 && tries <= 18 && !a.on(), "reintentos", std::to_string(tries));
    a.lost(0);
    is(!a.due(0.5) && a.due(1.1) && !a.due(1.2), "un intento por vez");
    Gate g;
    for (int i = 0; i < 8; ++i) is(!g.shut("1.2.3.4", i), "todavía no"), g.wrong("1.2.3.4", i);
    is(g.shut("1.2.3.4", 9) && !g.shut("1.2.3.5", 9) && !g.shut("1.2.3.4", 70), "el que prueba números");
    is(trouble_of_reject("full") == Trouble::full && trouble_of_reject("la sala esta llena") == Trouble::full && trouble_of_reject("??") == Trouble::refused, "motivos");
}

// ---- messages ----
static std::vector<std::string> samples() {
    State s;
    s.user = 3, s.seq = 77, s.at = 123456, s.gx = -4, s.gy = 9, s.x = 12.5f, s.y = 299.f, s.z = 33.f, s.heading = -170.f, s.vx = 13.f, s.turn = -12.f, s.steer = 0.4f, s.flags = State::driving | State::lights, s.card = 2;
    Card c;
    c.user = 2, c.number = 5, c.file = "Vehicles\\MAN\\a.bus", c.name = "MAN SD202", c.paint = "BVG", c.print = 0x1234567890abcdefull;
    for (std::size_t i = 0; i < kParts; ++i) c.parts.push_back({0.1f * static_cast<float>(i), -1, 2, 1, 2, 0.5f, 90});
    World w;
    w.hour = 17.25f, w.weather = 3, w.traffic = true, w.at = 999;
    Cars k;
    for (std::uint16_t i = 0; i < kCarsAMessage; ++i) k.cars.push_back({i, 2, -1, 1, 20.f * i, 30.f, 5.f, 90.f, 12.f, 1});
    CarNames n;
    n.names = 1, n.files = {"Vehicles\\Auto\\a.sco", "..\\x.sco"};
    Health h;
    h.user = 1, h.ping = 90, h.loss = 2;
    Writer hello;
    hello.u8(1), hello.u8(1), hello.u16(0);
    return {hello.b, write(s), write(c), write(w), write(k), write(n), write(Ping{5, 0}, false), write(Ping{5, 6}, true), write(h)};
}
static bool reads(std::string_view b) {
    return read_state(b) || read_card(b) || read_world(b) || read_cars(b) || read_names(b) || read_ping(b, false) || read_ping(b, true) || read_health(b);
}
static void messages() {
    const auto all = samples();
    const auto s = read_state(all[1]);
    is(s && s->user == 3 && s->seq == 77 && s->gx == -4 && std::fabs(s->heading + 170) < 0.01 && std::fabs(s->vx - 13) < 0.01 && s->flags == 17, "movimiento ida y vuelta");
    const auto c = read_card(all[2]);
    is(c && c->parts.size() == kParts && c->name == "MAN SD202" && c->print == 0x1234567890abcdefull, "ficha ida y vuelta");
    const auto k = read_cars(all[4]);
    is(k && k->cars.size() == kCarsAMessage && std::fabs(k->cars[5].x - 100) < 0.03 && k->cars[5].dx == -1, "autos ida y vuelta");
    is(all[4].size() <= kDatagram && all[1].size() < 80 && all[2].size() < 1000, "tamaños", std::to_string(all[1].size()) + " " + std::to_string(all[2].size()) + " " + std::to_string(all[4].size()));
    const auto n = read_names(all[5]);
    is(n && n->files.size() == 2 && n->files[1].empty(), "nombres: el malo queda vacío");
    // each one cut anywhere, or with something after it: nothing
    for (std::size_t m = 1; m < all.size(); ++m) {
        is(reads(all[m]), "se lee entero", std::to_string(m));
        for (std::size_t i = 0; i < all[m].size(); ++i) is(!reads(std::string_view(all[m]).substr(0, i)), "cortado aceptado", std::to_string(m) + "@" + std::to_string(i));
        is(!reads(all[m] + "x"), "con sobrante aceptado");
    }
    // not numbers
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e30f}) {
        auto b = all[1];
        std::memcpy(&b[22], &bad, 4); // (x)
        is(!read_state(b), "número imposible aceptado");
        b = all[3];
        std::memcpy(&b[5], &bad, 4); // (hour)
        is(!read_world(b), "hora imposible aceptada");
    }
    State wild;
    wild.x = std::numeric_limits<float>::quiet_NaN(), wild.heading = std::numeric_limits<float>::infinity(), wild.vx = 1e20f;
    is(read_state(write(wild)).has_value(), "lo propio roto sale sano");
    // UDP
    std::uint64_t key = 0;
    std::string_view in;
    is(unseal(seal(42, all[1]), key, in) && key == 42 && in == all[1], "sobre");
    is(!unseal("FOP1", key, in) && !unseal(seal(0, all[1]), key, in) && !unseal(seal(1, std::string(3000, 'a')), key, in), "sobre malo");
}

static void damage() { // whatever comes: nothing breaks, and what is taken is within its limits
    std::mt19937 r(7);
    const auto all = samples();
    Play host, guest;
    host.start(true, 0, 0), host.joined(1, 0), guest.start(false, 1, 0);
    long taken = 0;
    for (int i = 0; i < 400000; ++i) {
        std::string b = all[r() % all.size()];
        switch (r() % 4) {
        case 0: b.resize(r() % 200); for (char& c : b) c = static_cast<char>(r()); if (!b.empty()) b[0] = static_cast<char>(r() % 11); break;
        case 1: for (unsigned k = 1 + r() % 6; k--;) b[r() % b.size()] = static_cast<char>(r()); break;
        case 2: b.resize(r() % (b.size() + 1)); break;
        default: b.insert(r() % b.size(), std::string(r() % 40, static_cast<char>(r()))); break;
        }
        const double now = i * 0.001;
        taken += host.receive(static_cast<int>(r() % 3), b, now);
        taken += guest.receive(static_cast<int>(r() % 2), b, now);
        if (const auto c = read_card(b)) {
            is(c->parts.size() <= kParts && c->name.size() <= 240 && (c->file.empty() || c->file.find("..\\") == std::string::npos), "ficha fuera de límite");
            for (const auto& p : c->parts) is(p.hx > 0 && p.hx <= 30 && std::isfinite(p.x), "caja fuera de límite");
        }
        if (i % 100 == 0) {
            (void)host.take(), (void)guest.take(), host.tick(now), guest.tick(now);
            Moment m;
            for (auto* p : {&host, &guest})
                for (auto& [id, q] : p->players())
                    if (q.track.show(p->room_time(now), m) != Track::How::none) is(std::isfinite(m.x + m.y + m.z + m.heading), "posición no finita");
        }
    }
    is(host.players().size() <= kPlayers && guest.players().size() <= kPlayers && guest.cars().size() <= 1000, "no crece sin fin");
    std::printf("Mensajes dañados: 800000 entregados, %ld aceptados dentro de sus límites, ninguna caída.\n", taken);
}

// ---- the simulated network ----
struct Net {
    double ping = 0.1, shake = 0.0, loss = 0.0, twice = 0.0; // there and back; each way: + up to shake (as a bell that leans late)
    std::mt19937 r{1};
    double chance() { return std::uniform_real_distribution<double>(0, 1)(r); }
    double way() { return ping * 0.5 + shake * std::min(4.0, -std::log(1.0 - chance() * 0.999)) * 0.5; }
};
struct Road { // what a bus does in a city: starts, turns, brakes, waits
    double x = 30000, y = -12000, h = 20, v = 0, w = 0;
    void go(double t, double dt) {
        const double c = std::fmod(t, 40.0);
        const double want = c < 3 ? 0 : c < 14 ? 13.9 : c < 20 ? 6 : c < 32 ? 12 : 0;
        v += std::clamp(want - v, -2.2 * dt, 1.2 * dt);
        const double turn = (c > 14.5 && c < 20 ? 16.0 : c > 24 && c < 28 ? -9.0 : 1.5 * std::sin(t * 0.7)) * std::min(1.0, v / 4);
        w += std::clamp(turn - w, -30 * dt, 30 * dt);
        h += w * dt;
        x += std::sin(h * 0.0174532925) * v * dt, y += std::cos(h * 0.0174532925) * v * dt;
    }
};
struct Result {
    double err95 = 0, err99 = 0, worst = 0, behind = 0, late = 0, carried = 0, stood = 0;
    int jumps = 0;
    double ping = 0, lost = 0;
};
// tcp: as 1.48's single connection would: what is lost is sent again after a while, and what came after it waits for it
static Result drive(Net n, bool tcp, double secs, bool relayed) {
    struct Mail {
        double at;
        long order;
        int to, from;
        std::string data;
        bool operator<(const Mail& o) const { return at != o.at ? at > o.at : order > o.order; }
    };
    std::priority_queue<Mail> mail;
    long order = 0;
    Play host, g1, g2;
    Play* who[3] = {&host, &g1, &g2};
    const double clock[3] = {1000.0, 52.7, 98000.3}; // each computer's own
    host.start(true, 0, clock[0]);
    for (int i = 1; i < 3; ++i) who[i]->start(false, i, clock[i]), host.joined(i, clock[0]);
    double line[3][3] = {};
    Road road;
    std::vector<Road> was;
    Result o;
    std::vector<double> errs;
    const int from = relayed ? 1 : 0, to = 2;
    const double dt = 1.0 / 60;
    const int sub = 4;
    bool any = false;
    Moment before;
    double behind = 0, late = 0;
    long frames = 0, going = 0, carried = 0, stood = 0;
    for (double t = 0; t < secs; t += dt) {
        for (int k = 0; k < sub; ++k) road.go(t + k * dt / sub, dt / sub);
        was.push_back(road);
        State s;
        s.gx = static_cast<int>(std::floor(road.x / 300)), s.gy = static_cast<int>(std::floor(road.y / 300));
        s.x = static_cast<float>(road.x - s.gx * 300.0), s.y = static_cast<float>(road.y - s.gy * 300.0);
        s.heading = static_cast<float>(road.h), s.turn = static_cast<float>(road.w), s.flags = State::driving;
        s.vx = static_cast<float>(std::sin(road.h * 0.0174532925) * road.v), s.vy = static_cast<float>(std::cos(road.h * 0.0174532925) * road.v);
        while (!mail.empty() && mail.top().at <= t) {
            const auto m = mail.top();
            mail.pop();
            who[m.to]->receive(m.from, m.data, clock[m.to] + t);
        }
        who[from]->mine(s, clock[from] + t);
        for (int i = 0; i < 3; ++i) {
            who[i]->tick(clock[i] + t);
            for (auto& q : who[i]->take()) {
                double at = t + n.way();
                const bool lost = n.chance() < n.loss;
                if (tcp || q.sure) { // (sent again: at once when others that came after tell of it, or when it gives up waiting)
                    if (lost) at += std::min(std::max(0.2, n.ping + 4 * n.shake), n.ping + 3 * 0.05), at += n.chance() < n.loss ? std::max(0.2, 2 * n.ping) : 0;
                    if (tcp) at = std::max(at, line[i][q.to]), line[i][q.to] = at;
                } else if (lost) continue;
                mail.push({at, order++, q.to, i, q.data});
                if (!q.sure && n.chance() < n.twice) mail.push({at + 0.03, order++, q.to, i, q.data});
            }
        }
        // what the other sees
        auto& ps = who[to]->players();
        const auto it = ps.find(from);
        if (it == ps.end()) continue;
        Moment m;
        const double room = who[to]->room_time(clock[to] + t);
        const auto how = it->second.track.show(room, m);
        if (how == Track::How::none) { any = false; continue; }
        if (t > 12) {
            // against where it really was at the moment that is being shown
            const double when = m.at - clock[0], f = std::clamp(when / dt, 0.0, static_cast<double>(was.size()) - 1.001);
            const auto i = static_cast<std::size_t>(f);
            const double k = f - static_cast<double>(i);
            const double e = std::hypot(was[i].x + (was[i + 1].x - was[i].x) * k - m.x, was[i].y + (was[i + 1].y - was[i].y) * k - m.y);
            errs.push_back(e);
            behind += std::hypot(road.x - m.x, road.y - m.y), late += it->second.track.late();
            ++frames;
            if (road.v > 0.3) ++going, carried += how == Track::How::ahead, stood += how == Track::How::held; // (standing, there is little to tell)
            if (any) { // a jump: more than twice what its speed explains, and to be seen
                const double step = std::hypot(m.x - before.x, m.y - before.y);
                o.jumps += step > 0.10 + 2.0 * std::max(road.v, 3.0) * dt;
            }
        }
        before = m, any = true;
    }
    is(!errs.empty(), "no llegó nada");
    if (errs.empty()) return o;
    std::sort(errs.begin(), errs.end());
    o.err95 = errs[errs.size() * 95 / 100], o.err99 = errs[errs.size() * 99 / 100], o.worst = errs.back();
    o.behind = behind / static_cast<double>(frames), o.late = late / static_cast<double>(frames);
    o.carried = 100.0 * static_cast<double>(carried) / static_cast<double>(going), o.stood = 100.0 * static_cast<double>(stood) / static_cast<double>(going);
    o.ping = who[to]->ping(), o.lost = who[to]->players()[from].track.loss();
    return o;
}

static void table(const char* file) {
    std::string md = "| Ping | Pérdida | Camino | Se ve atrasado | A 50 km/h, atrás | Error 95 % | Error 99 % | Error máximo | Estimado, en marcha | Frenado sin noticias, en marcha | Saltos en 5 min |\n|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|\n";
    for (const double ping : {0.05, 0.10, 0.20})
        for (const double loss : {0.0, 0.01, 0.03, 0.05})
            for (const bool tcp : {false, true}) {
                Net n;
                n.ping = ping, n.shake = ping * 0.15, n.loss = loss, n.twice = tcp ? 0 : 0.01, n.r.seed(static_cast<unsigned>(ping * 1000 + loss * 100));
                const auto o = drive(n, tcp, 312, false);
                char b[300];
                std::snprintf(b, sizeof b, "| %.0f ms | %.0f %% | %s | %.0f ms | %.1f m | %.2f m | %.2f m | %.2f m | %.1f %% | %.1f %% | %d |\n", ping * 1000, loss * 100, tcp ? "una sola conexión (TCP)" : "directo (UDP)", o.late * 1000, o.late * 13.9, o.err95, o.err99, o.worst, o.carried, o.stood, o.jumps);
                md += b;
                if (!tcp) {
                    is(o.err95 < 0.15 && o.worst < 2.5 && o.jumps == 0, "movimiento", b);
                    is(o.late < ping * 0.5 + 0.25, "demora", b);
                    is(std::fabs(o.ping - ping) < ping * 0.5 + 0.02, "ping", std::to_string(o.ping));
                }
            }
    std::printf("\nUn colectivo de ciudad (hasta 50 km/h, frenadas y vueltas), 5 minutos, 20 avisos por segundo:\n%s\n", md.c_str());
    Net n;
    n.ping = 0.1, n.shake = 0.015, n.loss = 0.03;
    const auto o = drive(n, false, 120, true);
    std::printf("De invitado a invitado, pasando por el anfitrión (100 ms cada uno, 3 %%): atraso %.0f ms, error 95 %% %.2f m, saltos %d, pérdida medida %.0f %%\n", o.late * 1000, o.err95, o.jumps, o.lost * 100);
    is(o.err95 < 0.25 && o.jumps == 0, "entre invitados");
    n.shake = 0.12, n.loss = 0.1, n.twice = 0.1; // a very bad line: disorder
    const auto w = drive(n, false, 120, false);
    std::printf("Línea muy mala (100 ms que varían hasta 350, 10 %% de pérdida, repetidos y desordenados): atraso %.0f ms, error 95 %% %.2f m, máximo %.2f m, saltos %d\n\n", w.late * 1000, w.err95, w.worst, w.jumps);
    is(w.err95 < 1.0 && w.jumps <= 3, "línea muy mala");
    if (file) std::ofstream(file, std::ios::binary) << md;
}

static void clocks() {
    RoomClock c;
    std::mt19937 r(3);
    std::uniform_real_distribution<double> u(0, 1);
    double last = -1e9;
    bool back = false;
    double worst = 0;
    for (double t = 0; t < 120; t += 0.02) {
        const double there = t * 1.00005 + 5000; // (its clock is a little quicker)
        if (std::fmod(t, 1.0) < 0.02) {
            const double a = 0.05 + u(r) * u(r) * 0.1, b = 0.05 + u(r) * u(r) * 0.1;
            c.answered(t - a - b, (t - b) * 1.00005 + 5000, t);
        }
        const double n = c.at(t);
        back |= n < last, last = n;
        if (t > 10) worst = std::max(worst, std::fabs(n - there));
    }
    is(!back, "el reloj va para atrás");
    is(worst < 0.025, "reloj común", std::to_string(worst));
    c.answered(-10, 5, 0), c.answered(0, std::nan(""), 0.1);
    is(std::isfinite(c.at(121)), "reloj con basura");
}

static void rules() { // who may say what
    Play h, g, e;
    h.start(true, 0, 10), g.start(false, 1, 20), e.start(false, 2, 30);
    Play* p[3] = {&h, &g, &e};
    const double c[3] = {10, 20, 30};
    h.joined(1, 10), h.joined(2, 10);
    double t = 0;
    const auto pass = [&] {
        for (int k = 0; k < 6; ++k, t += 0.05)
            for (int i = 0; i < 3; ++i) {
                p[i]->tick(c[i] + t);
                for (auto& o : p[i]->take()) p[o.to]->receive(i, o.data, c[o.to] + t);
            }
    };
    pass();
    Card k;
    k.file = "Vehicles\\A\\a.bus", k.name = "A", k.user = 2;
    g.my_card(k);
    pass();
    is(h.players()[1].has_card && e.players()[1].has_card && e.players()[1].card.name == "A", "la ficha llega a todos");
    k.user = 2, k.name = "otro";
    h.receive(1, write(k), c[0] + t);
    pass();
    is(e.players()[1].card.name == "otro" && !g.players().count(2), "nadie habla por otro");
    World w;
    w.hour = 3;
    is(!h.receive(1, write(w), c[0] + t) && !h.world(), "un invitado no manda la hora");
    w.hour = 23.99f, w.speed = 60, h.set_world(w, c[0] + t);
    pass();
    is(g.world() && std::fabs(g.hour_now(c[1] + t) - h.hour_now(c[0] + t)) < 0.02, "la misma hora", std::to_string(g.hour_now(c[1] + t)));
    is(g.hour_now(c[1] + t + 60) < 2, "pasa la medianoche");
    h.set_names({"Vehicles\\x\\a.sco"});
    pass();
    h.set_cars(1, 5, 5, {{7, 0, 0, 0, 10, 10, 0, 0, 10, 0}, {8, 3, 0, 0, 10, 10, 0, 0, 10, 0}}, c[0] + t);
    pass();
    is(g.cars().size() == 1 && g.cars().begin()->first == 7 && e.cars().empty(), "autos sólo para el que están cerca");
    is(!g.receive(2, write(w), 0) && g.dropped > 0, "un invitado sólo escucha al anfitrión");
    int cards = 0;
    for (int i = 0; i < 1000; ++i) cards += h.receive(1, write(k), c[0] + t);
    is(cards <= 21, "no se puede inundar", std::to_string(cards));
    State s;
    s.at = 0;
    is(!h.receive(1, write(s), 5000), "un movimiento de otra hora");
    h.left(1);
    is(!h.receive(1, write(k), c[0] + t), "el que se fue no habla");
}

static void queues() {
    OutQueue q;
    q += std::string(100, 'A');
    q += std::string(100, 'B');
    is(q.front().size() == 100, "cola");
    q.sent(30);
    q.quick(1, "x1"), q.quick(1, "x2"), q.quick(2, "y");
    is(q.size() == 173, "cuánto espera", std::to_string(q.size()));
    std::string got;
    while (!q.empty()) {
        const auto f = q.front();
        const auto n = std::min<std::size_t>(7, f.size());
        got += f.substr(0, n), q.sent(n);
    }
    is(got == std::string(70, 'A') + "x2y" + std::string(100, 'B') && q.size() == 0, "orden de la cola", got);
    // a 20 MB file on a line of 1 MB/s, and a movement each 50 ms: how late they leave
    for (const bool quick : {false, true}) {
        OutQueue l;
        for (int i = 0; i < 640; ++i) l += std::string(32768, 'f');
        double worst = 0, t = 0, next = 0;
        std::vector<double> waiting;
        std::size_t left = 0;
        for (int i = 0; i < 2000; ++i, t += 0.01) {
            if (t >= next) next += 0.05, waiting.push_back(t), quick ? l.quick(0, "m" + std::to_string(waiting.size() - 1)) : void(l += "m" + std::to_string(waiting.size() - 1));
            left = 10486;
            while (left && !l.empty()) {
                const auto f = l.front();
                const auto n = std::min(left, f.size());
                if (f[0] == 'm' && n == f.size()) worst = std::max(worst, t - waiting[static_cast<std::size_t>(std::stoi(std::string(f.substr(1))))]);
                l.sent(n), left -= n;
            }
        }
        if (!quick) is(worst > 5 || worst == 0, "la cola de antes");
        else is(worst < 0.05, "un archivo grande no demora el movimiento", std::to_string(worst));
        if (quick) std::printf("Con un archivo de 20 MB saliendo a 1 MB/s, un movimiento espera como mucho %.0f ms.\n", worst * 1000);
    }
}

static void shapes() {
    // a bus of 12 m: two sides, front, back, roof, in thin slabs
    std::vector<Part> v;
    for (int i = 0; i < 40; ++i)
        for (const float s : {-1.25f, 1.25f}) v.push_back({s, -5.85f + 0.3f * static_cast<float>(i), 1.7f, 0.02f, 0.15f, 1.3f, 0});
    v.push_back({0, 6, 1.7f, 1.25f, 0.02f, 1.3f, 0}), v.push_back({0, -6, 1.7f, 1.25f, 0.02f, 1.3f, 0}), v.push_back({0, 0, 3.0f, 1.25f, 6, 0.02f, 0});
    const auto s = shape_of(v);
    is(!s.empty() && s.size() <= kParts, "forma", std::to_string(s.size()));
    float lo = 99, hi = -99, top = 0, side = 0;
    for (const auto& p : s) lo = std::min(lo, p.y - p.hy), hi = std::max(hi, p.y + p.hy), top = std::max(top, p.z + p.hz), side = std::max(side, std::fabs(p.x) + p.hx);
    is(std::fabs(lo + 6) < 0.4 && std::fabs(hi - 6) < 0.4 && std::fabs(top - 3) < 0.3 && std::fabs(side - 1.25) < 0.3, "medidas de la forma", std::to_string(lo) + " " + std::to_string(hi) + " " + std::to_string(top) + " " + std::to_string(side));
    Part bad;
    bad.x = std::numeric_limits<float>::quiet_NaN();
    (void)shape_of({bad}), (void)shape_of({});
    Card c;
    c.file = "Vehicles\\A\\a.bus", c.parts = s, c.print = 5;
    is(read_card(write(c)).has_value() && write(c).size() < 1000, "la ficha es liviana", std::to_string(write(c).size()));
    is(match(c, true, 5) == Match::same && match(c, true, 6) == Match::other && match(c, false, 0) == Match::missing && match(Card{}, true, 0) != Match::same, "comparación");
    is(read_card(write(Card{})).has_value(), "ficha de quien no tiene vehículo");
    is(print_of("a") == 0xaf63dc4c8601ec8cull, "huella");
}

static void tails() {
    const auto dir = std::filesystem::temp_directory_path() / "feditor_online_tail";
    std::filesystem::create_directories(dir);
    { std::ofstream f(dir / "a.bus"); f << "[friendlyname]\r\nx\r\n\r\n[coupling_back]\r\n0\r\n-3.5\r\n0.6\r\n\r\n[couple_back]\r\nb.bus\r\nfalse\r\n"; }
    { std::ofstream f(dir / "b.bus"); f << "[coupling_front]\r\n0\r\n4\r\n0.6\r\n"; }
    { std::ofstream f(dir / "c.bus"); f << "[couple_back]\r\n..\\..\\x.bus\r\nfalse\r\n"; }
    const auto v = coupled_behind(dir / "a.bus");
    is(v.size() == 1 && !v[0].reversed && v[0].lead_y == -3.5 && v[0].own_y == 4.0, "lo enganchado");
    is(coupled_behind(dir / "c.bus").empty() && coupled_behind(dir / "none.bus").empty(), "lo enganchado");
    std::filesystem::remove_all(dir);
    if (v.empty()) return;
    Tail t;
    Stand a, s = t.follow(v[0], a, 6.0);
    is(std::fabs(s.y + 7.5) < 1e-9 && std::fabs(s.x) < 1e-9 && std::fabs(s.heading) < 1e-9, "lo enganchado");
    // a circle of 12 m: it ends up bent to the inside, always the same, and its hitch never comes off
    double most = 0, off = 0;
    for (int i = 0; i < 4000; ++i) {
        const double h = i * 0.05 / 12.0;
        a.heading = h * 57.29577951308232, a.x = 12.0 * (1 - std::cos(h)), a.y = 12.0 * std::sin(h);
        s = t.follow(v[0], a, 6.0);
        const double r = s.heading / 57.29577951308232;
        off = (std::max)(off, std::hypot(s.x + std::sin(r) * 4.0 - (a.x - std::sin(h) * 3.5), s.y + std::cos(r) * 4.0 - (a.y - std::cos(h) * 3.5)));
        most = (std::max)(most, std::fabs(std::remainder(s.heading - a.heading, 360.0)));
    }
    is(off < 1e-6 && most > 20.0 && most < Tail::kMost, "lo enganchado");
    for (int i = 0; i < 2000; ++i) a.y -= 0.05, s = t.follow(v[0], a, 6.0), most = std::fabs(std::remainder(s.heading - a.heading, 360.0)), is(most <= Tail::kMost + 1e-6 && std::isfinite(s.x), "lo enganchado"); // backwards
    a.x += 500.0, s = t.follow(v[0], a, 6.0);
    is(std::fabs(std::remainder(s.heading - a.heading, 360.0)) < 1e-6, "lo enganchado");
}

int main(int n, char** a) {
    texts(), talk(), codes(), messages(), clocks(), rules(), queues(), shapes(), tails(), damage(), table(n > 1 && *a[1] ? a[1] : nullptr);
    std::printf("%d comprobaciones, %d mal\n", s_done, s_bad);
    return s_bad != 0;
}
