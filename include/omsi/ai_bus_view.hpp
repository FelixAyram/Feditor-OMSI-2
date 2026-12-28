// Los buses de la IA con horario (Feditor 1.38): el viaje de cada uno, con la misma forma que el del jugador
// (duty_view.hpp), sus puertas y sus plazas. Lo llena mod_ai_buses; leer desde el hilo de la UI.
#pragma once

#include <cstdint>
#include <vector>

#include "omsi/duty_view.hpp"

namespace omsi::duty {

struct AiBus {
    std::uint64_t id = 0; // el del tránsito (oo_traffic_*)
    View trip;            // `run` cambia con cada viaje; next_stop sigue en la parada hasta que sale de ella
    bool doors_open = false; // según su guion
    bool boarding = false;   // en la parada, recibiendo gente
    int seats = 0, standing = 0;
    float heading_deg = 0.f;
};

// Posición, próxima parada y puertas: 4 veces por segundo. Las paradas y los textos, sólo al cambiar de viaje.
inline std::vector<AiBus>& ai_buses() {
    static std::vector<AiBus> list;
    return list;
}

} // namespace omsi::duty
