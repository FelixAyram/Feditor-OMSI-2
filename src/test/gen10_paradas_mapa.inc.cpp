// The stops the map has where no line calls at (stop_bays.hpp, Gen::mapped_stops). Part of the self test.
#include "routegen/stop_bays.hpp"

static void checks_paradas_mapa(const std::function<void(const char*, bool)>& check) {
    using omsi::routegen::mapped_stop_along;
    check("mapped stop: on the right they drive along the street, on the left against it", mapped_stop_along(false, 5, false, "") && !mapped_stop_along(false, -5, false, ""));
    check("mapped stop: the other way round where one drives on the left", !mapped_stop_along(false, 5, true, "") && mapped_stop_along(false, -5, true, ""));
    check("mapped stop: a one-way street has one way", mapped_stop_along(true, -5, false, "backward") && mapped_stop_along(true, 5, true, ""));
    check("mapped stop: on the middle as it says", mapped_stop_along(false, 0.3, false, "") && !mapped_stop_along(false, 0.3, false, "backward"));
}
