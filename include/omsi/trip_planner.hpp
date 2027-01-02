// How to get from one place of the map to another: on foot, by bus, or with one change (Feditor 1.49, the phone's app).
// build() turns the timetable into a network, plan() answers from it. No globals and nothing of the editor in here: both
// may run on another thread, build() over a copy of the timetable. Only std and tt_types.hpp.
//   Times: seconds since 0:00 of the day asked about; 86400 and more is the day after. Metres; the editor's coordinates.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "omsi/tt_types.hpp"

namespace omsi::trip {

struct Place { // where a stop is: for build()
    std::int64_t id = 0; // its object
    float x = 0.f, y = 0.f, z = 0.f;
    bool exact = true;   // false: only its tile is known (the metres on foot are then a guess: Leg::exact)
};

struct Stop {
    std::int64_t id = 0;
    std::string name;
    float x = 0.f, y = 0.f, z = 0.f;
    bool has_pos = false; // without one it is passed and one may change at it, but nobody walks to it
    bool exact = false;
    std::vector<std::pair<int, float>> near_by; // the stops one can change to on foot, and how far; itself too
};

struct Call { // a trip at one of its stops
    int stop = -1;              // in Network::stops
    float arr = 0.f, dep = 0.f; // s after the trip sets off
    bool stops = true;          // false: it goes past
};

struct Pattern { // a trip with one of its profiles: the same times after each departure
    std::string line;     // the one people see (Choice::number)
    std::string variant;  // the trip's name
    std::string terminus;
    int trip_index = -1;  // in TimeTableData::trips, as in duty::Choice
    int profile_index = 0;
    std::vector<Call> calls;
    struct Dep { double s = 0.0; std::string tour; };
    std::vector<Dep> deps; // in order, 0..86400
};

struct Network {
    std::vector<Stop> stops;
    std::vector<Pattern> patterns;
    [[nodiscard]] bool empty() const { return patterns.empty(); }
};

// days: the bits of Tour::day_mask that run. All of them by default, as the editor's traffic has it.
Network build(const tt::TimeTableData& d, const std::vector<Place>& places, std::int32_t days = tt::kTourAllDays);

struct Query {
    float from[2] = {}, to[2] = {};
    double at_s = 0.0;        // when they set off, 0..86400
    float walk_speed = 1.35f; // m/s
    float detour = 1.25f;     // the streets against the straight line
    float max_walk = 1000.f;  // m to the first stop and from the last; if there is none so near, to the nearest
    double max_wait = 7200.0; // s at one stop
    double change = 60.0;     // s to spare when boarding
};

struct Leg {
    bool walk = false;
    double start_s = 0.0, end_s = 0.0; // of a bus: when it leaves the stop, when it gets there
    std::string from, to;              // the stops' names; empty: where they set off, where they are going
    float a[3] = {}, b[3] = {};        // z is 0 at those two
    bool exact = true;                 // both ends are known to the metre
    // walking
    float metres = 0.f;
    // by bus
    std::string line, variant, terminus, tour;
    int pattern = -1, trip_index = -1;
    double departure_s = 0.0;          // of the trip, from its first stop (duty::Choice::departure_s)
    int board = -1, alight = -1;       // in Pattern::calls: what is between them is the way to draw
    std::int64_t board_id = 0, alight_id = 0;
    int stop_count = 0;                // stops made, the one to get off at included
    double next_s = -1.0;              // the bus after this one, at the same stop (-1: none in reach)
};

struct Option {
    std::vector<Leg> legs;
    double start_s = 0.0, end_s = 0.0;
    double leave_by_s = 0.0; // setting off later than this, the first bus is gone (walking only: start_s)
    float walk_m = 0.f;
    int changes = 0;
};

struct Answer {
    std::vector<Option> buses; // none to three, the best first; each with other lines
    Option walk;               // all the way on foot
    bool walk_is_best = false; // no bus gets there sooner
};

Answer plan(const Network& n, const Query& q);

} // namespace omsi::trip
