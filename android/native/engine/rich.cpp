// What only strong phones are asked for: the sun's shadows in cascades, what is mirrored in panes and paint, smooth edges.
#include "engine/renderer.hpp"

#include "omsi/logger.hpp"

#include <algorithm>

namespace feditor {
namespace {
bool whole(const char* what) {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) return true;
    omsi::log::warn(std::string("buffer not complete: ") + what);
    return false;
}
} // namespace

void Renderer::drop_rich() {
    glDeleteTextures(1, &shadow_tex_), glDeleteFramebuffers(1, &shadow_fbo_);
    glDeleteTextures(1, &env_tex_), glDeleteFramebuffers(1, &env_fbo_), glDeleteRenderbuffers(1, &env_depth_);
    glDeleteFramebuffers(1, &aa_fbo_), glDeleteRenderbuffers(1, &aa_color_), glDeleteRenderbuffers(1, &aa_depth_);
    glDeleteFramebuffers(1, &flat_fbo_), glDeleteTextures(1, &flat_tex_);
    shadow_tex_ = shadow_fbo_ = env_tex_ = env_fbo_ = env_depth_ = aa_fbo_ = aa_color_ = aa_depth_ = flat_fbo_ = flat_tex_ = 0;
    shadow_n_ = shadow_size_ = aa_w_ = aa_h_ = aa_n_ = env_face_ = 0, env_ready_ = false;
}

// The sun's view of the map: near the eye fine, further off coarser. The far ones are not drawn for every picture.
void Renderer::shadows(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors) {
    struct Kind_ {
        int n, size;
        float far;
    };
    const Kind_ k = prof.shadows >= 3 ? Kind_{4, 2048, 260.f} : prof.shadows == 2 ? Kind_{3, 1536, 160.f} : Kind_{2, 1024, 80.f};
    if (!shadow_tex_ || shadow_n_ != k.n || shadow_size_ != k.size) {
        glDeleteTextures(1, &shadow_tex_);
        if (!shadow_fbo_) glGenFramebuffers(1, &shadow_fbo_);
        glGenTextures(1, &shadow_tex_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadow_tex_);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_DEPTH_COMPONENT16, k.size, k.size, k.n);
        for (const GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D_ARRAY, f, GL_LINEAR);
        for (const GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D_ARRAY, f, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        shadow_n_ = k.n, shadow_size_ = k.size, shadow_far_ = k.far;
        for (auto& c : cascades_) c.there = false;
    }
    const V3 l = light.sun.unit(), side = l.cross(std::fabs(l.z) > 0.99f ? V3{0, 1, 0} : V3{0, 0, 1}).unit(), up = side.cross(l), d = cam.dir.unit();
    const float ty = std::tan(cam.fov * 0.5f), tx = ty * static_cast<float>(w_) / static_cast<float>(std::max(1, h_)), k2 = tx * tx + ty * ty;
    glBindFramebuffer(GL_FRAMEBUFFER, shadow_fbo_);
    glViewport(0, 0, k.size, k.size);
    glDisable(GL_SCISSOR_TEST), glDisable(GL_BLEND), glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL), glDepthMask(GL_TRUE);
    glEnable(GL_POLYGON_OFFSET_FILL), glPolygonOffset(1.5f, 3.f);
    float from = 0.2f;
    for (int i = 0; i < k.n; ++i) {
        const float q = static_cast<float>(i + 1) / static_cast<float>(k.n), to = 0.25f * k.far * q + 0.75f * 1.5f * std::pow(k.far / 1.5f, q);
        const float a = from, b = to;
        from = to;
        auto& c = cascades_[i];
        if (c.there && i > 0 && picture_ % (i == 1 ? 2u : 4u) != static_cast<unsigned>(i) % (i == 1 ? 2u : 4u)) continue;
        // the ball round that part of what is seen: its size never changes, so that the edges do not crawl
        float mid, r;
        if (k2 >= (b - a) / (b + a)) mid = b, r = b * std::sqrt(k2);
        else mid = 0.5f * (a + b) * (1 + k2), r = 0.5f * std::sqrt((b - a) * (b - a) + 2 * (b * b + a * a) * k2 + (a + b) * (a + b) * k2 * k2);
        r = std::ceil(r * 1.1f * 4.f) / 4.f;
        V3 at = d * mid;
        const float dot = 2.f * r / static_cast<float>(k.size);
        const V3 map = cam.eye + at;
        for (const V3& e : {side, up}) {
            const double v = static_cast<double>(e.x) * map.x + static_cast<double>(e.y) * map.y + static_cast<double>(e.z) * map.z;
            at = at + e * static_cast<float>(std::floor(v / dot) * dot - v);
        }
        const float deep = r + 120.f;
        M4 m;
        const V3 row[3] = {side * (1 / r), up * (1 / r), l * (-1 / deep)};
        for (int j = 0; j < 3; ++j) m.m[j] = row[j].x, m.m[4 + j] = row[j].y, m.m[8 + j] = row[j].z, m.m[12 + j] = -row[j].dot(at);
        m.m[15] = 1;
        vp_ = m;
        planes_[0] = side, planes_[1] = side * -1.f, planes_[2] = up, planes_[3] = up * -1.f, planes_[4] = l;
        for (int j = 0; j < 4; ++j) plane_w_[j] = r - planes_[j].dot(at);
        plane_w_[4] = deep - l.dot(at);
        Profile p = prof;
        p.view = std::min(prof.view, b + r + 60.f), p.small = i == 0 ? 0.01f : 0.02f * static_cast<float>(i), p.lod = prof.lod * (i ? 0.5f : 1.f);
        gather(cam, p, actors);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadow_tex_, 0, i);
        if (!c.there && !whole("shadows")) return;
        glClear(GL_DEPTH_BUFFER_BIT);
        use(cast_, cam.eye, 1000.f);
        glActiveTexture(GL_TEXTURE0);
        const Model* bound = nullptr;
        for (const auto& it : items_) {
            const auto& part = *it.part;
            if (it.model->layer != Layer::normal || it.pass == 5 || part.no_depth || part.text >= 0 || it.fade < 0.5f) continue;
            if (!upload(*it.model)) continue;
            if (part.alpha && !tex_.bind(it.tex, 0.5f)) continue;
            if (it.model != bound) glBindVertexArray(it.model->vao), bound = it.model;
            bind_instances(it.first);
            glUniform2f(cast_.cut, part.alpha == 2 ? 0.9f : part.alpha ? 0.4f : 0.f, 0);
            draw_part(*it.model, part.first, part.count, it.first, it.count);
        }
        c.at = m, c.eye = cam.eye, c.there = true;
    }
    glPolygonOffset(0, 0), glDisable(GL_POLYGON_OFFSET_FILL);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D_ARRAY, shadow_tex_);
    glActiveTexture(GL_TEXTURE0);
}

// What is round the vehicle (or the camera), one side of six for each picture
void Renderer::mirror(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors) {
    constexpr int edge = 128;
    if (!env_tex_) {
        glGenTextures(1, &env_tex_), glGenFramebuffers(1, &env_fbo_), glGenRenderbuffers(1, &env_depth_);
        glBindTexture(GL_TEXTURE_CUBE_MAP, env_tex_);
        glTexStorage2D(GL_TEXTURE_CUBE_MAP, 8, GL_RGBA8, edge, edge);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR), glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindRenderbuffer(GL_RENDERBUFFER, env_depth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, edge, edge);
        env_ready_ = false, env_face_ = 0;
    }
    Camera c;
    c.eye = cam.eye, c.fov = 90.f * k_deg;
    std::vector<Actor> others;
    const Actor* mine = nullptr; // the vehicle that is driven, or the nearest: it does not mirror itself
    for (const auto& a : actors)
        if (a.model && a.meshes && (origin_of(a.at) - cam.eye).len() < 40.f && (!mine || (origin_of(a.at) - cam.eye).len() < (origin_of(mine->at) - cam.eye).len())) mine = &a;
    for (const auto& a : actors)
        if (&a != mine) others.push_back(a);
    if (mine) c.eye = move(mine->model->centre, mine->at), c.eye.z += 0.6f;
    Profile p = prof;
    p.view = 160.f, p.small = 0.05f, p.lod = 0.3f;
    static const V3 to[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}, over[6] = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
    glBindFramebuffer(GL_FRAMEBUFFER, env_fbo_);
    const int w = w_, h = h_;
    auto marks = std::move(lines);
    lines.clear();
    for (int n = env_ready_ ? 1 : 6; n > 0; --n) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(env_face_), env_tex_, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, env_depth_);
        if (!env_ready_ && !whole("mirror")) break;
        w_ = h_ = edge;
        c.dir = to[env_face_], up_ = over[env_face_];
        scene(c, p, others, 0);
        env_face_ = (env_face_ + 1) % 6;
        if (env_face_ == 0) {
            glBindTexture(GL_TEXTURE_CUBE_MAP, env_tex_);
            glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
            env_ready_ = true;
        }
    }
    up_ = {0, 0, 0};
    w_ = w, h_ = h, lines = std::move(marks);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_CUBE_MAP, env_tex_);
    glActiveTexture(GL_TEXTURE0);
}

bool Renderer::smooth_target(int samples) {
    if (aa_fbo_ && aa_w_ == w_ && aa_h_ == h_ && aa_n_ == samples) return aa_color_ != 0;
    if (!aa_fbo_) glGenFramebuffers(1, &aa_fbo_), glGenFramebuffers(1, &flat_fbo_);
    glDeleteRenderbuffers(1, &aa_color_), glDeleteRenderbuffers(1, &aa_depth_), glDeleteTextures(1, &flat_tex_);
    aa_w_ = w_, aa_h_ = h_, aa_n_ = samples;
    GLint most = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &most);
    samples = std::min(samples, most);
    glGenRenderbuffers(1, &aa_color_), glGenRenderbuffers(1, &aa_depth_), glGenTextures(1, &flat_tex_);
    glBindRenderbuffer(GL_RENDERBUFFER, aa_color_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w_, h_);
    glBindRenderbuffer(GL_RENDERBUFFER, aa_depth_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w_, h_);
    glBindFramebuffer(GL_FRAMEBUFFER, aa_fbo_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, aa_color_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, aa_depth_);
    bool ok = whole("smooth edges");
    glBindTexture(GL_TEXTURE_2D, flat_tex_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w_, h_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, flat_fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, flat_tex_, 0);
    ok = ok && whole("the picture of the smooth edges");
    if (!ok) glDeleteRenderbuffers(1, &aa_color_), aa_color_ = 0;
    return ok;
}
} // namespace feditor
