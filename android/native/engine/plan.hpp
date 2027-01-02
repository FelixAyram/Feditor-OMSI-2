#pragma once
// The whole map from above, for the small map and the routes: its streets and stops, read tile by tile on a quiet thread
// without keeping the tiles, and the lines and trips of its timetable (TTData).
#include "engine/scene.hpp"

#include "omsi/tt_types.hpp"

#include <atomic>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace feditor {
struct Route {
    std::string line, terminus, trip;
    std::vector<V3> way; // (z is not known: 0)
    struct Stop {
        std::int32_t id;
        std::string name;
        float x, y, along; // metres from the beginning of the way
    };
    std::vector<Stop> stops;
    float length = 0;
};
class Plan {
public:
    Plan(Scene& s, V3 near); // the tiles round that place first
    ~Plan();
    bool timetable_read() const { return tt_ready_; }
    int percent() const { return percent_; }
    int version() const { return version_; }
    struct Trip { // trips of the timetable, each once however often it is driven
        std::string line, terminus, first, last, name;
        int stops = 0, tours = 0;
    };
    std::vector<Trip> trips() const; // (empty until timetable_read())
    // Trip i of that list on the map. Nothing: the map is still being read, and some of it is missing
    std::optional<Route> route(int i) const;
    // version, percent, streets (points and kind, then x y each), stops (x, y, length of the name, the name): little endian
    std::string picture() const;

private:
    void run();
    void read(TileKey k);
    struct Way {
        std::uint32_t first = 0;
        std::uint16_t count = 0;
        std::uint8_t kind = 0; // 0 a street, 2 rails, 9 neither: only for a route
    };
    struct Thing { // an object that a route goes through or stops at
        V3 at;
        float turn = 0;
        std::uint32_t first = 0; // its [path]s, as Ways of their own
        std::uint16_t paths = 0;
    };
    Scene& s_;
    V3 near_;
    mutable std::mutex mu_;
    omsi::tt::TimeTableData tt_;
    std::vector<std::pair<std::size_t, int>> list_; // trips to offer, and how many tours drive them
    std::unordered_set<std::int32_t> wanted_;
    std::vector<V3> pts_;
    std::vector<Way> ways_;
    std::unordered_map<std::int32_t, std::uint32_t> way_of_;
    std::unordered_map<std::int32_t, Thing> things_;
    std::vector<std::pair<std::string, V3>> stops_;
    std::atomic<bool> stop_{false}, tt_ready_{false};
    std::atomic<int> percent_{0}, version_{0};
    std::thread t_;
};
} // namespace feditor
