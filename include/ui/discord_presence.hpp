#pragma once
// Discord's «Playing Feditor» on the user's profile, with buttons to the web page and the Discord server. Through the pipe of
// the Discord program on this PC; without it, or switched off, nothing happens. Never the map's name nor any file's.
namespace omsi::ui::discord {
enum class Doing { Editing, Driving, Walking };
// once a frame (cheap); on: Ajustes > «Mostrar en Discord que uso Feditor»
void frame(bool on, Doing doing);
// (false: this build has no Discord application of its own yet - no switch for it then)
[[nodiscard]] bool available();
} // namespace omsi::ui::discord
