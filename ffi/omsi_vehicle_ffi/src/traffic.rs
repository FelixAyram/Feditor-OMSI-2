//! openOMSI's AI road traffic (omsi-sim `TrafficSim`, AGPL-3.0) over a C ABI for the map editor.
//!
//! The editor hands over the lanes of the map it has loaded (its own spline / object paths, in its
//! own world frame, with their `[rule]`s) and the crossings' light programs (read here from their
//! `.sco`); the traffic is openOMSI's: the random car types of the map's `ailists.cfg`
//! (`unsched_vehgroups.txt` groups), each car a full `VehicleInstance` (scripts, animations, paint
//! schemes, coupled trailers) driven by openOMSI's planner - car following, lane changes, junction
//! priority, traffic lights. The population around the camera is a simplified form of openOMSI's
//! app-side `Traffic::populate`: cars appear out of sight within the spawn radius and go when far
//! away or when their way ends.

use std::ffi::{c_char, c_void};
use std::path::{Path, PathBuf};
use std::sync::Arc;

use glam::{DVec2, DVec3};
use omsi_sim::ai_traffic::TrafficSim;
use omsi_sim::ai_traffic::control::Removal;
use omsi_sim::ai_traffic::make_way;
use omsi_sim::ai_traffic::setup::RandomTypes;
use omsi_sim::traffic::{LaneBuilder, LaneKey, LaneKind};
use omsi_sim::{VehicleInstance, VehicleType};

use crate::{cstr, global, guard, say};

#[path = "traffic_reader.rs"]
mod reader;
pub(crate) use reader::train_cars;
#[path = "traffic_life.rs"]
mod life;
#[path = "traffic_smooth.rs"]
pub(crate) mod smooth;
#[path = "traffic_drivers.rs"]
mod drivers;
#[path = "traffic_routines.rs"]
mod routines;
#[path = "traffic_flats.rs"]
mod flats;
#[path = "traffic_strike.rs"]
pub(crate) mod strike;
#[path = "traffic_service.rs"]
mod service;
#[path = "traffic_jolts.rs"]
mod jolts;
#[path = "traffic_audio.rs"]
mod traffic_audio;
#[path = "rail_sound.rs"]
pub(crate) mod rail_sound;
#[path = "wear.rs"]
pub(crate) mod wear;
#[path = "tyre_sound.rs"]
pub(crate) mod tyre_sound;
#[path = "two_wheels.rs"]
mod two_wheels;
#[path = "own_cars.rs"]
pub(crate) mod own_cars;
#[path = "car_lamps.rs"]
pub(crate) mod car_lamps;
#[path = "car_people.rs"]
mod car_people;
#[path = "car_seats.rs"]
mod car_seats;
#[path = "breakdown.rs"]
mod breakdown;
#[path = "fares.rs"]
mod fares;
#[path = "crew.rs"]
mod crew;
#[path = "folk.rs"]
mod folk;
#[path = "people.rs"]
mod people;

pub struct OoTraffic {
    sim: TrafficSim,
    root: PathBuf,
    ground: Option<Arc<dyn Fn(f64, f64) -> Option<f64> + Send + Sync>>,
    rng: u64,
    initial: bool,
    pop_t: f32,
    /// object id -> light program index (its first appearance numbers it)
    light_of_object: std::collections::HashMap<i64, usize>,
    /// the editor's bus as the traffic sees it (front section box), see oo_traffic_set_bus
    player: Option<omsi_sim::ai_traffic::model::PlayerBox>,
    /// the map's timetable buses: the vehicles of its ailists groups with a .hof or a depot
    service_files: Vec<String>,
    /// the one of them whose turn it is, while it is read
    service_next: Option<String>,
    /// what comes from the disk, read on threads of its own (`traffic_reader.rs`)
    reader: reader::Reader,
    /// how putting cars on the road goes, see `populate`
    filling: Filling,
    jolts: jolts::Jolts,
    /// the editor camera's view (direction x y z, vertical fov in degrees, aspect), see oo_traffic_set_view
    view: Option<([f64; 3], f32, f64)>,
    /// cars giving way: (seconds waited, the car it gave way to last, how many have gone by since); see `patience`
    yield_watch: std::collections::HashMap<u64, (f32, u64, u8, f32)>,
    /// cars whose driving was tuned for the mood of the traffic: see `life::before`
    tuned: std::collections::HashSet<u64>,
    /// `[busstop]` objects' platform side (their 6th string: 0 right, 1 the other, 2 both), see oo_traffic_stop_side
    stop_sides: std::collections::HashMap<i64, f32>,
    /// why the last timetable bus could not be placed (oo_traffic_last_error)
    last_err: String,
    /// cars making way for a siren: seconds standing so; and the sirens switched off until a time (a siren
    /// stuck in a full street held every car around it for good)
    make_way_wait: std::collections::HashMap<u64, f32>,
    siren_quiet: std::collections::HashMap<u64, f32>,
    /// parking, double parking, the drivers' mood and the emergency vehicles sent out (`traffic_life.rs`)
    life: life::Life,
    /// the AI vehicles' sounds (`traffic_audio.rs`)
    audio: traffic_audio::TrafficAudio,
    /// motorbikes and bicycles to put among the cars (`two_wheels.rs`)
    two_wheels: two_wheels::Pool,
    /// the editor's own cars (`own_cars.rs`)
    own_cars: own_cars::Pool,
    /// what the timetable buses still have before them (`traffic_service.rs`)
    trips: std::collections::HashMap<u64, service::Trip>,
    trips_look: f32,
    trips_last: u64,
    /// the drivers' traits and nerves (`traffic_drivers.rs`)
    drivers: drivers::Drivers,
    /// what each of them is out for, and the rain (`traffic_routines.rs`)
    routines: routines::Routines,
    /// flat tyres and the help for them (`traffic_flats.rs`)
    flats: flats::Flats,
    /// which vehicles' meshes are due for the next picture (`traffic_smooth.rs`)
    due: smooth::Due,
    /// who was run down in the last step (`traffic_strike.rs`; the people take it), and (vehicle, where, when) of late
    pub(crate) strikes: Vec<strike::Strike>,
    struck: Vec<(u64, DVec3, f32)>,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoLaneDesc {
    pub kind: i32,
    pub width: f32,
    pub speed_limit_kmh: f32,
    pub density: f32,
    pub no_cars: i32,
    pub rule_bus: i32,
    pub rule_trucks: i32,
    pub no_overtaking: i32,
    pub turn: i32,
    pub priority: f32,
    pub source: i32,
    pub tile_x: i32,
    pub tile_y: i32,
    pub id: i64,
    pub path: i32,
    pub reversed: i32,
    pub light_object: i64,
    pub light_index: i32,
    pub n_points: i32,
    /// `[rule] trafficdensity` per AI group (`unsched_vehgroups.txt` index): `n_groups` (group, value)
    /// pairs from pair `group_first` of the groups array, in rule order (the last of a group counts)
    pub n_groups: i32,
    pub group_first: i32,
    /// a spline lane's lateral offset from the spline's middle (m, the .sli path's `lateral`): lanes of one
    /// spline side by side become each other's left / right neighbours (lane changes, a way round a queue)
    pub offset: f32,
    /// the object path's `[crossingproblem]`: its meeting places with the other paths are the whole lanes
    pub crossing_problem: i32,
}

fn next_rng(r: &mut u64) -> u64 {
    *r ^= *r << 13;
    *r ^= *r >> 7;
    *r ^= *r << 17;
    *r
}

/// The map's random car types (openOMSI app `random_types`, simplified: the `[aigroup_2]` groups of
/// `ailists.cfg` that `unsched_vehgroups.txt` names - or its default group - no depots, no trains). Where it names
/// none of them (an OMSI 1 list beside the stock file: the map had no cars at all) the list's own cars drive as the
/// first group it names.
fn random_types(root: &Path, map_dir: &Path) -> RandomTypes {
    let mut types: Vec<(Arc<VehicleType>, f32, LaneKind, usize)> = Vec::new();
    let mut groups: Vec<omsi_map::ailists::UnschedGroup> = Vec::new();
    let mut group_uvg = Vec::new();
    let mut uvg_defaults = Vec::new();
    let unscheduled: Option<Vec<(String, i32)>> = omsi_cfg::CfgFile::read(&map_dir.join("unsched_vehgroups.txt"))
        .ok()
        .map(|f| omsi_map::ailists::parse_unsched_vehgroups(&f).into_iter().map(|(n, c)| (n.trim().to_ascii_lowercase(), c)).collect());
    if let Some(names) = &unscheduled {
        uvg_defaults = names.iter().map(|n| n.1).collect();
    }
    let dens: Vec<omsi_map::ailists::UnschedGroup> = omsi_cfg::CfgFile::read(&map_dir.join("unsched_trafficdens.txt"))
        .ok()
        .map(|f| omsi_map::ailists::parse_unsched_trafficdens(&f))
        .unwrap_or_default();
    let group_curves = !dens.is_empty();
    let lists = match omsi_map::ailists::AiLists::load(&map_dir.join("ailists.cfg")) {
        Ok(l) => l,
        Err(e) => {
            say(1, &format!("traffic: no cars on this map: no ailists.cfg in {}: {e}", map_dir.display()));
            return RandomTypes { types, groups, group_curves, group_uvg, uvg_defaults };
        }
    };
    let drives = |g: &omsi_map::ailists::AiGroup| {
        !g.is_depot && g.hof.is_none() && !g.vehicles.is_empty() && !g.vehicles.iter().any(|v| v.file.to_ascii_lowercase().ends_with(".zug"))
    };
    // the vehicles of a group (a list names the same file more than once: read once)
    let mut read: std::collections::HashMap<String, Option<Arc<VehicleType>>> = Default::default();
    let mut add = |g: &omsi_map::ailists::AiGroup, gidx: usize, types: &mut Vec<(Arc<VehicleType>, f32, LaneKind, usize)>| {
        for v in &g.vehicles {
            let lower = v.file.to_ascii_lowercase();
            // (an OMSI 1 list with a wrong count takes the lines of the next groups for files)
            if !(lower.ends_with(".bus") || lower.ends_with(".ovh")) || lower.contains("trains\\") || lower.contains("trains/") {
                continue;
            }
            let ty = read.entry(lower).or_insert_with(|| {
                let path = omsi_cfg::resolve_path(root, &v.file);
                match VehicleType::load_ai(root, &path) {
                    // (a rider the editor cannot pose: one of its own in his place, or nobody)
                    Ok(t) if !t.def.is_rail() && two_wheels::on_bones(&t.def) => {
                        let own = two_wheels::stand_in(root, &t.def);
                        let by = own.as_ref().and_then(|o| o.def.path.file_name()).map_or("nobody".into(), |n| n.to_string_lossy().into_owned());
                        say(0, &format!("traffic: {} has its rider on bones: {by} in its place", v.file));
                        own.map(Arc::new)
                    }
                    Ok(t) => (!t.def.is_rail() && !matches!(t.def.kind, omsi_vehicle::vehicle::VehicleKind::Other(3))).then(|| Arc::new(t)),
                    Err(e) => {
                        say(1, &format!("traffic: AI vehicle {}: {e}", v.file));
                        None
                    }
                }
            });
            if let Some(t) = ty {
                types.push((t.clone(), v.weight.max(0.0), LaneKind::Street, gidx));
            }
        }
    };
    for (gi, g) in lists.groups.iter().enumerate() {
        if !drives(g) {
            continue;
        }
        let lname = g.name.trim().to_ascii_lowercase();
        let uvg = match &unscheduled {
            Some(names) => match names.iter().position(|n| n.0 == lname) {
                Some(u) => Some(u),
                None => continue,
            },
            None if gi == lists.default_group => None,
            None => continue,
        };
        let gidx = groups.len();
        group_uvg.push(uvg);
        groups.push(dens.iter().find(|d| d.name.trim().eq_ignore_ascii_case(g.name.trim())).cloned().unwrap_or(
            omsi_map::ailists::UnschedGroup { name: g.name.clone(), factor: if group_curves { 0.0 } else { 1.0 }, densities: Vec::new() },
        ));
        add(g, gidx, &mut types);
    }
    // the first of the unscheduled groups: the one that drives everywhere, its share and its curve over the day
    let first = unscheduled.as_ref().and_then(|n| n.first()).map(|n| n.0.clone());
    let curve = |name: &str| -> omsi_map::ailists::UnschedGroup {
        let own = first.as_ref().and_then(|f| dens.iter().find(|d| d.name.trim().eq_ignore_ascii_case(f)));
        match own.or(dens.first()).filter(|d| d.factor > 0.0) {
            Some(d) => omsi_map::ailists::UnschedGroup { name: name.to_string(), ..d.clone() },
            None => omsi_map::ailists::UnschedGroup { name: name.to_string(), factor: 1.0, densities: vec![(0, Vec::new())] },
        }
    };
    if types.is_empty() {
        groups.clear();
        group_uvg.clear();
        let own = lists.groups.get(lists.default_group).filter(|g| drives(g));
        let stand_in: Vec<&omsi_map::ailists::AiGroup> = match own {
            Some(g) => vec![g],
            None => lists.groups.iter().filter(|g| drives(g)).collect(),
        };
        for g in stand_in {
            let gidx = groups.len();
            group_uvg.push(first.as_ref().map(|_| 0));
            groups.push(curve(&g.name));
            add(g, gidx, &mut types);
            say(0, &format!("traffic: unsched_vehgroups.txt names no group of ailists.cfg with cars: its group \"{}\" drives as \"{}\"",
                g.name.trim(), first.as_deref().unwrap_or("the only one")));
        }
    } else if group_curves && !groups.iter().enumerate().any(|(i, g)| g.factor > 0.0 && types.iter().any(|t| t.3 == i)) {
        say(1, "traffic: unsched_trafficdens.txt gives none of the map's groups any cars: the first one's curve for all of them");
        for g in groups.iter_mut() {
            *g = curve(&g.name);
        }
    }
    if types.is_empty() {
        let names: Vec<String> = lists.groups.iter().map(|g| format!("\"{}\" ({} vehicles{})", g.name.trim(), g.vehicles.len().max(g.typgroups.len()), if g.is_depot || g.hof.is_some() { ", depot" } else { "" })).collect();
        say(1, &format!("traffic: no cars on this map: no car of ailists.cfg can be used; its groups: {}", if names.is_empty() { "none".into() } else { names.join(", ") }));
    }
    say(0, &format!("traffic: {} AI vehicle types in {} groups", types.len(), groups.len()));
    RandomTypes { types, groups, group_curves, group_uvg, uvg_defaults }
}

/// The vehicles that serve the map's timetable: its ailists' depot groups' buses.
fn service_files(map_dir: &Path) -> Vec<String> {
    let mut files = Vec::new();
    if let Ok(lists) = omsi_map::ailists::AiLists::load(&map_dir.join("ailists.cfg")) {
        for g in &lists.groups {
            if !(g.is_depot || g.hof.is_some()) {
                continue;
            }
            // (a depot's buses are its [aigroup_depot_typgroup_2] types)
            for f in g.vehicles.iter().map(|v| &v.file).chain(g.typgroups.iter().map(|tg| &tg.file)) {
                if f.to_ascii_lowercase().ends_with(".bus") && !files.contains(f) {
                    files.push(f.clone());
                }
            }
        }
    }
    say(0, &format!("traffic: {} timetable bus types in the map's ailists", files.len()));
    files
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_create(map_dir: *const c_char, target: i32, spawn_radius: f32, left_hand: i32) -> *mut OoTraffic {
    guard(std::ptr::null_mut(), || {
        let Some(g) = global() else {
            say(2, "oo_traffic_create before oo_init");
            return std::ptr::null_mut();
        };
        let Some(dir) = (unsafe { cstr(map_dir) }) else { return std::ptr::null_mut() };
        let dir = PathBuf::from(dir);
        let random = random_types(&g.root, &dir);
        let reader = reader::Reader::new(&g.root, &dir, random.types.iter().map(|t| &t.0));
        // (right before left between unsigned crossing paths: see Network::right_before_left)
        // (the map says which side it drives on; `left_hand` only forces it)
        let left = left_hand != 0 || people::map_drives_left(&dir);
        let net = omsi_sim::traffic::Network { left_hand: left, right_before_left: true, ..Default::default() };
        let mut sim = TrafficSim::assemble(
            &g.root,
            net,
            random,
            Vec::new(),
            Default::default(),
            (Vec::new(), Vec::new()),
            Vec::new(),
            (1.0, 0),
            target.max(0) as usize,
        );
        sim.spawn_radius = spawn_radius.clamp(80.0, 2000.0) as f64;
        sim.no_timetable_buses = true;
        Box::into_raw(Box::new(OoTraffic {
            sim,
            root: g.root.clone(),
            service_files: service_files(&dir),
            service_next: None,
            reader,
            filling: Filling::default(),
            jolts: Default::default(),
            ground: None,
            rng: 0x9E37_79B9_7F4A_7C15,
            initial: true,
            pop_t: 0.0,
            light_of_object: Default::default(),
            player: None,
            view: None,
            yield_watch: Default::default(),
            tuned: Default::default(),
            stop_sides: Default::default(),
            last_err: String::new(),
            make_way_wait: Default::default(),
            siren_quiet: Default::default(),
            life: Default::default(),
            audio: Default::default(),
            two_wheels: Default::default(),
            own_cars: Default::default(),
            trips: Default::default(),
            trips_look: 0.0,
            trips_last: 0,
            drivers: Default::default(),
            routines: Default::default(),
            flats: Default::default(),
            due: Default::default(),
            strikes: Vec::new(),
            struck: Vec::new(),
        }))
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_destroy(t: *mut OoTraffic) {
    if !t.is_null() {
        guard((), || {
            let mut b = unsafe { Box::from_raw(t) };
            // (the AI cars' voices stop with the traffic: Trafico IA off)
            b.audio.stop();
            drop(b);
        });
    }
}

fn with_t<T>(t: *mut OoTraffic, fallback: T, f: impl FnOnce(&mut OoTraffic) -> T) -> T {
    if t.is_null() {
        return fallback;
    }
    guard(fallback, || f(unsafe { &mut *t }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_target(t: *mut OoTraffic, target: i32, spawn_radius: f32) {
    with_t(t, (), |t| {
        t.sim.target = target.max(0) as usize;
        t.sim.spawn_radius = spawn_radius.clamp(80.0, 2000.0) as f64;
    })
}

/// The ground under the AI cars (as oo_set_ground for the bus).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_ground(t: *mut OoTraffic, f: Option<crate::OoGroundFn>, user: *mut c_void) {
    with_t(t, (), |t| {
        t.ground = f.map(|f| {
            let cb = crate::GroundCb { f, user };
            Arc::new(move |x: f64, y: f64| {
                let cb = cb;
                let mut z = 0.0f64;
                if (cb.f)(cb.user, x, y, &mut z) != 0 { Some(z) } else { None }
            }) as Arc<dyn Fn(f64, f64) -> Option<f64> + Send + Sync>
        });
    })
}

/// The light program of crossing object `object_id` (its `.sco`'s `[trafficlight]`s), numbered the
/// first time; returns its index, -1 when the object has none, -2 while it is still being read (ask again).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_light_program(t: *mut OoTraffic, object_id: i64, sco_path: *const c_char) -> i32 {
    let Some(p) = (unsafe { cstr(sco_path) }) else { return -1 };
    with_t(t, -1, |t| {
        if let Some(&i) = t.light_of_object.get(&object_id) {
            return i as i32;
        }
        let c = match t.reader.lights(p) {
            Some(Some(c)) => c,
            Some(None) => return -1,
            None => return -2,
        };
        let idx = t.sim.lights.len();
        t.sim.light_prev.push(vec![-100; c.lights.len()]);
        t.sim.lights.push(c);
        t.sim.controller_of_object.insert(object_id, idx);
        t.light_of_object.insert(object_id, idx);
        idx as i32
    })
}

/// Lanes into the network (linked where they meet, the existing ones keep their indices). `pts`:
/// x, y, z of every lane's points one after the other (`n_points` each).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_add_lanes(t: *mut OoTraffic, lanes: *const OoLaneDesc, n: usize, pts: *const f32, groups: *const f32) -> i32 {
    if lanes.is_null() || pts.is_null() || n == 0 {
        return 0;
    }
    with_t(t, 0, |t| {
        let descs = unsafe { std::slice::from_raw_parts(lanes, n) };
        let total: usize = descs.iter().map(|d| d.n_points.max(0) as usize).sum();
        let all = unsafe { std::slice::from_raw_parts(pts, total * 3) };
        let mut at = 0usize;
        let mut new = Vec::with_capacity(n);
        for d in descs {
            let np = d.n_points.max(0) as usize;
            let p: Vec<DVec3> = (0..np).map(|k| DVec3::new(all[(at + k) * 3] as f64, all[(at + k) * 3 + 1] as f64, all[(at + k) * 3 + 2] as f64)).collect();
            at += np;
            if p.len() < 2 {
                continue;
            }
            let kind = LaneKind::from_code(d.kind);
            let mut l = LaneBuilder::polyline(p, kind, if d.width > 0.1 { d.width } else { 3.0 });
            if d.speed_limit_kmh > 0.0 {
                l.speed_limit_kmh = d.speed_limit_kmh;
            }
            l.density = d.density.max(0.0);
            if d.n_groups > 0 && !groups.is_null() && d.group_first >= 0 {
                let g = unsafe { std::slice::from_raw_parts(groups.add(d.group_first as usize * 2), d.n_groups as usize * 2) };
                l.group_density = g.chunks(2).map(|c| (c[0].max(0.0) as u16, c[1])).collect();
            }
            l.no_cars = d.no_cars != 0;
            l.rule_bus = d.rule_bus != 0;
            l.rule_trucks = d.rule_trucks != 0;
            l.no_overtaking = d.no_overtaking != 0;
            l.turn = d.turn;
            // a turn of a crossing nobody gave a limit: 30 km/h at most, the bend itself asks for less
            if d.source == 2 && d.speed_limit_kmh <= 0.0 && l.points.len() > 2 && l.kind == LaneKind::Street {
                let n = l.points.len();
                let (a, b) = (l.points[1] - l.points[0], l.points[n - 1] - l.points[n - 2]);
                let (la, lb) = (a.x.hypot(a.y), b.x.hypot(b.y));
                if la > 1e-3 && lb > 1e-3 && (a.x * b.x + a.y * b.y) / (la * lb) < 0.8 {
                    l.speed_limit_kmh = l.speed_limit_kmh.min(30.0);
                }
            }
            if d.priority >= 0.0 {
                l.priority = d.priority;
            }
            l.source = d.source.max(0) as u32;
            l.offset = d.offset;
            l.crossing_problem = d.crossing_problem != 0;
            l.key = Some(LaneKey { tile: (d.tile_x, d.tile_y), id: d.id, path: d.path.max(0) as u16 });
            l.reversed = d.reversed != 0;
            if d.light_object >= 0 && d.light_index >= 0 {
                if let Some(&c) = t.light_of_object.get(&d.light_object) {
                    l.traffic_light = Some((c, d.light_index as usize));
                }
            }
            new.push(l);
        }
        let added = t.sim.net.extend(new, omsi_sim::traffic::LINK_TOLERANCE);
        let count = added.len();
        t.sim.set_spawn_densities(added);
        t.sim.lanes_generation += 1;
        count as i32
    })
}

/// The editor changed (or deleted) a spline / object whose lanes went over: its lanes leave the network
/// so that the new ones (oo_traffic_add_lanes) take their place. Lane indices stay valid for everything
/// that holds them (routes, junctions, light paths): a retired lane is unlinked, closed to traffic and moved
/// out of the way (no join, no nearest-lane hit), and the cars using it are taken off. `source`: 1 spline,
/// 2 object. Returns the number of lanes retired.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_retire_owner(t: *mut OoTraffic, id: i64, source: i32) -> i32 {
    with_t(t, 0, |t| {
        let net = &mut t.sim.net;
        let gone: Vec<usize> = net
            .lanes
            .iter()
            .enumerate()
            .filter(|(_, l)| l.source == source.max(0) as u32 && l.key.is_some_and(|k| k.id == id) && !l.points.is_empty() && l.points[0].z > -50_000.0)
            .map(|(i, _)| i)
            .collect();
        if gone.is_empty() {
            return 0;
        }
        let set: std::collections::HashSet<usize> = gone.iter().copied().collect();
        for l in net.lanes.iter_mut() {
            l.next.retain(|n| !set.contains(n));
            if l.left.is_some_and(|x| set.contains(&x)) {
                l.left = None;
            }
            if l.right.is_some_and(|x| set.contains(&x)) {
                l.right = None;
            }
        }
        for p in net.prev.iter_mut() {
            p.retain(|n| !set.contains(n));
        }
        for c in net.conflicts.iter_mut() {
            c.retain(|n| !set.contains(n));
        }
        for c in net.crossings.iter_mut() {
            c.retain(|x| !set.contains(&x.other));
        }
        for w in net.walks.iter_mut() {
            w.retain(|x| !set.contains(&x.0));
        }
        for list in net.by_key.values_mut() {
            list.retain(|n| !set.contains(n));
        }
        for list in net.grid.values_mut() {
            list.retain(|n| !set.contains(n));
        }
        for list in net.start_grid.values_mut() {
            list.retain(|n| !set.contains(n));
        }
        for &i in &gone {
            if let Some(p) = net.prev.get_mut(i) {
                p.clear();
            }
            if let Some(c) = net.conflicts.get_mut(i) {
                c.clear();
            }
            if let Some(c) = net.crossings.get_mut(i) {
                c.clear();
            }
            if let Some(w) = net.walks.get_mut(i) {
                w.clear();
            }
            if let Some(r) = net.reach.get_mut(i) {
                *r = 0.0;
            }
            let l = &mut net.lanes[i];
            l.next.clear();
            l.left = None;
            l.right = None;
            l.density = 0.0;
            l.group_density.clear();
            l.no_cars = true;
            l.traffic_light = None;
            if l.kind == LaneKind::Sidewalk {
                l.kind = LaneKind::Air; // (no pavement any more: `people::pavements` sees it)
            }
            for p in l.points.iter_mut() {
                p.z -= 100_000.0;
            }
        }
        // the cars on (or planning to take) a retired lane leave the road; a dormant one on it is forgotten
        let uses = |s: &omsi_sim::traffic::AiState| -> bool {
            set.contains(&s.lane)
                || s.prev_lane.is_some_and(|x| set.contains(&x))
                || s.planned_next.is_some_and(|x| set.contains(&x))
                || s.ahead.iter().any(|x| set.contains(x))
                || s.change_plan.iter().any(|x| set.contains(x))
                || s.route.iter().any(|x| set.contains(x))
                || s.change.as_ref().is_some_and(|c| set.contains(&c.to))
        };
        let mut i = 0;
        while i < t.sim.cars.len() {
            if uses(&t.sim.cars[i].state) {
                let _ = t.sim.take_off(i, Removal::InvalidRoute);
            } else {
                i += 1;
            }
        }
        t.sim.dormant.retain(|d| !set.contains(&d.lane));
        for &i in &gone {
            t.sim.parked.remove(&i);
        }
        t.sim.lanes_generation += 1;
        gone.len() as i32
    })
}

/// How putting cars on the road goes, and why the places tried since the last word on it would not do.
#[derive(Default)]
struct Filling {
    /// When the first lanes were there (traffic time, s), and since when half the cars wanted and more are missing.
    began: Option<f32>,
    short: Option<f32>,
    said: Option<f32>,
    /// They have all been there once.
    full: bool,
    /// Far from the number wanted: the next ones soon.
    behind: bool,
    /// Lanes near, and those of them cars may appear on.
    lanes: usize,
    open: usize,
    /// Why the others are not for cars: no street, no traffic wanted, too short, closed to cars.
    shut: [usize; 4],
    /// How far off they appear now (m).
    radius: f64,
    far: u32,
    seen: u32,
    crossing: u32,
    no_type: u32,
    no_room: u32,
    reading: u32,
}

/// Seconds after the first lanes during which cars may still appear in the picture: the map comes up piece by
/// piece, and the first piece had room for one car in five minutes (Hamburg Linie 20).
const FIRST_CARS: f32 = 8.0;

/// Says in the log how long the cars took, or why they are missing: 10 s on, then every minute.
fn filling_word(t: &mut OoTraffic, target: usize) {
    let (now, have) = (t.sim.time, t.sim.cars.len());
    let f = &mut t.filling;
    if !f.full && target > 0 && have * 10 >= target * 9 {
        f.full = true;
        say(0, &format!("traffic: {have} of {target} cars on the road {:.0} s after the first lanes", now - f.began.unwrap_or(now)));
    }
    if have * 2 >= target {
        f.short = None;
        return;
    }
    let since = *f.short.get_or_insert(now);
    if now - since < 10.0 || f.said.is_some_and(|s| now - s < 60.0) {
        return;
    }
    f.said = Some(now);
    say(1, &format!(
        "traffic: only {have} of {target} cars for {:.0} s: {} lanes near, {} of them for cars ({} no street, {} without traffic, {} too short, {} closed to cars); places tried up to {:.0} m: {} too far, {} in view or too near, {} on a crossing, {} where no group of vehicles drives now (unsched_trafficdens.txt, [rule] trafficdensity), {} taken; {} times a vehicle was still being read",
        now - since, f.lanes, f.open, f.shut[0], f.shut[1], f.shut[2], f.shut[3], f.radius, f.far, f.seen, f.crossing, f.no_type, f.no_room, f.reading
    ));
    (f.far, f.seen, f.crossing, f.no_type, f.no_room, f.reading) = (0, 0, 0, 0, 0, 0);
}

/// Would a car that appears at `to` (from the eye, which looks along `ahead`) be seen doing it: ahead of the camera
/// within its view, except far off, or close by. (`world`: the first ones, the world as it loads.)
fn seen_coming(to: DVec2, ahead: DVec2, world: bool) -> bool {
    let d = to.length();
    if world { d < 25.0 } else { d < 70.0 || (d < 260.0 && to.normalize_or_zero().dot(ahead) > 0.35) }
}

/// May a car appear `s` metres along lane `i`: not where the other lanes or the footpaths of its junction cross it or
/// run into it, nor between them and its light. (Of the junctions no lane at all was used before; whole streets of
/// Hamburg are one junction object.)
fn clear_of_crossings(net: &omsi_sim::traffic::Network, i: usize, s: f32) -> bool {
    let light = net.lanes[i].traffic_light.is_some();
    net.crossings.get(i).is_none_or(|c| c.iter().all(|x| s > x.at + x.after + 6.0 || (!light && s < x.at - x.before - 9.0)))
        && net.walks.get(i).is_none_or(|w| w.iter().all(|x| s > x.1 + 5.0 || (!light && s < x.1 - 9.0)))
        && !(light && s < 10.0)
}

/// Cars `populate` took off for being too far away, and for being done where nobody looks (for the log).
static LEFT: [std::sync::atomic::AtomicU64; 2] = [const { std::sync::atomic::AtomicU64::new(0) }; 2];

/// Keep the population around (cx, cy, cz): cars out of range go; new ones appear out of sight.
fn populate(t: &mut OoTraffic, center: DVec3, forward: DVec3) {
    let far = t.sim.spawn_radius * 1.6;
    let f2 = glam::DVec2::new(forward.x, forward.y).normalize_or_zero();
    let mut i = 0;
    while i < t.sim.cars.len() {
        let c = &t.sim.cars[i];
        let p = c.vehicle.position;
        let to = glam::DVec2::new(p.x - center.x, p.y - center.y);
        let d = to.length();
        let lane_next_empty = t.sim.net.lanes.get(c.state.lane).map(|l| l.next.is_empty()).unwrap_or(true);
        let at_end = c.gone && c.stopped > 0.5 && c.state.route.is_empty() && lane_next_empty;
        let out_of_view = d > 60.0 && to.normalize_or_zero().dot(f2) < 0.2;
        // (a car whose way ends - the end of the lanes handed over so far - waits where it is for the next
        //  lanes; it goes only once nobody sees it, never in plain view)
        // (a timetable bus stays while it serves its trip: it goes once the trip is done and nobody sees it; not before
        //  the editor, which looks every 2 s, had the time to give it its tour's next one, nor with anybody aboard)
        let service = c.bus.is_some();
        let remove = if service {
            (c.bus.as_ref().is_some_and(|b| b.trip_done() && b.phase_t > 7.0) && out_of_view && t.sim.bus_loads.get(&c.id).is_none_or(|l| *l <= 0.0)) || d > far * 3.0
        } else {
            d > far || ((at_end || c.gone) && out_of_view) || (c.stopped > 240.0 && out_of_view)
        };
        if remove {
            LEFT[usize::from(d <= far)].fetch_add(1, std::sync::atomic::Ordering::Relaxed);
            let _ = t.sim.take_off(i, Removal::Finished);
        } else {
            i += 1;
        }
    }
    // the map's traffic at this hour (unsched_trafficdens.txt curves per group, or global.cfg's curve): the
    // cars wanted are the editor's number times that, never under 15 % of it
    let dens_now = t.sim.street_density();
    let target = if dens_now.is_finite() && dens_now > 0.0 {
        ((t.sim.target as f32) * dens_now.clamp(0.15, 2.0)).round() as usize
    } else {
        t.sim.target
    };
    let target = target + life::extra(t);
    t.life.wanted = target;
    t.filling.behind = false;
    if t.sim.types.is_empty() {
        return; // (random_types has said why)
    }
    if own_cars::waits(t) {
        return;
    }
    if t.sim.cars.len() >= target {
        t.initial &= target == 0;
        filling_word(t, target);
        return;
    }
    // the lanes cars may appear on, each as likely as metres of it times its [rule] trafficdensity (openOMSI
    // population.rs): by lanes, the short ones of the junctions drew most of the tries
    // (none of them anywhere out of sight: from further off, where they still are not taken away)
    let (mut open, mut sum): (Vec<(usize, f32)>, f32) = (Vec::new(), 0.0);
    for radius in [t.sim.spawn_radius, t.sim.spawn_radius * 1.5] {
        let near = t.sim.net.lanes_starting_near(center, radius);
        (open, sum) = (Vec::with_capacity(near.len()), 0.0);
        let (mut shut, mut room) = ([0; 4], false);
        for &i in &near {
            let l = &t.sim.net.lanes[i];
            let no = [l.kind != LaneKind::Street, l.density <= 0.0, l.length() < 8.0, l.no_cars && !l.rule_bus && !l.rule_trucks];
            if let Some(k) = no.iter().position(|n| *n) {
                shut[k] += 1;
                continue;
            }
            // (one whose way ends just ahead, only now and then)
            let on = if t.sim.net.reach.get(i).is_some_and(|r| *r < 120.0) { 0.2 } else { 1.0 };
            sum += l.length() * l.density.clamp(0.05, 4.0) * on;
            open.push((i, sum));
            room = room || [0.1, 0.5, 0.9].iter().any(|k| {
                let to = (l.at(l.length() * k).0 - center).truncate();
                to.length() <= radius && !seen_coming(to, f2, t.initial)
            });
        }
        (t.filling.lanes, t.filling.shut, t.filling.radius) = (near.len(), shut, radius);
        if room {
            break;
        }
    }
    t.filling.open = open.len();
    if open.is_empty() {
        filling_word(t, target);
        return;
    }
    let first = t.filling.began.is_none();
    let began = *t.filling.began.get_or_insert(t.sim.time);
    // the first cars at once, the world as it loads; then a few at a time, more of them while many are missing, and
    // never more than a few milliseconds of one step
    let missing = target - t.sim.cars.len();
    t.filling.behind = missing * 4 > target;
    let (budget, most_ms) = if first { (40, 20) } else if t.filling.behind { (8, 4) } else { (3, 4) };
    let clock = std::time::Instant::now();
    let mut spawned = 0;
    for _ in 0..(budget * 24) {
        if t.sim.cars.len() >= target || spawned >= budget || clock.elapsed().as_millis() >= most_ms {
            break;
        }
        let x = (next_rng(&mut t.rng) % 1_000_000) as f32 / 1_000_000.0 * sum;
        let li = open[open.partition_point(|c| c.1 <= x).min(open.len() - 1)].0;
        let len = t.sim.net.lanes[li].length();
        let s = ((next_rng(&mut t.rng) % 10_000) as f32 / 10_000.0) * (len - 4.0).max(0.0) + 2.0;
        let (pos, heading) = t.sim.net.lanes[li].at(s);
        let to = glam::DVec2::new(pos.x - center.x, pos.y - center.y);
        let d = to.length();
        if d > t.filling.radius {
            t.filling.far += 1;
            continue;
        }
        if seen_coming(to, f2, t.initial) {
            t.filling.seen += 1;
            continue;
        }
        if !clear_of_crossings(&t.sim.net, li, s) {
            t.filling.crossing += 1;
            continue;
        }
        // the type as openOMSI picks it (density.rs pick_type): only the vehicles the lane is open to ([rule]
        // trucks / buses / no_cars, Lane::allows - Omsi.exe 0x71d714), of the groups the lane carries
        // ([rule] trafficdensity per unsched_vehgroups.txt group) as much as each group makes at this hour
        // (unsched_trafficdens.txt). By weight alone, trucks came out on every street and in yards.
        let ty = match two_wheels::pick(t, li) {
            Some(ty) => ty,
            None => match t.sim.pick_type(LaneKind::Street, Some(li)) {
                Some(ty) => own_cars::instead(t, li, ty),
                None => {
                    t.filling.no_type += 1;
                    continue;
                }
            },
        };
        if !t.sim.spawn_clear(&ty, pos, heading as f64) || !t.sim.spawn_gap(pos) {
            t.filling.no_room += 1;
            continue;
        }
        // (its rear section is read on a thread of its own: another one takes its place meanwhile)
        let Some(parts) = t.reader.parts(&ty) else {
            t.filling.reading += 1;
            continue;
        };
        let seed = next_rng(&mut t.rng);
        let scheme = if ty.paint_schemes.is_empty() { None } else { own_cars::scheme(&t.sim, &ty, seed >> 8) };
        let vehicle = life::new_vehicle(t, &ty, scheme, &parts);
        t.sim.place_car(vehicle, LaneKind::Street, li, s, ty, seed, scheme, None, None, None);
        spawned += 1;
    }
    if t.sim.cars.len() >= target || t.sim.time - began > FIRST_CARS {
        t.initial = false;
    }
    filling_word(t, target);
}

/// One step of the traffic (dt seconds) seen from the camera; `player` (may be null): the bus as
/// centre x, y, z, heading (deg), half length, half width, speed (m/s).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tick(t: *mut OoTraffic, dt: f32, cx: f64, cy: f64, cz: f64, fx: f64, fy: f64, player: *const f64, day_hour: f32) {
    with_t(t, (), |t| {
        let dt = dt.clamp(0.0, 0.1);
        let center = DVec3::new(cx, cy, cz);
        let fwd = DVec3::new(fx, fy, 0.0).normalize_or(DVec3::Y);
        t.sim.camera = Some(center);
        // openOMSI's viewer: a car out of the picture (and beyond the mirrors' and shadows' reach) runs its
        // script a few times a second instead of every step and leaves its animations (set_visibility)
        if let Some((d, fov, aspect)) = t.view {
            let f = DVec3::new(d[0], d[1], d[2]);
            t.sim.viewer = Some(omsi_sim::ai_traffic::viewer::Viewer::from_camera(center, if f.length() > 1e-6 { f } else { fwd }, fov * 1.25, 3000.0, aspect, 3000.0));
        }
        t.sim.day_time = (day_hour.clamp(0.0, 24.0) as f64) * 3600.0;
        t.pop_t += dt;
        let every = if t.filling.behind { 0.1 } else { 0.25 };
        if t.filling.began.is_none() || t.pop_t >= every {
            t.pop_t = 0.0;
            populate(t, center, fwd);
        }
        let pb = if player.is_null() {
            t.player
        } else {
            let p = unsafe { std::slice::from_raw_parts(player, 7) };
            Some((DVec3::new(p[0], p[1], p[2]), p[3], p[4] as f32, p[5] as f32, p[6] as f32))
        };
        life::before(t, center, fwd);
        two_wheels::detail(t, center);
        own_cars::step(t, center, dt);
        // (the open doors of parked cars: whoever comes goes round them, `ai_traffic::doors`)
        let open: Vec<_> = own_cars::door_boxes(t).iter().map(|d| (d.car, d.center.extend(d.z0), d.fwd, d.half_len, d.half_w)).collect();
        t.sim.set_doors(open);
        jolts::before(t);
        t.sim.tick(dt, pb);
        jolts::after(t, dt);
        strike::look(t);
        patience(t, dt);
        drivers::nerves(t, dt);
        routines::step(t, dt);
        flats::step(t, center, fwd, dt);
        standing(t);
        life::unjam(t, dt);
        service::carry_on(t, dt);
        release_done_buses(t);
        traffic_audio::update(t, center, dt);
    })
}

/// FEDITOR_AI_STILL=1 (test): every 10 s, who has stood in the street for over 12 s, and why.
pub(crate) fn still_on() -> bool {
    static ON: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
    *ON.get_or_init(|| std::env::var_os("FEDITOR_AI_STILL").is_some())
}

fn standing(t: &mut OoTraffic) {
    static NEXT: std::sync::Mutex<f32> = std::sync::Mutex::new(0.0);
    if !still_on() {
        return;
    }
    let mut next = NEXT.lock().unwrap();
    if t.sim.time < *next {
        return;
    }
    *next = t.sim.time + 10.0;
    let (mut all, mut light, mut still) = (0, 0, 0);
    for c in &t.sim.cars {
        if c.curb.is_some() || c.is_rail() {
            continue;
        }
        all += 1;
        if c.stopped < 12.0 {
            continue;
        }
        if c.light_hold {
            light += 1;
            continue;
        }
        still += 1;
        let p = c.vehicle.position;
        eprintln!("STILL {} {:.0}s why {:?} yield {} to {:?} waits {:?} lead {:?} lane {} s {:.0}/{:.0} at {:.0},{:.0} bus {} exit_wait {} hold {:?} jw {}", c.id, c.stopped, c.why, c.yielding, c.yield_to, c.waits_on, c.lead_info, c.state.lane, c.state.s, t.sim.net.lanes.get(c.state.lane).map_or(0.0, |l| l.length()), p.x, p.y, c.bus.is_some(), c.exit_wait, c.holds, c.junction_why);
    }
    eprintln!("STILL sum t {:.0} cars {all} at_light {light} still {still}", t.sim.time);
}

/// A driver giving way takes his turn either after 2.5 to 8 s or after 1 to 3 cars have gone by (one rule or the
/// other, by driver): openOMSI's deadlock pass (`yield_pass`) - the right of way stops holding him for a
/// while; bodies in the way, people, lights and a full exit still do, so nobody is driven into anybody.
/// The cars he waits for that stand themselves give up their claims on the junction with it (a circle of drivers
/// each waiting for the other's claim never broke: one stood 63 s). 12 s of giving way in all (the passes that did
/// not get him going count on) is the limit for every driver not held by a light: then he is let go again every few
/// seconds until he moves.
fn patience(t: &mut OoTraffic, dt: f32) {
    use omsi_sim::ai_traffic::deadlock::Hold;
    const CAP: f32 = 12.0;
    const PASS: f32 = 6.0;
    let now = t.sim.time;
    let mut seen = std::collections::HashSet::new();
    let mut release: Vec<u64> = Vec::new();
    for c in &mut t.sim.cars {
        // (never at a light: the lights decide there, and a pass does not take a car through a red anyway)
        let standing = c.vehicle.physics.speed.abs() < 1.0;
        let giving_way = (c.yielding || c.why.0 == "yield" || c.why.0 == "merge") && !c.light_hold && standing;
        if !giving_way {
            continue;
        }
        seen.insert(c.id);
        // (seconds giving way, the car it gave way to last, how many went by since, when it was last let go)
        let e = t.yield_watch.entry(c.id).or_insert((0.0, 0, 0, f32::MIN));
        e.0 += dt;
        let other = c.yield_to.or(c.waits_on).unwrap_or(0);
        if other != 0 && other != e.1 {
            if e.1 != 0 {
                e.2 = e.2.saturating_add(1); // (the one it waited for went by: the next one holds it now)
            }
            e.1 = other;
        }
        if c.yield_pass > now {
            continue; // (a pass is running)
        }
        // one rule per driver, by its id: half of them take their turn after some seconds of giving way, the other
        // half once 1 to 3 cars have gone by - how long and how many, by who they are (`drivers::gives_way`)
        let h = c.id.wrapping_mul(0x9E37_79B9_7F4A_7C15) >> 33;
        let by_time = h % 2 == 0;
        let (wait, need) = drivers::gives_way(&crate::traits::Traits::driver(c.seed));
        let turn = if by_time { e.0 > wait } else { e.2 >= need };
        let first = e.3 == f32::MIN;
        let stuck = e.0 > CAP && now - e.3 > PASS;
        if (turn && first) || stuck {
            c.yield_pass = now + PASS;
            e.3 = now;
            {
                for (o, why) in &c.holds {
                    if !matches!(why, Hold::Body) {
                        release.push(*o);
                    }
                }
                if let Some(o) = c.yield_to.or(c.waits_on) {
                    release.push(o);
                }
            }
        }
    }
    if !release.is_empty() {
        for c in &mut t.sim.cars {
            // (only of one that stands and is not at a light: a car rolling through keeps its way)
            if release.contains(&c.id) && c.vehicle.physics.speed.abs() < 0.5 && !c.light_hold {
                c.reserved.clear();
                c.exit_claim = None;
            }
        }
    }
    t.yield_watch.retain(|id, _| seen.contains(id));
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_lane_count(t: *mut OoTraffic) -> i32 {
    with_t(t, 0, |t| t.sim.net.lanes.len() as i32)
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_count(t: *mut OoTraffic) -> i32 {
    with_t(t, 0, |t| t.sim.cars.len() as i32)
}

/// Car i: its id (stable while it lives) and how many meshes its train has (front + coupled parts).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car(t: *mut OoTraffic, i: i32, id: *mut u64, mesh_count: *mut i32) -> i32 {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        if !id.is_null() {
            unsafe { *id = c.id };
        }
        if !mesh_count.is_null() {
            let n = c.vehicle.ty.meshes.len() + c.vehicle.trailers.iter().map(|p| p.ty.meshes.len()).sum::<usize>();
            unsafe { *mesh_count = n as i32 };
        }
        1
    })
}

fn car_mesh(v: &VehicleInstance, k: usize) -> Option<(Option<usize>, usize)> {
    let n0 = v.ty.meshes.len();
    if k < n0 {
        return Some((None, k));
    }
    let mut r = k - n0;
    for (ti, p) in v.trailers.iter().enumerate() {
        if r < p.ty.meshes.len() {
            return Some((Some(ti), r));
        }
        r -= p.ty.meshes.len();
    }
    None
}

/// The .bus / .ovh file of mesh k's part of car i (UTF-8): the editor loads that part's model once.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_part_file(t: *mut OoTraffic, i: i32, k: i32, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let Some((part, _)) = car_mesh(&c.vehicle, k.max(0) as usize) else { return 0 };
        let ty = match part {
            None => &c.vehicle.ty,
            Some(p) => &c.vehicle.trailers[p].ty,
        };
        crate::write_cstr(&ty.def.path.to_string_lossy(), buf, cap)
    })
}

/// Which part of car i mesh k is of: 0 the vehicle in front, 1.. its trailers, -1 no such mesh.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_mesh_part(t: *mut OoTraffic, i: i32, k: i32) -> i32 {
    with_t(t, -1, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return -1 };
        car_mesh(&c.vehicle, k.max(0) as usize).map_or(-1, |(part, _)| part.map_or(0, |p| p as i32 + 1))
    })
}

/// Car i's trailers, five floats each: x, y, z and the way it points (x, y). At most `cap`; returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_tail(t: *mut OoTraffic, i: i32, out: *mut f32, cap: i32) -> i32 {
    if out.is_null() || cap <= 0 {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let n = c.vehicle.trailers.len().min(cap as usize);
        for (k, p) in c.vehicle.trailers.iter().take(n).enumerate() {
            let (at, h) = (p.position.as_vec3(), p.heading.to_radians());
            let v = [at.x, at.y, at.z, h.sin() as f32, h.cos() as f32];
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out.add(k * 5), 5) };
        }
        n as i32
    })
}

/// Car i's body and each of its trailers in the world, 16 floats each (as `oo_traffic_car_body`), `cap` of them at most;
/// how many. What `oo_traffic_car_mesh_local` is relative to.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_parts(t: *mut OoTraffic, i: i32, out: *mut f32, cap: i32) -> i32 {
    if out.is_null() || cap <= 0 {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let v = &c.vehicle;
        let all = std::iter::once(v.world_transform()).chain(v.trailers.iter().map(|p| p.world_transform()));
        let mut n = 0;
        for m in all.take(cap as usize) {
            unsafe { std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out.add(n * 16), 16) };
            n += 1;
        }
        n as i32
    })
}

/// Mesh k of car i in the frame of its part (`oo_traffic_car_mesh_part`): 0 none, 1 shown, 2 hidden.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_mesh_local(t: *mut OoTraffic, i: i32, k: i32, out16: *mut f32) -> i32 {
    if out16.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let v = &c.vehicle;
        let Some((part, m)) = car_mesh(v, k.max(0) as usize) else { return 0 };
        let (mat, ty) = match part {
            None => (v.body_rotation().transpose() * v.mesh_local_transform(m), &v.ty),
            Some(p) => (v.trailers[p].body_rotation().transpose() * v.trailers[p].mesh_local_transform(m), &v.trailers[p].ty),
        };
        unsafe { std::ptr::copy_nonoverlapping(mat.to_cols_array().as_ptr(), out16, 16) };
        let vis = ty.meshes.get(m).and_then(|me| ty.model.meshes.get(me.def_index)).and_then(|d| d.visible_by(|n| v.var(n))).unwrap_or(true);
        if vis { 1 } else { 2 }
    })
}

/// Whether vehicle `id`'s meshes are to be worked out in this step, the `turn`th: `away` m from the eye, within `near_m`
/// every time, further off down to every `every`th, not `seen` hardly ever (`close`: a mirror or its shadow may show it).
#[unsafe(no_mangle)]
#[allow(clippy::too_many_arguments)]
pub extern "C" fn oo_traffic_meshes_due(t: *mut OoTraffic, id: u64, turn: u32, away: f32, near_m: f32, every: u32, seen: i32, close: i32) -> i32 {
    with_t(t, 1, |t| {
        if turn % 1024 == 0 && id == t.sim.cars.first().map_or(0, |c| c.id) {
            let on: std::collections::HashSet<u64> = t.sim.cars.iter().map(|c| c.id).collect();
            t.due.keep(|id| on.contains(&id));
        }
        t.due.ask(id, turn, away, near_m, every, seen != 0, close != 0) as i32
    })
}

/// Mesh k's .o3d file of car i (UTF-8).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_mesh_file(t: *mut OoTraffic, i: i32, k: i32, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let Some((part, m)) = car_mesh(&c.vehicle, k.max(0) as usize) else { return 0 };
        let ty = match part {
            None => &c.vehicle.ty,
            Some(p) => &c.vehicle.trailers[p].ty,
        };
        match ty.meshes.get(m) {
            Some(me) => crate::write_cstr(&me.file.to_string_lossy(), buf, cap),
            None => 0,
        }
    })
}

/// Mesh k of car i in the world (DirectXMath row-vector matrix, row-major) and whether it shows.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_mesh_world(t: *mut OoTraffic, i: i32, k: i32, out16: *mut f32) -> i32 {
    if out16.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let v = &c.vehicle;
        let Some((part, m)) = car_mesh(v, k.max(0) as usize) else { return 0 };
        let (mat, ty) = match part {
            None => (glam::Mat4::from_translation(v.position.as_vec3()) * v.mesh_local_transform(m), &v.ty),
            Some(p) => {
                let tp = &v.trailers[p];
                (glam::Mat4::from_translation(tp.position.as_vec3()) * tp.mesh_local_transform(m), &tp.ty)
            }
        };
        unsafe { std::ptr::copy_nonoverlapping(mat.to_cols_array().as_ptr(), out16, 16) };
        let vis = ty.meshes.get(m).and_then(|me| ty.model.meshes.get(me.def_index)).and_then(|d| d.visible_by(|n| v.var(n))).unwrap_or(true);
        if vis { 1 } else { 2 }
    })
}

/// A line of statistics: cars, lanes, light programs, and how many wait at a red light.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_stats(t: *mut OoTraffic, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        // (why cars left the road, since the start: the street ended, too far away, done and unseen, their lanes were
        //  replaced, all the rest - jams, the player's bus, the editor)
        let [far, done] = [0, 1].map(|k| LEFT[k].load(std::sync::atomic::Ordering::Relaxed));
        let (ran_out, lanes) = (t.sim.ran_out, t.sim.removals[Removal::InvalidRoute as usize]);
        let rest = t.sim.removals.iter().sum::<u64>().saturating_sub(ran_out + lanes + far + done);
        let s = format!(
            "cars={} wanted={} lanes={} lights={} held_at_red={} types={} left_end={ran_out} left_far={far} left_done={done} left_lanes={lanes} left_rest={rest}",
            t.sim.cars.len(),
            t.life.wanted,
            t.sim.net.lanes.len(),
            t.sim.lights.len(),
            t.sim.held_at_red,
            t.sim.types.len()
        );
        crate::write_cstr(&s, buf, cap)
    })
}

/// The editor's bus for the traffic: its front section's `[boundingbox]` as the player's box and every
/// coupled section's as an obstacle of its own (openOMSI app `own_outlines`: seeing only the front, the
/// traffic drove into the back of a turning articulated bus). Null: no bus. Call before each tick.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_bus(t: *mut OoTraffic, bus: *mut crate::OoBus) {
    with_t(t, (), |t| {
        t.sim.others.retain(|o| o.0 < 0xFFFF_0000);
        t.player = None;
        (t.sim.makes_room.bus, t.sim.makes_room.horn, t.sim.makes_room.backs) = (None, false, false);
        if bus.is_null() {
            return;
        }
        let b = unsafe { &*bus };
        let v = &b.v;
        // how it turns, for those in the way of its nose and its tail (openOMSI ai_traffic make_way.rs), and its
        // horn: its script's own variable, else the key held down
        (t.sim.makes_room.bus, t.sim.makes_room.horn) = (turning(v), v.var("cockpit_hupe").unwrap_or(0.0) > 0.5 || b.held.iter().any(|h| is_horn(h)));
        // in reverse: its lamp for that, or the gear itself
        t.sim.makes_room.backs = v.var("lights_rueckfahr").is_some_and(|x| x > 0.5) || v.var("antrieb_getr_aktugang").is_some_and(|x| x < -0.5);
        let speed = v.physics.speed;
        let bb = v.ty.def.bounding_box.unwrap_or([2.5, 11.0, 3.0, 0.0, 0.0, 1.5]);
        t.player = Some(omsi_sim::ai_traffic::light_paths::box_outline(v.position, v.heading, bb, speed));
        // its indicators: a bus at its stop signalling towards the road is let out by the cars coming up behind
        // (openOMSI obstacles.rs letting_out, as OMSI's traffic lets a bus leave) - never set, nobody let it out
        t.sim.player_blinker = indicator(v);
        // (the car on his hook goes with him)
        let hung: Vec<_> = t.sim.cars.iter().filter(|c| c.tow.is_some_and(|w| w.by == omsi_sim::ai_traffic::tow::Puller::Player)).map(|c| {
            let bb = c.vehicle.ty.def.bounding_box.unwrap_or([1.8, 4.5, 1.5, 0.0, 0.0, 0.7]);
            omsi_sim::ai_traffic::light_paths::box_outline(c.vehicle.position, c.vehicle.heading, bb, speed)
        }).collect();
        t.sim.others.extend(hung.into_iter().enumerate().map(|(k, b)| (0xFFFF_0100 + k as u32, b)));
        for (k, tp) in v.trailers.iter().enumerate() {
            // (one without a box of its own is there all the same)
            let bb = tp.ty.def.bounding_box.unwrap_or([2.5, 7.0, 3.0, 0.0, 0.0, 1.5]);
            t.sim.others.push((0xFFFF_0001 + k as u32, omsi_sim::ai_traffic::light_paths::box_outline(tp.position, tp.heading, bb, speed)));
        }
    })
}

/// Script variable `name` of car i (its lights, brakes, blinkers: what its light materials follow).
/// Take the car of id `id` off the road (deleted in the editor). Returns 1 when it was on it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_remove_car(t: *mut OoTraffic, id: u64) -> i32 {
    with_t(t, 0, |t| i32::from(t.sim.take_off_id(id, Removal::Finished).is_some()))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_var(t: *mut OoTraffic, i: i32, name: *const c_char, fallback: f32) -> f32 {
    let Some(name) = (unsafe { cstr(name) }) else { return fallback };
    with_t(t, fallback, |t| t.sim.cars.get(i.max(0) as usize).and_then(|c| c.vehicle.var(name)).unwrap_or(fallback))
}

/// The text a `[texttexture]` field of car i shows now (UTF-8): its script's string variable (a timetable bus's
/// line and destination, its number plate) or a built-in string - openOMSI `text_texture_string`, as for the
/// player's bus (`oo_bus_texttex_string`). A coupled rear section reads the leading vehicle's strings, as in
/// openOMSI. Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_texttex_string(t: *mut OoTraffic, i: i32, field: *const c_char, buf: *mut c_char, cap: usize) -> usize {
    let Some(field) = (unsafe { cstr(field) }) else { return 0 };
    with_t(t, 0, |t| match t.sim.cars.get(i.max(0) as usize) {
        Some(c) => crate::write_cstr(&c.vehicle.text_texture_string(field.trim()), buf, cap),
        None => 0,
    })
}

/// Night (the street lights on): openOMSI's traffic then writes `AI_Light` (and `AI_Interiorlight`) 1 to every
/// car, which its model switches its head / tail lamps, night maps and `[light_enh]` coronas on. Never set
/// before, every AI car drove dark at night (only the brake lights' coronas showed).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_night(t: *mut OoTraffic, night: i32) {
    with_t(t, (), |t| t.sim.night = night != 0)
}

/// The drivers' manners towards the player's bus (openOMSI ai_traffic near_bus.rs): 1 they back up only when the horn
/// asks them, 2 they flash their headlights when they wait for it, 4 whoever is across its way drives on out of it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_manners(t: *mut OoTraffic, bits: i32) {
    with_t(t, (), |t| {
        let m = &mut t.sim.near_bus;
        (m.backs_alone, m.flashes, m.clears) = (bits & 1 == 0, bits & 2 != 0, bits & 4 != 0);
    })
}

/// The headlights of a driver who flashes them: two lamps at the corners of its front, whatever its model has.
fn flash_lamps(car: &omsi_sim::ai_traffic::model::AiCar, now: f32, out: &mut Vec<[f32; 10]>, cap: usize) {
    if !car.manner.flashes(now) || out.len() + 2 > cap {
        return;
    }
    let v = &car.vehicle;
    let bb = v.ty.def.bounding_box.unwrap_or([1.8, 4.5, 1.5, 0.0, 0.0, 0.7]);
    let m = glam::Mat4::from_translation(v.position.as_vec3()) * v.body_rotation();
    let d = m.transform_vector3(glam::Vec3::Y).normalize_or_zero();
    for side in [-1.0, 1.0] {
        let p = m.transform_point3(glam::Vec3::new(bb[3] + side * bb[0] * 0.36, bb[4] + bb[1] * 0.5 + 0.03, (bb[5] - bb[2] * 0.5 + 0.65).clamp(0.5, 1.1)));
        out.push([p.x, p.y, p.z, d.x, d.y, d.z, 1.0, 0.97, 0.88, 0.9]);
    }
}

/// The lit lamps of the cars within `radius` of (cx, cy) (see `vehicle_lamps`), 10 floats each, at most
/// `cap`, the nearest cars first. Returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_lamps(t: *mut OoTraffic, cx: f64, cy: f64, radius: f64, out: *mut f32, cap: usize) -> usize {
    oo_traffic_lamps_of(t, cx, cy, radius, out, std::ptr::null_mut(), std::ptr::null_mut(), cap)
}

/// The same, and of each lamp the id of its car (`ids`) and where that car's body is (`bodies`, 3 floats each, as
/// `oo_traffic_car_body` has it): who draws the car elsewhere by then takes its lamps along. Both may be null.
#[unsafe(no_mangle)]
#[allow(clippy::too_many_arguments)]
pub extern "C" fn oo_traffic_lamps_of(t: *mut OoTraffic, cx: f64, cy: f64, radius: f64, out: *mut f32, ids: *mut u64, bodies: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let mut order: Vec<(f64, usize)> = t
            .sim
            .cars
            .iter()
            .enumerate()
            .map(|(i, c)| ((c.vehicle.position.x - cx).powi(2) + (c.vehicle.position.y - cy).powi(2), i))
            .filter(|(d2, _)| *d2 <= radius * radius)
            .collect();
        order.sort_by(|a, b| a.0.total_cmp(&b.0));
        let mut v = Vec::new();
        for (_, i) in order {
            if v.len() >= cap {
                break;
            }
            let (car, from) = (&t.sim.cars[i], v.len());
            crate::vehicle_lamps(&car.vehicle, &mut v, cap);
            flash_lamps(car, t.sim.time, &mut v, cap);
            t.audio.rails.glows(car.id, &mut v, cap);
            let at = car.vehicle.position.as_vec3().to_array();
            for k in from..v.len() {
                unsafe {
                    if !ids.is_null() {
                        *ids.add(k) = car.id;
                    }
                    if !bodies.is_null() {
                        std::ptr::copy_nonoverlapping(at.as_ptr(), bodies.add(k * 3), 3);
                    }
                }
            }
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 10) };
        v.len()
    })
}

/// Every car and towed section on the road: x, y, half length, half width (4 floats each, at most `cap`).
/// The editor's bus autopilot keeps its distance to them along its own route.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bodies(t: *mut OoTraffic, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let mut v: Vec<[f32; 4]> = Vec::new();
        for c in &t.sim.cars {
            if v.len() >= cap {
                break;
            }
            let bb = c.vehicle.ty.def.bounding_box.unwrap_or([1.8, 4.5, 1.5, 0.0, 0.0, 0.7]);
            v.push([c.vehicle.position.x as f32, c.vehicle.position.y as f32, bb[1] * 0.5, bb[0] * 0.5]);
            for tp in &c.vehicle.trailers {
                if v.len() >= cap {
                    break;
                }
                let bb = tp.ty.def.bounding_box.unwrap_or([2.0, 6.0, 2.0, 0.0, 0.0, 1.0]);
                v.push([tp.position.x as f32, tp.position.y as f32, bb[1] * 0.5, bb[0] * 0.5]);
            }
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 4) };
        v.len()
    })
}

/// The cars round `at` for the player's bus to meet, after what it ran into has been told to them.
pub(crate) fn meet(t: *mut OoTraffic, at: DVec3, on: bool, hits: Vec<omsi_sim::vehicle::DynamicImpact>) -> Vec<omsi_sim::collision::Obb> {
    with_t(t, Vec::new(), |t| {
        if !hits.is_empty() {
            t.sim.player_impacts(hits);
        }
        if !on {
            return Vec::new();
        }
        let mut all = t.sim.boxes(at, 80.0);
        all.extend(own_cars::obstacles(t, at, 80.0));
        all
    })
}

pub(crate) fn shapes(t: *mut OoTraffic, at: DVec3) -> Vec<omsi_sim::hull_store::Placed> {
    with_t(t, Vec::new(), |t| t.sim.shapes(at, omsi_sim::hull_store::REACH))
}

/// Every car and towed section as the box it is, turned: its middle x, y, the height it stands at, its forward
/// x, y, half length, half width, speed along that in m/s (8 floats each, at most `cap`). The editor's bus
/// autopilot drives round them.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_boxes(t: *mut OoTraffic, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let mut v: Vec<[f32; 8]> = Vec::new();
        for c in &t.sim.cars {
            let speed = c.state.speed;
            let own = (c.vehicle.position, c.vehicle.heading, c.vehicle.ty.def.bounding_box.unwrap_or([1.8, 4.5, 1.5, 0.0, 0.0, 0.7]));
            let towed = c.vehicle.trailers.iter().map(|tp| (tp.position, tp.heading, tp.ty.def.bounding_box.unwrap_or([2.0, 6.0, 2.0, 0.0, 0.0, 1.0])));
            for (at, heading, bb) in std::iter::once(own).chain(towed) {
                if v.len() >= cap {
                    break;
                }
                let (sin, cos) = heading.to_radians().sin_cos();
                let (x, y) = (at.x + cos * bb[3] as f64 + sin * bb[4] as f64, at.y - sin * bb[3] as f64 + cos * bb[4] as f64);
                v.push([x as f32, y as f32, at.z as f32, sin as f32, cos as f32, bb[1] * 0.5, bb[0] * 0.5, speed]);
            }
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 8) };
        v.len()
    })
}

/// The paint of mesh k's part of car i: its `[CTC]` scheme's texture swaps as lines
/// "<default texture, lower case>\t<file>\n" (openOMSI `scheme_substitutions` for the car's scheme; a part
/// with no scheme chosen: the model's own look, `default_substitutions`). Returns the bytes written, SIZE_MAX
/// while its files are still being looked for (ask again).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_paint(t: *mut OoTraffic, i: i32, k: i32, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let Some((part, _)) = car_mesh(&c.vehicle, k.max(0) as usize) else { return 0 };
        let ty = match part {
            None => &c.vehicle.ty,
            Some(p) => &c.vehicle.trailers[p].ty,
        };
        // A coupled part (an articulated bus's rear, a trailer) is painted in the front's scheme, as OMSI
        // repaints the whole consist: the scheme of the same name in the part's own [CTC] list, else the same
        // index (openOMSI `attach_trailers`) - before, only the front took the repaint and the rear kept the
        // model's own livery.
        let scheme = match (part, c.scheme) {
            (None, s) => s,
            (Some(_), Some(s)) => {
                let name = c.vehicle.ty.paint_schemes.get(s).map(|p| p.name.trim().to_ascii_lowercase());
                name.and_then(|n| ty.paint_schemes.iter().position(|p| p.name.trim().to_ascii_lowercase() == n))
                    .or_else(|| (s < ty.paint_schemes.len()).then_some(s))
            }
            (Some(_), None) => None,
        };
        match t.reader.paint(ty, scheme) {
            Some(lines) => crate::write_cstr(&lines, buf, cap),
            None => usize::MAX,
        }
    })
}

/// The phase light `light` of crossing `object_id` shows in the editor (its own program clock, the one the
/// lamps on screen follow, sped up with the editor's time scale): the traffic obeys exactly that. The
/// light's program becomes that one state until the next call. Returns 1 when the light exists.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_light_set(t: *mut OoTraffic, object_id: i64, light: i32, state: i32) -> i32 {
    with_t(t, 0, |t| {
        let Some(&ci) = t.light_of_object.get(&object_id) else { return 0 };
        let Some(c) = t.sim.lights.get_mut(ci) else { return 0 };
        let i = light.max(0) as usize;
        if i >= c.lights.len() {
            return 0;
        }
        if c.cycle != 3600.0 {
            // (driven from outside from now on: one long phase per light, no stop points of its own)
            c.cycle = 3600.0;
            c.stops.clear();
            c.held = false;
            c.time = 1.0;
        }
        if !(c.lights[i].len() == 1 && c.lights[i][0].0 == state) {
            c.lights[i] = vec![(state, 3600.0)];
        }
        1
    })
}


/// A timetable bus on its trip (openOMSI BusService): `entries` the trip's track as (path owner id, path index)
/// pairs, `stops` its stations as (x, y, object id, departure in seconds of the day) quadruples. The route is
/// the track's lanes as far as the network has them; a stop on it is served (doors, boarding, waiting for its
/// time). `bus_path` empty: one of the map's AI buses (`[ai_veh_type] 2`). Returns the car id, 0 when the
/// track has no lane here or no bus type was found, `STILL_READ` while its vehicle is being read (ask again).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_service_bus(
    t: *mut OoTraffic,
    bus_path: *const c_char,
    entries: *const i64,
    n_entries: usize,
    stops: *const f64,
    n_stops: usize,
    line: *const c_char,
    terminus: *const c_char,
) -> u64 {
    if entries.is_null() || n_entries == 0 {
        return 0;
    }
    let bus_path = unsafe { cstr(bus_path) }.unwrap_or("").to_string();
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    let terminus = unsafe { cstr(terminus) }.unwrap_or("").to_string();
    let e = unsafe { std::slice::from_raw_parts(entries, n_entries * 2) };
    let st = if stops.is_null() { &[][..] } else { unsafe { std::slice::from_raw_parts(stops, n_stops * 4) } };
    with_t(t, 0, |t| {
        let bus = match service_bus(t, &bus_path) {
            Service::Here(bus) => bus,
            Service::Reading => return STILL_READ,
            Service::None => {
                t.last_err = "no bus type (no timetable group in ailists.cfg, no AI bus in the random traffic)".into();
                return 0;
            }
        };
        // the route: each entry's lane, the direction that goes on from the one before
        let net = &t.sim.net;
        let lanes_of = |id: i64, path: i64| -> Vec<usize> {
            net.lanes.iter().enumerate().filter(|(_, l)| l.key.is_some_and(|k| k.id == id && k.path as i64 == path)).map(|(i, _)| i).collect()
        };
        let mut route: Vec<usize> = Vec::new();
        let mut used = n_entries; // (the entries from here on come later)
        for k in 0..n_entries {
            let cands = lanes_of(e[k * 2], e[k * 2 + 1]);
            if cands.is_empty() {
                if route.is_empty() {
                    continue; // (not handed over yet here: start where the network begins)
                }
                used = k;
                break;
            }
            let pick = if let Some(&prev) = route.last() {
                let end = net.lanes[prev].at(net.lanes[prev].length()).0;
                *cands.iter().min_by(|a, b| {
                    let da = net.lanes[**a].at(0.0).0.distance(end);
                    let db = net.lanes[**b].at(0.0).0.distance(end);
                    da.total_cmp(&db)
                }).unwrap()
            } else if k + 1 < n_entries {
                let next = lanes_of(e[(k + 1) * 2], e[(k + 1) * 2 + 1]);
                *cands.iter().min_by(|a, b| {
                    let end_a = net.lanes[**a].at(net.lanes[**a].length()).0;
                    let end_b = net.lanes[**b].at(net.lanes[**b].length()).0;
                    let da = next.iter().map(|n| net.lanes[*n].at(0.0).0.distance(end_a)).fold(f64::MAX, f64::min);
                    let db = next.iter().map(|n| net.lanes[*n].at(0.0).0.distance(end_b)).fold(f64::MAX, f64::min);
                    da.total_cmp(&db)
                }).unwrap()
            } else {
                cands[0]
            };
            if let Some(&prev) = route.last() {
                let end = net.lanes[prev].at(net.lanes[prev].length()).0;
                if net.lanes[pick].at(0.0).0.distance(end) > 6.0 {
                    used = k;
                    break; // (a gap in what the network has: the route ends there for now)
                }
            }
            route.push(pick);
        }
        if route.is_empty() {
            t.last_err = format!("none of the track's {n_entries} paths from where it is are in the traffic's lanes yet");
            return 0;
        }
        let rest = (used..n_entries).map(|k| (e[k * 2], e[k * 2 + 1])).collect();
        place_service(t, &bus, route, rest, st, line, terminus)
    })
}

/// `rest`: the entries of its track after `route`, whose lanes the network does not have yet.
fn place_service(t: &mut OoTraffic, bus: &reader::Bus, route: Vec<usize>, rest: Vec<(i64, i64)>, st: &[f64], line: String, terminus: String) -> u64 {
    let ty = bus.ty.clone();
    let net = &t.sim.net;
    // the stops on it, as Omsi.exe's AI bus comes to its [busstop] (TRoadVehicleInst_CalculatePAI 0x7dac5e..,
    // ported in openOMSI timetable_run::route): the stop object projected onto the route on its platform's side,
    // in the trip's order; the bus pulls over so that its kerb-side flank stands 0.3 m past the box's centre
    // (`bay_for`), and stops where its own [ai_brake_performance] hold puts its origin (`shift_stops`). (Before:
    // the nearest point of any lane of the route, on the lane's middle - buses stood in the road, short of or past
    // the stop, at the stop across the road on the way back.)
    let mut stop_list: Vec<(usize, f32, f32, f64, i64, f32)> = Vec::new();
    let mut from = 0usize;
    let mut pend: Vec<[f64; 4]> = Vec::new();
    for q in st.chunks(4) {
        let id = q[2] as i64;
        let side = t.stop_sides.get(&id).copied().unwrap_or(0.0);
        let z = net.lanes[route[from.min(route.len() - 1)]].at(0.0).0.z;
        if let Some((ri, s, lat)) = net.project_stop_on_route_side(&route, DVec3::new(q[0], q[1], z), Some(25.0), from, side as u8) {
            stop_list.push((ri, s, lat, q[3], id, side));
            from = ri;
            if rest.is_empty() {
                pend.clear(); // (stations only: one it cannot reach is not gone back for)
            }
        } else {
            pend.push([q[0], q[1], q[2], q[3]]);
        }
    }
    omsi_sim::timetable_run::route::place_stops(net, &route, 0, &mut stop_list, &ty, false);
    stop_list.sort_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)));
    // (a train or a tram: all of it on the track where the track begins)
    let rail = net.lanes[route[0]].kind == LaneKind::Rail;
    let car_length = |ty: &VehicleType| ty.def.bounding_box.map(|b| b[1]).unwrap_or(15.0);
    let s0 = if rail {
        let whole = car_length(&ty) * 0.5 + bus.parts.iter().map(|p| car_length(&p.0)).sum::<f32>();
        whole.min(net.lanes[route[0]].length() - 1.0).max(1.0)
    } else {
        1.0
    };
    let (pos, heading) = net.lanes[route[0]].at(s0);
    if !t.sim.spawn_clear(&ty, pos, heading as f64) {
        // AI cars standing where the bus comes are taken off (they held a timetable bus off the road for good)
        let reach = ty.def.bounding_box.map(|b| b[1] as f64 * 0.5 + 4.0).unwrap_or(10.0);
        let under: Vec<u64> = t.sim.cars.iter().filter(|c| c.bus.is_none() && (c.vehicle.position - pos).truncate().length() < reach).map(|c| c.id).collect();
        for id in under {
            let _ = t.sim.take_off_id(id, Removal::Finished);
        }
        if !t.sim.spawn_clear(&ty, pos, heading as f64) {
            t.last_err = "something stands where it would start (not an AI car: the player's bus, a parked car)".into();
            return 0;
        }
    }
    let seed = next_rng(&mut t.rng);
    let scheme = if ty.paint_schemes.is_empty() { None } else { own_cars::scheme(&t.sim, &ty, seed >> 8) };
    // its depot file (.hof): the termini, codes and texts its signs show. Without one (hof: None, as before) the
    // script had no terminus to look up and every destination sign stayed blank.
    let hof = bus.hof.clone();
    let mut host = omsi_sim::VehicleHost::new(omsi_sim::SimClock::default());
    host.paint_scheme = Some(scheme);
    host.hof = hof.clone();
    host.font_lib = crate::fonts();
    let mut vehicle = VehicleInstance::new(ty.clone(), host);
    vehicle.ground = t.ground.clone();
    vehicle.apply_paint_vars(scheme);
    for (part, reversed) in bus.parts.iter() {
        vehicle.attach_trailer_ex(part.clone(), *reversed);
    }
    // the trip's line and terminus onto its signs, as openOMSI's timetable does (take_on.rs): the `Linie` string
    // and the IBIS variables the scripts render, as if the driver had typed them
    if let Some(k) = vehicle.ty.program.str_var("Linie") {
        vehicle.state.str_vars[k as usize] = line.clone();
    }
    omsi_sim::timetable_run::set_ai_destination(&mut vehicle, hof.as_deref(), &line, &terminus, &[]);
    vehicle.set_var("schedule_active", 1.0);
    let timetable = omsi_sim::ai_traffic::bus_service::AiTimetable {
        line,
        terminus,
        stops: stop_list.iter().map(|s| (s.4, String::new(), 0.0, 0.0)).collect(),
    };
    let setup = omsi_sim::ai_traffic::model::BusSetup {
        route: route.clone(),
        stops: stop_list.into_iter().map(omsi_sim::ai_traffic::bus_service::Stop::from_tuple).collect(),
        number: None,
        hof,
        timetable,
    };
    let r0 = route[0];
    // (no station of its trip on the way the network has yet: it drives on as traffic rather than ending its
    //  trip on the spot and standing there braked)
    let more = !rest.is_empty() || !pend.is_empty();
    let setup = if setup.stops.is_empty() && !more && !rail { None } else { Some(setup) };
    let id = t.sim.place_car(vehicle, if rail { LaneKind::Rail } else { LaneKind::Street }, r0, s0, ty, seed, scheme, None, if rail { None } else { Some(0.0) }, setup);
    if let Some(c) = t.sim.cars.iter_mut().find(|c| rail && c.id == id) {
        c.state.max_speed_kmh = 160.0; // (the track's own limit holds: a bus's 56 is not a train's)
    }
    if let Some(b) = t.sim.cars.iter_mut().find(|c| c.id == id).and_then(|c| c.bus.as_mut()) {
        b.route_open = more;
        t.trips.insert(id, service::Trip { entries: rest, pend, ..Default::default() });
    }
    t.last_err = if id == 0 { "openOMSI refused the car (place_car)".into() } else { String::new() };
    id
}

/// What `oo_traffic_service_bus` and `_stations` return while the bus is being read: ask again with the next step.
const STILL_READ: u64 = u64::MAX;

enum Service {
    Here(Arc<reader::Bus>),
    Reading,
    None,
}

/// The vehicle for a timetable bus: the file `bus_path`, else one of the map's depots by chance, else one of the
/// random traffic's buses. Never read here: a new one while there are three to choose from comes later.
fn service_bus(t: &mut OoTraffic, bus_path: &str) -> Service {
    if !bus_path.is_empty() {
        return match t.reader.bus(bus_path, None) {
            Some(Some(bus)) => Service::Here(bus),
            Some(None) => Service::None,
            None => Service::Reading,
        };
    }
    while !t.service_files.is_empty() {
        let file = match t.service_next.take() {
            Some(f) => f,
            None => t.service_files[(next_rng(&mut t.rng) % t.service_files.len() as u64) as usize].clone(),
        };
        match t.reader.bus(&file, None) {
            Some(Some(bus)) => return Service::Here(bus),
            Some(None) => t.service_files.retain(|f| *f != file),
            None => {
                t.service_next = Some(file);
                let here = t.reader.here(&t.service_files);
                if here.len() < 3 {
                    return Service::Reading;
                }
                return Service::Here(here[(next_rng(&mut t.rng) % here.len() as u64) as usize].clone());
            }
        }
    }
    // (no timetable groups: one of the random traffic's buses)
    let buses: Vec<_> = t.sim.types.iter().filter(|x| x.0.def.ai_veh_type == 2).map(|x| x.0.clone()).collect();
    if buses.is_empty() {
        return Service::None;
    }
    let ty = buses[(next_rng(&mut t.rng) % buses.len() as u64) as usize].clone();
    let file = ty.def.path.to_string_lossy().into_owned();
    match t.reader.bus(&file, Some(ty)) {
        Some(Some(bus)) => Service::Here(bus),
        Some(None) => Service::None,
        None => Service::Reading,
    }
}

/// A timetable bus on a trip without a track (OMSI type 2: stations only): it starts on the lane nearest
/// (sx, sy) and drives the shortest way over the network from station to station (`stops` as in
/// `oo_traffic_service_bus`). Returns the car id, 0 when nothing could be routed or placed, `STILL_READ` while its
/// vehicle is being read.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_service_bus_stations(
    t: *mut OoTraffic,
    bus_path: *const c_char,
    sx: f64,
    sy: f64,
    stops: *const f64,
    n_stops: usize,
    line: *const c_char,
    terminus: *const c_char,
) -> u64 {
    if stops.is_null() || n_stops == 0 {
        return 0;
    }
    let bus_path = unsafe { cstr(bus_path) }.unwrap_or("").to_string();
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    let terminus = unsafe { cstr(terminus) }.unwrap_or("").to_string();
    let st = unsafe { std::slice::from_raw_parts(stops, n_stops * 4) };
    with_t(t, 0, |t| {
        let bus = match service_bus(t, &bus_path) {
            Service::Here(bus) => bus,
            Service::Reading => return STILL_READ,
            Service::None => {
                t.last_err = "no bus type (no timetable group in ailists.cfg, no AI bus in the random traffic)".into();
                return 0;
            }
        };
        let net = &t.sim.net;
        // the street lanes passing within 20 m of (x, y), nearest first (both directions: the stop's side decides)
        let near_all = |x: f64, y: f64| -> Vec<usize> {
            let p = DVec3::new(x, y, 0.0);
            let mut v: Vec<(f64, usize)> = net
                .lanes
                .iter()
                .enumerate()
                .filter(|(_, l)| l.kind == LaneKind::Street)
                .filter_map(|(i, l)| {
                    let mut pp = p;
                    pp.z = l.at(0.0).0.z;
                    l.nearest_point(pp).filter(|(_, d)| *d < 20.0).map(|(_, d)| (d, i))
                })
                .collect();
            v.sort_by(|a, b| a.0.total_cmp(&b.0));
            v.into_iter().take(6).map(|x| x.1).collect()
        };
        let starts = near_all(sx, sy);
        if starts.is_empty() {
            t.last_err = "no street lane within 20 m of where it should be".into();
            return 0;
        }
        // from the start lane that reaches the first station by the shortest way, on station by station
        let mut route: Vec<usize> = Vec::new();
        let mut cur: Option<usize> = None;
        for q in st.chunks(4) {
            let targets = near_all(q[0], q[1]);
            if targets.is_empty() {
                break;
            }
            let froms: Vec<usize> = match cur { Some(c) => vec![c], None => starts.clone() };
            let mut best: Option<Vec<usize>> = None;
            for &f in &froms {
                for &tg in &targets {
                    let path = if f == tg { Some(vec![f]) } else { net.shortest_path(f, tg) };
                    if let Some(path) = path {
                        // (by how far it is, not by how many pieces the road is cut into)
                        if best.as_ref().is_none_or(|b| service::way_length(net, &path) < service::way_length(net, b)) {
                            best = Some(path);
                        }
                    }
                }
            }
            let Some(path) = best else { break }; // (the way on is not handed over yet: the route ends here)
            for l in path {
                if route.last() != Some(&l) {
                    route.push(l);
                }
            }
            cur = route.last().copied();
        }
        // openOMSI's own router (timetable_run transit::route, as its timetable routes a trip): from where the
        // bus is through as many of its stations as the network has a way to now
        {
            let mut places = vec![DVec3::new(sx, sy, net.lanes[starts[0]].at(0.0).0.z)];
            for q in st.chunks(4) {
                places.push(DVec3::new(q[0], q[1], places[0].z));
            }
            let mut n = places.len();
            while n >= 2 {
                let names: Vec<String> = (0..n).map(|i| format!("s{i}")).collect();
                if let Ok(r) = omsi_sim::timetable_run::transit::route(net, omsi_cfg::transport::TransportMode::Bus, &names, &places[..n]) {
                    // (the one that comes by more of the stations on their own side of the road, and of two as good the
                    // shorter: the one of more lanes had the 118 of X10 drive round and past the stops it had served)
                    let worth = |w: &[usize]| service::served(net, &t.stop_sides, w, st);
                    let (a, b) = (worth(&r.lanes), worth(&route));
                    if a > b || (a == b && service::way_length(net, &r.lanes) < service::way_length(net, &route)) {
                        route = r.lanes;
                    }
                    break;
                }
                n -= 1;
            }
        }
        if route.is_empty() {
            route.push(starts[0]);
        }
        place_service(t, &bus, route, Vec::new(), st, line, terminus)
    })
}

/// One line about car `id` for the log: its timetable phase, speed, lane, route progress, standing time.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_debug(t: *mut OoTraffic, id: u64, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return crate::write_cstr("gone", buf, cap) };
        let phase = c.bus.as_ref().map(|b| format!("{:?} {:.0}s", b.phase, b.phase_t)).unwrap_or_else(|| "-".into());
        let s = format!(
            "phase={} v={:.1}km/h lane={} route={}/{} stopped={:.1}s gone={} engine={:.0} throttle={:.2} brake={:.2}",
            phase,
            c.vehicle.physics.speed * 3.6,
            c.state.lane,
            c.state.route_index,
            c.state.route.len(),
            c.stopped,
            c.gone,
            c.vehicle.var("engine_on").unwrap_or(-1.0),
            c.vehicle.var("throttle").unwrap_or(-1.0),
            c.vehicle.var("brake").unwrap_or(-1.0)
        );
        crate::write_cstr(&s, buf, cap)
    })
}

/// What car `id` is doing now, for the editor's car window (cheap: read off its state, no search beyond the id).
#[repr(C)]
pub struct OoCarState {
    /// 0 driving, 1 accelerating, 2 braking, 3 waiting in a queue / for the car ahead, 4 red light, 5 giving way
    /// at a junction, 6 at a stop (timetable bus), 7 pulling out / parking, 8 end of its way, 9 waiting for room
    /// on its exit, 10 held by something else, 11 making way for a siren, 12 parked, 13 double-parked, 14 an
    /// emergency vehicle on duty, 15 looking for a place to park
    pub action: i32,
    pub speed_kmh: f32,
    /// seconds it has stood
    pub stopped_s: f32,
    /// distance to what holds it (m), -1 none
    pub why_dist: f32,
    /// the vehicle it waits for (id), 0 none
    pub waits_on: u64,
    /// the constraint nearest ahead ("lead", "light", "yield", "merge", ...), NUL terminated
    pub why: [u8; 16],
    /// a timetable bus's phase (Running, Boarding, Waiting, Closing, TripDone) and stops left, NUL terminated
    pub phase: [u8; 40],
}

fn put_str(dst: &mut [u8], s: &str) {
    let n = s.len().min(dst.len().saturating_sub(1));
    dst[..n].copy_from_slice(&s.as_bytes()[..n]);
    dst[n] = 0;
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_state(t: *mut OoTraffic, id: u64, out: *mut OoCarState) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return 0 };
        let o = unsafe { &mut *out };
        let v = c.vehicle.physics.speed;
        let throttle = c.vehicle.var("throttle").unwrap_or(0.0);
        let brake = c.vehicle.var("brake").unwrap_or(0.0);
        let at_stop = c.bus.as_ref().is_some_and(|b| {
            use omsi_sim::ai_traffic::bus_service::Phase;
            matches!(b.phase, Phase::Boarding | Phase::Waiting | Phase::Closing | Phase::TripDone)
        });
        let standing = v.abs() < 0.4;
        // (what holds it nearest ahead - `why` - first: a car giving way short of its light's line showed
        //  "semaforo en rojo" while a car at its right held it)
        let why = c.why.0;
        o.action = if at_stop {
            6
        } else if why == "light" {
            4
        } else if why == "yield" || why == "merge" || (c.yielding && why.is_empty()) {
            5
        } else if why == "emergency" {
            11 // (making way for a siren: see life::unjam)
        } else if why == "lead" && standing {
            3
        } else if c.light_hold && why.is_empty() {
            4
        } else if c.exit_wait {
            9
        } else if c.pull_out > 0.0 || c.park.is_some() {
            7
        } else if standing && c.state.route.is_empty() && c.gone {
            8
        } else if standing && c.why.0 == "lead" {
            3
        } else if standing && (c.why.0 == "merge" || c.why.0 == "yield") {
            5
        } else if standing && (c.held || c.lead_car.is_some() || c.stopped > 0.5) {
            10 // (held by something else: `why` says what - "keep_back", "people", "service", ...)
        } else if c.state.braking || brake > 0.15 {
            2
        } else if throttle > 0.15 {
            1
        } else {
            0
        };
        o.action = life::action(c, t.sim.time, o.action);
        o.speed_kmh = (v * 3.6) as f32;
        o.stopped_s = c.stopped;
        o.why_dist = if c.why.0.is_empty() { -1.0 } else { c.why.1 };
        o.waits_on = c.waits_on.or(c.yield_to).or(c.lead_car).unwrap_or(0);
        put_str(&mut o.why, c.why.0);
        let ph = c.bus.as_ref().map(|b| format!("{:?} {:.0}s, {} paradas", b.phase, b.phase_t, b.stops.len())).unwrap_or_default();
        put_str(&mut o.phase, &ph);
        1
    })
}

/// The body of car i in the world (model frame -> world, as `oo_body_matrix` for the player's bus).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_body(t: *mut OoTraffic, i: i32, out16: *mut f32) -> i32 {
    if out16.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.get(i.max(0) as usize) else { return 0 };
        let m = glam::Mat4::from_translation(c.vehicle.position.as_vec3()) * c.vehicle.body_rotation();
        unsafe { std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out16, 16) };
        1
    })
}

/// The editor camera's view for the traffic (direction to its target, vertical field of view in degrees,
/// width / height): cars out of it update their scripts and animations less often (openOMSI viewer).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_view(t: *mut OoTraffic, dx: f64, dy: f64, dz: f64, fov_deg: f32, aspect: f32) {
    with_t(t, (), |t| {
        t.view = Some(([dx, dy, dz], fov_deg.clamp(10.0, 150.0), (aspect as f64).clamp(0.2, 5.0)));
    })
}

/// Why car `id` drives where it drives, for the editor's log when it is clicked: the lane it is on and the
/// lanes it has planned (as map paths: object/spline id, path, direction), its route if it has one, what holds
/// it and whom it waits for at its junction. One line; the editor logs it when it changes.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_explain(t: *mut OoTraffic, id: u64, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return crate::write_cstr("gone", buf, cap) };
        let net = &t.sim.net;
        let lane_txt = |l: usize| -> String {
            match net.lanes.get(l) {
                Some(ln) => {
                    let k = ln.key.map(|k| format!("{}{}/{}", if ln.source == 2 { "obj" } else { "spl" }, k.id, k.path)).unwrap_or_else(|| "?".into());
                    let turn = match ln.turn { 1 => "L", 2 => "R", _ => "" };
                    format!("{l}:{k}{}{turn}{}", if ln.reversed { "r" } else { "" }, if ln.next.is_empty() { "|END" } else { "" })
                }
                None => format!("{l}:-"),
            }
        };
        let st = &c.state;
        let mut s = format!("on {} at {:.0}/{:.0} m", lane_txt(st.lane), st.s, net.lanes.get(st.lane).map(|l| l.length()).unwrap_or(0.0));
        let nexts: Vec<String> = net.lanes.get(st.lane).map(|l| l.next.iter().map(|&n| lane_txt(n)).collect()).unwrap_or_default();
        s.push_str(&format!(" | exits [{}]", nexts.join(" ")));
        let mut plan: Vec<String> = Vec::new();
        if let Some(p) = st.planned_next {
            plan.push(lane_txt(p));
        }
        plan.extend(st.ahead.iter().take(6).map(|&l| lane_txt(l)));
        s.push_str(&format!(" | plan [{}]", plan.join(" > ")));
        if !st.route.is_empty() {
            let from = st.route_index.min(st.route.len());
            let r: Vec<String> = st.route[from..].iter().take(6).map(|&l| lane_txt(l)).collect();
            s.push_str(&format!(" | route {}/{} [{}]", st.route_index, st.route.len(), r.join(" > ")));
        }
        if st.turn_wish != 0 {
            s.push_str(&format!(" | turn_wish {}", st.turn_wish));
        }
        s.push_str(&format!(" | v {:.0} km/h why {} {:.0} m", c.vehicle.physics.speed * 3.6, c.why.0, c.why.1));
        s.push_str(&format!(" lat {:.1}{}{}", st.lateral, if c.passing.is_some() { " passing" } else { "" }, if st.change.is_some() { " changing" } else { "" }));
        if c.yielding { s.push_str(" yielding"); }
        if c.light_hold { s.push_str(" red"); }
        if c.exit_wait { s.push_str(" exit_full"); }
        if let Some(w) = c.waits_on { s.push_str(&format!(" waits_on {w}")); }
        if let Some(w) = c.yield_to { s.push_str(&format!(" yield_to {w}")); }
        if !c.holds.is_empty() {
            let h: Vec<String> = c.holds.iter().take(6).map(|(o, k)| format!("{o}:{k:?}")).collect();
            s.push_str(&format!(" holds [{}]", h.join(" ")));
        }
        if !c.reserved.is_empty() {
            s.push_str(&format!(" claims {}", c.reserved.len()));
        }
        if let Some(h) = &c.holding { s.push_str(&format!(" holding: {h}")); }
        if !c.junction_why.is_empty() { s.push_str(&format!(" junction: {}", c.junction_why)); }
        if c.stopped > 0.5 { s.push_str(&format!(" stood {:.0}s", c.stopped)); }
        crate::write_cstr(&s, buf, cap)
    })
}

/// The platform side of `[busstop]` object `id` (its 6th string, as OMSI reads it: 0 right, 1 the other, 2
/// both) for the timetable buses placed after this call.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_stop_side(t: *mut OoTraffic, id: i64, side: f32) {
    with_t(t, (), |t| {
        t.stop_sides.insert(id, if side.is_finite() { side.clamp(0.0, 2.0) } else { 0.0 });
    })
}

/// What a vehicle turns with and how it stands (openOMSI ai_traffic make_way.rs).
fn turning(v: &VehicleInstance) -> Option<(make_way::Rig, make_way::Stand)> {
    let pulled: Vec<_> = v.trailers.iter().map(|t| &t.ty.def).collect();
    let rig = make_way::Rig::of(&v.ty.def, &pulled)?;
    let h = v.heading.to_radians();
    let rot = omsi_sim::ai_motion::rotation_point(&v.ty.def).0 as f64;
    let stand = make_way::Stand {
        at: v.position.truncate() + DVec2::new(h.sin(), h.cos()) * rot,
        z: v.position.z,
        heading: v.heading,
        bend: (v.physics.steer_deg as f64).to_radians().tan() / rig.base,
        sections: v.trailers.iter().map(|t| t.heading).collect(),
    };
    Some((rig, stand))
}

/// Is `action` (a key's trigger held down) a horn?
fn is_horn(action: &str) -> bool {
    let a = action.to_ascii_lowercase();
    a.contains("horn") || a.contains("hupe")
}

/// What a vehicle's indicators show: 0 off, 1 left, 2 right, 3 hazard (omsi-lan game.rs `indicator`).
fn indicator(v: &VehicleInstance) -> u8 {
    let on = |n: &str| v.var(n).unwrap_or(0.0) > 0.5;
    if on("lights_sw_warnblinker") {
        3
    } else {
        match v.var("lights_sw_blinker") {
            Some(s) if (0.5..2.5).contains(&s) => s.round() as u8,
            _ => match (on("lights_blinker_l"), on("lights_blinker_r")) {
                (true, true) => 3,
                (true, false) => 1,
                (false, true) => 2,
                _ => 0,
            },
        }
    }
}

/// A timetable bus whose trip is done ("TripDone", standing in the street) drives on as traffic after 8 s and
/// goes once nobody sees it, out of service by its signs. (Its tour's next trip comes from the editor before that:
/// `oo_traffic_bus_next`.) One that openOMSI has given up as well.
fn release_done_buses(t: &mut OoTraffic) {
    for c in &mut t.sim.cars {
        let done = c.bus.as_ref().is_some_and(|b| b.trip_done() && b.phase_t > 8.0);
        if c.gone && c.bus.is_some() && c.state.route.is_empty() {
            c.bus = None;
            service::out_of_service(&mut c.vehicle);
        }
        if done {
            c.bus = None;
            service::out_of_service(&mut c.vehicle);
            c.state.route.clear();
            c.state.route_index = 0;
            c.gone = false;
        }
    }
}

/// Why the last timetable bus (oo_traffic_service_bus / _stations) was not placed; "" when it was.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_last_error(t: *mut OoTraffic, buf: *mut c_char, cap: usize) -> usize {
    with_t(t, 0, |t| crate::write_cstr(&t.last_err, buf, cap))
}
