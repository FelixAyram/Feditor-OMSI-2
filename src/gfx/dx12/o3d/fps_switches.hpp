#pragma once

// The renderer's savings that can be switched off one by one, and what each of them is worth: FEDITOR_FPS_AB=1 turns
// them off and on again by turns, a few frames each, in the same scene, and logs the card's time with and without
// (FPS_AB). Read by the recording threads; only changed on the frame's own thread, before it hands anything out.

#include "omsi/logger.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace omsi::gfx::dx12 {

enum FpsSwitch : int {
    kFpsTwins,       // glass, paint and materials that glow drawn with short pixel shaders of their own
    kFpsSwitchCount
};

class FpsSwitches {
public:
    static constexpr int kSlots = 8; // (at least the frames in flight)
    FpsSwitches() {
        for (int k = 0; k < kFpsSwitchCount; ++k) {
            const char* const e = std::getenv(info(k).env);
            const bool set = e && *e && *e != '0';
            base_[k] = now_[k] = info(k).off_by_env ? !set : set;
        }
        const char* const e = std::getenv("FEDITOR_FPS_AB");
        ab_ = e && *e && *e != '0';
    }
    [[nodiscard]] bool on(FpsSwitch k) const { return now_[k]; }
    [[nodiscard]] bool chosen(FpsSwitch k) const { return base_[k]; } // (what the environment says, comparing or not)
    [[nodiscard]] bool comparing() const { return ab_; }

    // the slot's last picture took this long; full = it was drawn, not kept from before
    void measured(unsigned slot, double gpu_ms, bool full) {
        if (!ab_ || slot >= kSlots) return;
        Mark& m = marks_[slot];
        if (full && m.k == k_ && m.k >= 0 && gpu_ms > 0.0) ms_[m.on ? 1 : 0].push_back(static_cast<float>(gpu_ms));
        m.k = -1;
    }
    // a picture is about to be recorded into this slot
    void begin(unsigned slot) {
        if (!ab_ || slot >= kSlots) return;
        if (++frame_ >= kBlock) {
            frame_ = 0;
            on_ = !on_;
            if (++blocks_ >= kBlocks) {
                report();
                blocks_ = 0;
                k_ = (k_ + 1) % kFpsSwitchCount;
                ms_[0].clear();
                ms_[1].clear();
            }
        }
        std::copy(base_, base_ + kFpsSwitchCount, now_);
        now_[k_] = on_;
        marks_[slot] = Mark{frame_ < kSettle ? -1 : k_, on_};
    }
    // which of them are on, for the log
    void say() const {
        std::string s = "FPS_SWITCHES";
        for (int k = 0; k < kFpsSwitchCount; ++k) s += std::string(" ") + info(k).name + "=" + (base_[k] ? "1" : "0") + "(" + info(k).env + ")";
        omsi::log::info(s + (ab_ ? " comparing" : ""));
    }

private:
    struct Info {
        const char* name;
        const char* env;
        bool off_by_env; // the variable turns it off (else: on)
    };
    static const Info& info(int k) {
        static constexpr Info all[kFpsSwitchCount] = {{"twins", "FEDITOR_NO_SHADER_TWINS", true}};
        return all[k];
    }
    struct Mark {
        int k = -1; // the switch it is a sample of, -1: of none
        bool on = false;
    };
    static constexpr int kBlock = 24, kSettle = 4, kBlocks = 24; // (24 frames each way, 12 times: ~9 s a switch at 60 fps)

    void report() {
        double mean[2]{}, slow[2]{};
        for (int s = 0; s < 2; ++s) {
            auto& v = ms_[s];
            if (v.size() < 60) return; // (a kept picture most of the time: nothing to compare)
            for (const float x : v) mean[s] += x;
            mean[s] /= static_cast<double>(v.size());
            const std::size_t at = v.size() * 95 / 100;
            std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(at), v.end());
            slow[s] = v[at];
        }
        char b[240];
        std::snprintf(b, sizeof(b), "FPS_AB %s gpu_ms off=%.2f on=%.2f saves=%.2f (%.1f%%) p95 off=%.2f on=%.2f frames=%zu/%zu", info(k_).name,
                      mean[0], mean[1], mean[0] - mean[1], 100.0 * (mean[0] - mean[1]) / (std::max)(mean[0], 0.01), slow[0], slow[1],
                      ms_[0].size(), ms_[1].size());
        omsi::log::info(b);
    }

    bool base_[kFpsSwitchCount]{}, now_[kFpsSwitchCount]{};
    bool ab_ = false, on_ = false;
    int k_ = 0, frame_ = 0, blocks_ = 0;
    Mark marks_[kSlots];
    std::vector<float> ms_[2]; // [0] off, [1] on
};

} // namespace omsi::gfx::dx12
