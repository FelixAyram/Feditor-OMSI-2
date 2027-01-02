#pragma once
// Places as the drawing takes them: row vectors (v * M), x east, y north, z up, metres.
#include "omsi/map_types.hpp"

#include <DirectXMath.h>
#include <cmath>
#include <cstring>

namespace feditor {
inline constexpr float k_deg = 3.14159265f / 180.f;
struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
    V3 cross(const V3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    float len() const { return std::sqrt(dot(*this)); }
    V3 unit() const {
        const float l = len();
        return l > 1e-9f ? *this * (1.f / l) : V3{0, 0, 1};
    }
};
using Mat = DirectX::XMMATRIX;
// (the map's angles: heading, pitch and bank in degrees, as omsi_object_rotation_matrix of the PC)
inline Mat object_rotation(float yaw, float pitch, float bank) {
    return DirectX::XMMatrixRotationY(-bank * k_deg) * DirectX::XMMatrixRotationX(-pitch * k_deg) * DirectX::XMMatrixRotationZ(-yaw * k_deg);
}
inline V3 origin_of(const Mat& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }
inline void set_origin(Mat& m, const V3& v) { m.m[3][0] = v.x, m.m[3][1] = v.y, m.m[3][2] = v.z; }
inline V3 turn(const V3& v, const Mat& m) {
    return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0], v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1], v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2]};
}
inline V3 move(const V3& v, const Mat& m) { return turn(v, m) + origin_of(m); }
inline V3 move_back(const V3& v, const Mat& m) { // (a turned and moved thing's own frame)
    const V3 d = v - origin_of(m);
    return {d.x * m.m[0][0] + d.y * m.m[0][1] + d.z * m.m[0][2], d.x * m.m[1][0] + d.y * m.m[1][1] + d.z * m.m[1][2], d.x * m.m[2][0] + d.y * m.m[2][1] + d.z * m.m[2][2]};
}
inline void angles_of(const Mat& m, float& yaw, float& pitch, float& bank) {
    const float b = std::asin(std::fmax(-1.f, std::fmin(1.f, m.m[1][2])));
    yaw = std::atan2(-m.m[1][0], m.m[1][1]) / -k_deg;
    pitch = b / -k_deg;
    bank = std::atan2(-m.m[0][2], m.m[2][2]) / -k_deg;
}
// column-major 4x4 for OpenGL
struct M4 {
    float m[16]{};
    M4 operator*(const M4& b) const {
        M4 r;
        for (int c = 0; c < 4; ++c)
            for (int i = 0; i < 4; ++i)
                for (int k = 0; k < 4; ++k) r.m[c * 4 + i] += m[k * 4 + i] * b.m[c * 4 + k];
        return r;
    }
};
inline M4 perspective(float fov_y, float aspect, float zn, float zf) {
    M4 r;
    const float f = 1.f / std::tan(fov_y * 0.5f);
    r.m[0] = f / aspect, r.m[5] = f, r.m[10] = (zf + zn) / (zn - zf), r.m[11] = -1.f, r.m[14] = 2.f * zf * zn / (zn - zf);
    return r;
}
inline M4 look(const V3& dir, const V3& up) { // the eye is the origin: everything is drawn relative to it
    const V3 f = dir.unit(), s = f.cross(up).unit(), u = s.cross(f);
    M4 r;
    r.m[0] = s.x, r.m[4] = s.y, r.m[8] = s.z;
    r.m[1] = u.x, r.m[5] = u.y, r.m[9] = u.z;
    r.m[2] = -f.x, r.m[6] = -f.y, r.m[10] = -f.z;
    r.m[15] = 1.f;
    return r;
}
} // namespace feditor
