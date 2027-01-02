// The app's drawing without a screen: feditor_shot <folder> <map or ""> <out.png> [x y dist yaw tilt] [WxH] [profile]
#include "engine/engine.hpp"
#include "vfs/vfs.hpp"

#include "tests/egl.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb/stb_image_write.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <unistd.h>

using namespace feditor;
void save_png(const char* file, int w, int h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w * h * 4));
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (std::size_t i = 3; i < px.size(); i += 4) px[i] = 255;
    stbi_flip_vertically_on_write(1);
    stbi_write_png(file, w, h, 4, px.data(), w * 4);
}
double rss() {
    long a = 0, b = 0;
    std::ifstream f("/proc/self/statm");
    f >> a >> b;
    return static_cast<double>(b) * static_cast<double>(sysconf(_SC_PAGESIZE)) / 1048576.0;
}
int main(int argc, char** argv) {
    if (argc < 4) return 2;
    int w = 960, h = 540;
    if (argc > 9) std::sscanf(argv[9], "%dx%d", &w, &h);
    if (!egl(w, h)) return std::puts("no EGL"), 1;
    auto b = vfs::begin(vfs::posix_provider(), argv[1]);
    vfs::scan_posix(*b);
    const auto found = vfs::publish(b);
    fs::path cfg;
    for (const auto& e : fs::directory_iterator("/feditor/omsi/maps"))
        if (std::string n = e.path().filename().string(); fs::exists(e.path() / "global.cfg") && (!*argv[2] || n == argv[2])) cfg = e.path() / "global.cfg";
    Engine en(std::string(argv[3]) + ".cache", 3);
    if (argc > 10) en.profile(std::atoi(argv[10]));
    std::string error;
    if (!en.gl_start(error) || !en.open("/feditor/omsi", cfg, error)) return std::printf("%s\n", error.c_str()), 1;
    en.size(w, h);
    if (argc > 8) en.orbit = {{static_cast<float>(std::atof(argv[4])), static_cast<float>(std::atof(argv[5])), 0}, static_cast<float>(std::atof(argv[7])), static_cast<float>(std::atof(argv[8])), static_cast<float>(std::atof(argv[6]))};
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    int quiet = 0;
    for (int i = 0; i < 4000 && quiet < 6; ++i) {
        en.frame(0.033f, 0);
        quiet = en.ready() ? quiet + 1 : 0;
        usleep(2000);
    }
    const double load = std::chrono::duration<double>(Clock::now() - t0).count();
    const auto t1 = Clock::now();
    for (int i = 0; i < 10; ++i) en.frame(0.033f, 0), glFinish();
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t1).count() / 10;
    save_png(argv[3], w, h);
    const auto& s = en.renderer().stats();
    std::printf("ready in %.1f s; %.1f ms; %d tiles, %d draws, %d triangles, %d instances; gl %s; meshes %.1f MB, textures %.1f MB (%zu), process %.0f MB; GL error %x\n", load, ms, s.tiles, s.draws, s.triangles, s.instances,
                glGetString(GL_RENDERER), static_cast<double>(s.mesh_bytes) / 1048576, static_cast<double>(en.textures().bytes()) / 1048576, en.textures().count(), rss(), glGetError());
    for (const float fx : {0.3f, 0.5f, 0.7f}) {
        const auto hit = en.pick(static_cast<float>(w) * fx, static_cast<float>(h) * 0.6f);
        std::printf("pick %.1f: kind %d id %d tile %d,%d at %.1f %.1f %.1f\n", fx, static_cast<int>(hit.kind), hit.id, hit.tile.x, hit.tile.y, hit.at.x, hit.at.y, hit.at.z);
    }
    en.close();
    en.gl_stop();
}
