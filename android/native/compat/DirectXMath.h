#pragma once
// The few functions of DirectXMath that map_attachment.cpp and mesh_animator.cpp use, for builds without the Windows SDK.
// Row vectors (v * M), rotations as Direct3D has them. Written for Feditor; no code of DirectXMath is in it.
#include <cmath>

namespace DirectX {

struct XMFLOAT4X4 {
    union {
        struct {
            float _11, _12, _13, _14, _21, _22, _23, _24, _31, _32, _33, _34, _41, _42, _43, _44;
        };
        float m[4][4];
    };
};
struct XMVECTOR {
    float x = 0.f, y = 0.f, z = 0.f, w = 0.f;
};
struct XMMATRIX {
    float m[4][4]{};
};

inline XMMATRIX XMMatrixIdentity() {
    XMMATRIX r;
    for (int i = 0; i < 4; ++i) r.m[i][i] = 1.f;
    return r;
}
inline XMMATRIX operator*(const XMMATRIX& a, const XMMATRIX& b) {
    XMMATRIX r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}
inline XMMATRIX XMMatrixTranspose(const XMMATRIX& a) {
    XMMATRIX r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) r.m[i][j] = a.m[j][i];
    return r;
}
inline XMMATRIX XMMatrixTranslation(float x, float y, float z) {
    XMMATRIX r = XMMatrixIdentity();
    r.m[3][0] = x, r.m[3][1] = y, r.m[3][2] = z;
    return r;
}
inline XMVECTOR XMVectorSet(float x, float y, float z, float w) { return {x, y, z, w}; }
inline XMVECTOR XMVector3Normalize(const XMVECTOR& v) {
    const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return l > 0.f ? XMVECTOR{v.x / l, v.y / l, v.z / l, v.w / l} : XMVECTOR{};
}
// (the axis is taken as a unit one's direction, as in the original)
inline XMMATRIX XMMatrixRotationAxis(const XMVECTOR& axis, float a) {
    const XMVECTOR n = XMVector3Normalize(axis);
    const float s = std::sin(a), c = std::cos(a), t = 1.f - c;
    XMMATRIX r = XMMatrixIdentity();
    r.m[0][0] = t * n.x * n.x + c, r.m[0][1] = t * n.x * n.y + s * n.z, r.m[0][2] = t * n.x * n.z - s * n.y;
    r.m[1][0] = t * n.x * n.y - s * n.z, r.m[1][1] = t * n.y * n.y + c, r.m[1][2] = t * n.y * n.z + s * n.x;
    r.m[2][0] = t * n.x * n.z + s * n.y, r.m[2][1] = t * n.y * n.z - s * n.x, r.m[2][2] = t * n.z * n.z + c;
    return r;
}
inline XMMATRIX XMMatrixRotationX(float a) { return XMMatrixRotationAxis({1, 0, 0, 0}, a); }
inline XMMATRIX XMMatrixRotationY(float a) { return XMMatrixRotationAxis({0, 1, 0, 0}, a); }
inline XMMATRIX XMMatrixRotationZ(float a) { return XMMatrixRotationAxis({0, 0, 1, 0}, a); }
inline void XMStoreFloat4x4(XMFLOAT4X4* out, const XMMATRIX& a) {
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out->m[i][j] = a.m[i][j];
}

} // namespace DirectX
