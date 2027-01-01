#pragma once
// Traffic lights: BeamNG's signals.json on one side, a crossing's [traffic_lights_group] on the other. Both are read into
// the same thing: what each light shows along a cycle that starts at second 0.
// (documentation.beamng.com/modding/levels/level_formats/signals)
#include "beamng_convert/common.hpp"
#include "omsi/sco_types.hpp"

namespace omsi::beamng_map {

enum class Show : signed char { red, red_yellow, green, yellow, off };
struct Shown {
    Show what = Show::red;
    double seconds = 0;
};
using Cycle = std::vector<Shown>; // as long as its group's; no two neighbours alike

struct LightGroup {
    double cycle = 0;
    std::vector<Cycle> lights;
};
[[nodiscard]] LightGroup group_of(const sco::ScoTrafficLightsGroup& g);
[[nodiscard]] Show shown_at(const Cycle& c, double second);
[[nodiscard]] bool waits_for_a_train(const sco::ScoTrafficLightsGroup& g); // a level crossing: no clock runs it

struct SignalPoint { // where the vehicles it is for have to stop
    std::string name, group;
    V3 pos, dir;       // dir: the way they come
    int seq = -1, light = 0; // -1: no clock runs it
};
struct Signals {
    std::vector<LightGroup> groups;
    std::vector<SignalPoint> points;
    int signs = 0;    // stop, yield and the like
    int still = 0;    // that no clock runs, or that are switched off
    int flashing = 0; // states that flash
};
// definitions: the level's signalControllerDefinitions.json, or null.
[[nodiscard]] Signals read_signals(const bng::JsonValue& signals, const bng::JsonValue& definitions);
// signals.json; the second: its signalControllerDefinitions.json, "" when the game's own states are enough.
[[nodiscard]] std::pair<std::string, std::string> write_signals(const Signals& s);

// A head's lenses, in its own coordinates.
struct Lamp {
    int light = 0; // 0 red, 1 yellow, 2 green
    V3 at, dir;
    double r = 0.1;
};
[[nodiscard]] std::vector<Lamp> lamps_of(const sco::SceneryObject& sc);
[[nodiscard]] std::string lamps_text(const std::vector<Lamp>& v); // for a field of the scene, and back
[[nodiscard]] std::vector<Lamp> lamps_from(const std::string& s);
[[nodiscard]] Part lamp_disc(const Lamp& l);

} // namespace omsi::beamng_map
