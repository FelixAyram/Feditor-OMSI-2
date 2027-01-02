// OpenGL backend of HelloO3dRenderer (docs/GFX_BACKENDS.md, "opengl").
//
// The D3D12 renderer keeps all of its CPU-side state and resources (its device runs on WARP and never draws); every
// mesh / texture it uploads is mirrored into GL (gfx/gl/gl_mirror.hpp). This file draws the frame from that state:
// the same chunk list, visibility, culling, render phases and material flags as populate_command_list (draw.cpp),
// with a GLSL port of the main OMSI shader (sun + hemisphere ambient + night fill + fog + AgX tonemap).
// Not drawn here (yet): CSM shadows, water, sky dome / clouds, mirrors, coronas, light shafts, SMAA, point lights.
//
// The scene is drawn into an offscreen target (RGBA8 + 32-bit float depth, reverse-Z like D3D12) at
// `render_scale` of the window, then stretched to the window; the UI (ImGui) is drawn at full resolution on top.

#include "omsi/path_utf8.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/common/dx12_common.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "gfx/dx12/dx12_helpers.hpp"
#include "gfx/gl/gl_api.hpp"
#include "gfx/gl/gl_mirror.hpp"
#include "omsi/frustum.hpp"
#include "omsi/perf_profile.hpp"
#include "omsi/logger.hpp"
#include "ui/imgui_overlay.hpp"

#include <DirectXMath.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace omsi::gfx::dx12 {

using namespace omsi::gfx::gl;

namespace {

const char* kGlVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec2 aUv;
uniform mat4 uWorld;     // D3D row-vector world, memory as the D3D12 path keeps it (transposed)
uniform mat4 uViewProj;  // idem
uniform vec2 uUvOff;
uniform float uDz;       // fixed world-vertical draw offset of the ground layers (see vs_core in internal.hpp)
uniform int uClipFix;    // 1: no glClipControl -> map D3D depth [0,1] to GL [-1,1]
uniform vec3 uCamPos;
out vec3 vN;
out vec2 vUv;
out vec3 vW;
void main() {
    vec4 w = vec4(aPos, 1.0) * uWorld;
    vW = w.xyz;
    vec4 p = vec4(w.xyz + vec3(0.0, 0.0, uDz), 1.0) * uViewProj;
    if (uClipFix == 1) p.z = 2.0 * p.z - p.w;
    gl_Position = p;
    vN = aNrm * mat3(uWorld);
    vUv = aUv + uUvOff;
}
)";

const char* kGlFs = R"(#version 330 core
in vec3 vN;
in vec2 vUv;
in vec3 vW;
out vec4 oColor;
uniform sampler2D uTex;
uniform sampler2D uTrans;  // [matl_transmap]: its alpha is the transparency (the texture's own is the reflection mask)
uniform int uTransOn;
uniform int uAlphaMode;    // 0 opaque, 1 cutout, 2 blend
uniform float uAlphaRef;
uniform vec4 uHighlight;   // rgb tint, a = amount
uniform float uOpacity;
uniform int uMode;         // 0 lit, 4 fixed-lit (path rails / UI), 6 flat colour (wireframe / invert)
uniform vec4 uFlat;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform float uAmbient;
uniform float uNight;
uniform float uFog;
uniform vec3 uCamPos;
uniform int uVeg;
vec3 TonemapAgX(vec3 c) {
    c = max(c, 0.0);
    vec3 x = clamp(c / (1.0 + c * 0.85), 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}
void main() {
    if (uMode == 6) { oColor = uFlat; return; }
    vec4 albedo = texture(uTex, vUv);
    if (uTransOn == 1) albedo.a = texture(uTrans, vUv).a;
    if (uAlphaMode == 3 && albedo.a < 0.98) discard; // the solid part of a see-through material: writes depth
    if (uMode == 4) {
        vec3 col = albedo.rgb * 0.85;
        float amt = clamp(uHighlight.a, 0.0, 1.0);
        if (amt > 0.001) col = amt >= 0.99 ? mix(col, uHighlight.rgb, amt) : col * mix(vec3(1.0), uHighlight.rgb, amt);
        oColor = vec4(col, clamp(uOpacity, 0.0, 1.0));
        return;
    }
    if (uAlphaMode == 1 && albedo.a < uAlphaRef) discard;
    vec3 base = albedo.rgb;
    if (uAlphaMode == 0 && albedo.a < 0.05 && dot(base, vec3(1.0)) < 0.001) base = vec3(0.15, 0.15, 0.18);
    if (uHighlight.a > 0.001) base = mix(base, uHighlight.rgb, clamp(uHighlight.a, 0.0, 1.0) * 0.65);
    vec3 N = normalize(vN);
    vec3 Ngeom = N;
    if (uVeg == 1) N = normalize(mix(N, vec3(0.0, 0.0, 1.0), 0.55));
    float amb = max(uAmbient, 0.12);
    float hemi_t = clamp(N.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 hemi = mix(vec3(0.22, 0.16, 0.12), vec3(0.42, 0.50, 0.62), hemi_t);
    vec3 lit = base * hemi * amb;
    lit += base * vec3(0.40, 0.28, 0.20) * clamp(-N.z, 0.0, 1.0) * 0.35 * amb;
    vec3 L = normalize(uSunDir);
    lit += base * uSunColor * clamp(dot(N, L), 0.0, 1.0);
    if (uVeg != 1) lit += base * uSunColor * (0.14 * clamp(1.0 - abs(N.z) * 1.6, 0.0, 1.0) * (1.0 - clamp(dot(N, L) * 3.0, 0.0, 1.0)) * (1.0 - clamp(uNight * 2.0, 0.0, 1.0)));
    if (uVeg == 1) lit += base * uSunColor * clamp(dot(-Ngeom, L), 0.0, 1.0) * 0.5;
    if (uNight > 0.001) lit += base * vec3(0.12, 0.14, 0.19) * uNight * (0.30 + 0.20 * clamp(N.z, 0.0, 1.0));
    vec3 d = vW - uCamPos;
    float dist = length(d);
    float fog = clamp(1.0 - exp(-1.1e-6 * uFog * dist * dist), 0.0, 1.0);
    float sunAmount = clamp(dot(d / max(dist, 1e-4), L), 0.0, 1.0);
    vec3 fogRgb = mix(vec3(0.55, 0.64, 0.78), vec3(1.0, 0.9, 0.7), pow(sunAmount, 8.0)) * clamp(0.35 + uAmbient, 0.0, 1.0);
    lit = mix(lit, fogRgb, fog);
    lit = TonemapAgX(lit * 2.0);
    float cov = uAlphaMode == 2 ? clamp(albedo.a, 0.0, 1.0) : 1.0;
    oColor = vec4(lit, cov * clamp(uOpacity, 0.0, 1.0));
}
)";

// Sky: a vertical gradient between horizon and zenith (the D3D12 sky dome / clouds are not ported).
const char* kSkyVs = R"(#version 330 core
out vec2 vP;
void main() {
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vP = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";
const char* kSkyFs = R"(#version 330 core
in vec2 vP;
out vec4 oColor;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform float uHorizonY; // screen y of the horizon (-1..1)
void main() {
    float t = clamp((vP.y - uHorizonY) / max(1.0 - uHorizonY, 0.2), 0.0, 1.0);
    oColor = vec4(mix(uHorizon, uZenith, pow(t, 0.6)), 1.0);
}
)";

GLuint compile(GLenum type, const char* src) {
    const GLuint s = CreateShader(type);
    ShaderSource(s, 1, &src, nullptr);
    CompileShader(s);
    GLint ok = 0;
    GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        GetShaderInfoLog(s, sizeof(log), nullptr, log);
        omsi::log::error(std::string("GL shader compile: ") + log);
        DeleteShader(s);
        return 0;
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    const GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    const GLuint p = CreateProgram();
    AttachShader(p, v);
    AttachShader(p, f);
    BindAttribLocation(p, 0, "aPos");
    BindAttribLocation(p, 1, "aNrm");
    BindAttribLocation(p, 2, "aUv");
    LinkProgram(p);
    DeleteShader(v);
    DeleteShader(f);
    GLint ok = 0;
    GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        GetProgramInfoLog(p, sizeof(log), nullptr, log);
        omsi::log::error(std::string("GL program link: ") + log);
        DeleteProgram(p);
        return 0;
    }
    return p;
}

using PFN_wglCreateContextAttribsARB = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using PFN_wglSwapIntervalEXT = BOOL(WINAPI*)(int);

} // namespace

struct HelloO3dRenderer::GlState {
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HGLRC rc = nullptr;
    PFN_wglSwapIntervalEXT swap_interval = nullptr;
    int swap_interval_set = -1;
    bool clip_control = false;
    GLuint prog = 0, sky_prog = 0, empty_vao = 0, white = 0;
    struct {
        GLint world, view_proj, uv_off, dz, clip_fix, cam_pos, tex, alpha_mode, alpha_ref, highlight, opacity, mode,
            flat, sun_dir, sun_color, ambient, night, fog, cam_pos_fs, veg, trans, trans_on;
    } u{};
    GLint sky_zenith = -1, sky_horizon = -1, sky_horizon_y = -1;
    // offscreen scene target
    GLuint fbo = 0, color_rb = 0, depth_rb = 0;
    int fb_w = 0, fb_h = 0, fb_samples = 0;
    float render_scale = 1.f;
    bool render_scale_auto = true; // laptop profile: 0.75 from 900 px high (FEDITOR_RENDER_SCALE / set_render_scale: fixed)
    int msaa = 0;
    // GPU time (timer queries, read two frames later)
    GLuint queries[4]{};
    int query_i = 0;
    bool query_used[4]{};
    double gpu_ms = 0.0;
    // perf
    int frames = 0;
    double sum_cpu = 0, max_cpu = 0, sum_gpu = 0, sum_cull = 0, sum_draw = 0, sum_ui = 0, sum_swap = 0, sum_pump = 0;
    std::uint64_t sum_draws = 0, sum_visible = 0, sum_tris = 0;
    int frustum_mode = -1;
};

void HelloO3dRenderer::set_render_scale(float scale) {
    const float s = (std::clamp)(scale, 0.25f, 1.f);
    if (gl_) {
        gl_->render_scale = s;
        gl_->render_scale_auto = false;
    }
    if (impl_) {
        impl_->render_scale = s;
    }
}

float HelloO3dRenderer::render_scale() const {
    return gl_ ? gl_->render_scale : impl_ ? impl_->render_scale : 1.f;
}

bool HelloO3dRenderer::gl_initialize(HWND__* hwnd) {
    auto* g = new GlState{};
    g->hwnd = hwnd;
    g->dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 0; // (the scene has its own depth buffer in the offscreen target)
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int pf = ChoosePixelFormat(g->dc, &pfd);
    if (!pf || !SetPixelFormat(g->dc, pf, &pfd)) {
        omsi::log::error("GL: SetPixelFormat failed err=" + std::to_string(GetLastError()));
        ReleaseDC(hwnd, g->dc);
        delete g;
        return false;
    }
    HGLRC legacy = wglCreateContext(g->dc);
    if (!legacy || !wglMakeCurrent(g->dc, legacy)) {
        omsi::log::error("GL: wglCreateContext failed");
        if (legacy) wglDeleteContext(legacy);
        ReleaseDC(hwnd, g->dc);
        delete g;
        return false;
    }
    auto create_attribs =
        reinterpret_cast<PFN_wglCreateContextAttribsARB>(wglGetProcAddress("wglCreateContextAttribsARB"));
    if (create_attribs) {
        // 4.5 core first (glClipControl), then 3.3 core
        for (const int ver : {45, 43, 33}) {
            const int attribs[] = {0x2091 /*MAJOR*/, ver / 10, 0x2092 /*MINOR*/, ver % 10,
                                   0x9126 /*PROFILE_MASK*/, 0x1 /*CORE*/, 0};
            if (HGLRC rc = create_attribs(g->dc, nullptr, attribs)) {
                g->rc = rc;
                break;
            }
        }
    }
    wglMakeCurrent(nullptr, nullptr);
    if (g->rc) wglDeleteContext(legacy);
    else g->rc = legacy; // (no ARB_create_context: a legacy context, fine if it reaches GL 3.3)
    if (!wglMakeCurrent(g->dc, g->rc)) {
        omsi::log::error("GL: wglMakeCurrent failed");
        wglDeleteContext(g->rc);
        ReleaseDC(hwnd, g->dc);
        delete g;
        return false;
    }
    const char* missing = nullptr;
    if (!gl::load(&missing)) {
        omsi::log::error(std::string("GL: missing entry point ") + (missing ? missing : "?") +
                         " (OpenGL 3.3 needed)");
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(g->rc);
        ReleaseDC(hwnd, g->dc);
        delete g;
        return false;
    }
    g->swap_interval = reinterpret_cast<PFN_wglSwapIntervalEXT>(wglGetProcAddress("wglSwapIntervalEXT"));
    const auto* ver = reinterpret_cast<const char*>(GetString(GL_VERSION));
    const auto* ren = reinterpret_cast<const char*>(GetString(GL_RENDERER));
    const auto* ven = reinterpret_cast<const char*>(GetString(GL_VENDOR));
    omsi::log::info(std::string("GFX_DEVICE backend=opengl renderer=\"") + (ren ? ren : "?") + "\" vendor=\"" +
                    (ven ? ven : "?") + "\" version=\"" + (ver ? ver : "?") + "\"");
    g->clip_control = ClipControl != nullptr;
    if (g->clip_control) ClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);

    g->prog = link(kGlVs, kGlFs);
    g->sky_prog = link(kSkyVs, kSkyFs);
    if (!g->prog || !g->sky_prog) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(g->rc);
        ReleaseDC(hwnd, g->dc);
        delete g;
        return false;
    }
    auto U = [&](const char* n) { return GetUniformLocation(g->prog, n); };
    g->u = {U("uWorld"), U("uViewProj"), U("uUvOff"),   U("uDz"),       U("uClipFix"), U("uCamPos"), U("uTex"),
            U("uAlphaMode"), U("uAlphaRef"), U("uHighlight"), U("uOpacity"), U("uMode"), U("uFlat"),
            U("uSunDir"), U("uSunColor"), U("uAmbient"), U("uNight"), U("uFog"), U("uCamPos"), U("uVeg"),
            U("uTrans"), U("uTransOn")};
    g->sky_zenith = GetUniformLocation(g->sky_prog, "uZenith");
    g->sky_horizon = GetUniformLocation(g->sky_prog, "uHorizon");
    g->sky_horizon_y = GetUniformLocation(g->sky_prog, "uHorizonY");
    GenVertexArrays(1, &g->empty_vao);
    {
        GenTextures(1, &g->white);
        BindTexture(GL_TEXTURE_2D, g->white);
        const std::uint32_t px = 0xFFFFFFFFu;
        TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &px);
        TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        BindTexture(GL_TEXTURE_2D, 0);
    }
    GenQueries(4, g->queries);
    if (const char* e = std::getenv("FEDITOR_RENDER_SCALE")) {
        const float s = static_cast<float>(std::atof(e));
        if (s > 0.f) {
            g->render_scale = (std::clamp)(s, 0.25f, 1.f);
            g->render_scale_auto = false;
        }
    }
    if (const char* e = std::getenv("FEDITOR_GL_MSAA")) g->msaa = (std::clamp)(std::atoi(e), 0, 8);
    gl_ = g;
    gl::mirror::set_enabled(true);
    omsi::log::info(std::string("GL backend ready: clip_control=") + (g->clip_control ? "1" : "0") +
                    " render_scale=" + std::to_string(g->render_scale) + " msaa=" + std::to_string(g->msaa));
    return true;
}

void HelloO3dRenderer::gl_shutdown() {
    if (!gl_) return;
    gl::mirror::set_enabled(false);
    auto* g = gl_;
    if (wglGetCurrentContext() == g->rc) {
        if (g->fbo) DeleteFramebuffers(1, &g->fbo);
        if (g->color_rb) DeleteRenderbuffers(1, &g->color_rb);
        if (g->depth_rb) DeleteRenderbuffers(1, &g->depth_rb);
    }
    wglMakeCurrent(nullptr, nullptr);
    if (g->rc) wglDeleteContext(g->rc);
    if (g->dc) ReleaseDC(g->hwnd, g->dc);
    delete g;
    gl_ = nullptr;
}

void HelloO3dRenderer::gl_save_screenshot(const std::filesystem::path& path) {
    const int w = static_cast<int>(width_), h = static_cast<int>(height_);
    if (w <= 0 || h <= 0) return;
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * h * 4);
    BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    PixelStorei(GL_PACK_ALIGNMENT, 1);
    ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    // 32-bit BMP, bottom-up (GL's row order already), BGRA
    for (std::size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]);
    std::ofstream f(path, std::ios::binary);
    if (!f) return;
    const std::uint32_t data = static_cast<std::uint32_t>(px.size()), off = 54, file = off + data;
    std::uint8_t hdr[54]{'B', 'M'};
    auto put32 = [&](int at, std::uint32_t v) { std::memcpy(hdr + at, &v, 4); };
    put32(2, file);
    put32(10, off);
    put32(14, 40);
    put32(18, static_cast<std::uint32_t>(w));
    put32(22, static_cast<std::uint32_t>(h));
    hdr[26] = 1;
    hdr[28] = 32;
    put32(34, data);
    f.write(reinterpret_cast<const char*>(hdr), 54);
    f.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
    omsi::log::info("GL screenshot " + omsi::path_utf8(path));
}

void HelloO3dRenderer::gl_render() {
    auto& d = *impl_;
    auto& g = *gl_;
    const auto t0 = std::chrono::steady_clock::now();
    auto ms_since = [](std::chrono::steady_clock::time_point a) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
    };
    if (wglGetCurrentContext() != g.rc) wglMakeCurrent(g.dc, g.rc);

    // --- D3D12 housekeeping the D3D12 frame did (uploads recorded on WARP must still run and retire) ---
    ++d.variant_frame;
    if (d.vb_pool) {
        std::lock_guard<std::mutex> vlk(d.vb_pool->mu);
        d.vb_pool->frame_now = d.variant_frame;
    }
    flush_deferred_upload_reset();
    flush_proc_uploads();
    ++d.lod_frame_counter;
    for (std::size_t k = 0; k < d.lod_graveyard.size();) {
        if (static_cast<std::int64_t>(d.lod_frame_counter - d.lod_graveyard[k].first) > 8) {
            d.lod_graveyard[k] = std::move(d.lod_graveyard.back());
            d.lod_graveyard.pop_back();
        } else {
            ++k;
        }
    }

    // --- GL objects of new uploads (meshes all, textures within a time budget: no frame spikes) ---
    const auto pump_t0 = std::chrono::steady_clock::now();
    gl::mirror::pump(3.0);
    const double pump_ms = ms_since(pump_t0);

    const int win_w = static_cast<int>((std::max)(1u, width_)), win_h = static_cast<int>((std::max)(1u, height_));
    if (g.render_scale_auto) g.render_scale = (omsi::perf::laptop() && win_h >= 900) ? 0.75f : 1.f;
    const int fb_w = (std::max)(1, static_cast<int>(std::lround(win_w * g.render_scale)));
    const int fb_h = (std::max)(1, static_cast<int>(std::lround(win_h * g.render_scale)));
    if (fb_w != g.fb_w || fb_h != g.fb_h || g.msaa != g.fb_samples || !g.fbo) {
        if (g.fbo) DeleteFramebuffers(1, &g.fbo);
        if (g.color_rb) DeleteRenderbuffers(1, &g.color_rb);
        if (g.depth_rb) DeleteRenderbuffers(1, &g.depth_rb);
        GenFramebuffers(1, &g.fbo);
        GenRenderbuffers(1, &g.color_rb);
        GenRenderbuffers(1, &g.depth_rb);
        BindFramebuffer(GL_FRAMEBUFFER, g.fbo);
        BindRenderbuffer(GL_RENDERBUFFER, g.color_rb);
        if (g.msaa > 1) RenderbufferStorageMultisample(GL_RENDERBUFFER, g.msaa, GL_RGBA8, fb_w, fb_h);
        else RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, fb_w, fb_h);
        FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g.color_rb);
        BindRenderbuffer(GL_RENDERBUFFER, g.depth_rb);
        if (g.msaa > 1) RenderbufferStorageMultisample(GL_RENDERBUFFER, g.msaa, GL_DEPTH_COMPONENT32F, fb_w, fb_h);
        else RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, fb_w, fb_h);
        FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, g.depth_rb);
        if (CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            omsi::log::error("GL: scene framebuffer incomplete");
        g.fb_w = fb_w;
        g.fb_h = fb_h;
        g.fb_samples = g.msaa;
    }

    // GPU timer: the query issued 3 frames ago is done by now
    {
        const int qi = g.query_i % 4;
        if (g.query_used[qi]) {
            std::uint64_t ns = 0;
            GetQueryObjectui64v(g.queries[qi], GL_QUERY_RESULT, &ns);
            g.gpu_ms = static_cast<double>(ns) / 1.0e6;
        }
        BeginQuery(GL_TIME_ELAPSED, g.queries[qi]);
        g.query_used[qi] = true;
    }

    BindFramebuffer(GL_FRAMEBUFFER, g.fbo);
    Viewport(0, 0, fb_w, fb_h);
    Disable(GL_SCISSOR_TEST);
    DepthMask(GL_TRUE);
    ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    ClearColor(d.clear_rgb[0], d.clear_rgb[1], d.clear_rgb[2], 1.f);
    ClearDepth(0.0); // reverse-Z: far = 0
    Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // --- sky gradient ---
    const DirectX::XMMATRIX vp_t = DirectX::XMLoadFloat4x4(&d.view_proj_transposed_);
    if (d.sky_enabled && d.has_view_proj_) {
        // where a far point straight ahead at horizon height lands on screen
        float hy = -0.2f;
        {
            const float fx = d.camera_forward[0], fy = d.camera_forward[1];
            const float fl = std::sqrt(fx * fx + fy * fy);
            if (fl > 1e-4f) {
                const DirectX::XMVECTOR p = DirectX::XMVectorSet(d.camera_world_pos[0] + fx / fl * 5000.f,
                                                                 d.camera_world_pos[1] + fy / fl * 5000.f,
                                                                 d.camera_world_pos[2], 1.f);
                const DirectX::XMVECTOR c = DirectX::XMVector4Transform(p, DirectX::XMMatrixTranspose(vp_t));
                const float w = DirectX::XMVectorGetW(c);
                if (w > 1e-3f) hy = (std::clamp)(DirectX::XMVectorGetY(c) / w, -1.f, 1.f);
            }
        }
        Disable(GL_DEPTH_TEST);
        Disable(GL_CULL_FACE);
        Disable(GL_BLEND);
        UseProgram(g.sky_prog);
        Uniform3f(g.sky_zenith, d.sky_zenith[0], d.sky_zenith[1], d.sky_zenith[2]);
        Uniform3f(g.sky_horizon, d.sky_horizon[0], d.sky_horizon[1], d.sky_horizon[2]);
        Uniform1f(g.sky_horizon_y, hy);
        BindVertexArray(g.empty_vao);
        DrawArrays(GL_TRIANGLES, 0, 3);
    }

    // --- visible chunks (same rules as populate_command_list's chunk_in_frustum) ---
    const auto cull_t0 = std::chrono::steady_clock::now();
    omsi::Frustum frustum{};
    bool have_frustum = false;
    if (d.has_view_proj_) {
        const DirectX::XMMATRIX vp_x = DirectX::XMMatrixTranspose(vp_t);
        if (g.frustum_mode < 0) {
            // which of the two layouts is the real view-projection (draw.cpp's self test)
            auto inside_ahead = [](DirectX::FXMMATRIX vp) {
                const omsi::Frustum f = omsi::extract_frustum_planes_dx(vp);
                DirectX::XMVECTOR det{};
                const DirectX::XMMATRIX inv = DirectX::XMMatrixInverse(&det, vp);
                DirectX::XMFLOAT3 n{}, fa{};
                DirectX::XMStoreFloat3(&n, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(0, 0, 0, 1), inv));
                DirectX::XMStoreFloat3(&fa, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(0, 0, 1, 1), inv));
                const float dx = fa.x - n.x, dy = fa.y - n.y, dz = fa.z - n.z;
                const float l = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (l <= 1e-6f) return false;
                return omsi::point_in_frustum(f, n.x + 10.f * dx / l, n.y + 10.f * dy / l, n.z + 10.f * dz / l);
            };
            g.frustum_mode = inside_ahead(vp_t) ? 0 : inside_ahead(vp_x) ? 1 : 0;
        }
        frustum = omsi::extract_frustum_planes_dx(g.frustum_mode == 0 ? vp_t : vp_x);
        have_frustum = true;
    }
    auto world_aabb = [&](const GpuMeshChunk& c, float* mn, float* mx) {
        if (!(c.aabb_cache_valid &&
              std::memcmp(&c.aabb_cache_matrix, &c.local_world_transposed, sizeof(DirectX::XMFLOAT4X4)) == 0)) {
            const DirectX::XMMATRIX world = DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&c.local_world_transposed));
            float a[3] = {1e30f, 1e30f, 1e30f}, b[3] = {-1e30f, -1e30f, -1e30f};
            for (int k = 0; k < 8; ++k) {
                DirectX::XMFLOAT3 p{};
                DirectX::XMStoreFloat3(
                    &p, DirectX::XMVector3Transform(DirectX::XMVectorSet((k & 1) ? c.meta.bbox_max[0] : c.meta.bbox_min[0],
                                                                         (k & 2) ? c.meta.bbox_max[1] : c.meta.bbox_min[1],
                                                                         (k & 4) ? c.meta.bbox_max[2] : c.meta.bbox_min[2], 1.f),
                                                    world));
                a[0] = (std::min)(a[0], p.x), a[1] = (std::min)(a[1], p.y), a[2] = (std::min)(a[2], p.z);
                b[0] = (std::max)(b[0], p.x), b[1] = (std::max)(b[1], p.y), b[2] = (std::max)(b[2], p.z);
            }
            c.aabb_cache_matrix = c.local_world_transposed;
            std::memcpy(c.aabb_cache_min, a, sizeof a);
            std::memcpy(c.aabb_cache_max, b, sizeof b);
            c.aabb_cache_valid = true;
        }
        std::memcpy(mn, c.aabb_cache_min, sizeof(float) * 3);
        std::memcpy(mx, c.aabb_cache_max, sizeof(float) * 3);
    };
    auto is_terrain = [](const GpuMeshChunk& c) {
        return c.is_terrain || c.meta.mesh_file == "__terrain_tile__" || c.meta.mesh_file == "__oo_terrain__";
    };
    auto in_view = [&](const GpuMeshChunk& c) -> bool {
        if (c.screen_space || !have_frustum) return true;
        if (c.meta.mesh_file == "__terrain_tile__") return true;
        float mn[3], mx[3];
        world_aabb(c, mn, mx);
        const bool huge = (std::max)({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]}) > 300.f;
        if (d.cull_max_distance > 0.f && !huge && !c.is_terrain && c.meta.mesh_file != "__oo_terrain__" &&
            !c.surface_bias && c.render_phase != WorldRenderPhase::Spline && c.render_phase != WorldRenderPhase::Surface) {
            const float cx = 0.5f * (mn[0] + mx[0]) - d.camera_world_pos[0];
            const float cy = 0.5f * (mn[1] + mx[1]) - d.camera_world_pos[1];
            const float cz = 0.5f * (mn[2] + mx[2]) - d.camera_world_pos[2];
            const float ex = mx[0] - mn[0], ey = mx[1] - mn[1], ez = mx[2] - mn[2];
            const float lim = d.cull_max_distance * 1.1f + 0.5f * std::sqrt(ex * ex + ey * ey + ez * ez) + 10.f;
            if (cx * cx + cy * cy + cz * cz > lim * lim) return false;
        }
        if (!c.surface_bias && c.render_phase != WorldRenderPhase::Spline) {
            const float ext = (std::max)({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2]});
            const float m = (std::min)(2.f + 0.15f * ext, 30.f);
            if (!omsi::aabb_in_frustum(frustum, mn[0] - m, mn[1] - m, mn[2] - m, mx[0] + m, mx[1] + m, mx[2] + m))
                return false;
        }
        if (d.min_screen_size_pct > 0.f && !huge && !is_terrain(c) && !c.no_size_cull && !c.fixed_lit && !c.decal &&
            !c.surface_bias && !c.lod_capable && c.render_phase == WorldRenderPhase::Normal) {
            const float k = d.min_screen_size_pct * 0.01f * std::tan(d.camera_fov_y * 0.5f) * c.size_cull_scale;
            const float ex = mx[0] - mn[0], ey = mx[1] - mn[1], ez = mx[2] - mn[2];
            const float r2 = 0.25f * (ex * ex + ey * ey + ez * ez);
            const float cx = 0.5f * (mn[0] + mx[0]) - d.camera_world_pos[0];
            const float cy = 0.5f * (mn[1] + mx[1]) - d.camera_world_pos[1];
            const float cz = 0.5f * (mn[2] + mx[2]) - d.camera_world_pos[2];
            const float dist2 = cx * cx + cy * cy + cz * cz;
            if (dist2 > r2 && r2 < k * k * dist2 * 0.36f) return false; // (sphere test only; D3D12 also checks the box)
        }
        return true;
    };

    std::vector<std::size_t> terrain, presurface, opaque, alpha, nozwrite, rails, ghost, wire, invert, shadow;
    const std::size_t n_chunks = d.mesh_chunks.size();
    std::size_t visible = 0;
    for (std::size_t i = 0; i < n_chunks; ++i) {
        const auto& c = d.mesh_chunks[i];
        if (!c.meta.visible || !c.gl_mesh) continue;
        if (!in_view(c)) continue;
        ++visible;
        if (c.invert_color) invert.push_back(i);
        else if (c.wireframe) wire.push_back(i);
        else if (is_terrain(c)) terrain.push_back(i);
        else if (c.path_rail) rails.push_back(i);
        else if (c.opacity < 0.995f) ghost.push_back(i);
        else if (c.render_phase == WorldRenderPhase::PreSurface) presurface.push_back(i);
        else {
            if (!c.opaque_batches.empty()) opaque.push_back(i);
            if (!c.alpha_batches.empty()) alpha.push_back(i);
            if (!c.alpha_nozwrite_batches.empty()) nozwrite.push_back(i);
            if (d.draw_shadow_decals && !c.shadow_batches.empty()) shadow.push_back(i);
        }
    }
    // clones of one mesh together: fewer VAO / texture switches
    auto by_mesh = [&](std::size_t a, std::size_t b) {
        return d.mesh_chunks[a].gl_mesh.get() < d.mesh_chunks[b].gl_mesh.get();
    };
    std::sort(opaque.begin(), opaque.end(), by_mesh);
    std::sort(alpha.begin(), alpha.end(), by_mesh);
    // blended glass far to near
    auto dist2_of = [&](std::size_t i) {
        const auto& c = d.mesh_chunks[i];
        const float* m = c.aabb_cache_valid ? c.aabb_cache_min : c.meta.bbox_min;
        const float* x = c.aabb_cache_valid ? c.aabb_cache_max : c.meta.bbox_max;
        const float dx = 0.5f * (m[0] + x[0]) - d.camera_world_pos[0];
        const float dy = 0.5f * (m[1] + x[1]) - d.camera_world_pos[1];
        const float dz = 0.5f * (m[2] + x[2]) - d.camera_world_pos[2];
        return dx * dx + dy * dy + dz * dz;
    };
    auto far_to_near = [&](std::size_t a, std::size_t b) { return dist2_of(a) > dist2_of(b); };
    std::sort(nozwrite.begin(), nozwrite.end(), far_to_near);
    std::sort(ghost.begin(), ghost.end(), far_to_near);
    const double cull_ms = ms_since(cull_t0);

    // --- draw ---
    const auto draw_t0 = std::chrono::steady_clock::now();
    UseProgram(g.prog);
    UniformMatrix4fv(g.u.view_proj, 1, GL_FALSE, &d.view_proj_transposed_._11);
    Uniform1i(g.u.clip_fix, g.clip_control ? 0 : 1);
    Uniform3f(g.u.cam_pos, d.camera_world_pos[0], d.camera_world_pos[1], d.camera_world_pos[2]);
    Uniform1i(g.u.tex, 0);
    Uniform1i(g.u.trans, 1);
    Uniform1i(g.u.trans_on, 0);
    Uniform3f(g.u.sun_dir, d.sun_dir[0], d.sun_dir[1], d.sun_dir[2]);
    Uniform3f(g.u.sun_color, d.sun_color[0], d.sun_color[1], d.sun_color[2]);
    Uniform1f(g.u.ambient, d.ambient_scale);
    Uniform1f(g.u.night, d.night_blend);
    Uniform1f(g.u.fog, d.fog_scale);
    ActiveTexture(GL_TEXTURE0);
    Enable(GL_DEPTH_TEST);
    DepthFunc(GL_GEQUAL);
    // (D3D12: FrontCounterClockwise = clip_x_mirrored; the projection's handedness makes GL's window-space
    //  winding come out the same way, so front faces are clockwise here too)
    const GLenum front = d.clip_x_mirrored ? GL_CCW : GL_CW;
    FrontFace(front);
    CullFace(GL_BACK);

    std::uint64_t draws = 0, tris = 0;
    const gl::mirror::Mesh* bound_mesh = nullptr;
    GLuint bound_tex = ~0u, bound_trans = 0;
    int cur_alpha_mode = -1, cur_mode = -1, cur_veg = -1;
    float cur_dz = 1e9f, cur_opacity = -1.f, cur_ref = -1.f, cur_hl[4]{-1, -1, -1, -1}, cur_uv[2]{1e9f, 1e9f};
    bool cull_on = false;
    Disable(GL_CULL_FACE);
    const DirectX::XMFLOAT4X4* cur_world = nullptr;

    auto set_world = [&](const GpuMeshChunk& c) {
        if (cur_world == &c.local_world_transposed) return;
        static const DirectX::XMFLOAT4X4 ident(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
        UniformMatrix4fv(g.u.world, 1, GL_FALSE, c.screen_space ? &ident._11 : &c.local_world_transposed._11);
        cur_world = &c.local_world_transposed;
    };
    auto content_mesh = [](const GpuMeshChunk& c) {
        if (c.content_mesh < 0) {
            const auto& mf = c.meta.mesh_file;
            auto ends = [&](const char* suf, std::size_t n) {
                if (mf.size() < n) return false;
                for (std::size_t k = 0; k < n; ++k)
                    if (std::tolower(static_cast<unsigned char>(mf[mf.size() - n + k])) != suf[k]) return false;
                return true;
            };
            c.content_mesh = (ends(".o3d", 4) || ends(".x", 2) || ends(".bof", 4)) ? 1 : 0;
        }
        return c.content_mesh == 1;
    };
    // pass: 0 opaque, 1 alpha (depth write), 2 blend no z-write, 3 ghost, 4 wire, 5 invert, 6 rails, 7 shadow decal,
    // 8 the solid part of 2
    auto draw_batches = [&](const GpuMeshChunk& c, const gl::mirror::MeshRef& mesh_ref,
                            const std::vector<MaterialDrawBatch>& batches, int pass, float dz) {
        if (batches.empty() || !mesh_ref) return;
        auto& mesh = *mesh_ref;
        if (!gl::mirror::ensure_mesh(mesh)) return;
        if (bound_mesh != &mesh) {
            BindVertexArray(mesh.vao);
            bound_mesh = &mesh;
        }
        set_world(c);
        if (dz != cur_dz) {
            Uniform1f(g.u.dz, dz);
            cur_dz = dz;
        }
        const float hl[4] = {c.highlight_r, c.highlight_g, c.highlight_b, c.highlight};
        if (std::memcmp(hl, cur_hl, sizeof hl) != 0) {
            Uniform4f(g.u.highlight, hl[0], hl[1], hl[2], hl[3]);
            std::memcpy(cur_hl, hl, sizeof hl);
        }
        const float op = (pass == 3) ? c.opacity : 1.f;
        if (op != cur_opacity) {
            Uniform1f(g.u.opacity, op);
            cur_opacity = op;
        }
        const int mode = (pass == 4 || pass == 5) ? 6 : (c.fixed_lit ? 4 : 0);
        if (mode != cur_mode) {
            Uniform1i(g.u.mode, mode);
            cur_mode = mode;
        }
        const int veg = c.wind_sway ? 1 : 0;
        if (veg != cur_veg) {
            Uniform1i(g.u.veg, veg);
            cur_veg = veg;
        }
        for (const auto& b : batches) {
            if (b.index_count == 0) continue;
            if (b.index_start + b.index_count > mesh.index_count) continue;
            GLuint tex = g.white;
            if (b.has_texture || b.srv_gpu.ptr) {
                if (auto t = gl::mirror::tex_for_gpu(b.srv_gpu.ptr); t && t->ready) tex = t->id;
            }
            if (tex != bound_tex) {
                BindTexture(GL_TEXTURE_2D, tex);
                bound_tex = tex;
            }
            GLuint trans = 0;
            if (b.has_transmap && !b.env_mask_file && b.srv_gpu.ptr) {
                const auto t = gl::mirror::tex_for_gpu(b.srv_gpu.ptr + 3ull * d.srv_stride);
                trans = t && t->ready ? t->id : g.white; // (not there: opaque, as on D3D12)
            }
            if (trans != bound_trans) {
                if (trans) {
                    ActiveTexture(GL_TEXTURE0 + 1);
                    BindTexture(GL_TEXTURE_2D, trans);
                    ActiveTexture(GL_TEXTURE0);
                }
                Uniform1i(g.u.trans_on, trans ? 1 : 0);
                bound_trans = trans;
            }
            int am = static_cast<int>(b.alpha_mode);
            if (pass == 0) am = 0;
            if (pass == 8) am = 3;
            if (am != cur_alpha_mode) {
                Uniform1i(g.u.alpha_mode, am);
                cur_alpha_mode = am;
            }
            if (b.alpha_ref != cur_ref) {
                Uniform1f(g.u.alpha_ref, b.alpha_ref);
                cur_ref = b.alpha_ref;
            }
            if (b.uv_off_x != cur_uv[0] || b.uv_off_y != cur_uv[1]) {
                Uniform2f(g.u.uv_off, b.uv_off_x, b.uv_off_y);
                cur_uv[0] = b.uv_off_x;
                cur_uv[1] = b.uv_off_y;
            }
            const bool want_cull = (pass == 0 || pass == 1) && content_mesh(c) && !b.double_sided && !c.wind_sway &&
                                   !b.is_text_texture;
            if (want_cull != cull_on) {
                if (want_cull) Enable(GL_CULL_FACE);
                else Disable(GL_CULL_FACE);
                cull_on = want_cull;
            }
            DrawElements(GL_TRIANGLES, static_cast<GLsizei>(b.index_count), GL_UNSIGNED_INT,
                         reinterpret_cast<const void*>(static_cast<std::uintptr_t>(b.index_start) * 4u));
            ++draws;
            tris += b.index_count / 3;
        }
    };
    auto dz_of = [&](const GpuMeshChunk& c, int pass) -> float {
        if (pass == 6) return 0.06f;
        if (is_terrain(c)) return -0.002f;
        if (c.surface_bias || c.render_phase == WorldRenderPhase::Surface ||
            c.render_phase == WorldRenderPhase::OnSurface || c.decal)
            return 0.002f;
        if (pass == 7) return 0.05f;
        return 0.f;
    };

    Disable(GL_BLEND);
    DepthMask(GL_TRUE);
    // OMSI TMap.Render order: PreSurfaces -> ground -> terrain -> surface opaque -> surface alpha -> shadow decals
    // -> wireframe -> alpha (no z-write) -> rails -> ghosts -> invert
    for (std::size_t i : presurface) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.opaque_batches, 0, dz_of(c, 0));
        draw_batches(c, c.gl_mesh, c.alpha_batches, 1, dz_of(c, 1));
    }
    if (d.has_ground_plane && d.ground_chunk.gl_mesh)
        draw_batches(d.ground_chunk, d.ground_chunk.gl_mesh, d.ground_chunk.opaque_batches, 0, -0.004f);
    for (std::size_t i : terrain) {
        const auto& c = d.mesh_chunks[i];
        const bool detail = c.detail_ready && c.gl_detail && !c.detail_batches.empty() && [&] {
            // near tiles show their cut mesh (populate_command_list decides it by camera ring; here by distance)
            float mn[3], mx[3];
            world_aabb(c, mn, mx);
            const float cx = 0.5f * (mn[0] + mx[0]) - d.camera_world_pos[0];
            const float cy = 0.5f * (mn[1] + mx[1]) - d.camera_world_pos[1];
            const float r = 300.f * static_cast<float>((std::max)(c.detail_ring_max, 0) + 1);
            return cx * cx + cy * cy < r * r;
        }();
        if (detail) {
            draw_batches(c, c.gl_detail, c.detail_batches, 0, -0.002f);
            if (!c.detail_alone) draw_batches(c, c.gl_mesh, c.opaque_batches, 0, -0.40f); // underlay behind gaps of the cut
        } else {
            draw_batches(c, c.gl_mesh, c.opaque_batches, 0, -0.002f);
        }
        draw_batches(c, c.gl_mesh, c.alpha_batches, 1, -0.002f);
    }
    for (std::size_t i : opaque) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.opaque_batches, 0, dz_of(c, 0));
    }
    Enable(GL_BLEND);
    BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    for (std::size_t i : alpha) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.alpha_batches, 1, dz_of(c, 1));
    }
    if (!shadow.empty()) {
        DepthMask(GL_FALSE);
        for (std::size_t i : shadow) {
            const auto& c = d.mesh_chunks[i];
            draw_batches(c, c.gl_mesh, c.shadow_batches, 7, dz_of(c, 7));
        }
        DepthMask(GL_TRUE);
    }
    if (!wire.empty()) {
        Disable(GL_BLEND);
        PolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        Uniform4f(g.u.flat, 1.f, 0.85f, 0.2f, 1.f);
        for (std::size_t i : wire) {
            const auto& c = d.mesh_chunks[i];
            draw_batches(c, c.gl_mesh, c.opaque_batches, 4, 0.f);
            draw_batches(c, c.gl_mesh, c.alpha_batches, 4, 0.f);
        }
        PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        Enable(GL_BLEND);
    }
    for (std::size_t i : nozwrite) {
        const auto& c = d.mesh_chunks[i];
        if (content_mesh(c)) draw_batches(c, c.gl_mesh, c.alpha_nozwrite_batches, 8, dz_of(c, 2));
    }
    DepthMask(GL_FALSE);
    for (std::size_t i : nozwrite) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.alpha_nozwrite_batches, 2, dz_of(c, 2));
    }
    for (std::size_t i : rails) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.opaque_batches, 6, 0.06f);
        draw_batches(c, c.gl_mesh, c.alpha_batches, 6, 0.06f);
    }
    for (std::size_t i : ghost) {
        const auto& c = d.mesh_chunks[i];
        draw_batches(c, c.gl_mesh, c.opaque_batches, 3, dz_of(c, 3));
        draw_batches(c, c.gl_mesh, c.alpha_batches, 3, dz_of(c, 3));
        draw_batches(c, c.gl_mesh, c.alpha_nozwrite_batches, 3, dz_of(c, 3));
    }
    if (!invert.empty()) {
        // white through ONE_MINUS_DST_COLOR: the colour under it, inverted (the D3D12 REV_SUBTRACT overlay)
        BlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ZERO);
        Uniform4f(g.u.flat, 1.f, 1.f, 1.f, 1.f);
        Disable(GL_DEPTH_TEST);
        for (std::size_t i : invert) {
            const auto& c = d.mesh_chunks[i];
            draw_batches(c, c.gl_mesh, c.opaque_batches, 5, 0.f);
            draw_batches(c, c.gl_mesh, c.alpha_batches, 5, 0.f);
            draw_batches(c, c.gl_mesh, c.alpha_nozwrite_batches, 5, 0.f);
        }
        Enable(GL_DEPTH_TEST);
    }
    DepthMask(GL_TRUE);
    Disable(GL_BLEND);
    Disable(GL_CULL_FACE);
    BindVertexArray(0);
    const double draw_ms = ms_since(draw_t0);

    // --- scene -> window, then the UI at full resolution ---
    BindFramebuffer(GL_READ_FRAMEBUFFER, g.fbo);
    BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    BlitFramebuffer(0, 0, fb_w, fb_h, 0, 0, win_w, win_h, GL_COLOR_BUFFER_BIT,
                    (fb_w == win_w && fb_h == win_h) ? GL_NEAREST : GL_LINEAR);
    BindFramebuffer(GL_FRAMEBUFFER, 0);
    Viewport(0, 0, win_w, win_h);
    Disable(GL_DEPTH_TEST);
    const auto ui_t0 = std::chrono::steady_clock::now();
    if (imgui_overlay_) imgui_overlay_->render_gl();
    const double ui_ms = ms_since(ui_t0);
    EndQuery(GL_TIME_ELAPSED);
    ++g.query_i;

    if (!d.pending_screenshot_path.empty()) {
        const auto path = d.pending_screenshot_path;
        d.pending_screenshot_path.clear();
        gl_save_screenshot(path);
    }

    const int want_interval = d.present_sync_interval ? 1 : 0;
    if (g.swap_interval && want_interval != g.swap_interval_set) {
        g.swap_interval(want_interval);
        g.swap_interval_set = want_interval;
    }
    const auto swap_t0 = std::chrono::steady_clock::now();
    SwapBuffers(g.dc);
    const double swap_ms = ms_since(swap_t0);

    const double cpu_ms = ms_since(t0);
    ++g.frames;
    g.sum_cpu += cpu_ms;
    g.max_cpu = (std::max)(g.max_cpu, cpu_ms);
    g.sum_gpu += g.gpu_ms;
    g.sum_cull += cull_ms;
    g.sum_draw += draw_ms;
    g.sum_ui += ui_ms;
    g.sum_swap += swap_ms;
    g.sum_pump += pump_ms;
    g.sum_draws += draws;
    g.sum_visible += visible;
    g.sum_tris += tris;
    d.perf_draws = static_cast<std::uint32_t>(draws);
    d.perf_chunks_visible = static_cast<std::uint32_t>(visible);
    d.perf_last_gpu_ms = g.gpu_ms;
    if (g.frames >= 60) {
        const double n = g.frames;
        std::ostringstream o;
        o << std::fixed << std::setprecision(3) << "PERF60 gl cpu_avg=" << g.sum_cpu / n << " cpu_max=" << g.max_cpu
          << " gpu_avg=" << g.sum_gpu / n << " cull=" << g.sum_cull / n << " draw=" << g.sum_draw / n
          << " ui=" << g.sum_ui / n << " swap=" << g.sum_swap / n << " pump=" << g.sum_pump / n
          << " visible=" << g.sum_visible / g.frames << " chunks=" << n_chunks << " draws=" << g.sum_draws / g.frames
          << " tris=" << g.sum_tris / g.frames << " fb=" << fb_w << "x" << fb_h
          << " tex_MB=" << gl::mirror::gl_texture_bytes() / (1024.0 * 1024.0)
          << " tex_pending=" << gl::mirror::pending_textures();
        omsi::log::info(o.str());
        g.frames = 0;
        g.sum_cpu = g.max_cpu = g.sum_gpu = g.sum_cull = g.sum_draw = g.sum_ui = g.sum_swap = g.sum_pump = 0;
        g.sum_draws = g.sum_visible = g.sum_tris = 0;
    }
}

} // namespace omsi::gfx::dx12
