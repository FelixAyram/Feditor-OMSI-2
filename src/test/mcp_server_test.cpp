// mcp_server_test (Linux only: src/test/linux_tests.sh server): the real src/net/mcp_server.cpp over 127.0.0.1 with the
// shim of src/test/posix, a pretend editor, and its go-between by standard input. 0 = all well.
#include <mcp_win.h>
#include <sys/wait.h>

#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "omsi/logger.hpp"
#include "omsi/mcp.hpp"
#include "omsi/options.hpp"

using namespace omsi;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
static std::filesystem::path s_dir;
namespace omsi::options {
std::filesystem::path editor_ui_prefs_path() { return s_dir / "x.txt"; }
}
namespace omsi::log {
void info(std::string_view) {}
}
static int s_bad = 0, s_done = 0;
static void is(bool ok, const char* what, const std::string& got = {}) {
    ++s_done;
    if (!ok) ++s_bad, std::printf("MAL: %s %s\n", what, got.substr(0, 400).c_str());
}
static mcp::Settings s_set;
static int dial() {
    const int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_port = htons(static_cast<unsigned short>(s_set.port)), a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return ::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 ? s : -1;
}
static std::string head(const std::map<std::string, std::string>& h, std::size_t n, const std::string& first = "POST /mcp HTTP/1.1") {
    std::map<std::string, std::string> all{{"Host", "127.0.0.1"}, {"Authorization", "Bearer " + s_set.key}, {"Accept", "application/json, text/event-stream"}, {"Content-Type", "application/json"}};
    for (const auto& [k, v] : h) all[k] = v;
    std::string s = first + "\r\n";
    for (const auto& [k, v] : all)
        if (!v.empty()) s += k + ": " + v + "\r\n";
    return s + "Content-Length: " + std::to_string(n) + "\r\n\r\n";
}
static std::string ask(const std::string& body, const std::map<std::string, std::string>& h = {}, const std::string& first = "POST /mcp HTTP/1.1") {
    const int s = dial();
    const auto all = head(h, body.size(), first) + body;
    (void)!::write(s, all.data(), all.size());
    std::string in;
    char b[4096];
    for (long n; (n = ::read(s, b, sizeof b)) > 0;) in.append(b, static_cast<std::size_t>(n));
    ::close(s);
    return in;
}
static int status(const std::string& r) { return r.size() > 12 ? std::atoi(r.c_str() + 9) : 0; }
static std::string call(const std::string& tool, const std::string& id, bool token = false) {
    return R"({"jsonrpc":"2.0","id":)" + id + R"(,"method":"tools/call","params":{"name":")" + tool + "\"" + (token ? R"(,"_meta":{"progressToken":"p"})" : "") + "}}";
}
static std::atomic<int> s_turns{0}, s_stopped{0}, s_left{0};
static void editor(const std::atomic<bool>& off) { // get_status: at once. map_progress: 6 turns. save_map: waits for a person who never comes
    while (!off) {
        std::this_thread::sleep_for(5ms);
        const auto j = mcp::next_job();
        if (!j) continue;
        if (j->left) ++s_left, mcp::finish(j, {});
        else if (j->tool == "map_progress") {
            if (j->stop) {
                ++s_stopped, mcp::finish(j, {});
                continue;
            }
            ++s_turns;
            mcp::Answer a;
            a.text = "listo", a.again = j->turn < 6, a.ticket = "t", a.done = j->turn, a.total = 6, a.said = "calles";
            is(j->turn == 0 || j->ticket == "t", "la ficha vuelve", j->ticket);
            mcp::finish(j, a);
        } else if (j->tool == "save_map") {
        } else mcp::finish(j, {true, j->tool, {}});
    }
}
static int count(const std::string& s, const std::string& w) {
    int n = 0;
    for (std::size_t i = 0; (i = s.find(w, i)) != s.npos; i += w.size()) ++n;
    return n;
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    s_dir = std::filesystem::temp_directory_path() / ("feditor_mcp_" + std::to_string(::getpid()));
    std::filesystem::create_directories(s_dir);
    std::string why;
    s_set.on = true;
    is(mcp::start(s_set, why) && s_set.port >= 8747 && s_set.key.size() == 64, "abrir", why);
    is(mcp::save_settings(s_set) && mcp::load_settings().key == s_set.key, "ajustes");
    is(ask(call("get_status", "1")).find("No map is open") != std::string::npos, "sin mapa");
    mcp::attend(true);
    std::atomic<bool> off{false};
    std::thread ed(editor, std::cref(off));

    // who may come in
    const auto st = call("get_status", "1");
    is(status(ask(st)) == 200, "con clave");
    is(status(ask(st, {{"Authorization", ""}})) == 401 && status(ask(st, {{"Authorization", "Bearer no"}})) == 401, "sin clave");
    is(status(ask(st, {{"Origin", "https://ejemplo.com"}})) == 403 && status(ask(st, {{"Origin", "null"}})) == 403 && status(ask(st, {{"Origin", "http://127.0.0.1.ejemplo.com"}})) == 403, "Origin de una pagina");
    is(status(ask(st, {{"Origin", "http://localhost:5173"}})) == 200, "Origin de esta PC");
    is(status(ask(st, {{"Host", "ejemplo.com"}})) == 403, "Host de otro");
    is(status(ask("", {}, "GET /mcp HTTP/1.1")) == 405 && status(ask(st, {}, "POST /otra HTTP/1.1")) == 404, "GET y otra ruta");

    { // progress as events
        const auto r = ask(call("map_progress", "2", true));
        is(r.find("Content-Type: text/event-stream") != r.npos && r.find("X-Accel-Buffering: no") != r.npos && count(r, "notifications/progress") >= 5 && count(r, "data: ") == count(r, "notifications/progress") + 1 && r.rfind("\"result\"") > r.rfind("notifications/progress") && r.find("listo") != r.npos, "avance por eventos", r);
        const auto plain = ask(call("map_progress", "3"));
        is(plain.find("Content-Type: application/json") != plain.npos && plain.find("notifications/progress") == plain.npos && plain.find("listo") != plain.npos, "sin ficha: una respuesta sola", plain);
        const auto json = ask(call("map_progress", "4", true), {{"Accept", "application/json"}});
        is(json.find("application/json") != json.npos && json.find("notifications/progress") == json.npos, "quien no acepta eventos");
    }
    { // hanging up is cancelling
        s_turns = 0;
        const int s = dial();
        const auto b = call("map_progress", "5", true), all = head({}, b.size()) + b;
        (void)!::write(s, all.data(), all.size());
        std::this_thread::sleep_for(900ms);
        ::close(s);
        std::this_thread::sleep_for(900ms);
        is(s_stopped == 1 && s_turns < 6, "cortar es cancelar", std::to_string(s_turns));
        // and one that waits for a person leaves the way free
        const int p = dial();
        const auto q = call("save_map", "6"), w = head({}, q.size()) + q;
        (void)!::write(p, w.data(), w.size());
        std::this_thread::sleep_for(300ms);
        ::close(p);
        const auto t0 = Clock::now();
        is(status(ask(st)) == 200 && Clock::now() - t0 < 2s && s_left == 1, "lo que espera a la persona se retira");
    }
    { // notifications/cancelled of the programs of before
        std::string got = "x";
        std::thread t([&] { got = ask(call("map_progress", "77", true)); });
        std::this_thread::sleep_for(800ms);
        is(status(ask(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":77}})")) == 202, "aviso");
        t.join();
        is(got.find("\"result\"") == got.npos && s_stopped == 2, "cancelar con un aviso", got);
    }
    { // a map that is being changed
        mcp::attend(false), mcp::expect(5s);
        std::thread t([] { std::this_thread::sleep_for(700ms), mcp::attend(true); });
        is(ask(st).find("get_status") != std::string::npos, "espera al mapa que se abre");
        t.join();
    }
    { // "Feditor.exe --mcp"
        int in[2], out[2];
        (void)!::pipe(in), (void)!::pipe(out);
        const auto pid = ::fork();
        if (pid == 0) {
            ::dup2(in[0], 0), ::dup2(out[1], 1);
            for (const int f : {in[0], in[1], out[0], out[1]}) ::close(f);
            ::_exit(mcp::bridge());
        }
        ::close(in[0]), ::close(out[1]);
        const auto say = [&](const std::string& l) { (void)!::write(in[1], (l + "\n").c_str(), l.size() + 1); };
        std::string got;
        const auto hear = [&](auto enough, Clock::duration most) {
            const auto t0 = Clock::now();
            while (!enough() && Clock::now() - t0 < most) {
                fd_set r;
                FD_ZERO(&r);
                FD_SET(out[0], &r);
                timeval t{0, 50000};
                char b[4096];
                if (select(0, &r, nullptr, nullptr, &t) > 0) {
                    const auto n = ::read(out[0], b, sizeof b);
                    if (n <= 0) break;
                    got.append(b, static_cast<std::size_t>(n));
                }
            }
            return enough();
        };
        say(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{}}})"), say(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        is(hear([&] { return got.find("serverInfo") != got.npos; }, 5s), "initialize por la entrada", got);
        say(call("get_status", "2")), is(hear([&] { return got.find("\"id\":2") != got.npos && got.find("get_status") != got.npos; }, 5s), "una herramienta", got);
        got.clear(), say(call("map_progress", "3", true));
        is(hear([&] { return got.find("listo") != got.npos; }, 8s) && count(got, "notifications/progress") >= 4 && got.find("\"progressToken\":\"p\"") != got.npos, "avance por la salida", got);
        got.clear(), say(call("map_progress", "4", true));
        (void)hear([&] { return count(got, "notifications/progress") >= 2; }, 5s);
        say(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":4,"reason":"ya no"}})");
        (void)hear([] { return false; }, 1500ms);
        const auto was = got.size();
        (void)hear([] { return false; }, 1000ms);
        is(got.find("\"result\"") == got.npos && got.size() == was && s_stopped == 3, "cancelar por la entrada", got);
        ::close(in[1]);
        int how = -1;
        ::waitpid(pid, &how, 0);
        is(WIFEXITED(how) && WEXITSTATUS(how) == 0, "termina con quien lo abrió");
    }
    mcp::stop();
    is(!mcp::running() && dial() < 0, "cerrar");
    off = true;
    ed.join();
    std::error_code ec;
    std::filesystem::remove_all(s_dir, ec);
    std::printf("%d pruebas, %d mal\n", s_done, s_bad);
    return s_bad ? 1 : 0;
}
