// The windows' rooms and the shape of walls and streets (window_finder.hpp, relief_finder.hpp, window_hlsl.inc,
// relief_hlsl.inc) without the editor: draws a small scene of textured rectangles with the very same shader code.
// (The rooms are the drawn ones here: assets/rooms/rooms.dds is not loaded.)
// window_interior_test <scene.txt> <out.ppm> <night 0..1> <seconds> [relief 0..1] [rooms 0/1]
//   tex <albedo.rgba> <w> <h> [<night.rgba> <w> <h>]     raw RGBA8, numbered from 0
//   quad <tex> <corner xyz> <along u xyz> <along v xyz> <u0 v0 u1 v1>
//   cam <xyz> <yaw> <pitch> <fov>  (degrees; yaw 0 looks along +y)    sun <xyz>    lamp <xyz>
#include "gfx/relief_finder.hpp"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

using Microsoft::WRL::ComPtr;
static const char* const kShared =
#include "gfx/dx12/o3d/window_rooms_hlsl.inc"
#include "gfx/dx12/o3d/window_hlsl.inc"
#include "gfx/dx12/o3d/relief_hlsl.inc"
    ;
static const char* const kScene = R"(
Texture2D gAlbedo : register(t0);
Texture2D gNormalMap : register(t4);
Texture2D gDetailMap : register(t5);
Texture2D gDetailNormal : register(t6);
SamplerState gSampler : register(s0);
cbuffer C : register(b0) {
    float gNightBlend, gTime, gAmbientScale, gRelief;
    float4 gO, gU, gV, gUv, gN; // gO.w: 1 = has windows, gU.w: 1 = has a relief map
    float4 gEye, gRight, gUp, gFwd; // w: tan of half the view, x and y
    float4 gSun, gLamp[8];
};
#define gSunDir gSun.xyz
#define gSunColor (float3(1.15, 1.04, 0.88) * gSun.w)
void UvFrame(float3 N, float3 dp1, float3 dp2, float2 dx, float2 dy, out float3 T, out float3 B) {
    const float3 r1 = cross(dp2, N), r2 = cross(N, dp1);
    const float det = dot(dp1, r1);
    const float k = abs(det) > 1e-20 ? 1.0 / det : 0.0;
    T = (r1 * dx.x + r2 * dy.x) * k;
    B = (r1 * dx.y + r2 * dy.y) * k;
}
)";
static const char* const kMain = R"(
struct V { float4 pos : SV_POSITION; float3 rel : TEXCOORD0; float2 uv : TEXCOORD1; float3 wp : TEXCOORD2; float z : TEXCOORD3; };
V vs(uint k : SV_VertexID) {
    const float2 c = float2(k == 1u || k == 2u || k == 4u ? 1.0 : 0.0, k == 2u || k == 4u || k == 5u ? 1.0 : 0.0);
    V o;
    o.wp = gO.xyz + gU.xyz * c.x + gV.xyz * c.y;
    o.rel = o.wp - gEye.xyz;
    o.uv = lerp(gUv.xy, gUv.zw, c);
    o.z = dot(o.rel, gFwd.xyz);
    o.pos = float4(dot(o.rel, gRight.xyz) / gRight.w, dot(o.rel, gUp.xyz) / gUp.w, 0.05, o.z);
    return o;
}
float3 Sky(float3 d) { return lerp(float3(0.70, 0.78, 0.86), float3(0.24, 0.42, 0.72), saturate(d.z * 1.6)) * lerp(1.0, 0.012, gNightBlend); }
float4 ps(V i) : SV_TARGET {
    const float2 dx = ddx(i.uv), dy = ddy(i.uv);
    const float3 rx = ddx(i.rel), ry = ddy(i.rel), Ng = gN.xyz, L = normalize(gSun.xyz);
    float2 uv = i.uv;
    float3 N = Ng;
    float sun = 1.0, ao = 1.0, pane = 0.0, paneK = 0.0;
    [branch] if (gU.w > 0.5 && gRelief > 0.0) {
        float3 T, B;
        UvFrame(Ng, rx, ry, dx, dy, T, B);
        uv = ReliefWalk(uv, dx, dy, Ng, T, B, i.rel, i.z, gRelief);
        sun = ReliefSun(uv, dx, dy, Ng, T, B, L, i.z, gRelief);
        N = normalize(Ng - ReliefSlope(uv, dx, dy, T, B, i.z, gRelief));
        const float4 m = gDetailNormal.SampleGrad(gSampler, uv, dx, dy);
        paneK = ReliefNear(i.z);
        ao = lerp(1.0, m.g, paneK);
        pane = m.a;
    }
    const float3 base = pow(abs(gAlbedo.SampleGrad(gSampler, uv, dx, dy).rgb), 1.0);
    float3 nm = gO.w > 0.5 ? gNormalMap.SampleGrad(gSampler, uv, dx, dy).rgb : 0.0;
    WinLook room = (WinLook)0;
    room.on = 1.0;
    room.nm = nm;
    [branch] if (gO.w > 1.5) room = WindowLook(uv, dx, dy, Ng, i.rel, rx, ry, i.wp, nm, i.z, pane, paneK);
    float3 lit = base * lerp(float3(0.22, 0.16, 0.12), float3(0.46, 0.53, 0.64), N.z * 0.5 + 0.5) * max(gAmbientScale, 0.10) * ao;
    lit += base * float3(1.15, 1.04, 0.88) * saturate(dot(N, L)) * sun * gSun.w;
    for (int k = 0; k < 8; ++k) {
        const float3 l = gLamp[k].xyz - i.wp;
        const float d2 = dot(l, l);
        lit += base * float3(1.0, 0.74, 0.42) * (gLamp[k].w * gNightBlend * 9.0 / (6.0 + d2)) * saturate(0.15 + 0.85 * dot(N, l) * rsqrt(d2)) * ao;
    }
    lit = lerp(lit, lit * 0.25 + room.day + room.sun * sun, room.k * 0.85);
    // the panes mirror a little of the sky
    const float3 r = reflect(normalize(i.rel), Ng);
    lit += Sky(r) * room.k * (0.04 + 0.5 * pow(1.0 - saturate(dot(Ng, -normalize(i.rel))), 4.0));
    lit += lerp(room.nm * 1.6 * room.on, room.glow, room.k) * gNightBlend;
    lit = lerp(lit, Sky(normalize(i.rel)), 1.0 - exp(-i.z * 0.004));
    return float4(lit / (1.0 + 0.22 * lit) * 1.12, 1.0);
}
)";
static std::vector<std::uint8_t> file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
#define OK(x) do { const HRESULT hr_ = (x); if (FAILED(hr_)) { std::printf("fail %s %08lx\n", #x, static_cast<unsigned long>(hr_)); return 1; } } while (0)

struct V3 { float x = 0, y = 0, z = 0; };
struct Quad { int tex; V3 o, u, v; float uv[4]; };
struct Tex { std::vector<std::uint8_t> a, n; int w = 0, h = 0, nw = 0, nh = 0; omsi::gfx::WindowMap map; omsi::gfx::ReliefMap rel; ComPtr<ID3D11ShaderResourceView> v[4]; };
struct Consts { float night, time, amb, relief, o[4], u[4], v[4], uv[4], n[4], eye[4], right[4], up[4], fwd[4], sun[4], lamp[8][4]; };

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    std::vector<Tex> tex;
    std::vector<Quad> quads;
    std::vector<V3> lamps;
    V3 cam, sun{0.5f, -0.4f, 0.7f};
    float yaw = 0, pitch = 0, fov = 60;
    std::ifstream in(argv[1]);
    for (std::string line; std::getline(in, line);) {
        std::istringstream l(line);
        std::string w;
        l >> w;
        const auto v3 = [&l] { V3 v; l >> v.x >> v.y >> v.z; return v; };
        if (w == "tex") {
            Tex t;
            std::string a, n;
            l >> a >> t.w >> t.h >> n >> t.nw >> t.nh;
            t.a = file(a);
            if (!n.empty()) t.n = file(n);
            if (t.a.size() < static_cast<std::size_t>(t.w) * t.h * 4u) { std::printf("bad %s\n", a.c_str()); return 2; }
            tex.push_back(std::move(t));
        } else if (w == "quad") {
            Quad q;
            l >> q.tex;
            q.o = v3(); q.u = v3(); q.v = v3();
            for (float& f : q.uv) l >> f;
            quads.push_back(q);
        } else if (w == "cam") { cam = v3(); l >> yaw >> pitch >> fov; }
        else if (w == "sun") sun = v3();
        else if (w == "lamp") lamps.push_back(v3());
    }
    const float relief = argc > 5 ? static_cast<float>(std::atof(argv[5])) : 1.f;
    const bool rooms = argc > 6 ? std::atoi(argv[6]) != 0 : true;

    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> cx;
    OK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &cx));
    const std::string src = std::string(kScene) + kShared + kMain;
    ComPtr<ID3DBlob> vb, pb, err;
    if (FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vb, &err)) ||
        FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &pb, &err))) {
        std::printf("%s\n", static_cast<const char*>(err->GetBufferPointer()));
        return 1;
    }
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    OK(dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs));
    OK(dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps));
    const auto make = [&](const std::uint8_t* d, int tw, int th, bool mips, ComPtr<ID3D11ShaderResourceView>& v) -> HRESULT {
        const D3D11_TEXTURE2D_DESC t{static_cast<UINT>(tw), static_cast<UINT>(th), mips ? 0u : 1u, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0u), 0, mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0u};
        ComPtr<ID3D11Texture2D> x;
        if (const HRESULT hr = dev->CreateTexture2D(&t, nullptr, &x); FAILED(hr)) return hr;
        cx->UpdateSubresource(x.Get(), 0, nullptr, d, static_cast<UINT>(tw) * 4, 0);
        const HRESULT hr = dev->CreateShaderResourceView(x.Get(), nullptr, &v);
        if (SUCCEEDED(hr) && mips) cx->GenerateMips(v.Get());
        return hr;
    };
    for (auto& t : tex) {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<omsi::gfx::WindowRect> r;
        if (!t.n.empty()) r = omsi::gfx::find_windows(t.n.data(), t.nw, t.nh, t.a.data(), t.w, t.h);
        t.map = omsi::gfx::window_map(r, t.nw, t.nh);
        t.rel = omsi::gfx::find_relief(t.a.data(), t.w, t.h, t.n.empty() ? nullptr : t.n.data(), t.nw, t.nh, r);
        std::printf("windows=%zu relief=%dx%d joints=%.2f ms=%.0f\n", r.size(), t.rel.width, t.rel.height, t.rel.joints,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        OK(make(t.a.data(), t.w, t.h, true, t.v[0]));
        if (!t.n.empty()) OK(make(t.n.data(), t.nw, t.nh, true, t.v[1]));
        if (t.map.width) OK(make(t.map.rgba.data(), static_cast<int>(t.map.width), static_cast<int>(t.map.height), false, t.v[2]));
        if (t.rel.width) OK(make(t.rel.rgba.data(), t.rel.width, t.rel.height, true, t.v[3]));
    }
    constexpr UINT W = 2560, H = 1440;
    D3D11_TEXTURE2D_DESC rd{W, H, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> rt, back;
    OK(dev->CreateTexture2D(&rd, nullptr, &rt));
    rd.Usage = D3D11_USAGE_STAGING; rd.BindFlags = 0; rd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    OK(dev->CreateTexture2D(&rd, nullptr, &back));
    ComPtr<ID3D11RenderTargetView> rv;
    OK(dev->CreateRenderTargetView(rt.Get(), nullptr, &rv));
    const D3D11_SAMPLER_DESC sd{D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 16, D3D11_COMPARISON_NEVER, {}, 0, 1000};
    ComPtr<ID3D11SamplerState> smp;
    OK(dev->CreateSamplerState(&sd, &smp));
    const D3D11_RASTERIZER_DESC rs{D3D11_FILL_SOLID, D3D11_CULL_NONE};
    ComPtr<ID3D11RasterizerState> ras;
    OK(dev->CreateRasterizerState(&rs, &ras));
    const D3D11_BUFFER_DESC bd{sizeof(Consts), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    ComPtr<ID3D11Buffer> cb;
    OK(dev->CreateBuffer(&bd, nullptr, &cb));

    Consts c{};
    c.night = static_cast<float>(std::atof(argv[3]));
    c.time = static_cast<float>(std::atof(argv[4]));
    c.amb = 1.f - 0.95f * c.night;
    c.relief = relief;
    const auto put = [](float (&d)[4], V3 v, float w) { d[0] = v.x; d[1] = v.y; d[2] = v.z; d[3] = w; };
    const float a = yaw * 0.0174533f, p = pitch * 0.0174533f, ty = std::tan(fov * 0.00872665f);
    const V3 f{std::sin(a) * std::cos(p), std::cos(a) * std::cos(p), std::sin(p)}, rg{std::cos(a), -std::sin(a), 0};
    const V3 u{-std::sin(a) * std::sin(p), -std::cos(a) * std::sin(p), std::cos(p)};
    put(c.eye, cam, 0); put(c.fwd, f, 0); put(c.right, rg, ty * W / H); put(c.up, u, ty);
    put(c.sun, sun, 1.f - c.night);
    for (std::size_t i = 0; i < lamps.size() && i < 8; ++i) put(c.lamp[i], lamps[i], 1.f);
    const float sky[4] = {0.52f - 0.51f * c.night, 0.64f - 0.63f * c.night, 0.80f - 0.785f * c.night, 1.f};
    cx->ClearRenderTargetView(rv.Get(), sky);
    const D3D11_VIEWPORT vp{0, 0, W, H, 0, 1};
    cx->OMSetRenderTargets(1, rv.GetAddressOf(), nullptr);
    cx->RSSetViewports(1, &vp);
    cx->RSSetState(ras.Get());
    cx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cx->VSSetShader(vs.Get(), nullptr, 0);
    cx->PSSetShader(ps.Get(), nullptr, 0);
    cx->VSSetConstantBuffers(0, 1, cb.GetAddressOf());
    cx->PSSetConstantBuffers(0, 1, cb.GetAddressOf());
    cx->PSSetSamplers(0, 1, smp.GetAddressOf());
    for (const auto& q : quads) { // (in the order of the file: the far ones first)
        const Tex& t = tex.at(static_cast<std::size_t>(q.tex));
        put(c.o, q.o, t.n.empty() ? 0.f : t.map.width && rooms ? 2.f : 1.f);
        put(c.u, q.u, t.rel.width ? 1.f : 0.f);
        put(c.v, q.v, 0);
        for (int i = 0; i < 4; ++i) c.uv[i] = q.uv[i];
        V3 n{q.u.y * q.v.z - q.u.z * q.v.y, q.u.z * q.v.x - q.u.x * q.v.z, q.u.x * q.v.y - q.u.y * q.v.x};
        float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (n.x * (cam.x - q.o.x) + n.y * (cam.y - q.o.y) + n.z * (cam.z - q.o.z) < 0) len = -len;
        put(c.n, {n.x / len, n.y / len, n.z / len}, 0);
        cx->UpdateSubresource(cb.Get(), 0, nullptr, &c, 0, 0);
        cx->PSSetShaderResources(0, 1, t.v[0].GetAddressOf());
        cx->PSSetShaderResources(4, 3, t.v[1].GetAddressOf());
        cx->Draw(6, 0);
    }
    cx->CopyResource(back.Get(), rt.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    OK(cx->Map(back.Get(), 0, D3D11_MAP_READ, 0, &m));
    std::ofstream o(argv[2], std::ios::binary);
    o << "P6\n" << W << ' ' << H << "\n255\n";
    std::vector<char> row(W * 3);
    for (UINT y = 0; y < H; ++y) {
        const auto* s = static_cast<const std::uint8_t*>(m.pData) + static_cast<std::size_t>(y) * m.RowPitch;
        for (UINT x = 0; x < W; ++x)
            for (int k = 0; k < 3; ++k) row[x * 3 + k] = static_cast<char>(s[x * 4 + k]);
        o.write(row.data(), static_cast<std::streamsize>(row.size()));
    }
    return 0;
}
