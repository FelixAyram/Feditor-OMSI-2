#include "engine/renderer.hpp"
#include "engine/shaders.hpp"

#include "omsi/logger.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace feditor {
namespace {
// Where a mesh has more vertices than an old card counts to: pieces, each with its own first vertex
struct Piece {
    std::uint32_t first, count; // of its triangles' corners
    std::uint32_t base;
};
std::unordered_map<GLuint, std::vector<Piece>> pieces; // by vbo; the drawing thread only

void vertex_format(std::uintptr_t from = 0) {
    glEnableVertexAttribArray(0), glEnableVertexAttribArray(1), glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), reinterpret_cast<void*>(from));
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), reinterpret_cast<void*>(from + offsetof(Vtx, uv)));
    glVertexAttribPointer(2, 4, GL_BYTE, GL_TRUE, sizeof(Vtx), reinterpret_cast<void*>(from + offsetof(Vtx, n)));
}
std::vector<Piece> split(Mesh& m) {
    std::vector<Vtx> v;
    std::vector<Piece> out;
    std::unordered_map<std::uint32_t, std::uint32_t> now;
    out.push_back({0, 0, 0});
    for (std::size_t i = 0; i + 2 < m.i.size(); i += 3) {
        if (now.size() > 65530) out.push_back({static_cast<std::uint32_t>(i), 0, static_cast<std::uint32_t>(v.size())}), now.clear();
        for (int k = 0; k < 3; ++k) {
            const auto [it, fresh] = now.try_emplace(m.i[i + k], static_cast<std::uint32_t>(now.size()));
            if (fresh) v.push_back(m.v[it->first]);
            m.i[i + k] = it->second;
        }
        out.back().count += 3;
    }
    m.v = std::move(v);
    return out;
}
// vertices and triangles to the card; the copy in memory is let go. (Old cards have no vao: there it is the vbo, to say that it is sent)
std::size_t send(Mesh& m, GLuint& vao, GLuint& vbo, GLuint& ibo, bool& wide) {
    wide = m.v.size() > 65535;
    std::vector<Piece> cut;
    if (wide && !caps.wide_index) cut = split(m), wide = false;
    glGenBuffers(1, &vbo), glGenBuffers(1, &ibo);
    if (caps.es2) vao = vbo;
    else glGenVertexArrays(1, &vao), glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.v.size() * sizeof(Vtx)), m.v.data(), GL_STATIC_DRAW);
    vertex_format();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    if (wide) glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.i.size() * 4), m.i.data(), GL_STATIC_DRAW);
    else {
        const std::vector<std::uint16_t> s(m.i.begin(), m.i.end());
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(s.size() * 2), s.data(), GL_STATIC_DRAW);
    }
    if (!caps.es2) glBindVertexArray(0);
    if (!cut.empty()) pieces[vbo] = std::move(cut);
    const std::size_t n = m.v.size() * sizeof(Vtx) + m.i.size() * (wide ? 4 : 2);
    m = Mesh{};
    return n;
}
void forget(GLuint& vao, GLuint& vbo, GLuint& ibo) {
    if (!vbo) return;
    if (!caps.es2) glDeleteVertexArrays(1, &vao);
    pieces.erase(vbo);
    glDeleteBuffers(1, &vbo), glDeleteBuffers(1, &ibo);
    vao = vbo = ibo = 0;
}
void bind_mesh(GLuint vao, GLuint vbo, GLuint ibo) {
    if (!caps.es2) return glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo), glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    vertex_format();
}
void draw_range(GLuint vbo, bool wide, std::uint32_t first, std::uint32_t count, std::uint32_t instances) {
    const auto at = [&](std::uint32_t i) { return reinterpret_cast<void*>(static_cast<std::uintptr_t>(i) * (wide ? 4u : 2u)); };
    const GLenum kind = wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
    if (instances) return glDrawElementsInstanced(GL_TRIANGLES, static_cast<GLsizei>(count), kind, at(first), static_cast<GLsizei>(instances));
    const auto it = pieces.empty() ? pieces.end() : pieces.find(vbo);
    if (it == pieces.end()) return glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(count), kind, at(first));
    for (const auto& p : it->second) {
        const auto a = std::max(first, p.first), b = std::min(first + count, p.first + p.count);
        if (a >= b) continue;
        vertex_format(static_cast<std::uintptr_t>(p.base) * sizeof(Vtx));
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(b - a), kind, at(a));
    }
    vertex_format();
}
constexpr Attr k_line_attrs[] = {{0, 3, GL_FLOAT, GL_FALSE, 0}, {1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12}};
constexpr Attr k_glow_attrs[] = {{0, 3, GL_FLOAT, GL_FALSE, 0}, {1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12}, {2, 2, GL_FLOAT, GL_FALSE, 16}};
constexpr Attr k_quad_attrs[] = {{0, 3, GL_FLOAT, GL_FALSE, 0}};
constexpr int k_pick = 17; // the square read around the finger, in the finger's own pixels (see pick())
} // namespace

Lighting light_at(float h) {
    Lighting l;
    const auto step = [](float v, float a, float b) { const float k = std::clamp((v - a) / (b - a), 0.f, 1.f); return k * k * (3 - 2 * k); };
    const float day = step(h, 5.5f, 8.f) * (1 - step(h, 18.f, 20.5f)), low = day * (1 - step(h, 7.f, 10.f) * (1 - step(h, 15.5f, 18.5f)));
    const auto mix = [](const V3& a, const V3& b, float k) { return a + (b - a) * k; };
    const float a = (std::clamp(h, 6.f, 20.f) - 13.f) / 7.f * 1.35f; // east in the morning, west in the evening
    if (h > 5.f && h < 21.f) l.sun = {-std::sin(a), -0.45f, std::max(0.18f, std::cos(a))};
    l.sun_power = 0.08f + 0.54f * day, l.sky_power = 0.24f + 0.31f * day;
    l.horizon = mix({0.05f, 0.065f, 0.10f}, mix(l.horizon, {0.93f, 0.70f, 0.52f}, low * 0.75f), day);
    l.zenith = mix({0.015f, 0.025f, 0.06f}, l.zenith, day);
    l.night = day < 0.35f;
    return l;
}

Renderer::Prog Renderer::make(const std::string& vs, const std::string& fs, std::string& error) {
    Prog p;
    p.id = compile(vs, fs, error);
    glUseProgram(p.id);
    const auto at = [&](const char* n) { return glGetUniformLocation(p.id, n); };
    p.vp = at("u_vp"), p.off = at("u_off"), p.color = at("u_color"), p.cut = at("u_cut"), p.sun = at("u_sun"), p.fog = at("u_fog");
    p.repeat = at("u_repeat"), p.size = at("u_size"), p.who = at("u_who"), p.use_mask = at("u_use_mask"), p.slide = at("u_slide"), p.map = at("u_map");
    p.shadow_m = at("u_sm"), p.shadow_k = at("u_sk"), p.mat = at("u_mat");
    glUniform1i(at("u_tex"), 0), glUniform1i(at("u_mask"), 1), glUniform1i(at("u_shadow"), 2), glUniform1i(at("u_env"), 3);
    return p;
}
const Renderer::Prog& Renderer::prog(unsigned bits) {
    if (const auto it = progs_.find(bits); it != progs_.end()) return it->second;
    std::string d, error;
    if (bits & k_ground) d += "#define GROUND\n";
    if (bits & k_lamps) d += caps.es2 ? "#define LAMPS 4\n" : "#define LAMPS 8\n";
    if (bits & k_shadow) d += "#define SHADOW\n";
    if (bits & k_rich) d += "#define RICH\n";
    if (bits & k_relief) d += "#define RELIEF\n";
    if (bits & k_mirror) d += "#define MIRROR\n";
    Prog p = make(shader_text(false, d, k_vs), shader_text(true, d, k_fs), error);
    if (!error.empty()) {
        omsi::log::error("shader " + std::to_string(bits) + ": " + error);
        glDeleteProgram(p.id);
        if (bits & ~k_ground) p = prog(bits & k_ground); // (a card that will not have it: the plain one)
    }
    return progs_[bits] = p;
}
bool Renderer::start(std::string& error) {
    read_caps();
    progs_.clear(), pieces.clear();
    for (const unsigned b : {0u, unsigned(k_ground)})
        if (prog(b).id == 0) error = "the basic shaders";
    glow_ = make(shader_text(false, "", k_glow_vs), shader_text(true, "", k_glow_fs), error);
    sky_ = make(shader_text(false, "", k_sky_vs), shader_text(true, "", k_sky_fs), error);
    line_ = make(shader_text(false, "", k_line_vs), shader_text(true, "", k_line_fs), error);
    if (caps.es2) pick_ = make(shader_text(false, "", k_vs), shader_text(true, "", k_pick2_fs), error);
    else {
        pick_ = make(shader_text(false, "#define PICK\n", k_vs), shader_text(true, "", k_pick_fs), error);
        cast_ = make(shader_text(false, "", k_vs), shader_text(true, "", k_shadow_fs), error);
        copy_ = make(shader_text(false, "", k_copy_vs), shader_text(true, "", k_copy_fs), error);
    }
    if (!error.empty()) return omsi::log::error("shaders: " + error), false;
    if (!caps.es2) glGenBuffers(1, &inst_vbo_);
    lines_.make(k_line_attrs, 2, 16), glows_.make(k_glow_attrs, 3, 24), quad_.make(k_quad_attrs, 1, 12);
    const float q[9] = {-1, -1, 0, 3, -1, 0, -1, 3, 0};
    quad_.fill(q, sizeof q, GL_STATIC_DRAW);
    glGenFramebuffers(1, &pick_fbo_), glGenTextures(1, &pick_tex_), glGenRenderbuffers(1, &pick_depth_);
    GLint old = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old);
    glBindTexture(GL_TEXTURE_2D, pick_tex_);
    if (caps.es2) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, k_pick, k_pick, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, k_pick, k_pick);
    glBindRenderbuffer(GL_RENDERBUFFER, pick_depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, caps.es2 ? GL_DEPTH_COMPONENT16 : GL_DEPTH_COMPONENT24, k_pick, k_pick);
    glBindFramebuffer(GL_FRAMEBUFFER, pick_fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pick_tex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, pick_depth_);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) omsi::log::warn("the picking buffer is not complete");
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(old));
    return true;
}
void Renderer::stop() {
    drop_tiles(), drop_rich();
    for (const auto& [k, p] : progs_) glDeleteProgram(p.id);
    progs_.clear();
    for (const auto& p : {glow_, pick_, sky_, line_, cast_, copy_}) glDeleteProgram(p.id);
    glDeleteBuffers(1, &inst_vbo_);
    lines_.drop(), glows_.drop(), quad_.drop();
    glDeleteFramebuffers(1, &pick_fbo_), glDeleteTextures(1, &pick_tex_), glDeleteRenderbuffers(1, &pick_depth_);
}

void Renderer::put_tile(std::shared_ptr<TileBuild> b) {
    const TileKey k{b->gx, b->gy};
    drop_tile(k);
    TileGl g;
    g.ground_n = static_cast<GLsizei>(b->ground.i.size());
    if (!b->ground.i.empty()) g.bytes += send(b->ground, g.ground_vao, g.ground_vbo, g.ground_ibo, g.ground_wide);
    if (!b->roads.i.empty()) g.bytes += send(b->roads, g.road_vao, g.road_vbo, g.road_ibo, g.road_wide);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (auto& l : b->layers) {
        GLuint t = 0;
        if (!l.mask.empty()) {
            glGenTextures(1, &t);
            glBindTexture(GL_TEXTURE_2D, t);
            const GLenum kind = caps.es2 ? GL_LUMINANCE : GL_RED;
            glTexImage2D(GL_TEXTURE_2D, 0, caps.es2 ? GL_LUMINANCE : GL_R8, l.mask_w, l.mask_h, 0, kind, GL_UNSIGNED_BYTE, l.mask.data());
            const bool small = caps.npot || (!(l.mask_w & (l.mask_w - 1)) && !(l.mask_h & (l.mask_h - 1)));
            if (small) glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, small ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            g.bytes += l.mask.size() * 4 / 3;
            l.mask = {};
        }
        g.masks.push_back(t);
    }
    g.b = std::move(b);
    stats_.mesh_bytes += g.bytes;
    tiles_[k] = std::move(g);
}
void Renderer::drop_tile(TileKey k) {
    const auto it = tiles_.find(k);
    if (it == tiles_.end()) return;
    auto& g = it->second;
    forget(g.ground_vao, g.ground_vbo, g.ground_ibo), forget(g.road_vao, g.road_vbo, g.road_ibo);
    for (const GLuint t : g.masks)
        if (t) glDeleteTextures(1, &t);
    stats_.mesh_bytes -= g.bytes;
    tiles_.erase(it);
}
void Renderer::drop_tiles() {
    while (!tiles_.empty()) drop_tile(tiles_.begin()->first);
}
bool Renderer::upload(Model& m) {
    if (m.vao) return true;
    if (m.mesh.i.empty() || (upload_left_ < m.bytes && upload_left_ < (6u << 20))) return false; // (at least one of any size a picture)
    upload_left_ -= std::min(upload_left_, m.bytes);
    send(m.mesh, m.vao, m.vbo, m.ibo, m.wide);
    stats_.mesh_bytes += m.bytes;
    return true;
}
void Renderer::delete_model(Model& m) {
    if (!m.vao) return;
    forget(m.vao, m.vbo, m.ibo);
    stats_.mesh_bytes -= m.bytes;
}

void Renderer::matrices(const Camera& cam, float far) {
    const float aspect = static_cast<float>(w_) / static_cast<float>(std::max(1, h_));
    V3 up{0, 0, 1};
    const V3 d = cam.dir.unit();
    if (up_.dot(up_) > 0) up = up_;
    else if (std::fabs(d.z) > 0.9995f) up = {0, 1, 0};
    if (cam.roll != 0.f) {
        const V3 s = d.cross(up).unit(), u = s.cross(d);
        up = u * std::cos(cam.roll) + s * std::sin(cam.roll);
    }
    proj_ = perspective(cam.fov, aspect, 0.25f, far);
    view_ = look(d, up);
    vp_ = proj_ * view_;
    const auto row = [&](int i) { return V3{vp_.m[i], vp_.m[4 + i], vp_.m[8 + i]}; };
    const V3 w = row(3);
    planes_[0] = (w + row(0)).unit(), planes_[1] = (w - row(0)).unit(), planes_[2] = (w + row(1)).unit(), planes_[3] = (w - row(1)).unit(), planes_[4] = d;
    for (float& w : plane_w_) w = 0;
}
bool Renderer::sees(const V3& c, float r) const { // (the four sides pass through the eye)
    for (int i = 0; i < 5; ++i)
        if (planes_[i].dot(c) + plane_w_[i] < -r) return false;
    return true;
}
V3 Renderer::ray(const Camera& cam, float px, float py) const {
    const float ty = std::tan(cam.fov * 0.5f), tx = ty * static_cast<float>(w_) / static_cast<float>(std::max(1, h_));
    const V3 d = cam.dir.unit(), s = d.cross(std::fabs(d.z) > 0.9995f ? V3{0, 1, 0} : V3{0, 0, 1}).unit(), u = s.cross(d);
    return (d + s * ((px / static_cast<float>(w_) * 2.f - 1.f) * tx) + u * ((1.f - py / static_cast<float>(h_) * 2.f) * ty)).unit();
}
bool Renderer::project(const Camera& cam, const V3& p, float& px, float& py) const {
    const V3 q = p - cam.eye;
    const float w = vp_.m[3] * q.x + vp_.m[7] * q.y + vp_.m[11] * q.z + vp_.m[15];
    if (w < 0.1f) return false;
    px = ((vp_.m[0] * q.x + vp_.m[4] * q.y + vp_.m[8] * q.z) / w * 0.5f + 0.5f) * static_cast<float>(w_);
    py = (0.5f - (vp_.m[1] * q.x + vp_.m[5] * q.y + vp_.m[9] * q.z) / w * 0.5f) * static_cast<float>(h_);
    return true;
}

void Renderer::gather(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors) {
    ++frame_;
    inst_.clear(), items_.clear(), tile_list_.clear();
    const float per = 2.f / cam.fov;
    std::vector<std::vector<Inst>> by_level;
    std::vector<float> nearest;
    float cabin = 0; // the light in the vehicle being drawn
    const auto emit = [&](Model& m, const std::vector<Inst>& v, std::size_t lod, float near, bool marked, int only_mesh, const std::vector<Texture*>* texts, const std::vector<float>* vals = nullptr, const Live* live = nullptr) {
        if (v.empty()) return;
        const auto val = [&](std::int16_t k) { return vals && static_cast<std::size_t>(k) < vals->size() ? (*vals)[static_cast<std::size_t>(k)] : 0.f; };
        const auto first = static_cast<std::uint32_t>(inst_.size());
        inst_.insert(inst_.end(), v.begin(), v.end());
        for (const auto& p : m.parts) {
            if (p.lod != lod) continue;
            if (live) { // (only_mesh: one that moves; -1: all the others)
                const auto k = static_cast<std::size_t>(p.mesh);
                if (p.mesh >= 0 && k < live->shown.size() && !live->shown[k]) continue;
                if (only_mesh >= 0 ? p.mesh != only_mesh : p.mesh >= 0 && !live->meshes.empty()) continue;
            } else if (p.hidden || (only_mesh >= 0 && p.mesh != only_mesh)) continue;
            Item it;
            it.tex = p.text >= 0 && texts && static_cast<std::size_t>(p.text) < texts->size() ? (*texts)[static_cast<std::size_t>(p.text)] : p.tex;
            if (p.text >= 0 && !it.tex && !p.own) it.tex = p.tex;
            if (p.text >= 0 && p.own && (!texts || !it.tex || it.tex->state == Texture::State::failed)) continue; // (a board without its words: nothing of its own to show)
            if (p.fade >= 0 && (it.fade = std::clamp(val(p.fade), 0.f, 1.f)) < 0.01f) continue;
            if (p.slide_x >= 0) it.slide_x = val(p.slide_x);
            if (p.slide_y >= 0) it.slide_y = val(p.slide_y);
            const bool on = p.change == -2 ? light.night : p.change >= 0 && val(p.change) > 0.5f;
            if (on && !p.add) it.tex = p.on;
            it.map = !p.map ? cabin : p.map_var == -2 ? (light.night ? 1.f : 0.f) : std::clamp(val(p.map_var), 0.f, 1.f);
            it.pass = p.alpha == 2 ? (m.layer == Layer::normal ? 4 : 3) : m.layer == Layer::normal ? (p.alpha ? 1 : 0) : 2;
            it.model = &m, it.part = &p, it.first = first, it.count = static_cast<std::uint32_t>(v.size()), it.near = near, it.marked = marked;
            items_.push_back(it);
            if (on && p.add) it.pass = 5, it.tex = p.on, items_.push_back(it);
        }
    };
    std::uint32_t ti = 0;
    for (auto& [key, g] : tiles_) {
        const auto& b = *g.b;
        const V3 off{b.ox - cam.eye.x, b.oy - cam.eye.y, -cam.eye.z};
        const float half = b.size * 0.5f, mid = (b.z_lo + b.z_hi) * 0.5f;
        const V3 c{off.x + half, off.y + half, off.z + mid};
        const float r = std::sqrt(2.f * half * half + (b.z_hi - mid) * (b.z_hi - mid)) + 30.f;
        if (!sees(c, r) || std::hypot(c.x, c.y) - half * 1.42f > prof.view) continue;
        tile_list_.push_back(key);
        const std::uint32_t tile = ti++;
        for (std::size_t i = 0; i < b.instances.size();) {
            Model& m = *b.instances[i].model;
            std::size_t e = i + 1;
            while (e < b.instances.size() && b.instances[e].model.get() == &m) ++e;
            if (m.helper && !helpers) {
                i = e;
                continue;
            }
            by_level.resize(std::max(by_level.size(), m.lods.size()));
            nearest.assign(by_level.size(), 1e9f);
            for (auto& l : by_level) l.clear();
            bool any = false;
            for (; i < e; ++i) {
                const auto& in = b.instances[i];
                const V3 q = move(m.centre, in.at) + off;
                const float rad = m.radius * in.scale, d2 = q.dot(q);
                const float d = std::sqrt(d2), on_screen = rad * per / std::max(0.5f, d);
                if (on_screen < prof.small && d > rad) continue;
                if (d - rad > prof.view || !sees(q, rad)) continue;
                if (!hidden_objects.empty() && hidden_objects.count(in.id)) continue;
                std::size_t lod = 0;
                while (lod + 1 < m.lods.size() && on_screen * prof.lod < m.lods[lod]) ++lod;
                Inst o;
                for (int k = 0; k < 3; ++k) {
                    for (int j = 0; j < 3; ++j) o.m[k * 4 + j] = in.at.m[j][k];
                }
                o.m[3] = in.at.m[3][0] + off.x, o.m[7] = in.at.m[3][1] + off.y, o.m[11] = in.at.m[3][2] + off.z;
                o.id = in.id, o.who = static_cast<std::uint32_t>(in.kind) | tile << 8;
                any = true;
                if (m.live && live && d < 200.f)
                    if (const auto f = live->find(in.id); f != live->end()) {
                        const auto& l = f->second;
                        const bool mark = marked_object && in.id == marked_object && key == marked_tile;
                        emit(m, {o}, lod, d, mark, -1, &l.texts, &l.vals, &l);
                        for (std::size_t k = 0; k < l.meshes.size(); ++k) {
                            const Mat at = l.meshes[k] * in.at;
                            Inst q = o;
                            for (int a = 0; a < 3; ++a)
                                for (int j = 0; j < 3; ++j) q.m[a * 4 + j] = at.m[j][a];
                            q.m[3] = at.m[3][0] + off.x, q.m[7] = at.m[3][1] + off.y, q.m[11] = at.m[3][2] + off.z;
                            if (k >= l.shown.size() || l.shown[k]) emit(m, {q}, lod, d, mark, static_cast<int>(k), &l.texts, &l.vals, &l);
                        }
                        m.used = frame_;
                        continue;
                    }
                if (marked_object && in.id == marked_object && key == marked_tile) {
                    emit(m, {o}, lod, d, true, -1, nullptr);
                    m.used = frame_;
                    continue;
                }
                by_level[lod].push_back(o);
                nearest[lod] = std::min(nearest[lod], d);
            }
            if (!any) continue;
            m.used = frame_;
            for (std::size_t l = 0; l < m.lods.size(); ++l) emit(m, by_level[l], l, nearest[l], false, -1, nullptr);
        }
    }
    for (const auto& a : actors) {
        if (!a.model) continue;
        Model& m = *a.model;
        const V3 q = move(m.centre, a.at) - cam.eye;
        const float d = q.len(), on_screen = m.radius * per / std::max(0.5f, d);
        if (d - m.radius > prof.view || !sees(q, m.radius * 1.2f)) continue;
        m.used = frame_;
        std::size_t lod = 0;
        while (lod + 1 < m.lods.size() && on_screen * prof.lod < m.lods[lod]) ++lod;
        const auto place = [&](Mat at) {
            const V3 p = origin_of(at) - cam.eye;
            Inst o;
            for (int k = 0; k < 3; ++k)
                for (int j = 0; j < 3; ++j) o.m[k * 4 + j] = at.m[j][k];
            o.m[3] = p.x, o.m[7] = p.y, o.m[11] = p.z;
            o.id = a.id, o.who = static_cast<std::uint32_t>(Kind::none) | 0xFFFFu << 8;
            return o;
        };
        cabin = a.cabin;
        if (!a.meshes) emit(m, {place(a.at)}, lod, d, a.marked, -1, a.texts, a.vals);
        else
            for (std::size_t k = 0; k < a.meshes->size(); ++k)
                if (!a.shown || (*a.shown)[k]) emit(m, {place((*a.meshes)[k] * a.at)}, lod, d, a.marked, static_cast<int>(k), a.texts, a.vals);
        cabin = 0;
    }
    // by pass; the solid things by picture, the see-through ones from far to near
    std::stable_sort(items_.begin(), items_.end(), [](const Item& a, const Item& b) {
        if (a.pass != b.pass) return a.pass < b.pass;
        if (a.pass >= 3) return a.near > b.near;
        if (a.tex != b.tex) return a.tex < b.tex;
        return a.model < b.model;
    });
    if (caps.es2) return;
    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::max<std::size_t>(1, inst_.size()) * sizeof(Inst)), inst_.empty() ? nullptr : inst_.data(), GL_STREAM_DRAW);
}
void Renderer::bind_instances(std::uint32_t first) {
    glBindBuffer(GL_ARRAY_BUFFER, inst_vbo_);
    const auto at = static_cast<std::uintptr_t>(first) * sizeof(Inst);
    for (GLuint k = 0; k < 3; ++k) {
        glEnableVertexAttribArray(3 + k);
        glVertexAttribPointer(3 + k, 4, GL_FLOAT, GL_FALSE, sizeof(Inst), reinterpret_cast<void*>(at + k * 16));
        glVertexAttribDivisor(3 + k, 1);
    }
    glEnableVertexAttribArray(6);
    glVertexAttribIPointer(6, 2, GL_INT, sizeof(Inst), reinterpret_cast<void*>(at + 48));
    glVertexAttribDivisor(6, 1);
}
// its triangles, once for each of `many` places from `from` on
void Renderer::draw_part(const Model& m, std::uint32_t first, std::uint32_t count, std::uint32_t from, std::uint32_t many) {
    if (!caps.es2) return draw_range(m.vbo, m.wide, first, count, many);
    for (std::uint32_t i = from; i < from + many; ++i) {
        for (GLuint k = 0; k < 3; ++k) glVertexAttrib4fv(3 + k, inst_[i].m + k * 4);
        draw_range(m.vbo, m.wide, first, count, 0);
    }
}
void Renderer::static_place() {
    glVertexAttrib4f(3, 1, 0, 0, 0), glVertexAttrib4f(4, 0, 1, 0, 0), glVertexAttrib4f(5, 0, 0, 1, 0);
    if (!caps.es2) glVertexAttribI4i(6, 0, 0, 0, 0);
}
void Renderer::use(const Prog& p, const V3& eye, float far) {
    glUseProgram(p.id);
    glUniformMatrix4fv(p.vp, 1, GL_FALSE, vp_.m);
    glUniform3f(p.off, 0, 0, 0);
    const V3 s = light.sun.unit();
    glUniform4f(p.sun, s.x, s.y, s.z, light.sun_power);
    glUniform4f(p.fog, far * 0.45f, 1.f / (far * 0.5f), 0.f, light.sky_power);
    glUniform3f(glGetUniformLocation(p.id, "u_horizon"), light.horizon.x, light.horizon.y, light.horizon.z);
    glUniform4f(p.color, 1, 1, 1, 1);
    glUniform2f(p.cut, 0, 0);
    if (p.shadow_k >= 0) {
        M4 m[4];
        for (int i = 0; i < shadow_n_; ++i) { // (drawn from where the eye was then)
            M4 to;
            for (int k = 0; k < 4; ++k) to.m[k * 5] = 1;
            const V3 d = eye - cascades_[i].eye;
            to.m[12] = d.x, to.m[13] = d.y, to.m[14] = d.z;
            m[i] = cascades_[i].at * to;
        }
        glUniformMatrix4fv(p.shadow_m, 4, GL_FALSE, m[0].m);
        glUniform4f(p.shadow_k, static_cast<float>(shadow_n_), 1.f / static_cast<float>(std::max(1, shadow_size_)), shadow_far_, 0);
    }
    if (p.mat >= 0) {
        const auto at = [&](const char* n) { return glGetUniformLocation(p.id, n); };
        glUniform4f(p.mat, 0.85f, 0.04f, 1, 0);
        const float day = std::clamp((light.sun_power - 0.08f) / 0.54f, 0.f, 1.f), soft = light.sky_power / 0.55f;
        glUniform4f(at("u_sunl"), s.x, s.y, s.z, 0.03f + 2.5f * day);
        glUniform3f(at("u_zenith"), light.zenith.x, light.zenith.y, light.zenith.z);
        glUniform4f(at("u_gain"), 0.85f * soft * soft, light.night ? 1.5f : 1.1f, light.night ? 1.15f : 0.5f, 0);
    }
}
void Renderer::send_lamps(const Prog& p, const Camera& cam) {
    std::vector<const Lamp*> v;
    for (const auto& l : lamps)
        if (l.reach > 0) v.push_back(&l);
    // those that light most of what is seen: near, and not behind
    const auto rank = [&](const Lamp* l) { const V3 d = l->at - cam.eye; return l->dir.dot(l->dir) > 0 ? -1.f : d.len() - std::min(20.f, std::max(-20.f, d.dot(cam.dir))); };
    const auto n = std::min<std::size_t>(v.size(), static_cast<std::size_t>(std::clamp(most_lamps, 0, 8)));
    std::partial_sort(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n), v.end(), [&](const Lamp* a, const Lamp* b) { return rank(a) < rank(b); });
    float at[32]{}, to[32]{}, rgb[24]{};
    for (int i = 0; i < 8; ++i) at[i * 4 + 3] = 1.f, to[i * 4 + 3] = -2.f;
    for (std::size_t i = 0; i < n; ++i) {
        const V3 d = v[i]->at - cam.eye;
        const bool cone = v[i]->dir.dot(v[i]->dir) > 0;
        const V3 t = cone ? v[i]->dir.unit() : V3{};
        at[i * 4] = d.x, at[i * 4 + 1] = d.y, at[i * 4 + 2] = d.z, at[i * 4 + 3] = v[i]->reach;
        to[i * 4] = t.x, to[i * 4 + 1] = t.y, to[i * 4 + 2] = t.z, to[i * 4 + 3] = cone ? 0.86f : -2.f;
        rgb[i * 3] = v[i]->rgb.x, rgb[i * 3 + 1] = v[i]->rgb.y, rgb[i * 3 + 2] = v[i]->rgb.z;
    }
    glUseProgram(p.id);
    glUniform4fv(glGetUniformLocation(p.id, "u_at"), 8, at), glUniform4fv(glGetUniformLocation(p.id, "u_to"), 8, to);
    glUniform3fv(glGetUniformLocation(p.id, "u_rgb"), 8, rgb);
}
void Renderer::glows(const Camera& cam) {
    struct GV {
        V3 p;
        std::uint32_t c;
        float q[2];
    };
    std::vector<GV> v;
    const V3 side = V3{cam.dir.y, -cam.dir.x, 0}.unit(), up = V3{side.y * cam.dir.z - side.z * cam.dir.y, side.z * cam.dir.x - side.x * cam.dir.z, side.x * cam.dir.y - side.y * cam.dir.x}.unit();
    for (const auto& l : lamps) {
        if (l.glow <= 0 || v.size() > 6000) continue;
        const V3 d = l.at - cam.eye;
        const float far = d.len();
        if (far < 0.05f || d.dot(cam.dir) < 0) continue;
        float k = 1;
        if (l.dir.dot(l.dir) > 0) k = std::clamp(0.15f - d.dot(l.dir.unit()) / far * 1.1f, 0.f, 1.f);
        if (k < 0.02f) continue;
        const float r = std::max(l.glow * 0.9f, far * 0.006f);
        const V3 at = d * (1.f - std::min(0.5f, (0.1f + l.glow * 0.25f) / far)); // (a little before its glass)
        const auto b = [&](float c) { return static_cast<std::uint32_t>(std::clamp(c, 0.f, 1.f) * 255.f); };
        const std::uint32_t c = b(l.rgb.x) | b(l.rgb.y) << 8 | b(l.rgb.z) << 16 | b(k) << 24;
        const auto put = [&](float x, float y) { v.push_back({at + side * (x * r) + up * (y * r), c, {x, y}}); };
        put(-1, -1), put(1, -1), put(1, 1), put(-1, -1), put(1, 1), put(-1, 1);
    }
    if (v.empty()) return;
    glUseProgram(glow_.id);
    glUniformMatrix4fv(glow_.vp, 1, GL_FALSE, vp_.m);
    glUniform2f(glow_.cut, light.night ? 1.f : 0.75f, 0);
    glows_.fill(v.data(), v.size() * sizeof(GV));
    glows_.bind();
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size()));
    ++stats_.draws;
}

void Renderer::roads(const Prog& p, int alpha, const V3& eye) {
    for (const auto& k : tile_list_) {
        const auto& g = tiles_.at(k);
        if (!g.road_vao) continue;
        glUniform3f(p.off, g.b->ox - eye.x, g.b->oy - eye.y, -eye.z);
        bind_mesh(g.road_vao, g.road_vbo, g.road_ibo);
        for (const auto& s : g.b->strips) {
            if ((alpha == 2) != (s.alpha == 2)) continue;
            const bool there = tex_.bind(s.tex, 0.5f);
            // (marks and wear with no picture to show are left out: the street under them is seen)
            if (s.alpha && (!there || !s.tex || s.tex->state == Texture::State::failed)) continue;
            glUniform2f(p.cut, s.alpha == 1 ? 0.45f : 0.f, 0.f);
            if (p.mat >= 0) glUniform4f(p.mat, 0.72f, 0.04f, 0.6f, s.alpha ? 0.f : 0.022f);
            if (!there || !s.tex) glUniform4f(p.color, 0.45f, 0.45f, 0.46f, 1);
            else glUniform4f(p.color, 1, 1, 1, 1);
            draw_range(g.road_vbo, g.road_wide, s.first, s.count, 0);
            ++stats_.draws, stats_.triangles += static_cast<int>(s.count / 3);
        }
    }
    glUniform4f(p.color, 1, 1, 1, 1);
}

void Renderer::draw(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, GLuint target) {
    upload_left_ = 6u << 20;
    ++picture_;
    unsigned bits = 0;
    if (!caps.es2) {
        if (prof.rich) bits |= k_rich | (prof.relief ? k_relief : 0);
        if (prof.shadows > 0 && !light.night) shadows(cam, prof, actors), bits |= k_shadow;
        if (prof.rich && prof.mirror) {
            mirror(cam, prof, actors);
            if (env_ready_) bits |= k_mirror;
        }
    }
    const bool smooth = !caps.es2 && prof.smooth > 1 && smooth_target(prof.smooth);
    glBindFramebuffer(GL_FRAMEBUFFER, smooth ? aa_fbo_ : target);
    scene(cam, prof, actors, bits);
    if (smooth) { // the samples to one picture, and that on the screen
        glBindFramebuffer(GL_READ_FRAMEBUFFER, aa_fbo_), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, flat_fbo_);
        glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        const GLenum gone[2] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT};
        glInvalidateFramebuffer(GL_READ_FRAMEBUFFER, 2, gone);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glDisable(GL_DEPTH_TEST), glDisable(GL_BLEND), glDisable(GL_CULL_FACE);
        glUseProgram(copy_.id);
        glBindTexture(GL_TEXTURE_2D, flat_tex_);
        quad_.bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
        glBindVertexArray(0);
    }
}
// What the camera sees, on the buffer that is bound
void Renderer::scene(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, unsigned bits) {
    const float far = prof.view * 1.15f + 50.f;
    matrices(cam, far);
    gather(cam, prof, actors);
    stats_.draws = stats_.triangles = 0, stats_.instances = static_cast<int>(inst_.size()), stats_.tiles = static_cast<int>(tile_list_.size());
    const bool lamps_on = light.night && most_lamps > 0 && std::any_of(lamps.begin(), lamps.end(), [](const Lamp& l) { return l.reach > 0; });
    if (lamps_on) bits |= k_lamps;
    const Prog lit_ = prog(bits), ground_ = prog(bits | k_ground);
    if (lamps_on) send_lamps(lit_, cam), send_lamps(ground_, cam);
    glViewport(0, 0, w_, h_);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE), glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const V3 back = alone_ ? back_ : light.horizon;
    glClearColor(back.x, back.y, back.z, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL), glDisable(GL_BLEND);
    glFrontFace(GL_CCW), glCullFace(GL_BACK);
    glActiveTexture(GL_TEXTURE0);

    // solid: of the see-through things what is not (the frame round a window), which does hide what is behind it
    const auto items = [&](int from, int to, bool solid = false) {
        const Model* bound = nullptr;
        std::uint32_t at = 0xFFFFFFFFu;
        const Texture* tex = reinterpret_cast<const Texture*>(1);
        bool there = true;
        int culling = -1;
        float sx = 0, sy = 0, map = 0;
        for (const auto& it : items_) {
            if (it.pass < from || it.pass > to) continue;
            if (!upload(*it.model)) continue;
            if (it.tex != tex) there = tex_.bind(it.tex, it.near / prof.view), tex = it.tex;
            const auto& p = *it.part;
            if (!there && (p.alpha || it.pass == 5)) continue;
            if (solid && (p.no_depth || p.text >= 0)) continue;
            if (it.model != bound) bind_mesh(it.model->vao, it.model->vbo, it.model->ibo), bound = it.model, at = 0xFFFFFFFFu;
            if (!caps.es2 && it.first != at) bind_instances(it.first), at = it.first;
            if (lit_.mat >= 0) glUniform4f(lit_.mat, p.rough, p.mirror, 1, p.alpha || p.text >= 0 || p.mesh >= 0 ? 0.f : it.model->layer == Layer::normal ? -0.012f : 0.022f);
            const int cull = p.two_sided || p.text >= 0 ? 0 : 1; // (glass too: it is modelled once for each side)
            if (cull != culling) (cull ? glEnable : glDisable)(GL_CULL_FACE), culling = cull;
            glUniform2f(lit_.cut, solid ? 0.97f : p.alpha == 1 ? 0.4f : p.alpha == 2 ? 0.02f : 0.f, p.glow || it.pass == 5 ? 1.f : 0.f);
            if (it.slide_x != sx || it.slide_y != sy) glUniform2f(lit_.slide, sx = it.slide_x, sy = it.slide_y);
            float want = it.pass == 5 ? 0.f : it.map;
            if (want > 0) {
                glActiveTexture(GL_TEXTURE1);
                if (!tex_.bind(p.map, it.near / prof.view) && p.map) want = 0;
                glActiveTexture(GL_TEXTURE0);
            }
            if (want != map) glUniform1f(lit_.map, map = want);
            const float k = there && it.tex ? 1.f : 0.8f;
            if (it.marked) glUniform4f(lit_.color, p.color[0] * 1.25f + 0.25f, p.color[1] * 0.85f + 0.1f, p.color[2] * 0.45f, 1);
            else glUniform4f(lit_.color, p.color[0] * k, p.color[1] * k, p.color[2] * k, it.fade);
            draw_part(*it.model, p.first, p.count, it.first, it.count);
            stats_.draws += caps.es2 ? static_cast<int>(it.count) : 1, stats_.triangles += static_cast<int>(p.count / 3 * it.count);
        }
        if (map != 0) glUniform1f(lit_.map, 0);
        if (sx != 0 || sy != 0) glUniform2f(lit_.slide, 0, 0);
        glDisable(GL_CULL_FACE);
        if (caps.es2) static_place(); // (there the place of a thing stays set)
    };
    use(lit_, cam.eye, far);
    items(0, 1);
    items(4, 4, true);
    static_place();
    // what lies on the ground comes forward a little, or it would flicker with it
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.f, -2.f);
    items(2, 2);
    glPolygonOffset(0.f, 0.f);
    roads(lit_, 0, cam.eye);

    use(ground_, cam.eye, far);
    if (ground_.mat >= 0) glUniform4f(ground_.mat, 0.95f, 0.03f, 0.5f, -0.03f);
    glPolygonOffset(1.f, 2.f);
    for (const auto& k : tile_list_) {
        const auto& g = tiles_.at(k);
        if (!g.ground_vao) continue;
        bind_mesh(g.ground_vao, g.ground_vbo, g.ground_ibo);
        glUniform3f(ground_.off, g.b->ox - cam.eye.x, g.b->oy - cam.eye.y, -cam.eye.z);
        glUniform1f(ground_.size, g.b->size);
        for (std::size_t i = 0; i < g.b->layers.size(); ++i) {
            const auto& l = g.b->layers[i];
            const bool there = tex_.bind(l.tex, 0.2f);
            if (i && !there) continue;
            if (!there || !l.tex) glUniform4f(ground_.color, 0.36f, 0.44f, 0.28f, 1);
            else glUniform4f(ground_.color, 1, 1, 1, 1);
            glUniform1f(ground_.repeat, 1.f / std::max(0.01f, l.repeat));
            glUniform1f(ground_.use_mask, g.masks[i] ? 1.f : 0.f);
            if (g.masks[i]) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, g.masks[i]);
                glActiveTexture(GL_TEXTURE0);
            }
            if (i == 1) glEnable(GL_BLEND), glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE), glDepthMask(GL_FALSE);
            draw_range(g.ground_vbo, g.ground_wide, 0, static_cast<std::uint32_t>(g.ground_n), 0);
            ++stats_.draws, stats_.triangles += g.ground_n / 3;
        }
        glDisable(GL_BLEND), glDepthMask(GL_TRUE);
    }
    glPolygonOffset(0.f, 0.f);

    if (!alone_) { // the sky, where nothing is
        glUseProgram(sky_.id);
        const float ty = std::tan(cam.fov * 0.5f), tx = ty * static_cast<float>(w_) / static_cast<float>(std::max(1, h_));
        M4 inv; // (corner of the screen -> direction)
        for (int c = 0; c < 3; ++c) inv.m[c] = view_.m[c * 4] * tx, inv.m[4 + c] = view_.m[c * 4 + 1] * ty, inv.m[8 + c] = -view_.m[c * 4 + 2];
        glUniformMatrix4fv(sky_.vp, 1, GL_FALSE, inv.m);
        glUniform3f(glGetUniformLocation(sky_.id, "u_horizon"), light.horizon.x, light.horizon.y, light.horizon.z);
        const V3 sun = light.sun.unit();
        glUniform4f(glGetUniformLocation(sky_.id, "u_sunl"), sun.x, sun.y, sun.z, light.night ? 0.f : std::clamp(light.sun_power * 1.6f - 0.1f, 0.f, 1.f));
        glUniform4f(sky_.color, light.zenith.x, light.zenith.y, light.zenith.z, 1);
        quad_.bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    use(lit_, cam.eye, far);
    glEnable(GL_BLEND), glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE), glDepthMask(GL_FALSE);
    static_place();
    glPolygonOffset(-1.f, -2.f);
    roads(lit_, 2, cam.eye);
    glUniform3f(lit_.off, 0, 0, 0);
    items(3, 3);
    glDisable(GL_POLYGON_OFFSET_FILL);
    items(4, 4);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE); // what glows
    items(5, 5);
    if (!lamps.empty()) glows(cam), use(lit_, cam.eye, far);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    if (marked_spline)
        if (const auto it = tiles_.find(marked_tile); it != tiles_.end() && it->second.road_vao) {
            static_place();
            bind_mesh(it->second.road_vao, it->second.road_vbo, it->second.road_ibo);
            glUniform3f(lit_.off, it->second.b->ox - cam.eye.x, it->second.b->oy - cam.eye.y, -cam.eye.z);
            tex_.bind(nullptr);
            glUniform2f(lit_.cut, 0, 1), glUniform4f(lit_.color, 1.f, 0.55f, 0.1f, 0.45f);
            glEnable(GL_POLYGON_OFFSET_FILL), glPolygonOffset(-2.f, -4.f);
            for (const auto& s : it->second.b->spans)
                if (s.id == marked_spline && !hidden_splines.count(s.id)) draw_range(it->second.road_vbo, it->second.road_wide, s.first, s.count, 0);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glUniform3f(lit_.off, 0, 0, 0);
        }
    glDepthMask(GL_TRUE), glDisable(GL_BLEND);
    if (!lines.empty()) {
        struct LV {
            V3 p;
            std::uint32_t c;
        };
        std::vector<LV> v;
        for (const auto& l : lines) v.push_back({l.a - cam.eye, l.rgba}), v.push_back({l.b - cam.eye, l.rgba});
        glUseProgram(line_.id);
        glUniformMatrix4fv(line_.vp, 1, GL_FALSE, vp_.m);
        lines_.fill(v.data(), v.size() * sizeof(LV));
        lines_.bind();
        glDisable(GL_DEPTH_TEST), glLineWidth(4.f);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(v.size()));
        glEnable(GL_DEPTH_TEST);
    }
    if (!caps.es2) glBindVertexArray(0);
}

Hit Renderer::pick(const Camera& cam, const Profile& prof, const std::vector<Actor>& actors, float px, float py) {
    Hit out;
    const float far = prof.view * 1.15f + 50.f;
    upload_left_ = 6u << 20;
    matrices(cam, far);
    gather(cam, prof, actors);
    // only the square around the finger, stretched over the small buffer
    const float span = std::max(17.f, static_cast<float>(std::min(w_, h_)) * 0.035f);
    M4 zoom;
    const float sx = static_cast<float>(w_) / span, sy = static_cast<float>(h_) / span;
    zoom.m[0] = sx, zoom.m[5] = sy, zoom.m[10] = 1, zoom.m[15] = 1;
    zoom.m[12] = -(px / static_cast<float>(w_) * 2.f - 1.f) * sx, zoom.m[13] = -(1.f - py / static_cast<float>(h_) * 2.f) * sy;
    vp_ = zoom * vp_;
    GLint old = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old);
    glBindFramebuffer(GL_FRAMEBUFFER, pick_fbo_);
    glViewport(0, 0, k_pick, k_pick);
    glDisable(GL_BLEND), glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL), glDepthMask(GL_TRUE), glDisable(GL_CULL_FACE);
    std::uint32_t got[k_pick * k_pick][4]{}; // whose it is (2), how far (the bits of a float), anything at all
    std::vector<std::array<std::uint32_t, 2>> whose; // (old cards draw a number for each thing, and then again how far it is)
    int pass = caps.es2 ? 1 : 0;
    const auto is = [&](std::uint32_t id, std::uint32_t who) {
        if (pass == 0) return glUniform3i(pick_.who, static_cast<GLint>(id), static_cast<GLint>(who), 1);
        if (pass == 2) return glUniform4f(pick_.color, 0, 0, 0, 0);
        whose.push_back({id, who});
        const auto n = whose.size();
        glUniform4f(pick_.color, static_cast<float>(n & 255) / 255.f, static_cast<float>(n >> 8 & 255) / 255.f, static_cast<float>(n >> 16 & 255) / 255.f, 1);
    };
    const auto all = [&] {
        if (pass) glClearColor(0, 0, 0, 0), glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        else {
            const GLuint none[4] = {0, 0, 0, 0};
            glClearBufferuiv(GL_COLOR, 0, none);
            const GLfloat one = 1.f;
            glClearBufferfv(GL_DEPTH, 0, &one);
        }
        use(pick_, cam.eye, far);
        if (!pass) glUniform3i(pick_.who, 0, 0, 0);
        for (const auto& it : items_) {
            if (!it.model->vao) continue;
            const auto& p = *it.part;
            if (p.alpha && !tex_.bind(it.tex)) continue;
            bind_mesh(it.model->vao, it.model->vbo, it.model->ibo);
            glUniform2f(pick_.cut, p.alpha ? 0.3f : 0.f, 0);
            if (!pass) {
                bind_instances(it.first);
                draw_part(*it.model, p.first, p.count, it.first, it.count);
            } else
                for (std::uint32_t i = it.first; i < it.first + it.count; ++i) is(static_cast<std::uint32_t>(inst_[i].id), inst_[i].who), draw_part(*it.model, p.first, p.count, i, 1);
        }
        static_place();
        glUniform2f(pick_.cut, 0, 0);
        glEnable(GL_POLYGON_OFFSET_FILL), glPolygonOffset(1.f, 1.f);
        std::uint32_t ti = 0;
        for (const auto& k : tile_list_) {
            const auto& g = tiles_.at(k);
            const std::uint32_t tile = ti++ << 8;
            if (!g.road_vao) continue;
            glUniform3f(pick_.off, g.b->ox - cam.eye.x, g.b->oy - cam.eye.y, -cam.eye.z);
            bind_mesh(g.road_vao, g.road_vbo, g.road_ibo);
            for (const auto& s : g.b->spans)
                if (!hidden_splines.count(s.id)) is(static_cast<std::uint32_t>(s.id), static_cast<std::uint32_t>(Kind::spline) | tile), draw_range(g.road_vbo, g.road_wide, s.first, s.count, 0);
        }
        glPolygonOffset(2.f, 4.f);
        ti = 0;
        for (const auto& k : tile_list_) {
            const auto& g = tiles_.at(k);
            is(0, static_cast<std::uint32_t>(Kind::terrain) | ti++ << 8);
            if (!g.ground_vao) continue;
            glUniform3f(pick_.off, g.b->ox - cam.eye.x, g.b->oy - cam.eye.y, -cam.eye.z);
            bind_mesh(g.ground_vao, g.ground_vbo, g.ground_ibo);
            draw_range(g.ground_vbo, g.ground_wide, 0, static_cast<std::uint32_t>(g.ground_n), 0);
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        if (!pass) return glReadPixels(0, 0, k_pick, k_pick, GL_RGBA_INTEGER, GL_UNSIGNED_INT, got);
        std::uint8_t px[k_pick * k_pick][4]{};
        glReadPixels(0, 0, k_pick, k_pick, GL_RGBA, GL_UNSIGNED_BYTE, px);
        for (int i = 0; i < k_pick * k_pick; ++i) {
            if (!px[i][3]) continue;
            const std::size_t n = px[i][0] | px[i][1] << 8 | px[i][2] << 16;
            const float d = (static_cast<float>(px[i][0]) + static_cast<float>(px[i][1]) / 255.f) * 4.f;
            if (pass == 2) std::memcpy(&got[i][2], &d, 4);
            else if (n && n <= whose.size()) got[i][0] = whose[n - 1][0], got[i][1] = whose[n - 1][1], got[i][3] = 1;
        }
    };
    glDisable(GL_DITHER);
    all();
    if (pass) pass = 2, all();
    glEnable(GL_DITHER);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(old));
    if (!caps.es2) glBindVertexArray(0);
    // the thing nearest to the finger: an object before a street, a street before the ground
    float best = 1e9f;
    const int mid = k_pick / 2;
    const auto dist = [&](int i) {
        float d;
        std::memcpy(&d, &got[i][2], 4);
        return d;
    };
    for (int y = 0; y < k_pick; ++y)
        for (int x = 0; x < k_pick; ++x) {
            const auto& q = got[y * k_pick + x];
            if (!q[3]) continue;
            const Kind kind = static_cast<Kind>(q[1] & 255);
            if (kind == Kind::none) continue;
            const float off = std::hypot(static_cast<float>(x - mid), static_cast<float>(y - mid));
            const float score = off + (kind == Kind::terrain ? 100.f : kind == Kind::spline ? 3.f : 0.f);
            if (score >= best) continue;
            best = score;
            out.kind = kind, out.id = static_cast<std::int32_t>(q[0]);
            const std::size_t t = q[1] >> 8;
            if (t < tile_list_.size()) out.tile = tile_list_[t];
        }
    const int centre = mid * k_pick + mid;
    if (got[centre][3]) out.dist = dist(centre), out.at = cam.eye + ray(cam, px, py) * out.dist;
    else out.dist = 0;
    return out;
}
} // namespace feditor
