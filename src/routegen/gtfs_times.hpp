#pragma once
// The hours a line really leaves at, as its agency gives them (GTFS), and the buses' days made out of them.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace omsi::routegen {

struct Departure {
    int at = 0;    // seconds since midnight, 0..86399 (a night bus of the day before is on this day)
    int run = 0;   // seconds until the last stop
    int days = 0;  // bit 0 Monday .. bit 6 Sunday
    int block = 0; // which bus drives it, as the agency has it (block_id); 0: it does not say
};
struct LineTimes {
    std::vector<Departure> v; // by hour
    std::string from, to;     // the days the timetable was made for: "20190928", "20191231" ("" not known)
};
// The departures of the ways these trips stand for (LineVariant::gtfs_shape): everything that runs the same way.
// One reading of the file for all of them; what was read before comes from the folder of kept answers.
[[nodiscard]] std::map<std::string, LineTimes> gtfs_times(const std::filesystem::path& zip, const std::vector<std::string>& trips,
                                                          const std::function<bool()>& stop = {});

// Days on which the same departures run: the week falls into a few of them (Mon-Fri, Saturday, Sunday).
[[nodiscard]] std::vector<int> day_kinds(const std::vector<const LineTimes*>& of);

struct TourLeg {
    int trip = 0;        // which of the ways
    int departure = 0;   // in its LineTimes
};
// The day of each bus: after a way it takes the next one that leaves from where it is. follows(a, b): can the bus that
// ends a begin b? longest: how long it may stand waiting, seconds. Those of one block are one bus's, however long it waits.
[[nodiscard]] std::vector<std::vector<TourLeg>> plan_tours(const std::vector<const LineTimes*>& ways, int day_bit,
                                                           const std::function<bool(int, int)>& follows, int longest,
                                                           const std::function<bool(int, int)>& part = {}); // part(a, b): b is the rest of the way a begins

} // namespace omsi::routegen
