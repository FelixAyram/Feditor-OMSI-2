#pragma once

#include "omsi/map_types.hpp"
#include "omsi/sco_types.hpp"
#include "omsi/script/osc_vm.hpp"
#include "omsi/script/var_registry.hpp"
#include "omsi/tt_types.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace omsi::map_script {

// OMSI TFileObject.myvarparent_IDCode: child looks up parent crossing / script owner.
[[nodiscard]] std::int32_t resolve_var_owner(std::int32_t object_id,
                                               const std::unordered_map<std::int32_t, std::int32_t>& varparent_by_id);

class MapSceneryScriptHost {
public:
    // a bus due at a stop: its line, its terminus, when (seconds of the day)
    struct StopArrival {
        std::string line, terminus;
        float time_sec = 0.f;
    };
    // Departure boards ((M.V.GetArrBusLine / Terminus / TimeDiff), e.g. BusstopDisplay.sco): the buses the
    // timetable brings to each stop (map object id of the busstop; the board's [varparent] or itself)
    void set_timetable(const tt::TimeTableData& tt);
    [[nodiscard]] bool wants_arrivals() const { return wants_arrivals_; }
    [[nodiscard]] std::size_t timetable_stop_count() const { return schedule_.size(); }

    void reset();
    // Incremental: add VMs for new IDs, drop gone IDs, do not re-init survivors.
    void sync(const std::vector<map::MapObjectInst>& objects, const std::filesystem::path& omsi_root);
    // While attached objects are still going down: only the objects added at the end since the last call (a slice of
    // them). Nothing else is looked at; sync() goes over everything once they are all there.
    void sync_new(const std::vector<map::MapObjectInst>& objects, const std::filesystem::path& omsi_root);
    // (nothing left for sync_new)
    [[nodiscard]] bool synced_all(const std::vector<map::MapObjectInst>& objects) const {
        return synced_n_ == objects.size() && (objects.empty() || objects.back().id == synced_last_id_);
    }
    // Let go of the scripts of objects no longer on the map, `most` at a time; true: none is left
    bool drop_gone(const std::function<bool(std::int32_t)>& here, std::size_t most) {
        const auto go = [&](auto& m) {
            for (auto it = m.begin(); it != m.end();) {
                if (here(it->first)) {
                    ++it;
                    continue;
                }
                if (most == 0) return false;
                --most;
                it = m.erase(it);
            }
            return true;
        };
        const bool a = go(scripts_);
        return go(controllers_) && a;
    }
    void refresh_traffic_indices(const std::vector<map::MapObjectInst>& objects);
    void apply_map_strings(const map::MapObjectInst& obj, const std::vector<std::string>& string_var_names);

    void tick(float dt_sec);
    // Current phase of light `light_index` in the [trafficlights] group of object `object_id`
    // (OMSI phases: 0..5 red / red-yellow / yellow, 6..8 green), -1 when the object has no group.
    [[nodiscard]] int traffic_light_phase(std::int32_t object_id, int light_index) const;
    // seconds into the cycle of an object's traffic light group (its own clock, x5 included); < 0: none
    [[nodiscard]] float traffic_light_elapsed(std::int32_t object_id) const;
    // hold that clock at a time of the cycle (the timeline's play head); called every frame while it is held
    void hold_traffic_light(std::int32_t object_id, float elapsed) {
        if (const auto it = controllers_.find(object_id); it != controllers_.end() && it->second.started) it->second.elapsed = elapsed;
    }
    // OMSI-like: only advance scripts near the player/camera (skip far tiles).
    void tick_near(float dt_sec, float cam_x, float cam_y, float max_dist_m,
                   const std::vector<map::MapObjectInst>& objects);

    // Editor: speed up traffic light cycles (e.g. 5x for preview).
    void set_traffic_time_scale(float scale) { traffic_time_scale_ = (scale > 0.f) ? scale : 1.f; }
    // The time of day the scripts see, in seconds (the phone's game has an hour of its own); < 0: the computer's clock
    void set_time_of_day(float seconds) { day_sec_ = seconds; }
    void set_date(int year, int month, int day, int day_of_year) { date_[0] = year, date_[1] = month, date_[2] = day, date_[3] = day_of_year; } // year 0: the computer's
    [[nodiscard]] float traffic_time_scale() const { return traffic_time_scale_; }

    [[nodiscard]] bool mesh_visible(const map::MapObjectInst& obj, int sco_mesh_index,
                                    const sco::SceneryObject& sco) const;

    [[nodiscard]] std::int32_t var_owner_of(std::int32_t object_id) const;
    // diagnostics: 0 no instance, 1 instance without a compiled script, 2 running script
    [[nodiscard]] int script_state(std::int32_t object_id) const {
        const auto it = scripts_.find(object_id);
        return it == scripts_.end() ? 0 : (it->second.loaded ? 2 : 1);
    }
    [[nodiscard]] float float_var(std::int32_t object_id, std::string_view name) const;
    // A click on a [mouseevent] of the object: its trigger, and `_off` when the button is let go. False: its script has none
    bool mouse_event(std::int32_t object_id, const std::string& event, bool pressed);
    [[nodiscard]] std::string string_var(std::int32_t object_id, std::string_view name) const;

private:
    struct TrafficController {
        std::int32_t object_id = 0;
        sco::ScoTrafficLightsGroup group{};
        float elapsed = 0.f;
        bool started = false; // clock seeded from the time of day on the first advance
        mutable std::int8_t demand = -1; // whether one of its lights is a level crossing's (-1: not looked at yet)
    };

    struct ScriptInstance {
        std::int32_t object_id = 0;
        std::int32_t var_owner_id = 0;
        int traffic_light_index = 0;
        int far_phase = -1000; // the phase its lamps were last set to while out of the script radius
        script::VarRegistry vars;
        std::vector<float> floats;
        std::vector<std::string> strings;
        script::OscVM vm;
        bool loaded = false;
        std::int32_t stop_id = 0; // the busstop its departure board shows (0: none)
        std::unordered_set<std::filesystem::path::string_type> merged_from; // .sco of its [varparent] children whose variables it has already
    };
    std::unordered_map<std::int32_t, std::vector<StopArrival>> schedule_; // by stop, sorted by time
    float now_sec_ = 0.f;
    float day_sec_ = -1.f;
    int date_[4] = {0, 0, 0, 0};
    bool wants_arrivals_ = false;
    void handle_callback(std::int32_t object_id, std::string_view name, script::OscVM& vm);

    std::unordered_map<std::int32_t, std::int32_t> varparent_by_id_;
    std::unordered_map<std::int32_t, TrafficController> controllers_;
    std::unordered_map<std::int32_t, ScriptInstance> scripts_;
    // Immutable global scenery varlists are shared as a template during sync. The
    // old code reopened/reparsed the same OMSI-wide lists for every scripted object.
    script::VarRegistry scenery_vars_template_;
    std::filesystem::path scenery_vars_root_;
    bool scenery_vars_template_ready_ = false;
    // Compiled .osc per SCO path (+ its merged var layout): new instances copy it instead of re-reading and
    // re-parsing the same script files (a stream diff adding 600+ objects parsed them 600+ times on the UI thread).
    std::unordered_map<std::string, script::OscVM> vm_template_by_sco_;
    std::unordered_map<std::string, bool> vm_template_ok_;
    float traffic_time_scale_ = 1.f;
    std::unordered_map<std::string, script::VarRegistry> vars_by_sco_; // merged variable layout by .sco (since the last sync)
    std::size_t synced_n_ = 0;        // objects looked at so far, and the id of the last of them (sync_new)
    std::int32_t synced_last_id_ = 0;
    // Objects whose .sco has neither script nor traffic lights (nearly all of a map), with a print of its path: passed
    // over without asking for the .sco - three look-ups by path for each of 50 000 objects were 50 ms of a frame.
    std::unordered_map<std::int32_t, std::uint32_t> plain_;
    void sync_part(const std::vector<map::MapObjectInst>& all, const std::filesystem::path& omsi_root, std::size_t first,
                   std::size_t count, bool whole);

    [[nodiscard]] const ScriptInstance* instance(std::int32_t object_id) const;
    [[nodiscard]] float inst_var(const ScriptInstance& inst, std::string_view name) const;
    void set_inst_var(ScriptInstance& inst, std::string_view name, float value) const;
    void advance_controller(TrafficController& ctl, float dt_sec);
    [[nodiscard]] int phase_at(const sco::ScoTrafficLight& tl, float elapsed, float cycle) const;
};

} // namespace omsi::map_script
