#pragma once
// A model its author locked is not opened, not even to measure it. This is about how big such a thing is, by its name.

#include <array>
#include <initializer_list>
#include <string>

namespace omsi {

// (to the right, ahead and up, in metres; path: its .sco, in lower case)
inline std::array<double, 3> size_by_name(const std::string& path) {
    const std::string leaf = path.substr(path.find_last_of("\\/") + 1);
    const auto has = [](const std::string& in, std::initializer_list<const char*> ws) {
        for (const char* w : ws)
            if (in.find(w) != std::string::npos) return true;
        return false;
    };
    if (has(leaf, {"bahnsteig", "busbahnst", "platform", "anden", "gehweg", "sidewalk"})) return {2, 10, 0.1}; // (flat: one walks and drives on it)
    if (has(leaf, {"bollard", "poller"})) return {0.2, 0.2, 0.8};
    if (has(leaf, {"turm", "tower"})) return {3, 3, 12};
    if (has(leaf, {"signal_"})) return {1, 0.5, 8};
    if (has(path, {"latern", "lamp", "licht", "farol", "peitsche", "neonlight", "sodiumlight", "strlt"})) return {0.2, 0.2, 7};
    if (has(path, {"ampel", "traffic", "mast", "pole", "post"})) return {0.2, 0.2, 4};
    if (has(path, {"schild", "sign", "vz_", "cartel", "haltestelle"}) || leaf.starts_with("vz")) return {0.5, 0.08, 2.5};
    if (has(path, {"zaun", "fence", "mauer", "wall", "gelaend", "barrier"})) return {4, 0.1, 1.2};
    if (has(path, {"bank", "bench"})) return {1.8, 0.6, 0.9};
    if (has(path, {"auto", "pkw", "parked", "parkend"})) return {1.8, 4.4, 1.5};
    if (has(leaf, {"kirche", "church", "iglesia", "hoch"})) return {14, 20, 18};
    if (has(leaf, {"school", "schule", "markt", "market"})) return {25, 20, 6};
    if (has(leaf, {"haus"}) || has(path, {"house", "build", "gebaeude", "casa", "shop", "laden"})) return {10, 12, 9};
    return {0.6, 0.6, 1};
}

} // namespace omsi
