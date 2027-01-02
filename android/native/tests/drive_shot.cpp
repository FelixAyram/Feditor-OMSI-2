// Drives a bus without a screen: feditor_drive <folder> <map> <Vehicles/...bus> <out prefix> [seconds] [WxH] [profile]
#include "app/app.hpp"
#include "omsi/logger.hpp"

#include "tests/egl.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <malloc.h>
#include <unistd.h>

using namespace feditor;
static void save_png(const std::string& file, int w, int h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w * h * 4));
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (std::size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    stbi_flip_vertically_on_write(1);
    stbi_write_png(file.c_str(), w, h, 4, px.data(), w * 4);
}
int main(int argc, char** argv) {
    if (argc < 5) return 2;
    int w = 960, h = 540;
    const double seconds = argc > 5 ? std::atof(argv[5]) : 30;
    if (argc > 6) std::sscanf(argv[6], "%dx%d", &w, &h);
    if (!egl(w, h)) return std::puts("no EGL"), 1;
    auto b = vfs::begin(vfs::posix_provider(), argv[1]);
    vfs::scan_posix(*b);
    const std::string out = argv[4];
    fs::create_directories(out + ".files"), fs::create_directories(out + ".cache");
    omsi::log::init(out + ".log");
    App a(out + ".files", out + ".cache", 3);
    a.published(vfs::publish(b), 0);
    std::string error;
    if (!a.gl_start(error)) return std::printf("%s\n", error.c_str()), 1;
    a.size(w, h);
    if (argc > 7) a.cmd("profile", argv[7]);
    std::printf("%s\n%s\n", a.cmd("buses", "").c_str(), a.cmd("open", argv[2]).c_str());
    std::printf("%s\n", a.cmd("drive", std::string("start|") + argv[3]).c_str());
    const bool lights = argc > 8; // the hour; then it drives with its lights on
    if (lights) a.cmd("drive", std::string("hour|") + argv[8]);
    const float dt = 1.f / 30;
    double t = 0;
    int shot = 0;
    const auto t0 = std::chrono::steady_clock::now();
    bool off = false;
    for (int i = 0; t < seconds; ++i) {
        a.frame(dt, 0);
        const auto r = a.drive().report();
        const auto st = a.drive().state();
        if (st == Drive::State::failed) return std::puts("failed"), 1;
        if (st != Drive::State::driving) {
            usleep(3000);
            if (i > 20000) return std::puts("never started"), 1;
            continue;
        }
        t += dt;
        if (!off && r.engine && !r.starting && t > 3) off = true, a.axes(0, 0.7f, 0), lights ? a.key("kw_scheinwerfer_toggle", true) : void();
        if (off && r.kmh > 35) a.axes(0, 0.1f, 0);
        if (i % 90 == 0) {
            long all = 0, here = 0;
            std::ifstream("/proc/self/statm") >> all >> here;
            std::printf("%5.1f s  %ld MB  %s\n", t, here / 256, a.cmd("drive", "state").c_str());
        }
        const double at = seconds * (shot + 0.9) / 5;
        if (t > at) {
            save_png(out + std::to_string(shot++) + ".png", w, h);
            a.cmd("drive", "camera|0");
        }
    }
    const double real = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%.0f s in %.1f s\n%s\n", t, real, a.cmd("state", "").c_str());
    const auto mb = [](const char* what) {
        long all = 0, here = 0;
        std::ifstream("/proc/self/statm") >> all >> here;
        std::printf("%s: %ld MB\n", what, here / 256);
    };
    malloc_stats();
    malloc_trim(0), mb("trimmed");
    std::system(("awk '/^[0-9a-f]+-/{n=$6==\"\"?\"(none)\":$6} /^Rss/{r[n]+=$2} END{for(k in r) if(r[k]>20000) print r[k]/1024, k}' /proc/" + std::to_string(getpid()) + "/smaps").c_str());
    a.cmd("close", ""), mb("closed");
    a.gl_stop();
    std::fflush(stdout);
    _exit(0); // (the PC's font reader has a thread that waits for ever)
}
