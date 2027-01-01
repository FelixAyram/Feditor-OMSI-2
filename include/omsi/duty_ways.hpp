// The routes of a line put in order for whoever picks one to drive: those that go the same way together, the one most
// trips run first, its branches and variants behind it. Only std.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace omsi::duty {

struct Way {
    std::string from, to;           // first stop and terminus, as its trips have them
    std::vector<std::string> stops; // the names of its stops, in order
    int trips = 0;                  // how many run that day
    int group = 0;                  // those of one direction share it: 0, 1... the busiest direction first
    bool main = false;              // the one of its direction that is run most (the first of its group)
};

inline std::string way_key(const std::string& s) {
    std::string r;
    for (const char c : s)
        if (!std::isspace(static_cast<unsigned char>(c))) r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

// Whether b goes the way a does: the stops both have come in the same order. Too few of them in common: by their ends, and
// what leads to where a begins or on from where it ends (out of the depot and back) goes with it.
inline bool same_way(const Way& a, const Way& b) {
    std::unordered_map<std::string, int> at;
    for (int i = 0; i < static_cast<int>(a.stops.size()); ++i) at.try_emplace(way_key(a.stops[static_cast<std::size_t>(i)]), i);
    std::vector<int> met;
    for (const auto& s : b.stops)
        if (const auto it = at.find(way_key(s)); it != at.end() && !s.empty()) met.push_back(it->second);
    int order = 0;
    for (std::size_t i = 0; i < met.size(); ++i)
        for (std::size_t j = i + 1; j < met.size(); ++j) order += met[j] > met[i] ? 1 : met[j] < met[i] ? -1 : 0;
    if (order != 0) return order > 0;
    const auto af = way_key(a.from), at_end = way_key(a.to), bf = way_key(b.from), bt = way_key(b.to);
    return bt == at_end || (!bf.empty() && bf == af) || (!af.empty() && bt == af) || (!bf.empty() && bf == at_end);
}

inline void sort_ways(std::vector<Way>& ways) {
    std::stable_sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.trips != b.trips ? a.trips > b.trips : a.stops.size() > b.stops.size(); });
    std::vector<std::size_t> first; // of each group
    std::vector<int> total;
    for (std::size_t i = 0; i < ways.size(); ++i) {
        std::size_t g = 0;
        while (g < first.size() && !same_way(ways[first[g]], ways[i])) ++g;
        if (g == first.size()) first.push_back(i), total.push_back(0);
        ways[i].group = static_cast<int>(g);
        ways[i].main = first[g] == i;
        total[g] += ways[i].trips;
    }
    std::vector<int> order(first.size()), place(first.size());
    for (std::size_t g = 0; g < order.size(); ++g) order[g] = static_cast<int>(g);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return total[static_cast<std::size_t>(a)] > total[static_cast<std::size_t>(b)]; });
    for (std::size_t k = 0; k < order.size(); ++k) place[static_cast<std::size_t>(order[k])] = static_cast<int>(k);
    for (auto& w : ways) w.group = place[static_cast<std::size_t>(w.group)];
    std::stable_sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.group < b.group; });
}

} // namespace omsi::duty
