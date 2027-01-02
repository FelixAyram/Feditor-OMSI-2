// The address other programs of this computer connect to, and the go-between of those that talk by standard input.
//   Only 127.0.0.1; every request brings the key; nothing that comes from a web page is listened to (Host and Origin).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>

#include "omsi/mcp.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include "omsi/logger.hpp"
#include "omsi/options.hpp"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "crypt32.lib")

namespace omsi::mcp {
namespace {

using Clock = std::chrono::steady_clock;

constexpr int kPort = 8747, kPorts = 10;              // the first one free of these
constexpr std::size_t kMostHead = 16 * 1024, kMostBody = 1024 * 1024;
constexpr int kMostAtOnce = 8;
constexpr auto kPatience = std::chrono::seconds(90); // for the editor's thread: it may be loading a map

// ---- the keys, as only this Windows user can read them ----
std::string hex(const BYTE* p, std::size_t n) {
    static constexpr char k[] = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) s += k[p[i] >> 4], s += k[p[i] & 15];
    return s;
}
std::string shut(const std::string& plain) {
    if (plain.empty()) return {};
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()))}, out{};
    if (!CryptProtectData(&in, L"Feditor", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string s = hex(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return s;
}
std::string opened(const std::string& text) {
    std::vector<BYTE> b;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        const int a = digit(text[i]), c = digit(text[i + 1]);
        if (a < 0 || c < 0) return {};
        b.push_back(static_cast<BYTE>(a << 4 | c));
    }
    if (b.empty()) return {};
    DATA_BLOB in{static_cast<DWORD>(b.size()), b.data()}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {}; // (another user's, another PC's)
    std::string s(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return s;
}
std::filesystem::path file() { return options::editor_ui_prefs_path().parent_path() / "feditor_ia.txt"; }

// ---- sockets ----
struct Socket {
    SOCKET s = INVALID_SOCKET;
    explicit Socket(SOCKET k) : s(k) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    ~Socket() {
        if (s != INVALID_SOCKET) closesocket(s);
    }
};
bool net_ready() {
    static const bool ok = [] {
        WSADATA w{};
        return WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }();
    return ok;
}
bool send_all(SOCKET s, std::string_view b) {
    while (!b.empty()) {
        const int n = send(s, b.data(), static_cast<int>((std::min)(b.size(), std::size_t{1} << 20)), 0);
        if (n <= 0) return false;
        b.remove_prefix(static_cast<std::size_t>(n));
    }
    return true;
}
void patience(SOCKET s, DWORD ms) {
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
}
std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
std::string trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}
std::string header(const std::string& head, std::string_view name) { // name: small letters
    for (std::size_t i = head.find("\r\n"); i != head.npos;) {
        const std::size_t b = i + 2, e = head.find("\r\n", b), c = head.find(':', b);
        if (c != head.npos && (e == head.npos || c < e) && lower(head.substr(b, c - b)) == name) return trimmed(std::string_view(head).substr(c + 1, (e == head.npos ? head.size() : e) - c - 1));
        i = e;
    }
    return {};
}
bool same(const std::string& a, const std::string& b) { // in the same time wherever they differ
    unsigned d = static_cast<unsigned>(a.size() ^ b.size());
    for (std::size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b.empty() ? 0 : b[i % b.size()]);
    return d == 0 && !b.empty();
}
bool ours(std::string host) { // "127.0.0.1:8747"
    host = lower(host);
    if (const auto p = host.rfind(':'); p != host.npos && host.find(']', p) == host.npos) host.resize(p);
    return host == "127.0.0.1" || host == "localhost" || host == "[::1]";
}

struct State {
    std::mutex mu;
    std::deque<std::shared_ptr<Job>> jobs; // waiting for the editor
    std::shared_ptr<Job> now;              // with it
    std::string key;
    std::atomic<bool> off{false};
    std::atomic<int> talking{0};
    std::atomic<long long> used{-1}; // when something was last asked for (ms of Clock)
    Calls open;                            // the requests under way
    SOCKET listening = INVALID_SOCKET;
    DWORD editor = 0; // its thread
    std::thread door;
};
std::atomic<bool> g_attended{false};
std::atomic<long long> g_expected{0}; // until when (ms of Clock)
constexpr const char* kNoMap = "No map is open in Feditor yet: ask the person to open one (or wait for it to load) and try again.";
std::shared_ptr<State>& g_state = *new std::shared_ptr<State>; // (never destroyed: a program that is ending does not join threads)

long long now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

Answer wait_for_editor(const std::shared_ptr<State>& st, const std::string& tool, const Json& args, const Flow& flow, int turn, const std::string& ticket, bool stop, bool linked = false) {
    auto j = std::make_shared<Job>();
    j->tool = tool, j->args = args, j->turn = turn, j->ticket = ticket, j->stop = stop, j->linked = linked;
    st->used = now_ms();
    while (!st->off && !stop && now_ms() < g_expected && !(flow.stopped && flow.stopped())) Sleep(100); // (the map is changing)
    {
        std::lock_guard lk(st->mu);
        if (st->off) return {false, "Feditor is closing.", {}};
        if (!g_attended) return {false, kNoMap, {}};
        st->jobs.push_back(j);
    }
    PostThreadMessageW(st->editor, WM_NULL, 0, 0); // (it may be asleep behind another window)
    std::unique_lock lk(j->mu);
    const auto till = Clock::now() + kPatience;
    while (!j->answer && Clock::now() < till) {
        if (j->cv.wait_for(lk, std::chrono::milliseconds(250), [&] { return j->answer.has_value(); })) break;
        if (!stop && flow.stopped && flow.stopped()) {
            j->left = true; // (whoever asked has gone: what waits for the person is taken away, the rest is not begun)
            PostThreadMessageW(st->editor, WM_NULL, 0, 0);
            return {false, "Cancelled.", {}};
        }
    }
    if (!j->answer) {
        j->left = true;
        return {false, "Feditor did not answer in time: it may be loading a map or have a window open that waits for the person. Look with get_status before trying again.", {}};
    }
    st->used = now_ms();
    return *j->answer;
}

void talk(const std::shared_ptr<State>& st, SOCKET raw) {
    const Socket c(raw);
    patience(c.s, 15000);
    std::string in;
    std::size_t end = in.npos;
    std::array<char, 8192> buf{};
    const auto more = [&] {
        const int n = recv(c.s, buf.data(), static_cast<int>(buf.size()), 0);
        if (n > 0) in.append(buf.data(), static_cast<std::size_t>(n));
        return n > 0;
    };
    const auto say = [&](int status, const std::string& body, const char* extra = "") {
        const char* word = status == 200 ? "OK" : status == 202 ? "Accepted" : status == 400 ? "Bad Request" : status == 401 ? "Unauthorized" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed" : status == 411 ? "Length Required" : status == 413 ? "Content Too Large" : "Error";
        std::string h = "HTTP/1.1 " + std::to_string(status) + " " + word + "\r\nConnection: close\r\nCache-Control: no-store\r\n" + extra;
        if (!body.empty()) h += "Content-Type: application/json\r\n";
        h += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
        if (!send_all(c.s, h) || !send_all(c.s, body)) return;
        shutdown(c.s, SD_SEND);
        patience(c.s, 500); // (what was still on its way is read: closing on it would take the answer back)
        for (std::size_t n = 0; n < 2 * kMostBody; n += buf.size())
            if (recv(c.s, buf.data(), static_cast<int>(buf.size()), 0) <= 0) break;
    };
    while ((end = in.find("\r\n\r\n")) == in.npos)
        if (in.size() > kMostHead || !more()) return;
    if (end > kMostHead) return;
    const std::string head = in.substr(0, end);
    in.erase(0, end + 4);
    const std::string line = head.substr(0, head.find("\r\n"));
    const auto a = line.find(' '), b = line.find(' ', a == line.npos ? a : a + 1);
    if (b == line.npos) return say(400, {});
    const std::string verb = line.substr(0, a), path = line.substr(a + 1, b - a - 1);

    if (!ours(header(head, "host"))) return say(403, {});
    if (auto o = header(head, "origin"); !o.empty()) { // a web page: only one of this computer
        const auto p = o.find("://");
        if (p == o.npos || !ours(o.substr(p + 3))) return say(403, {});
    }
    std::string key = header(head, "authorization");
    key = lower(key.substr(0, 7)) == "bearer " ? trimmed(key.substr(7)) : std::string{};
    if (!same(key, st->key)) return say(401, {}, "WWW-Authenticate: Bearer\r\n");
    if (path != "/mcp") return say(404, {});
    if (verb != "POST") return say(405, {}, "Allow: POST\r\n");
    const std::string len = header(head, "content-length");
    if (len.empty() || len.size() > 8 || len.find_first_not_of("0123456789") != len.npos) return say(411, {});
    const std::size_t size = static_cast<std::size_t>(std::atoi(len.c_str()));
    if (size > kMostBody) return say(413, {});
    if (lower(header(head, "expect")) == "100-continue") send_all(c.s, "HTTP/1.1 100 Continue\r\n\r\n");
    while (in.size() < size)
        if (!more()) return;
    in.resize(size);

    const Headers h{header(head, "mcp-protocol-version"), header(head, "mcp-method"), header(head, "mcp-name")};
    if (const auto id = cancelled(in); !id.empty()) st->open.cancel(id);
    const auto id = id_of(in);
    const auto stop = st->open.open(id);
    const bool events = lower(header(head, "accept")).find("text/event-stream") != std::string::npos;
    bool begun = false, lost = false;
    const auto event = [&](const std::string& body) {
        if (!std::exchange(begun, true))
            lost = !send_all(c.s, "HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\nContent-Type: text/event-stream\r\nX-Accel-Buffering: no\r\n\r\n");
        lost = lost || !send_all(c.s, "data: " + body + "\n\n");
    };
    Line l;
    if (events) l.send = event;
    l.stopped = [&] { // it said so, or it hung up
        if (*stop || lost) return true;
        fd_set r;
        FD_ZERO(&r);
        FD_SET(c.s, &r);
        timeval none{};
        char b = 0;
        if (select(0, &r, nullptr, nullptr, &none) == 1 && recv(c.s, &b, 1, MSG_PEEK) <= 0) lost = true;
        return lost;
    };
    const auto r = handle(
        in, &h,
        [&](const std::string& tool, const Json& args, const Flow& flow) {
            return turns([&](int turn, const std::string& ticket, bool over) { return wait_for_editor(st, tool, args, flow, turn, ticket, over); }, flow, std::chrono::milliseconds(400));
        },
        l);
    st->open.shut(id, stop);
    if (r.status == 499 || lost) return; // (nobody listens)
    if (!begun) return say(r.status, r.body);
    event(r.body);
    shutdown(c.s, SD_SEND);
}

void door(const std::shared_ptr<State> st, SOCKET listening) {
    while (!st->off) {
        const SOCKET c = accept(listening, nullptr, nullptr);
        if (c == INVALID_SOCKET) {
            if (st->off) break;
            Sleep(50);
            continue;
        }
        if (st->talking >= kMostAtOnce) {
            closesocket(c);
            continue;
        }
        ++st->talking;
        std::thread([st, c] {
            try {
                talk(st, c);
            } catch (...) { // (no memory: that request is lost, not the editor)
            }
            --st->talking;
        }).detach();
    }
}

// ---- the other side: a request to the open editor ----
Answer ask_editor(const Settings& s, const std::string& tool, const Json& args, const Flow& flow) {
    const auto fail = [](const char* t) { return Answer{false, t, {}}; };
    static constexpr const char* kShut = "Feditor is not open, or connections are off in it. Ask the person to open Feditor with a map and turn on Herramientas > Asistente > «Permitir que una IA se conecte a Feditor».";
    if (!s.on || s.port <= 0 || s.key.empty() || !net_ready()) return fail(kShut);
    const Socket c(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(s.port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (c.s == INVALID_SOCKET || connect(c.s, reinterpret_cast<sockaddr*>(&to), sizeof to) != 0) return fail(kShut);
    patience(c.s, 120000);
    Json meta = Json::make_object(), params = Json::make_object(), m = Json::make_object();
    meta.set("io.modelcontextprotocol/protocolVersion", Json::make_string("2026-07-28"));
    meta.set("io.modelcontextprotocol/clientCapabilities", Json::make_object());
    if (flow.tell) meta.set("progressToken", Json::make_number(1));
    params.set("name", Json::make_string(tool));
    params.set("arguments", args);
    params.set("_meta", std::move(meta));
    m.set("jsonrpc", Json::make_string("2.0"));
    m.set("id", Json::make_number(1));
    m.set("method", Json::make_string("tools/call"));
    m.set("params", std::move(params));
    const std::string body = bng::json_write_compact(m);
    if (!send_all(c.s, "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(s.port) + "\r\nAuthorization: Bearer " + s.key +
                           "\r\nContent-Type: application/json\r\nAccept: application/json, text/event-stream\r\nMCP-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: " + tool +
                           "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body))
        return fail("The connection with Feditor was lost.");
    std::string in;
    std::vector<char> buf(65536);
    std::size_t e = in.npos;
    bool events = false;
    Events list;
    Json r;
    bool have = false;
    auto heard = Clock::now();
    while (!have && in.size() < 64u * 1024 * 1024 && Clock::now() - heard < std::chrono::seconds(120)) {
        if (flow.stopped && flow.stopped()) return fail("Cancelled."); // (hanging up is how the editor knows)
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(c.s, &rd);
        timeval t{0, 200000};
        const int some = select(0, &rd, nullptr, nullptr, &t);
        if (some < 0) break;
        if (some == 0) continue;
        const int n = recv(c.s, buf.data(), static_cast<int>(buf.size()), 0);
        if (n <= 0) break;
        heard = Clock::now();
        if (e != in.npos && events) {
            list.feed(std::string_view(buf.data(), static_cast<std::size_t>(n)));
        } else {
            in.append(buf.data(), static_cast<std::size_t>(n));
            if (e == in.npos && (e = in.find("\r\n\r\n")) != in.npos && lower(header(in.substr(0, e), "content-type")).find("text/event-stream") != std::string::npos) events = true, list.feed(std::string_view(in).substr(e + 4));
        }
        for (std::string d; events && !have && list.next(d);) {
            Json q;
            if (!bng::json_parse(d, q).ok) continue;
            if (const Json& p = q.get("params"); q.get("method").as_string() == "notifications/progress") {
                if (flow.tell) flow.tell(p.get("progress").as_number(), p.get("total").as_number(), p.get("message").as_string());
            } else if (q.find("result") || q.find("error")) {
                r = std::move(q), have = true;
            }
        }
    }
    if (!have && !events) have = e != in.npos && bng::json_parse(std::string_view(in).substr(e + 4), r).ok;
    if (!have)
        return fail(in.compare(0, 12, "HTTP/1.1 401") == 0 ? kShut : "The connection with Feditor was lost. What was asked for may have been done: look with get_status.");
    const Json& result = r.get("result");
    if (!result.is_object()) return {false, r.get("error").get("message").as_string(), {}};
    Answer a;
    a.ok = !result.get("isError").as_bool();
    for (const auto& p : result.get("content").items())
        (p.get("type").as_string() == "image" ? a.jpeg : a.text) = p.get(p.get("type").as_string() == "image" ? "data" : "text").as_string();
    return a;
}

} // namespace

Settings load_settings() {
    Settings s;
    std::ifstream f(file(), std::ios::binary);
    for (std::string l; std::getline(f, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const auto p = l.find('=');
        if (p == l.npos) continue;
        const std::string k = l.substr(0, p), v = l.substr(p + 1);
        if (k == "on") s.on = v == "1";
        else if (k == "alone") s.alone = v == "1";
        else if (k == "port") s.port = std::clamp(std::atoi(v.c_str()), 0, 65535);
        else if (k == "key") s.key = opened(v);
        else if (k == "model") s.model = v == "1";
        else if (k == "model_url") s.model_url = v;
        else if (k == "model_name") s.model_name = v;
        else if (k == "model_key") s.model_key = opened(v);
    }
    return s;
}

bool save_settings(const Settings& s) {
    const auto one_line = [](std::string v) {
        std::erase_if(v, [](char c) { return c == '\n' || c == '\r'; });
        return v;
    };
    const auto f = file();
    auto part = f;
    part += L".part";
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        o << "on=" << s.on << "\nalone=" << s.alone << "\nport=" << s.port << "\nkey=" << shut(s.key) << "\nmodel=" << s.model << "\nmodel_url=" << one_line(s.model_url)
          << "\nmodel_name=" << one_line(s.model_name) << "\nmodel_key=" << shut(s.model_key) << "\n";
        if (!o) return false;
    }
    return MoveFileExW(part.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::string new_key() { // 256 bits; (std::random_device is the system's own generator here)
    std::random_device rd;
    std::array<BYTE, 32> b{};
    for (std::size_t i = 0; i < b.size(); i += 4) {
        const unsigned v = rd();
        std::memcpy(&b[i], &v, 4);
    }
    return hex(b.data(), b.size());
}

bool start(Settings& s, std::string& error) {
    if (g_state) return true;
    if (!net_ready()) return error = "WSAStartup", false;
    if (s.key.size() < 32) s.key = new_key();
    for (int i = -1; i < kPorts; ++i) { // (the one it had first: what was set up with it goes on working)
        const int port = i < 0 ? s.port : kPort + i;
        if (port <= 0) continue;
        const SOCKET l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (l == INVALID_SOCKET) break;
        const BOOL mine = TRUE;
        setsockopt(l, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&mine), sizeof mine);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<u_short>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(l, kMostAtOnce) != 0) {
            closesocket(l);
            continue;
        }
        auto st = std::make_shared<State>();
        st->key = s.key, st->listening = l, st->editor = GetCurrentThreadId();
        st->door = std::thread(door, st, l);
        g_state = std::move(st);
        s.port = port;
        log::info("mcp: listening on 127.0.0.1:" + std::to_string(port));
        return true;
    }
    error = "8747-8756";
    return false;
}

void stop() {
    const auto st = std::exchange(g_state, nullptr);
    if (!st) return;
    std::deque<std::shared_ptr<Job>> left;
    {
        std::lock_guard lk(st->mu);
        st->off = true;
        left.swap(st->jobs);
        if (st->now) left.push_back(std::exchange(st->now, nullptr));
    }
    closesocket(st->listening);
    if (st->door.joinable()) st->door.join();
    for (const auto& j : left) {
        std::lock_guard lk(j->mu);
        if (!j->answer) j->answer = Answer{false, "Connections were turned off in Feditor.", {}};
        j->cv.notify_all();
    }
    for (int i = 0; i < 20 && st->talking > 0; ++i) Sleep(25); // (so that those answers get out)
    log::info("mcp: off");
}

void expect(std::chrono::seconds s) { g_expected = now_ms() + s.count() * 1000; }

void attend(bool on) {
    g_attended = on;
    if (on) g_expected = 0;
    if (on || !g_state) return;
    std::deque<std::shared_ptr<Job>> left;
    {
        std::lock_guard lk(g_state->mu);
        left.swap(g_state->jobs);
        if (g_state->now) left.push_back(std::exchange(g_state->now, nullptr));
    }
    for (const auto& j : left) {
        std::lock_guard lk(j->mu);
        if (!j->answer) j->answer = Answer{false, kNoMap, {}};
        j->cv.notify_all();
    }
}

bool running() { return g_state != nullptr; }

LongCall linked_line() {
    if (!g_state) return {};
    return [st = g_state](const std::string& tool, const Json& args, const Flow& flow) -> Answer {
        const auto till = Clock::now() + std::chrono::seconds(45);
        std::string ticket;
        for (int turn = 0;; ++turn) {
            Answer a = wait_for_editor(st, tool, args, flow, turn, ticket, false, true);
            if (!a.again) return a;
            ticket = a.ticket;
            if (flow.stopped && flow.stopped()) return {false, "Cancelled.", {}};
            if (Clock::now() > till) return {true, "Not finished yet" + (a.said.empty() ? std::string{} : " (" + a.said + ")") + ". Ask again in a while.", {}};
            Sleep(400);
        }
    };
}

std::shared_ptr<Job> next_job() {
    if (!g_state) return nullptr;
    std::lock_guard lk(g_state->mu);
    while (!g_state->now && !g_state->jobs.empty()) {
        if (!g_state->jobs.front()->left) g_state->now = g_state->jobs.front(); // (they were told it was not done: it is not done later)
        g_state->jobs.pop_front();
    }
    return g_state->now;
}

void finish(const std::shared_ptr<Job>& j, Answer a) {
    if (g_state) {
        std::lock_guard lk(g_state->mu);
        if (g_state->now == j) g_state->now = nullptr;
    }
    std::lock_guard lk(j->mu);
    j->answer = std::move(a);
    j->cv.notify_all();
}

bool busy() {
    if (!g_state) return false;
    {
        std::lock_guard lk(g_state->mu);
        if (g_state->now || !g_state->jobs.empty()) return true;
    }
    const long long t = g_state->used;
    return t >= 0 && now_ms() - t < 3000;
}

double last_use() {
    const long long t = g_state ? g_state->used.load() : -1;
    return t < 0 ? -1.0 : static_cast<double>(now_ms() - t) / 1000.0;
}

int bridge() {
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!in || in == INVALID_HANDLE_VALUE || !out || out == INVALID_HANDLE_VALUE) return 1;
    static std::mutex s_out;
    static std::atomic<int> s_open{0};
    static Calls s_calls;
    const auto say = [out](const std::string& body) {
        const std::string b = body + "\n";
        std::lock_guard lk(s_out);
        for (std::size_t i = 0; i < b.size();) {
            DWORD n = 0;
            if (!WriteFile(out, b.data() + i, static_cast<DWORD>((std::min)(b.size() - i, std::size_t{1} << 16)), &n, nullptr) || n == 0) return;
            i += n;
        }
    };
    const auto take = [say](const std::string& line, const std::string& id, const std::shared_ptr<std::atomic<bool>>& stop) {
        // (the tools are told from here, so the program that started this knows them even before Feditor is open)
        const auto r = handle(line, nullptr, [](const std::string& tool, const Json& args, const Flow& flow) { return ask_editor(load_settings(), tool, args, flow); }, Line{say, [stop] { return stop->load(); }});
        s_calls.shut(id, stop);
        if (!r.body.empty()) say(r.body);
    };
    std::string text;
    std::vector<char> buf(65536);
    for (DWORD n = 0; ReadFile(in, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) && n > 0;) {
        text.append(buf.data(), n);
        for (std::size_t e; (e = text.find('\n')) != text.npos;) {
            std::string line = text.substr(0, e);
            text.erase(0, e + 1);
            if (line.find_first_not_of(" \t\r") == line.npos) continue;
            if (const auto q = cancelled(line); !q.empty()) { // (here: the next line may be about something else)
                s_calls.cancel(q);
                continue;
            }
            const auto id = id_of(line);
            const auto stop = s_calls.open(id);
            ++s_open; // (each on its own: a long one does not hold up the rest)
            std::thread([take, line = std::move(line), id, stop] {
                try {
                    take(line, id, stop);
                } catch (...) {
                }
                s_calls.shut(id, stop);
                --s_open;
            }).detach();
        }
        if (text.size() > kMostBody) break;
    }
    for (int i = 0; i < 100 && s_open > 0; ++i) Sleep(50);
    ExitProcess(0); // (without waiting for one that hangs)
}

} // namespace omsi::mcp
