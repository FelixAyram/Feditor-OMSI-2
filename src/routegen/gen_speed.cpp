#include "omsi/gen_speed.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "omsi/http_client.hpp"
#include "ui/i18n.hpp"

namespace omsi::gen_speed {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct State {
    std::mutex mu;
    fs::path root;
    bool read = false, probing = false;
    double net = 0, disk = 0, file_ms = 0, learned = 1;
    double said = 0;
    Clock::time_point began;
    bool running = false;
};
State& st() {
    static State s;
    return s;
}
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

fs::path kept_in(const fs::path& root) { return root / ".feditor" / "velocidad.txt"; }

void read_kept(State& s) { // (mu held)
    if (s.read) return;
    s.read = true;
    std::ifstream f(kept_in(s.root));
    for (std::string k; f >> k;) {
        double v = 0;
        if (!(f >> v)) break;
        if (k == "net") s.net = v;
        else if (k == "learned" && v > 0) s.learned = v;
    }
}

void write_kept(const State& s) { // (mu held)
    std::error_code ec;
    fs::create_directories(kept_in(s.root).parent_path(), ec);
    std::ofstream f(kept_in(s.root), std::ios::trunc);
    f << "net " << s.net << "\nlearned " << s.learned << "\n";
}

// 24 MB straight to the disk (no cache in between) and 12 small files; all of it is taken away again
void probe(const fs::path& root) {
    const fs::path dir = root / ".feditor", big = dir / "velocidad.tmp";
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (fs::space(dir, ec).available < 512ull << 20 || ec) return;
    constexpr DWORD kBlock = 4u << 20;
    double disk = 0, file_ms = 0;
    if (void* mem = VirtualAlloc(nullptr, kBlock, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
        auto* b = static_cast<unsigned char*>(mem);
        for (DWORD i = 0; i < kBlock; ++i) b[i] = static_cast<unsigned char>((i * 2654435761u) >> 13); // (a disk that packs zeros is not faster for it)
        const HANDLE h = CreateFileW(big.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            const auto t = Clock::now();
            double wrote = 0;
            for (int i = 0; i < 6 && since(t) < 4.0; ++i) {
                DWORD n = 0;
                if (!WriteFile(h, mem, kBlock, &n, nullptr) || n != kBlock) break;
                wrote += n;
            }
            if (const double s = since(t); wrote > 0 && s > 0) disk = wrote / s;
            CloseHandle(h);
        }
        const auto t = Clock::now();
        int n = 0;
        for (; n < 12 && since(t) < 2.0; ++n) {
            const fs::path f = dir / ("velocidad_" + std::to_string(n) + ".tmp");
            std::ofstream o(f, std::ios::binary | std::ios::trunc);
            o.write(reinterpret_cast<const char*>(b), 24 * 1024);
            o.close();
            fs::remove(f, ec);
        }
        file_ms = since(t) * 1000.0 / n;
        VirtualFree(mem, 0, MEM_RELEASE);
    }
    auto& s = st();
    std::lock_guard<std::mutex> lk(s.mu);
    s.disk = disk;
    s.file_ms = file_ms;
}

} // namespace

GenSpeed now(const fs::path& root) {
    auto& s = st();
    const auto seen = http::net_speed();
    std::lock_guard<std::mutex> lk(s.mu);
    if (s.root != root) s.root = root, s.read = s.probing = false, s.disk = s.file_ms = 0;
    read_kept(s);
    if (!s.probing && !root.empty()) {
        s.probing = true;
        std::thread([root] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            probe(root);
        }).detach();
    }
    if (seen > 0) s.net = seen;
    GenSpeed g;
    g.net = s.net;
    g.disk = s.disk;
    g.file_ms = s.file_ms;
    g.learned = s.learned;
    g.cores = static_cast<int>((std::max)(2u, std::thread::hardware_concurrency()));
    return g;
}

void began(const fs::path& root, double said_s) {
    (void)now(root);
    auto& s = st();
    std::lock_guard<std::mutex> lk(s.mu);
    s.said = said_s;
    s.began = Clock::now();
    s.running = said_s > 0;
}

void ended(bool whole) {
    auto& s = st();
    std::lock_guard<std::mutex> lk(s.mu);
    if (!s.running) return;
    s.running = false;
    if (!whole) return;
    s.learned = gen_learn(s.learned, s.said, since(s.began));
    write_kept(s);
}

double left() {
    auto& s = st();
    std::lock_guard<std::mutex> lk(s.mu);
    if (!s.running) return -1;
    const double l = s.said - since(s.began);
    return l > 0 ? l : -1;
}

int missing(const std::vector<fs::path>& files) {
    static std::mutex mu;
    static std::vector<fs::path> of;
    static std::future<int> job;
    static int known = -1;
    std::lock_guard<std::mutex> lk(mu);
    if (job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) known = job.get();
    if (!job.valid() && files != of) {
        of = files;
        known = -1;
        job = std::async(std::launch::async, [files] {
            int n = 0;
            std::error_code ec;
            for (const auto& f : files) n += !fs::exists(f, ec);
            return n;
        });
    }
    return known < 0 ? static_cast<int>(files.size()) : known;
}

std::string span(double seconds) {
    char b[40];
    if (seconds < 55) std::snprintf(b, sizeof(b), "%d s", (std::max)(1, seconds < 10 ? static_cast<int>(std::lround(seconds)) : static_cast<int>(std::lround(seconds / 5)) * 5));
    else if (const int m = (std::max)(1, static_cast<int>(std::lround(seconds / 60))); m < 60) std::snprintf(b, sizeof(b), "%d min", m);
    else std::snprintf(b, sizeof(b), "%d h %d min", m / 60, m % 60);
    return b;
}

std::string told(const GenTime& t, const GenSpeed& s) {
    using ui::i18n::tr_lit;
    const auto speed = [](double v) {
        if (v <= 0) return std::string();
        char b[40];
        std::snprintf(b, sizeof(b), v < 10 * 1048576.0 ? " (%.1f MB/s)" : " (%.0f MB/s)", v / 1048576.0);
        return std::string(b);
    };
    char b[320];
    std::snprintf(b, sizeof(b), tr_lit("Va a tardar unos %s: %s de descarga%s, %s de armado y %s de disco%s."), span(t.total()).c_str(), span(t.net).c_str(),
                  speed(s.net).c_str(), span(t.work).c_str(), span(t.disk).c_str(), speed(s.disk).c_str());
    return b;
}

} // namespace omsi::gen_speed
