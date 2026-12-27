//! Motorbikes and bicycles for the traffic (`omsi_sim::ai_traffic::two_wheels` rides them): the ones
//! found in the game's `Vehicles` folder - the editor's own set, `Feditor_DosRuedas`, among them - next to
//! those the map's ailists.cfg names, and how many of the cars around are to be such. Part of `traffic`.

use std::collections::{HashMap, HashSet};
use std::ffi::c_char;
use std::path::{Path, PathBuf};
use std::sync::Arc;

use glam::DVec3;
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
const MOST: usize = 8;
/// No bicycle on a road faster than this (km/h).
const BIKE_LIMIT: f32 = 71.0;
/// An electric kick scooter by its file's name: one of the bicycles, but not every second one of them.
const KICK: [&str; 3] = ["monopatin", "eroller", "escooter"];
const KICK_WEIGHT: f32 = 0.6;
/// The script variable of the editor's own models that picks their detail, and from how many metres on the
/// second and the third level show (as seen through a 45 degree lens).
const LEVEL: &str = "dosruedas_nivel";
const FAR: [f32; 2] = [25.0, 80.0];
/// A level is left again this much nearer (it would flicker between two of them).
const BACK: f32 = 0.88;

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
    /// When `detail` last went over the riders (`TrafficSim::time`).
    looked: f64,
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
    let weight = |v: &VehicleType| if is_kick(&v.def.path) { KICK_WEIGHT } else { 1.0 };
    let all: f32 = open.iter().map(|v| weight(v)).sum();
    let mut left = (next_rng(&mut t.rng) >> 40) as f32 / (1u64 << 24) as f32 * all;
    let ty = open.iter().find(|v| {
        left -= weight(v);
        left < 0.0
    });
    ty.or(open.last()).map(|v| Arc::clone(v))
}

fn is_kick(path: &Path) -> bool {
    let file = path.file_name().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
    KICK.iter().any(|k| file.contains(k))
}

/// The riders' level of detail by how far they are from the camera, and the pace of an electric scooter
/// (20 to 25 km/h, brisk off the line: a rider's own numbers are a cyclist's). Ten times a second, before the
/// scripts run; a model without the variable has one level and keeps it.
pub(super) fn detail(t: &mut OoTraffic, center: DVec3) {
    let now = f64::from(t.sim.time);
    if (now - t.two_wheels.looked).abs() < 0.1 {
        return;
    }
    t.two_wheels.looked = now;
    // (a longer lens brings them nearer)
    let lens = t.view.map_or(1.0, |(_, fov, _)| (fov.clamp(4.0, 130.0).to_radians() * 0.5).tan() / 22.5f32.to_radians().tan());
    for c in t.sim.cars.iter_mut() {
        let Some(r) = c.rider.as_deref() else { continue };
        if r.ride == Ride::Bike && (5.0..20.0).contains(&c.state.max_speed_kmh) && is_kick(&c.vehicle.ty.def.path) {
            let u = (c.seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) >> 40) as f32 / (1u64 << 24) as f32;
            c.state.max_speed_kmh = 20.0 + 5.0 * u;
            c.state.accel = c.state.accel.max(1.4);
        }
        let Some(is) = c.vehicle.var(LEVEL) else { continue };
        let d = (c.vehicle.position - center).length() as f32 * lens;
        let from = |k: usize| if is > k as f32 + 0.5 { FAR[k] * BACK } else { FAR[k] };
        let level = if d > from(1) {
            2.0
        } else if d > from(0) {
            1.0
        } else {
            0.0
        };
        if level != is {
            c.vehicle.set_var(LEVEL, level);
        }
    }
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

/// A two-wheeler whose rider is a `[smoothskin]` mesh on bones (HC_Fahrrad, HH20_Fahrrad,
/// HH20_ERoller). The editor draws the traffic's cars from shared meshes and bends no skin of theirs: the
/// rider stood there with his arms out as he was modelled, his bones - boxes without a material, which OMSI does
/// not draw - white around him.
pub(super) fn on_bones(def: &omsi_vehicle::Vehicle) -> bool {
    if ride_of(def).is_none() {
        return false;
    }
    let Some(model) = &def.model else { return false };
    std::fs::read(omsi_cfg::resolve_path(def.dir(), model))
        .is_ok_and(|b| String::from_utf8_lossy(&b).to_ascii_lowercase().lines().any(|l| l.trim() == "[smoothskin]"))
}

/// The one of the editor's own models that rides in place of `def` (see `on_bones`): of its sort, and always the
/// same one for the same file. None: the set is not in the game.
pub(super) fn stand_in(root: &Path, def: &omsi_vehicle::Vehicle) -> Option<VehicleType> {
    let path = plain(&def.path);
    let files: &[&str] = match ride_of(def)? {
        Ride::Bike if KICK.iter().any(|k| path.contains(k)) => &["bici_monopatin.ovh", "bici_monopatin_casco.ovh"],
        Ride::Bike => &["bici.ovh", "bici_paseo.ovh", "bici_reparto.ovh"],
        Ride::Scooter => &["scooter.ovh", "scooter_reparto.ovh"],
        Ride::Moto => &["moto.ovh", "moto_mochila.ovh"],
    };
    let first: usize = path.bytes().map(usize::from).sum();
    let own = root.join("Vehicles").join("Feditor_DosRuedas");
    (0..files.len()).find_map(|i| VehicleType::load_ai(root, &own.join(files[(first + i) % files.len()])).ok())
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
            let Some(ride) = omsi_vehicle::Vehicle::load(&f).ok().filter(|d| !d.is_rail() && !on_bones(d)).and_then(|d| ride_of(&d)) else { continue };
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
/// `Vehicles/Feditor_DosRuedas`, and renews those an earlier version put there. Called before the traffic is
/// made, on its worker. Returns the number of files written, -1 when it could not.
#[unsafe(no_mangle)]
pub extern "C" fn oo_two_wheels_install(from: *const c_char) -> i32 {
    crate::guard(-1, || {
        let (Some(g), Some(from)) = (crate::global(), unsafe { cstr(from) }) else { return -1 };
        let from = PathBuf::from(from);
        if !from.is_dir() || !g.root.join("Vehicles").is_dir() {
            return -1;
        }
        match renew(&from, &g.root.join("Vehicles").join("Feditor_DosRuedas")) {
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

/// What a set consists of, written by its generator (`tools/two_wheels/extras.py`).
const LIST: &str = "version.txt";

/// `version.txt`: the files of the set ("+", contents' hash, length, path), and those of earlier versions it no
/// longer has ("-", path).
#[derive(Default)]
struct Listed {
    files: HashMap<String, (String, u64)>,
    gone: Vec<String>,
}

fn listed(folder: &Path) -> Option<Listed> {
    let text = std::fs::read_to_string(folder.join(LIST)).ok()?;
    let mut l = Listed::default();
    for line in text.lines() {
        // (a path stays inside the folder)
        if line.contains("..") || line.contains(':') {
            continue;
        }
        let mut w = line.trim().splitn(4, ' ');
        match (w.next(), w.next(), w.next(), w.next()) {
            (Some("+"), Some(hash), Some(len), Some(path)) => {
                l.files.insert(path.to_string(), (hash.to_string(), len.parse().ok()?));
            }
            (Some("-"), Some(path), None, None) => l.gone.push(path.to_string()),
            _ => {}
        }
    }
    (!l.files.is_empty()).then_some(l)
}

/// Brings the installed set `to` up to the editor's `from`: writes what is missing there, has another length or
/// was another in the set that is there, takes out what only an earlier version had - by name, so nothing
/// somebody else put into the folder. One file that will not go (open in the game) does not stop the others;
/// the list goes last, and only after all of them, so what failed is tried again the next time.
fn renew(from: &Path, to: &Path) -> std::io::Result<i32> {
    use std::io::{Error, ErrorKind};
    let new = listed(from).ok_or_else(|| Error::new(ErrorKind::NotFound, format!("no {LIST} in {}", from.display())))?;
    let old = listed(to).unwrap_or_default();
    let mut n = 0;
    let mut failed: Option<Error> = None;
    for (path, (hash, len)) in &new.files {
        let (a, b) = (from.join(path), to.join(path));
        let there = std::fs::metadata(&b).is_ok_and(|m| m.is_file() && m.len() == *len);
        if there && old.files.get(path).is_some_and(|o| o.0 == *hash) {
            continue;
        }
        match write_over(&a, &b) {
            Ok(()) => n += 1,
            Err(e) => failed = Some(Error::new(e.kind(), format!("{path}: {e}"))),
        }
    }
    // (of a version before the list: `gone` names all that ever was in it)
    let dropped = old.files.keys().chain(&new.gone).filter(|p| !new.files.contains_key(*p));
    for path in dropped {
        let p = to.join(path);
        if p.is_file() && std::fs::remove_file(&p).is_ok() {
            // (goes only when it is empty)
            let _ = p.parent().filter(|d| *d != to).map(std::fs::remove_dir);
        }
    }
    if let Some(e) = failed {
        return Err(Error::new(e.kind(), format!("{n} files written, then {e}")));
    }
    let same = std::fs::read(from.join(LIST))?;
    if std::fs::read(to.join(LIST)).ok().as_deref() != Some(&same[..]) {
        std::fs::write(to.join(LIST), same)?;
    }
    Ok(n)
}

fn write_over(a: &Path, b: &Path) -> std::io::Result<()> {
    if let Some(d) = b.parent() {
        std::fs::create_dir_all(d)?;
    }
    if std::fs::copy(a, b).is_ok() {
        return Ok(());
    }
    // (a copy keeps the read-only mark of a file unpacked from somewhere: out with it, once more)
    let _ = std::fs::metadata(b).map(|m| {
        let mut p = m.permissions();
        #[allow(clippy::permissions_set_readonly_false)]
        p.set_readonly(false);
        std::fs::set_permissions(b, p)
    });
    std::fs::copy(a, b).map(|_| ())
}
