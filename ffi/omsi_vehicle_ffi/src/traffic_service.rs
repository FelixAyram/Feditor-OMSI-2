//! The timetable buses' trips for the editor: names and times for their scripts and passengers, the way on as the map
//! streams in, the tour's next trip with its signs, and the pictures the scripts draw (`[scripttexture]`).

use std::ffi::c_char;
use std::path::{Path, PathBuf};

use glam::DVec3;
use omsi_sim::VehicleInstance;
use omsi_sim::ai_traffic::bus_service::{AiTimetable, Phase, Stop};
use omsi_sim::timetable_run::route::place_stops;
use omsi_sim::traffic::{LaneKind, Network};

use super::{OoTraffic, with_t};
use crate::{cstr, say};

/// What a bus still has before it: a `TrafficSim` has no timetable of its own here (openOMSI's `ScheduleSim::carry_on`).
#[derive(Default)]
pub(super) struct Trip {
    /// the track's entries (owner id, path index) not in its route yet; none for a trip of stations only
    pub entries: Vec<(i64, i64)>,
    /// stations (x, y, object id, departure) handed over and not on its route yet
    pub pend: Vec<[f64; 4]>,
    /// the editor has more stations for it, where the map is not loaded yet
    pub open: bool,
    pub tries: u32,
    pub seats: (i32, i32),
}

/// Seconds between two looks at the ways on, and how much way ahead is enough (m).
const LOOK_EVERY: f32 = 0.5;
const AHEAD: f32 = 700.0;
/// The next trip begins this near (m) to where the last one ended, or another bus does it.
const TAKE_ON: f32 = 1500.0;

pub(super) fn way_length(net: &Network, way: &[usize]) -> f32 {
    way.iter().map(|&l| net.lanes[l].length()).sum()
}

/// How many of the stations (x, y, object id, departure) a bus on `way` comes by, in their order and on the side of the
/// road their platform is.
pub(super) fn served(net: &Network, sides: &std::collections::HashMap<i64, f32>, way: &[usize], stops: &[f64]) -> usize {
    let (mut from, mut n) = (0, 0);
    for q in stops.chunks_exact(4) {
        let Some(&l) = way.get(from) else { break };
        let side = sides.get(&(q[2] as i64)).copied().unwrap_or(0.0) as u8;
        let at = DVec3::new(q[0], q[1], net.lanes[l].at(0.0).0.z);
        if let Some((ri, _, lat)) = net.project_stop_on_route_side(way, at, Some(25.0), from, side) {
            let left = net.left_hand != (side == 1);
            if ri >= from && (side == 2 || if left { lat < 0.0 } else { lat > 0.0 }) {
                (from, n) = (ri, n + 1);
            }
        }
    }
    n
}

/// The way from lane `last` to entry `e` (without `last`); `Err(true)`: its lanes are there, but no way to them.
fn to_entry(net: &Network, last: usize, e: (i64, i64)) -> Result<Vec<usize>, bool> {
    let cands: Vec<usize> = net
        .lanes
        .iter()
        .enumerate()
        .filter(|(_, l)| l.key.is_some_and(|k| k.id == e.0 && i64::from(k.path) == e.1) && l.points.first().is_some_and(|p| p.z > -50_000.0))
        .map(|(i, _)| i)
        .collect();
    if cands.is_empty() {
        return Err(false);
    }
    if let Some(&l) = cands.iter().find(|l| net.lanes[last].next.contains(l)) {
        return Ok(vec![l]);
    }
    if cands.contains(&last) {
        return Ok(Vec::new());
    }
    cands
        .iter()
        .take(2)
        .filter_map(|&l| net.shortest_path(last, l))
        .map(|p| (way_length(net, &p[1..p.len() - 1]), p))
        .filter(|(len, _)| *len < TAKE_ON)
        .min_by(|a, b| a.0.total_cmp(&b.0))
        .map(|(_, p)| p[1..].to_vec())
        .ok_or(true)
}

/// The way from lane `last` to a station (without `last`), on the side of the road its platform is.
fn to_stop(net: &Network, last: usize, q: &[f64; 4], side: f32) -> Option<Vec<usize>> {
    let mut near: Vec<(f64, usize)> = net
        .lanes
        .iter()
        .enumerate()
        .filter(|(_, l)| l.kind == LaneKind::Street && l.points.first().is_some_and(|p| p.z > -50_000.0))
        .filter_map(|(i, l)| {
            // (most lanes of a city are nowhere near: their first point says so)
            let a = l.points[0];
            let reach = f64::from(l.length()) + 25.0;
            if (a.x - q[0]).abs() > reach || (a.y - q[1]).abs() > reach {
                return None;
            }
            let (_, d) = l.nearest_point(DVec3::new(q[0], q[1], a.z))?;
            if d > 20.0 {
                return None;
            }
            let lat = net.project_stop_on_route_side(&[i], DVec3::new(q[0], q[1], a.z), Some(25.0), 0, side as u8)?.2;
            let left = net.left_hand != (side as u8 == 1);
            let kerb = side as u8 == 2 || if left { lat < 0.0 } else { lat > 0.0 };
            Some((d + if kerb { 0.0 } else { 100.0 }, i))
        })
        .collect();
    near.sort_by(|a, b| a.0.total_cmp(&b.0));
    // (three were all pieces of one crossing or of a lane it could not come to, and the station was left out)
    near.into_iter().take(12).find_map(|(_, l)| net.shortest_path(last, l)).map(|p| p[1..].to_vec())
}

/// Every bus's way on over the lanes the network has gained; one bus with a way to look for a step.
pub(super) fn carry_on(t: &mut OoTraffic, dt: f32) {
    if t.trips.is_empty() {
        return;
    }
    t.trips_look += dt;
    if t.trips_look < LOOK_EVERY {
        return;
    }
    t.trips_look = 0.0;
    let on_road: std::collections::HashSet<u64> = t.sim.cars.iter().filter(|c| c.bus.is_some()).map(|c| c.id).collect();
    t.trips.retain(|id, _| on_road.contains(id));
    let mut ids: Vec<u64> = t.trips.iter().filter(|(_, r)| !r.entries.is_empty() || !r.pend.is_empty()).map(|(id, _)| *id).collect();
    ids.sort_unstable();
    // (each in its turn)
    let from = ids.partition_point(|id| *id <= t.trips_last);
    let k = from.min(ids.len());
    ids.rotate_left(k);
    for id in ids {
        if carry_one(t, id) {
            t.trips_last = id;
            break;
        }
    }
    for c in &mut t.sim.cars {
        if let (Some(b), Some(r)) = (c.bus.as_mut(), t.trips.get(&c.id)) {
            if b.phase != Phase::TripDone {
                b.route_open = r.open || !r.entries.is_empty() || !r.pend.is_empty();
            }
        }
    }
}

/// True when it looked for a way (which takes its time).
fn carry_one(t: &mut OoTraffic, id: u64) -> bool {
    let Some(ci) = t.sim.cars.iter().position(|c| c.id == id) else { return false };
    let Some(r) = t.trips.get_mut(&id) else { return false };
    let net = &t.sim.net;
    let st = &t.sim.cars[ci].state;
    let Some(&last) = st.route.last() else { return false };
    let here = st.route_index.min(st.route.len() - 1);
    if way_length(net, &st.route[here..]) - st.s > AHEAD {
        return false;
    }
    let mut more: Vec<usize> = Vec::new();
    if !r.entries.is_empty() {
        let mut taken = 0;
        let mut at = last;
        for &e in r.entries.iter().take(40) {
            match to_entry(net, at, e) {
                Ok(way) => {
                    at = way.last().copied().unwrap_or(at);
                    more.extend(way);
                    taken += 1;
                }
                Err(false) => break, // (not loaded yet)
                Err(true) => {
                    // (its track does not join up here: the trip ends where the road does)
                    if taken == 0 {
                        say(0, &format!("traffic: timetable bus {id}: no way on to its track, its trip ends here"));
                        r.entries.clear();
                        r.pend.clear();
                        r.open = false;
                        return true;
                    }
                    break;
                }
            }
        }
        r.entries.drain(..taken);
        if taken == 0 {
            return false;
        }
    } else {
        let q = r.pend[0];
        let side = t.stop_sides.get(&(q[2] as i64)).copied().unwrap_or(0.0);
        match to_stop(net, last, &q, side) {
            Some(way) => {
                more = way;
                r.tries = 0;
            }
            None => {
                r.tries += 1;
                if r.tries >= 8 {
                    say(0, &format!("traffic: timetable bus {id}: no way to its station {}, left out", q[2]));
                    r.pend.remove(0);
                    r.tries = 0;
                }
                return true;
            }
        }
    }
    let ty = t.sim.cars[ci].vehicle.ty.clone();
    let car = &mut t.sim.cars[ci];
    car.state.route.extend(more);
    let route = car.state.route.clone();
    let queued = car.bus.as_ref().and_then(|b| b.stops.back()).map(|s| s.ri);
    let mut from = queued.unwrap_or(0).max(here);
    let on_track = !r.entries.is_empty();
    let mut put: Vec<(usize, f32, f32, f64, i64, f32)> = Vec::new();
    let mut left = Vec::new();
    let mut open = true; // (stations only: in their order, none before the one ahead of it)
    for q in r.pend.drain(..) {
        let oid = q[2] as i64;
        let side = t.stop_sides.get(&oid).copied().unwrap_or(0.0);
        let z = net.lanes[route[from]].at(0.0).0.z;
        let hit = if open { net.project_stop_on_route_side(&route, DVec3::new(q[0], q[1], z), Some(25.0), from, side as u8) } else { None };
        match hit {
            Some((ri, s, lat)) => {
                put.push((ri, s, lat, q[3], oid, side));
                from = ri;
            }
            None => {
                left.push(q);
                open = on_track;
            }
        }
    }
    r.pend = left;
    place_stops(net, &route, 0, &mut put, &ty, false);
    put.sort_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)));
    let (lane_i, s0) = (car.state.route_index, car.state.s);
    if let Some(b) = car.bus.as_mut() {
        for mut p in put {
            if p.0 == lane_i && p.1 <= s0 + 0.3 {
                if s0 - p.1 > 25.0 {
                    continue; // (behind it)
                }
                (p.1, p.2) = (s0 + 0.3, 0.0); // (the one it stands at)
            }
            b.stops.push_back(Stop::from_tuple(p));
        }
    }
    car.state.planned_next = None;
    car.state.plan_next(net);
    true
}

/// A bus whose trips are done: its signs say so (the depot file's service trip, else its empty row).
pub(super) fn out_of_service(v: &mut VehicleInstance) {
    if let Some(k) = v.ty.program.str_var("Linie") {
        v.state.str_vars[k as usize].clear();
    }
    if let Some(h) = v.host.hof.clone() {
        let name = h.service_trip.trim();
        let named = |t: &omsi_vehicle::hof::Terminus| {
            !name.is_empty() && (t.texture_id.trim().eq_ignore_ascii_case(name) || t.strings.iter().any(|s| s.trim().eq_ignore_ascii_case(name)))
        };
        let row = h.termini.iter().position(named).or_else(|| h.termini.iter().position(|t| t.strings.iter().all(|s| s.trim().is_empty())));
        if let Some(ti) = row {
            omsi_sim::timetable_run::set_ai_destination_at(v, &h, "", ti, &[]);
        }
    }
    v.host.schedule_active = 0.0;
    v.host.tt_line.clear();
    v.host.tt_stops.clear();
    v.host.tt_stop_ids.clear();
    v.host.tt_busstop_index = -1;
    v.host.tt_terminus_index = -1;
    v.host.tt_delay = 0.0;
    v.set_var("schedule_active", 0.0);
}

fn quads(p: *const f64, n: usize) -> Vec<[f64; 4]> {
    if p.is_null() { Vec::new() } else { unsafe { std::slice::from_raw_parts(p, n * 4) }.chunks(4).map(|q| [q[0], q[1], q[2], q[3]]).collect() }
}

fn pairs(p: *const i64, n: usize) -> Vec<(i64, i64)> {
    if p.is_null() { Vec::new() } else { unsafe { std::slice::from_raw_parts(p, n * 2) }.chunks(2).map(|q| (q[0], q[1])).collect() }
}

/// (seats, places to stand) of a vehicle and what it pulls, by its passenger cabins: a place under 0.1 m high is a
/// place to stand.
fn places(v: &VehicleInstance) -> (i32, i32) {
    let count = |def: &omsi_vehicle::Vehicle| -> (i32, i32) {
        let Some(file) = def.passenger_cabin.as_deref().filter(|f| !f.trim().is_empty()) else { return (0, 0) };
        let path: PathBuf = def.path.parent().unwrap_or(Path::new("")).join(file.trim().replace('\\', "/"));
        let Ok(c) = omsi_vehicle::PassengerCabin::load(&path) else { return (0, 0) };
        let stand = c.pass_positions.iter().filter(|p| p.height < 0.1).count() as i32;
        (c.pass_positions.len() as i32 - stand, stand)
    };
    let mut sum = count(&v.ty.def);
    for t in &v.trailers {
        let more = count(&t.ty.def);
        sum = (sum.0 + more.0, sum.1 + more.1);
    }
    sum
}

/// The whole trip of timetable bus `id`, right after it was put on the road or given its next one: `ids` and `times`
/// (seconds of the day) of all its `n` stations, `names` one a line. `open`: more stations are to come
/// (`oo_traffic_bus_more`).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bus_trip(
    t: *mut OoTraffic,
    id: u64,
    ids: *const i64,
    times: *const f64,
    names: *const c_char,
    n: usize,
    line: *const c_char,
    terminus: *const c_char,
    open: i32,
) -> i32 {
    if n == 0 || ids.is_null() || times.is_null() {
        return 0;
    }
    let ids = unsafe { std::slice::from_raw_parts(ids, n) };
    let times = unsafe { std::slice::from_raw_parts(times, n) };
    let names = unsafe { cstr(names) }.unwrap_or("").to_string();
    let names: Vec<String> = names.split('\n').map(|s| s.trim().to_string()).chain(std::iter::repeat(String::new())).take(n).collect();
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    let terminus = unsafe { cstr(terminus) }.unwrap_or("").to_string();
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) else { return 0 };
        let Some(b) = c.bus.as_mut() else { return 0 };
        b.terminus = terminus.clone();
        b.last_stop = ids.last().copied();
        let stops = (0..n).map(|k| (ids[k], names[k].clone(), times[k] as f32, times[k] as f32)).collect();
        AiTimetable { line: line.clone(), terminus: terminus.clone(), stops }.install(&mut c.vehicle.host, b.stops.front());
        // (again with the stations' names: the depot file's route, which the displays inside follow, goes by them)
        let hof = c.vehicle.host.hof.clone();
        let names: Vec<&str> = names.iter().map(String::as_str).collect();
        omsi_sim::timetable_run::set_ai_destination(&mut c.vehicle, hof.as_deref(), &line, &terminus, &names);
        let seats = places(&c.vehicle);
        let r = t.trips.entry(id).or_default();
        r.open = open != 0;
        r.seats = seats;
        b_open(c, r);
        1
    })
}

fn b_open(c: &mut omsi_sim::ai_traffic::model::AiCar, r: &Trip) {
    if let Some(b) = c.bus.as_mut() {
        b.route_open = r.open || !r.entries.is_empty() || !r.pend.is_empty();
    }
}

/// Stations of its trip whose tiles have come in, (x, y, object id, departure) each.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bus_more(t: *mut OoTraffic, id: u64, stops: *const f64, n: usize, open: i32) -> i32 {
    let stops = quads(stops, n);
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id && c.bus.is_some()) else { return 0 };
        let r = t.trips.entry(id).or_default();
        r.pend.extend(stops);
        r.open = open != 0;
        if !c.trip_done() {
            b_open(c, r);
        }
        1
    })
}

/// The next trip of its tour for bus `id`, which stands at the end of the last one. `oo_traffic_bus_trip` next.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bus_next(
    t: *mut OoTraffic,
    id: u64,
    entries: *const i64,
    n_entries: usize,
    stops: *const f64,
    n_stops: usize,
    line: *const c_char,
) -> i32 {
    let mut entries = pairs(entries, n_entries);
    let stops = quads(stops, n_stops);
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    with_t(t, 0, |t| {
        let Some(ci) = t.sim.cars.iter().position(|c| c.id == id && c.trip_done()) else { return 0 };
        let (lane, s) = (t.sim.cars[ci].state.lane, t.sim.cars[ci].state.s);
        // (it may stand on the new trip's track already, a few entries on)
        if let Some(k) = t.sim.net.lanes[lane].key {
            if let Some(at) = entries.iter().take(12).position(|e| e.0 == k.id && e.1 == i64::from(k.path)) {
                entries.drain(..=at);
            }
        }
        t.sim.reroute(ci, vec![lane], s, Vec::new(), true);
        let c = &mut t.sim.cars[ci];
        c.gone = false;
        if let Some(k) = c.vehicle.ty.program.str_var("Linie") {
            c.vehicle.state.str_vars[k as usize] = line;
        }
        c.vehicle.set_var("schedule_active", 1.0);
        let r = t.trips.entry(id).or_default();
        (r.entries, r.pend, r.open, r.tries) = (entries, stops, false, 0);
        b_open(c, r);
        let _ = carry_one(t, id);
        1
    })
}

/// People still on their way to its doors at stop `stop`: it keeps them open `secs` more (openOMSI's own limit holds).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bus_hold(t: *mut OoTraffic, id: u64, stop: i64, secs: f32) {
    with_t(t, (), |t| t.sim.hold_boarding(id, Some(stop), secs.clamp(0.0, 20.0)))
}

#[repr(C)]
pub struct OoBusInfo {
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub heading_deg: f32,
    /// seconds behind its timetable
    pub delay: f32,
    /// 0 driving, 1 boarding, 2 waiting with its doors shut, 3 closing, 4 its trip is done
    pub phase: i32,
    /// by its script's doors; by the phase where it has none known
    pub doors_open: i32,
    /// index of its next (or this) station in the trip, -1 none
    pub next: i32,
    pub seats: i32,
    pub standing: i32,
    /// stations on its route still to come
    pub stops_left: i32,
}

/// How timetable bus `id` does: 1, or 0 when it is gone or out of service.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bus_info(t: *mut OoTraffic, id: u64, out: *mut OoBusInfo) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return 0 };
        let Some(b) = c.bus.as_ref() else { return 0 };
        let v = &c.vehicle;
        let doors: Vec<f32> = ["door_0", "door_1", "door_2", "door_3"].iter().filter_map(|n| v.var(n)).collect();
        let seats = t.trips.get(&id).map_or((0, 0), |r| r.seats);
        let info = OoBusInfo {
            x: v.position.x,
            y: v.position.y,
            z: v.position.z,
            heading_deg: v.heading as f32,
            delay: v.host.tt_delay as f32,
            phase: match b.phase {
                Phase::Running => 0,
                Phase::Boarding => 1,
                Phase::Waiting => 2,
                Phase::Closing => 3,
                Phase::TripDone => 4,
            },
            doors_open: i32::from(if doors.is_empty() { b.at_station() } else { doors.iter().any(|d| *d > 0.1) }),
            next: if v.host.tt_stops.is_empty() { -1 } else { v.host.tt_busstop_index },
            seats: seats.0,
            standing: seats.1,
            stops_left: b.stops.len() as i32,
        };
        unsafe { out.write(info) };
        1
    })
}

/// `[scripttexture]` `n` of a vehicle, RGBA from the top: only when its script has let a new picture go since the last
/// call, or with `whole` as it is now. Returns its bytes, 0 none.
fn script_texture(v: &mut VehicleInstance, n: i32, whole: i32, out: *mut u8, cap: usize, w: *mut u32, h: *mut u32) -> usize {
    let Some(s) = usize::try_from(n).ok().and_then(|n| v.host.script_textures.get_mut(n)) else { return 0 };
    let size = (s.width * s.height * 4) as usize;
    if out.is_null() || w.is_null() || h.is_null() || size > cap {
        return 0;
    }
    let new = s.take_upload();
    let Some(px) = new.as_ref().or(if whole != 0 { Some(&s.rgba) } else { None }).filter(|p| p.len() == size) else { return 0 };
    unsafe {
        std::ptr::copy_nonoverlapping(px.as_ptr(), out, size);
        *w = s.width;
        *h = s.height;
    }
    size
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_script_texture(t: *mut OoTraffic, i: i32, n: i32, whole: i32, out: *mut u8, cap: usize, w: *mut u32, h: *mut u32) -> usize {
    with_t(t, 0, |t| match t.sim.cars.get_mut(i.max(0) as usize) {
        Some(c) => script_texture(&mut c.vehicle, n, whole, out, cap, w, h),
        None => 0,
    })
}

/// The same of the player's bus.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_script_texture(bus: *mut crate::OoBus, n: i32, whole: i32, out: *mut u8, cap: usize, w: *mut u32, h: *mut u32) -> usize {
    crate::with_bus(bus, 0, |b| script_texture(&mut b.v, n, whole, out, cap, w, h))
}

#[cfg(test)]
mod way_tests {
    use super::*;
    use omsi_sim::traffic::LaneBuilder;

    /// A way past both stops on their own side is worth more than one that comes by on the other.
    #[test]
    fn stops_count_on_their_own_side_and_in_their_order() {
        let lane = |x: f64, y: f64, h: f64| LaneBuilder::arc(DVec3::new(x, y, 0.0), h, 100.0, 0.0, 0.0, LaneKind::Street, 3.0);
        let net = Network { lanes: vec![lane(1.75, 0.0, 0.0), lane(1.75, 100.0, 0.0), lane(-1.75, 200.0, 180.0), lane(-1.75, 100.0, 180.0)], ..Default::default() };
        let sides = std::collections::HashMap::new();
        let stops = [5.0, 50.0, 1.0, 0.0, 5.0, 150.0, 2.0, 60.0];
        assert_eq!(served(&net, &sides, &[0, 1], &stops), 2);
        assert_eq!(served(&net, &sides, &[2, 3], &stops), 0);
        assert_eq!(served(&net, &sides, &[0], &stops), 1);
        assert_eq!(way_length(&net, &[0, 1]), 200.0);
    }
}
