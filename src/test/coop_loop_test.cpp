// coop_loop_test: the room itself (src/net/coop_session.cpp) between four programs of this computer: a host, a guest whose
// movements go by UDP, one behind a way that cuts and lets no UDP through, and somebody who sends rubbish. Linux, with
// src/test/posix in the place of Windows (see src/test/linux_tests.sh). 0 = all well.
#include <sys/wait.h>
#include <poll.h>
#include <signal.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <thread>

#include <winsock2.h>
#include "omsi/coop_session.hpp"
#include "omsi/coop_tunnel.hpp"
#include "omsi/fs_cow.hpp"
#include "omsi/logger.hpp"
#include "omsi/map_packager.hpp"
#include "omsi/vfs_overlay.hpp"

namespace fs = std::filesystem;
using namespace omsi;
using coop::Session;

// ---- what the room uses of the editor ----
namespace omsi::log { void info(std::string_view m) { if (std::getenv("VERBOSE")) std::fprintf(stderr, "[%d] %.*s\n", getpid(), static_cast<int>(m.size()), m.data()); } }
namespace omsi::fsutil {
bool link_or_copy(const fs::path& a, const fs::path& b) { std::error_code ec; fs::create_directories(b.parent_path(), ec); return fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec); }
void break_link(const fs::path&) {}
}
static std::map<std::string, std::string> s_ram;
static bool s_vfs = false;
namespace omsi::vfs {
bool active() { return s_vfs; }
void begin(const fs::path&) { s_vfs = true; }
void activate_assets() { s_vfs = true; }
void put(const fs::path& p, std::string b) { s_ram[p.string()] = std::move(b); }
void hide(const fs::path&) {}
void protect_disk_files() {}
void end() { s_vfs = false, s_ram.clear(); }
std::shared_ptr<const std::string> get(const fs::path& p) { const auto i = s_ram.find(p.string()); return i == s_ram.end() ? nullptr : std::make_shared<std::string>(i->second); }
}
namespace omsi::pack { std::vector<fs::path> asset_closure(const fs::path&, const fs::path& f) { return {f}; } }
namespace omsi::coop {
struct HostTunnel::Impl {}; struct ClientBridge::Impl {};
HostTunnel::HostTunnel() = default; HostTunnel::~HostTunnel() = default;
bool HostTunnel::start(std::uint16_t, std::uint16_t) { return false; } void HostTunnel::stop() {}
std::string HostTunnel::url() { return {}; } std::string HostTunnel::status() { return {}; }
ClientBridge::ClientBridge() = default; ClientBridge::~ClientBridge() = default;
std::uint16_t ClientBridge::start(const std::string&, std::string& e) { e = "no"; return 0; } void ClientBridge::stop() {}
}

static int s_bad = 0, s_done = 0;
static const char* s_who = "";
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL (%s): %s %s\n", s_who, what, got.c_str()), std::fflush(stdout);
}
static double now() { return Session::clock(); }
static void each_frame(const std::function<void()>& f = {}) { Session::get().update(); if (f) f(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
static bool until(const std::function<bool()>& ok, double most, const std::function<void()>& f = {}) {
    for (const double end = now() + most; now() < end;) { each_frame(f); if (ok()) return true; }
    return false;
}
static fs::path s_dir;
static void say(const std::string& f, const std::string& t) { std::ofstream(s_dir / (f + ".tmp")) << t; fs::rename(s_dir / (f + ".tmp"), s_dir / f); }
static bool said(const std::string& f) { return fs::exists(s_dir / f); }
static std::string heard(const std::string& f) { std::ifstream i(s_dir / f); std::string s; std::getline(i, s); return s; }

static online::State moving(double t) { // round a circle of 50 m at 10 m/s
    online::State s;
    const double a = t * 0.2;
    s.x = static_cast<float>(150 + 50 * std::cos(a)), s.y = static_cast<float>(150 + 50 * std::sin(a));
    s.vx = static_cast<float>(-10 * std::sin(a)), s.vy = static_cast<float>(10 * std::cos(a));
    s.heading = static_cast<float>(std::atan2(s.vx, s.vy) * 57.29578), s.turn = static_cast<float>(-0.2 * 57.29578);
    s.flags = online::State::driving;
    return s;
}
static online::Card card(const char* n) {
    online::Card c;
    c.file = "Vehicles\\X\\x.bus", c.name = n, c.print = 7, c.parts = {{0, 0, 1.5f, 1.2f, 6, 1.5f, 0}};
    return c;
}
// how well the other one is seen: on the circle, going on
struct Seen {
    double worst = 0, step = 0, x = 0, y = 0;
    int n = 0;
    void look(int id) {
        auto& p = Session::get().play();
        const auto it = p.players().find(id);
        online::Moment m;
        if (it == p.players().end() || it->second.track.show(p.room_time(now()), m) == online::Track::How::none) return;
        if (++n > 100) worst = std::max(worst, std::fabs(std::hypot(m.x - 150, m.y - 150) - 50)), step = std::max(step, std::hypot(m.x - x, m.y - y));
        x = m.x, y = m.y;
    }
};

static int host() {
    s_who = "anfitrión";
    auto& s = Session::get();
    s.profile().name = "Ana\x1b[1m";
    std::string err;
    is(s.host(s_dir / "omsi_h", s_dir / "omsi_h/maps/Ciudad", 47199, err), "crear la sala", err);
    say("code", s.invite_code("127.0.0.1"));
    s.play().my_card(card("Bus de Ana"));
    online::World w;
    w.hour = 7.5f, w.weather = 2, w.traffic = false;
    s.send_op(coop::OpKind::ObjUpsert, 5, "objeto cinco");
    Seen b;
    double t0 = now();
    bool kicked = false, sent = false;
    std::string all;
    int ops = 0;
    const auto frame = [&] {
        s.play().mine(moving(now() - t0), now());
        s.play().set_world(w, now());
        ops += static_cast<int>(s.take_ops().size());
        for (const auto& u : s.users()) if (u.name == "Beto") b.look(u.id);
        for (const auto& n : s.take_news()) all += n.name + ":" + n.text + ";";
    };
    is(until([&] { return said("b_in") && said("c_in"); }, 40, frame), "entraron los dos");
    for (const auto& u : s.users()) if (u.name == "Beto") is(s.play().players()[u.id].card.name == "Bus de Beto", "el vehículo de Beto");
    until([&] { return said("b_done") && said("c_done"); }, 60, [&] { frame(); if (!sent && said("c_cut")) sent = true, s.send_op(coop::OpKind::ObjUpsert, 6, "mientras no estaba"); });
    is(b.n > 200 && b.worst < 0.6 && b.step < 1.2, "Beto se ve andar", std::to_string(b.n) + " " + std::to_string(b.worst) + " " + std::to_string(b.step));
    is(all.find("Beto:hola[2m a todos;") != all.npos, "el chat llega limpio", all);
    is(all.find("Zoe") == all.npos, "nadie habla sin haber entrado", all);
    is(ops >= 2, "los cambios de los invitados llegan", std::to_string(ops));
    for (const auto& u : s.users()) if (u.name == "Beto") s.kick(u.id), kicked = true;
    is(kicked, "Beto estaba");
    until([&] { return said("b_out"); }, 15, frame);
    is(s.users().size() == 2, "quedan dos", std::to_string(s.users().size()));
    s.leave();
    until([&] { return said("c_out"); }, 10);
    return s_bad;
}

static int guest(bool second) {
    s_who = second ? "invitado que se corta" : "invitado directo";
    const std::string me = second ? "c" : "b", other = second ? "b" : "c";
    auto& s = Session::get();
    s.profile().name = second ? "Caro" : "Beto";
    std::string err;
    while (!said("code")) usleep(10000);
    const auto root = s_dir / ("omsi_" + me);
    std::string code = heard("code");
    is(!s.join("F4-AAAA", root, err) && s.trouble() == online::Trouble::bad_code, "código malo");
    if (!second) { // a number that is not the room's
        std::string wrong = code;
        wrong[wrong.size() - 2] = wrong[wrong.size() - 2] == 'A' ? 'B' : 'A';
        is(s.join(wrong, root, err), "se intenta", err);
        is(until([&] { return s.trouble() == online::Trouble::old_code; }, 8), "código viejo: se entiende por qué", std::to_string(static_cast<int>(s.trouble())));
        is(s.role() == coop::Role::None && !s.retrying(), "y no se insiste");
    } else code = heard("code2");
    is(s.join("vení: " + code + " !", root, err), "entrar", err);
    is(s.connecting(), "sin esperar parado");
    is(until([&] { return s.version_state() == coop::VersionState::Differs; }, 10), "compara el mapa");
    s.choose_host_version();
    fs::path cfg;
    bool f = false;
    is(until([&] { return s.take_reload(cfg, &f); }, 10), "recibe el mapa");
    std::ifstream in(cfg.parent_path() / "tile_0_0.map", std::ios::binary);
    const std::string tile((std::istreambuf_iterator<char>(in)), {});
    is(tile.size() == 3000000, "el archivo llegó entero", std::to_string(tile.size()));
    is(!fs::exists(cfg.parent_path() / "virus.exe"), "nada que se ejecute");
    s.notify_map_loaded(root, cfg.parent_path());
    is(s.version_state() == coop::VersionState::Ready, "listo");
    s.play().my_card(card(second ? "Bus de Caro" : "Bus de Beto"));
    Seen a, o;
    const double t0 = now() - 7;
    std::string ops, all;
    const auto frame = [&] {
        s.play().mine(moving(now() - t0), now());
        for (const auto& u : s.users()) if (u.host) a.look(u.id); else if (u.id != s.my_id()) o.look(u.id);
        for (const auto& q : s.take_ops()) ops += q.data + ";";
        for (const auto& n : s.take_news()) all += n.name + ":" + n.text + ";";
    };
    is(until([&] { return s.play().players()[0].has_card && s.play().world() && ops.find("cinco") != ops.npos; }, 8, frame), "llega lo del anfitrión", ops);
    is(std::fabs(s.play().hour_now(now()) - 7.5f) < 0.1f && s.play().world()->weather == 2, "la hora y el clima");
    say(me + "_in", "1");
    until([&] { return said(other + "_in"); }, 20, frame);
    until([] { return false; }, 4, frame);
    for (const auto& u : s.users()) {
        if (u.host) is(u.name == "Ana[1m", "nombre limpio", u.name);
        if (u.host) is(u.plays, "el anfitrión puede jugar");
        if (u.id == s.my_id()) is(u.ping >= 0 && u.ping < 60, "ping", std::to_string(u.ping));
        if (u.name == "Beto" && second) is(u.direct, "Beto va directo");
        if (u.name == "Caro" && !second) is(!u.direct, "Caro no va directo");
    }
    is(o.n > 100, "se ven entre invitados", std::to_string(o.n));
    is(a.worst < 0.6 && a.step < 1.2 && a.n > 300, "el anfitrión se ve andar", std::to_string(a.n) + " " + std::to_string(a.worst) + " " + std::to_string(a.step));
    if (!second) {
        is(s.send_chat("", "hola\x1b[2m   a todos\x07"), "escribir");
        int n = 0;
        for (int i = 0; i < 50; ++i) n += s.send_chat("", "spam");
        is(n == 4 && s.chat_wait() > 0, "no más de tantos seguidos", std::to_string(n));
        s.send_op(coop::OpKind::ObjUpsert, 77, "de beto");
        is(until([&] { return said("c_done"); }, 60, frame), "espera");
        say("b_done", "1");
        is(until([&] { return s.role() == coop::Role::None; }, 10, frame), "lo sacan");
        is(s.trouble() == online::Trouble::kicked && !s.retrying(), "sabe que lo sacaron");
        s.join(code, root, err);
        is(until([&] { return s.trouble() == online::Trouble::kicked && s.role() == coop::Role::None; }, 8), "y no puede volver", std::to_string(static_cast<int>(s.trouble())));
        say("b_out", "1");
        return s_bad;
    }
    is(until([&] { return all.find("Beto:hola") != all.npos; }, 10, frame), "el chat le llega", all);
    std::string guid;
    for (const auto& u : s.users()) if (u.name == "Beto") guid = u.guid;
    s.mute(guid, true);
    is(s.muted(guid), "silenciar");
    // the way is cut
    say("c_cut", "1");
    is(until([&] { return s.role() == coop::Role::None && s.retrying(); }, 10, frame), "se corta");
    s.send_op(coop::OpKind::ObjUpsert, 78, "de caro sin línea");
    is(until([&] { return s.role() == coop::Role::Guest && s.my_id() > 0; }, 30, frame), "vuelve sola", std::to_string(static_cast<int>(s.trouble())));
    is(s.version_state() == coop::VersionState::Ready && !s.retrying() && s.trouble() == online::Trouble::none, "como estaba");
    a = {};
    is(until([&] { return ops.find("mientras no estaba") != ops.npos && a.n > 200; }, 10, frame), "recibe lo que se perdió", ops);
    is(a.worst < 0.6, "y el anfitrión se vuelve a ver bien", std::to_string(a.worst));
    say("c_done", "1");
    is(until([&] { return s.role() == coop::Role::None; }, 30, frame), "el anfitrión cierra");
    is(s.trouble() == online::Trouble::host_left && !s.retrying(), "se dice que cerró", std::to_string(static_cast<int>(s.trouble())));
    say("c_out", "1");
    return s_bad;
}

static int dial(std::uint16_t port) {
    const int c = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_port = htons(port), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(c, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) return close(c), -1;
    return c;
}
static int rubbish() { // who has not got the code: chat, a Reject, files, noise, by TCP and UDP
    while (!said("code")) usleep(10000);
    std::mt19937 r(5);
    const auto u32 = [](std::uint32_t v) { return std::string{static_cast<char>(v), static_cast<char>(v >> 8), static_cast<char>(v >> 16), static_cast<char>(v >> 24)}; };
    const auto str = [&](const std::string& s) { return u32(static_cast<std::uint32_t>(s.size())) + s; };
    const auto fr = [&](int t, const std::string& b) { return u32(static_cast<std::uint32_t>(b.size() + 1)) + static_cast<char>(t) + b; };
    for (int i = 0; i < 60 && !said("b_done"); ++i) {
        const int c = dial(47199);
        if (c < 0) { usleep(100000); continue; }
        std::string m;
        switch (i % 5) {
        case 0: m = fr(4, str("") + str("zzzzzzzzzz") + str("Zoe") + str("me colé") + u32(0) + u32(0)); break; // chat
        case 1: m = fr(13, str("chau")); break;                                                                // Reject to the host
        case 2: m = fr(6, std::string(1, 1) + u32(9) + str("x") + u32(0)) + fr(8, u32(1) + str("..\\..\\x")); break;
        case 3: m = u32(0x7fffffff) + "aaaa"; break;
        default: for (int k = 0; k < 3000; ++k) m += static_cast<char>(r()); break;
        }
        (void)!::write(c, m.data(), m.size());
        const int u = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET, a.sin_port = htons(47199), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        for (int k = 0; k < 20; ++k) {
            std::string d = "FOP1";
            for (unsigned q = r() % 1400; q--;) d += static_cast<char>(r());
            sendto(u, d.data(), d.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
        }
        close(u);
        usleep(150000);
        close(c);
    }
    return 0;
}
static int way() { // 47201 -> 47199: cuts everything once, and for two seconds lets nobody in
    const int l = socket(AF_INET, SOCK_STREAM, 0);
    int on = 1;
    setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_port = htons(47201), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(l, 4) != 0) return 1;
    std::vector<std::pair<int, int>> v;
    bool cut = false;
    double back = 0;
    for (;;) {
        if (!cut && said("c_cut")) {
            cut = true, back = now() + 2;
            for (auto& [x, y] : v) close(x), close(y);
            v.clear();
        }
        std::vector<pollfd> p{{l, POLLIN, 0}};
        for (auto& [x, y] : v) p.push_back({x, POLLIN, 0}), p.push_back({y, POLLIN, 0});
        poll(p.data(), p.size(), 20);
        for (std::size_t i = 0; i < v.size(); ++i)
            for (int k = 0; k < 2; ++k)
                if (p[1 + 2 * i + static_cast<std::size_t>(k)].revents) {
                    char b[65536];
                    const auto n = ::read(k ? v[i].second : v[i].first, b, sizeof b);
                    if (n <= 0) { shutdown(k ? v[i].first : v[i].second, SHUT_RDWR), close(v[i].first), close(v[i].second), v.erase(v.begin() + static_cast<long>(i)); goto next; }
                    for (long w = 0; w < n;) { const auto q = ::write(k ? v[i].first : v[i].second, b + w, static_cast<size_t>(n - w)); if (q <= 0) break; w += q; }
                }
        if (p[0].revents) {
            const int c = ::accept(l, static_cast<sockaddr*>(nullptr), static_cast<socklen_t*>(nullptr));
            const int d = now() < back ? -1 : dial(47199);
            if (d < 0) close(c); else v.emplace_back(c, d);
        }
    next:;
    }
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    s_dir = fs::temp_directory_path() / ("feditor_coop_loop_" + std::to_string(getpid()));
    fs::create_directories(s_dir);
    for (const char* o : {"omsi_h", "omsi_b", "omsi_c"}) fs::create_directories(s_dir / o / "maps");
    fs::create_directories(s_dir / "omsi_h/maps/Ciudad");
    std::ofstream(s_dir / "omsi_h/maps/Ciudad/global.cfg") << "[name]\nCiudad\n";
    std::ofstream(s_dir / "omsi_h/maps/Ciudad/virus.exe") << "MZ";
    std::ofstream(s_dir / "omsi_h/maps/Ciudad/tile_0_0.map", std::ios::binary) << std::string(3000000, 'm');
    const std::function<int()> jobs[] = {way, rubbish, host, [] { return guest(false); }, [] { return guest(true); }};
    std::vector<pid_t> kids;
    for (int i = 0; i < 5; ++i) {
        const pid_t p = fork();
        if (p == 0) {
            setenv("FEDITOR_COOP_DIR", (s_dir / ("perfil" + std::to_string(i))).c_str(), 1);
            if (i == 4) { // (its code goes by the other way)
                while (!said("code")) usleep(10000);
                auto c = online::read_code(heard("code"));
                // the same code with another port: written again as the room does
                static constexpr char k[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
                const unsigned char d[10] = {127, 0, 0, 1, 47201 >> 8, 47201 & 255, static_cast<unsigned char>(c.secret), static_cast<unsigned char>(c.secret >> 8), static_cast<unsigned char>(c.secret >> 16), static_cast<unsigned char>(c.secret >> 24)};
                std::string t;
                std::uint32_t b = 0;
                int n = 0;
                for (const auto v : d) for (b = b << 8 | v, n += 8; n >= 5; n -= 5) t += k[b >> (n - 5) & 31];
                say("code2", "F4-" + t);
            }
            const int r = jobs[i]();
            std::printf("%s: %d comprobaciones, %d mal\n", s_who, s_done, s_bad), std::fflush(stdout);
            _exit(r ? 1 : 0);
        }
        kids.push_back(p);
    }
    int bad = 0;
    for (int i = 2; i < 5; ++i) { int st = 0; waitpid(kids[static_cast<std::size_t>(i)], &st, 0); if (!WIFEXITED(st) || WEXITSTATUS(st)) ++bad, std::printf("programa %d: %s\n", i, WIFSIGNALED(st) ? strsignal(WTERMSIG(st)) : "mal"); }
    for (int i = 0; i < 2; ++i) kill(kids[static_cast<std::size_t>(i)], SIGKILL), waitpid(kids[static_cast<std::size_t>(i)], nullptr, 0);
    fs::remove_all(s_dir);
    return bad;
}
