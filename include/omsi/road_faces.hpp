#pragma once
// What a wheel finds of one road under or over a point, as Omsi.exe and openOMSI have it (build_spline_mesh,
// skewed_point, offset_point): its cant, its ends cut askew, and the drawn road itself.

#include "omsi/spline_types.hpp"

#include <algorithm>
#include <cmath>

namespace omsi::spline {

inline constexpr float kRoadSeam = 0.02f;    // (m) two roads whose ends came out this far apart are one road
inline constexpr float kRoadStretch = 0.35f; // (m) and this far past its ends a road goes on where no other one is

// [halfcantwidth] as Omsi.exe works it out: as far as the [heightprofile]s reach
[[nodiscard]] inline float road_half_cant(const SplineDefinition& def) {
    float w = 0.f;
    for (const auto& hp : def.height_profiles) w = (std::max)({w, -(std::min)(hp.left, hp.right), (std::max)(hp.left, hp.right)});
    return w;
}

// How far to either side there is something of it to stand on, and how far its askew ends reach along with that
[[nodiscard]] inline float road_half_width(const SplineDefinition& def) {
    float w = 0.f;
    for (const auto& hp : def.ground_profiles) w = (std::max)({w, std::fabs(hp.left), std::fabs(hp.right)});
    for (const auto& pr : def.profiles)
        for (const auto& p : pr) w = (std::max)(w, std::fabs(p.x));
    return w;
}
[[nodiscard]] inline float road_skew_reach(const map::SplineInst& sp, float half) {
    return half * (std::min)((std::max)(std::fabs(sp.skew_start), std::fabs(sp.skew_end)), 32.f);
}

enum RoadFace : int { kRoadFace = 0, kRoadWallTop = 1, kRoadDrawnOnly = 2 }; // (1: nothing to stand on)

// Every face of the road at (ex, ey): emit(height, inside, RoadFace). inside: what the .sli has there, not the bit it is
// stretched past its ends nor the shoulder, which count only where there is nothing else. terrain: the ground's height
// there. drawn: what is drawn of it counts too (what Omsi.exe asks), not only its height profile.
template <class Emit>
void road_faces(const map::SplineInst& sp, const SplineDefinition& def, float ex, float ey, float terrain, bool drawn, Emit&& emit) {
    constexpr float kShoulder = 0.6f;
    const float len = (std::max)(sp.length, 0.01f);
    // where along and across (the centre line goes on past both ends: an askew end reaches over them)
    const float rot = sp.heading_deg * 3.14159265f / 180.f, sn = std::sin(rot), cs = std::cos(rot);
    const float dx = ex - sp.position.x, dy = ey - sp.position.y;
    const float px = dx * cs - dy * sn, py = dx * sn + dy * cs;
    float along = py, ox = px;
    if (std::fabs(sp.radius) >= 1.e-6f) {
        const float r = sp.radius, from = std::hypot(r - px, py); // (from the bend's centre)
        along = r * std::atan2(py / r, 1.f - px / r);
        ox = r > 0.f ? r - from : from + r;
    }
    const float lat = sp.mirror ? -ox : ox;
    // the cross-section it is on: an end askew has each point of it shifted along by its skew
    float s = along;
    if (sp.skew_start != 0.f || sp.skew_end != 0.f) {
        const float k0 = std::clamp(sp.skew_start, -32.f, 32.f), k1 = std::clamp(sp.skew_end, -32.f, 32.f);
        const float d = 1.f + ox * (k1 - k0) / len;
        if (d > 0.05f) s = (along - ox * k0) / d;
    }
    if (!(s >= -kRoadStretch && s <= sp.length + kRoadStretch)) return;
    const bool inside = s >= -kRoadSeam && s <= sp.length + kRoadSeam;
    // (past its ends the height stays what it is there)
    const float at = along + std::clamp(s, 0.f, len) - s;
    const float base = evaluate_spline(sp, at, lat, 0.f, std::nullopt, true, road_half_cant(def)).z;
    float face[64];
    int kind[64];
    int n = 0;
    if (drawn)
        for (const auto& pr : def.profiles)
            for (std::size_t k = 1; k < pr.size(); ++k) {
                const auto &a = pr[k - 1], &b = pr[k];
                const float span = b.x - a.x, lo = (std::min)(a.x, b.x), hi = (std::max)(a.x, b.x);
                if (lat < lo - 0.005f || lat > hi + 0.005f) continue;
                if (hi - lo < 1.e-3f || std::fabs(b.z - a.z) > 3.18f * (hi - lo)) continue; // (a wall: nothing to stand on)
                const float h = a.z + (b.z - a.z) * std::clamp((lat - a.x) / span, 0.f, 1.f);
                if (n < 64) face[n] = h, kind[n++] = kRoadDrawnOnly;
            }
    bool any = n > 0;
    float edge_off = -1.e9f, edge_d = 0.f;
    for (const auto& hp : def.ground_profiles) {
        const float lo = (std::min)(hp.left, hp.right), hi = (std::max)(hp.left, hp.right);
        const float span = hi - lo, rise = std::fabs(hp.skew - hp.height);
        if (rise > 0.3f && rise > 1.8f * span) continue; // (the side of a wall)
        const auto h_at = [&](float l) {
            const float t = span > 1.e-5f ? (l - hp.left) / (hp.right - hp.left + 1.e-8f) : 0.f;
            return hp.height + (hp.skew - hp.height) * std::clamp(t, 0.f, 1.f);
        };
        if (span >= 1.e-3f && span < 0.6f && (std::min)(hp.height, hp.skew) >= 0.3f) { // (openOMSI's is_wall_top)
            if (lat >= lo - 0.005f && lat <= hi + 0.005f) {
                const float h = h_at(lat);
                for (int k = 0; k < n; ++k)
                    if (std::fabs(face[k] - h) < 0.05f) kind[k] = kRoadWallTop;
                if (inside) emit(base + h, true, kRoadWallTop);
            }
            continue;
        }
        if (lat >= lo - 0.05f && lat <= hi + 0.05f) {
            const float h = h_at(lat);
            any = true;
            bool seen = false; // (the road is drawn there, at about that height: what is seen counts)
            for (int k = 0; k < n; ++k)
                if (kind[k] != kRoadWallTop && std::fabs(face[k] - h) < 0.5f) seen = true, kind[k] = kRoadFace;
            if (!seen) emit(base + h, inside && lat >= lo - 0.005f && lat <= hi + 0.005f, kRoadFace);
        } else {
            const float d = lat < lo ? lo - lat : lat - hi;
            const float h = h_at(lat < lo ? lo : hi);
            if (d < kShoulder && h > edge_off) edge_off = h, edge_d = d;
        }
    }
    for (int k = 0; k < n; ++k)
        if (kind[k] != kRoadWallTop) emit(base + face[k], inside, kind[k]);
    if (!any && edge_off > -1.e8f) {
        // the shoulder down to the ground (a kerb or a low bank only: a bridge or an overhead wire has none)
        const float ez = base + edge_off;
        if (ez > terrain && ez - terrain < 1.f) emit(ez + (terrain - ez) * (edge_d / kShoulder), false, kRoadFace);
    }
}

} // namespace omsi::spline
