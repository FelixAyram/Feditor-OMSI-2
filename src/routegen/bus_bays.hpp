#pragma once
// Bus bays (dársenas): which of a line's stops may have one, as the aerial photo shows it, and the street made wider where
// the user says that there is one: what the photo shows is only suggested, nothing is drawn because of it.
// A small network looks at 72 x 30 m of photo round the stop, turned so that the street runs from left to right with the
// stop's sidewalk below. It learnt from OpenStreetMap's stops and open photos of the Netherlands, France, Switzerland and Spain.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "omsi/route_edits.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen {

inline constexpr float kBaySure = 5.5f;  // from here on one is suggested: in Budapest two of every three of them were right
inline constexpr float kBayMaybe = 4.2f; // and from here on it is worth a look

struct BaySpot { // a place where buses stop: one for all the lines that do
    double lat = 0, lon = 0;
    int dir = 0;      // where they go, degrees from the north
    V2d p;            // on the plane
    V2d mid;          // the middle of the photo looked at
    double away = -1; // metres from the line to the post; -1: not known
    std::string name;
    float score = std::numeric_limits<float>::quiet_NaN(); // the photo's; NaN: not looked at, or no photo
    std::filesystem::path photo; // what was looked at, for people to see
    bool mapped = false; // OpenStreetMap has one there, in the street or on the stop
    bool denied = false; // it says that there is none (bus_bay=no on the stop)
};

// The stops of a line's way, each on its side of the street; those already in `to` (another line's) are not put there again.
void add_bay_spots(std::vector<BaySpot>& to, const Frame& fr, const std::vector<V2d>& way, const std::vector<V2d>& stops, const std::vector<std::string>& names, bool left_hand);

// The stops OpenStreetMap itself says it of (bus_bay on the stop and not on the street), beside one of these ways and on its side
// for buses: 3 it has one, 4 it has none. For one in the middle of a street left / right is as its way is drawn; yes counts where all the lines past it go the same way.
[[nodiscard]] std::vector<StopBay> mapped_stop_bays(const OsmData& d, const Frame& fr, const std::vector<std::vector<V2d>>& ways, bool left_hand);
// Those with one, for the map; where the user said something (or they are in already) that stays. How many were added.
int add_stop_bays(RouteEdits& e, const std::vector<StopBay>& v);
// Puts what they say into the spot they are at.
void tell_mapped(BaySpot& s, const std::vector<StopBay>& v);

// What was said of it (RouteEdits::stop_bays); null: nothing.
[[nodiscard]] const StopBay* bay_mark(const RouteEdits& e, double lat, double lon, int dir);
// Does the map get one: what the user said, else what OpenStreetMap has.
[[nodiscard]] bool has_bay(const BaySpot& s, const RouteEdits& e);
// Does the photo show one that nobody has accepted or put aside yet?
[[nodiscard]] bool bay_idea(const BaySpot& s, const RouteEdits& e);
// The user says so: nothing is kept where the map says the same, but for a suggestion put aside.
void mark_bay(RouteEdits& e, const BaySpot& s, bool on);

// The network's answer for 288 x 120 dots of photo (RGB, a quarter of a metre each). NaN: its file is not there.
[[nodiscard]] float bay_net(const std::vector<std::uint8_t>& rgb);
// Looks at the spot's photo (Google's, a few small pieces of it), or takes the answer kept in `cache` with it. Blocking. False: no photo.
bool look_at_bay(BaySpot& s, const std::filesystem::path& cache, bool left_hand);
// All of them, six at a time. done(which one, how many are): one call at a time.
void look_at_bays(std::vector<BaySpot>& v, const std::filesystem::path& cache, bool left_hand, const std::function<bool()>& stop, const std::function<void(const BaySpot&, std::size_t, int)>& done = {});

// The same in the background, for the preview's window.
class BayJob {
public:
    void start(std::vector<BaySpot> v, const std::filesystem::path& cache, bool left_hand); // what was under way is dropped
    void close();
    [[nodiscard]] std::vector<BaySpot> get() const;
    [[nodiscard]] int version() const { return now_ ? now_->version.load() : 0; } // another one: get() has more
    [[nodiscard]] bool busy() const { return now_ && now_->busy; }

private:
    struct Work { // (its thread holds it: an answer that comes too late finds it still there)
        mutable std::mutex mu;
        std::vector<BaySpot> v;
        std::atomic<bool> stop{false}, busy{false};
        std::atomic<int> version{0};
    };
    std::shared_ptr<Work> now_;
};

// ---- the street made wider ----
inline constexpr std::int64_t kBayNode = std::int64_t{1} << 60; // the places put into the ways have ids from here on

// Puts the bays marked in `marks` into the streets of the lines: new places on their ways where each begins and ends
// (OsmData::bays says which stretches are wider), the same ones in `routes` and in `edits`. A way mapped with a bay where the user
// says that there is none loses it. left_out: how many found no room between two crossings. How many were made.
int cut_bays(OsmData& d, const Frame& fr, std::vector<std::vector<std::int64_t>>& routes, RouteEdits& edits, const std::vector<StopBay>& marks, bool left_hand, int* left_out = nullptr);
// A route as it was before.
void without_bay_nodes(std::vector<std::int64_t>& route);

} // namespace omsi::routegen
