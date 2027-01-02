// Interfaz del viaje actual del bus del jugador (Feditor 1.38, mod_duty).
// La publica mod_duty.inc.cpp cada cuadro. La leen pasajeros (mod_people: esperan en paradas, suben y bajan
// según línea y recorrido) y el minimapa (mod_minimap: línea, paradas, siguiente parada, destino).
// Sólo std: no depende de glm ni de la DLL, así que cualquier módulo puede incluirla.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// (fuera del namespace: es el mismo OoBus de omsi/vehicle/oo_vehicle.h, no omsi::duty::OoBus)
struct OoBus;

namespace omsi::duty {

// Una parada del viaje, en el orden del recorrido.
struct Stop {
    std::string name;          // nombre de la parada (busstop del mapa)
    std::int64_t object_id = 0; // id del busstop en Busstops.cfg
    float x = 0.f, y = 0.f, z = 0.f; // posición en el mundo (m); sólo válida si has_pos
    bool has_pos = false;      // false: la parada aún no tiene lugar en el mapa cargado
    float arr_s = -1.f;        // llegada prevista, s desde la salida del viaje (-1: sin horario)
    float dep_s = -1.f;        // salida prevista, s desde la salida del viaje (-1: sin horario)
    bool stops = true;         // el bus para aquí (false: sólo pasa, según [profile_otherstopping])
    bool exact = false;        // posición exacta (su objeto está cargado); false: aproximada o sin posición
    std::int32_t tile_index = -1; // tile del mapa donde está la parada (cfg.global.tiles); -1: no se sabe
};

// Lo que el jugador puede elegir del mapa: una línea, un recorrido (tour) y un viaje (trip).
struct Choice {
    std::string line;      // nombre de la línea (.ttl, sin extensión); en algunos mapas es el día (Saturday)
    std::string number;    // la línea que ve la gente (la del viaje); la del .ttl si el mapa no la trae; vacía: fuera de servicio
    std::string from;      // nombre de la primera parada
    std::string tour;      // número o nombre del recorrido ([newtour])
    std::string trip;      // nombre del viaje (.ttp, sin extensión)
    std::string terminus;  // destino del viaje
    std::int32_t line_code = 0; // número de línea de 5 cifras (0 si no tiene)
    int trip_index = -1;   // índice en TimeTableData::trips (para elegirlo)
    int stop_count = 0;
    double departure_s = -1.0; // salida del viaje, s desde 0:00 (-1: sin horario)
    bool ai_only = false;      // el mapa no la ofrece al jugador (.ttl sin [userallowed]): es del tráfico
};

// Estado del viaje en curso. Se reescribe cada cuadro; leer por copia o desde el mismo hilo de la UI.
struct View {
    bool active = false;        // hay un viaje en curso
    std::uint64_t run = 0;      // número del viaje (cambia con cada viaje nuevo)
    std::string line, tour, trip;
    std::string destination;    // destino que muestran los carteles
    std::vector<Stop> stops;    // todas las paradas del viaje, en orden
    int next_stop = -1;         // índice en `stops` de la próxima parada (-1: ninguna)
    bool at_stop = false;       // el bus está parado en una parada
    bool done = false;          // el viaje terminó (última parada servida)
    float delay_s = 0.f;        // atraso (s, negativo = adelantado) respecto del horario
    bool has_pos = false;       // el bus tiene posición conocida
    float bus_x = 0.f, bus_y = 0.f, bus_z = 0.f;
    bool has_hof = false;       // el bus tiene el .hof del mapa (IBIS y carteles por recorrido)
    std::string hof_note;       // aviso si falta el .hof (vacío si está bien)
    double departure_s = -1.0;  // salida del viaje, s desde 0:00 (-1: sin horario)
    std::uint64_t gen = 0;      // sube cuando cambia el viaje (next_stop y delay_s pueden cambiar sin subirlo)
};

// Ventana «Elegir línea…» (la abre el menú Buses, o sola al empezar a manejar en un mapa con horarios).
bool& panel_open();
bool& story_open(); // the window "Historia" (mod_story)

// Lista de lo que el mapa trae (líneas, recorridos y viajes). Vacía si el mapa no tiene TTData.
std::vector<Choice> choices();

// The names of a trip's stops, in order (Choice::trip_index).
std::vector<std::string> stop_names(int trip_index);

// Empieza el viaje elegido. at_first_stop: pone el bus en la primera parada si el usuario lo quiere.
// Devuelve false si el índice no existe o el mapa no tiene TTData.
bool start(const Choice& c, bool at_first_stop);

// Deja el viaje (el bus vuelve a ser un bus libre).
void skip_to(int stop); // a later stop of the trip; the ones before it are given up
void stop();

// Estado actual (copia). Llamar desde el hilo de la UI.
View current();

// Un tick por cuadro con el bus del jugador (OoBus de oo_vehicle.h): carga el viaje pendiente en el bus,
// avanza el PlayerDuty con la hora del mapa (day_time = sim_hour * 3600, s desde 0:00) y refresca View.
// Posición de una parada por su object_id, en coordenadas del editor (las mismas que x, y, z del bus).
// Devuelve false si no hay posición; exact = false si es aproximada (centro del tile). Lenta: no llamar por cuadro.
using StopPosFn = std::function<bool(std::int32_t object_id, std::int32_t tile_index, float out[3], bool& exact)>;
void tick(OoBus* oo, double day_time, float x, float y, float z, const StopPosFn& stop_pos);

} // namespace omsi::duty
