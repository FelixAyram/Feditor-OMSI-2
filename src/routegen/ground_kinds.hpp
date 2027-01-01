#pragma once
// What the ground is made of, point by point, as the aerial and the map tell it: the decisions of Gen::paint_ground
// (route_map_gen_ground.inc.cpp), by themselves so that they can be tried.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen::soil {

enum Kind : std::uint8_t { kUnknown, kGrass, kPaving, kEarthy, kDry, kBed, kCars, kBrick, kLeafy, kStone, kSand, kBrush, kKinds };

struct Seen { // a point of the photo, its haze taken off
    Rgb c;
    float light = 0;    // the mean of the three
    float uneven = 0;   // how much that changes over 5 m, by its mean: a roof does, bare earth does not
    bool plant = false; // Greenery::lawn
};
struct Place { // and what else is known of it
    int area = -1;         // Area::kind there, -1: nothing is mapped
    bool town = false;     // among houses, or streets as close as in a town
    bool loose = false;    // the houses stand each in its garden
    bool tended = false;   // a park, a square, a pitch, graves: somebody mows there
    bool scrub = false;    // mapped as scrub or heath
    bool red_soil = false; // (red_soils)
    bool shore = false;    // open water within 40 m, without a quay
    bool kerb = false;     // a street that is made is within 4 m
    float slope = 0;       // of the land itself, 1: 45 degrees
};

// Where the bare earth is red (laterite): Africa south of the Sahara, the south of Asia, Brazil and what lies round it, the
// north of Australia. Elsewhere that colour is brick dust or roof tiles.
[[nodiscard]] inline bool red_soils(double lat, double lon) {
    if (lon > -18 && lon < 52 && lat < 15 && lat > -30) return true;
    if (lon > 68 && lon < 110 && lat < 24 && lat > -11) return !(lat > 18 && lon < 72);
    if (lon > -62 && lon < -34 && lat < 6 && lat > -30) return true; // (Misiones and Paraguay too; the pampa and the Andes not)
    return lon > 113 && lon < 150 && lat < -10 && lat > -27;
}

// How the plants of a place look on its photos, and what the ground's pictures are painted with for that.
struct Greens {
    bool known = false;
    Rgb lawn{108, 128, 66}, brush{60, 80, 42};
    float dark = 0; // what grows is tall under this, in the photo's own light; 0: it cannot be told
};
// lawn, leaves: points of them, clear of haze; grey: how light its grey things are (streets, roofs: it tells how the photo
// was exposed). Half from the photo and half as it always was: a season or a cast must not tint a whole map.
[[nodiscard]] inline Greens greens_of(const std::vector<Rgb>& lawn, const std::vector<Rgb>& leaves, std::vector<float> grey) {
    constexpr std::size_t kFew = 500;
    const Greens was;
    Greens o;
    const auto middle = [](std::vector<float>& v) {
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    const auto usual = [&](const std::vector<Rgb>& v) {
        std::vector<float> r, g, b;
        for (const auto& c : v) r.push_back(c.r), g.push_back(c.g), b.push_back(c.b);
        return Rgb{middle(r), middle(g), middle(b)};
    };
    const float shown = grey.size() >= kFew ? (std::clamp)(125.f / (std::max)(middle(grey), 1.f), 1.f, 1.7f) : 1.2f;
    const auto mix = [&](Rgb seen, Rgb old) {
        const auto one = [&](float s, float w) { return w * (std::clamp)(0.42f + 0.58f * s * shown / w, 0.55f, 1.10f); };
        Rgb c{one(seen.r, old.r), one(seen.g, old.g), one(seen.b, old.b)};
        c.r = (std::min)(c.r, c.g * 1.04f), c.b = (std::min)(c.b, c.g * 0.74f); // (it stays grass)
        return c;
    };
    if (lawn.size() < kFew && leaves.size() < kFew) return o;
    o.known = true;
    const Rgb a = lawn.size() >= kFew ? usual(lawn) : Rgb{}, b = leaves.size() >= kFew ? usual(leaves) : Rgb{};
    if (lawn.size() >= kFew) o.lawn = mix(a, was.lawn);
    if (leaves.size() >= kFew) o.brush = mix(b, was.brush);
    if (lawn.size() < kFew) o.lawn = {o.brush.r * 1.45f, o.brush.g * 1.40f, o.brush.b * 1.35f};
    if (leaves.size() < kFew) o.brush = {o.lawn.r * 0.60f, o.lawn.g * 0.64f, o.lawn.b * 0.64f};
    // (a thicket is always the darker of the two, whatever the photo's sun did)
    const float over = (o.brush.r + o.brush.g + o.brush.b) / (0.74f * (o.lawn.r + o.lawn.g + o.lawn.b));
    if (over > 1) o.brush = {o.brush.r / over, o.brush.g / over, o.brush.b / over};
    if (lawn.size() >= kFew && leaves.size() >= kFew) {
        const float x = (a.r + a.g + a.b) / 3.f, y = (b.r + b.g + b.b) / 3.f;
        o.dark = x > y ? y + 0.45f * (x - y) : y;
    }
    return o;
}

[[nodiscard]] inline bool wide_open(const Place& p) { return (p.area >= 2 && p.area != 5) || (p.area < 0 && !p.town); }
// nobody mows it: open country, scrub, and any slope that is no park
[[nodiscard]] inline bool wild(const Place& p) { return !p.tended && p.area != 3 && p.area != 5 && p.area != 6 && (p.scrub || p.slope > 0.30f || (p.area < 0 && !p.town)); }

// What a point that is seen is, neither a house nor water nor under leaves. kUnknown: as what lies round it.
[[nodiscard]] inline Kind kind_of_ground(const Seen& s, const Place& p, const Greens& g) {
    const Rgb c = s.c;
    const float l = s.light;
    const bool wide = wide_open(p);
    const bool red = c.r > c.g * 1.38f && c.r > c.b * 1.6f && l > 55.f, brown = c.r > c.b * 1.25f && c.r >= c.g * 1.02f && l > 40.f;
    const bool soil = red && p.red_soil, brick = red && !soil;
    // yellow, neither grey nor the red of bare earth: grass without rain (the fields' too)
    const bool dry = l > 60.f && l < 200.f && c.r <= c.g * 1.10f && c.r > c.g * 0.93f && c.g > c.b * 1.22f;
    if (p.area == 5) return s.plant ? kGrass : soil ? kEarthy : kCars;
    if (s.plant) return p.scrub || (wild(p) && g.dark > 0 && l < g.dark) ? kBrush : kGrass;
    Kind q;
    if (dry && (wide || s.uneven < 0.12f)) q = kDry;
    else if (soil) q = wide || s.uneven < 0.16f ? kEarthy : kPaving; // (rusty roofs nobody has drawn are that red too, but not even)
    else if (wide) q = brick ? kBrick : brown && l < 65.f && p.area != 3 ? kUnknown : brown || (p.area == 3 && l < 95.f) ? kEarthy : l > 95.f || p.area < 0 ? kPaving : kUnknown; // (bare branches; a square's paths)
    else q = brown && !brick && c.r < c.g * 1.25f && s.uneven < 0.12f ? kEarthy : kPaving;
    // a beach nobody has mapped: pale, even, yellowish, down to open water that has no quay
    if (p.shore && p.area < 0 && l > 105.f && s.uneven < 0.10f && c.r > c.b * 1.16f && c.r < c.g * 1.2f) return kSand;
    if (q != kPaving) return q;
    // nobody paves a slope: rock and scree, or what grows in its own shade
    if (p.slope > 0.55f && p.area != 6) return l > 92.f ? kStone : l > 60.f && c.r > c.b * 1.06f ? kDry : p.tended ? kGrass : kBrush;
    if (p.town && p.loose && l < 165.f && c.r > c.b * 1.07f) q = l < 75.f ? kGrass : kDry; // (a garden's; what is grey there is paved)
    else if (p.area < 0 && !p.town && c.r > c.b * 1.06f) q = l < 75.f ? kGrass : l < 150.f ? kDry : kEarthy; // (a field nobody has mapped, ploughed or mown)
    return q;
}

// Leaves the haze or the lens has taken the green out of: dark, uneven, a shade greener than the grey of a street or a roof.
[[nodiscard]] inline bool dull_leaves(const Seen& s) {
    return !s.plant && s.light >= 12.f && s.light < 70.f && s.uneven > 0.15f && s.c.g > s.c.r * 1.04f && s.c.g > s.c.b * 1.02f;
}
// The ground under leaves. closed: how much of the 17 m round it is leaves. A tree in a street or a park stands on what is
// round it (kUnknown); where they close over a slope or open country it is a thicket, over a yard among the houses grass:
// the paving beside it ends there.
[[nodiscard]] inline Kind under_leaves(const Place& p, float closed) {
    if (p.scrub) return kBrush;
    if (p.tended) return p.slope > 0.35f && closed > 0.80f ? kBrush : kUnknown;
    if (wild(p) && closed > (p.slope > 0.30f ? 0.45f : 0.62f)) return kBrush;
    if (!p.town || p.kerb || closed <= 0.33f) return kUnknown;
    return closed > 0.80f && p.slope > 0.12f ? kBrush : kGrass;
}
// What looks paved among the houses, with leaves round it: the gaps between the trees, their shade, a yard's worn grass.
[[nodiscard]] inline Kind among_leaves(const Seen& s, const Place& p, float closed) {
    const Rgb c = s.c;
    if (!p.town || p.kerb) return kPaving;
    if (closed > 0.22f && s.light < 120.f && c.g > c.r * 1.06f && c.g > c.b * 1.03f) return kGrass;
    if (closed > 0.50f && s.light < 80.f) return under_leaves(p, closed);
    return closed > 0.12f && s.light > 60.f && s.light < 170.f && c.r > c.b * 1.18f && c.r < c.g * 1.22f ? kDry : kPaving;
}

// What lies on the bed of a river or a lake, and on what stands out of it when the water is low. above: the ground over the
// water, m; soft: -0.5..0.5, changing over some 10 m; told: the photo has something else there than the water itself.
struct Bank {
    float above = 0, soft = 0;
    bool beach = false; // it is by the sea, or sand is mapped there
    bool told = false;
    bool leaves = false; // Greenery::crown
};
[[nodiscard]] inline Kind kind_of_bank(const Seen& s, const Bank& b, const Place& p) {
    if (b.above < 0.25f) return b.beach ? kSand : kEarthy;
    if (b.told && (s.plant || b.leaves)) return b.above > 0.8f && (b.leaves || b.soft > 0) ? kBrush : kGrass;
    if (b.beach) return kSand;
    if (b.told) {
        const Rgb c = s.c;
        if (c.r > c.b * 1.18f && c.r >= c.g * 0.98f) return s.uneven > 0.16f && s.light > 110.f ? kStone : kEarthy;
        if (s.light > 60.f && std::fabs(c.r - c.b) < 0.18f * (std::max)(c.r, 1.f)) return s.uneven < 0.05f && s.light > 95.f && p.slope < 0.2f ? kPaving : kStone; // (gravel; a quay's slab)
    }
    // the photo was taken with the water high: as the floods leave a bank, mud below, then stones, then what grows on them
    const float z = b.above + b.soft * 3.0f;
    return z < 0.9f ? kEarthy : z < 2.4f ? kStone : z < 3.6f ? (b.soft > 0.1f ? kStone : kDry) : z < 5.5f ? kGrass : kBrush;
}

} // namespace omsi::routegen::soil
