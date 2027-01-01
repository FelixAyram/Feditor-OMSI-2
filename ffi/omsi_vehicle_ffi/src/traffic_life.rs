//! What the editor's "Auto IA" options do to the traffic, over openOMSI's `ai_traffic::curb` and
//! `ai_traffic::emergency`: the drivers' mood, cars that park and the map's parked cars that drive
//! off, double parking, and emergency vehicles sent out so many times an hour.
//!
//! The parking spaces come from the editor (its `[carpark_p]` objects and the still cars it has put
//! on them). A parked car of the map that leaves is handed over: here it becomes a car of the
//! traffic standing in the same space (same vehicle folder, same paint), and the editor is told
//! (`oo_traffic_parking_left`) to take its still car away once the new one is drawn.

use std::cmp::Reverse;
use std::collections::HashMap;
use std::ffi::c_char;
use std::path::{Path, PathBuf};
use std::sync::Arc;

use glam::{DVec2, DVec3};
use omsi_sim::ai_traffic::control::Removal;
use omsi_sim::ai_traffic::model::{AiCar, personality};
use omsi_sim::ai_traffic::{curb, emergency};
use omsi_sim::traffic::LaneKind;
use omsi_sim::{VehicleInstance, VehicleType};

use super::{OoTraffic, next_rng, own_cars, with_t};
use crate::{cstr, say};

/// Seconds an emergency vehicle stands before its siren goes off, and for how long.
const SIREN_STUCK: f32 = 20.0;
const SIREN_QUIET: f32 = 25.0;
/// Seconds a car stands making way before the siren it waits for is switched off.
const MAKE_WAY_MOST: f32 = 25.0;
/// Emergency vehicles on duty at once, and how long each is (s).
const CALLS: usize = 2;
const CALL_LASTS: f32 = 240.0;

/// The still car on a parking space: its vehicle folder and file stem (lower case) and its paint.
struct Model {
    folder: String,
    stem: String,
    scheme: String,
}

/// An emergency vehicle that may be sent out: 0 police, 1 ambulance, 2 fire engine; how likely its
/// file is the one with the siren on.
struct SirenType {
    kind: u8,
    score: u8,
    ty: Arc<VehicleType>,
}

#[derive(Default)]
pub struct Life {
    calls_per_hour: f32,
    /// The mood the cars' drivers were tuned for.
    mood_done: Option<f32>,
    /// The cars `populate` aims at now, those at the kerb and on duty included.
    pub wanted: usize,
    models: HashMap<i64, Model>,
    next_leave: f32,
    /// (space, car): spaces whose still car drives as a car of the traffic now.
    left: Vec<(i64, u64)>,
    /// The emergency vehicles on duty: (car, until).
    calls: Vec<(u64, f32)>,
    next_call: f32,
    siren_types: Option<Vec<SirenType>>,
    looking: Option<std::thread::JoinHandle<Vec<SirenType>>>,
    /// Sirens switched off for a while: (sent out by us, `TrafficPriority` set) before.
    was: HashMap<u64, (bool, bool)>,
}

/// 0..1
fn roll(t: &mut OoTraffic) -> f32 {
    (next_rng(&mut t.rng) % 10_000) as f32 / 10_000.0
}

fn lower(s: Option<&std::ffi::OsStr>) -> String {
    s.map(|s| s.to_string_lossy().to_lowercase()).unwrap_or_default()
}

fn priority(c: &AiCar) -> bool {
    c.vehicle.var("TrafficPriority").is_some_and(|v| v > 0.5)
}

/// A vehicle for the road, as `populate` makes them; `parts`: what is coupled behind it (`Reader::parts`).
pub fn new_vehicle(t: &OoTraffic, ty: &Arc<VehicleType>, scheme: Option<usize>, parts: &super::reader::Parts) -> VehicleInstance {
    let mut host = omsi_sim::VehicleHost::new(omsi_sim::SimClock::default());
    host.paint_scheme = Some(scheme);
    host.font_lib = crate::fonts();
    let mut vehicle = VehicleInstance::new(ty.clone(), host);
    vehicle.ground = t.ground.clone();
    vehicle.apply_paint_vars(scheme);
    for (part, reversed) in parts {
        vehicle.attach_trailer_ex(part.clone(), *reversed);
    }
    vehicle
}

/// The cars at the kerb and the emergency vehicles on duty come on top of the traffic asked for
/// (the kerb's up to a quarter more: parked they cost next to nothing).
pub fn extra(t: &OoTraffic) -> usize {
    t.sim.curb_counts().0.min(t.sim.target / 4 + 2) + t.life.calls.len()
}

/// Before each step.
pub fn before(t: &mut OoTraffic, center: DVec3, forward: DVec3) {
    tune(t);
    if t.initial {
        return;
    }
    let f2 = DVec2::new(forward.x, forward.y).normalize_or_zero();
    leave(t, center, f2);
    calls(t, center, f2);
}

/// Every driver's own gaps, reaction and way of driving for the mood of the traffic (`curb::temper`):
/// once per car, and again for all when the mood is changed.
fn tune(t: &mut OoTraffic) {
    let mood = t.sim.curbside.behaviour.mood;
    let again = t.life.mood_done.is_some_and(|m| (m - mood).abs() > 0.01);
    t.life.mood_done = Some(mood);
    if again {
        t.tuned.clear();
    } else if t.tuned.len() > 20_000 {
        let alive: std::collections::HashSet<u64> = t.sim.cars.iter().map(|c| c.id).collect();
        t.tuned.retain(|id| alive.contains(id));
    }
    let (hour, now, rain) = ((t.sim.day_time / 3600.0) as f32, t.sim.time, t.routines.rain);
    for c in &mut t.sim.cars {
        if !t.tuned.insert(c.id) || c.is_rail() {
            continue;
        }
        if c.is_bus() || c.rider.is_some() {
            super::drivers::meet(&mut t.drivers, c, None, rain);
            if c.is_bus() {
                c.state.reaction = c.state.reaction.min(0.6);
            }
            continue;
        }
        let (seed, heavy) = (c.seed, c.vehicle.ty.def.mass > 6.0);
        if again {
            // (as `place_car` set them: the mood goes on top of the driver's own numbers)
            personality(&mut c.state, seed, heavy);
            c.state.lat_accel = if heavy { 1.6 } else { 2.4 + (seed % 7) as f32 * 0.1 };
        }
        curb::temper(&mut c.state, seed, mood);
        super::routines::meet(&mut t.routines, c, hour, now);
        super::drivers::meet(&mut t.drivers, c, t.routines.trip(c.id), rain);
    }
}

// -------------------------------------------------------------------- the map's parked cars

/// Now and then one of the map's parked cars near the view gets ready to leave.
fn leave(t: &mut OoTraffic, center: DVec3, f2: DVec2) {
    let share = t.sim.curbside.behaviour.park;
    if share <= 0.0 || t.sim.time < t.life.next_leave {
        return;
    }
    let r = roll(t);
    t.life.next_leave = t.sim.time + (6.0 / share).clamp(6.0, 120.0) * (0.6 + 0.8 * r);
    if t.sim.cars.len() > t.life.wanted + 4 {
        return;
    }
    let ids = t.sim.parked_near(center, 20.0, 170.0);
    let tries = if ids.is_empty() { 0 } else { 6 };
    for _ in 0..tries {
        let id = ids[(next_rng(&mut t.rng) % ids.len() as u64) as usize];
        let Some(m) = t.life.models.get(&id) else { continue };
        // the traffic's vehicle of the same folder, the same file first
        let mut same: Vec<&Arc<VehicleType>> = t.sim.types.iter().filter(|x| x.2 == LaneKind::Street && lower(x.0.def.dir().file_name()) == m.folder).map(|x| &x.0).collect();
        same.sort_by_key(|x| lower(x.def.path.file_stem()) != m.stem);
        let Some(ty) = same.first().map(|x| (*x).clone()) else { continue };
        let paint = ty.paint_schemes.iter().position(|p| !m.scheme.is_empty() && p.name.trim().eq_ignore_ascii_case(&m.scheme));
        let sure = paint.is_some() || (m.scheme.is_empty() && ty.paint_schemes.is_empty());
        let Some(at) = t.sim.curbside.spaces.get(&id).map(|s| s.pos) else { continue };
        let to = (at - center).truncate();
        // (it would change its colour before one's eyes)
        if !sure && to.length() < 150.0 && to.normalize_or_zero().dot(f2) > 0.2 {
            continue;
        }
        let Some(parts) = t.reader.parts(&ty) else { continue };
        let Some((lane, s)) = t.sim.unpark_place(id, &ty) else { continue };
        let seed = next_rng(&mut t.rng);
        let scheme = if ty.paint_schemes.is_empty() { None } else { paint.or_else(|| own_cars::scheme(&t.sim, &ty, seed >> 8)) };
        let vehicle = new_vehicle(t, &ty, scheme, &parts);
        let car = t.sim.place_car(vehicle, LaneKind::Street, lane, s, ty, seed, scheme, None, Some(0.0), None);
        let Some(i) = t.sim.cars.iter().position(|c| c.id == car) else { return };
        // (long enough for the editor to have its picture up)
        let wait = 7.0 + 8.0 * roll(t);
        if t.sim.unpark(i, id, wait) {
            t.life.left.push((id, car));
        } else {
            let _ = t.sim.take_off(i, Removal::Finished);
        }
        return;
    }
}

// -------------------------------------------------------------------- sirens

/// What kind of emergency vehicle a file is by its folder's and its own name, and how surely it is
/// the variant with the siren on.
fn siren_kind(path: &Path) -> Option<(u8, u8)> {
    let stem = lower(path.file_stem());
    let folder = lower(path.parent().and_then(|p| p.file_name()));
    let kind = kind_by_name(&stem).or_else(|| kind_by_name(&folder))?;
    let has = |w: &[&str]| w.iter().any(|w| stem.contains(w));
    let score = if has(&["active", "einsatz"]) && !has(&["inactive", "not_active"]) {
        2
    } else if has(&["code3", "blaulicht", "sirena", "siren", "urgen", "emerg"]) {
        1
    } else {
        0
    };
    Some((kind, score))
}

fn kind_by_name(name: &str) -> Option<u8> {
    let has = |w: &[&str]| w.iter().any(|w| name.contains(w));
    // (from the start of a word: "Hamburg" is no ambulance)
    let word = |w: &str| name.split(|c: char| !c.is_alphanumeric()).any(|p| p.starts_with(w));
    if has(&["polizei", "policia", "police", "polizia", "patrull"]) {
        Some(0)
    } else if has(&["ambulan", "krankenwagen", "rettungs", "notarzt"]) || word("ambu") {
        Some(1)
    } else if has(&["feuerwehr", "bombero", "firetruck", "fire_truck", "fire_engine"]) {
        Some(2)
    } else {
        None
    }
}

/// The emergency vehicles installed (`Vehicles`), a couple of each kind, those with the siren on
/// first. On a thread of its own: it reads the folders and the vehicles.
fn installed(root: PathBuf) -> Vec<SirenType> {
    let list = |d: &Path| -> Vec<PathBuf> { std::fs::read_dir(d).into_iter().flatten().flatten().map(|e| e.path()).collect() };
    let dirs = list(&root.join("Vehicles"));
    let mut found: Vec<(u8, Reverse<u8>, PathBuf)> = Vec::new();
    // the folders named so first; all of them only where there is none
    for all in [false, true] {
        for d in dirs.iter().filter(|d| all || kind_by_name(&lower(d.file_name())).is_some()) {
            for f in list(d) {
                if lower(f.extension()) == "ovh" {
                    if let Some((kind, score)) = siren_kind(&f) {
                        found.push((kind, Reverse(score), f));
                    }
                }
            }
        }
        if !found.is_empty() {
            break;
        }
    }
    found.sort();
    let mut out: Vec<SirenType> = Vec::new();
    let (mut tried, mut folders) = ([0u8; 3], Vec::new());
    for (kind, Reverse(score), f) in found {
        let k = kind as usize;
        let folder = f.parent().map(|p| p.to_path_buf()).unwrap_or_default();
        if tried[k] >= 4 || folders.contains(&folder) || out.iter().filter(|o| o.kind == kind).count() >= 2 {
            continue;
        }
        tried[k] += 1;
        match VehicleType::load_ai(&root, &f) {
            Ok(ty) if !ty.def.is_rail() && !matches!(ty.def.kind, omsi_vehicle::vehicle::VehicleKind::Other(3)) => {
                folders.push(folder);
                out.push(SirenType { kind, score, ty: Arc::new(ty) });
            }
            Ok(_) => {}
            Err(e) => say(1, &format!("traffic: emergency vehicle {}: {e}", f.display())),
        }
    }
    out
}

/// The emergency vehicles to send out: the map's own and those installed; None while they are
/// still being read.
fn siren_types(t: &mut OoTraffic) -> Option<usize> {
    if let Some(v) = &t.life.siren_types {
        return Some(v.len());
    }
    let Some(job) = &t.life.looking else {
        let root = t.root.clone();
        t.life.looking = Some(std::thread::spawn(move || installed(root)));
        return None;
    };
    if !job.is_finished() {
        return None;
    }
    let mut all = t.life.looking.take().and_then(|j| j.join().ok()).unwrap_or_default();
    for x in &t.sim.types {
        if x.2 != LaneKind::Street || all.iter().any(|o| o.ty.def.path == x.0.def.path) {
            continue;
        }
        if let Some((kind, score)) = siren_kind(&x.0.def.path) {
            all.push(SirenType { kind, score, ty: x.0.clone() });
        }
    }
    // of each kind only the best: one that stands about without its siren where there is one with it
    let best = |k: u8| all.iter().filter(|o| o.kind == k).map(|o| o.score).max().unwrap_or(0);
    let best = [best(0), best(1), best(2)];
    all.retain(|o| o.score == best[o.kind as usize]);
    if all.is_empty() {
        say(1, "traffic: no police car, ambulance or fire engine installed: no emergencies");
    }
    for o in &all {
        say(0, &format!("traffic: emergency vehicle {}", o.ty.def.path.display()));
    }
    let n = all.len();
    t.life.siren_types = Some(all);
    Some(n)
}

/// Emergency vehicles come onto the road out of sight, so many times an hour, and go on their way
/// with the siren on for a few minutes.
fn calls(t: &mut OoTraffic, center: DVec3, f2: DVec2) {
    let now = t.sim.time;
    if !t.life.calls.is_empty() {
        let list = std::mem::take(&mut t.life.calls);
        for (id, until) in list {
            let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) else {
                t.life.was.remove(&id);
                continue;
            };
            if now < until {
                t.life.calls.push((id, until));
                continue;
            }
            // back to an ordinary drive
            c.on_call = false;
            c.vehicle.set_var("TrafficPriority", 0.0);
            t.life.was.remove(&id);
            t.siren_quiet.remove(&id);
        }
    }
    let rate = t.life.calls_per_hour;
    if rate <= 0.0 {
        t.life.next_call = 0.0;
        return;
    }
    let every = 3600.0 / rate;
    if t.life.next_call <= 0.0 {
        // (the first one soon after they are switched on)
        t.life.next_call = now + (every * 0.4).min(40.0);
    }
    // (looked for ahead of the first)
    let types = siren_types(t);
    if now < t.life.next_call || t.life.calls.len() >= CALLS {
        return;
    }
    match types {
        None => t.life.next_call = now + 1.0,
        Some(0) => t.life.next_call = now + 60.0,
        Some(n) => {
            let r = roll(t);
            t.life.next_call = now + if send(t, n, center, f2) { every * (0.6 + 0.8 * r) } else { 2.0 };
        }
    }
}

/// One of the `n` emergency vehicles put on a street out of sight, best one that leads this way.
fn send(t: &mut OoTraffic, n: usize, center: DVec3, f2: DVec2) -> bool {
    let k = (next_rng(&mut t.rng) % n as u64) as usize;
    let Some(ty) = t.life.siren_types.as_ref().and_then(|v| v.get(k)).map(|o| o.ty.clone()) else { return false };
    let reach = t.sim.spawn_radius.min(330.0);
    let lanes = t.sim.net.lanes_starting_near(center, reach);
    if lanes.is_empty() {
        return false;
    }
    let mut best: Option<(f64, usize, f32, DVec3, f64)> = None;
    for _ in 0..60 {
        let li = lanes[(next_rng(&mut t.rng) % lanes.len() as u64) as usize];
        let along = roll(t);
        let l = &t.sim.net.lanes[li];
        if l.kind != LaneKind::Street || l.density <= 0.0 || l.no_cars || l.length() < 10.0 || l.traffic_light.is_some() || l.source == 2 || l.next.is_empty() {
            continue;
        }
        let s = 2.0 + along * (l.length() - 6.0);
        let (pos, heading) = l.at(s);
        let to = (pos - center).truncate();
        let (d, way) = (to.length(), to.normalize_or_zero());
        if !(90.0..=reach).contains(&d) || (d < 260.0 && way.dot(f2) > 0.3) {
            continue;
        }
        let h = (heading as f64).to_radians();
        let score = -way.dot(DVec2::new(h.sin(), h.cos())) - ((d - 180.0) / 150.0).abs() * 0.4;
        if best.is_none_or(|b| b.0 < score) {
            best = Some((score, li, s, pos, heading as f64));
        }
    }
    let Some((_, lane, s, pos, heading)) = best else { return false };
    if !t.sim.spawn_clear(&ty, pos, heading) || !t.sim.spawn_gap(pos) {
        return false;
    }
    let Some(parts) = t.reader.parts(&ty) else { return false };
    let seed = next_rng(&mut t.rng);
    let scheme = if ty.paint_schemes.is_empty() { None } else { own_cars::scheme(&t.sim, &ty, seed >> 8) };
    let vehicle = new_vehicle(t, &ty, scheme, &parts);
    let id = t.sim.place_car(vehicle, LaneKind::Street, lane, s, ty, seed, scheme, None, None, None);
    let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) else { return false };
    c.on_call = true;
    if c.vehicle.var("TrafficPriority").is_some() {
        c.vehicle.set_var("TrafficPriority", 1.0);
    }
    t.life.calls.push((id, t.sim.time + CALL_LASTS));
    true
}

/// A siren stuck in a street too full to let it by (or a car that has made way for it for long) is
/// switched off for a while: everybody drives on, and it asks again once it has moved.
pub fn unjam(t: &mut OoTraffic, dt: f32) {
    let now = t.sim.time;
    let mut stuck: Vec<u64> = Vec::new();
    let mut seen = std::collections::HashSet::new();
    for c in &mut t.sim.cars {
        if emergency::active(c) && c.stopped > SIREN_STUCK {
            stuck.push(c.id);
        }
        let Some(w) = c.make_way else { continue };
        if c.vehicle.physics.speed.abs() > 0.5 {
            continue;
        }
        seen.insert(c.id);
        let e = t.make_way_wait.entry(c.id).or_insert(0.0);
        *e += dt;
        if *e > MAKE_WAY_MOST {
            stuck.push(w.from);
            c.make_way = None;
            c.state.speed_cap = None;
            *e = 0.0;
        }
    }
    t.make_way_wait.retain(|id, _| seen.contains(id));
    if stuck.is_empty() && t.siren_quiet.is_empty() {
        return;
    }
    let mut alive = std::collections::HashSet::new();
    for c in &mut t.sim.cars {
        let id = c.id;
        if stuck.contains(&id) && !t.siren_quiet.contains_key(&id) {
            t.life.was.insert(id, (c.on_call, priority(c)));
            t.siren_quiet.insert(id, now + SIREN_QUIET);
        }
        let Some(until) = t.siren_quiet.get(&id).copied() else { continue };
        if now < until || c.stopped > 2.0 {
            alive.insert(id);
            c.on_call = false;
            c.vehicle.set_var("TrafficPriority", 0.0);
        } else if let Some((sent, set)) = t.life.was.remove(&id) {
            c.on_call = sent;
            if set {
                c.vehicle.set_var("TrafficPriority", 1.0);
            }
        }
    }
    t.siren_quiet.retain(|id, _| alive.contains(id));
    t.life.was.retain(|id, _| alive.contains(id));
}

/// What a car does at the kerb or on duty, for `oo_traffic_car_state`: 7 parking / leaving, 12 parked,
/// 13 double-parked, 15 looking for a place; `other` is what it would be otherwise.
pub fn action(c: &AiCar, now: f32, other: i32) -> i32 {
    use curb::Phase;
    match c.curb.as_ref().map(|k| k.phase) {
        Some(Phase::Parked) => 12,
        Some(Phase::Double | Phase::DoubleOut) => 13,
        Some(Phase::Towed) => 13,
        // (backing up for a bus: giving way)
        Some(Phase::Room) => 5,
        Some(_) => 7,
        None if (0..=2).contains(&other) && emergency::active(c) => 14,
        None if (0..=2).contains(&other) && c.seek_until > now => 15,
        None => other,
    }
}

// -------------------------------------------------------------------- the editor's side

/// How the traffic behaves: the share of the cars that look for a place to park and that double-park
/// (%), the mood (0 calm .. 50 as usual .. 100 in a hurry), emergency vehicles sent out an hour.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_behaviour(t: *mut OoTraffic, park_pct: f32, double_pct: f32, mood_pct: f32, emergencies_per_hour: f32) {
    let share = |v: f32| if v.is_finite() { (v / 100.0).clamp(0.0, 1.0) } else { 0.0 };
    with_t(t, (), |t| {
        t.sim.curbside.behaviour = curb::Behaviour { park: share(park_pct), double_park: share(double_pct), mood: share(mood_pct) };
        t.life.calls_per_hour = if emergencies_per_hour.is_finite() { emergencies_per_hour.clamp(0.0, 240.0) } else { 0.0 };
    })
}

/// One `[carpark_p]` space: its middle on the road, the parked car's heading (deg), whether a still
/// car stands there, that car's file and its paint scheme's name (UTF-8, may be null).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoParkingSpace {
    pub id: i64,
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub heading_deg: f32,
    pub taken: i32,
    pub car: *const c_char,
    pub scheme: *const c_char,
}

/// The map's parking spaces around the view as they are now (those missing are gone), and the places
/// (x, y, z each: the bus stops) near which nobody double-parks.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_parking(t: *mut OoTraffic, spaces: *const OoParkingSpace, n: usize, keep_free: *const f64, n_keep: usize) {
    with_t(t, (), |t| {
        let list: &[OoParkingSpace] = if spaces.is_null() || n == 0 { &[] } else { unsafe { std::slice::from_raw_parts(spaces, n) } };
        let all: Vec<(i64, DVec3, f64, bool)> = list.iter().map(|s| (s.id, DVec3::new(s.x, s.y, s.z), s.heading_deg as f64, s.taken != 0)).collect();
        t.sim.set_spaces(&all);
        t.life.models.clear();
        for s in list.iter().filter(|s| s.taken != 0) {
            let Some(car) = (unsafe { cstr(s.car) }) else { continue };
            let p = Path::new(car);
            let scheme = unsafe { cstr(s.scheme) }.unwrap_or("").trim().to_string();
            t.life.models.insert(s.id, Model { folder: lower(p.parent().and_then(|d| d.file_name())), stem: lower(p.file_stem()), scheme });
        }
        let free: &[f64] = if keep_free.is_null() || n_keep == 0 { &[] } else { unsafe { std::slice::from_raw_parts(keep_free, n_keep * 3) } };
        t.sim.curbside.keep_free = free.chunks(3).map(|p| DVec3::new(p[0], p[1], p[2])).collect();
    })
}

/// The spaces whose still car has become a car of the traffic since the last call, as (space id, car
/// id) pairs, `cap` pairs at most: the editor takes the still car away. Returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_parking_left(t: *mut OoTraffic, out: *mut i64, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let n = t.life.left.len().min(cap);
        for (k, (space, car)) in t.life.left.drain(..n).enumerate() {
            unsafe {
                *out.add(k * 2) = space;
                *out.add(k * 2 + 1) = car as i64;
            }
        }
        n
    })
}

/// For the editor's options: [0] parked at the kerb, [1] double-parked, [2] parking or on the way to a
/// space, [3] emergency vehicles on duty, [4] kinds of them to send out (-1: still looking, or not
/// asked for yet), [5] parking spaces known, [6] of them free. Returns how many were written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_life(t: *mut OoTraffic, out: *mut i32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let (parked, double, busy) = t.sim.curb_counts();
        let spaces = &t.sim.curbside.spaces;
        let v = [
            parked as i32,
            double as i32,
            busy as i32,
            t.sim.cars.iter().filter(|c| emergency::active(c)).count() as i32,
            t.life.siren_types.as_ref().map_or(-1, |s| s.len() as i32),
            spaces.len() as i32,
            spaces.values().filter(|s| s.holder == curb::Holder::Free).count() as i32,
        ];
        let n = v.len().min(cap);
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out, n) };
        n
    })
}
