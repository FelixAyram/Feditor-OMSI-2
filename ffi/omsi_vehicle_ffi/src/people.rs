//! The people of the map (openOMSI's `PeopleSim`, AGPL-3.0) over a C ABI for the map editor: they wait at the
//! stops for the lines that call there, board the player's bus and the timetable buses by destination, doors and
//! free places, ride, ask for their stop and get off.
//!
//! Who decides what is openOMSI's; here are the world it asks about (the editor's stops, waiting places and
//! ground), the timetable's destinations, and what the editor draws: near the eye a person has a skin of their
//! own, further off one of a few poses of their figure, which the editor draws as instances of one mesh.
//!
//! Threads: `oo_people_step` runs on the traffic's thread; everything else on the editor's. The simulation is
//! behind a lock that both take only while the traffic is at rest (`oo_people_before`), the picture behind one of
//! its own that is held for a pointer's copy.

use std::collections::{HashMap, HashSet};
use std::ffi::{c_char, c_void};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

use glam::{Affine3A, DVec3, Mat4, Quat, Vec3};
use omsi_sim::collision::{CollisionWorld, Obb};
use omsi_sim::human::{HumanType, SLOTS};
use omsi_sim::human_omsi::{AnimInput, OmsiAnim};
use omsi_sim::people::cabin::{BusNow, DrawnBus};
use omsi_sim::people::pax::{StopPlan, TripPlan};
use omsi_sim::people::{BusId, DutyTrip, Eye, PeopleSim, Place, PlayerBusView, State, World};
use omsi_sim::traffic::LaneKind;
use omsi_sim::timetable_run::{TripTimes, station_targets, trip_stations};
use omsi_sim::world_data::ObjectPlaces;

use super::OoTraffic;
use super::reader::lock;
use crate::{OoBus, cstr, global, guard, say, write_cstr};

#[path = "clips/mod.rs"]
mod clips;
#[path = "smooth.rs"]
mod smooth;
#[path = "uniform.rs"]
mod uniform;
#[path = "body.rs"]
mod body;

type Ground = Arc<dyn Fn(f64, f64) -> Option<f64> + Send + Sync>;
type Targets = hashbrown::HashMap<i64, Vec<(String, hashbrown::HashSet<String>)>>;
type TargetObjects = hashbrown::HashMap<i64, hashbrown::HashMap<String, Vec<i64>>>;

/// A bus stop of the map (its `[busstop]` strings read by the editor).
#[repr(C)]
pub struct OoPeopleStop {
    pub id: i64,
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub heading: f64,
    pub enter_max: f32,
    pub enter_min: f32,
    pub exit_weight: f32,
    pub side: f32,
    pub length: f32,
    pub name: *const c_char,
}

/// An object near a stop: the `[passpos]` of its `.sco`'s `[passengercabin]` are places to wait at.
#[repr(C)]
pub struct OoPeopleObject {
    pub id: i64,
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub heading: f64,
    pub sco: *const c_char,
}

/// Somebody to draw.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoPerson {
    pub id: u32,
    /// figure and clothes (`oo_people_look_*`)
    pub look: i32,
    /// the pose of it (`oo_people_pose_mesh`)
    pub pose: i32,
    /// their own skin in this picture (`oo_people_skin`), -1 none: the pose does
    pub skin: i32,
    /// the traffic's vehicle they ride in, 0 none, all bits the player's bus
    pub bus: u64,
    /// what the floats of the place leave out (m)
    pub lo: [f32; 3],
    pub interior: f32,
    pub m: [f32; 16],
    /// what goes with them: 1 a wheelchair, 2 a pram, 3 a baby in the arms, 4 a white cane, 5 an open umbrella
    pub prop: i32,
    /// their own skin is not that of the frame before
    pub moves: i32,
    /// how far their wheelchair has gone (m, round and round up to 1000)
    pub rolled: f32,
    pub spare: f32,
}

/// Something that happened to somebody (`folk`), for the editor to show or to ask the driver.
#[repr(C)]
pub struct OoFolkEvent {
    pub kind: i32,
    pub id: u32,
    pub what: i32,
    pub value: f32,
    pub text: [c_char; 96],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoPeopleView {
    pub x: f64,
    pub y: f64,
    pub z: f64,
    pub dx: f64,
    pub dy: f64,
    pub dz: f64,
    pub fov_deg: f32,
    pub aspect: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct OoPeopleStats {
    pub people: i32,
    pub waiting: i32,
    pub riding_mine: i32,
    pub riding_ai: i32,
    pub skins: i32,
    /// got on and off since the start, my bus and the traffic's
    pub on_mine: i32,
    pub off_mine: i32,
    pub on_ai: i32,
    pub off_ai: i32,
    pub stops: i32,
    pub places: i32,
    pub looks: i32,
    /// on the pavements
    pub strolling: i32,
    /// of those in my bus, how many go to the door: they want to get off at the next stop
    pub alighting_mine: i32,
    /// the last step and the longest of the last ten seconds (ms)
    pub step_ms: f32,
    pub worst_ms: f32,
}

/// What the simulation asks of the map.
struct EdWorld {
    root: PathBuf,
    map_dir: PathBuf,
    ground: Option<Ground>,
    lists: Lists,
    collision: Arc<CollisionWorld>,
    parked: Arc<Vec<Obb>>,
    generation: u64,
}

#[derive(Default)]
struct Lists {
    stops: Vec<(i64, DVec3, f64, String)>,
    /// enter max, enter min, exit weight, side, length
    info: HashMap<i64, [f32; 5]>,
    waiting: Vec<(i64, DVec3, f64, f32)>,
    /// those of them under a roof, and the way one looks out there
    roofs: Arc<Vec<(DVec3, f64)>>,
    objects: ObjectPlaces,
}

impl EdWorld {
    fn info(&self, id: i64, k: usize, none: f32) -> f32 {
        self.lists.info.get(&id).map_or(none, |i| i[k])
    }
}

impl World for EdWorld {
    fn root(&self) -> &Path {
        &self.root
    }
    fn map_dir(&self) -> &Path {
        &self.map_dir
    }
    fn walk_height(&self, x: f64, y: f64) -> Option<f64> {
        self.ground.as_ref()?(x, y).filter(|z| z.is_finite() && *z > -1.0e5)
    }
    /// (the editor answers with the road's or the pavement's top. A roof over a stop, where no lane says how high
    /// the street is, is not what they stand on: then they stay at their own height)
    fn walk_height_near(&self, x: f64, y: f64, near: f64) -> Option<f64> {
        let z = self.walk_height(x, y)?;
        if z > near + 0.5 || z < near - 3.0 {
            return Some(near);
        }
        // The editor knows one height for each half a metre, openOMSI the face under the feet. Between two meshes that do
        // not quite meet the middle of a square falls through to the ground below, a pit nobody sees: with the ground going
        // on at their height on both sides of it there is none
        const SQUARE: f64 = 0.5;
        if z < near - 0.25 {
            let at = |dx: f64, dy: f64| self.walk_height(x + dx * SQUARE, y + dy * SQUARE).filter(|h| (h - near).abs() < 0.25);
            for (dx, dy) in [(1.0, 0.0), (0.0, 1.0), (1.0, 1.0), (1.0, -1.0)] {
                if let (Some(a), Some(b)) = (at(dx, dy), at(-dx, -dy)) {
                    return Some((a + b) * 0.5);
                }
            }
            return Some(z);
        }
        // (up a slope evenly, not in steps of a square; a kerb stays one)
        let (gx, gy) = (x / SQUARE - 0.5, y / SQUARE - 0.5);
        let (ix, iy) = (gx.floor(), gy.floor());
        let h = [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (1.0, 1.0)].map(|(a, b)| self.walk_height((ix + a + 0.5) * SQUARE, (iy + b + 0.5) * SQUARE));
        if let [Some(a), Some(b), Some(c), Some(d)] = h {
            if a.max(b).max(c).max(d) - a.min(b).min(c).min(d) < 0.11 {
                let (fx, fy) = (gx - ix, gy - iy);
                return Some((a + (b - a) * fx) * (1.0 - fy) + (c + (d - c) * fx) * fy);
            }
        }
        Some(z)
    }
    fn has_ground(&self, x: f64, y: f64) -> bool {
        // (not read yet is no hole: only the editor's "nothing there" is)
        self.ground.as_ref().is_some_and(|g| g(x, y).is_none_or(|z| z > -1.0e5))
    }
    fn stop_exit_weight(&self, id: i64) -> f32 {
        self.info(id, 2, 0.5)
    }
    fn stop_enter(&self, id: i64) -> (f32, f32) {
        (self.info(id, 0, 1.0), self.info(id, 1, 0.0))
    }
    fn stop_side(&self, id: i64) -> f32 {
        self.info(id, 3, 0.0)
    }
    fn stop_length(&self, id: i64) -> f32 {
        self.info(id, 4, 30.0)
    }
    fn bus_stops(&self) -> &[(i64, DVec3, f64, String)] {
        &self.lists.stops
    }
    fn waiting_places(&self) -> &[(i64, DVec3, f64, f32)] {
        &self.lists.waiting
    }
    fn object_positions(&self) -> &ObjectPlaces {
        &self.lists.objects
    }
    fn collision(&self) -> &Arc<CollisionWorld> {
        &self.collision
    }
    fn parked_boxes(&self) -> &Arc<Vec<Obb>> {
        &self.parked
    }
    fn tiles_generation(&self) -> u64 {
        self.generation
    }
}

/// A trip of the day at one of its stops: when it is due there and which stops it goes on to.
struct Call {
    due: f64,
    trip: usize,
    from: usize,
}

/// The timetable as the people need it (openOMSI `ScheduleSim`'s, without its vehicles).
struct Timetable {
    names: hashbrown::HashMap<i64, String>,
    trips: Vec<TripPlan>,
    /// every trip's file name in lower case -> its index
    by_name: HashMap<String, usize>,
    /// per stop object, by time of day
    calls: HashMap<i64, Vec<Call>>,
    targets: Targets,
    objects: TargetObjects,
}

const DAY: f64 = 86_400.0;

impl Timetable {
    /// None: the map has no trips (then anybody takes the first bus).
    fn load(map_dir: &Path) -> Option<Timetable> {
        let data = omsi_timetable::TimetableData::load(map_dir);
        if data.trips.is_empty() {
            return None;
        }
        let mut names = hashbrown::HashMap::new();
        for b in &data.bus_stops {
            names.entry(b.object_id).or_insert_with(|| b.name.trim().to_string());
        }
        let name_of = |id: i64| names.get(&id).cloned().unwrap_or_else(|| id.to_string());
        let mut links: HashMap<(i64, i64), f64> = HashMap::new();
        for l in &data.stn_links {
            links.entry((l.from_id, l.to_id)).or_insert(l.length);
        }
        let length = |a: i64, b: i64| links.get(&(a, b)).copied();
        let stations: Vec<Vec<i64>> = data.trips.iter().map(trip_stations).collect();
        let targets = station_targets(data.trips.iter().zip(&stations).map(|(t, s)| (s.clone(), t.terminus.trim().to_string())), name_of);
        let mut objects = TargetObjects::new();
        for s in &stations {
            for (k, from) in s.iter().enumerate() {
                let to = objects.entry(*from).or_default();
                for id in &s[k + 1..] {
                    let ids: &mut Vec<i64> = to.entry(name_of(*id)).or_default();
                    if !ids.contains(id) {
                        ids.push(*id);
                    }
                }
            }
        }
        let by_name: HashMap<String, usize> = data.trips.iter().enumerate().map(|(i, t)| (t.name.trim().to_ascii_lowercase(), i)).collect();
        // (every tour runs, whatever its days: the editor's timetable buses do not ask either)
        let mut times: HashMap<(usize, usize), TripTimes> = HashMap::new();
        let mut calls: HashMap<i64, Vec<Call>> = HashMap::new();
        for t in data.lines.iter().flat_map(|l| &l.tours).flat_map(|t| &t.trips) {
            let Some(&trip) = by_name.get(&t.trip.trim().to_ascii_lowercase()) else { continue };
            let profiles = &data.trips[trip].profiles;
            let profile = usize::try_from(t.profile).unwrap_or(0).min(profiles.len().saturating_sub(1));
            let tt = times.entry((trip, profile)).or_insert_with(|| TripTimes::new(&stations[trip], profiles.get(profile), &length));
            for (from, id) in stations[trip].iter().enumerate() {
                if tt.stops.get(from).copied().unwrap_or(true) {
                    let due = (t.departure as f64 * 60.0 + tt.stations.get(from).map_or(0.0, |s| s.0)).rem_euclid(DAY);
                    calls.entry(*id).or_default().push(Call { due, trip, from });
                }
            }
        }
        for c in calls.values_mut() {
            c.sort_by(|a, b| a.due.total_cmp(&b.due));
        }
        let trips = data
            .trips
            .iter()
            .zip(&stations)
            .map(|(t, s)| {
                let skipped = |k: usize| t.profiles.first().is_some_and(|p| p.other_stopping.iter().any(|o| o.0 == k as i32 && o.1 == 2));
                TripPlan {
                    name: t.name.clone(),
                    line: t.line.clone(),
                    terminus: t.terminus.clone(),
                    departure: 0.0,
                    stops: s.iter().enumerate().map(|(k, id)| StopPlan { object_id: *id, name: name_of(*id), stops: !skipped(k) }).collect(),
                }
            })
            .collect();
        Some(Timetable { trips, by_name, calls, targets, objects, names })
    }

    /// The destinations of the trips due at the stops from a quarter of an hour ago to a quarter ahead (openOMSI
    /// `due_destinations`), of `near` alone; and those of `duty` (the player's trip and its next stop) whatever the hour.
    fn due(&self, tod: f64, near: impl Iterator<Item = i64>, duty: Option<(usize, usize)>) -> hashbrown::HashMap<i64, hashbrown::HashSet<String>> {
        const AROUND: f64 = 15.0 * 60.0;
        let mut out: hashbrown::HashMap<i64, hashbrown::HashSet<String>> = hashbrown::HashMap::new();
        // (one trip goes in many tours: once is enough)
        let mut done: HashSet<(usize, usize)> = HashSet::new();
        let mut add = |trip: usize, from: usize| {
            if !done.insert((trip, from)) {
                return;
            }
            let stops = &self.trips[trip].stops;
            let set = out.entry(stops[from].object_id).or_default();
            for s in stops[from + 1..].iter().filter(|s| s.stops && s.name != stops[from].name) {
                if !set.contains(&s.name) {
                    set.insert(s.name.clone());
                }
            }
        };
        for id in near {
            for c in self.calls.get(&id).into_iter().flatten() {
                let off = (c.due - tod + DAY * 0.5).rem_euclid(DAY) - DAY * 0.5;
                if off.abs() <= AROUND {
                    add(c.trip, c.from);
                }
            }
        }
        if let Some((trip, next)) = duty {
            for from in next..self.trips[trip].stops.len() {
                if self.trips[trip].stops[from].stops {
                    add(trip, from);
                }
            }
        }
        out
    }
}

/// A figure in one of its clothes, as the editor draws it.
struct Look {
    ty: Arc<HumanType>,
    /// (first index, count, texture, alpha): every mesh's materials, the meshes one after the other
    ranges: Vec<(u32, u32, PathBuf, i32)>,
    indices: Vec<u32>,
    vertices: usize,
    /// a uniform's cap, on the head as it stands (position, normal): the last of the vertices
    cap: Vec<(Vec3, Vec3)>,
}

/// The poses: standing, a walk's `WALK` moments, reaching for the desk, and sitting on seats of 0, 0.1 ... m.
const WALK: usize = 24;
const POSE_REACH: i32 = 1 + WALK as i32;
const POSE_SIT: i32 = 30;
/// ... and a run's `WALK` moments (above every sitting one).
const POSE_RUN: i32 = 40;
/// Standing without a head: the player, whose eyes the camera is in (`body`).
const POSE_BARE: i32 = 200;
/// From this speed on (m/s) somebody runs.
const RUNS: f64 = 2.2;
/// How long a thank-you is held up (s).
const THANKS: f64 = 2.4;

fn sits(pose: i32) -> bool {
    (POSE_SIT..POSE_RUN).contains(&pose)
}
const SITS: i32 = 9;

type Bones = [Affine3A; SLOTS];

fn walk_pose(phase: f32, moments: usize) -> i32 {
    let q = ((phase.rem_euclid(2.0) / 2.0 * moments as f32).round() as usize % moments) * (WALK / moments);
    1 + q as i32
}

/// What a pedestrian tells a driver with an arm: "go on, go on" from the kerb, "thanks" on the way over.
fn gesture(s: &PeopleSim, q: &omsi_sim::people::Person, bones: &mut Bones) {
    // (test: FEDITOR_GESTURE=go|thanks, everybody who stands does it, over and over)
    static TEST: std::sync::OnceLock<Option<String>> = std::sync::OnceLock::new();
    let test = TEST.get_or_init(|| std::env::var("FEDITOR_GESTURE").ok()).as_deref();
    let (mut go, mut thanks) = (None, s.thanks.get(&q.id).map(|t| s.time - t).filter(|t| *t < THANKS));
    match (&q.state, test) {
        (_, Some(what)) if q.vel.length() < 0.3 => {
            static SAID: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
            if let (900, Some(f)) = (SAID.fetch_add(1, std::sync::atomic::Ordering::Relaxed) % 3000, std::env::var_os("FEDITOR_TEST_BOARD")) {
                let (at, h) = (q.position, q.heading as f64);
                let _ = std::fs::write(f, format!("{} {} {} {} {}", at.x, at.y, at.z + 0.3, h.sin(), h.cos()));
            }
            let t = (s.time + q.id as f64 * 0.31) % THANKS;
            if what == "go" { go = Some(1.0 + t) } else { thanks = Some(t) }
        }
        (State::Strolling(w), _) if q.why == omsi_sim::people::walk::WAVES_ON && w.held > 0.0 && q.vel.length() < 0.3 => go = Some(w.held as f64),
        (State::Strolling(_), _) => {}
        _ => return,
    }
    let rig = &q.ty.rig;
    let ease = |v: f32| v.clamp(0.0, 1.0) * v.clamp(0.0, 1.0) * (3.0 - 2.0 * v.clamp(0.0, 1.0));
    if let Some(held) = go {
        // "go on, go on": a swimmer's stroke through the air - the hand from the chest out ahead, swept wide to the side,
        // and back to the chest; the head goes along with it
        let p = (held as f32 / 1.25).fract();
        let on = ease(held as f32 * 3.5);
        let (upper, fore) = if p < 0.3 {
            let k = ease(p / 0.3);
            (Vec3::new(0.30, 0.75, -0.62).lerp(Vec3::new(0.05, 1.0, -0.10), k), Vec3::new(-0.85, 0.50, 0.15).lerp(Vec3::new(-0.10, 1.0, 0.05), k))
        } else if p < 0.7 {
            let a = -0.10 + 1.45 * ease((p - 0.3) / 0.4);
            // (the hand comes behind the elbow, as through water)
            let b = a - 0.45 * (1.0 - ((p - 0.5) / 0.2).abs()).max(0.0);
            (Vec3::new(a.sin(), a.cos(), -0.10), Vec3::new(b.sin(), b.cos(), 0.05))
        } else {
            let k = ease((p - 0.7) / 0.3);
            (Vec3::new(0.97, 0.22, -0.10).lerp(Vec3::new(0.30, 0.75, -0.62), k), Vec3::new(0.97, 0.22, 0.05).lerp(Vec3::new(-0.85, 0.50, 0.15), k))
        };
        super::folk::arm(rig, bones, 1, Vec3::new(0.25, 0.1, -1.0).lerp(upper, on), 1.0);
        super::folk::forearm(rig, bones, 1, Vec3::new(0.1, 0.2, -1.0).lerp(fore, on));
        super::folk::nod(rig, bones, 0.0, (0.35 * (p * std::f32::consts::TAU).sin().max(0.0)) * on);
    } else if let Some(t) = thanks {
        // "thanks": the open palm up beside the head, and two nods
        let t = t as f32;
        let up = ease(t * 3.5).min(ease((THANKS as f32 - t) * 3.0));
        let hand = super::folk::Raised { upper: Vec3::new(0.55, 0.65, -0.35), fore: Vec3::new(0.12, 0.30, 1.0), fingers: Vec3::new(0.05, 0.05, 1.0), palm: Vec3::Y };
        super::folk::raise(rig, bones, 1, &hand, up);
        super::folk::nod(rig, bones, 0.38 * (t * 6.6).sin().max(0.0) * up, 0.30 * up);
    }
}

fn pose_bones(ty: &HumanType, pose: i32) -> Bones {
    let at = |from: i32| (pose - from) as f32 * 2.0 / WALK as f32;
    if let Some(b) = match pose {
        0 => clips::shared(&ty.rig, clips::Act::Stand, 0.0, 0.0),
        p if (1..=WALK as i32).contains(&p) => clips::shared(&ty.rig, clips::Act::Walk, at(1), 1.2),
        p if (POSE_RUN..POSE_RUN + WALK as i32).contains(&p) => clips::shared(&ty.rig, clips::Act::Run, at(POSE_RUN), 3.3),
        _ => None,
    } {
        return b;
    }
    let mut a = OmsiAnim::default();
    let mut inp = AnimInput { room_height: 50.0, dt_ms: 16.0, ..Default::default() };
    if (1..=WALK as i32).contains(&pose) {
        a.phase = (pose - 1) as f32 * 2.0 / WALK as f32;
        (inp.kind, inp.speed) = (1, 1.2);
    } else if pose == POSE_REACH {
        inp.reach = Some(omsi_sim::human_omsi::d3d(Vec3::new(0.25, 0.45, 1.1)));
    } else if pose >= POSE_RUN {
        a.phase = (pose - POSE_RUN) as f32 * 2.0 / WALK as f32;
        (inp.kind, inp.speed) = (1, 3.3);
    } else if pose >= POSE_SIT {
        (inp.kind, inp.seat_height) = (2, (pose - POSE_SIT) as f32 * 0.1);
    }
    a.advance(&ty.omsi, &inp);
    omsi_sim::human::slots_from_omsi(&a.bones(&ty.omsi))
}

/// Every mesh of `ty` as `bones` hold it, 6 floats a vertex (position, normal). `sitting`: the back clear of the
/// seat's (openOMSI `seat_back_shift`).
fn skinned(ty: &HumanType, bones: &Bones, sitting: bool, out: &mut Vec<f32>) {
    let (mut pos, mut nrm) = (Vec::new(), Vec::new());
    let (lo, hi) = (ty.rig.hip[1].z - 0.05, ty.rig.hip[1].z + 0.70);
    let mut shift = 0.0;
    out.clear();
    for (k, m) in ty.meshes.iter().enumerate() {
        omsi_sim::human::skin(m, bones, &mut pos, &mut nrm);
        if sitting && k == 0 {
            let rear = pos.iter().filter(|v| v.z > lo && v.z < hi).map(|v| v.y).fold(f32::MAX, f32::min);
            shift = if rear == f32::MAX { 0.0 } else { (-0.18 - rear).clamp(0.0, 0.12) };
        }
        for (p, n) in pos.iter().zip(&nrm) {
            out.extend_from_slice(&[p.x, p.y + shift, p.z, n.x, n.y, n.z]);
        }
    }
}

/// The looks of figure `ty`. None: it would show white - a texture of it is nowhere, or it has none at all.
fn looks_of(ty: &Arc<HumanType>, root: &Path) -> Option<Vec<Look>> {
    let folders = ty.texture_dirs(root);
    let mut out = Vec::new();
    for variant in 0..=ty.variants.len() {
        let mut look = Look { ty: ty.clone(), ranges: Vec::new(), indices: Vec::new(), vertices: 0, cap: Vec::new() };
        for m in &ty.meshes {
            // (a mesh without a material is a bone or a helper: OMSI draws none of it, and it has no ranges)
            for &(first, count, slot) in &m.data.ranges {
                let texture = m.materials.get(slot as usize)?.texture.as_str();
                let (name, own) = ty.variant_texture(texture, variant);
                let dirs: Vec<&Path> = own.into_iter().chain(folders.iter().map(|p| p.as_path())).collect();
                let file = omsi_texture::find_texture(name, &dirs).or_else(|| omsi_texture::find_texture(texture, &dirs))?;
                let at = look.indices.len() as u32;
                look.indices.extend(m.data.indices[first as usize..(first + count) as usize].iter().map(|i| i + look.vertices as u32));
                look.ranges.push((at, count, file, m.alpha.get(slot as usize).copied().unwrap_or(0)));
            }
            look.vertices += m.data.positions.len();
        }
        if look.ranges.is_empty() {
            return None;
        }
        out.push(look);
    }
    Some(out)
}

struct Drawn {
    id: u32,
    look: i32,
    pose: i32,
    skin: i32,
    place: Place,
    pos: DVec3,
    heading: f64,
    tilt: Mat4,
    interior: f32,
    /// beyond the pose: how they lean or are lifted (`folk`), and broad
    over: Mat4,
    broad: bool,
    /// a body on the ground: its turn, instead of the heading and all that
    lies: Option<Quat>,
    prop: i32,
    rolled: f32,
    /// from the eye (m)
    dist: f32,
}

#[derive(Default)]
struct Picture {
    /// the simulation's clock then
    time: f64,
    people: Vec<Drawn>,
    /// where each of them is in `people`
    index: HashMap<u32, usize>,
    /// the customer in the player's own car, and their hip there in its frame
    fare: Option<(u32, Vec3)>,
    /// the mates on the steps of the player's lorry: who, where in its frame, the way they look there (degrees)
    crew: Vec<(u32, Vec3, f64)>,
    buses: Arc<Vec<BusNow>>,
    skins: Vec<Arc<Vec<f32>>>,
}

impl Picture {
    fn find(&self, id: u32) -> Option<&Drawn> {
        self.index.get(&id).and_then(|k| self.people.get(*k))
    }
}

/// The skin somebody wears at a frame: `f` of the way from one step's to the next one's.
#[derive(Clone)]
struct Worn {
    from: Option<Arc<Vec<f32>>>,
    to: Arc<Vec<f32>>,
    f: f32,
}

impl Worn {
    fn same(&self, o: &Worn) -> bool {
        let from = match (&self.from, &o.from) {
            (Some(a), Some(b)) => Arc::ptr_eq(a, b),
            (None, None) => true,
            _ => false,
        };
        from && Arc::ptr_eq(&self.to, &o.to) && self.f == o.f
    }
}

/// What the editor's thread shows.
#[derive(Default)]
struct Screen {
    clock: smooth::PlayClock,
    /// the skins of the last picture handed over, and who wore which
    skins: Vec<Worn>,
    given: HashMap<u32, Worn>,
}

/// A person's skin of the last pictures.
struct Kept {
    bones: Bones,
    skin: Arc<Vec<f32>>,
    look: i32,
    turn: u32,
}

struct Sim {
    sim: PeopleSim,
    world: EdWorld,
    timetable: Option<Timetable>,
    density_of: Option<omsi_map::GlobalCfg>,
    density: f32,
    /// the editor's own share (`oo_people_set_crowd`), and whether it goes by the place, the hour and the weather
    crowd: (f32, f32, i32),
    by_town: bool,
    near_max: usize,
    bus: Option<PlayerBusView>,
    /// the player's bus the cabin was read for (its address and file)
    bus_is: (usize, PathBuf),
    duty: Option<(usize, usize)>,
    populate_t: f32,
    /// the traffic whose pavements the pedestrians know (its address) and its `lanes_generation` then
    net_is: (usize, u64),
    turn: u32,
    kept: HashMap<u32, Kept>,
    clips: clips::Near,
    poses: HashMap<u32, i32>,
    /// the ticket has been taken: `GivenTicket` goes back
    took: bool,
    /// (test) the bus filled with riders, `folk::riders_asked`
    filled: usize,
    triggers: Vec<String>,
    aboard: HashMap<u32, BusId>,
    /// who gets in and out of the cars at the kerb
    riders: super::car_people::Riders,
    /// the drivers with a flat tyre, and who sits in our own cars near by
    breakdowns: super::breakdown::Breakdowns,
    seated: Vec<super::car_seats::Sitter>,
    /// the customer of the player who works with a car (`fares`)
    fares: super::fares::Fares,
    /// the mates of a refuse lorry (`crew`)
    crew: super::crew::Crew,
    /// those with a wheelchair and the like, the falls, the questions to the driver
    folk: super::folk::Folk,
    names: Vec<String>,
    stats: OoPeopleStats,
    worst: (f32, f64),
}

pub struct OoPeople {
    looks: Vec<Look>,
    look_of: HashMap<(usize, usize), i32>,
    /// the figures' looks in uniform
    police_of: HashMap<usize, i32>,
    /// the few of the grown-ups' looks that sit in the cars
    drivers: Vec<super::car_seats::Figure>,
    step: Mutex<Sim>,
    /// lists of the map read on a thread, for the next step
    incoming: Arc<Mutex<Option<Lists>>>,
    cabins: Arc<Mutex<HashMap<String, Arc<Vec<(omsi_vehicle::cabin::PassPos, bool)>>>>>,
    /// one reader at a time, each after the one before
    reading: Arc<Mutex<()>>,
    asked: Arc<std::sync::atomic::AtomicU64>,
    /// what the editor asked of the customer since the last step, and where they are with it
    fare_asks: Mutex<Vec<super::fares::Ask>>,
    fare_at: std::sync::atomic::AtomicI32,
    /// the same of the lorry's mates: (state, who) of each
    crew_asks: Mutex<Vec<(usize, super::crew::Ask, bool)>>,
    crew_at: Mutex<[(i32, u32); super::crew::MOST]>,
    /// the driver's answers and the driver on foot, for the next step; what happened in the last ones
    answers: Mutex<Vec<(u32, i32)>>,
    me: Mutex<super::folk::Me>,
    events: Mutex<Vec<super::folk::Event>>,
    ready: Mutex<Arc<Picture>>,
    /// the pictures of the last steps, the newest last (the editor's thread alone)
    film: Mutex<std::collections::VecDeque<Arc<Picture>>>,
    screen: Mutex<Screen>,
    /// the player's own, and who of `looks` it is when nobody says (`body`; the editor's thread alone)
    body: Mutex<body::Body>,
    chosen: i32,
}

// (what the editor's thread and the traffic's share is behind the locks above; the types hold plain data and Arcs)
unsafe impl Send for OoPeople {}
unsafe impl Sync for OoPeople {}

fn with_p<T>(p: *mut OoPeople, fallback: T, f: impl FnOnce(&OoPeople) -> T) -> T {
    if p.is_null() {
        return fallback;
    }
    guard(fallback, || f(unsafe { &*p }))
}

/// Does the map drive on the left? Its `[LHT]`, or what the editor wrote down when it made the map: until 1.47 it made
/// maps of Britain without the `[LHT]`, and there people waited across the street and nobody got on.
pub(crate) fn map_drives_left(dir: &Path) -> bool {
    let text = |name: &str| -> String { std::fs::read(dir.join(name)).unwrap_or_default().iter().filter(|b| **b != 0).map(|b| *b as char).collect() };
    text("global.cfg").lines().any(|l| l.trim().eq_ignore_ascii_case("[lht]"))
        || text("feditor_recorrido.txt").lines().take(12).any(|l| {
            let mut w = l.split_whitespace();
            w.next() == Some("mano") && w.next() == Some("1")
        })
}

/// The people of the map in `map_dir`: its figures (`humans.txt`, else every installed one) and its timetable read.
/// Takes a while: call it on a worker. Null when there is nobody to show.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_create(map_dir: *const c_char, max_people: i32, near_max: i32, density: f32) -> *mut OoPeople {
    guard(std::ptr::null_mut(), || {
        let (Some(g), Some(dir)) = (global(), unsafe { cstr(map_dir) }) else { return std::ptr::null_mut() };
        let (root, dir) = (g.root.clone(), PathBuf::from(dir));
        let world = EdWorld {
            root: root.clone(),
            map_dir: dir.clone(),
            ground: None,
            lists: Lists::default(),
            collision: Arc::new(CollisionWorld::default()),
            parked: Arc::new(Vec::new()),
            generation: 1,
        };
        // (the side of the road they wait and get in at)
        let left = map_drives_left(&dir);
        omsi_sim::people::LEFT_HAND.store(left, std::sync::atomic::Ordering::Relaxed);
        let mut sim = PeopleSim::new(&root, max_people.max(1) as usize);
        sim.use_map_humans(&world);
        sim.nature = Some(|id| {
            let t = crate::traits::Traits::person(id);
            [t.patience, t.hurry, t.kindness, t.attention, t.boldness]
        });
        // the figures the editor can draw as they are
        let (mut looks, mut look_of, mut seen): (Vec<Look>, HashMap<(usize, usize), i32>, HashMap<usize, bool>) = Default::default();
        let mut left_out = Vec::new();
        let pool = sim.pool_types.min(sim.types.len());
        sim.types.truncate(pool);
        sim.types.retain(|ty| {
            let key = Arc::as_ptr(ty) as usize;
            *seen.entry(key).or_insert_with(|| match looks_of(ty, &root) {
                Some(l) => {
                    for (variant, look) in l.into_iter().enumerate() {
                        look_of.insert((key, variant), looks.len() as i32);
                        looks.push(look);
                    }
                    true
                }
                None => {
                    left_out.push(ty.def.path.file_name().unwrap_or_default().to_string_lossy().into_owned());
                    false
                }
            })
        });
        sim.pool_types = sim.types.len();
        if !left_out.is_empty() {
            say(1, &format!("people: {} figures left out, a texture of theirs is missing (they would show white): {}", left_out.len(), left_out.join(", ")));
        }
        if sim.types.is_empty() {
            say(1, "people: no figure to show: nobody at the stops");
            return std::ptr::null_mut();
        }
        let timetable = Timetable::load(&dir);
        if let Some(t) = &timetable {
            sim.stop_targets = Some(t.targets.clone());
            sim.stop_target_objects = Some(t.objects.clone());
            sim.stop_names = Some(t.names.clone());
        }
        sim.voices = 2; // (nobody plays them here yet)
        say(
            0,
            &format!(
                "people: {} figures in {} looks, {} trips call at {} stops",
                seen.values().filter(|v| **v).count(),
                looks.len(),
                timetable.as_ref().map_or(0, |t| t.trips.len()),
                timetable.as_ref().map_or(0, |t| t.calls.len())
            ),
        );
        let names = timetable.as_ref().map_or_else(Vec::new, |t| {
            let mut v: Vec<String> = t.names.values().filter(|n| !n.trim().is_empty()).cloned().collect();
            v.sort();
            v.dedup();
            v
        });
        // (some of the grown-ups in uniform too: a few figures are enough)
        let mut police_of: HashMap<usize, i32> = HashMap::new();
        for ty in &sim.types {
            let key = Arc::as_ptr(ty) as usize;
            if police_of.len() < 6 && !police_of.contains_key(&key) && ty.def.age.is_none_or(|a| (20..56).contains(&a)) {
                if let Some(l) = look_of.get(&(key, 0)).and_then(|k| uniform::of(&looks[*k as usize])) {
                    police_of.insert(key, looks.len() as i32);
                    looks.push(l);
                }
            }
        }
        let drivers = super::car_seats::few(
            sim.types
                .iter()
                .filter(|ty| ty.def.age.is_none_or(|a| (18..76).contains(&a)) && ty.def.height > 1.3 && ty.def.seat_height > 0.4)
                .flat_map(|ty| {
                    let key = Arc::as_ptr(ty) as usize;
                    let look_of = &look_of;
                    (0..=ty.variants.len()).filter_map(move |v| Some(super::car_seats::Figure { worn: (key, v), look: *look_of.get(&(key, v))?, tall: ty.def.height, seat: ty.def.seat_height }))
                })
                .collect(),
        );
        let chosen = drivers.get(body::any_of(&dir.to_string_lossy(), drivers.len())).map_or(0, |f| f.look);
        let mut folk = super::folk::Folk::new(0.08, true);
        folk.city.uniforms = police_of.keys().copied().collect();
        let stats = OoPeopleStats { looks: looks.len() as i32, ..Default::default() };
        Box::into_raw(Box::new(OoPeople {
            looks,
            look_of,
            police_of,
            drivers,
            step: Mutex::new(Sim {
                sim,
                world,
                timetable,
                density_of: omsi_map::GlobalCfg::load(&dir.join("global.cfg")).ok(),
                density: density.clamp(0.0, 5.0),
                crowd: (0.0, 0.0, 0),
                by_town: false,
                near_max: near_max.clamp(0, 200) as usize,
                bus: None,
                bus_is: Default::default(),
                duty: None,
                populate_t: 0.0,
                net_is: (0, 0),
                turn: 0,
                kept: HashMap::new(),
                clips: clips::Near::default(),
                poses: HashMap::new(),
                took: false,
                filled: 0,
                triggers: Vec::new(),
                aboard: HashMap::new(),
                riders: Default::default(),
                breakdowns: Default::default(),
                seated: Vec::new(),
                fares: Default::default(),
                crew: Default::default(),
                folk,
                names,
                stats,
                worst: (0.0, 0.0),
            }),
            incoming: Default::default(),
            cabins: Default::default(),
            reading: Default::default(),
            asked: Default::default(),
            fare_asks: Default::default(),
            fare_at: Default::default(),
            crew_asks: Default::default(),
            crew_at: Default::default(),
            answers: Default::default(),
            me: Default::default(),
            events: Default::default(),
            ready: Default::default(),
            film: Default::default(),
            screen: Default::default(),
            body: Default::default(),
            chosen,
        }))
    })
}

/// Not while a step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_destroy(p: *mut OoPeople) {
    if !p.is_null() {
        guard((), || drop(unsafe { Box::from_raw(p) }));
    }
}

/// How many at the most, how many of them with a skin of their own, and how many of those the map asks for (1 = all).
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_limits(p: *mut OoPeople, max_people: i32, near_max: i32, density: f32) {
    with_p(p, (), |p| {
        let s = &mut *lock(&p.step);
        s.sim.max_people = max_people.max(1) as usize;
        s.near_max = near_max.clamp(0, 200) as usize;
        s.density = density.clamp(0.0, 5.0);
    })
}

/// The editor's own share of people: `stops` (0..1) of the stops have some whatever the timetable says, about `each` of
/// them, and `walking` stroll the pavements near the player.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_crowd(p: *mut OoPeople, stops: f32, each: f32, walking: i32) {
    with_p(p, (), |p| {
        let s = &mut *lock(&p.step);
        let sound = |v: f32, most: f32| if v.is_finite() { v.clamp(0.0, most) } else { 0.0 };
        s.crowd = (sound(stops, 1.0), sound(each, 40.0), walking.clamp(0, 400));
        crowd(s, None, DVec3::ZERO);
    })
}

/// While no step runs: how hard it rains (0..1; `snow` 1: it snows), how many police walk the pavements, and whether the
/// share of `oo_people_set_crowd` is that of an ordinary street at noon, more or fewer by the place, the hour and the rain.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_city(p: *mut OoPeople, rain: f32, snow: i32, police: i32, by_town: i32) {
    with_p(p, (), |p| {
        let s = &mut *lock(&p.step);
        s.folk.city.weather(rain, snow != 0);
        s.folk.city.police = police.clamp(0, 40) as usize;
        s.by_town = by_town != 0;
    })
}

/// Which share (0..1) of those who stroll is out with a dog; 0: no dogs. While no step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_dogs(p: *mut OoPeople, share: f32) {
    with_p(p, (), |p| lock(&p.step).folk.dog_share = if share.is_finite() { share.clamp(0.0, 1.0) } else { 0.0 })
}

/// Whose right arm is out just now (oo_wild_arms). While no step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_arms(p: *mut OoPeople, ids: *const u64, n: usize) {
    with_p(p, (), |p| {
        let mut s = lock(&p.step);
        s.folk.arms.clear();
        if !ids.is_null() {
            s.folk.arms.extend(unsafe { std::slice::from_raw_parts(ids, n) }.iter().map(|id| *id as u32));
        }
    })
}

/// Never more than `most` wait at one stop (0: no limit).
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_stop_most(p: *mut OoPeople, most: i32) {
    with_p(p, (), |p| lock(&p.step).sim.crowd_most = most.max(0) as usize)
}

/// The crowd openOMSI is to keep round `centre`.
fn crowd(s: &mut Sim, t: Option<&OoTraffic>, centre: DVec3) {
    use super::folk::city::{by_hour, by_place, by_weather};
    let (stops, each, walking) = s.crowd;
    let (mut share, mut people, mut out) = (stops, each, walking as f32);
    if s.by_town && t.is_some() {
        // (the buses of the whole day: the place is as busy at any hour, the hours come on top)
        let buses = s.timetable.as_ref().map_or(8.0, |t| {
            let near = s.world.lists.stops.iter().filter(|q| (q.1 - centre).truncate().length_squared() < 300.0 * 300.0);
            near.map(|q| t.calls.get(&q.0).map_or(0, |c| c.len())).sum::<usize>() as f32 / 18.0
        });
        let hour = by_hour(s.sim.time_of_day / 3600.0);
        let k = by_place(buses) * hour * by_weather(s.folk.city.rain, s.folk.city.snow);
        // (at a stop they wait for a bus in the rain too)
        (share, people) = (stops * (hour * 2.0).min(1.0), (each * by_place(buses) * hour).min(40.0));
        // (never closer than one to 6 m of pavement: a short one does not fill up for the whole neighbourhood)
        let room: f32 = t.map_or(0.0, |t| {
            let near = |l: &&omsi_sim::traffic::Lane| l.kind == LaneKind::Sidewalk && l.points.first().is_some_and(|p| (*p - centre).truncate().length_squared() < 180.0 * 180.0);
            t.sim.net.lanes.iter().filter(near).map(|l| l.length()).sum()
        });
        out = (out * k).min(400.0).min(room / 6.0);
    }
    (s.sim.crowd_share, s.sim.crowd_people) = (share, people);
    let out = (out.round() as usize).saturating_sub(s.folk.city.standing());
    s.sim.pedestrians = out;
    s.sim.crowd_walking = Some(out);
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_ground(p: *mut OoPeople, f: Option<crate::OoGroundFn>, user: *mut c_void) {
    with_p(p, (), |p| {
        lock(&p.step).world.ground = f.map(|f| {
            let cb = crate::GroundCb { f, user };
            Arc::new(move |x: f64, y: f64| {
                let cb = cb;
                let mut z = 0.0f64;
                if (cb.f)(cb.user, x, y, &mut z) != 0 { Some(z) } else { None }
            }) as Ground
        });
    })
}

/// The stops around and the objects near them, as they are now. The `.sco` files are read on a thread; the people
/// know the new lists with the step after that.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_map(p: *mut OoPeople, stops: *const OoPeopleStop, n_stops: usize, objects: *const OoPeopleObject, n_objects: usize) {
    use std::sync::atomic::Ordering;
    with_p(p, (), |p| {
        let slice = |n: usize, null: bool| if null { 0 } else { n };
        let (n_stops, n_objects) = (slice(n_stops, stops.is_null()), slice(n_objects, objects.is_null()));
        let mut lists = Lists::default();
        for i in 0..n_stops {
            let s = unsafe { &*stops.add(i) };
            lists.stops.push((s.id, DVec3::new(s.x, s.y, s.z), s.heading, unsafe { cstr(s.name) }.unwrap_or("").to_string()));
            lists.info.insert(s.id, [s.enter_max, s.enter_min, s.exit_weight, s.side, s.length]);
        }
        let objects: Vec<(i64, DVec3, f64, String)> = (0..n_objects)
            .map(|i| {
                let o = unsafe { &*objects.add(i) };
                (o.id, DVec3::new(o.x, o.y, o.z), o.heading, unsafe { cstr(o.sco) }.unwrap_or("").to_string())
            })
            .collect();
        let (incoming, cabins, reading, asked) = (p.incoming.clone(), p.cabins.clone(), p.reading.clone(), p.asked.clone());
        let turn = asked.fetch_add(1, Ordering::SeqCst) + 1;
        let job = move || {
            guard((), || {
                let _one = lock(&reading);
                let (mut places, mut roofs) = (Vec::new(), Vec::new());
                for (id, pos, heading, sco) in objects {
                    if asked.load(Ordering::SeqCst) != turn {
                        return; // (newer lists wait)
                    }
                    let known = lock(&cabins).get(&sco).cloned();
                    let cabin = known.unwrap_or_else(|| {
                        let c = Arc::new(waiting_cabin(Path::new(&sco)));
                        lock(&cabins).insert(sco.clone(), c.clone());
                        c
                    });
                    if cabin.is_empty() {
                        continue;
                    }
                    places.push((id, (pos, [heading, 0.0, 0.0])));
                    let turned = Mat4::from_rotation_z((-heading).to_radians() as f32);
                    for (pp, roofed) in cabin.iter() {
                        let at = pos + turned.transform_vector3(Vec3::from(pp.pos)).as_dvec3();
                        lists.waiting.push((id, at, heading + pp.rot as f64, pp.height));
                        if *roofed && pp.height == 0.0 {
                            roofs.push((at, heading + pp.rot as f64));
                        }
                    }
                }
                lists.objects.place((0, 0), places);
                lists.roofs = Arc::new(roofs);
                *lock(&incoming) = Some(lists);
            })
        };
        if std::thread::Builder::new().name("people reader".into()).spawn(job).is_err() {
            say(1, "people: no thread to read the stops' surroundings");
        }
    })
}

/// The places to wait at of an object, and whether there is a roof over each.
fn waiting_cabin(sco: &Path) -> Vec<(omsi_vehicle::cabin::PassPos, bool)> {
    let Ok(o) = omsi_scenery::sco::SceneryObject::load(sco) else { return Vec::new() };
    let Some(rel) = o.passenger_cabin else { return Vec::new() };
    let file = omsi_cfg::resolve_path(sco.parent().unwrap_or(Path::new("")), &rel);
    let places = omsi_vehicle::PassengerCabin::load(&file).map(|c| c.pass_positions).unwrap_or_default();
    if places.is_empty() {
        return Vec::new();
    }
    let dir = sco.parent().unwrap_or(Path::new(""));
    let folder = o.model_file.as_ref().and_then(|m| omsi_cfg::resolve_path(dir, m).parent().map(Path::to_path_buf));
    let mut roof = Vec::new();
    if !o.model.lods.is_empty() {
        for m in o.model.lod_meshes(0) {
            let at = [folder.clone(), Some(dir.join("model")), Some(dir.to_path_buf())].into_iter().flatten().map(|d| omsi_cfg::resolve_path(&d, &m.file));
            if let Some(m) = at.into_iter().find_map(|f| omsi_o3d::load_mesh(&f).ok()) {
                let m = omsi_geometry::mesh_from_o3d(&m);
                roof.extend(m.indices.chunks_exact(3).map(|t| [t[0], t[1], t[2]].map(|i| m.positions[i as usize])).filter(|t| t.iter().any(|v| v.z > 1.9)));
            }
        }
    }
    places.into_iter().map(|p| { let over = roofed(&roof, Vec3::from(p.pos)); (p, over) }).collect()
}

/// Is one of the triangles over the head of somebody who stands at `at`?
fn roofed(all: &[[Vec3; 3]], at: Vec3) -> bool {
    all.iter().any(|t| {
        let side = |a: Vec3, b: Vec3| (b.x - a.x) * (at.y - a.y) - (b.y - a.y) * (at.x - a.x);
        let (u, v, w) = (side(t[0], t[1]), side(t[1], t[2]), side(t[2], t[0]));
        let sum = u + v + w;
        if sum.abs() < 1e-5 || !(u >= 0.0 && v >= 0.0 && w >= 0.0 || u <= 0.0 && v <= 0.0 && w <= 0.0) {
            return false;
        }
        let z = (t[2].z * u + t[0].z * v + t[1].z * w) / sum;
        (1.9..6.0).contains(&(z - at.z))
    })
}

/// Before a step, while none runs: the player's bus as it is now (null: none) - what the people want of its doors
/// is written into its scripts, its place, doors and signs read. `trip`: the file name of the trip it drives (null
/// or unknown: whoever its destination sign takes gets on), `next` its next stop, `done` past the last, `delay` s.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_before(p: *mut OoPeople, bus: *mut OoBus, trip: *const c_char, next: i32, done: i32, delay: f32) {
    with_p(p, (), |p| {
        // (what the step before left is shown from now on: with the traffic's picture of the same step)
        {
            let left = lock(&p.ready).clone();
            let mut film = lock(&p.film);
            if film.back().is_none_or(|q| !Arc::ptr_eq(q, &left)) {
                if film.back().is_some_and(|q| left.time < q.time) {
                    film.clear();
                }
                film.push_back(left);
                // (as far back as the moment shown: with slow steps it lies well behind the newest)
                let at = lock(&p.screen).clock.now();
                while smooth::done_with(film.len(), film.get(1).map(|q| q.time), at) {
                    film.pop_front();
                }
            }
        }
        let s = &mut *lock(&p.step);
        if bus.is_null() {
            if s.bus_is.0 != 0 {
                s.sim.evict(BusId::Player, &s.world);
                s.bus_is = Default::default();
            }
            s.bus = None;
            s.sim.duty = None;
            s.duty = None;
            s.took = false;
            s.triggers.clear();
            return;
        }
        let b = unsafe { &mut *bus };
        let v = &mut b.v;
        if s.bus_is.0 != bus as usize || s.bus_is.1 != v.ty.def.path {
            if s.bus_is.0 != 0 {
                s.sim.evict(BusId::Player, &s.world);
            }
            s.bus_is = (bus as usize, v.ty.def.path.clone());
            s.sim.set_cabin(v);
            {
                // (what there is to hold on to in it)
                *lock(&s.folk.bars) = Default::default();
                s.folk.bars = Default::default();
                let (bars, ty) = (s.folk.bars.clone(), v.ty.clone());
                let seats: Vec<_> = s.sim.player_cabin.iter().flat_map(|c| c.seats.iter().filter(|q| q.seated).map(|q| (q.pos, q.rot, q.floor.z))).collect();
                s.folk.ramp = super::folk::ramp::Ramp::of(v);
                // (the sections people walk through to as well, `train_parts` leaves out the others)
                let parts = omsi_sim::people::cabin::train_parts(v);
                let train: Vec<_> = parts.iter().enumerate().map(|(k, p)| (if k == 0 { v.ty.clone() } else { v.trailers[k - 1].ty.clone() }, p.1)).collect();
                s.folk.boxes = train.iter().skip(1).filter_map(|(ty, at)| ty.def.bounding_box.map(|b| [b[0], b[1], b[2], b[3] + at.x, b[4] + at.y, b[5] + at.z])).collect();
                let _ = std::thread::Builder::new().name("bus bars".into()).spawn(move || {
                    guard((), || {
                        let all = super::folk::grips::of_train(&train);
                        say(0, &format!("people: {} bars to hold on to in the {} section(s) of {}", all.len(), train.len(), ty.def.path.display()));
                        let all: Vec<_> = all.into_iter().chain(super::folk::grips::of_seats(seats.into_iter())).collect();
                        *lock(&bars) = Arc::new(all);
                    })
                });
            }
            if s.sim.player_cabin.is_none() {
                say(1, "people: this bus has no passenger cabin ([passengercabin]): nobody gets on");
            }
        } else {
            s.folk.ramp.read(v);
            if std::mem::take(&mut s.took) {
                v.set_var("GivenTicket", -1.0);
            }
            for t in s.triggers.drain(..) {
                v.trigger(&t);
            }
            if s.sim.player_cabin.is_some() {
                s.sim.write_pax_vars(v);
                v.host.humans_on_path_link = s.sim.path_link_counts();
                v.host.humans_on_seat = s.sim.seat_counts();
            }
        }
        let known = unsafe { cstr(trip) }.map(|t| t.trim().to_ascii_lowercase());
        let trip = s.timetable.as_ref().zip(known).and_then(|(t, n)| t.by_name.get(&n).copied());
        let next = next.max(0) as usize;
        match (trip, &s.timetable) {
            (Some(k), Some(t)) => {
                let plan = &t.trips[k];
                let same = s.sim.duty.take().filter(|(d, ..)| s.duty.is_some_and(|x| x.0 == k) && d.name == plan.name);
                let d = same.map(|d| d.0).unwrap_or_else(|| Arc::new(DutyTrip::of(plan, Some(&t.names))));
                s.sim.duty = Some((d, next, done != 0));
                if s.duty.is_none_or(|x| x != (k, next)) {
                    s.sim.due_at = f64::NEG_INFINITY; // (its stops have people whatever the hour)
                }
                s.duty = Some((k, next));
                let stop = plan.stops.get(next).filter(|_| done == 0);
                s.sim.set_player_next_stop(stop.map(|q| (q.object_id, q.name.as_str(), None)));
            }
            _ => {
                if s.duty.take().is_some() {
                    s.sim.due_at = f64::NEG_INFINITY;
                }
                s.sim.duty = None;
                s.sim.set_player_next_stop(None);
            }
        }
        if super::folk::riders_asked() > 0 && s.filled != bus as usize && !s.sim.types.is_empty() && s.sim.player_cabin.is_some() {
            s.filled = bus as usize;
            s.sim.seed_riders(super::folk::riders_asked(), v, &s.world);
        }
        s.sim.delay = delay as f64;
        let mut view = s.sim.player_bus_view(v);
        // (a bus whose depot file does not know this map's destinations shows none, and openOMSI takes that for "not in
        //  service": on a trip picked in the editor its terminus counts)
        if s.sim.duty.is_some() && matches!(view.terminus, Some(None)) {
            view.terminus = None;
        }
        s.bus = Some(view);
    })
}

/// One step of `dt` seconds, `tod` the time of day (s), after the traffic's own step and on its thread (`t` null: no
/// traffic). Leaves the next picture.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_step(p: *mut OoPeople, t: *mut OoTraffic, dt: f32, tod: f64, view: *const OoPeopleView) {
    if view.is_null() {
        return;
    }
    let view = unsafe { *view };
    with_p(p, (), |p| {
        let started = std::time::Instant::now();
        let s = &mut *lock(&p.step);
        let mut t = if t.is_null() { None } else { Some(unsafe { &mut *t }) };
        if let Some(l) = lock(&p.incoming).take() {
            s.stats.stops = l.stops.len() as i32;
            s.stats.places = l.waiting.len() as i32;
            s.folk.city.roofs = l.roofs.clone();
            s.world.lists = l;
            s.world.generation += 1;
            s.sim.due_at = f64::NEG_INFINITY; // (who is due at the new ones, with the clock standing still too)
        }
        let eye = DVec3::new(view.x, view.y, view.z);
        let dir = DVec3::new(view.dx, view.dy, view.dz).normalize_or(DVec3::Y);
        s.sim.eye = Some(Eye::looking(eye, dir, view.fov_deg as f64, view.aspect));
        s.sim.density = s.density * s.density_of.as_ref().map_or(1.0, |g| g.passenger_density((tod / 3600.0) as f32));
        s.sim.time_of_day = tod;
        if let Some(tt) = &s.timetable {
            if (tod - s.sim.due_at).abs() >= 60.0 {
                s.sim.due_dests = Some(tt.due(tod, s.world.lists.stops.iter().map(|x| x.0), s.duty));
                s.sim.due_at = tod;
            }
        }
        pavements(s, t.as_deref());
        // (round the camera, at the bus's height, as openOMSI's app: at the player's bus alone the stops of a bus one
        //  follows stood empty. With a road network the step fills the stops itself, round the centre given here)
        s.populate_t -= dt;
        if s.populate_t <= 0.0 {
            s.populate_t = 2.0;
            let centre = s.bus.as_ref().map_or(eye, |b| DVec3::new(eye.x, eye.y, b.position.z));
            crowd(s, t.as_deref(), centre);
            // (with the pavements known a stop's people wait on them; without, only where the stop says)
            if let Some(t) = t.as_deref() {
                s.sim.populate_with(&s.world, Some(&t.sim.net), centre);
            }
            s.sim.populate(&s.world, centre);
        }
        // (nobody walks through the door of a car that stands open)
        let doors = t.as_deref().map_or(&[][..], |t| super::own_cars::door_boxes(t));
        if !doors.is_empty() || !s.world.parked.is_empty() {
            s.world.parked = Arc::new(doors.iter().map(door_box).collect());
        }
        // (whom the traffic and the player run into, before the crowd makes room)
        if let Some(t) = t.as_deref_mut().filter(|t| dt > 0.0 && !t.strikes.is_empty()) {
            s.folk.struck(&mut s.sim, t, s.fares.who);
        }
        s.folk.run_into(&mut s.sim, s.bus.as_ref(), dt, s.fares.who);
        if std::mem::take(&mut s.folk.own_hit) {
            (s.fares.who, s.fares.at) = (0, super::fares::At::Gone);
        }
        // (a long step in short ones, as the traffic's)
        let n = (dt / 0.05).ceil().clamp(1.0, 6.0);
        for _ in 0..n as usize {
            s.took |= s.sim.tick_inner(dt / n, &s.world, s.bus.as_ref(), t.as_deref().map(|t| &t.sim));
        }
        if let Some(t) = t.as_deref_mut() {
            s.riders.step(&mut s.sim, &s.world, t);
            s.breakdowns.step(&mut s.sim, &s.world, t, &mut s.folk, &mut s.riders.wears);
            super::car_seats::list(t, &p.drivers, &mut s.riders.wears, eye, &mut s.seated);
        } else {
            s.seated.clear();
        }
        let asks = std::mem::take(&mut *lock(&p.fare_asks));
        let kerb = t.as_deref().map_or(1.0, |t| -t.sim.net.oncoming_sign() as f64);
        s.fares.step(&mut s.sim, &s.world, s.bus.as_ref(), kerb, &asks);
        p.fare_at.store(s.fares.at as i32, std::sync::atomic::Ordering::Relaxed);
        let asks = std::mem::take(&mut *lock(&p.crew_asks));
        s.crew.step(&mut s.sim, &s.world, s.bus.as_ref(), dt as f64, &asks);
        *lock(&p.crew_at) = s.crew.mates.each_ref().map(|m| (m.at as i32, m.who));
        let (answers, me) = (std::mem::take(&mut *lock(&p.answers)), *lock(&p.me));
        s.folk.step(&mut s.sim, &s.world, s.bus.as_ref(), t.as_deref_mut(), dt, me, s.fares.who, &answers, &s.names);
        if std::mem::take(&mut s.folk.own_hit) {
            (s.fares.who, s.fares.at) = (0, super::fares::At::Gone);
        }
        if !s.folk.events.is_empty() {
            let mut all = lock(&p.events);
            all.append(&mut s.folk.events);
            let n = all.len().saturating_sub(64);
            all.drain(..n); // (nobody reads them: the newest stay)
        }
        after(s, t.as_deref_mut(), dt);
        // (a minute later they may thank somebody again)
        let now = s.sim.time;
        // ("thanks" to the player, who stands and lets them cross)
        if let Some(b) = s.bus.as_ref().filter(|b| b.speed.abs() < 0.8) {
            for (id, at) in &s.sim.thanks {
                let near = || s.sim.people.iter().any(|q| q.id == *id && (q.position - b.position).length() < 16.0);
                if now - *at < dt as f64 * 1.5 && !lock(&p.events).iter().any(|e| e.id == *id && e.what == 9) && near() {
                    lock(&p.events).push(super::folk::Event { kind: 5, id: *id, what: 9, value: 1.0, text: String::new() });
                }
            }
        }
        s.sim.thanks.retain(|_, t| now - *t < 60.0);
        let pic = picture(p, s, eye, dir);
        *lock(&p.ready) = Arc::new(pic);
        let ms = started.elapsed().as_secs_f32() * 1000.0;
        s.stats.step_ms = ms;
        if ms > s.worst.0 || s.sim.time - s.worst.1 > 10.0 {
            s.worst = (ms, s.sim.time);
        }
        s.stats.worst_ms = s.worst.0;
    })
}

fn door_box(d: &super::own_cars::DoorBox) -> Obb {
    let half = glam::DVec2::new(d.half_w as f64, d.half_len as f64);
    Obb { center: d.center, half, heading: d.fwd.x.atan2(d.fwd.y), z0: d.z0, z1: d.z1, velocity: glam::DVec2::ZERO, mass: 0.0, pole: None, id: -1 }
}

/// The pavements the pedestrians know are those of the traffic's network as it is: another traffic, or a pavement of
/// this one gone (its spline edited), and openOMSI works them out anew; who was walking there stays where they are.
fn pavements(s: &mut Sim, t: Option<&OoTraffic>) {
    let now = t.map_or((0, 0), |t| (t as *const OoTraffic as usize, t.sim.lanes_generation as u64));
    if now == s.net_is {
        return;
    }
    let other = now.0 != s.net_is.0 || now.1 < s.net_is.1;
    s.net_is = now;
    let lanes = t.map_or(&[][..], |t| &t.sim.net.lanes[..]);
    let gone = |l: usize| lanes.get(l).is_none_or(|l| l.kind != LaneKind::Sidewalk);
    if !other && !s.sim.ped.as_ref().is_some_and(|p| p.ends.keys().any(|&l| gone(l))) {
        return;
    }
    s.sim.ped = None;
    for q in &mut s.sim.people {
        if matches!(&q.state, State::Strolling(w) if other || w.legs.iter().any(|l| gone(l.lane))) {
            q.state = State::Standing;
        }
    }
}

/// What a step asks of the buses (openOMSI app `humans_after_step`), and who got on and off.
fn after(s: &mut Sim, t: Option<&mut OoTraffic>, dt: f32) {
    let sim = &mut s.sim;
    sim.bodies.ops.clear(); // (the editor draws whoever is there: `picture`)
    sim.footfalls.clear();
    sim.voice_lines.clear();
    sim.sales.clear();
    (sim.message, sim.dialog) = (None, None);
    if std::mem::take(&mut sim.stop_request) {
        s.triggers.push("int_haltewunsch".into());
    }
    let stamped = sim.take_stamped();
    let mut t = t;
    for (bus, stamper) in stamped {
        let mut fire = vec!["PAX_Stamper_Used".to_string()];
        fire.extend(stamper.map(|k| format!("PAX_Stamper{k}_Used")));
        match bus {
            None => s.triggers.extend(fire),
            Some(id) => {
                if let Some(c) = t.as_deref_mut().and_then(|t| t.sim.cars.iter_mut().find(|c| c.id == id)) {
                    for f in &fire {
                        c.vehicle.trigger(f);
                    }
                }
            }
        }
    }
    sim.sale_events.clear();
    let (holds, asks, wishes) = (sim.take_holds(), sim.take_ai_requests(), sim.take_ai_stop_requests());
    if let Some(t) = t {
        let (alighting, waiting) = sim.stop_wishes();
        t.sim.set_stop_wishes(alighting, waiting);
        t.sim.bus_loads = sim.bus_loads();
        sim.on_foot_into(&mut t.sim.people);
        // Somebody waiting at a stop that lies in the carriageway: the car that has stood in front of them for 3 s
        // never got by, nor did the queue behind it (82 s, a whole junction full): they step aside for it
        for c in t.sim.cars.iter().filter(|c| c.why.0 == "people" && c.stopped > 3.0) {
            let h = (c.vehicle.heading as f64).to_radians();
            let (right, fwd) = (glam::DVec2::new(h.cos(), -h.sin()), glam::DVec2::new(h.sin(), h.cos()));
            for q in sim.people.iter_mut().filter(|q| q.place == Place::Ground && q.vel.length() < 0.1) {
                let d = (q.position - c.vehicle.position).truncate();
                let (side, along) = (d.dot(right), d.dot(fwd));
                if along.abs() < c.state.front as f64 + 3.5 && side.abs() < c.half_width as f64 + 0.6 && (q.position.z - c.vehicle.position.z).abs() < 2.0 {
                    let step = right * (if side < -0.5 { -1.2 } else { 1.2 } * dt as f64);
                    q.position.x += step.x;
                    q.position.y += step.y;
                    if let State::Pax(x) = &mut q.state {
                        (x.pos.x, x.pos.y) = (q.position.x, q.position.y); // (their own place: drawn from it)
                    }
                }
            }
        }
        sim.strollers_into(&mut t.sim.walkers);
        for (id, stop, secs) in holds {
            t.sim.hold_boarding(id, stop, secs);
        }
        for (id, doors) in asks {
            if let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) {
                PeopleSim::write_door_requests(&mut c.vehicle, &doors);
            }
        }
        for id in wishes {
            t.sim.request_stop(id);
        }
    }
    // who is aboard now and was not, and the other way round
    let st = &mut s.stats;
    (st.people, st.waiting, st.riding_mine, st.riding_ai, st.strolling, st.alighting_mine) = (sim.people.len() as i32, 0, 0, 0, 0, 0);
    let mut aboard = HashMap::with_capacity(s.aboard.len());
    for q in &sim.people {
        match q.place {
            Place::Bus(b, _) => {
                let (riding, on) = if b == BusId::Player { (&mut st.riding_mine, &mut st.on_mine) } else { (&mut st.riding_ai, &mut st.on_ai) };
                *riding += 1;
                if b == BusId::Player && matches!(&q.state, State::Pax(x) if x.task == omsi_sim::people::pax::Task::InBusToExit) {
                    st.alighting_mine += 1;
                }
                if s.aboard.get(&q.id) != Some(&b) {
                    *on += 1;
                }
                aboard.insert(q.id, b);
            }
            Place::Ground => {
                if let Some(b) = s.aboard.get(&q.id) {
                    *(if *b == BusId::Player { &mut st.off_mine } else { &mut st.off_ai }) += 1;
                }
                st.waiting += matches!(q.state, State::Pax(_)) as i32;
                st.strolling += matches!(q.state, State::Strolling(_)) as i32;
            }
        }
    }
    s.aboard = aboard;
}

/// Beyond this nobody is drawn (m); a walk has half its moments past `FEW` and a quarter past `FEWER` (it never stands
/// still: they slid over the pavement); a skin of their own up to `NEAR`, one between the steps up to `SMOOTH`; and a body
/// on the ground has one up to `FALLEN`.
const FAR: f64 = 350.0;
const FEW: f64 = 60.0;
const FEWER: f64 = 160.0;
const NEAR: f64 = 30.0;
const FALLEN: f64 = 60.0;
const SMOOTH: f32 = 30.0;

fn moments(dist: f64) -> usize {
    if dist > FEWER { WALK / 4 } else if dist > FEW { WALK / 2 } else { WALK }
}

fn picture(p: &OoPeople, s: &mut Sim, eye: DVec3, dir: DVec3) -> Picture {
    s.turn = s.turn.wrapping_add(1);
    let turn = s.turn;
    let cos_half = s.sim.eye.map_or(-1.0, |e| e.cos_half);
    let fare = (s.fares.at == super::fares::At::Aboard).then_some((s.fares.who, s.fares.seat));
    let mut out = Picture { time: s.sim.time, buses: s.sim.last_buses.clone(), fare, crew: s.crew.riders(s.sim.time), ..Default::default() };
    let mut near: Vec<(f64, usize, usize)> = Vec::new(); // distance, in the picture, in the simulation
    let mut poses = HashMap::with_capacity(s.poses.len());
    for (i, q) in s.sim.people.iter().enumerate() {
        let d = q.position + DVec3::Z * 0.9 - eye;
        let dist = d.length();
        if dist > FAR {
            continue;
        }
        let ty = Arc::as_ptr(&q.ty) as usize;
        let Some(&look) = p.look_of.get(&(ty, q.variant)) else { continue };
        let look = p.police_of.get(&ty).copied().filter(|_| s.folk.city.is_police(q.id)).unwrap_or(look);
        let visible = dist < 4.0 || d.dot(dir) / dist > cos_half - 0.15;
        let last = s.poses.get(&q.id).copied();
        let fx = s.folk.fx(q, s.sim.time);
        let pose = match (visible, last) {
            (false, Some(l)) => l, // (nobody sees it move: no work for the renderer)
            _ if fx.is_some_and(|f| f.sit) => POSE_SIT + 5,
            _ if fx.is_some_and(|f| f.squat) => POSE_SIT + 2,
            _ => {
                let (kind, seat, reach) = match &q.state {
                    State::Pax(x) => (x.pax_state.round().clamp(0.0, 2.0) as u8, x.seat_h, x.reach && x.inside.is_some()),
                    State::Boarding(b) if b.sits(q.t_state) => (2, omsi_sim::people::car_doors::SEAT_OVER_FLOOR, false),
                    _ => ((q.vel.length() > 0.05) as u8, 0.0, false),
                };
                let runs = kind == 1 && q.vel.length() > RUNS;
                match kind {
                    1 if runs => POSE_RUN - 1 + walk_pose(q.anim.phase, moments(dist)),
                    2 => POSE_SIT + ((seat / 0.1).round() as i32).clamp(0, SITS - 1),
                    1 => walk_pose(q.anim.phase, moments(dist)),
                    _ if reach => POSE_REACH,
                    _ => 0,
                }
            }
        };
        poses.insert(q.id, pose);
        let lies = s.folk.lies(q);
        let reach = if lies.is_some() { FALLEN } else { NEAR };
        if visible && s.near_max > 0 && dist < reach {
            // (a body before all; and whoever has a skin keeps it unless somebody is clearly nearer: at the limit two took it
            //  from each other step after step)
            let had = s.kept.get(&q.id).is_some_and(|k| turn.wrapping_sub(k.turn) < 3);
            near.push((dist * if lies.is_some() { 0.1 } else if had { 0.85 } else { 1.0 }, out.people.len(), i));
        }
        let over = fx.filter(|f| f.tilt != Mat4::IDENTITY || f.lift > 0.0).map_or(Mat4::IDENTITY, |f| {
            Mat4::from_translation(Vec3::Z * (f.pivot + f.lift)) * f.tilt * Mat4::from_translation(Vec3::NEG_Z * f.pivot)
        });
        let over = if lies.is_some() { Mat4::IDENTITY } else { over };
        let prop = fx.map_or(0, |f| f.prop | if f.lead { super::folk::LEAD } else { 0 });
        out.index.insert(q.id, out.people.len());
        out.people.push(Drawn {
            id: q.id,
            look,
            pose,
            skin: -1,
            place: q.place,
            pos: lies.map_or(q.position, |l| l.0),
            heading: q.heading,
            tilt: q.tilt,
            interior: q.interior,
            over,
            broad: fx.is_some_and(|f| f.broad),
            lies: lies.map(|l| l.1),
            prop,
            rolled: fx.map_or(0.0, |f| f.rolled),
            dist: dist as f32,
        });
    }
    s.poses = poses;
    // (in our own cars: the poses do, so that equal ones are one mesh)
    for q in &s.seated {
        out.index.insert(q.id, out.people.len());
        out.people.push(Drawn {
            id: q.id,
            look: q.look,
            pose: POSE_SIT + 3,
            skin: -1,
            place: Place::Bus(BusId::Ai(q.car), Vec3::ZERO),
            pos: q.pos,
            heading: q.heading,
            tilt: q.tilt,
            interior: 0.0,
            over: q.over,
            broad: false,
            lies: None,
            prop: 0,
            rolled: 0.0,
            dist: (q.pos - eye).length() as f32,
        });
    }
    near.sort_by(|a, b| a.0.total_cmp(&b.0));
    near.truncate(s.near_max);
    for (_, at, i) in near {
        let q = &s.sim.people[i];
        let mut bones = omsi_sim::human::slots_from_omsi(&q.anim.bones(&q.ty.omsi));
        // (a clip out of a file, where there is one for what they do: not while they get into a car or pay)
        let (pose, now) = (out.people[at].pose, s.sim.time);
        let act = match pose {
            _ if matches!(&q.state, State::Boarding(_)) => None,
            0 => Some(clips::Act::Stand),
            p if p <= WALK as i32 => Some(clips::Act::Walk),
            p if (POSE_RUN..POSE_RUN + WALK as i32).contains(&p) => Some(clips::Act::Run),
            _ => None,
        };
        if let Some(b) = act.and_then(|a| s.clips.whole(&q.ty.rig, q.id, a, q.anim.phase, q.vel.length() as f32, now)) {
            bones = b;
        } else if sits(pose) && !matches!(&q.state, State::Boarding(_)) {
            clips::arms(&q.ty.rig, &mut bones, clips::Act::Sit, now + q.id as f64 * 0.37, 1.0);
        }
        gesture(&s.sim, q, &mut bones);
        if let Some(f) = s.folk.fx(q, s.sim.time) {
            if f.sit {
                bones = pose_bones(&q.ty, POSE_SIT + 5);
            } else if f.squat {
                bones = s.clips.whole(&q.ty.rig, q.id, clips::Act::Work, 0.0, 0.0, now).unwrap_or_else(|| pose_bones(&q.ty, POSE_SIT + 2));
            }
            super::folk::pose(&q.ty.rig, &mut bones, &f, q.id, s.sim.time);
            if f.flail <= 0.0 && f.brace <= 0.0 {
                let does = match (f.prop, f.hands) {
                    (1, _) => Some((clips::Act::Chair, 1.0)),
                    (_, 2) => Some((clips::Act::Phone, f.into)),
                    (_, 3) => Some((clips::Act::Talk, f.into)),
                    _ => None,
                };
                if let Some((a, k)) = does {
                    clips::arms(&q.ty.rig, &mut bones, a, now + q.id as f64 * 0.37, k);
                }
            }
        }
        if let Some(m) = s.crew.of(q.id) {
            // (the bin's handle in both hands; the rail over the step)
            let (prop, hold) = if m.hands { (2, 0.0) } else { (0, if m.at == super::crew::At::Rides { 1.0 } else { 0.0 }) };
            super::folk::pose(&q.ty.rig, &mut bones, &super::folk::Fx { prop, hold, ..Default::default() }, q.id, s.sim.time);
            if m.hands {
                clips::arms(&q.ty.rig, &mut bones, clips::Act::Carry, now, 1.0);
            }
        }
        // (at the car that comes for them, while it is in sight and not beside them yet: they face it)
        let comes = s.bus.as_ref().is_some_and(|b| (3.0..60.0).contains(&(b.position - q.position).truncate().length()));
        if let Some((_, t)) = s.fares.waves(s.sim.time).filter(|w| comes && w.0 == q.id && w.1 % 7.0 < 3.0) {
            let w = (t % 7.0) as f32;
            let up = ((w * 2.2).min((3.0 - w) * 2.2)).clamp(0.0, 1.0);
            if !clips::arms(&q.ty.rig, &mut bones, clips::Act::Wave, w as f64, up) {
                super::folk::raise(&q.ty.rig, &mut bones, 1, &super::folk::hailing(w), up);
            }
        }
        if let Some(b) = s.folk.limbs(q, &bones) {
            bones = b;
        }
        if bones.iter().any(|b| !b.is_finite()) {
            continue;
        }
        let look = out.people[at].look;
        let same = s.kept.get(&q.id).is_some_and(|k| k.look == look && k.bones.iter().zip(&bones).all(|(a, b)| a.abs_diff_eq(*b, 1e-5)));
        if !same {
            let worn = &p.looks[look as usize];
            let mut skin = Vec::with_capacity(worn.vertices * 6);
            skinned(&q.ty, &bones, sits(out.people[at].pose), &mut skin);
            uniform::cap_on(worn, &bones, &mut skin);
            s.kept.insert(q.id, Kept { bones, skin: Arc::new(skin), look, turn });
        }
        if let Some(k) = s.kept.get_mut(&q.id) {
            k.turn = turn;
            out.people[at].skin = out.skins.len() as i32;
            out.skins.push(k.skin.clone());
        }
    }
    s.kept.retain(|_, k| turn.wrapping_sub(k.turn) < 120);
    s.stats.skins = out.skins.len() as i32;
    out
}

/// The people as they are at this frame, up to `cap` of them: between the two pictures round the moment shown (`smooth`).
/// `dt`: seconds since the frame before, 0 while everything stands still. The riders of `bus` (the player's, may be null)
/// stand where it is now, not where the step had it; those of the traffic's buses where the newest step has them, as the
/// editor draws the bus itself.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_picture(p: *mut OoPeople, bus: *mut OoBus, dt: f32, out: *mut OoPerson, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_p(p, 0, |p| {
        let film: Vec<Arc<Picture>> = lock(&p.film).iter().cloned().collect();
        let screen = &mut *lock(&p.screen);
        let Some(last) = film.last() else { return body::put(p, screen, dt, out, 0, cap) };
        let at = screen.clock.advance(dt as f64, last.time);
        let times: Vec<f64> = film.iter().map(|q| q.time).collect();
        let Some((ka, kb, f)) = smooth::between(&times, at) else { return body::put(p, screen, dt, out, 0, cap) };
        let (old, pic, gap) = (&film[ka], &film[kb], times[kb] - times[ka]);
        let drawn = |q: &Picture| {
            let b = q.buses.iter().find(|b| b.id == BusId::Player).filter(|_| !bus.is_null())?.clone();
            let d = DrawnBus::of(unsafe { &(*bus).v }, &b.cabin);
            Some((b, d))
        };
        let (mine_a, mine_b) = (drawn(old), drawn(pic));
        // where somebody of a picture is, and their turn
        let stands = |q: &Drawn, mine: &Option<(BusNow, DrawnBus)>| {
            let (mut pos, mut heading, mut tilt) = (q.pos, q.heading, Mat4::IDENTITY);
            if let Place::Bus(b, local) = q.place {
                tilt = q.tilt;
                if let (BusId::Player, Some((now, drawn))) = (b, mine) {
                    (pos, heading, tilt) = now.follow(drawn, local, q.pos, q.heading, q.tilt);
                }
            }
            let turned = q.over * tilt;
            let rot = Quat::from_mat4(&turned) * Quat::from_rotation_z((-heading).to_radians() as f32);
            (pos + q.over.w_axis.truncate().as_dvec3(), q.lies.unwrap_or_else(|| rot.normalize()))
        };
        let traffics = |q: &&Drawn| matches!(q.place, Place::Bus(BusId::Ai(_), _));
        screen.skins.clear();
        let mut given = HashMap::with_capacity(screen.given.len());
        let mut n = 0;
        for q in pic.people.iter().take(cap.saturating_sub(1)) {
            // (with the traffic's bus: as the newest step has them both)
            let newest = Some(q).filter(traffics).and_then(|q| last.find(q.id)).filter(traffics);
            let (from, q) = (if newest.is_some() { &**last } else { &**pic }, newest.unwrap_or(q));
            let before = if ka == kb || newest.is_some() || traffics(&q) { None } else { old.find(q.id).filter(|w| !traffics(w)) };
            let is = stands(q, &mine_b);
            let (mut pos, mut rot) = before.map_or(is, |w| smooth::blend(stands(w, &mine_a), is, f, gap));
            let mut in_bus = match q.place {
                Place::Bus(BusId::Player, _) => u64::MAX,
                Place::Bus(BusId::Ai(id), _) => id,
                _ => 0,
            };
            // (in the player's car: where it is now)
            if let Some((_, seat)) = from.fare.filter(|f| f.0 == q.id && !bus.is_null()) {
                let v = unsafe { &(*bus).v };
                let turn = v.body_rotation();
                pos = v.position + turn.transform_vector3(seat).as_dvec3();
                rot = Quat::from_mat4(&turn);
                in_bus = u64::MAX;
            }
            if let Some((_, local, h)) = from.crew.iter().find(|m| m.0 == q.id && !bus.is_null()) {
                let v = unsafe { &(*bus).v };
                let turn = v.body_rotation();
                pos = v.position + turn.transform_vector3(*local).as_dvec3();
                rot = Quat::from_mat4(&turn) * Quat::from_rotation_z((-h).to_radians() as f32);
                in_bus = u64::MAX;
            }
            let (mut skin, mut moves) = (-1, 0);
            if let Some(s) = from.skins.get(q.skin.max(0) as usize).filter(|_| q.skin >= 0) {
                // (close by the limbs are between the pictures too; further off they go from step to step, which nobody sees)
                let was = before.filter(|w| q.dist < SMOOTH && w.skin >= 0).and_then(|w| old.skins.get(w.skin as usize));
                let was = was.filter(|w| !Arc::ptr_eq(w, s) && w.len() == s.len() && f < 1.0);
                let worn = Worn { from: was.cloned(), to: s.clone(), f: if was.is_some() { f as f32 } else { 1.0 } };
                moves = !screen.given.get(&q.id).is_some_and(|g| g.same(&worn)) as i32;
                skin = screen.skins.len() as i32;
                given.insert(q.id, worn.clone());
                screen.skins.push(worn);
            }
            let at = pos.as_vec3();
            let lo = (pos - at.as_dvec3()).as_vec3();
            let mut m = Mat4::from_rotation_translation(rot, at);
            if q.broad {
                m *= Mat4::from_scale(Vec3::new(1.35, 1.3, 1.0));
            }
            let person = OoPerson { id: q.id, look: q.look, pose: q.pose, skin, bus: in_bus, lo: lo.to_array(), interior: q.interior, m: m.to_cols_array(), prop: q.prop, moves, rolled: before.map_or(q.rolled, |w| if (q.rolled - w.rolled).abs() < 2.0 { w.rolled + (q.rolled - w.rolled) * f as f32 } else { q.rolled }), spare: 0.0 };
            unsafe { out.add(n).write(person) };
            n += 1;
        }
        screen.given = given;
        body::put(p, screen, dt, out, n, cap)
    })
}

fn put<T: Copy>(from: &[T], out: *mut T, cap: usize) -> usize {
    if !out.is_null() && cap >= from.len() {
        unsafe { std::ptr::copy_nonoverlapping(from.as_ptr(), out, from.len()) };
    }
    from.len()
}

/// Skin `k` of that picture: 6 floats a vertex (position, normal). Returns how many floats it has;
/// written when `cap` is enough.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_skin(p: *mut OoPeople, k: i32, out: *mut f32, cap: usize) -> usize {
    with_p(p, 0, |p| {
        let screen = lock(&p.screen);
        let Some(w) = usize::try_from(k).ok().and_then(|k| screen.skins.get(k)) else { return 0 };
        let n = w.to.len();
        match &w.from {
            Some(a) if !out.is_null() && cap >= n => {
                for (i, (a, b)) in a.iter().zip(w.to.iter()).enumerate() {
                    unsafe { out.add(i).write(a + (b - a) * w.f) };
                }
                n
            }
            _ => put(&w.to, out, cap),
        }
    })
}

/// A look's mesh in pose `pose`: 8 floats a vertex (position, normal, uv). As `oo_people_skin`.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_pose_mesh(p: *mut OoPeople, look: i32, pose: i32, out: *mut f32, cap: usize) -> usize {
    with_p(p, 0, |p| {
        let Some(l) = p.looks.get(look as usize) else { return 0 };
        let n = l.vertices * 8;
        if out.is_null() || cap < n {
            return n;
        }
        let mut skin = Vec::with_capacity(l.vertices * 6);
        let mut bones = pose_bones(&l.ty, if pose == POSE_BARE { 0 } else { pose });
        if pose == POSE_BARE {
            body::without_head(&l.ty, &mut bones);
        }
        skinned(&l.ty, &bones, sits(pose), &mut skin);
        uniform::cap_on(l, &bones, &mut skin);
        let uvs = l.ty.meshes.iter().flat_map(|m| (0..m.data.positions.len()).map(|i| m.data.uvs.get(i).copied().unwrap_or_default())).chain(l.cap.iter().map(|_| Default::default()));
        let mut all = Vec::with_capacity(n);
        for (v, uv) in skin.chunks(6).zip(uvs) {
            all.extend_from_slice(v);
            all.extend_from_slice(&[uv.x, uv.y]);
        }
        if all.len() == n { put(&all, out, cap) } else { 0 }
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_people_look_indices(p: *mut OoPeople, look: i32, out: *mut u32, cap: usize) -> usize {
    with_p(p, 0, |p| p.looks.get(look as usize).map_or(0, |l| put(&l.indices, out, cap)))
}

/// Material `k` of a look: its indices, `[matl_alpha]` and texture file (UTF-8), or a plain colour as "#rrggbb". 0 when there is none.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_look_material(p: *mut OoPeople, look: i32, k: i32, first: *mut u32, count: *mut u32, alpha: *mut i32, file: *mut c_char, cap: usize) -> i32 {
    if first.is_null() || count.is_null() || alpha.is_null() {
        return 0;
    }
    with_p(p, 0, |p| {
        let Some(r) = p.looks.get(look as usize).and_then(|l| l.ranges.get(k as usize)) else { return 0 };
        unsafe {
            *first = r.0;
            *count = r.1;
            *alpha = r.3;
        }
        write_cstr(&r.2.to_string_lossy(), file, cap);
        1
    })
}

/// The customer of the player's own car (`fares`): 1 stand at x, y, z looking `heading`; 2 get in; 3 get out; 4 come to
/// x, y, z; 5 go. At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_fare(p: *mut OoPeople, what: i32, x: f64, y: f64, z: f64, heading: f64) {
    use super::fares::Ask;
    let at = DVec3::new(x, y, z);
    let ask = match what {
        1 => Ask::Wait(at, heading),
        2 => Ask::Board,
        3 => Ask::Alight,
        4 => Ask::Come(at),
        _ => Ask::Leave,
    };
    with_p(p, (), |p| lock(&p.fare_asks).push(ask))
}

/// Mate `k` (0..3) of the player's refuse lorry: `what` 1 walk to x, y, z of the map and look `heading` there, 2 stand at
/// x, y, z of the vehicle's own frame looking `heading` in it, anything else: go. `hands`: 1 with both hands before them,
/// `pace` m/s. One that is not there yet appears in that place. At any moment; the same again changes nothing.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_crew(p: *mut OoPeople, k: i32, what: i32, x: f64, y: f64, z: f64, heading: f64, pace: f32, hands: i32) {
    use super::crew::Ask;
    let ask = match what {
        1 => Ask::Go(DVec3::new(x, y, z), heading, f64::from(pace.clamp(0.3, 4.0))),
        2 => Ask::Ride(DVec3::new(x, y, z).as_vec3(), heading),
        _ => Ask::Leave,
    };
    let Ok(k) = usize::try_from(k) else { return };
    with_p(p, (), |p| {
        let mut all = lock(&p.crew_asks);
        all.retain(|a| a.0 != k); // (the last word counts)
        all.push((k, ask, hands != 0));
    })
}

/// 0 there is none, 1 where they were told to go, 2 on the way, 3 on the vehicle; `who`: their id. At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_crew_at(p: *mut OoPeople, k: i32, who: *mut u32) -> i32 {
    with_p(p, 0, |p| {
        let got = usize::try_from(k).ok().and_then(|k| lock(&p.crew_at).get(k).copied());
        let Some((at, id)) = got else { return 0 };
        if !who.is_null() {
            unsafe { who.write(id) };
        }
        at
    })
}

/// 0 nobody, 1 waits, 2 walks, 3 gets in, 4 aboard, 5 gets out, 6 gone, 7 at the point they came to. At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_fare_at(p: *mut OoPeople) -> i32 {
    with_p(p, 0, |p| p.fare_at.load(std::sync::atomic::Ordering::Relaxed))
}

/// `share` (0..1) of the people have a wheelchair, a pram, a baby, a white cane or are broad; `questions`: they speak to
/// the driver (1), or the editor drives the bus (2) and nobody asks it anything. While no step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_folk(p: *mut OoPeople, share: f32, questions: i32) {
    with_p(p, (), |p| {
        let s = &mut *lock(&p.step);
        s.folk.share = if share.is_finite() { share.clamp(0.0, 1.0) } else { 0.0 };
        s.folk.questions = questions == 1;
        s.folk.driven = questions == 2;
    })
}

/// How much of the floor's push the riders of the player's bus feel (1: all of it). While no step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_set_feel(p: *mut OoPeople, feel: f32) {
    with_p(p, (), |p| lock(&p.step).folk.feel = if feel.is_finite() { feel.clamp(0.0, 1.5) } else { 0.5 })
}

/// The driver's answer to person `id` (`folk::Folk::answer`). At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_answer(p: *mut OoPeople, id: u32, answer: i32) {
    with_p(p, (), |p| lock(&p.answers).push((id, answer)))
}

/// Where the driver is on foot (`on` 0: they are not). At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_me(p: *mut OoPeople, on: i32, x: f64, y: f64, z: f64, heading: f64) {
    with_p(p, (), |p| *lock(&p.me) = super::folk::Me { on: on != 0, at: DVec3::new(x, y, z), heading })
}

/// The next thing that happened, 0 when there is none. At any moment.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_event(p: *mut OoPeople, out: *mut OoFolkEvent) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_p(p, 0, |p| {
        let e = {
            let mut all = lock(&p.events);
            if all.is_empty() {
                return 0;
            }
            all.remove(0)
        };
        let o = unsafe { &mut *out };
        (o.kind, o.id, o.what, o.value) = (e.kind, e.id, e.what, e.value);
        write_cstr(&e.text, o.text.as_mut_ptr(), o.text.len());
        1
    })
}

/// While no step runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_stats(p: *mut OoPeople, out: *mut OoPeopleStats) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_p(p, 0, |p| {
        unsafe { *out = lock(&p.step).stats };
        1
    })
}

/// The people are switched off while the traffic goes on: its buses serve every stop again.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_leave_traffic(t: *mut OoTraffic) {
    super::with_t(t, (), |t| {
        t.sim.stop_wishes = None;
        t.sim.bus_loads.clear();
        t.sim.people.clear();
        t.sim.walkers.clear();
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_walk_goes_round_its_moments() {
        assert_eq!(walk_pose(0.0, WALK), 1);
        assert_eq!(walk_pose(1.0, WALK), 13);
        assert_eq!(walk_pose(1.99, WALK), 1);
        for far in [70.0, 200.0, 349.0] {
            let n = moments(far);
            assert!(n >= 6, "nobody slides along in one pose");
            assert_eq!(walk_pose(1.0, n), 13);
            let all: HashSet<i32> = (0..200).map(|q| walk_pose(q as f32 * 0.01, n)).collect();
            assert_eq!(all.len(), n);
            assert!(all.iter().all(|w| (1..=WALK as i32).contains(w) && (w - 1) % (WALK / n) as i32 == 0));
        }
        // (no pose is two things)
        assert!(POSE_REACH < POSE_SIT && POSE_SIT + SITS <= POSE_RUN && POSE_RUN + (WALK as i32) <= POSE_BARE && POSE_BARE < 256);
    }

    #[test]
    fn the_side_of_the_road_is_known_without_the_maps_word_too() {
        let dir = std::env::temp_dir().join(format!("feditor_left_{}", std::process::id()));
        let write = |cfg: &str, own: Option<&str>| {
            let _ = std::fs::remove_dir_all(&dir);
            std::fs::create_dir_all(&dir).unwrap();
            // (as OMSI writes it: two bytes a letter)
            let wide: Vec<u8> = cfg.encode_utf16().flat_map(|c| c.to_le_bytes()).collect();
            std::fs::write(dir.join("global.cfg"), wide).unwrap();
            if let Some(t) = own {
                std::fs::write(dir.join("feditor_recorrido.txt"), t).unwrap();
            }
            map_drives_left(&dir)
        };
        assert!(write("[name]\r\nLondon\r\n[LHT]\r\n", None));
        assert!(!write("[name]\r\nBerlin\r\n", None));
        assert!(write("[name]\r\nBlackpool\r\n", Some("feditor_recorrido 1\norigen 53.7 -3.0\nmano 1 1\n")), "made before the editor wrote [LHT]");
        assert!(!write("[name]\r\nPalermo\r\n", Some("feditor_recorrido 1\norigen -34.6 -58.4\nmano 0 0\n")));
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn people_turn_up_for_the_trips_due_there_and_for_mine() {
        let stop = |id: i64, name: &str| StopPlan { object_id: id, name: name.into(), stops: true };
        let trip = |stops: Vec<StopPlan>| TripPlan { name: "t".into(), line: "1".into(), terminus: "C".into(), departure: 0.0, stops };
        let mut calls = HashMap::new();
        calls.insert(1, vec![Call { due: 100.0, trip: 0, from: 0 }]);
        calls.insert(2, vec![Call { due: 40_000.0, trip: 0, from: 1 }]);
        let tt = Timetable {
            names: Default::default(),
            trips: vec![trip(vec![stop(1, "A"), stop(2, "B"), stop(3, "C")])],
            by_name: Default::default(),
            calls,
            targets: Default::default(),
            objects: Default::default(),
        };
        // (ten to midnight: the trip of just after midnight is due)
        let due = tt.due(DAY - 600.0, [1, 2].into_iter(), None);
        assert_eq!(due[&1].len(), 2);
        assert!(!due.contains_key(&2));
        let due = tt.due(DAY - 600.0, [1, 2].into_iter(), Some((0, 1)));
        assert_eq!(due[&2].iter().next().map(|s| s.as_str()), Some("C"));
    }

    #[test]
    fn a_roof_is_over_the_head_and_not_beside_it() {
        let t = |z: f32| [Vec3::new(-1.0, -1.0, z), Vec3::new(2.0, -1.0, z), Vec3::new(-1.0, 2.0, z)];
        assert!(roofed(&[t(2.4)], Vec3::ZERO));
        assert!(!roofed(&[t(2.4)], Vec3::new(1.5, 1.5, 0.0)));
        assert!(!roofed(&[t(0.5)], Vec3::ZERO) && !roofed(&[t(9.0)], Vec3::ZERO));
        // (a wall has nothing over anybody)
        assert!(!roofed(&[[Vec3::ZERO, Vec3::Z * 3.0, Vec3::new(0.0, 1.0, 3.0)]], Vec3::ZERO));
    }

    /// With the game installed (FEDITOR_TEST_OMSI its folder): its figures in uniform, and which of its objects have a roof.
    #[test]
    fn the_games_own_figures_and_shelters() {
        let Some(root) = std::env::var_os("FEDITOR_TEST_OMSI").map(PathBuf::from) else { return };
        let list = std::fs::read(root.join("Humans/humans.txt")).unwrap();
        let mut dressed = 0;
        for l in String::from_utf8_lossy(&list).lines().map(str::trim).filter(|l| l.ends_with(".hum")) {
            let Ok(ty) = HumanType::load(&omsi_cfg::resolve_path(&root, l)) else { continue };
            let ty = Arc::new(ty);
            let Some(looks) = looks_of(&ty, &root) else { continue };
            let Some(u) = uniform::of(&looks[0]) else { println!("{l}: no uniform"); continue };
            let share: Vec<String> = u.ranges.iter().filter(|r| r.2.to_string_lossy().starts_with('#')).map(|r| format!("{} {}", r.2.display(), r.1 / 3)).collect();
            println!("{l}: age {:?}, {} of {} triangles stay, {share:?}", ty.def.age, looks[0].indices.len() / 3 - share.iter().take(share.len() - 1).map(|s| s.split(' ').nth(1).unwrap().parse::<usize>().unwrap()).sum::<usize>(), looks[0].indices.len() / 3);
            assert!(u.indices.iter().all(|i| (*i as usize) < u.vertices) && u.vertices == looks[0].vertices + u.cap.len());
            for pose in [0, 7, 100, 104] {
                let (mut b, mut v) = (pose_bones(&ty, pose % 100), Vec::new());
                if pose >= 100 {
                    let f = super::super::folk::Fx { prop: if pose == 100 { 5 } else { 0 }, hands: if pose == 100 { 2 } else { 4 }, into: 1.0, ..Default::default() };
                    super::super::folk::pose(&ty.rig, &mut b, &f, 1, 0.0);
                }
                skinned(&ty, &b, false, &mut v);
                uniform::cap_on(&u, &b, &mut v);
                assert!(v.len() == u.vertices * 6 && v.iter().all(|f| f.is_finite()));
                if let Some(out) = std::env::var_os("FEDITOR_TEST_OUT") {
                    use std::fmt::Write;
                    let u = if pose == 100 { &looks[0] } else { &u };
                    let mut s = String::new();
                    for p in v.chunks(6) {
                        writeln!(s, "v {} {} {}", p[0], p[1], p[2]).unwrap();
                    }
                    for r in &u.ranges {
                        writeln!(s, "g {}", r.2.file_name().unwrap_or(r.2.as_os_str()).to_string_lossy()).unwrap();
                        for t in u.indices[r.0 as usize..(r.0 + r.1) as usize].chunks(3) {
                            writeln!(s, "f {} {} {}", t[0] + 1, t[1] + 1, t[2] + 1).unwrap();
                        }
                    }
                    std::fs::write(Path::new(&out).join(format!("{}_{pose}.obj", l.replace(['\\', '/'], "_"))), s).unwrap();
                }
            }
            dressed += 1;
        }
        assert!(dressed >= 3, "{dressed}");
        let (mut with, mut without) = (0, 0);
        for f in ["Streetobjects_MC", "MC_HH_HST_Obj", "Generic", "Busstops_HK"] {
            for e in std::fs::read_dir(root.join("Sceneryobjects").join(f)).into_iter().flatten().flatten().filter(|e| e.path().extension().is_some_and(|x| x.eq_ignore_ascii_case("sco"))) {
                let c = waiting_cabin(&e.path());
                let n = c.iter().filter(|p| p.1).count();
                if !c.is_empty() {
                    println!("{f}/{}: {n} of {} under a roof", e.file_name().to_string_lossy(), c.len());
                    *(if n > 0 { &mut with } else { &mut without }) += 1;
                }
            }
        }
        println!("{with} with a roof, {without} without");
    }

    /// To look at: FEDITOR_POSE_OUT=<file>, FEDITOR_POSE_HUM=<a .hum>. Each figure's triangles, 9 floats each.
    #[test]
    fn a_raised_hand_drawn() {
        let (Some(to), Some(hum)) = (std::env::var_os("FEDITOR_POSE_OUT"), std::env::var_os("FEDITOR_POSE_HUM")) else { return };
        let ty = HumanType::load(Path::new(&hum)).unwrap();
        let mut out = Vec::new();
        for k in 0..6 {
            let mut bones = pose_bones(&ty, 0);
            if k > 0 {
                super::super::folk::raise(&ty.rig, &mut bones, 1, &super::super::folk::hailing(k as f32 * 0.24), [0.0, 0.3, 0.7, 1.0, 1.0, 1.0][k]);
            }
            let mut skin = Vec::new();
            skinned(&ty, &bones, false, &mut skin);
            let (mut base, mut tris) = (0usize, Vec::<f32>::new());
            for m in &ty.meshes {
                for t in &m.data.indices {
                    let i = (base + *t as usize) * 6;
                    tris.extend_from_slice(&skin[i..i + 3]);
                }
                base += m.data.positions.len();
            }
            out.extend((tris.len() as u32).to_le_bytes());
            out.extend(tris.iter().flat_map(|f| f.to_le_bytes()));
        }
        std::fs::write(to, out).unwrap();
    }
}
