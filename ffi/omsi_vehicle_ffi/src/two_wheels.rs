//! Motorbikes and bicycles for the traffic (`omsi_sim::ai_traffic::two_wheels` rides them): the ones
//! found in the game's `Vehicles` folder - the editor's own set, `Feditor_DosRuedas`, among them - next to
//! those the map's ailists.cfg names, and how many of the cars around are to be such. Part of `traffic`.

use std::collections::HashSet;
use std::ffi::c_char;
use std::path::{Path, PathBuf};
use std::sync::Arc;

use omsi_sim::VehicleType;
use omsi_sim::ai_traffic::two_wheels::{Ride, ride_of};

use super::{OoTraffic, next_rng, with_t};
use crate::{cstr, say};

/// The folder of the editor's own models (they come first).
const OWN: &str = "feditor_dosruedas";
/// Folders worth a look, by a part of their name.
const NAMES: [&str; 16] = [
    OWN, "moto", "honda_cg", "cg125", "scooter", "vespa", "mofa", "moped", "roller", "fahrrad", "bicicleta", "bicycle", "bici", "bike", "cyclist", "ciclista",
];
/// Types of each sort at most: every type is a model with its textures on the GPU.
const MOST: usize = 6;
/// No bicycle on a road faster than this (km/h).
const BIKE_LIMIT: f32 = 71.0;

#[derive(Default)]
pub(super) struct Pool {
    /// Of all the cars, how many are to be motorbikes and bicycles (0..1).
    moto: f32,
    bike: f32,
    motos: Vec<Arc<VehicleType>>,
    bikes: Vec<Arc<VehicleType>>,
    /// They are read off the traffic's thread: a type takes some hundredths of a second.
    reading: Option<std::thread::JoinHandle<Vec<VehicleType>>>,
    read: bool,
}

/// A two-wheeler for lane `li` if there are fewer of them about than there should be (None: a car).
pub(super) fn pick(t: &mut OoTraffic, li: usize) -> Option<Arc<VehicleType>> {
    if t.two_wheels.moto + t.two_wheels.bike <= 0.0 {
        return None;
    }
    collect(t);
    let (mut motos, mut bikes) = (0usize, 0usize);
    for r in t.sim.cars.iter().filter_map(|c| c.rider.as_deref()) {
        if r.ride == Ride::Bike { bikes += 1 } else { motos += 1 }
    }
    let all = (t.sim.cars.len() + 1) as f32;
    let lane = t.sim.net.lanes.get(li)?;
    let p = &t.two_wheels;
    let short = |share: f32, have: usize, types: &[Arc<VehicleType>]| if types.is_empty() { 0.0 } else { share * all - have as f32 };
    let moto = short(p.moto, motos, &p.motos);
    let bike = if lane.speed_limit_kmh > BIKE_LIMIT { 0.0 } else { short(p.bike, bikes, &p.bikes) };
    if moto.max(bike) < 0.5 {
        return None;
    }
    let types = if moto >= bike { &p.motos } else { &p.bikes };
    let open: Vec<&Arc<VehicleType>> = types.iter().filter(|v| lane.allows(v.def.ai_veh_type)).collect();
    if open.is_empty() {
        return None;
    }
    let k = (next_rng(&mut t.rng) >> 20) as usize % open.len();
    Some(open[k].clone())
}

/// Starts reading the types, takes them over once they are there.
fn collect(t: &mut OoTraffic) {
    if t.two_wheels.read {
        return;
    }
    if t.two_wheels.reading.is_none() {
        let root = t.root.clone();
        // (what the map's lists brought already is taken from there)
        let known: HashSet<String> = t.sim.types.iter().map(|x| plain(&x.0.def.path)).collect();
        t.two_wheels.reading = std::thread::Builder::new().name("two-wheelers".into()).spawn(move || load(&root, &known)).ok();
        if t.two_wheels.reading.is_none() {
            t.two_wheels.read = true;
        }
        return;
    }
    if !t.two_wheels.reading.as_ref().is_some_and(|h| h.is_finished()) {
        return;
    }
    let found = t.two_wheels.reading.take().and_then(|h| h.join().ok()).unwrap_or_default();
    let p = &mut t.two_wheels;
    p.read = true;
    let listed = t.sim.types.iter().map(|x| x.0.clone());
    for ty in found.into_iter().map(Arc::new).chain(listed) {
        match ride_of(&ty.def) {
            Some(Ride::Bike) => p.bikes.push(ty),
            Some(_) => p.motos.push(ty),
            None => {}
        }
    }
    say(0, &format!("traffic: {} motorbike and {} bicycle types", p.motos.len(), p.bikes.len()));
}

/// A file's path to compare by.
fn plain(p: &Path) -> String {
    p.to_string_lossy().replace('\\', "/").to_ascii_lowercase()
}

fn load(root: &Path, known: &HashSet<String>) -> Vec<VehicleType> {
    let Ok(dir) = std::fs::read_dir(root.join("Vehicles")) else { return Vec::new() };
    let mut folders: Vec<(bool, String, PathBuf)> = dir
        .flatten()
        .filter_map(|e| {
            let name = e.file_name().to_string_lossy().to_ascii_lowercase();
            (NAMES.iter().any(|k| name.contains(k)) && e.path().is_dir()).then(|| (name != OWN, name, e.path()))
        })
        .collect();
    folders.sort();
    let mut out: Vec<VehicleType> = Vec::new();
    let (mut motos, mut bikes) = (0usize, 0usize);
    for (_, _, folder) in folders {
        let Ok(files) = std::fs::read_dir(&folder) else { continue };
        let mut files: Vec<PathBuf> = files
            .flatten()
            .map(|e| e.path())
            .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("bus") || x.eq_ignore_ascii_case("ovh")) && !known.contains(&plain(p)))
            .collect();
        files.sort();
        for f in files {
            // (the file alone first: a coach of a folder called "roller" is not loaded whole)
            let Some(ride) = omsi_vehicle::Vehicle::load(&f).ok().filter(|d| !d.is_rail()).and_then(|d| ride_of(&d)) else { continue };
            let have = if ride == Ride::Bike { &mut bikes } else { &mut motos };
            if *have >= MOST {
                continue;
            }
            match VehicleType::load_ai(root, &f) {
                Ok(ty) => {
                    *have += 1;
                    out.push(ty);
                }
                Err(e) => say(1, &format!("traffic: two-wheeler {}: {e}", f.display())),
            }
        }
    }
    out
}

/// How many of the cars around are to be motorbikes and bicycles, in percent (0: only those the map's own
/// lists bring).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_two_wheels(t: *mut OoTraffic, moto_pct: f32, bike_pct: f32) {
    with_t(t, (), |t| {
        let share = |p: f32| if p.is_finite() { (p / 100.0).clamp(0.0, 0.6) } else { 0.0 };
        t.two_wheels.moto = share(moto_pct);
        t.two_wheels.bike = share(bike_pct);
    })
}

/// The bike lane beside a lane: path `path` of spline `owner` (`reversed` as handed over), its two edges `x0`
/// < `x1` in metres from the lane's middle, + to the right of its driving direction. Handed over with the lane
/// or before it; x1 <= x0 takes it away.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_bike_strip(t: *mut OoTraffic, owner: i64, path: i32, reversed: i32, x0: f32, x1: f32) {
    with_t(t, (), |t| {
        let key = (owner, path.max(0) as u16, reversed != 0);
        if x1 > x0 && x0.is_finite() && x1.is_finite() {
            t.sim.bike_strips.insert(key, (x0, x1));
        } else {
            t.sim.bike_strips.remove(&key);
        }
    })
}

/// How the rider of vehicle `id` goes, for the editor's window: 0 it has none, else 1 motorbike, 2 scooter,
/// 3 bicycle; `rush` (may be null) 0 at ease .. 1 in a hurry.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_rider(t: *mut OoTraffic, id: u64, rush: *mut f32) -> i32 {
    with_t(t, 0, |t| {
        let Some(r) = t.sim.cars.iter().find(|c| c.id == id).and_then(|c| c.rider.as_deref()) else { return 0 };
        if !rush.is_null() {
            unsafe { *rush = r.rush };
        }
        match r.ride {
            Ride::Moto => 1,
            Ride::Scooter => 2,
            Ride::Bike => 3,
        }
    })
}

/// Puts the editor's own models into the game: `from` (the editor's `assets/two_wheels`) into
/// `Vehicles/Feditor_DosRuedas`, only what is missing or older there. Called before the traffic is made.
/// Returns the number of files written, -1 when it could not.
#[unsafe(no_mangle)]
pub extern "C" fn oo_two_wheels_install(from: *const c_char) -> i32 {
    crate::guard(-1, || {
        let (Some(g), Some(from)) = (crate::global(), unsafe { cstr(from) }) else { return -1 };
        let from = PathBuf::from(from);
        if !from.is_dir() || !g.root.join("Vehicles").is_dir() {
            return -1;
        }
        match copy_newer(&from, &g.root.join("Vehicles").join("Feditor_DosRuedas")) {
            Ok(n) => {
                if n > 0 {
                    say(0, &format!("two-wheelers: {n} files put into Vehicles/Feditor_DosRuedas"));
                }
                n
            }
            Err(e) => {
                say(1, &format!("two-wheelers not put into the game: {e}"));
                -1
            }
        }
    })
}

fn copy_newer(from: &Path, to: &Path) -> std::io::Result<i32> {
    std::fs::create_dir_all(to)?;
    let mut n = 0;
    for e in std::fs::read_dir(from)?.flatten() {
        let (a, b) = (e.path(), to.join(e.file_name()));
        if a.is_dir() {
            n += copy_newer(&a, &b)?;
            continue;
        }
        let (ma, mb) = (std::fs::metadata(&a)?, std::fs::metadata(&b));
        let same = mb.is_ok_and(|m| m.len() == ma.len() && m.modified().ok() >= ma.modified().ok());
        if !same {
            std::fs::copy(&a, &b)?;
            n += 1;
        }
    }
    Ok(n)
}
