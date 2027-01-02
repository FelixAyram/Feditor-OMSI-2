#include "engine/scripts.hpp"
#include "engine/words.hpp"

#include "gfx/common/texture_files.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/sco_types.hpp"

#include <algorithm>
#include <chrono>

namespace feditor {
namespace osco = omsi::sco;
using Clock = std::chrono::steady_clock;
namespace {
constexpr float k_reach = 230.f; // metres round the eye in which scripts run (the picture shows them up to 200)
bool same(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}
} // namespace

Scripts::Scripts(Textures& tex, fs::path omsi) : tex_(tex), omsi_(std::move(omsi)) {
    t_ = std::thread([this] { run(); });
}
Scripts::~Scripts() {
    {
        std::lock_guard lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    t_.join();
}
void Scripts::tiles(std::vector<std::shared_ptr<TileBuild>> t) {
    std::lock_guard lk(mu_);
    tiles_ = std::move(t), fresh_ = true;
}
void Scripts::step(const V3& eye, float hour, bool night) {
    night_ = night;
    {
        std::lock_guard lk(mu_);
        eye_ = eye, hour_ = hour, wanted_ = true;
    }
    cv_.notify_all();
}
std::shared_ptr<const LiveMap> Scripts::live() const {
    std::lock_guard lk(mu_);
    return live_;
}
std::shared_ptr<const std::vector<Scripts::Light>> Scripts::lights() const {
    std::lock_guard lk(mu_);
    return lights_;
}
std::shared_ptr<const std::vector<Lamp>> Scripts::lit() const {
    std::lock_guard lk(mu_);
    return lit_;
}
void Scripts::date(int y, int m, int d, int n) {
    std::lock_guard lk(mu_);
    date_[0] = y, date_[1] = m, date_[2] = d, date_[3] = n;
}
Scripts::Count Scripts::count() const {
    std::lock_guard lk(mu_);
    return count_;
}

void Scripts::run() {
    setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 5);
    auto last = Clock::now();
    for (;;) {
        std::vector<std::shared_ptr<TileBuild>> t;
        bool fresh = false;
        V3 eye;
        {
            std::unique_lock lk(mu_);
            cv_.wait(lk, [&] { return stop_ || wanted_; });
            if (stop_) return;
            wanted_ = false, eye = eye_;
            fresh = std::exchange(fresh_, false);
            if (fresh) t = std::move(tiles_), tiles_.clear();
            host_.set_date(date_[0], date_[1], date_[2], date_[3]);
            host_.set_time_of_day(hour_ < 0 ? -1.f : hour_ * 3600.f);
        }
        const auto now = Clock::now();
        try {
            if (fresh) {
                all_.clear(), models_.clear(), lamps_.clear();
                for (const auto& b : t) {
                    all_.insert(all_.end(), b->scripted.begin(), b->scripted.end());
                    lamps_.insert(lamps_.end(), b->lamps.begin(), b->lamps.end());
                    models_.insert(models_.end(), b->scripted_models.begin(), b->scripted_models.end());
                }
                t.clear();
                // what the map's author wrote is handed over once: again it would wipe what the script wrote since
                auto list = all_;
                std::unordered_map<std::int32_t, std::vector<std::string>> now;
                for (auto& o : list) {
                    const auto it = written_.find(o.id);
                    now[o.id] = o.strings;
                    if (it != written_.end() && it->second == o.strings) o.strings.clear();
                }
                written_ = std::move(now);
                host_.sync(list, omsi_);
            }
            turn(std::min(0.5f, std::chrono::duration<float>(now - last).count()), eye);
        } catch (const std::exception& e) {
            omsi::log::error(std::string("scripts of the map: ") + e.what());
        }
        last = now;
        const auto took = Clock::now() - now;
        std::unique_lock lk(mu_);
        count_.ms += (std::chrono::duration<float, std::milli>(took).count() - count_.ms) * 0.1f;
        // (fifteen times a second, and never more than a third of a core)
        cv_.wait_for(lk, std::max<Clock::duration>(std::chrono::milliseconds(66) - took, took * 2), [&] { return stop_; });
        if (stop_) return;
    }
}
void Scripts::turn(float dt, const V3& eye) {
    ++n_;
    host_.tick_near(std::max(dt, 0.001f), eye.x, eye.y, k_reach, all_);
    auto out = std::make_shared<LiveMap>();
    auto lamps = std::make_shared<std::vector<Light>>();
    int scripts = 0;
    for (std::size_t i = 0; i < all_.size(); ++i) {
        const auto& o = all_[i];
        scripts += host_.script_state(o.id) == 2;
        for (int k = 0; k < 32; ++k) { // (it gives the last one for any number beyond)
            const auto* sco = k ? nullptr : osco::load_sco(o.sco_path);
            if (!k && (!sco || !sco->traffic_lights_group)) break;
            const int p = host_.traffic_light_phase(o.id, k);
            if (p < 0) break;
            lamps->push_back({o.id, k, p});
        }
        if (!models_[i] || std::hypot(static_cast<float>(o.position.x) - eye.x, static_cast<float>(o.position.y) - eye.y) > k_reach) continue;
        show(o, *models_[i], dt, (*out)[o.id]);
    }
    auto lit = std::make_shared<std::vector<Lamp>>();
    for (const auto& l : lamps_) {
        if (std::hypot(l.at.x - eye.x, l.at.y - eye.y) > (l.glow > 0 ? 420.f : 130.f)) continue;
        float on = night_ ? 1.f : 0.f;
        if (!l.variable.empty() && !same(l.variable, "NightlightA") && l.variable != "0") on = std::clamp(host_.float_var(l.object, l.variable), 0.f, 1.f);
        if (on < 0.02f) continue;
        lit->push_back(l);
        lit->back().rgb = l.rgb * on;
    }
    if (n_ % 300 == 0) std::erase_if(moves_, [&](const auto& m) { return n_ - m.second->used > 300; });
    std::lock_guard lk(mu_);
    count_.objects = static_cast<int>(all_.size()), count_.scripts = scripts, count_.seen = static_cast<int>(out->size());
    lit_ = std::move(lit), live_ = std::move(out), lights_ = std::move(lamps);
}
void Scripts::show(const om::MapObjectInst& o, const Model& m, float dt, Live& l) {
    const auto* sco = osco::load_sco(o.sco_path);
    if (!sco) return;
    const auto var = [&](const std::string& name) { return same(name, "NightlightA") ? (night_ ? 1.f : 0.f) : host_.float_var(o.id, name); }; // (that one is the game's own)
    for (const auto& v : m.vars) l.vals.push_back(var(v));
    l.shown.resize(sco->meshes.size());
    bool moving = false;
    for (std::size_t k = 0; k < l.shown.size(); ++k) l.shown[k] = host_.mesh_visible(o, static_cast<int>(k), *sco), moving |= !sco->meshes[k].animations.empty();
    if (moving) {
        auto& a = moves_[o.id];
        if (!a) {
            a = std::make_unique<Moves>();
            a->how.cfg_path = sco->sco_path;
            omsi::model_cfg::ModelCfgLod lod;
            for (const auto& q : sco->meshes) {
                omsi::model_cfg::ModelCfgMeshEntry e;
                e.mesh_file = omsi::path_utf8(q.mesh_file), e.animations = q.animations;
                lod.meshes.push_back(std::move(e));
            }
            a->how.lods.push_back(std::move(lod));
            a->now.init(a->how);
        }
        a->used = n_;
        a->now.update(a->how, std::min(dt, 0.25f), var);
        for (const auto& f : a->now.matrices_dx_transposed()) {
            Mat t;
            std::memcpy(&t, f.data(), sizeof(float) * 16);
            l.meshes.push_back(DirectX::XMMatrixTranspose(t));
        }
    }
    const auto named = [&](const std::string& name) { // a string of the script, else what the map's author wrote for it
        auto s = host_.string_var(o.id, name);
        for (std::size_t k = 0; s.empty() && k < sco->string_var_names.size() && k < o.strings.size(); ++k)
            if (sco->string_var_names[k] == name) s = o.strings[k];
        return s;
    };
    for (const auto& t : sco->text_textures) {
        const auto k = static_cast<std::size_t>(std::max(0, t.source_index));
        std::string name = t.string_var, s;
        if (name.empty() && t.source_index >= 0 && k < sco->string_var_names.size()) name = sco->string_var_names[k];
        if (!name.empty()) s = named(name);
        if (s.empty() && t.source_index >= 0 && k < o.strings.size()) s = o.strings[k];
        l.texts.push_back(words(t, s));
    }
    if (m.named.empty()) return;
    l.texts.resize(1000 + m.named.size(), nullptr);
    for (std::size_t k = 0; k < m.named.size(); ++k) {
        const auto& [label, owner] = m.named[k];
        auto& to = l.texts[1000 + k];
        if (label[0] != '\n') {
            auto s = named(label);
            if (s.empty() && !o.strings.empty()) s = o.strings.front();
            if (!s.empty()) to = file(omsi::text_path(owner), s, true);
            continue;
        }
        for (const auto& c : sco->ctc) { // the variable is the scheme's number
            const int i = static_cast<int>(std::floor(var(c.var) + 0.001f));
            if (i < 0 || i >= static_cast<int>(c.schemes.size())) continue;
            const auto& scheme = c.schemes[static_cast<std::size_t>(i)];
            for (const auto& [called, f] : scheme.textures)
                if (same(called, label.substr(1)) && !f.empty()) to = tex_.get(scheme.dir / omsi::text_path(f), !owner.empty());
        }
    }
}
Texture* Scripts::words(const osco::ScoTextTexture& how, const std::string& s) {
    if (s.empty()) return nullptr;
    const std::string key = how.font_name + "|" + std::to_string(how.width) + "x" + std::to_string(how.height) + "|" + std::to_string(how.color_mode) + "|" + std::to_string(how.r << 16 | how.g << 8 | how.b) + "|" +
                            std::to_string(how.align) + "|" + std::to_string(how.letter_spacing) + "|" + s;
    if (const auto it = made_.find(key); it != made_.end()) return it->second;
    auto im = draw_words(how, s, omsi_);
    if (!im) return nullptr; // (its font is being read: the next time round)
    return made_[key] = tex_.get_own("map|" + key, std::make_shared<std::vector<std::uint8_t>>(std::move(im->rgba)), static_cast<int>(im->width), static_cast<int>(im->height));
}
Texture* Scripts::file(const fs::path& owner, const std::string& name, bool alpha) {
    const std::string key = omsi::path_utf8(owner) + "\n" + name;
    if (const auto it = made_.find(key); it != made_.end()) return it->second;
    const auto f = omsi::gfx::dx12::resolve_object_texture(owner, owner, name);
    return made_[key] = f ? tex_.get(*f, alpha) : nullptr;
}
} // namespace feditor

// (the objects' own sounds are not played on the phone: without the PC's player nothing ever sets one)
#include "omsi/sound/sound_runtime.hpp"
void omsi::sound::SoundRuntime::fire_trigger(const std::string&, std::string_view) {}
