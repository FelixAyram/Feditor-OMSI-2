#pragma once
// The traffic lights as objects: a country's heads (signal_looks.hpp) on their post, on another's, or on an arm over the road.
// They follow the crossing they are linked to as the game's own do: [trafficlight], the light's number as their text,
// TrafficLightPhase in their script.
#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/signal_looks.hpp"

namespace omsi::routegen {

struct SignalObject {
    enum Kind : signed char { post, head, arm, walker_post, walker } kind = post; // head, walker: on another's post
    bool old = false; // (SignalLook::old_ones)
    bool low = false; // a small one at the drivers' height too
    std::vector<float> over; // arm: its heads, so far from the post
    bool left = false;       // ... to the left of where they look, else to the right
};
enum class SignalPart : signed char { body, red, yellow, green, digit }; // (digit: 1..7 the tens, 10..19 the ones)

// All stand at their post's foot and look towards +y.
[[nodiscard]] std::string signal_stem(const SignalLook& l, const SignalObject& o); // the .sco's name
[[nodiscard]] std::string signal_lens(const SignalLook& l, const SignalObject& o); // the same of its lenses' files, before _rojo, _amarillo, _verde
[[nodiscard]] o3d::WritableMesh signal_mesh(const SignalLook& l, const SignalObject& o, SignalPart part, int digit = 0);
[[nodiscard]] std::string signal_script(const SignalLook& l, const SignalObject& o); // its .osc: Red, Yellow, Green, Tens, Ones
[[nodiscard]] Image signal_sheet(const SignalLook& l);
// <dir>\<stem>.sco and all it needs, unless it is there. False: could not be written.
bool write_signal_sco(const std::filesystem::path& dir, const SignalLook& l, const SignalObject& o);

} // namespace omsi::routegen
