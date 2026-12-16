#pragma once
// Laying a spline over the spline(s) under it ("alinear a la spline de abajo"): the start where the cursor
// is on the road below, the same heading and a radius that follows the road at that lateral offset (as a
// path does: R - offset), and the heights - start, gradients, delta H and cant - fitted so that the body
// rides a set clearance above the road's deck all the way and never dips into it. When one spline cannot
// follow the road closely enough (the road changes radius / gradient at a joint, or the angle is free),
// the result is several parts chained one after the other.

#include "omsi/map_types.hpp"
#include "omsi/spline_types.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace omsi::editor {

// A spline whose deck may lie under the one being laid: its instance (copied) and the top of its profile.
struct ConformBase {
    map::SplineInst sp;
    std::vector<std::pair<float, float>> surf; // (profile lateral before mirror, top z), by lateral
    float umin = 0.f, umax = 0.f;               // the profile's lateral extent
    float bx = 0.f, by = 0.f, br = 0.f;         // a circle round the whole spline (quick rejection)
    float zlo = 0.f, zhi = 0.f;                 // the deck's height range (ray march bounds)
};
[[nodiscard]] std::optional<ConformBase> make_conform_base(const map::SplineInst& sp, const spline::SplineDefinition& def);

// The spline being laid: its profile's lateral extent and its lowest point (relative to the centre line).
struct ConformTop {
    float umin = -0.1f, umax = 0.1f;
    float zmin = 0.f;
};
[[nodiscard]] ConformTop conform_top_from_def(const spline::SplineDefinition& def);

// The bases near a point (the caller's spatial lookup) and one by id (to walk a road's chain).
struct ConformWorld {
    std::function<void(float x, float y, std::vector<const ConformBase*>& out)> nearby;
    std::function<const ConformBase*(std::int32_t id)> by_id;
};

struct SurfaceHit {
    const ConformBase* base = nullptr;
    float along = 0.f;    // on the base
    float lat_world = 0.f; // lateral as laid (after the base's mirror), + = right of its heading
    float z = 0.f;        // the deck's top there
};
// Along (metres from the start) of the point of `s` nearest to (x, y) (exact for straight / arc splines).
[[nodiscard]] float project_along(const map::SplineInst& s, float x, float y);
// The highest deck under (x, y) among the bases near it.
[[nodiscard]] std::optional<SurfaceHit> surface_under(float x, float y, const ConformWorld& w);
// Where a ray (from the camera) meets the decks: a few fixed-point steps from the ground plane hit.
[[nodiscard]] std::optional<SurfaceHit> ray_surface_hit(float ox, float oy, float oz, float dx, float dy, float dz,
                                                        float ground_x, float ground_y, const ConformWorld& w);

struct ConformOptions {
    bool align_rotation = true; // heading and radius from the road (else the spline keeps its own)
    bool align_radius = true;   // with a free heading: still the road's radius (at the lateral offset)
    bool same_start = false;    // start where the road starts (only the lateral offset is free)
    bool to_end = false;        // length up to where the road ends
    float clearance = 0.01f;    // body above the deck (m)
    float tolerance = 0.04f;    // a part is cut in two when it strays further from the deck than this (m)
    float merge_xy = 0.05f;     // road splines laid along by one arc within this (m) make one part
    int max_parts = 8;
};

struct ConformReport {
    bool ok = false;
    std::int32_t base_id = 0;
    float along = 0.f, lateral = 0.f;
    float max_err = 0.f;     // worst gap / overlap left by the fit (m)
    float penetration = 0.f; // worst dip into the deck (m), 0 when none
    int parts = 1;
};

// Live (while G moves the spline): the spline laid in one piece at the cursor's point on the road. `cx, cy`
// is that point (world). Returns false (spline untouched) when there is no road under it.
bool conform_single(map::SplineInst& top, const ConformTop& ti, float cx, float cy, const ConformWorld& w,
                    const ConformOptions& opt, ConformReport* rep = nullptr);

// On release: the parts (one or more, chained) that follow the road(s) within the tolerance. `top` is the
// spline as conform_single left it; parts[0] keeps its id, the others have id 0 (the caller numbers them).
// prev_id of parts[0] / next_id of the last are top's.
[[nodiscard]] std::vector<map::SplineInst> conform_parts(const map::SplineInst& top, const ConformTop& ti,
                                                         const ConformWorld& w, const ConformOptions& opt,
                                                         ConformReport* rep = nullptr);

// Heights only (any surface): start z (unless kept), gradients, delta H and (optionally) cant fitted to the
// surface under the spline, `clearance` above it, never below it where the surface was found. The heading,
// radius and length stay. Returns the worst gap left, or nullopt when too little surface was found.
struct HeightFitOptions {
    bool keep_start_z = false;
    bool fit_cant = true;
    std::optional<float> fixed_cant_start; // (percent) a part following another keeps its cant at the joint
    std::optional<float> fixed_start_grad; // (percent) the gradient the spline before ends with: no kink at the joint
    float clearance = 0.01f;
    int samples_per_m = 4;
    // How rough the samples are (metres): rays on a mesh (kerbs, triangles, ...) give a few mm either way. A
    // sample this much under the body is let be; pushing the body over every one of them made it bulge between
    // the two or three that ended up weighing everything (the "waves").
    float noise = 0.f;
};
struct HeightFitResult {
    float max_err = 0.f;
    float penetration = 0.f;
};
[[nodiscard]] std::optional<HeightFitResult> fit_heights(map::SplineInst& s, const ConformTop& ti,
                                                         const std::function<std::optional<float>(float, float)>& surface,
                                                         const HeightFitOptions& opt);

} // namespace omsi::editor
