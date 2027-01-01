#pragma once
// A crossing's traffic lights: two streets that meet at a narrow angle put theirs a hand's breadth from each other. They stand on one
// post then, each head before it the way it looks. Off plain numbers: Gen::add_crossing puts them on the map.
#include <algorithm>
#include <cmath>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen {

struct LightHead {
    V2d at;             // the head's place
    double heading = 0; // the way it looks, degrees
    double high = 0;    // over the sidewalk
    int light = 0;
    int host = -1;      // it hangs on that one's post (an index of the same list); -2: none of ours, left as it is
    bool beam = false;  // its post has a beam over the road
};
struct LightStand {
    V2d at;
    double lift = 0;   // higher than it asked for
    bool post = true;  // a post of its own
    bool drop = false; // the same light is there already, looking the same way
};
constexpr double kBehind = 0.32; // the post is that far behind its head
constexpr double kOnePost = 1.0; // posts nearer than that are one

inline std::vector<LightStand> share_posts(const std::vector<LightHead>& v) {
    std::vector<LightStand> out(v.size());
    struct Post {
        V2d p;
        std::vector<std::size_t> heads;
    };
    std::vector<Post> posts;
    std::vector<int> on(v.size(), -1); // by head: its post
    std::vector<double> high(v.size(), 0);
    const auto hang = [&](std::size_t i, int post) { // before the post, over whoever looks that way already
        auto& q = posts[static_cast<std::size_t>(post)];
        auto& o = out[i];
        high[i] = v[i].high, on[i] = post;
        for (bool again = true; again;) {
            again = false;
            for (const std::size_t j : q.heads) {
                if (std::fabs(std::remainder(v[j].heading - v[i].heading, 360.0)) >= 60 || std::fabs(high[j] - high[i]) >= 0.8) continue;
                if (v[j].light == v[i].light) {
                    o.drop = true, o.post = false;
                    return;
                }
                high[i] = high[j] + 0.95, again = true;
            }
        }
        o.at = q.p + dir_of_heading(v[i].heading) * kBehind, o.lift = high[i] - v[i].high;
        q.heads.push_back(i);
    };
    for (std::size_t i = 0; i < v.size(); ++i) out[i].at = v[i].at;
    for (const bool beams : {true, false}) // (a post with a beam is the one that stays)
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (v[i].host != -1 || v[i].beam != beams) continue;
            const V2d p = v[i].at - dir_of_heading(v[i].heading) * kBehind;
            int best = -1;
            double least = kOnePost;
            for (std::size_t k = 0; k < posts.size(); ++k)
                if (const double d = len(posts[k].p - p); d < least) least = d, best = static_cast<int>(k);
            out[i].post = best < 0;
            if (best < 0) best = static_cast<int>(posts.size()), posts.push_back({p, {}});
            hang(i, best);
        }
    for (std::size_t i = 0; i < v.size(); ++i) { // those that hang on another's
        if (v[i].host == -1) continue;
        out[i].post = false;
        if (v[i].host >= 0 && static_cast<std::size_t>(v[i].host) < v.size() && on[static_cast<std::size_t>(v[i].host)] >= 0) hang(i, on[static_cast<std::size_t>(v[i].host)]);
    }
    return out;
}

} // namespace omsi::routegen
