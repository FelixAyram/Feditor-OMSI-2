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

use glam::{Affine3A, DVec3, Mat4, Vec3};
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
        self.walk_height(x, y).map(|z| if z > near + 0.5 || z < near - 3.0 { near } else { z })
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
}

/// The poses: standing, a walk's `WALK` moments, reaching for the desk, and sitting on seats of 0, 0.1 ... m.
const WALK: usize = 12;
const POSE_REACH: i32 = 1 + WALK as i32;
const POSE_SIT: i32 = 20;
const SITS: i32 = 9;

type Bones = [Affine3A; SLOTS];

fn walk_pose(phase: f32, moments: usize) -> i32 {
    let q = ((phase.rem_euclid(2.0) / 2.0 * moments as f32).round() as usize % moments) * (WALK / moments);
    1 + q as i32
}

fn pose_bones(ty: &HumanType, pose: i32) -> Bones {
    let mut a = OmsiAnim::default();
    let mut inp = AnimInput { room_height: 50.0, dt_ms: 16.0, ..Default::default() };
    if (1..=WALK as i32).contains(&pose) {
        a.phase = (pose - 1) as f32 * 2.0 / WALK as f32;
        (inp.kind, inp.speed) = (1, 1.2);
    } else if pose == POSE_REACH {
        inp.reach = Some(omsi_sim::human_omsi::d3d(Vec3::new(0.25, 0.45, 1.1)));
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
        let mut look = Look { ty: ty.clone(), ranges: Vec::new(), indices: Vec::new(), vertices: 0 };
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
}

#[derive(Default)]
struct Picture {
    people: Vec<Drawn>,
    buses: Arc<Vec<BusNow>>,
    skins: Vec<Arc<Vec<f32>>>,
}

/// A person's skin of the last pictures.
struct Kept {
    bones: Bones,
    skin: Arc<Vec<f32>>,
    turn: u32,
}

struct Sim {
    sim: PeopleSim,
    world: EdWorld,
    timetable: Option<Timetable>,
    density_of: Option<omsi_map::GlobalCfg>,
    density: f32,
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
    poses: HashMap<u32, i32>,
    /// the ticket has been taken: `GivenTicket` goes back
    took: bool,
    triggers: Vec<String>,
    aboard: HashMap<u32, BusId>,
    /// the cars double-parked now: since when, and whether somebody has got out
    let_out: HashMap<u64, (f64, bool)>,
    stats: OoPeopleStats,
    worst: (f32, f64),
}

pub struct OoPeople {
    looks: Vec<Look>,
    look_of: HashMap<(usize, usize), i32>,
    step: Mutex<Sim>,
    /// lists of the map read on a thread, for the next step
    incoming: Arc<Mutex<Option<Lists>>>,
    cabins: Arc<Mutex<HashMap<String, Arc<Vec<omsi_vehicle::cabin::PassPos>>>>>,
    /// one reader at a time, each after the one before
    reading: Arc<Mutex<()>>,
    asked: Arc<std::sync::atomic::AtomicU64>,
    ready: Mutex<Arc<Picture>>,
    shown: Mutex<Arc<Picture>>,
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
        let mut sim = PeopleSim::new(&root, max_people.max(1) as usize);
        sim.use_map_humans(&world);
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
        let stats = OoPeopleStats { looks: looks.len() as i32, ..Default::default() };
        Box::into_raw(Box::new(OoPeople {
            looks,
            look_of,
            step: Mutex::new(Sim {
                sim,
                world,
                timetable,
                density_of: omsi_map::GlobalCfg::load(&dir.join("global.cfg")).ok(),
                density: density.clamp(0.0, 5.0),
                near_max: near_max.clamp(0, 200) as usize,
                bus: None,
                bus_is: Default::default(),
                duty: None,
                populate_t: 0.0,
                net_is: (0, 0),
                turn: 0,
                kept: HashMap::new(),
                poses: HashMap::new(),
                took: false,
                triggers: Vec::new(),
                aboard: HashMap::new(),
                let_out: HashMap::new(),
                stats,
                worst: (0.0, 0.0),
            }),
            incoming: Default::default(),
            cabins: Default::default(),
            reading: Default::default(),
            asked: Default::default(),
            ready: Default::default(),
            shown: Default::default(),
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
                let mut places = Vec::new();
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
                    for pp in cabin.iter() {
                        let at = pos + turned.transform_vector3(Vec3::from(pp.pos)).as_dvec3();
                        lists.waiting.push((id, at, heading + pp.rot as f64, pp.height));
                    }
                }
                lists.objects.place((0, 0), places);
                *lock(&incoming) = Some(lists);
            })
        };
        if std::thread::Builder::new().name("people reader".into()).spawn(job).is_err() {
            say(1, "people: no thread to read the stops' surroundings");
        }
    })
}

fn waiting_cabin(sco: &Path) -> Vec<omsi_vehicle::cabin::PassPos> {
    let Ok(o) = omsi_scenery::sco::SceneryObject::load(sco) else { return Vec::new() };
    let Some(rel) = o.passenger_cabin else { return Vec::new() };
    let file = omsi_cfg::resolve_path(sco.parent().unwrap_or(Path::new("")), &rel);
    omsi_vehicle::PassengerCabin::load(&file).map(|c| c.pass_positions).unwrap_or_default()
}

/// Before a step, while none runs: the player's bus as it is now (null: none) - what the people want of its doors
/// is written into its scripts, its place, doors and signs read. `trip`: the file name of the trip it drives (null
/// or unknown: whoever its destination sign takes gets on), `next` its next stop, `done` past the last, `delay` s.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_before(p: *mut OoPeople, bus: *mut OoBus, trip: *const c_char, next: i32, done: i32, delay: f32) {
    with_p(p, (), |p| {
        // (what the step before left is shown from now on: with the traffic's picture of the same step)
        let left = lock(&p.ready).clone();
        *lock(&p.shown) = left;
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
            if s.sim.player_cabin.is_none() {
                say(1, "people: this bus has no passenger cabin ([passengercabin]): nobody gets on");
            }
        } else {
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
            s.sim.populate(&s.world, centre);
        }
        // (a long step in short ones, as the traffic's)
        let n = (dt / 0.05).ceil().clamp(1.0, 6.0);
        for _ in 0..n as usize {
            s.took |= s.sim.tick_inner(dt / n, &s.world, s.bus.as_ref(), t.as_deref().map(|t| &t.sim));
        }
        if let Some(t) = t.as_deref() {
            get_out(s, t);
        }
        after(s, t.as_deref_mut());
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

/// Somebody gets out of a car that has stopped double-parked, on the kerb's side, and walks to the pavement (where
/// there is one in reach that no lane lies before).
fn get_out(s: &mut Sim, t: &OoTraffic) {
    const AFTER: f64 = 2.5;
    let now = s.sim.time as f64;
    s.let_out.retain(|id, _| t.sim.index_of.get(id).and_then(|&k| t.sim.cars.get(k)).is_some_and(|c| c.id == *id && c.double_parked()));
    if s.sim.ped.is_none() {
        return;
    }
    let Some(eye) = s.sim.eye.as_ref().map(|e| e.pos.truncate()) else { return };
    let kerb = -t.sim.net.oncoming_sign() as f64;
    for c in t.sim.cars.iter().filter(|c| c.double_parked()) {
        let e = s.let_out.entry(c.id).or_insert((now, false));
        if e.1 || now - e.0 < AFTER || (c.vehicle.position.truncate() - eye).length() > 150.0 {
            continue;
        }
        e.1 = true;
        let h = c.vehicle.heading.to_radians();
        let (fwd, right) = (DVec3::new(h.sin(), h.cos(), 0.0), DVec3::new(h.cos(), -h.sin(), 0.0));
        let at = c.vehicle.position + right * (kerb * (c.half_width as f64 + 0.45)) - fwd * 0.4;
        let Some((lane, along, _)) = s.sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, at, 14.0)) else { continue };
        let to = t.sim.net.lanes[lane].at(along).0;
        if (to - at).dot(right) * kerb < 0.0 || omsi_sim::people::pednet::crosses_street(&t.sim.net, at.truncate(), to.truncate()) {
            continue;
        }
        if let Some(i) = s.sim.spawn(&s.world, at, c.vehicle.heading + 90.0 * kerb, State::Standing) {
            // (round the cars parked at the kerb, not through them for ever: `ghost` lets somebody past what stands about)
            s.sim.people[i].ghost = 1.5;
        }
    }
}

/// What a step asks of the buses (openOMSI app `humans_after_step`), and who got on and off.
fn after(s: &mut Sim, t: Option<&mut OoTraffic>) {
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
    (st.people, st.waiting, st.riding_mine, st.riding_ai, st.strolling) = (sim.people.len() as i32, 0, 0, 0, 0);
    let mut aboard = HashMap::with_capacity(s.aboard.len());
    for q in &sim.people {
        match q.place {
            Place::Bus(b, _) => {
                let (riding, on) = if b == BusId::Player { (&mut st.riding_mine, &mut st.on_mine) } else { (&mut st.riding_ai, &mut st.on_ai) };
                *riding += 1;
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

/// Beyond this nobody is drawn (m); a walk has 4 moments past `FEW`, one past `FROZEN`; a skin of their own up to `NEAR`.
const FAR: f64 = 350.0;
const FEW: f64 = 80.0;
const FROZEN: f64 = 160.0;
const NEAR: f64 = 30.0;

fn picture(p: &OoPeople, s: &mut Sim, eye: DVec3, dir: DVec3) -> Picture {
    s.turn = s.turn.wrapping_add(1);
    let turn = s.turn;
    let cos_half = s.sim.eye.map_or(-1.0, |e| e.cos_half);
    let mut out = Picture { buses: s.sim.last_buses.clone(), ..Default::default() };
    let mut near: Vec<(f64, usize, usize)> = Vec::new(); // distance, in the picture, in the simulation
    let mut poses = HashMap::with_capacity(s.poses.len());
    for (i, q) in s.sim.people.iter().enumerate() {
        let d = q.position + DVec3::Z * 0.9 - eye;
        let dist = d.length();
        if dist > FAR {
            continue;
        }
        let Some(&look) = p.look_of.get(&(Arc::as_ptr(&q.ty) as usize, q.variant)) else { continue };
        let visible = dist < 4.0 || d.dot(dir) / dist > cos_half - 0.15;
        let last = s.poses.get(&q.id).copied();
        let pose = match (visible, last) {
            (false, Some(l)) => l, // (nobody sees it move: no work for the renderer)
            _ => {
                let (kind, seat, reach) = match &q.state {
                    State::Pax(x) => (x.pax_state.round().clamp(0.0, 2.0) as u8, x.seat_h, x.reach && x.inside.is_some()),
                    _ => ((q.vel.length() > 0.05) as u8, 0.0, false),
                };
                match kind {
                    2 => POSE_SIT + ((seat / 0.1).round() as i32).clamp(0, SITS - 1),
                    1 if dist > FROZEN => walk_pose(q.id as f32 * 0.61, 4),
                    1 => walk_pose(q.anim.phase, if dist > FEW { 4 } else { WALK }),
                    _ if reach => POSE_REACH,
                    _ => 0,
                }
            }
        };
        poses.insert(q.id, pose);
        if visible && dist < NEAR && s.near_max > 0 {
            near.push((dist, out.people.len(), i));
        }
        out.people.push(Drawn { id: q.id, look, pose, skin: -1, place: q.place, pos: q.position, heading: q.heading, tilt: q.tilt, interior: q.interior });
    }
    s.poses = poses;
    near.sort_by(|a, b| a.0.total_cmp(&b.0));
    near.truncate(s.near_max);
    for (_, at, i) in near {
        let q = &s.sim.people[i];
        let bones = omsi_sim::human::slots_from_omsi(&q.anim.bones(&q.ty.omsi));
        if bones.iter().any(|b| !b.is_finite()) {
            continue;
        }
        let same = s.kept.get(&q.id).is_some_and(|k| k.bones.iter().zip(&bones).all(|(a, b)| a.abs_diff_eq(*b, 1e-5)));
        if !same {
            let mut skin = Vec::with_capacity(p.looks[out.people[at].look as usize].vertices * 6);
            skinned(&q.ty, &bones, out.people[at].pose >= POSE_SIT, &mut skin);
            s.kept.insert(q.id, Kept { bones, skin: Arc::new(skin), turn });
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

/// The picture of the step before the last `oo_people_before`, up to `cap` people. The riders of `bus` (the player's, may be null) stand where it is now, not where the step had it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_picture(p: *mut OoPeople, bus: *mut OoBus, out: *mut OoPerson, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_p(p, 0, |p| {
        let pic = lock(&p.shown).clone();
        let mine = pic.buses.iter().find(|b| b.id == BusId::Player).filter(|_| !bus.is_null());
        let mine = mine.map(|b| (b, DrawnBus::of(unsafe { &(*bus).v }, &b.cabin)));
        let n = pic.people.len().min(cap);
        for (k, q) in pic.people.iter().take(n).enumerate() {
            let (mut pos, mut heading, mut tilt, mut in_bus) = (q.pos, q.heading, Mat4::IDENTITY, 0u64);
            if let Place::Bus(b, local) = q.place {
                tilt = q.tilt;
                in_bus = match b {
                    BusId::Player => u64::MAX,
                    BusId::Ai(id) => id,
                };
                if let (BusId::Player, Some((now, drawn))) = (b, &mine) {
                    (pos, heading, tilt) = now.follow(drawn, local, q.pos, q.heading, q.tilt);
                }
            }
            let at = pos.as_vec3();
            let lo = (pos - at.as_dvec3()).as_vec3();
            let m = Mat4::from_translation(at) * tilt * Mat4::from_rotation_z((-heading).to_radians() as f32);
            let person = OoPerson { id: q.id, look: q.look, pose: q.pose, skin: q.skin, bus: in_bus, lo: lo.to_array(), interior: q.interior, m: m.to_cols_array() };
            unsafe { out.add(k).write(person) };
        }
        n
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
    with_p(p, 0, |p| lock(&p.shown).skins.get(k as usize).map_or(0, |s| put(s, out, cap)))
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
        skinned(&l.ty, &pose_bones(&l.ty, pose), pose >= POSE_SIT, &mut skin);
        let uvs = l.ty.meshes.iter().flat_map(|m| (0..m.data.positions.len()).map(|i| m.data.uvs.get(i).copied().unwrap_or_default()));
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

/// Material `k` of a look: its indices, `[matl_alpha]` and texture file (UTF-8). 0 when there is none.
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
        assert_eq!(walk_pose(1.0, WALK), 7);
        assert_eq!(walk_pose(1.99, WALK), 1);
        assert_eq!(walk_pose(1.0, 4), 7);
        for q in 0..200 {
            let w = walk_pose(q as f32 * 0.01, 4);
            assert!((1..=WALK as i32).contains(&w) && (w - 1) % 3 == 0);
        }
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
}
