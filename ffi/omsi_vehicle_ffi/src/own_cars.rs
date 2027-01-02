//! The editor's own cars (`assets/own_cars`, made by `tools/own_cars`; in the game `Vehicles/Feditor_Coches`): which of
//! the traffic's cars are such, their level of detail, the doors that open and shut, who is seen sitting in them, their
//! blinkers and revolutions. They have no script: all that moves on them is a variable written here (`VARS`), for the
//! traffic's (`Pool`) and for the one the player drives (`car_drive`). Without any of them about, a step costs one look.

use std::collections::HashMap;
use std::ffi::c_char;
use std::path::{Path, PathBuf};
use std::sync::{Arc, OnceLock};

use glam::{DVec2, DVec3};
use omsi_sim::ai_traffic::TrafficSim;
use omsi_sim::ai_traffic::control::Removal;
use omsi_sim::ai_traffic::curb::{Phase, dice};
use omsi_sim::ai_traffic::model::{Footprint, car_foot};
use omsi_sim::collision::Obb;
use omsi_sim::traffic::LaneKind;
use omsi_sim::{VehicleInstance, VehicleType};

use super::car_lamps::{Lamps, Now};
use super::{OoTraffic, next_rng, with_t};
use crate::{cstr, say};

const FOLDER: &str = "Feditor_Coches";

// ---------------------------------------------------------------- the catalogue

/// Metres in the car's frame: x right, y forward, z up, from the ground under its middle.
#[derive(Debug, Clone, PartialEq)]
pub struct Seat {
    pub hip: [f32; 3],
    #[allow(dead_code)] // (for whoever poses a figure on it)
    pub yaw_deg: f32,
    #[allow(dead_code)]
    pub back_deg: f32,
    /// The door it is reached by.
    pub door: u8,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Door {
    /// Its front edge, and from there its length backwards; the heights of its lower and upper edge.
    pub hinge: [f32; 3],
    pub len: f32,
    pub z0: f32,
    pub z1: f32,
    /// +1 on the car's right, -1 on its left.
    pub side: f32,
    pub max_deg: f32,
    /// How far it slides back (m); 0: it turns on its hinge.
    pub slides: f32,
}

#[derive(Debug, Clone)]
pub struct Model {
    pub file: &'static str,
    pub class: &'static str,
    pub es: &'static str,
    pub en: &'static str,
    /// Width, length, height.
    pub size: [f32; 3],
    #[allow(dead_code)]
    pub wheelbase: f32,
    #[allow(dead_code)]
    pub track: f32,
    #[allow(dead_code)]
    pub wheel_radius: f32,
    pub mass_kg: f32,
    pub power_kw: f32,
    pub top_kmh: f32,
    pub price: u32,
    pub rent_day: u32,
    /// 0 driver, 1 beside them, 2 rear left, 3 rear right.
    pub seats: Vec<Seat>,
    /// By number: 0 front left, 1 front right, 2 rear left, 3 rear right (None: it has no such door).
    pub doors: [Option<Door>; 4],
    pub tris: [u32; 4],
}

impl Model {
    pub fn door(&self, k: usize) -> Option<&Door> {
        self.doors.get(k)?.as_ref()
    }

    fn electric(&self) -> bool {
        self.en.to_ascii_lowercase().contains("electric")
    }

    /// How often it is met among its like.
    fn share(&self) -> f32 {
        match self.class {
            "hatch" | "sedan" | "suv" => 1.0,
            "familiar" => 0.8,
            "furgo" | "furgoneta" => 0.6,
            "taxi" => 0.7,
            "pickup" => 0.5,
            "patrullero" => 0.08,
            "ambulancia" => 0.05,
            "recolector" => 0.0, // (not in the place of a car)
            "grua" => 0.02, // (comes when it is called, `traffic_flats`)
            _ => 0.18, // (a sports car, a classic)
        }
    }
}

const CATALOGUE: &str = include_str!("../../../assets/own_cars/catalogo.txt");
/// The service vehicles: ambulance, patrol cars, refuse lorries.
const SERVICE: &str = include_str!("../../../assets/own_cars/catalogo_servicio.txt");

fn parse(text: &'static str) -> Vec<Model> {
    let mut out: Vec<Model> = Vec::new();
    for line in text.lines().map(str::trim) {
        let Some((what, rest)) = line.split_once(' ') else { continue };
        let words: Vec<&'static str> = rest.split_whitespace().collect();
        let n = |k: usize| words.get(k).and_then(|w| w.parse::<f32>().ok()).unwrap_or(0.0);
        if what == "coche" {
            if words.len() < 17 {
                continue;
            }
            out.push(Model {
                file: words[0],
                class: words[1],
                es: "",
                en: "",
                size: [n(2), n(3), n(4)],
                wheelbase: n(5),
                track: n(6),
                wheel_radius: n(7),
                mass_kg: n(8),
                power_kw: n(9),
                top_kmh: n(10),
                price: n(11) as u32,
                rent_day: n(12) as u32,
                seats: Vec::new(),
                doors: [None, None, None, None],
                tris: [n(13) as u32, n(14) as u32, n(15) as u32, n(16) as u32],
            });
            continue;
        }
        let Some(m) = out.last_mut() else { continue };
        match what {
            "es" => m.es = rest,
            "en" => m.en = rest,
            "asiento" => m.seats.push(Seat { hip: [n(0), n(1), n(2)], yaw_deg: n(3), back_deg: n(4), door: n(5) as u8 }),
            "puerta" => {
                if let Some(d) = m.doors.get_mut(n(0) as usize) {
                    *d = Some(Door { hinge: [n(1), n(2), n(3)], len: n(4), z0: n(5), z1: n(6), side: n(7), max_deg: n(8), slides: n(9) });
                }
            }
            _ => {}
        }
    }
    out
}

pub fn models() -> &'static [Model] {
    static ALL: OnceLock<Vec<Model>> = OnceLock::new();
    ALL.get_or_init(|| parse(CATALOGUE).into_iter().chain(parse(SERVICE)).collect())
}

/// The model a vehicle file is, None: not one of ours.
pub fn model_of(def: &omsi_vehicle::Vehicle) -> Option<&'static Model> {
    let folder = def.path.parent()?.file_name()?.to_str()?;
    if !folder.eq_ignore_ascii_case(FOLDER) {
        return None;
    }
    let file = def.path.file_name()?.to_str()?;
    models().iter().find(|m| m.file.eq_ignore_ascii_case(file))
}

// ---------------------------------------------------------------- one car: doors, seats, variables

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Ask {
    Shut,
    Ajar,
    Open,
}

/// How far open a door left ajar is.
pub const AJAR: f32 = 0.18;
/// Open enough to get through.
pub const WIDE: f32 = 0.75;

const VARS: [&str; 20] = [
    "coche_nivel",
    "coche_puerta_0",
    "coche_puerta_1",
    "coche_puerta_2",
    "coche_puerta_3",
    "coche_puerta_3_sale",
    "coche_asiento_0",
    "coche_asiento_1",
    "coche_asiento_2",
    "coche_asiento_3",
    "coche_ver_0",
    "coche_ver_1",
    "coche_ver_2",
    "coche_ver_3",
    "coche_guino_L",
    "coche_guino_R",
    "coche_giros",
    "coche_cuerpo",
    "coche_kmh",
    "coche_rpm",
];

/// What a door did in a step: its sound.
pub const OPENS: &str = "ev_coche_abre";
pub const SHUTS: &str = "ev_coche_cierra";

pub struct Body {
    pub model: &'static Model,
    open: [f32; 4],
    ask: [Ask; 4],
    /// The one the player drives: with all of its inside, the others with a simple one.
    pub mine: bool,
    /// Its needles: km/h and thousands of revolutions.
    pub dials: [f32; 2],
    /// Who is seen on each seat: 0 nobody, 1 or 2 a figure.
    pub seats: [u8; 4],
    /// The light bar, the siren, the taxi's signs.
    pub lamps: Lamps,
    /// Until then (traffic's clock) the people sit in it as they are on foot (`car_seats`): its own figures are not shown.
    people: f32,
    /// The variables as they were last written.
    was: [f32; VARS.len()],
}

impl Body {
    pub fn new(model: &'static Model) -> Self {
        Self { model, open: [0.0; 4], ask: [Ask::Shut; 4], seats: [0; 4], mine: false, dials: [0.0; 2], lamps: Lamps::new(model.class), people: f32::MIN, was: [f32::NAN; VARS.len()] }
    }

    pub fn open(&self, k: usize) -> f32 {
        self.open.get(k).copied().unwrap_or(0.0)
    }

    pub fn asked(&self, k: usize) -> Ask {
        self.ask.get(k).copied().unwrap_or(Ask::Shut)
    }

    pub fn ask(&mut self, k: usize, ask: Ask) {
        if self.model.door(k).is_some() {
            self.ask[k] = ask;
        }
    }

    pub fn shut_all(&mut self) {
        self.ask = [Ask::Shut; 4];
    }

    /// A door stands open or is on its way.
    pub fn busy(&self) -> bool {
        self.open.iter().any(|o| *o > 0.0) || self.ask.iter().any(|a| *a != Ask::Shut)
    }

    /// The doors move by `dt`; the sound of it, if any.
    pub fn turn(&mut self, dt: f32) -> Option<&'static str> {
        let mut heard = None;
        for (o, a) in self.open.iter_mut().zip(self.ask) {
            let (from, to) = (*o, [0.0, AJAR, 1.0][a as usize]);
            if from == to {
                continue;
            }
            // (pushed open and caught at the end; pulled shut faster and faster)
            *o = if to > from { (from + (0.35 + 1.9 * (to - from)) * dt).min(to) } else { (from - (0.7 + 1.5 * (1.0 - from)) * dt).max(to) };
            if from == 0.0 {
                heard = Some(OPENS);
            } else if *o == 0.0 {
                heard = Some(SHUTS);
            }
        }
        heard
    }

    fn values(&self, level: f32, hidden: bool, blink: [bool; 2], revs: f32) -> [f32; VARS.len()] {
        let on = |b: bool| if b { 1.0 } else { 0.0 };
        let mut v = [0.0; VARS.len()];
        v[0] = level;
        v[1..5].copy_from_slice(&self.open);
        v[5] = (self.open[3] * 8.0).min(1.0);
        for k in 0..4 {
            let who = self.seats[k];
            v[6 + k] = who as f32;
            // (near: everybody, the driver as one of two figures; further off the two in front, simply; then nobody)
            v[10 + k] = match (who, level as i32, k) {
                (0, _, _) => 0.0,
                _ if hidden => 0.0,
                (_, 0, 0) => who as f32,
                (_, 0, _) => 1.0,
                (_, 1, 0 | 1) => 11.0,
                _ => 0.0,
            };
        }
        v[14] = on(blink[0]);
        v[15] = on(blink[1]);
        v[16] = revs;
        v[18..20].copy_from_slice(&self.dials);
        v[17] = if level != 0.0 { 3.0 } else if self.mine { 2.0 } else { 0.0 };
        v
    }

    /// Writes what has changed into the vehicle.
    pub fn show(&mut self, v: &mut VehicleInstance, level: f32, blink: [bool; 2], revs: f32) {
        self.show_with(v, level, false, blink, revs);
    }

    /// `hidden`: without its own figures.
    fn show_with(&mut self, v: &mut VehicleInstance, level: f32, hidden: bool, blink: [bool; 2], revs: f32) {
        let now = self.values(level, hidden, blink, revs);
        for k in 0..VARS.len() {
            if now[k] != self.was[k] {
                v.set_var(VARS[k], now[k]);
            }
        }
        self.was = now;
    }

    /// Only the doors, between two looks at the rest.
    fn show_doors(&mut self, v: &mut VehicleInstance) {
        for k in 0..5 {
            let x = if k < 4 { self.open[k] } else { (self.open[3] * 8.0).min(1.0) };
            if x != self.was[1 + k] {
                v.set_var(VARS[1 + k], x);
                self.was[1 + k] = x;
            }
        }
    }

    /// Its open doors as boxes in the world, the car at `at` heading `heading` degrees.
    pub fn boxes(&self, car: u64, at: DVec3, heading: f64, out: &mut Vec<DoorBox>) {
        for (k, d) in self.model.doors.iter().enumerate() {
            let (Some(d), open) = (d, self.open[k]) else { continue };
            if open > 0.02 {
                out.push(door_box(self.model, d, k as u8, car, at, heading, open, self.ask[k] != Ask::Open));
            }
        }
    }
}

/// Blinkers on and off, as a relay does it.
pub fn blinks(time: f32) -> bool {
    (time * 1.45).rem_euclid(1.0) < 0.5
}

/// The engine's sound for the speed: 0 off, 0.27 idling, 1 as recorded.
fn revs(model: &Model, kmh: f32, on: bool) -> f32 {
    const GEARS: [f32; 7] = [0.0, 18.0, 36.0, 58.0, 84.0, 112.0, 190.0];
    if !on {
        return 0.0;
    }
    if model.electric() {
        return (0.25 + kmh / 95.0).min(1.6);
    }
    let g = GEARS[..6].iter().rposition(|&g| kmh >= g).unwrap_or(0);
    let t = ((kmh - GEARS[g]) / (GEARS[g + 1] - GEARS[g])).clamp(0.0, 1.0);
    if g == 0 { 0.27 + 0.6 * t } else { 0.55 + 0.42 * t }
}

// ---------------------------------------------------------------- the open doors

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct DoorBox {
    pub car: u64,
    #[allow(dead_code)]
    pub door: u8,
    #[allow(dead_code)]
    pub open: f32,
    /// Not (yet) opened: somebody waits behind it for a gap.
    #[allow(dead_code)]
    pub ajar: bool,
    pub center: DVec2,
    /// Along the door.
    pub fwd: DVec2,
    pub half_len: f32,
    pub half_w: f32,
    pub z0: f64,
    pub z1: f64,
    /// How far it stands out of the car's side (m).
    #[allow(dead_code)]
    pub out: f32,
}

/// A door's middle, the way it points and how far out of the car's side it stands, in the car's frame.
fn swung(d: &Door, half_w: f32, open: f32) -> ([f32; 2], [f32; 2], f32) {
    if d.slides > 0.0 {
        let off = 0.07 * (open * 8.0).min(1.0);
        return ([d.hinge[0] + d.side * off, d.hinge[1] - d.len * 0.5 - d.slides * open], [0.0, -1.0], (d.hinge[0].abs() + off + 0.03 - half_w).max(0.0));
    }
    let (sin, cos) = (open * d.max_deg).to_radians().sin_cos();
    let along = [d.side * sin, -cos];
    ([d.hinge[0] + along[0] * d.len * 0.5, d.hinge[1] + along[1] * d.len * 0.5], along, (d.hinge[0].abs() + d.len * sin - half_w).max(0.0))
}

#[allow(clippy::too_many_arguments)]
fn door_box(m: &Model, d: &Door, k: u8, car: u64, at: DVec3, heading: f64, open: f32, ajar: bool) -> DoorBox {
    let (sin, cos) = heading.to_radians().sin_cos();
    let turn = |p: [f32; 2]| DVec2::new(p[0] as f64 * cos + p[1] as f64 * sin, -p[0] as f64 * sin + p[1] as f64 * cos);
    let (mid, along, out) = swung(d, m.size[0] * 0.5, open);
    DoorBox { car, door: k, open, ajar, center: at.truncate() + turn(mid), fwd: turn(along), half_len: d.len * 0.5, half_w: 0.06, z0: at.z + d.z0 as f64, z1: at.z + d.z1 as f64, out }
}

/// Beside door `side` of `me`, between `y0` and `y1` along it and out to `reach` from its side: does `other`, going on
/// as it does, get in there within `secs`?
fn gets_in_the_way(me: &Footprint, side: f64, y: (f64, f64), reach: f64, other: &Footprint, secs: f32) -> bool {
    if (other.z - me.z).abs() > 3.0 {
        return false;
    }
    let rel = other.center - me.center;
    let (f, r) = (me.fwd, me.right * side);
    let half = |axis: DVec2| other.fwd.dot(axis).abs() * other.half_len + other.right.dot(axis).abs() * other.half_w;
    let (hy, hx) = (half(f), half(r));
    let v = other.fwd * other.speed as f64;
    let (x, y0, vx, vy) = (rel.dot(r), rel.dot(f), v.dot(r), v.dot(f));
    let n = (secs / 0.15).ceil().max(1.0) as usize;
    (0..=n).any(|k| {
        let t = secs as f64 * k as f64 / n as f64;
        let (px, py) = (x + vx * t, y0 + vy * t);
        // (one that is mostly in line with the car, before or behind it, is parked as it is)
        px - hx < me.half_w + reach && px + hx > me.half_w + 0.05 && py - hy < y.1 && py + hy > y.0
    })
}

// ---------------------------------------------------------------- those of the traffic

struct Own {
    body: Body,
    level: f32,
    revs: f32,
    /// The look that saw it last.
    look: u32,
}

#[derive(Default)]
pub struct Pool {
    /// 0 the map's cars, 1 mixed, 2 only our own, 3 the same with their files still on the way into the game.
    mode: i32,
    types: Vec<(Arc<VehicleType>, &'static Model)>,
    reading: Option<std::thread::JoinHandle<Vec<VehicleType>>>,
    read: bool,
    /// since when only ours are wanted
    asked: Option<std::time::Instant>,
    /// The map has no cars of its own: ours are its only group.
    alone: bool,
    /// The map's own lists name some of ours.
    listed: Option<bool>,
    cars: HashMap<u64, Own>,
    boxes: Vec<DoorBox>,
    looked: f32,
    look: u32,
}

/// Seen as high as this at least (m), below how many pixels the second, third and fourth level show: a car's from 24, 72
/// and 244 m on, a lorry's from 48, 143 and 480, on a screen 1080 lines high through a 45 degree lens; a level is left
/// again only this much bigger.
const TALL: f32 = 1.5;
const SMALL: [f32; 3] = [80.0, 27.0, 8.0];
const BACK: f32 = 1.14;
/// With a door open or somebody getting in it stays whole up to here (m).
const WHOLE: f32 = 70.0;

/// How high it counts as: a long one shows more of itself than its height says.
fn tall(m: &Model) -> f32 {
    TALL.max(m.size[2]).max(0.34 * m.size[1])
}

fn pixels(tall: f32, d: f32, fov: f32, height: f32) -> f32 {
    tall * height / (2.0 * (fov.clamp(4.0, 130.0).to_radians() * 0.5).tan() * d.max(0.5))
}

fn level(is: f32, px: f32) -> f32 {
    SMALL.iter().enumerate().filter(|(k, small)| px < if is > *k as f32 + 0.5 { **small * BACK } else { **small }).count() as f32
}

/// Who sits in a car on the road: always the same for the same one.
fn aboard(seed: u64, m: &Model) -> [u8; 4] {
    let taxi = m.class == "taxi";
    let share = [1.0, if taxi { 0.05 } else { 0.32 }, if taxi { 0.25 } else { 0.12 }, if taxi { 0.55 } else { 0.16 }];
    let mut s = [0u8; 4];
    for (k, s) in s.iter_mut().enumerate().take(m.seats.len()) {
        if k == 0 || dice(seed, 80 + k as u64) < share[k] {
            *s = figure(seed, k);
        }
    }
    s
}

pub fn figure(seed: u64, seat: usize) -> u8 {
    1 + (dice(seed, 90 + seat as u64) < 0.5) as u8
}

/// A car of the map one of ours may drive in place of: no lorry, bus, two-wheeler or emergency vehicle.
fn is_car(def: &omsi_vehicle::Vehicle) -> bool {
    const DUTY: [&str; 9] = ["poli", "ambul", "kranken", "rettung", "notarzt", "feuerwehr", "bomber", "fire", "patrul"];
    let bb = def.bounding_box.unwrap_or([1.8, 4.4, 1.5, 0.0, 0.0, 0.75]);
    let path = def.path.to_string_lossy().replace('\\', "/").to_ascii_lowercase();
    let near = path.rsplit('/').take(2).collect::<Vec<_>>().join("/");
    (1.3..2.25).contains(&bb[0]) && (2.2..6.3).contains(&bb[1]) && def.mass < 3.6 && def.ai_veh_type < 2 && !DUTY.iter().any(|w| near.contains(w))
}

/// The type for a new car of the traffic on lane `li`, for which the map's lists gave `ty`.
pub fn instead(t: &mut OoTraffic, li: usize, ty: Arc<VehicleType>) -> Arc<VehicleType> {
    let p = &t.own_cars;
    if p.mode == 0 || p.types.is_empty() || !is_car(&ty.def) || model_of(&ty.def).is_some() {
        return ty;
    }
    if p.mode == 1 && next_rng(&mut t.rng) >> 63 == 0 {
        return ty;
    }
    let Some(lane) = t.sim.net.lanes.get(li) else { return ty };
    let open: Vec<_> = t.own_cars.types.iter().filter(|x| lane.allows(x.0.def.ai_veh_type)).collect();
    let all: f32 = open.iter().map(|x| x.1.share()).sum();
    let mut left = (next_rng(&mut t.rng) >> 40) as f32 / (1u64 << 24) as f32 * all;
    let pick = open.iter().find(|x| {
        left -= x.1.share();
        left < 0.0
    });
    pick.or(open.last()).map_or(ty, |x| x.0.clone())
}

/// How often a paint is seen: the greys and blues of any street, then every other colour; dirty and worn ones less.
fn paint_share(class: &str, name: &str) -> u64 {
    let name = name.trim().to_ascii_lowercase();
    let colour = match name.split_whitespace().next().unwrap_or("") {
        "amarillo" if class == "taxi" => 6,
        "blanco" | "plata" | "grafito" | "negro" => 3,
        "azul" | "rojo" => 2,
        _ => 1,
    };
    colour * if name.ends_with("sucio") || name.ends_with("gastado") { 1 } else { 3 }
}

/// The paint of a car that appears. openOMSI keeps to four a type (`AI_SCHEMES`: a bus' is a whole set of big pictures);
/// ours share theirs, a few kilobytes each, so any of them may come.
pub fn scheme(sim: &TrafficSim, ty: &VehicleType, pick: u64) -> Option<usize> {
    let Some(m) = model_of(&ty.def) else { return sim.ai_scheme(ty, pick) };
    let all: u64 = ty.paint_schemes.iter().map(|p| paint_share(m.class, &p.name)).sum();
    let mut left = pick % all.max(1);
    ty.paint_schemes.iter().position(|p| {
        let one = paint_share(m.class, &p.name);
        let here = left < one;
        left = left.saturating_sub(one);
        here
    })
}

fn load(root: &Path, known: &[String]) -> Vec<VehicleType> {
    let dir = root.join("Vehicles").join(FOLDER);
    let mut out = Vec::new();
    for m in models().iter().filter(|m| !known.iter().any(|k| k.eq_ignore_ascii_case(m.file))) {
        let f = dir.join(m.file);
        if !f.is_file() {
            continue;
        }
        match VehicleType::load_ai(root, &f) {
            Ok(ty) => out.push(ty),
            Err(e) => say(1, &format!("traffic: own car {}: {e}", m.file)),
        }
    }
    out
}

/// Reads the types on a thread of its own, takes them over once they are there.
fn collect(t: &mut OoTraffic) {
    if t.own_cars.read {
        return;
    }
    let Some(job) = &t.own_cars.reading else {
        let root = t.root.clone();
        let known: Vec<String> = t.sim.types.iter().filter_map(|x| model_of(&x.0.def)).map(|m| m.file.to_string()).collect();
        t.own_cars.reading = std::thread::Builder::new().name("own-cars".into()).spawn(move || load(&root, &known)).ok();
        t.own_cars.read = t.own_cars.reading.is_none();
        return;
    };
    if !job.is_finished() {
        return;
    }
    let found = t.own_cars.reading.take().and_then(|j| j.join().ok()).unwrap_or_default();
    t.own_cars.read = true;
    let found: Vec<Arc<VehicleType>> = found.into_iter().map(Arc::new).collect();
    let listed: Vec<Arc<VehicleType>> = t.sim.types.iter().map(|x| x.0.clone()).filter(|ty| model_of(&ty.def).is_some()).collect();
    if t.sim.groups.is_empty() && !found.is_empty() {
        t.own_cars.alone = true;
        t.sim.groups.push(omsi_map::ailists::UnschedGroup { name: FOLDER.into(), factor: 1.0, densities: vec![(0, Vec::new())] });
        t.sim.group_uvg.push(None);
    }
    // (in the traffic's list too, though never drawn from it where the map has cars: a parked one of ours that drives
    //  off is looked up there. In front: the last of the list is what a rounding error picks)
    for ty in &found {
        t.sim.types.insert(0, (ty.clone(), 0.0, LaneKind::Street, 0));
    }
    t.own_cars.types = found.into_iter().chain(listed).filter_map(|ty| model_of(&ty.def).map(|m| (ty, m))).collect();
    weigh(t);
    say(0, &format!("traffic: {} cars of the editor's own", t.own_cars.types.len()));
}

/// On a map without cars ours are drawn from the traffic's own list.
fn weigh(t: &mut OoTraffic) {
    if !t.own_cars.alone {
        return;
    }
    let on = t.own_cars.mode != 0;
    for x in t.sim.types.iter_mut() {
        if let Some(m) = model_of(&x.0.def) {
            x.1 = if on { m.share() } else { 0.0 };
        }
    }
}

/// Before each step of the traffic: doors every time, the rest ten times a second.
pub fn step(t: &mut OoTraffic, center: DVec3, dt: f32) {
    if matches!(t.own_cars.mode, 1 | 2) {
        collect(t);
    }
    let listed = *t.own_cars.listed.get_or_insert_with(|| t.sim.types.iter().any(|x| model_of(&x.0.def).is_some()));
    t.own_cars.boxes.clear();
    if t.own_cars.types.is_empty() && !listed {
        return;
    }
    let now = t.sim.time;
    if (now - t.own_cars.looked).abs() >= 0.1 {
        retire(t, center);
        look(t, center, now);
    }
    let Pool { cars, boxes, .. } = &mut t.own_cars;
    for (id, own) in cars.iter_mut().filter(|c| c.1.body.busy()) {
        let Some(c) = t.sim.index_of.get(id).and_then(|&k| t.sim.cars.get_mut(k)).filter(|c| c.id == *id) else { continue };
        // (nobody drives with a door open)
        if c.state.speed.abs() > 1.5 {
            own.body.shut_all();
        }
        if let Some(e) = own.body.turn(dt) {
            if own.level == 0.0 {
                c.vehicle.host.fired_triggers.push(e.to_string());
            }
        }
        own.body.show_doors(&mut c.vehicle);
        own.body.boxes(*id, c.vehicle.position, c.vehicle.heading, boxes);
    }
}

/// Only ours are wanted and they are not at hand yet: nobody new on the road until they are (a second or so), or it
/// fills up with the map's cars, which stay for minutes.
pub fn waits(t: &OoTraffic) -> bool {
    let p = &t.own_cars;
    // (not for long: read from a slow disk they took minutes, and the streets emptied meanwhile)
    (p.mode == 3 || (p.mode == 2 && !p.read)) && p.asked.is_none_or(|a| a.elapsed().as_secs() < 10)
}

/// `to` from the eye, which looks along `ahead`: far enough, and not in the picture.
fn unseen(to: DVec2, ahead: DVec2) -> bool {
    to.length() > 90.0 && to.normalize_or_zero().dot(ahead) < 0.2
}

/// Only ours are wanted: a car of the map still on the road (from before the option was changed, or one that stood
/// parked) goes once nobody sees it, one a look; `populate` puts one of ours in its place.
fn retire(t: &mut OoTraffic, center: DVec3) {
    if t.own_cars.mode != 2 || t.own_cars.types.is_empty() {
        return;
    }
    let ahead = t.view.map_or(DVec2::ZERO, |v| DVec2::new(v.0[0], v.0[1]).normalize_or_zero());
    let old = t.sim.cars.iter().position(|c| {
        c.bus.is_none() && c.rider.is_none() && !c.on_call && c.curb.is_none()
            && unseen((c.vehicle.position - center).truncate(), ahead)
            && is_car(&c.vehicle.ty.def)
            && model_of(&c.vehicle.ty.def).is_none()
    });
    if let Some(i) = old {
        let _ = t.sim.take_off(i, Removal::Finished);
    }
}

fn look(t: &mut OoTraffic, center: DVec3, now: f32) {
    let fov = t.view.map_or(45.0, |v| v.1);
    let height = t.two_wheels.height();
    let p = &mut t.own_cars;
    p.looked = now;
    p.look = p.look.wrapping_add(1);
    for c in t.sim.cars.iter_mut() {
        let phase = c.curb.as_ref().map(|q| q.phase);
        let parked = matches!(phase, Some(Phase::Parked | Phase::WaitOut | Phase::Towed));
        let own = match p.cars.get_mut(&c.id) {
            Some(o) => o,
            None => {
                if c.vehicle.var(VARS[0]).is_none() {
                    continue;
                }
                let Some(m) = model_of(&c.vehicle.ty.def) else { continue };
                let mut body = Body::new(m);
                body.lamps.meets(c.seed);
                if !parked {
                    body.seats = aboard(c.seed, m);
                }
                p.cars.entry(c.id).or_insert(Own { body, level: 0.0, revs: 0.0, look: 0 })
            }
        };
        own.look = p.look;
        let d = (c.vehicle.position - center).length() as f32;
        if parked && d > 160.0 {
            own.body.seats = [0; 4]; // (got out where nobody looks)
        } else if own.body.seats[0] == 0 && !parked && phase != Some(Phase::Double) {
            own.body.seats[0] = figure(c.seed, 0); // (it does not drive by itself)
        }
        own.level = if d < WHOLE && own.body.busy() { 0.0 } else { level(own.level, pixels(tall(own.body.model), d, fov, height)) };
        let to = revs(own.body.model, c.state.speed.abs() * 3.6, !parked);
        own.revs += (to - own.revs) * 0.4;
        if (to - own.revs).abs() < 0.004 {
            own.revs = to;
        }
        let beat = blinks(now + (c.id % 64) as f32 * 0.07);
        let lamp = |v: &VehicleInstance, name| beat && v.var(name).is_some_and(|x| x > 0.5);
        let blink = [lamp(&c.vehicle, "AI_Blinker_L"), lamp(&c.vehicle, "AI_Blinker_R")];
        let hidden = now < own.body.people;
        own.body.show_with(&mut c.vehicle, own.level, hidden, blink, own.revs);
        let about = Now {
            clock: now + (c.id % 16) as f32 * 0.11,
            night: c.vehicle.var("AI_Light").is_some_and(|x| x > 0.5),
            driven: !parked && own.body.seats[0] != 0,
            taken: own.body.seats[1..].iter().any(|s| *s != 0),
            speed: c.state.speed.abs(),
        };
        own.body.lamps.show(&mut c.vehicle, &about);
    }
    let look = p.look;
    p.cars.retain(|_, o| o.look == look);
}

/// The door is to be shut, left ajar or open; it moves by itself.
pub fn ask_door(t: &mut OoTraffic, car: u64, door: usize, ask: Ask) {
    if let Some(o) = t.own_cars.cars.get_mut(&car) {
        o.body.ask(door, ask);
    }
}

/// How far each door is open, 0..1.
#[allow(dead_code)] // (the people's)
pub fn doors(t: &OoTraffic, car: u64) -> [f32; 4] {
    t.own_cars.cars.get(&car).map_or([0.0; 4], |o| o.body.open)
}

/// One of ours on the road, as it is.
pub fn body_mut(t: &mut OoTraffic, car: u64) -> Option<&mut Body> {
    t.own_cars.cars.get_mut(&car).map(|o| &mut o.body)
}

pub fn body(t: &OoTraffic, car: u64) -> Option<&Body> {
    t.own_cars.cars.get(&car).map(|o| &o.body)
}

/// One of ours seen from near, with all of its inside.
pub fn near_body(t: &OoTraffic, car: u64) -> Option<&Body> {
    t.own_cars.cars.get(&car).filter(|o| o.level == 0.0).map(|o| &o.body)
}

/// The people are drawn in it (`car_seats`): not its own figures as well, for the next moment.
pub fn seen_as_people(t: &mut OoTraffic, car: u64) {
    let now = t.sim.time;
    if let Some(o) = t.own_cars.cars.get_mut(&car) {
        o.body.people = now + 0.5;
    }
}

/// Who is seen on a seat (1 or 2, a figure); None: nobody.
pub fn sit(t: &mut OoTraffic, car: u64, seat: usize, who: Option<u8>) {
    if let Some(o) = t.own_cars.cars.get_mut(&car) {
        if seat < o.body.model.seats.len() {
            o.body.seats[seat] = who.map_or(0, |w| w.clamp(1, 2));
        }
    }
}

/// The doors that stand open, in the world.
pub fn door_boxes(t: &OoTraffic) -> &[DoorBox] {
    &t.own_cars.boxes
}

/// Nobody - car, motorbike, bicycle, the player - comes by where the door opens within `secs`.
pub fn clear_to_open(t: &OoTraffic, car: u64, door: usize, secs: f32) -> bool {
    let Some(me) = t.sim.index_of.get(&car).and_then(|&k| t.sim.cars.get(k)).filter(|c| c.id == car) else { return true };
    let Some(d) = model_of(&me.vehicle.ty.def).and_then(|m| m.door(door)) else { return true };
    let mut foot = car_foot(me, 0.0);
    foot.center = me.vehicle.position.truncate();
    let (_, _, out) = swung(d, foot.half_w as f32, 1.0);
    // (the door, and whoever steps out behind it)
    let (y, reach) = ((d.hinge[1] as f64 - d.len as f64 - 0.4, d.hinge[1] as f64 + 0.3), out.max(0.75) as f64 + 0.15);
    let hits = |o: &Footprint| gets_in_the_way(&foot, d.side as f64, y, reach, o, secs);
    let boxed = |b: &omsi_sim::ai_traffic::model::PlayerBox| {
        let h = b.1.to_radians();
        Footprint { car: usize::MAX, center: b.0.truncate(), fwd: DVec2::new(h.sin(), h.cos()), right: DVec2::new(h.cos(), -h.sin()), half_len: b.2 as f64, half_w: b.3 as f64, speed: b.4, z: b.0.z }
    };
    !t.sim.cars.iter().filter(|c| c.id != car && (c.vehicle.position - me.vehicle.position).length_squared() < 120.0 * 120.0).any(|c| hits(&car_foot(c, 0.0)))
        && !t.player.iter().chain(t.sim.others.iter().map(|o| &o.1)).any(|b| hits(&boxed(b)))
}

/// The open doors near `at` as what the player's vehicle runs into: light, and the car's they hang on.
pub fn obstacles(t: &OoTraffic, at: DVec3, radius: f64) -> Vec<Obb> {
    let near = |b: &&DoorBox| (b.center - at.truncate()).length() < radius;
    t.own_cars.boxes.iter().filter(near).map(|b| Obb { center: b.center, half: DVec2::new(b.half_w as f64, b.half_len as f64), heading: b.fwd.x.atan2(b.fwd.y), z0: b.z0, z1: b.z1, ..Obb::point(DVec3::ZERO, 0.0) }.moving(DVec2::ZERO, 45.0, b.car)).collect()
}

// ---------------------------------------------------------------- the editor's side

/// Which cars the traffic is made of: 0 the map's, 1 half of them our own, 2 ours only (lorries, buses and emergency
/// vehicles stay the map's).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_own_cars(t: *mut OoTraffic, mode: i32) {
    with_t(t, (), |t| {
        t.own_cars.mode = mode.clamp(0, 3);
        if t.own_cars.mode < 2 {
            t.own_cars.asked = None;
        } else {
            t.own_cars.asked.get_or_insert_with(std::time::Instant::now);
        }
        weigh(t);
    })
}

/// The open doors, 8 floats each (x y z0 z1, the way along it x y, half length, half width), at most `cap`; how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_doors(t: *mut OoTraffic, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let n = t.own_cars.boxes.len().min(cap);
        for (k, b) in t.own_cars.boxes.iter().take(n).enumerate() {
            let v = [b.center.x as f32, b.center.y as f32, b.z0 as f32, b.z1 as f32, b.fwd.x as f32, b.fwd.y as f32, b.half_len, b.half_w];
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out.add(k * 8), 8) };
        }
        n
    })
}

/// Puts the editor's own cars (`from`: its `assets/own_cars`) into `Vehicles/Feditor_Coches`, as
/// `oo_two_wheels_install` does with the two-wheelers. Returns the number of files written, -1 when it could not.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_cars_install(from: *const c_char) -> i32 {
    crate::guard(-1, || {
        let (Some(g), Some(from)) = (crate::global(), unsafe { cstr(from) }) else { return -1 };
        let from = PathBuf::from(from);
        if !from.is_dir() || !g.root.join("Vehicles").is_dir() {
            return -1;
        }
        match super::two_wheels::renew(&from, &g.root.join("Vehicles").join(FOLDER)) {
            Ok(n) => {
                if n > 0 {
                    say(0, &format!("own cars: {n} files put into Vehicles/{FOLDER}"));
                }
                n
            }
            Err(e) => {
                say(1, &format!("own cars not put into the game: {e}"));
                -1
            }
        }
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_own_cars_count() -> i32 {
    crate::guard(0, || models().len() as i32)
}

/// See `oo_vehicle.h`.
#[repr(C)]
pub struct OoOwnCar {
    pub file: [c_char; 32],
    pub kind: [c_char; 16],
    pub es: [c_char; 64],
    pub en: [c_char; 64],
    pub size: [f32; 3],
    pub mass_kg: f32,
    pub power_kw: f32,
    pub top_kmh: f32,
    pub price: i32,
    pub rent_day: i32,
    pub seats: i32,
    pub doors: i32,
    pub tris: [i32; 4],
}

fn text<const N: usize>(s: &str) -> [c_char; N] {
    let mut end = s.len().min(N - 1);
    while !s.is_char_boundary(end) {
        end -= 1;
    }
    let mut out = [0; N];
    for (o, b) in out.iter_mut().zip(&s.as_bytes()[..end]) {
        *o = *b as c_char;
    }
    out
}

/// Car `i` of the catalogue; 1, 0: there is none.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_cars_info(i: i32, out: *mut OoOwnCar) -> i32 {
    crate::guard(0, || {
        let Some(m) = usize::try_from(i).ok().and_then(|i| models().get(i)).filter(|_| !out.is_null()) else { return 0 };
        let q = OoOwnCar {
            file: text(m.file),
            kind: text(m.class),
            es: text(m.es),
            en: text(m.en),
            size: m.size,
            mass_kg: m.mass_kg,
            power_kw: m.power_kw,
            top_kmh: m.top_kmh,
            price: m.price as i32,
            rent_day: m.rent_day as i32,
            seats: m.seats.len() as i32,
            doors: m.doors.iter().flatten().count() as i32,
            tris: m.tris.map(|t| t as i32),
        };
        unsafe { out.write(q) };
        1
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn model(file: &str) -> &'static Model {
        models().iter().find(|m| m.file == file).unwrap()
    }

    #[test]
    fn a_street_shows_every_colour() {
        let read = |f: &str| {
            let s = std::fs::read_to_string(Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets/own_cars/texture").join(f)).unwrap();
            let l: Vec<String> = s.lines().map(|x| x.trim().to_string()).collect();
            let mut v: Vec<String> = l.windows(2).filter(|w| w[0] == "[item]").map(|w| w[1].clone()).collect();
            v.dedup();
            v
        };
        let all = read("todos/todos.cti");
        assert!(all.len() > 20);
        let sum: u64 = all.iter().map(|n| paint_share("sedan", n)).sum();
        for n in &all {
            let one = paint_share("sedan", n);
            assert!(one > 0 && one * 8 < sum, "{n}: seen, and no more than one in eight");
        }
        assert!(paint_share("sedan", "Blanco limpio") > paint_share("sedan", "Naranja limpio"));
        assert!(paint_share("taxi", "Amarillo limpio") > paint_share("taxi", "Blanco limpio"));
    }

    #[test]
    fn the_catalogue_is_whole() {
        assert_eq!((parse(CATALOGUE).len(), parse(SERVICE).len(), models().len()), (30, 7, 37));
        for m in models() {
            let service = parse(SERVICE).iter().any(|s| s.file == m.file);
            assert!(!m.es.is_empty() && !m.en.is_empty() && m.es.len() < 64 && m.en.len() < 64, "{}", m.file);
            assert!(m.seats.len() == 2 || m.seats.len() == 4, "{}", m.file);
            assert!(m.door(0).is_some_and(|d| d.side < 0.0) && m.door(1).is_some_and(|d| d.side > 0.0));
            for s in &m.seats {
                let d = m.door(s.door as usize).expect("a seat is reached by a door it has");
                assert!(d.side * s.hip[0] > 0.0, "{}: on its own side", m.file);
                assert!(s.hip[0].abs() < m.size[0] * 0.5 && s.hip[1].abs() < m.size[1] * 0.5);
            }
            // each level is a fraction of the one before, the first within what a street full of them may cost
            // (the service ones carry their light bars and lettering further, and there are few of them)
            assert!(m.tris[0] <= 13_000 && m.tris[1] <= 3_210 && m.tris[2] <= if service { 1_960 } else { 1_000 } && m.tris[3] <= 310, "{}", m.file);
            assert!(m.mass_kg > 500.0 && m.power_kw > 20.0 && m.top_kmh >= 80.0 && m.price > 0 && m.rent_day > 0);
        }
        assert!(model_of(&omsi_vehicle::Vehicle { path: "x/Vehicles/feditor_coches/HATCH_A.ovh".into(), ..Default::default() }).is_some());
        assert!(model_of(&omsi_vehicle::Vehicle { path: "x/Vehicles/Golf/hatch_a.ovh".into(), ..Default::default() }).is_none());
    }

    #[test]
    fn a_door_opens_waits_ajar_and_shuts() {
        let mut b = Body::new(model("hatch_b.ovh"));
        assert!(!b.busy());
        let run = |b: &mut Body, secs: f32| {
            let mut heard = Vec::new();
            for _ in 0..(secs * 60.0) as usize {
                let was = b.open(0);
                heard.extend(b.turn(1.0 / 60.0));
                assert!((b.open(0) - was).abs() < 0.05, "no jump");
            }
            heard
        };
        b.ask(0, Ask::Ajar);
        assert_eq!(run(&mut b, 1.5), [OPENS]);
        assert_eq!(b.open(0), AJAR);
        b.ask(0, Ask::Open);
        assert!(run(&mut b, 0.9).is_empty() && b.open(0) > WIDE, "{}", b.open(0));
        run(&mut b, 1.5);
        assert_eq!(b.open(0), 1.0);
        b.ask(0, Ask::Shut);
        assert_eq!(run(&mut b, 1.2), [SHUTS]);
        assert!(!b.busy() && b.open(0) == 0.0);
        // (a door it does not have)
        let mut two = Body::new(model("hatch_a.ovh"));
        two.ask(2, Ask::Open);
        assert!(!two.busy());
    }

    #[test]
    fn an_open_door_stands_out_beside_the_car() {
        let m = model("hatch_b.ovh");
        let mut b = Body::new(m);
        (b.open[0], b.ask[0]) = (1.0, Ask::Open);
        let mut out = Vec::new();
        // heading east: its left is north
        b.boxes(7, DVec3::new(100.0, 50.0, 2.0), 90.0, &mut out);
        let d = out[0];
        assert!(out.len() == 1 && d.car == 7 && !d.ajar);
        assert!(d.center.y > 50.0 + m.size[0] as f64 * 0.5 && d.center.x > 100.0, "{d:?}");
        assert!((0.7..1.2).contains(&d.out) && d.z0 > 2.0 && d.z1 < 2.0 + m.size[2] as f64);
        // its free end is the further out
        let tip = d.center + d.fwd * d.half_len as f64;
        assert!(tip.y > d.center.y && (tip.y - 50.0 - m.size[0] as f64 * 0.5 - d.out as f64).abs() < 1e-3);
        out.clear();
        (b.open[0], b.ask[0]) = (AJAR, Ask::Ajar);
        b.boxes(7, DVec3::ZERO, 0.0, &mut out);
        assert!(out[0].ajar && out[0].out < 0.4 && out[0].center.x < 0.0);
        // the van's side door slides back along it
        let van = model("furgo_a.ovh");
        let side = van.door(3).unwrap();
        assert!(side.slides > 0.3);
        let (shut, open) = (swung(side, van.size[0] * 0.5, 0.0), swung(side, van.size[0] * 0.5, 1.0));
        assert!(open.0[1] < shut.0[1] - 0.3 && open.2 < 0.2);
    }

    fn foot(x: f64, y: f64, heading: f64, speed: f32) -> Footprint {
        let h = heading.to_radians();
        Footprint { car: 0, center: DVec2::new(x, y), fwd: DVec2::new(h.sin(), h.cos()), right: DVec2::new(h.cos(), -h.sin()), half_len: 2.1, half_w: 0.88, speed, z: 0.0 }
    }

    #[test]
    fn whoever_gets_out_sees_who_comes() {
        let me = foot(0.0, 0.0, 0.0, 0.0);
        let left = |o: &Footprint, secs| gets_in_the_way(&me, -1.0, (-0.8, 1.1), 1.2, o, secs);
        // up the lane beside it from behind, at 50 km/h: 40 m off it is there in 3 s
        let from_behind = foot(-2.4, -40.0, 0.0, 13.9);
        assert!(left(&from_behind, 4.0) && !left(&from_behind, 1.5));
        // the same one two lanes over, or gone by already, or on the other side
        assert!(!left(&foot(-5.6, -40.0, 0.0, 13.9), 4.0));
        assert!(!left(&foot(-2.4, 6.0, 0.0, 13.9), 4.0));
        assert!(!left(&foot(2.4, -40.0, 0.0, 13.9), 4.0));
        // the parked ones before and behind it are in nobody's way; one double-parked beside it is
        assert!(!left(&foot(0.1, -5.0, 0.0, 0.0), 4.0) && !left(&foot(-0.1, 5.0, 0.0, 0.0), 4.0));
        assert!(left(&foot(-2.4, 0.0, 0.0, 0.0), 4.0));
        // on a bridge over it
        assert!(!left(&Footprint { z: 6.0, ..from_behind }, 4.0));
    }

    #[test]
    fn the_detail_goes_by_the_size_on_the_screen_without_flicker() {
        let at = |tall: f32, d: f32| level(0.0, pixels(tall, d, 45.0, 1080.0));
        assert_eq!([8.0, 35.0, 100.0, 260.0].map(|d| at(1.5, d)), [0.0, 1.0, 2.0, 3.0]);
        assert_eq!([35.0, 100.0, 260.0, 520.0].map(|d| at(3.0, d)), [0.0, 1.0, 2.0, 3.0]);
        for edge in SMALL {
            let (mut is, mut changes) = (level(0.0, edge * 1.3), 0);
            for k in 0..100 {
                let new = level(is, edge * if k % 2 == 0 { 0.98 } else { 1.05 });
                changes += (new != is) as u32;
                is = new;
            }
            assert_eq!(changes, 1);
        }
    }

    #[test]
    fn who_is_seen_goes_by_the_detail() {
        let mut b = Body::new(model("sedan_a.ovh"));
        b.seats = [2, 1, 2, 0];
        let see = |b: &Body, l: f32| b.values(l, false, [false; 2], 0.0)[10..14].to_vec();
        assert_eq!(see(&b, 0.0), [2.0, 1.0, 1.0, 0.0]);
        assert_eq!(see(&b, 1.0), [11.0, 11.0, 0.0, 0.0]);
        assert_eq!(see(&b, 2.0), [0.0; 4]);
        let m = model("hatch_b.ovh");
        let n = (0..2000).map(|s| aboard(s, m)).filter(|a| a[1] > 0).count();
        assert!((450..850).contains(&n), "{n} of 2000 with somebody beside the driver");
        assert!((0..200).all(|s| aboard(s, m)[0] > 0 && aboard(s, model("pickup_b.ovh"))[2..] == [0, 0]));
    }

    #[test]
    fn the_engine_idles_and_the_gears_follow() {
        let m = model("hatch_b.ovh");
        assert_eq!(revs(m, 40.0, false), 0.0);
        assert!((revs(m, 0.0, true) - 0.27).abs() < 1e-6);
        for k in 0..220 {
            assert!((0.2..=1.0).contains(&revs(m, k as f32, true)));
        }
        assert!(revs(m, 35.0, true) > revs(m, 37.0, true), "a gear up: lower");
        // (one without gears, by its name)
        let silent = Model { en: "Electric hatchback", ..m.clone() };
        assert!(silent.electric() && !m.electric());
        assert!(revs(&silent, 37.0, true) > revs(&silent, 35.0, true));
        assert!((0..100).filter(|k| blinks(*k as f32 * 0.1)).count().abs_diff(50) < 12);
    }

    #[test]
    fn the_maps_cars_go_only_behind_ones_back() {
        let ahead = DVec2::Y;
        assert!(unseen(DVec2::new(0.0, -120.0), ahead));
        assert!(!unseen(DVec2::new(0.0, -60.0), ahead));
        assert!(!unseen(DVec2::new(0.0, 300.0), ahead) && !unseen(DVec2::new(100.0, 100.0), ahead));
    }

    #[test]
    fn only_cars_are_replaced() {
        let def = |path: &str, bb: [f32; 3], mass: f32| omsi_vehicle::Vehicle { path: path.into(), bounding_box: Some([bb[0], bb[1], bb[2], 0.0, 0.0, 0.8]), mass, ..Default::default() };
        assert!(is_car(&def("Vehicles/Kompakt/k.ovh", [1.7, 4.0, 1.4], 1.1)));
        assert!(!is_car(&def("Vehicles/Laster/l.ovh", [2.5, 8.0, 3.2], 9.0)));
        assert!(!is_car(&def("Vehicles/Moto/m.ovh", [0.7, 2.0, 1.4], 0.2)));
        assert!(!is_car(&def("Vehicles\\Policia\\patrulla.ovh", [1.8, 4.5, 1.5], 1.4)));
    }
}
