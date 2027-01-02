// Viaje del bus del jugador (Feditor 1.38): elegir línea, recorrido y viaje del TTData del mapa, pasarlo al
// PlayerDuty de openOMSI (oo_duty_*, ffi/omsi_vehicle_ffi/src/duty.rs) y exponer el estado para pasajeros,
// minimapa y carteles (include/omsi/duty_view.hpp).
// Sin compilar todavía. Pendiente: posiciones de paradas (has_pos) y el puente del cartel del bus.
#include "omsi/duty_view.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#include "omsi/logger.hpp"
#include "omsi/tt_man.hpp"
#include "omsi/tt_types.hpp"
#include "omsi/vehicle/oo_vehicle.h"

namespace omsi::duty {

namespace {

std::mutex g_mu;
View g_view;
OoBus* g_bus = nullptr;       // el bus al que se le cargó el viaje (oo_duty_* lo busca por puntero)
bool g_pending = false;       // hay que cargar g_text en el bus al próximo tick
int g_pending_stop = -1;      // ... desde esta parada (-1: como el bus llegue, sin parada elegida)
std::string g_text, g_line, g_tour;
std::uint64_t g_gen = 0;
double g_last_pos_day = -1e9; // hora (s) de la última mirada a las posiciones de las paradas

bool same_name(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t c = 0; c < a.size(); ++c)
        if (std::tolower(static_cast<unsigned char>(a[c])) != std::tolower(static_cast<unsigned char>(b[c]))) return false;
    return true;
}

// Horario de un viaje para oo_duty_load: una línea T y una S por parada (ver duty.rs). Tiempos en s
// desde 0:00; sin horario en una parada, toma la hora de la parada anterior (o la salida).
// [station_typ2] trae sólo el object_id: el nombre y el tile salen de Busstops.cfg (busstops) por ese id.
const tt::BusstopListEntry* busstop_of(const tt::TimeTableData& d, std::int32_t object_id) {
    for (const auto& b : d.busstops)
        if (b.object_id == object_id) return &b;
    return nullptr;
}

std::string trip_text(const tt::TimeTableData& d, const tt::Trip& trip, double departure_s, std::vector<Stop>& stops) {
    const double dep = departure_s < 0.0 ? 0.0 : departure_s;
    const tt::TripProfile* prof = trip.profiles.empty() ? nullptr : &trip.profiles.front();
    const double end_rel = prof && prof->minutes > 0.f ? static_cast<double>(prof->minutes) * 60.0 : 0.0;
    char buf[1024];
    std::string out;
    std::snprintf(buf, sizeof buf, "T|%s|%s|%s|%.3f|%.3f\n", trip.name.c_str(), trip.line.c_str(),
                  trip.terminus.c_str(), dep, dep + end_rel);
    out += buf;
    double prev = dep;
    stops.clear();
    for (std::size_t i = 0; i < trip.stations.size(); ++i) {
        const auto& s = trip.stations[i];
        double arr = prev, dpt = prev;
        bool stops_here = true;
        if (prof) {
            for (const auto& [idx, m] : prof->man_arr)
                if (static_cast<std::size_t>(idx) == i) arr = dep + static_cast<double>(m) * 60.0;
            for (const auto& [idx, m] : prof->man_dep)
                if (static_cast<std::size_t>(idx) == i) dpt = dep + static_cast<double>(m) * 60.0;
            for (const auto& [idx, v] : prof->other_stopping)
                if (static_cast<std::size_t>(idx) == i && v == 2) stops_here = false;
        }
        if (dpt < arr) dpt = arr;
        prev = dpt;
        Stop st;
        st.name = s.name;
        st.tile_index = s.tile_index;
        if (st.name.empty()) {
            if (const auto* bs = busstop_of(d, s.object_id)) {
                st.name = bs->name;
                if (st.tile_index < 0) st.tile_index = bs->tile_index; // (no verificado: mismo espacio de tiles)
            }
        }
        st.object_id = s.object_id;
        st.arr_s = static_cast<float>(arr - dep);
        st.dep_s = static_cast<float>(dpt - dep);
        st.stops = stops_here;
        std::snprintf(buf, sizeof buf, "S|%lld|%s|%.3f|%.3f|%d|0|0|0|0\n", static_cast<long long>(st.object_id), st.name.c_str(),
                      arr, dpt, stops_here ? 1 : 0);
        out += buf;
        stops.push_back(std::move(st));
    }
    return out;
}

} // namespace

bool& story_open() {
    static bool open = std::getenv("FEDITOR_STORY_PANEL") != nullptr; // (tests)
    return open;
}

bool& panel_open() {
    // (FEDITOR_DUTY_PANEL abre la ventana desde el arranque: para la prueba automática)
    static bool open = std::getenv("FEDITOR_DUTY_PANEL") != nullptr;
    return open;
}

std::vector<Choice> choices() {
    std::vector<Choice> out;
    const auto& man = tt::global_tt_man();
    if (!man.loaded) return out;
    const auto& d = man.data;
    const auto trimmed = [](std::string s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        return s;
    };
    for (const auto& line : d.lines) {
        const std::size_t first = out.size();
        bool numbered = false;
        for (const auto& tour : line.tours) {
            for (const auto& tt : tour.trips) {
                int j = -1;
                for (std::size_t k = 0; k < d.trips.size(); ++k)
                    if (same_name(d.trips[k].name, tt.trip_name)) { j = static_cast<int>(k); break; }
                if (j < 0) continue;
                const auto& trip = d.trips[static_cast<std::size_t>(j)];
                Choice c;
                c.line = line.name;
                c.ai_only = !line.user_allowed;
                c.tour = tour.number;
                c.trip = trip.name;
                c.terminus = trip.terminus;
                c.number = trimmed(trip.line);
                numbered = numbered || !c.number.empty();
                if (!trip.stations.empty()) {
                    c.from = trip.stations.front().name;
                    if (c.from.empty())
                        if (const auto* bs = busstop_of(d, trip.stations.front().object_id)) c.from = bs->name;
                }
                c.line_code = std::atoi(trip.line.c_str());
                c.trip_index = j;
                c.stop_count = static_cast<int>(trip.stations.size());
                c.departure_s = static_cast<double>(tt.departure_minutes) * 60.0;
                out.push_back(std::move(c));
            }
        }
        if (!numbered)
            for (std::size_t k = first; k < out.size(); ++k) out[k].number = line.name;
    }
    return out;
}

std::vector<std::string> stop_names(int trip_index) {
    std::vector<std::string> out;
    const auto& man = tt::global_tt_man();
    if (!man.loaded || trip_index < 0 || static_cast<std::size_t>(trip_index) >= man.data.trips.size()) return out;
    for (const auto& s : man.data.trips[static_cast<std::size_t>(trip_index)].stations) {
        std::string n = s.name;
        if (n.empty())
            if (const auto* bs = busstop_of(man.data, s.object_id)) n = bs->name;
        out.push_back(std::move(n));
    }
    return out;
}

bool start(const Choice& c, bool at_first_stop) {
    const auto& man = tt::global_tt_man();
    if (!man.loaded || c.trip_index < 0 || static_cast<std::size_t>(c.trip_index) >= man.data.trips.size()) return false;
    const auto& trip = man.data.trips[static_cast<std::size_t>(c.trip_index)];

    std::lock_guard<std::mutex> lk(g_mu);
    // La salida y el recorrido son los de la Choice elegida (el mismo viaje puede salir en varios turnos).
    View v;
    v.active = true;
    v.line = c.number;
    v.tour = c.tour;
    v.trip = trip.name;
    v.destination = trip.terminus; // exacto, como el .ttp
    v.departure_s = c.departure_s;
    v.gen = ++g_gen;
    v.run = g_view.run + 1;
    g_text = trip_text(man.data, trip, c.departure_s, v.stops);
    v.next_stop = v.stops.empty() ? -1 : 0;
    v.at_stop = false;
    v.has_hof = false;
    v.hof_note.clear(); // (el .hof del bus todavía no se comprueba desde aquí)
    g_line = c.line;
    g_tour = c.tour;
    g_pending = true;
    g_pending_stop = at_first_stop ? 0 : -1;
    g_view = std::move(v);
    return true;
}

// The trip goes on with a later stop: the ones before it are given up.
void skip_to(int stop) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_view.active || g_view.done || stop <= g_view.next_stop || static_cast<std::size_t>(stop) >= g_view.stops.size()) return;
    log::info("duty: on to stop " + std::to_string(stop + 1) + "/" + std::to_string(g_view.stops.size()) + ", the ones before it are left out");
    g_view.next_stop = stop;
    g_pending = true;
    g_pending_stop = stop;
}

// Quita el viaje. No se llama oo_duty_clear: sólo usa el puntero como clave, y el bus viejo puede estar ya liberado.
// La entrada queda en openOMSI hasta que otro viaje se cargue en ese mismo puntero (se reemplaza).
void stop() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_bus) oo_duty_clear(g_bus); // (only its key in a table: safe with a bus already gone)
    g_bus = nullptr;
    g_pending = false;
    g_view.active = false;
    g_view.done = false;
    g_view.at_stop = false;
}

void tick(OoBus* oo, double day_time, float x, float y, float z, const StopPosFn& stop_pos) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_view.active || !oo) return;
    // Bus nuevo (cambió de bus, o se quitó y puso otro): el viaje sigue desde la próxima parada que tenía,
    // sin volver a la primera. El bus viejo no se toca (puede estar liberado).
    if (oo != g_bus && g_bus) {
        g_pending = true;
        g_pending_stop = g_view.next_stop < 0 ? -1 : g_view.next_stop;
    }
    if (g_pending) {
        g_bus = oo;
        const int rc = oo_duty_load(oo, g_text.c_str(), g_line.c_str(), g_tour.c_str(), 0, 1, g_pending_stop);
        g_pending = false;
        g_last_pos_day = -1e9; // las posiciones se miran de nuevo para el bus nuevo
        for (auto& s : g_view.stops) s.exact = false; // (the new duty knows none of them yet)
        if (rc != 0) {
            g_view.hof_note = "No se pudo cargar el viaje en el bus";
            log::warn("duty: the bus did not take the trip '" + g_view.trip + "'");
            return;
        }
        g_view.hof_note.clear();
    }
    if (!oo_duty_active(oo)) return;

    // Posiciones de paradas: una vez por segundo, sólo las que faltan o son aproximadas. Las exactas se pasan al
    // PlayerDuty (learn_places); una aproximada no cuenta como alcanzada (no entra al duty hasta ser exacta).
    if (stop_pos && (day_time - g_last_pos_day >= 1.0 || day_time < g_last_pos_day)) {
        g_last_pos_day = day_time;
        std::string learn;
        for (auto& s : g_view.stops) {
            if (s.exact) continue;
            float p[3] = {0.f, 0.f, 0.f};
            bool exact = false;
            if (!stop_pos(static_cast<std::int32_t>(s.object_id), s.tile_index, p, exact)) continue;
            s.x = p[0];
            s.y = p[1];
            s.z = p[2];
            s.has_pos = true;
            s.exact = exact;
            if (exact) {
                char buf[160];
                std::snprintf(buf, sizeof buf, "%lld|%.4f|%.4f|%.4f\n", static_cast<long long>(s.object_id), p[0], p[1], p[2]);
                learn += buf;
            }
        }
        if (!learn.empty()) oo_duty_learn_places(oo, learn.c_str());
    }

    oo_duty_update(oo, day_time);
    g_view.run = oo_duty_run(oo);
    const int was_next = g_view.next_stop;
    const bool was_at = g_view.at_stop;
    g_view.next_stop = oo_duty_next_stop(oo);
    if (g_view.next_stop < 0 || static_cast<std::size_t>(g_view.next_stop) >= g_view.stops.size()) g_view.next_stop = -1;
    g_view.at_stop = oo_duty_at_stop(oo) != 0;
    if (g_view.next_stop >= 0 && (g_view.next_stop != was_next || (g_view.at_stop && !was_at)))
        log::info(std::string(g_view.at_stop ? "duty: at stop " : "duty: next stop ") + std::to_string(g_view.next_stop + 1) + "/" +
                  std::to_string(g_view.stops.size()) + " '" + g_view.stops[static_cast<std::size_t>(g_view.next_stop)].name + "'");
    g_view.done = oo_duty_done(oo) != 0;
    g_view.delay_s = static_cast<float>(oo_duty_delay(oo, day_time));
    g_view.bus_x = x;
    g_view.bus_y = y;
    g_view.bus_z = z;
    g_view.has_pos = true;
}

View current() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_view;
}

} // namespace omsi::duty
