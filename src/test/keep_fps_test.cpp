// "Mantener FPS" (omsi/keep_fps.hpp) and the limit of pictures a second (omsi/frame_limit.hpp), with a made-up PC.
#include "omsi/frame_limit.hpp"
#include "omsi/keep_fps.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_failed = 0;
void check(const bool ok, const std::string& what) {
    if (!ok) ++g_failed;
    std::cout << (ok ? "ok    " : "FAIL  ") << what << '\n';
}

// A picture costs the card `card` ms at full quality and the main thread `cpu` ms; what KeepFps takes back helps each.
struct Pc {
    double card = 8.0, cpu = 6.0;
    double refresh = 1000.0 / 60.0; // 0 = the pictures do not wait for the screen
    omsi::KeepFps keep;
    omsi::KeepFps::In in;
    int late = 0, changes = 0;

    void run(const double secs, const bool steady = true) {
        for (double t = 0.0; t < secs;) {
            const auto o = keep.out();
            in.gpu_ms = card * (0.2 + 0.72 * o.scale * o.scale + 0.08 / o.reflect_every);
            in.cpu_ms = cpu * (0.65 + 0.05 / o.mirror_slower + 0.05 / o.scripts_slower + 0.25 * o.traffic);
            double ms = (std::max)(in.gpu_ms, in.cpu_ms);
            if (refresh > 0.0) ms = std::ceil(ms / refresh - 1e-9) * refresh;
            in.dt = ms * 0.001;
            in.steady = steady;
            late += ms > 1250.0 / in.target_fps;
            keep.step(in);
            changes += keep.out() != o;
            t += in.dt;
        }
    }
    void clear() { late = changes = 0; }
};

void keep_tests() {
    const omsi::KeepFps::Out whole;
    {
        Pc pc;
        pc.in.scale = true;
        pc.run(60.0);
        check(pc.changes == 0 && pc.keep.out() == whole, "room to spare: nothing changes");
    }
    {
        Pc pc;
        pc.card = 16.2; // (a card at a low clock: nearly all of the time, and no picture late)
        pc.in.scale = true;
        pc.run(60.0);
        check(pc.changes == 0, "nearly full, every picture in time: nothing changes");
    }
    {
        Pc pc;
        pc.card = 22.0;
        pc.in.scale = true;
        pc.run(5.0);
        pc.clear();
        pc.run(60.0);
        check(pc.late == 0, "card 32 % over, scale allowed: in time after 5 s");
        check(pc.keep.out().scale < 1.0 && pc.keep.out().scale >= 0.7, "... with the scale within its limits");
        check(pc.changes <= 6, "... and it does not go up and down (" + std::to_string(pc.changes) + " changes a minute)");
        pc.card = 8.0;
        pc.run(150.0);
        check(pc.keep.out() == whole, "lighter again: all of it comes back");
    }
    {
        Pc pc;
        pc.card = 22.0;
        pc.run(30.0);
        check(pc.keep.out().scale == 1.0, "scale not allowed: never touched");
        check(pc.keep.out().traffic == 1.0 && pc.keep.out().scripts_slower == 1, "the card holds it up: the traffic stays");
    }
    {
        Pc pc;
        pc.cpu = 18.5;
        pc.in.scale = true;
        pc.run(10.0);
        pc.clear();
        pc.run(60.0);
        check(pc.keep.out().scale == 1.0, "the processor holds it up: the resolution stays");
        check(pc.late == 0, "... and the pictures are in time after 10 s");
    }
    {
        Pc pc;
        pc.in.scale = true;
        pc.run(2.0);
        pc.in.cpu_ms = pc.in.gpu_ms = 400.0;
        pc.in.dt = 0.4;
        pc.keep.step(pc.in);
        pc.run(10.0);
        check(pc.changes == 0 && pc.keep.out() == whole, "one long picture: nothing changes");
    }
    {
        Pc pc;
        pc.card = 40.0;
        pc.in.scale = true;
        pc.run(20.0, false);
        check(pc.keep.out() == whole, "loading: nothing is learned");
    }
    {
        Pc pc;
        pc.card = 22.0;
        pc.in.scale = true;
        pc.run(10.0);
        pc.in.scale = false;
        pc.run(0.1);
        check(pc.keep.out().scale == 1.0, "scale switched off: whole at once");
    }
}

void limit_tests() {
    const double r = 1.0 / 60.0;
    {
        omsi::FrameLimit l;
        check(l.next(5.0, r, r, 0.0) == 5.0, "60 at 60 Hz with VSync: nothing to do");
        check(l.next(6.0, 1.0 / 90.0, r, 0.0) == 6.0, "90 at 60 Hz with VSync: nothing to do");
        check(l.next(7.0, 0.0, 0.0, 0.0) == 7.0, "no limit: at once");
    }
    {
        // without the screen: an even grid whatever each picture takes
        omsi::FrameLimit l;
        double now = 10.0, at = l.next(now, 1.0 / 90.0, 0.0, 0.0), worst = 0.0;
        for (int i = 0; i < 2000; ++i) {
            now = at + 0.002 + 0.006 * ((i * 37) % 100) / 100.0;
            const double next = l.next(now, 1.0 / 90.0, 0.0, 0.0);
            worst = (std::max)(worst, std::fabs(next - at - 1.0 / 90.0));
            at = next;
        }
        check(worst < 1e-6, "90 free: every picture 11.1 ms after the one before");
        now = at + 0.2;
        const double after = l.next(now, 1.0 / 90.0, 0.0, 0.0);
        check(after == now, "late by a lot: goes on from there");
        check(std::fabs(l.next(now + 0.001, 1.0 / 90.0, 0.0, 0.0) - now - 1.0 / 90.0) < 1e-6, "... and none is hurried to catch up");
    }
    {
        // 30 of 59.94: always two refreshes, at the same moment of each
        const double real = 1.0 / 59.94;
        omsi::FrameLimit l;
        double at = l.next(100.0, 1.0 / 30.0, real, 99.99), worst = 0.0;
        for (int i = 0; i < 20000; ++i) {
            const double now = at + 0.012;
            const double beat = 99.99 + std::floor((now - 99.99) / real) * real;
            const double next = l.next(now, 1.0 / 30.0, real, beat);
            if (i > 2) worst = (std::max)(worst, std::fabs(next - at - 2.0 * real));
            at = next;
        }
        check(worst < 1e-6, "30 at 59.94 Hz with VSync: two refreshes each, for 11 minutes");
    }
    check(omsi::FrameLimit::under(144.0) > 137.0 && omsi::FrameLimit::under(144.0) < 139.0, "variable refresh rate: 138 of 144");
}

} // namespace

int main() {
    keep_tests();
    limit_tests();
    std::cout << (g_failed ? "FAILED " + std::to_string(g_failed) : std::string("ALL OK")) << '\n';
    return g_failed ? 1 : 0;
}
