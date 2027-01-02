// omsi::http for the phone (src/core/http_client.cpp is the one of Windows), over feditor::gen::fetch
#include "gen/gen.hpp"
#include "omsi/http_client.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <thread>

namespace omsi::http {
namespace {
using Clock = std::chrono::steady_clock;
std::string narrow(const std::wstring& w) { return omsi::path_utf8(std::filesystem::path(w)); }
// The speed: what came during the seconds in which something was being downloaded
std::mutex g_mu;
int g_now = 0;
double g_bytes = 0, g_seconds = 0;
Clock::time_point g_at;
void meter(int change, std::size_t n) {
    std::lock_guard lk(g_mu);
    const auto t = Clock::now();
    if (g_now > 0) g_seconds += std::chrono::duration<double>(t - g_at).count();
    g_at = t, g_now += change, g_bytes += static_cast<double>(n);
    if (g_seconds > 20) g_seconds *= 0.5, g_bytes *= 0.5; // (the old counts less)
}
std::string header(const std::string& all, const char* name) {
    const std::size_t n = std::strlen(name);
    for (std::size_t at = 0; at < all.size();) {
        const auto end = std::min(all.find('\n', at), all.size());
        if (end - at > n + 1 && all[at + n] == ':' && !strncasecmp(all.c_str() + at, name, n)) {
            auto v = all.substr(at + n + 1, end - at - n - 1);
            v.erase(0, std::min(v.find_first_not_of(" \t"), v.size()));
            while (!v.empty() && static_cast<unsigned char>(v.back()) <= ' ') v.pop_back();
            return v;
        }
        at = end + 1;
    }
    return {};
}
int seconds_of(const std::string& v) { // (a number, or a date)
    if (v.empty()) return 0;
    if (v.find_first_not_of("0123456789") == std::string::npos) return std::atoi(v.c_str());
    std::tm t{};
    if (!strptime(v.c_str(), "%a, %d %b %Y %H:%M:%S", &t)) return 0;
    return static_cast<int>(std::max<std::time_t>(0, timegm(&t) - std::time(nullptr)));
}
HttpResponse ask(const char* method, const std::wstring& url, const std::string& headers, const std::string* body, const std::function<bool(const HttpResponse&, const char*, std::size_t)>& take) {
    HttpResponse r;
    feditor::gen::Request q;
    q.method = method, q.url = narrow(url), q.headers = headers, q.body = body;
    q.began = [&](int status, const std::string& h) {
        r.status = status, r.retry_after = seconds_of(header(h, "Retry-After"));
        r.content_length = std::strtoull(header(h, "Content-Length").c_str(), nullptr, 10);
        if (const auto c = header(h, "Content-Range"); c.find('/') != std::string::npos) r.content_length = std::strtoull(c.c_str() + c.find('/') + 1, nullptr, 10);
    };
    q.take = [&](const char* p, std::size_t n) {
        meter(0, n);
        if (take) return take(r, p, n);
        if (r.body.size() + n > (600u << 20)) return false; // (it would not fit in a phone)
        r.body.insert(r.body.end(), p, p + n);
        return true;
    };
    meter(1, 0);
    r.error = feditor::gen::fetch(q);
    meter(-1, 0);
    return r;
}
} // namespace

double net_speed() {
    std::lock_guard lk(g_mu);
    return g_seconds > 0.3 && g_bytes > 200000 ? g_bytes / g_seconds : 0;
}
HttpResponse http_get(const std::wstring& url) { return ask("GET", url, {}, nullptr, {}); }
HttpResponse http_get(const std::wstring& url, const std::wstring& extra) { return ask("GET", url, narrow(extra), nullptr, {}); }
HttpResponse http_post(const std::wstring& url, const std::string& body, const std::wstring& extra) {
    auto h = narrow(extra);
    if (header(h, "Content-Type").empty()) h += "Content-Type: application/json\r\n";
    return ask("POST", url, h, &body, {});
}
HttpResponse http_post_json(const std::wstring& url, const std::string& json) { return http_post(url, json, {}); }
std::vector<std::uint8_t> http_get_part(const std::wstring& url, std::uint64_t from, std::uint64_t size, const std::function<bool()>& stop) {
    std::vector<std::uint8_t> out;
    if (!size) return out;
    for (int tries = 0; tries < 4 && out.size() < size; ++tries) { // (cut off: the rest is asked for)
        if (stop && stop()) return {};
        const auto range = "Range: bytes=" + std::to_string(from + out.size()) + "-" + std::to_string(from + size - 1) + "\r\n";
        bool wrong = false;
        const auto r = ask("GET", url, range, nullptr, [&](const HttpResponse& now, const char* p, std::size_t n) {
            if (now.status != 206 || (stop && stop())) return wrong = true, false;
            out.insert(out.end(), p, p + std::min<std::size_t>(n, static_cast<std::size_t>(size - out.size())));
            return out.size() < size;
        });
        if (wrong || (r.status >= 400 && r.status < 500)) return {};
        if (out.size() < size) std::this_thread::sleep_for(std::chrono::milliseconds(400 << tries));
    }
    if (out.size() != size) out.clear();
    return out;
}
HttpResponse http_get_file(const std::wstring& url, const std::filesystem::path& file, const std::function<bool(std::uint64_t, std::uint64_t)>& progress) {
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    std::uint64_t got = 0, total = 0;
    bool stopped = false, full = false;
    HttpResponse r;
    for (int tries = 0; tries < 5; ++tries) {
        const std::uint64_t had = got;
        r = ask("GET", url, had ? "Range: bytes=" + std::to_string(had) + "-\r\n" : std::string(), nullptr, [&](const HttpResponse& now, const char* p, std::size_t n) {
            if (now.status != 200 && now.status != 206) return false;
            if (now.status == 200 && got > 0 && got == had) got = 0, o.seekp(0); // (it does not go on from the middle)
            if (now.content_length) total = now.content_length;
            if (!o.write(p, static_cast<std::streamsize>(n))) return full = true, false;
            got += n;
            return !(stopped = progress && !progress(got, total));
        });
        const bool good = r.status == 200 || r.status == 206;
        if (stopped || full || (r.status && !good) || (good && r.error.empty() && (!total || got >= total))) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(500 << tries));
    }
    o.close();
    if (full) r.error = "the file cannot be written";
    else if (stopped && r.error.empty()) r.error = "stopped";
    else if (total && got < total && r.error.empty()) r.error = "cut off";
    if (r.status == 206) r.status = 200;
    r.content_length = total ? total : got;
    return r;
}
} // namespace omsi::http

#ifndef __ANDROID__
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
std::string feditor::gen::fetch(const Request& r) { // (for the checks on a PC)
    std::vector<std::string> a{"curl", "-sS", "-L", "--compressed", "-i", "--suppress-connect-headers", "--max-time", "120", "--connect-timeout", "15", "-A", "Feditor", "-X", r.method};
    for (std::size_t at = 0; at < r.headers.size();) {
        const auto end = std::min(r.headers.find('\n', at), r.headers.size());
        auto h = r.headers.substr(at, end - at);
        while (!h.empty() && h.back() == '\r') h.pop_back();
        if (!h.empty()) a.push_back("-H"), a.push_back(h);
        at = end + 1;
    }
    if (r.body) a.push_back("--data-binary"), a.push_back("@-");
    a.push_back("--"), a.push_back(r.url);
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC)) return "no pipe";
    std::vector<char*> v;
    for (auto& s : a) v.push_back(s.data());
    v.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(in[0], 0), dup2(out[1], 1);
        execvp("curl", v.data());
        _exit(127);
    }
    close(in[0]), close(out[1]);
    std::thread feed([&] {
        for (std::size_t at = 0; r.body && at < r.body->size();) {
            const auto n = write(in[1], r.body->data() + at, r.body->size() - at);
            if (n <= 0) break;
            at += static_cast<std::size_t>(n);
        }
        close(in[1]);
    });
    std::string head;
    bool begun = false;
    std::vector<char> b(1 << 16);
    for (ssize_t n; (n = read(out[0], b.data(), b.size())) > 0;) {
        if (begun) {
            if (!r.take(b.data(), static_cast<std::size_t>(n))) break;
            continue;
        }
        head.append(b.data(), static_cast<std::size_t>(n));
        for (std::size_t end; !begun && (end = head.find("\r\n\r\n")) != std::string::npos;) {
            const int status = std::atoi(head.c_str() + std::min(head.find(' '), head.size()));
            if (status < 200 || (status >= 300 && status < 400 && status != 304)) { // (another one comes)
                head.erase(0, end + 4);
                continue;
            }
            begun = true;
            r.began(status, head.substr(0, end + 2));
            const auto rest = head.substr(end + 4);
            if (!rest.empty() && !r.take(rest.data(), rest.size())) n = -1;
        }
        if (n < 0) break;
    }
    close(out[0]);
    feed.join();
    int code = 0;
    waitpid(pid, &code, 0);
    return begun ? std::string() : "no answer";
}
#endif
