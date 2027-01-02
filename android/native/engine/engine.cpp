#include "engine/engine.hpp"

#include "omsi/logger.hpp"

#include <algorithm>

namespace feditor {
Engine::Engine(fs::path cache, int threads) {
    jobs_ = std::make_unique<Jobs>(threads);
    tex_ = std::make_unique<Textures>(*jobs_, std::move(cache));
    draw_ = std::make_unique<Renderer>(*tex_);
    profile(1);
}
Engine::~Engine() { jobs_ = nullptr; }

void Engine::profile(int i) {
    prof_i_ = std::clamp(i, 0, 4);
    const int old = prof_.texture_edge;
    prof_ = k_profiles[prof_i_];
    tex_->set_limits(prof_.texture_edge, prof_.texture_bytes);
    tex_->set_aniso(prof_.relief ? 8.f : prof_.rich ? 4.f : 1.f);
    if (old != prof_.texture_edge && gl_) tex_->release_all();
}
bool Engine::open(const fs::path& omsi, const fs::path& cfg, std::string& error) {
    close();
    auto s = std::make_unique<Scene>(*tex_, omsi);
    if (!s->open(cfg, error)) return false;
    scene_ = std::move(s);
    scripts_ = std::make_unique<Scripts>(*tex_, omsi);
    // where its author left the camera, if a tile is there; else the middle of the map
    const auto& c = scene_->global().mapcam;
    const auto keys = scene_->tiles();
    TileKey k = keys[keys.size() / 2];
    float ox, oy, size;
    V3 at;
    if (c.valid && scene_->has({c.grid_x, c.grid_y})) {
        k = {c.grid_x, c.grid_y};
        scene_->corner(k, ox, oy, size);
        at = {ox + static_cast<float>(c.position.x), oy + static_cast<float>(c.position.y), 0};
    } else scene_->corner(k, ox, oy, size), at = {ox + size / 2, oy + size / 2, 0};
    (void)scene_->heights(k);
    at.z = scene_->ground_z(at.x, at.y);
    orbit = {at, 20, 45, 150};
    free_camera = false;
    return true;
}
void Engine::close() {
    scripts_ = nullptr;
    draw_->live = nullptr;
    jobs_->clear();
    jobs_->wait();
    if (sitter_ && sitter_->street && sitter_->model && gl_) draw_->delete_model(*sitter_->model);
    sitter_ = nullptr;
    actors.clear();
    {
        std::lock_guard lk(done_mu_);
        done_.clear();
    }
    asked_.clear(), empty_.clear();
    draw_->hidden_objects.clear(), draw_->hidden_splines.clear(), draw_->marked_object = draw_->marked_spline = 0, draw_->lines.clear();
    if (scene_) {
        if (gl_) {
            draw_->drop_tiles();
            scene_->each_model([&](Model& m) { draw_->delete_model(m); });
            tex_->release_all();
        }
        scene_ = nullptr;
    }
}
bool Engine::gl_start(std::string& error) { return gl_ = draw_->start(error); }
void Engine::gl_stop() {
    if (!gl_) return;
    jobs_->wait();
    draw_->stop();
    if (scene_) scene_->each_model([&](Model& m) { draw_->delete_model(m); });
    tex_->release_all();
    gl_lost();
}
void Engine::gl_lost() {
    gl_ = false;
    // (their triangles went with it: models are read again)
    jobs_->clear(), jobs_->wait();
    {
        std::lock_guard lk(done_mu_);
        done_.clear();
    }
    asked_.clear();
    tex_->forget_gl();
    auto old = std::move(draw_);
    draw_ = std::make_unique<Renderer>(*tex_);
    draw_->size(old->width(), old->height());
    draw_->hidden_objects = old->hidden_objects, draw_->hidden_splines = old->hidden_splines, draw_->helpers = old->helpers;
    draw_->light = old->light;
    old = nullptr;
    if (scene_) scene_->forget_models();
}
void Engine::free_memory(bool all) {
    if (!gl_ || !scene_) return;
    tex_->trim(all ? 0 : prof_.texture_bytes / 2);
    scene_->drop_models([&](Model& m) { draw_->delete_model(m); });
    std::vector<TileKey> have;
    if (!all)
        for (const auto& [k, g] : draw_->tiles()) have.push_back(k);
    scene_->forget_far(have);
}
std::size_t Engine::memory_used() const { return tex_->bytes() + draw_->stats().mesh_bytes; }
std::shared_ptr<TileBuild> Engine::built(TileKey k) const {
    const auto it = draw_->tiles().find(k);
    return it == draw_->tiles().end() ? nullptr : it->second.b;
}

void Engine::stream() {
    const V3 eye = free_camera ? focus : camera.eye;
    const V3 to = free_camera ? focus : orbit.at;
    struct Want {
        TileKey k;
        float d;
    };
    std::vector<Want> want;
    const auto dist = [&](TileKey k) {
        float ox, oy, size;
        scene_->corner(k, ox, oy, size);
        const auto off = [&](const V3& p) {
            const float dx = std::max({ox - p.x, 0.f, p.x - ox - size}), dy = std::max({oy - p.y, 0.f, p.y - oy - size});
            return std::hypot(dx, dy);
        };
        return std::min(off(to), off(eye) * 1.3f);
    };
    // (only the cells around: a big map has thousands)
    const int reach = static_cast<int>(prof_.view / om::kStandardTileMeters) + 2;
    for (const V3& c : {to, eye}) {
        const auto mid = scene_->tile_at(c.x, c.y);
        for (int x = -reach; x <= reach; ++x)
            for (int y = -reach; y <= reach; ++y) {
                const TileKey k{mid.x + x, mid.y + y};
                if (!scene_->has(k) || std::any_of(want.begin(), want.end(), [&](const Want& w) { return w.k == k; })) continue;
                if (const float d = dist(k); d < prof_.view) want.push_back({k, d});
            }
    }
    std::sort(want.begin(), want.end(), [](const Want& a, const Want& b) { return a.d < b.d; });
    std::vector<TileKey> gone;
    for (const auto& [k, g] : draw_->tiles())
        if (dist(k) > prof_.view + 120.f) gone.push_back(k);
    for (const auto k : gone) draw_->drop_tile(k), tiles_new_ = true;
    if (!gone.empty()) {
        std::vector<TileKey> have;
        for (const auto& w : want) have.push_back(w.k);
        scene_->forget_far(have);
    }
    std::vector<std::shared_ptr<TileBuild>> fresh;
    {
        std::lock_guard lk(done_mu_);
        if (!done_.empty()) fresh.push_back(std::move(done_.front())), done_.erase(done_.begin()); // (one a picture: no jerks)
    }
    for (auto& b : fresh) {
        const TileKey k{b->gx, b->gy};
        asked_.erase(k);
        draw_->put_tile(std::move(b));
        tiles_new_ = true;
    }
    for (const auto& w : want) {
        if (asked_.size() >= 2) break;
        if (asked_.count(w.k) || empty_.count(w.k)) continue;
        const auto it = draw_->tiles().find(w.k);
        if (it != draw_->tiles().end() && it->second.b->version == scene_->version(w.k)) continue;
        asked_.insert(w.k);
        jobs_->add(it != draw_->tiles().end() ? -1.f : w.d / prof_.view, [this, k = w.k] {
            std::shared_ptr<TileBuild> b;
            try {
                b = scene_->build(k);
            } catch (const std::exception& e) {
                omsi::log::error(std::string("tile not built: ") + e.what());
            }
            if (!b) b = std::make_shared<TileBuild>(), b->gx = k.x, b->gy = k.y, b->version = scene_->version(k);
            std::lock_guard lk(done_mu_);
            done_.push_back(std::move(b));
        });
    }
    if (++n_ % 240 == 0) scene_->drop_models([&](Model& m) { draw_->delete_model(m); });
}
bool Engine::ready() {
    std::lock_guard lk(done_mu_);
    return asked_.empty() && done_.empty() && jobs_->pending() == 0 && tex_->waiting() == 0;
}

void Engine::look_at(const V3& p, float dist) { orbit.at = p, orbit.dist = dist, glide_x_ = glide_y_ = 0; }
void Engine::move_camera(float dt) {
    if (free_camera) return;
    if (f_.empty() && (std::fabs(glide_x_) > 0.05f || std::fabs(glide_y_) > 0.05f)) {
        orbit.at.x += glide_x_ * dt, orbit.at.y += glide_y_ * dt;
        const float k = std::exp(-5.f * dt);
        glide_x_ *= k, glide_y_ *= k;
    }
    orbit.tilt = std::clamp(orbit.tilt, 4.f, 89.f), orbit.dist = std::clamp(orbit.dist, 3.f, 1500.f);
    orbit.at.z += (scene_->ground_z(orbit.at.x, orbit.at.y) - orbit.at.z) * std::min(1.f, dt * 6.f);
    const float y = orbit.yaw * k_deg, t = orbit.tilt * k_deg;
    camera.dir = {std::sin(y) * std::cos(t), std::cos(y) * std::cos(t), -std::sin(t)};
    camera.eye = orbit.at - camera.dir * orbit.dist;
    camera.eye.z = std::max(camera.eye.z, scene_->ground_z(camera.eye.x, camera.eye.y) + 1.f);
    camera.fov = (draw_->height() > draw_->width() ? 62.f : 45.f) * k_deg, camera.roll = 0;
}
bool Engine::on_ground(float x, float y, V3& p) {
    const V3 d = draw_->ray(camera, x, y);
    if (d.z > -0.02f) return false;
    float z = orbit.at.z;
    for (int i = 0; i < 4; ++i) { // (the height there, then the point at that height)
        p = camera.eye + d * ((z - camera.eye.z) / d.z);
        z = scene_->ground_z(p.x, p.y);
    }
    return (p - camera.eye).len() < 4000.f;
}
void Engine::touch(const Touch& t) {
    if (!scene_) return;
    now_ = t.t;
    auto it = std::find_if(f_.begin(), f_.end(), [&](const F& f) { return f.id == t.id; });
    const float slop = static_cast<float>(std::min(draw_->width(), draw_->height())) * 0.018f;
    const auto plane = [&](float x, float y, V3& p) { // (the plane of the point looked at, so that the grabbed point stays under the finger)
        const V3 d = draw_->ray(camera, x, y);
        if (d.z > -0.03f) return false;
        p = camera.eye + d * ((orbit.at.z - camera.eye.z) / d.z);
        return true;
    };
    const auto own = [&] { return std::count_if(f_.begin(), f_.end(), [](const F& f) { return !f.theirs; }); };
    if (t.action == Touch::down) {
        const bool theirs = fingers && fingers->touch(t);
        if (it != f_.end()) f_.erase(it);
        f_.push_back({t.id, t.x, t.y, t.x, t.y, t.t, false, theirs});
        grabbed_ = false, glide_x_ = glide_y_ = 0;
        if (own() == 1) held_ = many_ = false;
        else if (own() > 1) many_ = true;
        return;
    }
    if (it == f_.end()) return;
    if (it->theirs) {
        fingers->touch(t);
        if (t.action == Touch::up || t.action == Touch::cancel) f_.erase(it);
        return;
    }
    if (t.action == Touch::up || t.action == Touch::cancel) {
        const F f = *it;
        f_.erase(it);
        grabbed_ = false;
        if (t.action == Touch::up && !f.moved && !held_ && !many_ && t.t - f.t0 < 0.45 && fingers) fingers->tap(f.x0, f.y0);
        return;
    }
    const float ox = it->x, oy = it->y;
    it->x = t.x, it->y = t.y;
    if (!it->moved && std::hypot(t.x - it->x0, t.y - it->y0) < slop) return;
    it->moved = true;
    if (free_camera) return;
    std::vector<F*> m;
    for (auto& f : f_)
        if (!f.theirs) m.push_back(&f);
    if (m.size() == 1 && !many_) {
        V3 a, b;
        if (plane(ox, oy, a) && plane(t.x, t.y, b)) {
            V3 d = a - b;
            const float most = orbit.dist * 0.6f; // (near the horizon a hair's move is a mile)
            if (const float l = std::hypot(d.x, d.y); l > most) d = d * (most / l);
            orbit.at.x += d.x, orbit.at.y += d.y;
            glide_x_ = glide_x_ * 0.5f + d.x * 15.f, glide_y_ = glide_y_ * 0.5f + d.y * 15.f;
            move_camera(0.f);
        }
    } else if (m.size() >= 2) {
        const F* other = m[0]->id == t.id ? m[1] : m[0];
        const float l0 = std::hypot(ox - other->x, oy - other->y), l1 = std::hypot(t.x - other->x, t.y - other->y);
        if (l0 > 20 && l1 > 20) {
            orbit.dist = std::clamp(orbit.dist * l0 / l1, 3.f, 1500.f);
            float a = std::atan2(t.y - other->y, t.x - other->x) - std::atan2(oy - other->y, ox - other->x);
            while (a > 3.14159f) a -= 6.28319f;
            while (a < -3.14159f) a += 6.28319f;
            orbit.yaw -= a / k_deg;
        }
        orbit.tilt += (t.y - oy) * 45.f / static_cast<float>(std::max(1, draw_->height())); // (each finger half)
        move_camera(0.f);
    }
}

void Engine::frame(float dt, GLuint target) {
    tex_->begin_frame();
    if (!scene_) {
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glClearColor(0.09f, 0.11f, 0.14f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return;
    }
    now_ += dt;
    if (f_.size() == 1 && !f_[0].moved && !f_[0].theirs && !held_ && !many_ && now_ - f_[0].t0 > 0.5) {
        held_ = true;
        if (fingers) fingers->hold(f_[0].x0, f_[0].y0);
    }
    move_camera(dt);
    if (fingers) fingers->before_draw(dt);
    stream();
    if (scripts_on) {
        if (std::exchange(tiles_new_, false)) {
            std::vector<std::shared_ptr<TileBuild>> v;
            for (const auto& [k, g] : draw_->tiles()) v.push_back(g.b);
            scripts_->tiles(std::move(v));
        }
        scripts_->step(camera.eye, hour, draw_->light.night);
        draw_->live = scripts_->live();
        draw_->lamps.clear();
        if (const auto l = scripts_->lit()) draw_->lamps = *l;
    } else draw_->live = nullptr, draw_->lamps.clear();
    draw_->lamps.insert(draw_->lamps.end(), lamps.begin(), lamps.end());
    tex_->upload(1500u << 10);
    draw_->draw(camera, prof_, actors, target);
    if (tex_->bytes() > prof_.texture_bytes) tex_->trim(prof_.texture_bytes * 9 / 10);
}
} // namespace feditor
