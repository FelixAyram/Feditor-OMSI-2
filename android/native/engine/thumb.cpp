// The small picture of one object or street, for choosing it: drawn aside, with nothing else of the map.
#include "engine/engine.hpp"

#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/spline_types.hpp"

#include <algorithm>

namespace feditor {
namespace {
constexpr V3 k_panel{0.149f, 0.184f, 0.224f};
// a straight piece of the street
std::shared_ptr<Model> piece(Scene& scene, Textures& tex, const fs::path& sli) {
    om::SplineInst s;
    s.sli_path = sli, s.length = 14.f, s.id = 1;
    TileBuild b;
    if (!scene.spline_faces(s, 0, 0, b)) return nullptr;
    auto m = std::make_shared<Model>();
    m->layer = Layer::road;
    m->mesh = std::move(b.roads);
    for (const auto& t : b.strips) {
        Part p;
        p.first = t.first, p.count = t.count, p.tex = t.tex, p.alpha = t.alpha, p.two_sided = true;
        m->parts.push_back(p);
    }
    ModelMaker{tex, *m, {}}.finish();
    return m;
}
} // namespace

// The whole model as big as it fits; false: something of it is still on its way to the card
bool Renderer::portrait(const std::shared_ptr<Model>& model, const Mat& at, bool street, int edge, std::vector<std::uint8_t>& rgba) {
    upload_left_ = 6u << 20;
    if (!upload(*model)) return model->mesh.i.empty();
    GLint old = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old);
    const int big = edge * 2;
    GLuint fbo = 0, color = 0, depth = 0;
    glGenFramebuffers(1, &fbo), glGenTextures(1, &color), glGenRenderbuffers(1, &depth);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, big, big, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    for (const GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, f, GL_NEAREST);
    for (const GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE);
    glBindRenderbuffer(GL_RENDERBUFFER, depth), glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, big, big);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);

    // the corners of its box say how narrow the view can be
    const V3 dir = (street ? V3{0.5f, 0.75f, -0.62f} : V3{0.55f, 0.8f, -0.36f}).unit(), side = dir.cross({0, 0, 1}).unit(), up = side.cross(dir);
    V3 corner[8], mid{};
    for (int i = 0; i < 8; ++i) {
        const auto* lo = model->box_lo;
        const auto* hi = model->box_hi;
        corner[i] = move({i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2]}, at), mid = mid + corner[i] * 0.125f;
    }
    float r = 0.05f, wide = 0.01f;
    for (const auto& c : corner) r = std::max(r, (c - mid).len());
    Camera cam;
    const float dist = std::max(r * 3.5f, r + 1.f);
    cam.dir = dir, cam.eye = mid - dir * dist;
    for (const auto& c : corner) {
        const V3 d = c - cam.eye;
        wide = std::max({wide, std::fabs(d.dot(side)) / d.dot(dir), std::fabs(d.dot(up)) / d.dot(dir)});
    }
    cam.fov = 2.f * std::atan(wide * 1.06f);
    Profile p = k_profiles[0];
    p.view = dist * 2.f + r + 1000.f, p.small = 0, p.lod = 100.f;
    Actor a;
    a.model = model, a.at = at;

    std::map<TileKey, TileGl> tiles;
    std::vector<Line> marks;
    std::vector<Lamp> lit;
    std::shared_ptr<const LiveMap> alive;
    const auto aside = [&] { tiles_.swap(tiles), lines.swap(marks), lamps.swap(lit), live.swap(alive); };
    const auto was = light;
    const auto stats = stats_;
    const int w = w_, h = h_, spline = std::exchange(marked_spline, 0);
    aside();
    light = {}, alone_ = true, back_ = k_panel, w_ = h_ = big;
    scene(cam, p, {a}, 0);
    w_ = w, h_ = h, alone_ = false, light = was, marked_spline = spline;
    const auto bytes = stats_.mesh_bytes;
    stats_ = stats, stats_.mesh_bytes = bytes;
    aside();

    bool whole = true;
    for (const auto& q : model->parts)
        if (q.lod == 0 && q.tex && q.tex->state != Texture::State::ready && q.tex->state != Texture::State::failed) whole = false;
    if (whole) {
        std::vector<std::uint8_t> px(static_cast<std::size_t>(big * big) * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, big, big, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        rgba.resize(static_cast<std::size_t>(edge * edge) * 4);
        for (int y = 0; y < edge; ++y)
            for (int x = 0; x < edge; ++x)
                for (int c = 0; c < 4; ++c) {
                    const auto* q = &px[static_cast<std::size_t>(((edge - 1 - y) * 2 * big + x * 2) * 4 + c)];
                    rgba[static_cast<std::size_t>((y * edge + x) * 4 + c)] = c == 3 ? 255 : static_cast<std::uint8_t>((q[0] + q[4] + q[big * 4] + q[big * 4 + 4] + 2) / 4);
                }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(old));
    glDeleteFramebuffers(1, &fbo), glDeleteTextures(1, &color), glDeleteRenderbuffers(1, &depth);
    return whole;
}

Engine::Thumb Engine::thumb(const std::string& file, int edge, std::vector<std::uint8_t>& rgba) {
    if (!scene_ || !gl_) return Thumb::none;
    if (!sitter_ || sitter_->file != file) {
        sitter_ = std::make_shared<Sitter>();
        sitter_->file = file;
        jobs_->add(-2.f, [s = sitter_, scene = scene_.get(), tex = tex_.get(), path = scene_->omsi() / omsi::text_path(file)] {
            struct End { // (also of a file that cannot be read)
                Sitter& s;
                ~End() { s.read = true; }
            } end{*s};
            auto ext = omsi::path_utf8(path.extension());
            if (ext.size() == 4 && (ext[2] | 32) == 'l') {
                s->model = piece(*scene, *tex, path), s->street = true;
                return;
            }
            const auto* sco = omsi::sco::load_sco(path);
            if (!sco) return;
            if (!sco->tree.valid) {
                s->model = scene->model(path);
                return;
            }
            const float h = sco->tree.height, w = sco->tree.width > 0.01f ? sco->tree.width : h * (sco->tree.ratio > 0.01f ? sco->tree.ratio : 0.85f);
            s->model = scene->tree(path, sco->tree.texture);
            for (int c = 0; c < 3; ++c) s->at.m[0][c] *= w, s->at.m[1][c] *= w, s->at.m[2][c] *= h;
        });
        return Thumb::wait;
    }
    auto& s = *sitter_;
    if (!s.read) return Thumb::wait;
    tex_->upload(3000u << 10);
    const bool any = s.model && (s.model->vao || !s.model->mesh.i.empty());
    if (any && ++s.tries < 120 && !draw_->portrait(s.model, s.at, s.street, edge, rgba)) return Thumb::wait;
    if (s.street && s.model) draw_->delete_model(*s.model);
    sitter_ = nullptr;
    return any && !rgba.empty() ? Thumb::done : Thumb::none;
}
} // namespace feditor
