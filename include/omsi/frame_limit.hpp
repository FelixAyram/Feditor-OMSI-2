#pragma once

// A limit of pictures a second that keeps an even beat. FrameLimit says when the next picture may start (no clock of
// its own: src/test/keep_fps_test.cpp); FrameWaiter waits until then, to a tenth of a millisecond, without keeping a
// processor busy.
// With VSync the screen gives the beat: a limit at or over its rate has nothing to do, and one that is a whole part of
// it (30 of 60) starts on the screen's own beat. Two clocks side by side, they drifted apart, and every few seconds a
// picture stood for one refresh more.
#include <algorithm>
#include <chrono>
#include <cmath>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <dwmapi.h>
#endif

namespace omsi {

class FrameLimit {
public:
    // All in seconds on one clock. period: between two pictures, 0 = no limit. refresh: of the screen while the pictures
    // wait for it, else 0. beat: any moment the screen began a picture, 0 = not known. Gives back when to start (now or
    // earlier: at once).
    double next(const double now, const double period, const double refresh, const double beat) {
        if (!(period > 0.0) || (refresh > 0.0 && period < refresh * 1.03)) {
            at_ = now;
            return now;
        }
        // (late by more than a quarter: the beat starts anew here. Else it is kept, and the next one comes in time)
        double want = at_ + period;
        if (now > want + period * 0.25 || now < at_) {
            at_ = now;
            return now;
        }
        if (refresh > 0.0 && beat > 0.0) {
            const double n = std::floor(period / refresh + 0.5);
            if (std::fabs(n * refresh - period) < 0.04 * period) {
                const double first = beat + kLead;
                want = first + std::floor((at_ + n * refresh - first) / refresh + 0.5) * refresh;
            }
        }
        at_ = want;
        return want;
    }

    // Pictures a second for a screen with a variable refresh rate: a little under its own, or it goes back to waiting
    // for the screen (60 -> 59, 144 -> 138).
    static double under(const double hz) { return hz > 0.0 ? hz - hz * hz / 3600.0 : 0.0; }

private:
    static constexpr double kLead = 0.001; // after the screen's beat
    double at_ = 0.0;                      // when the last one started
};

#ifdef _WIN32
class FrameWaiter {
public:
    FrameWaiter() {
        constexpr DWORD kPrecise = 0x2; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION (Windows 10 1803)
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, kPrecise, TIMER_ALL_ACCESS);
        precise_ = timer_ != nullptr;
        if (!timer_) timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        if (const HMODULE dwm = LoadLibraryW(L"dwmapi.dll"))
            timing_ = reinterpret_cast<TimingFn>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmGetCompositionTimingInfo")));
    }
    ~FrameWaiter() {
        if (timer_) CloseHandle(timer_);
    }
    FrameWaiter(const FrameWaiter&) = delete;
    FrameWaiter& operator=(const FrameWaiter&) = delete;

    // (std::chrono::steady_clock is the performance counter here: the same one the screen's beat is given in)
    static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

    void until(const double at) const {
        const double spin = precise_ ? 0.0004 : 0.0015; // (what the timer may come late by)
        if (const double left = at - now() - spin; left > 0.0 && timer_) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>((std::min)(left, 0.1) * 1.0e7);
            if (due.QuadPart < 0 && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) (void)WaitForSingleObject(timer_, 200);
        }
        while (now() < at && at - now() < 0.003) YieldProcessor();
    }

    // The screen's beat and its real period (a "59" of Windows' is 59.94). false: not known.
    bool screen(double& beat, double& refresh) const {
        if (!timing_) return false;
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof(ti);
        LARGE_INTEGER f{};
        if (FAILED(timing_(nullptr, &ti)) || !QueryPerformanceFrequency(&f) || f.QuadPart <= 0 || ti.qpcRefreshPeriod == 0) return false;
        beat = static_cast<double>(ti.qpcVBlank) / static_cast<double>(f.QuadPart);
        refresh = static_cast<double>(ti.qpcRefreshPeriod) / static_cast<double>(f.QuadPart);
        return refresh > 0.001 && refresh < 0.1;
    }

private:
    using TimingFn = HRESULT(WINAPI*)(HWND, DWM_TIMING_INFO*);
    HANDLE timer_ = nullptr;
    bool precise_ = false;
    TimingFn timing_ = nullptr;
};
#endif

} // namespace omsi
