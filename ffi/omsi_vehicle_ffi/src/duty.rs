//! Puente del viaje del jugador (Feditor 1.38, mod_duty): `omsi_sim::timetable_run::PlayerDuty` por bus.
//!
//! El horario del mapa (TTData) vive en C++: el editor arma la lista de viajes y se la pasa como texto
//! (`oo_duty_load`). Acá sólo se guarda el `PlayerDuty` de cada bus (por puntero, en un mapa) y se
//! consulta/actualiza. Sin GPU, sin TTData en Rust.
//!
//! Formato del texto de `oo_duty_load` (una línea por registro, campos separados por `|`):
//!   `T|nombre|linea|terminus|salida_s|llegada_s`   un viaje nuevo (salida y llegada: s desde 0:00)
//!   `S|object_id|nombre|llegada_s|salida_s|stops|has_pos|x|y|z`   una parada del último viaje
//!     (stops: 1 si el bus para, 0 si sólo pasa; has_pos: 1 si x,y,z son válidos)
//!
//! Pendiente / sin verificar (no compilado todavía salvo `cargo check`):
//! - el registro por puntero no se libera solo: `oo_duty_clear` al destruir el bus.
//! - `PlayerDuty` tiene que ser `Send` para la estática (si no lo es, pasar a `thread_local!`).

use std::collections::HashMap;
use std::ffi::{CStr, c_char};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::Mutex;

use omsi_sim::timetable_run::{PlannedStop, PlannedTrip, PlayerDuty};
use glam::DVec3;

use crate::OoBus;

static DUTIES: Mutex<Option<HashMap<usize, PlayerDuty>>> = Mutex::new(None);

fn with_duties<T>(f: impl FnOnce(&mut HashMap<usize, PlayerDuty>) -> T) -> T {
    let mut g = DUTIES.lock().unwrap_or_else(|e| e.into_inner());
    f(g.get_or_insert_with(HashMap::new))
}

/// Lee el texto del horario (ver el encabezado). Devuelve los viajes o None si el formato no cuadra.
fn parse_trips(text: &str) -> Option<Vec<PlannedTrip>> {
    let mut trips: Vec<PlannedTrip> = Vec::new();
    for raw in text.lines() {
        let line = raw.trim();
        if line.is_empty() {
            continue;
        }
        let f: Vec<&str> = line.split('|').collect();
        match f.first().copied() {
            Some("T") if f.len() == 6 => {
                trips.push(PlannedTrip {
                    name: f[1].to_string(),
                    line: f[2].to_string(),
                    terminus: f[3].to_string(), // exacto, sin traducir ni cambiar mayúsculas
                    departure: f[4].parse().ok()?,
                    end: f[5].parse().ok()?,
                    stops: Vec::new(),
                });
            }
            Some("S") if f.len() == 10 => {
                let trip = trips.last_mut()?;
                let position = if f[6] == "1" {
                    Some(DVec3::new(f[7].parse().ok()?, f[8].parse().ok()?, f[9].parse().ok()?))
                } else {
                    None
                };
                trip.stops.push(PlannedStop {
                    object_id: f[1].parse().ok()?,
                    name: f[2].to_string(),
                    arr: f[3].parse().ok()?,
                    dep: f[4].parse().ok()?,
                    position,
                    dir: Default::default(),
                    stops: f[5] == "1",
                    closed: None,
                });
            }
            _ => return None,
        }
    }
    for t in &mut trips {
        t.set_dirs();
    }
    (!trips.is_empty()).then_some(trips)
}

/// Carga el horario y arma el viaje del bus. `trip_index`: el viaje con el que empieza.
/// `picked`: 1 si el jugador lo eligió. `start_stop`: -1 sin parada elegida; >= 0 sigue desde esa parada
/// (`start_at_here`: el bus no se coloca, sigue desde esa parada). Devuelve 0 si bien, -1 si no sirve.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_load(
    bus: *mut OoBus,
    text: *const c_char,
    line: *const c_char,
    tour: *const c_char,
    trip_index: i32,
    picked: i32,
    start_stop: i32,
) -> i32 {
    if bus.is_null() || text.is_null() {
        return -1;
    }
    let s = |p: *const c_char| -> String {
        if p.is_null() { String::new() } else { unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned() }
    };
    let text = s(text);
    let line = s(line);
    let tour = s(tour);
    let r = catch_unwind(AssertUnwindSafe(|| {
        let trips = parse_trips(&text)?;
        let k = usize::try_from(trip_index).ok().filter(|&k| k < trips.len())?;
        // Línea, destino y paradas del viaje elegido: van a los carteles del bus (ver abajo).
        let sign_line = trips[k].line.clone();
        let sign_terminus = trips[k].terminus.clone();
        let sign_stops: Vec<String> = trips[k].stops.iter().map(|s| s.name.clone()).collect();
        let mut duty = PlayerDuty::new(line, tour, trips, k, k, picked != 0);
        if let Ok(stop) = usize::try_from(start_stop) {
            duty.start_at_here(k, stop);
        }
        Some((duty, sign_line, sign_terminus, sign_stops))
    }));
    match r {
        Ok(Some((duty, sign_line, sign_terminus, sign_stops))) => {
            with_duties(|m| m.insert(bus as usize, duty));
            set_sign(bus, &sign_line, &sign_terminus, &sign_stops);
            0
        }
        _ => -1,
    }
}

/// Destino que el .hof del bus no trae: una copia del .hof con un destino más (texto: línea y terminus,
/// como un destino escrito a mano). None si el .hof ya trae ese terminus. Sólo en memoria: el .hof del disco no cambia.
pub(crate) fn with_missing_terminus(hof: &omsi_vehicle::Hof, line: &str, terminus: &str) -> Option<(omsi_vehicle::Hof, usize)> {
    let want = terminus.trim();
    if want.is_empty() || hof.termini.iter().any(|t| t.display_name().trim().eq_ignore_ascii_case(want)) {
        return None;
    }
    let (mut mem, idx) = hof.with_free_text([line, want]);
    let n = mem.termini[idx].strings.len().max(6);
    mem.termini[idx].strings = sign_strings(want, n);
    mem.string_count_terminus = mem.string_count_terminus.max(n);
    Some((mem, idx))
}

/// Textos de un destino en el orden de los .hof de OMSI: entero, sus dos renglones y corto (16 letras, centrados),
/// la textura del cartel de tela y el nombre para la lista.
fn sign_strings(terminus: &str, n: usize) -> Vec<String> {
    const WIDTH: usize = 16;
    let up = terminus.to_uppercase();
    let words: Vec<&str> = up.split_whitespace().collect();
    let fits = |w: &[&str]| w.join(" ").chars().take(WIDTH).collect::<String>().trim_end().to_string();
    let len = |w: &[&str]| w.join(" ").chars().count();
    // el corte que deja los dos renglones más parejos
    let cut = (1..words.len()).min_by_key(|&k| len(&words[..k]).max(len(&words[k..])));
    let (a, b) = cut.map_or((String::new(), fits(&words)), |k| (fits(&words[..k]), fits(&words[k..])));
    let centred = |t: &str| format!("{}{t}", " ".repeat((WIDTH - t.chars().count()) / 2));
    let short = fits(&words);
    let mut out = vec![short.clone(), if a.is_empty() { a } else { centred(&a) }, centred(&b), centred(&short), "Blanko.tga".to_string(), terminus.to_string()];
    out.resize(n, String::new());
    out
}

/// Pone línea y destino en los carteles del bus, como si el conductor los hubiera escrito (IBIS del bus).
/// Usa el .hof del bus (lo carga `oo_bus_set_depot`). Si el destino no está en el .hof, usa una entrada en memoria.
/// Hof vacío para un bus sin depot: sólo sirve para dar la línea y el destino (texto de los carteles).
fn empty_depot(name: &str) -> omsi_vehicle::Hof {
    omsi_vehicle::Hof {
        path: Default::default(),
        name: name.into(),
        service_trip: String::new(),
        global_strings: vec![],
        string_count_terminus: 2,
        string_count_busstop: 0,
        termini: vec![],
        bus_stops: vec![],
        info_trips: vec![],
        info_busstop_lists: vec![],
        info_busstops: vec![],
    }
}

fn set_sign(bus: *mut OoBus, line: &str, terminus: &str, stops: &[String]) {
    let refs: Vec<&str> = stops.iter().map(String::as_str).collect();
    crate::with_bus(bus, (), |b| {
        // Sin .hof: se arma uno vacío en memoria (no se toca ningún .hof del disco).
        let base = match b.v.host.hof.clone() {
            Some(h) => h,
            None => std::sync::Arc::new(empty_depot(line)),
        };
        match with_missing_terminus(&base, line, terminus) {
            Some((mem, idx)) => {
                let mem = std::sync::Arc::new(mem);
                b.v.host.hof = Some(mem.clone()); // (antes: los guiones del cartel leen el texto de acá)
                omsi_sim::timetable_run::set_player_destination_at(&mut b.v, &mem, line, idx, &refs);
                crate::say(0, "duty: destino fuera del .hof (o sin .hof): entrada en memoria");
            }
            None => omsi_sim::timetable_run::set_player_destination_directly(&mut b.v, Some(&*base), line, terminus, &refs),
        }
    });
}

#[cfg(test)]
mod sign_tests {
    use super::with_missing_terminus;

    fn depot(terminus: &str) -> omsi_vehicle::Hof {
        omsi_vehicle::Hof {
            path: Default::default(),
            name: "t".into(),
            service_trip: String::new(),
            global_strings: vec![],
            string_count_terminus: 2,
            string_count_busstop: 0,
            termini: vec![omsi_vehicle::hof::Terminus {
                code: 1,
                texture_id: "a".into(),
                terminus_stop: None,
                all_exit: false,
                strings: vec![terminus.into(), terminus.into()],
            }],
            bus_stops: vec![],
            info_trips: vec![],
            info_busstop_lists: vec![],
            info_busstops: vec![],
        }
    }

    #[test]
    fn a_terminus_the_depot_has_needs_no_memory_entry() {
        assert!(with_missing_terminus(&depot("Roseneck"), "110", "Roseneck").is_none());
    }

    #[test]
    fn a_missing_terminus_gets_an_in_memory_entry_with_the_line_and_the_name() {
        let (mem, idx) = with_missing_terminus(&depot("Otro"), "110", "Roseneck").expect("falta en el .hof");
        assert_eq!(mem.termini.len(), 2, "un destino más, el original sigue");
        assert_eq!(mem.termini[idx].strings[0], "ROSENECK");
        assert_eq!(mem.termini[idx].strings[2].trim(), "ROSENECK");
        assert_eq!(mem.termini[idx].strings[5], "Roseneck");
    }

    #[test]
    fn a_long_terminus_goes_on_two_lines_of_sixteen() {
        let s = super::sign_strings("Ospedale Versilia", 6);
        assert_eq!((s[1].trim(), s[2].trim()), ("OSPEDALE", "VERSILIA"));
        let s = super::sign_strings("Estación Constitución por Avenida Belgrano", 6);
        assert!(s[..4].iter().all(|t| t.chars().count() <= 16), "{s:?}");
    }
}

/// Quita el viaje del bus (el bus queda sin viaje: suben los del destino del cartel).
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_clear(bus: *mut OoBus) {
    if bus.is_null() {
        return;
    }
    with_duties(|m| m.remove(&(bus as usize)));
}

/// Avanza el viaje con la posición y la hora del bus (`day_time`: s desde 0:00). Devuelve 1 si el bus
/// acaba de salir de una parada que tenía que servir (ver `PlayerDuty::update`), 0 si no, -1 sin viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_update(bus: *mut OoBus, day_time: f64) -> i32 {
    if bus.is_null() {
        return -1;
    }
    let b = unsafe { &mut *bus };
    with_duties(|m| match m.get_mut(&(bus as usize)) {
        Some(d) => catch_unwind(AssertUnwindSafe(|| d.update(&mut b.v, day_time).is_some()))
            .map_or(0, |served| served as i32),
        None => -1,
    })
}

/// 1 si el bus tiene un viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_active(bus: *mut OoBus) -> i32 {
    with_duties(|m| m.contains_key(&(bus as usize)) as i32)
}

/// Número del viaje en curso (cambia con cada viaje nuevo); 0 sin viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_run(bus: *mut OoBus) -> u64 {
    with_duties(|m| m.get(&(bus as usize)).map_or(0, |d| d.trip_run()))
}

/// Posiciones de paradas que el editor ya tiene exactas: líneas `id|x|y|z` (coordenadas del bus).
/// Sólo llena las paradas que todavía no tienen posición (`PlayerDuty::learn_places`).
/// Devuelve el número de líneas leídas, -1 si el texto no sirve o no hay viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_learn_places(bus: *mut OoBus, text: *const c_char) -> i32 {
    if bus.is_null() || text.is_null() {
        return -1;
    }
    let text = unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned();
    let mut places: hashbrown::HashMap<i64, DVec3> = hashbrown::HashMap::new();
    for raw in text.lines() {
        let f: Vec<&str> = raw.trim().split('|').collect();
        if f.len() != 4 {
            continue;
        }
        let parsed = (|| -> Option<(i64, DVec3)> {
            Some((f[0].parse().ok()?, DVec3::new(f[1].parse().ok()?, f[2].parse().ok()?, f[3].parse().ok()?)))
        })();
        if let Some((id, p)) = parsed {
            places.insert(id, p);
        }
    }
    let n = places.len() as i32;
    with_duties(|m| match m.get_mut(&(bus as usize)) {
        Some(d) => {
            let _ = catch_unwind(AssertUnwindSafe(|| d.learn_places(&places)));
            n
        }
        None => -1,
    })
}

/// Índice del viaje en la lista cargada; -1 sin viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_trip_index(bus: *mut OoBus) -> i32 {
    with_duties(|m| m.get(&(bus as usize)).map_or(-1, |d| d.trip_index as i32))
}

/// Próxima parada del viaje (índice en sus paradas); -1 sin viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_next_stop(bus: *mut OoBus) -> i32 {
    with_duties(|m| m.get(&(bus as usize)).map_or(-1, |d| d.next_stop as i32))
}

/// 1 si el bus está parado en una parada.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_at_stop(bus: *mut OoBus) -> i32 {
    with_duties(|m| m.get(&(bus as usize)).map_or(0, |d| d.at_stop() as i32))
}

/// 1 si llegó a la última parada del viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_done(bus: *mut OoBus) -> i32 {
    with_duties(|m| m.get(&(bus as usize)).map_or(0, |d| d.trip_done() as i32))
}

/// Atraso (s, negativo = adelantado) a la hora `day_time`; 0 sin viaje.
#[unsafe(no_mangle)]
pub extern "C" fn oo_duty_delay(bus: *mut OoBus, day_time: f64) -> f64 {
    with_duties(|m| m.get(&(bus as usize)).map_or(0.0, |d| d.delay(day_time)))
}

#[cfg(test)]
mod tests {
    use super::parse_trips;

    // Mismo formato que escribe trip_text (src/tt/duty_view.cpp): 10 campos por S, 6 por T.
    #[test]
    fn parses_the_exact_text_trip_text_writes() {
        let text = "T|110_Her_Ros|110|Roseneck|29000.000|30200.000\n\
                    S|8318801|Hermsdorf|29000.000|29060.000|1|0|0|0|0\n\
                    S|8318802|Waidmannslust|29300.000|29330.000|0|0|0|0|0\n\
                    S|8318803|Roseneck|30200.000|30200.000|1|1|2.5|3.5|4.5\n";
        let trips = parse_trips(text).expect("el formato de trip_text tiene que parsear");
        assert_eq!(trips.len(), 1);
        let t = &trips[0];
        assert_eq!(t.name, "110_Her_Ros");
        assert_eq!(t.line, "110");
        assert_eq!(t.terminus, "Roseneck");
        assert_eq!(t.stops.len(), 3);
        assert_eq!(t.stops[0].object_id, 8318801);
        assert_eq!(t.stops[0].name, "Hermsdorf");
        assert!(t.stops[0].stops);
        assert!(!t.stops[1].stops, "0 = sólo pasa");
        assert!(t.stops[0].position.is_none(), "has_pos 0 => sin posición");
        assert!(t.stops[2].position.is_some(), "has_pos 1 => con posición");
    }

    // El bug de 00:00: S con 9 campos (sin el último «|0») no debe parsear en silencio.
    #[test]
    fn rejects_a_stop_line_with_nine_fields() {
        let text = "T|a|1|X|0.000|10.000\nS|1|Uno|0.000|0.000|1|0|0|0\n";
        assert!(parse_trips(text).is_none());
    }
    #[test]
    fn a_bus_without_depot_gets_a_memory_depot_with_line_and_terminus() {
        let base = std::sync::Arc::new(super::empty_depot("x"));
        let (mem, idx) = super::with_missing_terminus(&base, "25", "Ospedale Versilia").expect("sin .hof");
        assert_eq!(mem.termini[idx].strings[1].trim(), "OSPEDALE");
        assert_eq!(mem.termini[idx].strings[5], "Ospedale Versilia");
    }
}
