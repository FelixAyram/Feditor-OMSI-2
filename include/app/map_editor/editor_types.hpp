#pragma once

#include <cstdint>
#include <vector>

#include "omsi/map_types.hpp"

namespace omsi::app::map_editor {

struct EndMarker {
    std::size_t chunk = 0;
    bool is_path = false;
    std::int32_t owner_id = 0;
    bool is_start = true;
    bool from_object = false;
    int path_index = 0;
    float scale = 0.85f;
    std::int32_t tile_gx = 0;
    std::int32_t tile_gy = 0;
    bool alive = true;
};

struct PathRail {
    std::size_t chunk = 0;
    std::int32_t owner_id = 0;
    bool from_object = false;
    int path_index = 0;
    int path_typ = 0;
    int path_dir = 0;
    std::int32_t tile_gx = 0;
    std::int32_t tile_gy = 0;
    bool alive = true;
    // [PERF] Kept with the rail, so that nothing has to look its owner up again for every rail of every frame.
    bool has_xy = false; // ox / oy known
    float ox = 0.f;      // owner position (the visual radius test)
    float oy = 0.f;
    float bx = 0.f; // sphere around its mesh, with a margin (path picking: what the cursor cannot touch is skipped)
    float by = 0.f;
    float bz = 0.f;
    float br = -1.f;             // < 0: not known, never skipped
    std::uint32_t tt_gen = 0;    // Tracks & Trips: generation of the member set tt_member was looked up in
    std::uint8_t tt_member = 0;  // 1 = path of the selected track, 2 = of the selected station link
    bool tint_known = false;     // rule colour as last worked out, and the brush it was for
    std::uint64_t tint_sig = 0;
    float tint[4] = {1.f, 1.f, 1.f, 0.f};
};

struct PathEndpointPick {
    bool valid = false;
    std::int32_t owner_id = 0;
    bool from_object = false;
    int path_index = 0;
    bool is_start = true;
    float x = 0.f;
    float y = 0.f;
    float z = 0.f;
    float heading_deg = 0.f;
};

enum class EditMode {
    None,
    Grab,
    GrabLength,
    GrabHeight,
    Radius,
    Rotate,
    SplineFollow,
    NewGrab,
    NewFollow,
    NewScoFollow,
    TrimSpline,
    AttachPickParent,
    AttachPickSpline,
    CompleteSpline,
    PickSplineGrad,
    EditSplineGrad,
    Mesh
};

enum class AutofillAttach { ReplaceStart, AppendEnd, PrependStart };

enum class MarqueePhase { None, Select, Placing };
enum class MarqueeIntent { Clone, SelectOnly };

} // namespace omsi::app::map_editor
