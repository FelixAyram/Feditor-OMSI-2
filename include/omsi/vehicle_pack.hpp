#pragma once
// Feditor's vehicle pack: our own cars, a download of its own beside the editor's on the project's GitHub releases. Without
// it the traffic is the map's. It is unpacked into <editor>/packs/vehicles, which an update of the editor leaves alone.
#include <filesystem>
#include <string>

namespace omsi::vehicle_pack {

// (not .zip: the editors out there update from the first .zip of the latest release, and would unpack this one)
inline constexpr const char* kFile = "Feditor-vehicles.pack";
inline constexpr const char* kRelease = "v1.49"; // the release it is attached to
inline constexpr int kMegabytes = 34;

enum class State { None, Downloading, Ready, Failed };
struct Status {
    State state = State::None;
    float progress = 0.f; // 0..1
};

[[nodiscard]] std::filesystem::path folder();   // where it is, or would be
[[nodiscard]] Status status();
[[nodiscard]] bool outdated();                  // one of an earlier editor (before the 1.49: its train has no hands on the gauges)
void download();                                // on a thread of its own; status() tells
bool remove();                                  // false: something holds it open
bool unpack(const std::filesystem::path& pack); // a file the user has already

// The pack's metro, train, trolleybus and tram-bus (tools/own_transit) into the game: Vehicles/Feditor_Transporte, and
// their .zug and sign font into Trains and Fonts. What is there already stays. On a worker; files written, -1 failed.
int install_transit(const std::filesystem::path& omsi_root);

} // namespace omsi::vehicle_pack
