#pragma once
// Traffic lights' posts of one crossing that would stand nearly in the same place (two streets that meet at a sharp angle): one post
// with both heads on it, and none brought beside another by moving it to where the photo has it. Pure.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "omsi/junction_gen.hpp"

namespace omsi::editor {

constexpr float kPostsApart = 1.f; // m: nearer than this they are one

[[nodiscard]] inline bool posts_meet(const JunctionPole& a, const JunctionPole& b) {
    return a.host < 0 && b.host < 0 && std::hypot(a.x - b.x, a.y - b.y) < kPostsApart && std::fabs(a.z - b.z) < 0.6f;
}

// The vehicles' heads, before the walkers' ones look for a mast. One with an arm over the road keeps its post.
inline void share_posts(std::vector<JunctionPole>& p) {
    for (std::size_t i = 0; i < p.size(); ++i)
        for (std::size_t j = 0; j < i; ++j) {
            if (p[i].kind != 0 || p[j].kind != 0 || !posts_meet(p[i], p[j])) continue;
            const bool arm_i = p[i].beam != 0 || p[i].over_light >= 0, arm_j = p[j].beam != 0 || p[j].over_light >= 0;
            if (p[i].over_light >= 0 && p[j].over_light >= 0) continue; // (each its own arrow over its lane)
            const std::size_t host = arm_i && (!arm_j || p[i].over_light >= 0) ? i : j, guest = host == i ? j : i;
            for (auto& q : p)
                if (q.host == static_cast<int>(guest)) q.host = static_cast<int>(host);
            p[guest].host = static_cast<int>(host);
            if (p[i].host >= 0) break;
        }
    for (auto& q : p) // (the mast is 0.32 m behind its head: the other one before it too, the way it looks)
        if (q.kind == 0 && q.host >= 0) {
            const auto& h = p[static_cast<std::size_t>(q.host)];
            constexpr float deg = 0.0174532925f, back = 0.32f;
            q.x = h.x + (std::sin(q.heading_deg * deg) - std::sin(h.heading_deg * deg)) * back;
            q.y = h.y + (std::cos(q.heading_deg * deg) - std::cos(h.heading_deg * deg)) * back;
            q.z = h.z, q.beam = 0;
        }
}

// How high those heads hang: as the one that was there, over it where both look much the same way
inline void stack_heads(std::vector<JunctionPole>& p) {
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (p[i].kind != 0 || p[i].host < 0) continue;
        int under = 0;
        for (std::size_t j = 0; j < p.size(); ++j)
            if (p[j].kind == 0 && (static_cast<int>(j) == p[i].host || (j < i && p[j].host == p[i].host)) && std::fabs(std::remainder(p[j].heading_deg - p[i].heading_deg, 360.f)) < 60.f) ++under;
        p[i].head_h = 2.95f + 0.95f * static_cast<float>(under);
    }
}

// was: the poles before some were moved (opts says which): those that came too near another go back, with what hangs on them
inline void keep_apart(std::vector<JunctionPole>& now, const std::vector<JunctionPole>& was, std::vector<JunctionParams::PoleOpt>& opts) {
    for (bool again = true; again;) {
        again = false;
        for (std::size_t i = 0; i < now.size() && i < was.size() && i < opts.size(); ++i) {
            if (!opts[i].moved) continue;
            bool meets = false;
            for (std::size_t j = 0; j < now.size() && !meets; ++j) meets = j != i && posts_meet(now[i], now[j]);
            if (!meets) continue;
            for (std::size_t j = 0; j < now.size() && j < was.size(); ++j)
                if (j == i || now[j].host == static_cast<int>(i)) now[j].x = was[j].x, now[j].y = was[j].y;
            opts[i] = {};
            again = true;
        }
    }
}

} // namespace omsi::editor
