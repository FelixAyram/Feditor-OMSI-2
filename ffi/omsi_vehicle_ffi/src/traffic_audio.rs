//! The AI vehicles' sounds, as somebody standing in the street hears them (began as a port of openOMSI's
//! omsi-app view_sync/traffic_audio.rs, AGPL-3.0: the same engine, sound sets and master volume as the bus).
//!
//! What a vehicle sounds like is its `[sound_ai]` configuration, as before. On top of that, per vehicle:
//! * an engine with gears (`Drive`): the stock AI scripts give revolutions that follow the throttle only, and
//!   run a few times a second out of view - every car hummed the same held note;
//! * how it is heard (`hear`): Doppler, treble lost with the distance and behind a building or closed windows,
//!   a wide pan; everything eased, so nothing jumps;
//! * layers the configurations lack (`Synth`): wind and tyres of a fast pass, cobbles, a motorbike's engine, a
//!   siren, brakes. They are made here from noise and tones when first wanted: no files, no licence.
//!
//! Only the `CARS` that matter most sound, chosen by loudness and distance; one that joins or leaves fades. All
//! of this runs in the traffic's step, off the picture's thread, and the mixing in the device's callback.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant};

use glam::{DVec3, Vec3};
use omsi_audio::soundset::{Heard, cab_lowpass_hz};
use omsi_audio::{AudioEngine, Clip, SoundSet, VoiceId, VoiceParams};
use omsi_sim::ai_traffic::emergency;
use omsi_sim::view_events::SoundFrame;

use super::OoTraffic;
use crate::{global, guard, say};

/// How many vehicles sound at once, and how far away (m) a car, a heavy vehicle and a siren are heard.
const CARS: usize = 12;
const CAR_FAR: f64 = 160.0;
const HEAVY_FAR: f64 = 210.0;
const SIREN_FAR: f64 = 380.0;
const CYCLE_FAR: f32 = 20.0;
/// Seconds a vehicle takes to fade in and out.
const FADE: f32 = 0.4;
/// The pan of the traffic (dB, see `omsi_audio::mixer::wide_gains`).
pub(super) const WIDE: f32 = 13.0;

// ---------------------------------------------------------------- what the editor tells (any thread, any time)

/// A building's box: centre, half size, its right axis, bottom and top.
#[derive(Clone, Copy)]
struct Wall {
    c: [f32; 2],
    half: [f32; 2],
    right: [f32; 2],
    z: [f32; 2],
}

impl Wall {
    /// `p` in the box's frame.
    fn local(&self, p: Vec3) -> [f32; 3] {
        let (dx, dy) = (p.x - self.c[0], p.y - self.c[1]);
        let [rx, ry] = self.right;
        [dx * rx + dy * ry, -dx * ry + dy * rx, p.z]
    }

    /// The box stands between `a` and `b` (one that holds either of them - a hall, a bridge - does not count).
    fn between(&self, a: Vec3, b: Vec3) -> bool {
        let (a, b) = (self.local(a), self.local(b));
        let lo = [-self.half[0], -self.half[1], self.z[0]];
        let hi = [self.half[0], self.half[1], self.z[1]];
        let inside = |p: &[f32; 3]| (0..3).all(|k| p[k] > lo[k] && p[k] < hi[k]);
        if inside(&a) || inside(&b) {
            return false;
        }
        let (mut t0, mut t1) = (0.0f32, 1.0f32);
        for k in 0..3 {
            let d = b[k] - a[k];
            if d.abs() < 1.0e-4 {
                if a[k] < lo[k] || a[k] > hi[k] {
                    return false;
                }
                continue;
            }
            let (u, v) = ((lo[k] - a[k]) / d, (hi[k] - a[k]) / d);
            t0 = t0.max(u.min(v));
            t1 = t1.min(u.max(v));
        }
        t0 < t1
    }
}

#[derive(Clone, Default)]
struct Place {
    /// The road: 0 dry .. 1 wet .. 2 under snow.
    street_cond: f32,
    /// How far the camera is inside the player's bus (0..1), and how open that is (`Snd_OutsideVol`).
    cabin: f32,
    open: f32,
    walls: Arc<Vec<Wall>>,
    /// Pieces of cobbled street: x, y, radius, how rough (0..1).
    rough: Arc<Vec<[f32; 4]>>,
}

static PLACE: Mutex<Option<Place>> = Mutex::new(None);

fn with_place(f: impl FnOnce(&mut Place)) {
    guard((), || f(PLACE.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(Place::default)))
}

/// The road's state and where the camera is, for the traffic's sounds (see `Place`). Every frame.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_sound_place(street_cond: f32, cabin: f32, open: f32) {
    with_place(|p| {
        p.street_cond = street_cond.clamp(0.0, 2.0);
        p.cabin = cabin.clamp(0.0, 1.0);
        p.open = open.clamp(0.0, 1.0);
    })
}

fn floats<'a>(p: *const f32, n: usize) -> &'a [f32] {
    if p.is_null() || n == 0 { &[] } else { unsafe { std::slice::from_raw_parts(p, n) } }
}

/// What stands around the camera: `walls`, 7 floats each (centre x y, half width, half length, heading in degrees,
/// bottom z, top z), and `rough`, 4 floats each (x, y, radius, roughness 0..1). When it changes.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_sound_map(walls: *const f32, n_walls: usize, rough: *const f32, n_rough: usize) {
    let walls: Vec<Wall> = floats(walls, n_walls * 7)
        .chunks_exact(7)
        .map(|w| {
            let (s, c) = w[4].to_radians().sin_cos();
            Wall { c: [w[0], w[1]], half: [w[2], w[3]], right: [c, -s], z: [w[5], w[6]] }
        })
        .collect();
    let rough: Vec<[f32; 4]> = floats(rough, n_rough * 4).chunks_exact(4).map(|r| [r[0], r[1], r[2], r[3]]).collect();
    with_place(|p| {
        p.walls = Arc::new(walls);
        p.rough = Arc::new(rough);
    })
}

// ---------------------------------------------------------------- sounds made here

struct Synth {
    wind: Arc<Clip>,
    /// Tyres over cobbles at 40 km/h.
    cobbles: Arc<Clip>,
    /// A single-cylinder motorbike at 3000 rpm.
    moto: Arc<Clip>,
    wail: Arc<Clip>,
    yelp: Arc<Clip>,
    air: Arc<Clip>,
    squeal: Arc<Clip>,
}

pub(super) const RATE: usize = 32_000;

/// White noise (-1..1).
pub(super) struct Noise(pub(super) u32);
impl Noise {
    pub(super) fn next(&mut self) -> f32 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 17;
        self.0 ^= self.0 << 5;
        self.0 as f32 / u32::MAX as f32 * 2.0 - 1.0
    }
}

/// `v` as a loop through a one-pole low-pass at `hz` (run twice round, so that its end meets its start).
pub(super) fn loop_low(v: &mut [f32], hz: f32) {
    let a = 1.0 - (-std::f32::consts::TAU * hz / RATE as f32).exp();
    let src = v.to_vec();
    let mut y = 0.0f32;
    for round in 0..2 {
        for (o, x) in v.iter_mut().zip(&src) {
            y += (x - y) * a;
            if round == 1 {
                *o = y;
            }
        }
    }
}

/// The same as a high-pass.
pub(super) fn loop_high(v: &mut [f32], hz: f32) {
    let mut low = v.to_vec();
    loop_low(&mut low, hz);
    for (o, l) in v.iter_mut().zip(low) {
        *o -= l;
    }
}

pub(super) fn to_clip(v: Vec<f32>, peak: f32) -> Arc<Clip> {
    let top = v.iter().fold(1.0e-6f32, |m, x| m.max(x.abs()));
    let k = peak / top * 32_767.0;
    Arc::new(Clip { sample_rate: RATE as u32, channels: 1, samples: v.into_iter().map(|x| (x * k) as i16).collect() })
}

/// Short thumps laid round a loop of `n` samples: `beats` of them, each `(frequency, decay s, level)` partials and
/// a puff of noise, `jitter` uneven in time and `rough` in loudness.
pub(super) fn thumps(n: usize, beats: usize, partials: &[(f32, f32, f32)], puff: (f32, f32), jitter: f32, rough: f32, seed: u32) -> Vec<f32> {
    let mut noise = Noise(seed);
    let mut v = vec![0.0f32; n];
    let gap = n as f32 / beats as f32;
    let len = (partials.iter().map(|p| p.1).fold(puff.0, f32::max) * 5.0 * RATE as f32) as usize;
    for b in 0..beats {
        let at = ((b as f32 + 0.5 + noise.next() * jitter) * gap) as usize;
        let loud = 1.0 + noise.next() * rough;
        for i in 0..len {
            let t = i as f32 / RATE as f32;
            let mut x = noise.next() * puff.1 * (-t / puff.0).exp();
            for (hz, decay, level) in partials {
                x += (std::f32::consts::TAU * hz * t).sin() * level * (-t / decay).exp();
            }
            v[(at + i) % n] += x * loud;
        }
    }
    v
}

/// An electronic siren sweeping `lo`..`hi` Hz once in `n` samples (a whole number of turns: it loops).
fn sweep(n: usize, lo: f64, hi: f64) -> Vec<f32> {
    let turns = ((lo + hi) / 2.0 * n as f64 / RATE as f64).round();
    let k = turns / ((lo + hi) / 2.0 * n as f64 / RATE as f64);
    let mut phase = 0.0f64;
    (0..n)
        .map(|i| {
            let up = 0.5 - 0.5 * (std::f64::consts::TAU * i as f64 / n as f64).cos();
            phase += (lo + (hi - lo) * up) * k / RATE as f64;
            // (a horn loudspeaker driven hard: odd harmonics)
            ((phase * std::f64::consts::TAU).sin() * 2.2).tanh() as f32
        })
        .collect()
}

fn make_synth() -> Synth {
    let mut noise = Noise(0x1357_9BDF);
    let n = RATE * 3;
    let mut wind: Vec<f32> = (0..n).map(|_| noise.next()).collect();
    loop_low(&mut wind, 1500.0);
    loop_low(&mut wind, 2600.0);
    loop_high(&mut wind, 160.0);
    for (i, x) in wind.iter_mut().enumerate() {
        let t = i as f32 / n as f32 * std::f32::consts::TAU;
        *x *= 1.0 + 0.12 * (t * 2.0).sin() + 0.08 * (t * 5.0 + 1.0).sin();
    }
    let mut cobbles = thumps(RATE * 2, 170, &[(92.0, 0.014, 1.0), (205.0, 0.008, 0.7)], (0.003, 0.5), 0.16, 0.35, 0x2468_ACE1);
    loop_low(&mut cobbles, 1400.0);
    // (a four-stroke single fires every other turn: 25 times a second at 3000 rpm)
    let mut moto = thumps(RATE * 2, 50, &[(96.0, 0.011, 1.0), (232.0, 0.006, 0.65), (610.0, 0.003, 0.4)], (0.004, 0.35), 0.012, 0.08, 0x0F1E_2D3C);
    for (x, valves) in moto.iter_mut().zip(thumps(RATE * 2, 100, &[(1900.0, 0.0012, 0.12)], (0.001, 0.08), 0.03, 0.2, 0x77)) {
        *x += valves;
    }
    loop_low(&mut moto, 3800.0);
    let mut wail = sweep(RATE * 4, 620.0, 1420.0);
    loop_low(&mut wail, 3200.0);
    let mut yelp = sweep(RATE * 8 / 25, 700.0, 1500.0);
    loop_low(&mut yelp, 3200.0);
    let mut air: Vec<f32> = (0..RATE * 6 / 10)
        .map(|i| {
            let t = i as f32 / RATE as f32;
            noise.next() * (t / 0.006).min(1.0) * (-t / 0.13).exp()
        })
        .collect();
    loop_high(&mut air, 1300.0);
    let len = 0.9f32;
    let squeal = (0..(RATE as f32 * len) as usize)
        .map(|i| {
            let t = i as f32 / RATE as f32;
            let env = (t / 0.12).min(1.0) * ((len - t) / 0.25).clamp(0.0, 1.0);
            let w = std::f32::consts::TAU * (t + 0.0006 * (t * 31.0).sin());
            ((w * 2350.0).sin() + 0.35 * (w * 3140.0).sin() + 0.12 * noise.next()) * env
        })
        .collect();
    Synth {
        wind: to_clip(wind, 0.8),
        cobbles: to_clip(cobbles, 0.8),
        moto: to_clip(moto, 0.85),
        wail: to_clip(wail, 0.7),
        yelp: to_clip(yelp, 0.7),
        air: to_clip(air, 0.8),
        squeal: to_clip(squeal, 0.6),
    }
}

/// The sounds made here: None till a thread of its own has made them (a tenth of a second, once).
fn synth() -> Option<&'static Synth> {
    static SYNTH: OnceLock<Synth> = OnceLock::new();
    static ASKED: AtomicBool = AtomicBool::new(false);
    if SYNTH.get().is_none() && !ASKED.swap(true, Ordering::Relaxed) {
        let _ = std::thread::Builder::new().name("traffic sounds".into()).spawn(|| {
            let _ = SYNTH.set(make_synth());
        });
    }
    SYNTH.get()
}

// ---------------------------------------------------------------- a vehicle's configuration

/// A vehicle definition's `[sound_ai]` (else `[sound]`) configuration, the folder its clips are named from,
/// those clips' files, and what the layers here need to know of it.
struct SoundPlan {
    cfg: Arc<omsi_vehicle::SoundCfg>,
    dir: PathBuf,
    clips: Vec<PathBuf>,
    /// Its engine follows `AI_Motor`, the stock AI scripts' one-number engine: `Drive` stands in for it. As
    /// revolutions, or as a share of them; the stock trucks' file has an engine of each kind (`both`).
    ai_motor: bool,
    real_rpm: bool,
    both: bool,
    /// Variables that switch a siren of its own on.
    sirens: Vec<String>,
    /// It has a sound for `ev_AI_Horn`.
    horn: bool,
    /// A whole bus's configuration: it brakes and hisses by itself.
    rich: bool,
}

type Cfgs = HashMap<PathBuf, Option<Arc<omsi_vehicle::SoundCfg>>>;

/// The vehicles' plans by their file, and the parsed configurations they share: read on a thread of its own (a
/// whole bus's is a tenth of a second from a slow disk).
#[derive(Default)]
struct Plans {
    known: HashMap<PathBuf, Option<Arc<SoundPlan>>>,
    asked: HashSet<PathBuf>,
    done: Arc<Mutex<Vec<(PathBuf, Option<Arc<SoundPlan>>)>>>,
    cfgs: Arc<Mutex<Cfgs>>,
    worker: super::reader::Worker,
}

impl Plans {
    /// What has been read since the last step.
    fn collect(&mut self) {
        self.known.extend(super::reader::lock(&self.done).drain(..));
    }

    /// The plan of the type `ty`; `stock`: the file to go by when it names none or one that is not there. None:
    /// still being read; Some(None): it has no sounds.
    fn get(&mut self, ty: &Arc<omsi_sim::VehicleType>, stock: impl FnOnce() -> Option<PathBuf> + Send + 'static) -> Option<Option<Arc<SoundPlan>>> {
        let file = ty.def.path.as_path();
        if let Some(plan) = self.known.get(file) {
            return Some(plan.clone());
        }
        if self.asked.insert(file.to_path_buf()) {
            let (done, cfgs, ty) = (self.done.clone(), self.cfgs.clone(), ty.clone());
            self.worker.run(move || {
                let plan = guard(None, || sound_plan(&mut super::reader::lock(&cfgs), &ty.def, stock));
                super::reader::lock(&done).push((ty.def.path.clone(), plan));
            });
        }
        None
    }
}

fn load_plan(cfgs: &mut Cfgs, path: PathBuf) -> Option<Arc<SoundPlan>> {
    let cfg = cfgs
        .entry(path.clone())
        .or_insert_with(|| match omsi_vehicle::SoundCfg::load(&path) {
            Ok(c) => Some(Arc::new(c)),
            Err(e) => {
                say(1, &format!("traffic sound {}: {e}", path.display()));
                None
            }
        })
        .clone()?;
    let dir = path.parent().map(|p| p.to_path_buf()).unwrap_or_default();
    let clips = SoundSet::clip_paths(&cfg, &dir);
    let mut sirens: Vec<String> = Vec::new();
    for c in cfg.sounds.iter().flat_map(|s| &s.conditions) {
        let n = c.variable.trim().to_ascii_lowercase();
        if ["folgeton", "martinshorn", "siren"].iter().any(|w| n.contains(w)) && !sirens.contains(&n) {
            sirens.push(n);
        }
    }
    let engine = |real: bool| cfg.sounds.iter().any(|s| s.is_loop && s.pitch_variable.trim().eq_ignore_ascii_case("AI_Motor") && (s.pitch_ref > 20.0) == real);
    let (real_rpm, shares) = (engine(true), engine(false));
    let horn = cfg.sounds.iter().any(|s| s.triggers.iter().any(|x| is_horn(x)));
    let rich = cfg.sounds.len() > 20;
    Some(Arc::new(SoundPlan { cfg, dir, clips, ai_motor: real_rpm || shares, real_rpm, both: real_rpm && shares, sirens, horn, rich }))
}

/// The plan of `def`; `stock`: the file to go by when it names none or one that is not there.
fn sound_plan(cfgs: &mut Cfgs, def: &omsi_vehicle::Vehicle, stock: impl FnOnce() -> Option<PathBuf>) -> Option<Arc<SoundPlan>> {
    let own = def.sound_ai.as_ref().or(def.sound.as_ref()).and_then(|rel| load_plan(cfgs, omsi_cfg::resolve_path(def.dir(), rel)));
    own.or_else(|| load_plan(cfgs, stock()?))
}

fn is_horn(trigger: &str) -> bool {
    trigger.trim().eq_ignore_ascii_case("ev_AI_Horn")
}

fn own_horn(cfg: &omsi_vehicle::SoundCfg) -> Option<&str> {
    cfg.sounds.iter().map(|s| s.file.trim()).find(|f| {
        let f = f.to_ascii_lowercase();
        f.contains("hupe") || f.contains("horn")
    })
}

// ---------------------------------------------------------------- the engine

#[derive(Clone, Copy, PartialEq, Debug)]
enum Kind {
    Car,
    Heavy,
    Moto,
    /// A bicycle: only what its own configuration has (a bell, the freewheel), and only from close by.
    Cycle,
}

/// What `def` is, by its rider, its `[ai_veh_type]`, its length and the names of its file and folder.
fn kind_of(def: &omsi_vehicle::Vehicle, veh_type: i32, rider: bool) -> Kind {
    let name = |p: Option<&Path>| p.and_then(|p| p.file_name()).map(|n| n.to_string_lossy().to_ascii_lowercase()).unwrap_or_default();
    let names = format!("{} {}", name(Some(def.path.as_path())), name(def.path.parent()));
    let has = |w: &[&str]| w.iter().any(|w| names.contains(w));
    let word = |w: &str| names.split(|c: char| !c.is_alphanumeric()).any(|x| x == w);
    if word("moto") || word("motos") || has(&["honda_cg", "motorrad", "motorbike", "motorcycle", "motocicleta", "scooter"]) {
        return Kind::Moto;
    }
    if rider {
        return if has(&["bici", "bicycle", "fahrrad", "bike", "cycl"]) { Kind::Cycle } else { Kind::Moto };
    }
    if matches!(veh_type, 2 | 3 | -1) || def.bounding_box.is_some_and(|b| b[1] > 7.0) { Kind::Heavy } else { Kind::Car }
}

impl Kind {
    /// The gears' top speeds (km/h, at the highest revolutions), those revolutions, the idle, how many of them the
    /// driver uses before changing up (rolling along .. flat out), and the seconds a change takes.
    fn gearbox(self) -> (&'static [f32], f32, f32, (f32, f32), f32) {
        match self {
            Kind::Heavy => (&[14.0, 24.0, 38.0, 56.0, 80.0, 112.0], 2200.0, 600.0, (0.60, 0.88), 0.55),
            Kind::Moto => (&[35.0, 58.0, 82.0, 105.0, 128.0], 8500.0, 1450.0, (0.48, 0.85), 0.2),
            _ => (&[38.0, 68.0, 100.0, 142.0, 205.0], 6000.0, 850.0, (0.42, 0.62), 0.28),
        }
    }

    /// Revolutions for an `AI_Motor` of 1: the stock engine clips hold 2490 rpm at 0.6225; the trucks' have no
    /// such number and are run over the same span.
    fn ai_motor_unit(self) -> f32 {
        if self == Kind::Heavy { 2100.0 } else { 4000.0 }
    }
}

/// The part of the way to a new value taken in `dt` seconds.
pub(super) fn ease(dt: f32, seconds: f32) -> f32 {
    1.0 - (-dt / seconds).exp()
}

/// The engine as heard, from the vehicle's speed alone.
struct Drive {
    /// km/h, eased; m/s2.
    speed: f32,
    acc: f32,
    gear: usize,
    /// Seconds left of a gear change, and since the last one.
    change: f32,
    since: f32,
    rpm: f32,
    /// How hard it pulls, 0..1.
    load: f32,
}

impl Drive {
    /// One rolling at `speed` already, in the gear for it.
    fn at(kind: Kind, speed: f32) -> Drive {
        let (tops, red, idle, (up, _), _) = kind.gearbox();
        let gear = tops.iter().position(|top| speed / top < up).unwrap_or(tops.len() - 1);
        Drive { speed, acc: 0.0, gear, change: 0.0, since: 9.0, rpm: (speed / tops[gear] * red).clamp(idle, red), load: 0.25 }
    }

    fn step(&mut self, kind: Kind, speed: f32, dt: f32) {
        let (tops, red, idle, (up_easy, up_hard), pause) = kind.gearbox();
        let before = self.speed;
        self.speed += (speed - self.speed) * ease(dt, 0.12);
        self.acc += ((self.speed - before) / 3.6 / dt - self.acc) * ease(dt, 0.25);
        self.since += dt;
        self.change = (self.change - dt).max(0.0);
        let turns = |gear: usize, v: f32| v / tops[gear];
        // (an engine that pulls is taken further up; after a change it stays put for a moment)
        let up = up_easy + (up_hard - up_easy) * self.load;
        let now = turns(self.gear, self.speed);
        if self.speed < 3.0 {
            self.gear = 0;
        } else if self.change <= 0.0 && self.since > 0.9 {
            if now > up && self.gear + 1 < tops.len() && self.acc > -0.2 {
                self.gear += 1;
                (self.change, self.since) = (pause, 0.0);
            } else if self.gear > 0 && now < up_easy * 0.52 {
                self.gear -= 1;
                (self.change, self.since) = (pause * 0.7, 0.0);
            }
        }
        let full = if kind == Kind::Heavy { 0.9 } else { 1.9 };
        let pull = if self.change > 0.0 || self.acc < -0.35 || self.speed < 0.8 && self.acc < 0.15 {
            0.0
        } else {
            (0.18 + self.acc / full + self.speed / 280.0).clamp(0.0, 1.0)
        };
        self.load += (pull - self.load) * ease(dt, if pull > self.load { 0.14 } else { 0.09 });
        // moving off, the clutch slips: the engine is above what the wheels would turn it
        let slip = if self.gear == 0 { idle * 0.9 * self.load } else { 0.0 };
        let want = (turns(self.gear, self.speed) * red).max(idle + slip).min(red);
        self.rpm += (want - self.rpm) * ease(dt, if want > self.rpm { 0.12 } else { 0.22 });
    }
}

// ---------------------------------------------------------------- a vehicle that sounds

/// A looping layer of a vehicle: it runs while there is something to hear of it.
#[derive(Default)]
pub(super) struct Layer {
    id: Option<VoiceId>,
    gain: f32,
}

impl Layer {
    /// `p.gain` is what it should be by itself, `h` how the vehicle is heard.
    pub(super) fn play(&mut self, audio: &AudioEngine, clip: &Arc<Clip>, p: VoiceParams, h: &Heard, dt: f32) {
        self.gain += (p.gain - self.gain) * ease(dt, 0.15);
        let p = VoiceParams { gain: self.gain * h.gain, pitch: p.pitch * h.pitch, lowpass_hz: h.lowpass_hz, looping: true, doppler: false, ..p };
        match self.id {
            Some(id) if p.gain > 0.003 => audio.set_params(id, p),
            Some(id) => {
                audio.stop(id);
                self.id = None;
            }
            None if p.gain > 0.004 => {
                let id = audio.play_from_random_place(clip.clone(), p);
                audio.set_wide(id, WIDE);
                self.id = Some(id);
            }
            None => {}
        }
    }

    fn fade(&self, audio: &AudioEngine, k: f32) {
        if let Some((id, (p, _))) = self.id.and_then(|id| Some((id, audio.voice_state(id)?))) {
            audio.set_params(id, VoiceParams { gain: p.gain * k, ..p });
        }
    }

    pub(super) fn playing(&self) -> bool {
        self.id.is_some()
    }

    pub(super) fn stop(&mut self, audio: &AudioEngine) {
        if let Some(id) = self.id.take() {
            audio.stop(id);
        }
    }
}

struct Car {
    set: Option<SoundSet>,
    /// The engine, the wind, the cobbles, the siren made here.
    engine: Layer,
    wind: Layer,
    cobbles: Layer,
    siren: Layer,
    drive: Drive,
    at: DVec3,
    vel: Vec3,
    /// 0..1 as it joins, and as its set does once its clips are read.
    fade: f32,
    begun: f32,
    doppler: f32,
    lowpass: f32,
    /// How much of it a building hides, and how rough its street is: now, and as last looked up.
    hidden: (f32, f32),
    rough: (f32, f32),
    /// Seconds to the next look.
    look: f32,
    /// It has been driving: its brakes have something to say when it stops.
    rolled: bool,
}

impl Car {
    fn new(id: u64, kind: Kind, speed: f32, at: DVec3) -> Car {
        Car {
            set: None,
            engine: Layer::default(),
            wind: Layer::default(),
            cobbles: Layer::default(),
            siren: Layer::default(),
            drive: Drive::at(kind, speed),
            at,
            vel: Vec3::ZERO,
            fade: 0.0,
            begun: 0.0,
            doppler: 1.0,
            lowpass: 0.0,
            hidden: (-1.0, 0.0),
            rough: (0.0, 0.0),
            // (not all of them in the same step)
            look: -0.12 * share(id, 1),
            rolled: false,
        }
    }

    fn layers(&mut self) -> [&mut Layer; 4] {
        [&mut self.engine, &mut self.wind, &mut self.cobbles, &mut self.siren]
    }

    fn fade_by(&mut self, audio: &AudioEngine, k: f32) {
        if let Some(s) = self.set.as_mut() {
            s.fade(audio, k);
        }
        for l in self.layers() {
            l.fade(audio, k);
        }
    }

    fn stop(&mut self, audio: &AudioEngine) {
        if let Some(s) = self.set.as_mut() {
            s.stop_all(audio);
        }
        for l in self.layers() {
            l.stop(audio);
        }
    }
}

/// A number 0..1 that is always the same for vehicle `id`.
fn share(id: u64, salt: u64) -> f32 {
    let mut x = id.wrapping_add(salt.wrapping_mul(0x9E37_79B9_7F4A_7C15)).wrapping_add(0x9E37_79B9_7F4A_7C15);
    x = (x ^ (x >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    x = (x ^ (x >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    ((x ^ (x >> 31)) >> 40) as f32 / (1u64 << 24) as f32
}

/// Who may honk: two horns at once at most, never two in the same instant, and nobody every other second (a jam
/// was a wall of horns).
#[derive(Default)]
struct Horns {
    /// When the two horns end, when the last one began, and when each vehicle last honked.
    until: [f64; 2],
    last: f64,
    of: HashMap<u64, f64>,
}

impl Horns {
    fn may(&mut self, id: u64, now: f64) -> bool {
        self.of.retain(|_, at| now - *at < 5.0);
        if now - self.last < 0.4 || self.of.contains_key(&id) {
            return false;
        }
        let Some(free) = self.until.iter_mut().find(|u| **u <= now) else { return false };
        *free = now + 1.0;
        self.last = now;
        self.of.insert(id, now);
        true
    }
}

/// The traffic's sounds between two steps (`OoTraffic::audio`).
#[derive(Default)]
pub struct TrafficAudio {
    /// The AI's trains over the joints of their track.
    pub(super) rails: super::rail_sound::AiRails,
    cars: HashMap<u64, Car>,
    /// Those fading out, with the seconds they have left.
    leaving: Vec<(f32, Car)>,
    plans: Plans,
    /// By vehicle file.
    kinds: HashMap<PathBuf, Kind>,
    frame: SoundFrame,
    /// Simulated seconds since the sounds were last brought up to date, when that was, and their clock.
    due: f32,
    last: Option<Instant>,
    clock: f64,
    /// Where the listener was and how fast it moves.
    ear: Option<DVec3>,
    ear_vel: Vec3,
    horns: Horns,
    /// The horn's clip by vehicle file, and whether its configuration was there to look in.
    horn_files: HashMap<(PathBuf, bool), PathBuf>,
    /// The brakes are quiet till then (the clock's seconds).
    brakes_from: f64,
}

/// A vehicle as the choice of who sounds sees it.
struct Near {
    dist: f32,
    speed: f32,
    kind: Kind,
    siren: bool,
}

impl TrafficAudio {
    /// Everything off at once (the traffic is switched off).
    pub fn stop(&mut self) {
        let Some(g) = global() else { return };
        for (_, mut c) in self.cars.drain() {
            c.stop(&g.audio);
        }
        for (_, mut c) in self.leaving.drain(..) {
            c.stop(&g.audio);
        }
        self.rails.stop(&g.audio);
    }
}

/// The sounds after a step of `dt` seconds, heard from `listener` (the camera).
pub fn update(t: &mut OoTraffic, listener: DVec3, dt: f32) {
    let g = global();
    // (the trains' wheels on the rails: also what their bodies feel and the sparks they strike, heard or not)
    t.audio.rails.ride(&mut t.sim.cars, &t.sim.net, listener, dt, g.map(|g| &g.audio));
    let Some(g) = g else { return };
    if !g.audio.enabled {
        return;
    }
    let mut a = std::mem::take(&mut t.audio);
    a.due += dt;
    // (steps that catch up come back to back: once for all of them)
    if a.last.is_none_or(|l| l.elapsed() >= Duration::from_millis(6)) {
        a.step(t, &g.audio, listener);
    }
    t.audio = a;
}

impl TrafficAudio {
    fn step(&mut self, t: &mut OoTraffic, audio: &AudioEngine, listener: DVec3) {
        let dt = std::mem::take(&mut self.due).clamp(0.002, 0.25);
        self.last = Some(Instant::now());
        self.clock += dt as f64;
        let now = self.clock;
        audio.follow_device();
        // the listener: the editor's camera (the player's bus sets it too, from the same camera)
        let fwd = t.view.map(|(d, _, _)| Vec3::new(d[0] as f32, d[1] as f32, d[2] as f32)).unwrap_or(Vec3::Y).normalize_or(Vec3::Y);
        let right = fwd.cross(Vec3::Z).normalize_or(Vec3::X);
        audio.set_listener(omsi_audio::mixer::Listener { position: listener.as_vec3(), forward: fwd, right, ..Default::default() });
        let _ = audio.trim_clips(Duration::from_secs(60));
        let moved = self.ear.map_or(Vec3::ZERO, |p| (listener - p).as_vec3() / dt);
        self.ear = Some(listener);
        // (a camera that jumps is not one that flies past)
        let moved = if moved.length() < 70.0 { moved } else { Vec3::ZERO };
        self.ear_vel += (moved - self.ear_vel) * ease(dt, 0.15);
        let place = PLACE.lock().unwrap_or_else(|e| e.into_inner()).clone().unwrap_or_default();

        // who is near, and who of them matters most
        let mut near: HashMap<u64, Near> = HashMap::new();
        let mut sirens = false;
        for c in &t.sim.cars {
            let dist = (c.vehicle.position - listener).length();
            // (parked at the kerb: its engine is off)
            if dist > SIREN_FAR || super::life::action(c, t.sim.time, 0) == 12 {
                continue;
            }
            let siren = emergency::active(c);
            let def = &c.vehicle.ty.def;
            let kind = match self.kinds.get(def.path.as_path()) {
                Some(k) => *k,
                None => {
                    let k = kind_of(def, c.state.veh_type, c.rider.is_some());
                    self.kinds.insert(def.path.clone(), k);
                    k
                }
            };
            let far = match (siren, kind) {
                (true, _) => SIREN_FAR,
                (_, Kind::Heavy) => HEAVY_FAR,
                _ => CAR_FAR,
            };
            if dist < far {
                sirens |= siren;
                near.insert(c.id, Near { dist: dist as f32, speed: c.state.speed.abs() * 3.6, kind, siren });
            }
        }
        let mut rank: Vec<(f32, u64)> = near
            .iter()
            .filter(|(_, n)| n.kind != Kind::Cycle || n.dist < CYCLE_FAR)
            .map(|(id, n)| {
                let loud = match (n.siren, n.kind) {
                    (true, _) => 7.0,
                    (_, Kind::Heavy) => 1.8,
                    (_, Kind::Moto) => 1.5,
                    (_, Kind::Cycle) => 0.3,
                    _ => 1.0,
                };
                let mut s = loud * (0.5 + (n.speed / 60.0).min(1.5)) / n.dist.max(4.0);
                // (one that sounds already keeps its place against one about as loud)
                if let Some(c) = self.cars.get(id) {
                    s *= 1.35 * (1.0 - 0.5 * c.hidden.0.max(0.0));
                }
                (s, *id)
            })
            .collect();
        rank.sort_by(|a, b| b.0.total_cmp(&a.0).then(a.1.cmp(&b.1)));
        rank.truncate(CARS);
        let keep: HashSet<u64> = rank.iter().map(|x| x.1).collect();
        // (sirens made here: the two that matter most, more is one long howl)
        let howl: Vec<u64> = rank.iter().filter(|x| near[&x.1].siren).map(|x| x.1).take(2).collect();
        let gone: Vec<u64> = self.cars.keys().copied().filter(|id| !keep.contains(id)).collect();
        for id in gone {
            if let Some(c) = self.cars.remove(&id) {
                self.leaving.push((FADE, c));
            }
        }
        let k = (-dt / (FADE * 0.18)).exp();
        self.leaving.retain_mut(|(left, c)| {
            *left -= dt;
            if *left > 0.0 {
                c.fade_by(audio, k);
            } else {
                c.stop(audio);
            }
            *left > 0.0
        });

        let mut frame = std::mem::take(&mut self.frame);
        t.sim.snapshot_sounds(&mut frame, listener, if sirens { SIREN_FAR } else { HEAVY_FAR }, 0.0, None);
        let ear = listener.as_vec3();
        // the AI vehicle the camera sits in, if any: the others are heard from inside it
        let cabin_of = frame
            .cars()
            .iter()
            .filter(|c| c.heard && (c.position - listener).length() < 20.0)
            .find(|c| {
                let Some(b) = c.ty.def.bounding_box else { return false };
                let p = c.world.inverse().transform_point3(ear) - Vec3::new(b[3], b[4], b[5]);
                p.x.abs() < b[0] * 0.5 && p.y.abs() < b[1] * 0.5 && p.z.abs() < b[2] * 0.5
            })
            .map(|c| c.id);
        let (cabin, open) = if cabin_of.is_some() { (1.0, 0.1) } else { (place.cabin, place.open) };
        let made = synth();
        self.plans.collect();
        let mut asks = Vec::new();
        for c in frame.cars() {
            let (true, Some(n)) = (keep.contains(&c.id) && c.heard, near.get(&c.id)) else { continue };
            let kind = n.kind;
            let v = self.cars.entry(c.id).or_insert_with(|| Car::new(c.id, kind, n.speed, c.position));
            v.fade = (v.fade + dt / FADE).min(1.0);
            v.drive.step(kind, n.speed, dt);
            let went = (c.position - v.at).as_vec3() / dt;
            v.at = c.position;
            let went = if went.length() < 70.0 { went } else { Vec3::ZERO };
            v.vel += (went - v.vel) * ease(dt, 0.08);

            // its sound set
            let root = t.root.clone();
            let read = self.plans.get(&c.ty, move || {
                let file = match kind {
                    Kind::Car => "Sounds/AI_Cars/sound.cfg",
                    Kind::Heavy => "Sounds/AI_Cars/sound_lkw.cfg",
                    _ => return None,
                };
                Some(omsi_cfg::resolve_path(&root, file))
            });
            let known = read.is_some();
            let plan = read.flatten();
            if let Some(plan) = plan.as_ref().filter(|_| v.set.is_none()) {
                // an articulated bus's rear section sounds too
                let mut parts = Vec::new();
                let mut all = true;
                for (i, pt) in c.part_types.iter().enumerate() {
                    match self.plans.get(pt, || None) {
                        Some(Some(part)) => parts.push((i, part)),
                        Some(None) => {}
                        None => all = false,
                    }
                }
                // (the clips are read in the background the first time; silent till then)
                if all && audio.clips_ready(&plan.clips) && parts.iter().all(|(_, p)| audio.clips_ready(&p.clips)) {
                    let mut ss = SoundSet::new_exterior(audio, &plan.cfg.chosen_for(&c.number), &plan.dir);
                    for (i, part) in &parts {
                        ss.add_part(*i, SoundSet::new_exterior(audio, &part.cfg.chosen_for(&c.number), &part.dir));
                    }
                    asks.push((c.id, ss.curve_triggers().into_iter().collect()));
                    v.set = Some(ss);
                }
            }

            // how it is heard from here
            v.look -= dt;
            if v.look <= 0.0 {
                v.look += 0.12;
                let long = c.ty.def.bounding_box.map_or(2.0, |b| b[1] * 0.4);
                let hits = [-long, 0.0, long]
                    .iter()
                    .filter(|y| {
                        let p = c.world.transform_point3(Vec3::new(0.0, **y, 1.2));
                        place.walls.iter().any(|w| w.between(ear, p))
                    })
                    .count();
                v.hidden.1 = hits as f32 / 3.0;
                if v.hidden.0 < 0.0 {
                    v.hidden.0 = v.hidden.1;
                }
                let (x, y) = (c.position.x as f32, c.position.y as f32);
                v.rough.1 = place
                    .rough
                    .iter()
                    .filter(|r| (r[0] - x).powi(2) + (r[1] - y).powi(2) < r[2].powi(2))
                    .map(|r| r[3])
                    .fold(0.0, f32::max);
            }
            v.look = v.look.max(-0.12);
            v.hidden.0 += (v.hidden.1 - v.hidden.0) * ease(dt, 0.3);
            v.rough.0 += (v.rough.1 - v.rough.0) * ease(dt, 0.2);
            let me = cabin_of == Some(c.id);
            let to = (c.position - listener).as_vec3();
            let dir = to.normalize_or_zero();
            let closing = (v.vel - self.ear_vel).dot(dir).clamp(-60.0, 60.0);
            let shift = if me { 1.0 } else { 343.0 / (343.0 + closing) };
            v.doppler += (shift - v.doppler) * ease(dt, 0.1);
            let far = match (n.siren, kind) {
                (true, _) => SIREN_FAR,
                (_, Kind::Heavy) => HEAVY_FAR,
                _ => CAR_FAR,
            } as f32;
            let edge = ((1.0 - n.dist / far) / 0.3).clamp(0.0, 1.0);
            let hidden = if me { 0.0 } else { v.hidden.0.max(0.0) };
            let cab = if me { 0.0 } else { cabin };
            // the air and the ground take the treble first; so does a wall, and the closed windows; what is
            // behind the head is a little duller
            let mut lp = 17_000.0 * (-n.dist / 70.0).exp();
            let behind = -dir.dot(fwd);
            if behind > 0.0 && n.dist > 2.0 && !me {
                lp *= 1.0 - 0.35 * behind;
            }
            let mut lp = lp.max(1100.0);
            if hidden > 0.0 {
                lp *= (650.0 / lp).min(1.0).powf(hidden);
            }
            let through = cab_lowpass_hz(open);
            if cab > 0.0 && through > 0.0 {
                lp *= (through / lp).min(1.0).powf(cab);
            }
            if v.lowpass <= 0.0 {
                v.lowpass = lp;
            }
            v.lowpass += (lp - v.lowpass) * ease(dt, 0.12);
            let tuned = 1.0
                + (share(c.id, 2) - 0.5)
                    * match plan.as_ref() {
                        _ if n.siren => 0.01,
                        Some(p) if !p.ai_motor => 0.03,
                        _ => 0.11,
                    };
            let h = Heard {
                gain: v.fade * edge * edge * (3.0 - 2.0 * edge) * (1.0 - 0.6 * hidden) * (1.0 - cab * 0.72 * (1.0 - open)),
                pitch: v.doppler * tuned,
                lowpass_hz: v.lowpass,
                own_doppler: true,
                wide: WIDE,
                placed: true,
            };

            // the set, fed with the car's variables and the engine above
            let vars = frame.vars(c);
            let var = |n: &str| c.var_slot(n).and_then(|i| vars.get(i).copied());
            let (ai_motor, real_rpm, both) = plan.as_ref().map_or((false, false, false), |p| (p.ai_motor, p.real_rpm, p.both));
            // (AI_Engine -1: its script has the engine off)
            let motor = if var("AI_Engine").is_some_and(|x| x < -0.5) {
                0.0
            } else if real_rpm {
                v.drive.rpm
            } else {
                v.drive.rpm / kind.ai_motor_unit()
            };
            let (load, kmh, wet) = (v.drive.load, v.drive.speed, place.street_cond);
            let read = |n: &str| -> Option<f32> {
                let name = n.trim();
                if name.eq_ignore_ascii_case("Velocity") {
                    Some(kmh)
                } else if name.eq_ignore_ascii_case("StreetCond") {
                    Some(wet)
                } else if ai_motor && name.eq_ignore_ascii_case("AI_Motor") {
                    Some(motor)
                } else if ai_motor && name.eq_ignore_ascii_case("Throttle") {
                    Some(load)
                } else if both && name.eq_ignore_ascii_case("AI_Engine") {
                    // (switches the engine that goes by the share off: a held note under the real one)
                    Some(0.0)
                } else {
                    var(n)
                }
            };
            let at_fire = |tr: &str, n: &str| -> Option<f32> {
                let vals = &c.fired_vars.iter().rev().find(|(k, _)| k.eq_ignore_ascii_case(tr))?.1;
                c.var_slot(n).and_then(|i| vals.get(i).copied())
            };
            let mut quiet = Vec::new();
            let mut fired: &[String] = &c.fired;
            if c.fired.iter().any(|f| is_horn(f)) && plan.as_ref().is_some_and(|p| p.horn) && !self.horns.may(c.id, now) {
                quiet.extend(c.fired.iter().filter(|f| !is_horn(f)).cloned());
                fired = &quiet;
            }
            if let Some(ss) = v.set.as_mut() {
                v.begun = (v.begun + dt / FADE).min(1.0);
                ss.set_heard(Heard { gain: h.gain * v.begun, ..h });
                ss.update_fired(audio, &read, &c.world, fired, &at_fire);
                let parts = frame.parts(c);
                ss.update_parts(audio, &read, &|i| parts.get(i).copied(), fired, &at_fire);
                for (tr, f) in &c.fired_files {
                    ss.play_file_trigger(audio, tr, f, &read, &c.world);
                }
            }

            // the layers made here (a bicycle has none of them)
            let Some(made) = made.filter(|_| kind != Kind::Cycle) else { continue };
            let layer = |gain: f32, pitch: f32, range: f32| VoiceParams {
                gain,
                pitch,
                position: Some(c.world.transform_point3(Vec3::new(0.0, 0.0, 0.7))),
                range,
                ..Default::default()
            };
            let heavy = kind == Kind::Heavy;
            let fast = ((kmh - 28.0) / 72.0).clamp(0.0, 1.3);
            let size = match kind {
                Kind::Heavy => 1.0,
                Kind::Moto => 0.35,
                _ => 0.6,
            };
            // (a wet street is heard in the configuration's own tyres)
            v.wind.play(audio, &made.wind, layer(size * fast.powf(1.4), 0.75 + kmh / 260.0, 4.5), &h, dt);
            let stones = v.rough.0 * (kmh / 45.0).min(1.1).powf(0.8) * if heavy { 0.9 } else { 0.65 };
            v.cobbles.play(audio, &made.cobbles, layer(stones, (kmh / 40.0).clamp(0.25, 2.0), 5.0), &h, dt);
            if kind == Kind::Moto && known && plan.is_none() {
                let gain = 0.38 + 0.5 * load;
                v.engine.play(audio, &made.moto, layer(gain, v.drive.rpm / 3000.0, 6.0), &h, dt);
            }
            let own_siren = plan.as_ref().is_some_and(|p| p.sirens.iter().any(|s| var(s).is_some_and(|x| x > 0.5)));
            let howls = n.siren && !own_siren && howl.contains(&c.id);
            let voice = if share(c.id, 3) < 0.6 { &made.wail } else { &made.yelp };
            if howls || v.siren.id.is_some() {
                let p = VoiceParams { important: true, ..layer(if howls { 0.85 } else { 0.0 }, 1.0, 20.0) };
                v.siren.play(audio, voice, p, &h, dt);
            }

            // brakes: one at a time, some of the cars, and an air brake as a heavy one comes to rest
            v.rolled |= kmh > 18.0;
            if v.rolled && n.dist < 50.0 && now >= self.brakes_from && !plan.as_ref().is_some_and(|p| p.rich) {
                let squeals = v.drive.acc < -1.3 && (3.0..13.0).contains(&kmh) && share(c.id, 4) < 0.3;
                let hisses = heavy && kmh < 0.8;
                if squeals || hisses {
                    v.rolled = false;
                    self.brakes_from = now + 3.5 + 3.0 * share(c.id, now as u64) as f64;
                    let (clip, gain, range) = if hisses { (&made.air, 0.5, 6.0) } else { (&made.squeal, 0.16, 5.0) };
                    once(audio, clip.clone(), layer(gain, 0.92 + 0.16 * share(c.id, 5), range), &h);
                }
            }
            if kmh < 0.3 {
                v.rolled = false;
            }
        }
        for (id, tr) in asks {
            t.sim.set_sound_triggers(id, tr);
        }

        let inside = cabin * (1.0 - open);
        let through = Heard { gain: 1.0 - 0.6 * inside, pitch: 1.0, lowpass_hz: if inside > 0.02 { cab_lowpass_hz(0.38 + 0.57 * (1.0 - inside)) } else { 0.0 }, ..Default::default() };
        self.rails.sound(&t.sim.cars, audio, listener, &through, dt);
        // the horns of the cars that honked: a car whose own set answers ev_AI_Horn was heard by it already
        for (heavy, position, ty) in &frame.honks {
            let dist = (*position - listener).length() as f32;
            if dist > HEAVY_FAR as f32 {
                continue;
            }
            let plan = self.plans.known.get(ty.def.path.as_path()).cloned().flatten();
            let id = frame.cars().iter().find(|c| (c.position - *position).length_squared() < 0.04).map_or(0, |c| c.id);
            let sounds = self.cars.get(&id).is_some_and(|c| c.set.is_some());
            if sounds && plan.as_ref().is_some_and(|p| p.horn) || !self.horns.may(id, now) {
                continue;
            }
            let file = if *heavy { "Sounds/AI_Cars/Hupe_Lkw.wav" } else { "Sounds/AI_Cars/hupe.wav" };
            // (looked for once per type; a clip not at hand is read in the background, that car honks the next time)
            let read = self.plans.known.contains_key(ty.def.path.as_path());
            let path: &PathBuf = self.horn_files.entry((ty.def.path.clone(), read)).or_insert_with(|| {
                plan.as_ref()
                    .and_then(|p| own_horn(&p.cfg).map(|f| omsi_cfg::resolve_path(&p.dir, f)))
                    .filter(|p| omsi_cfg::vfs::is_file(p))
                    .unwrap_or_else(|| omsi_cfg::resolve_path(&t.root, file))
            });
            if !audio.clips_ready(std::slice::from_ref(path)) {
                continue;
            }
            let Some(clip) = audio.load_clip(path) else { continue };
            let (doppler, hidden, lowpass) = self.cars.get(&id).map_or((1.0, 0.0, 0.0), |c| (c.doppler, c.hidden.0.max(0.0), c.lowpass));
            let h = Heard {
                gain: (1.0 - 0.5 * hidden) * (1.0 - cabin * 0.72 * (1.0 - open)),
                pitch: doppler,
                lowpass_hz: if lowpass > 0.0 { lowpass } else { (17_000.0 * (-dist / 70.0).exp()).max(1100.0) },
                ..Default::default()
            };
            let at = (*position + DVec3::Z * 0.8).as_vec3();
            once(audio, clip, VoiceParams { gain: 0.9, pitch: 0.95 + 0.1 * share(id, 6), position: Some(at), range: 12.0, ..Default::default() }, &h);
        }
        self.frame = frame;
    }
}

/// A sound played once, as the vehicle it comes from is heard.
pub(super) fn once(audio: &AudioEngine, clip: Arc<Clip>, p: VoiceParams, h: &Heard) {
    let p = VoiceParams { gain: p.gain * h.gain, pitch: p.pitch * h.pitch, lowpass_hz: h.lowpass_hz, looping: false, doppler: false, ..p };
    let id = audio.play(clip, p);
    audio.set_wide(id, WIDE);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_wall_hides_what_is_behind_it() {
        // 10 x 4 m, turned 90 degrees: 4 wide across x, 10 along y
        let w = Wall { c: [20.0, 0.0], half: [5.0, 2.0], right: [0.0, -1.0], z: [0.0, 9.0] };
        let ear = Vec3::new(0.0, 0.0, 1.7);
        assert!(w.between(ear, Vec3::new(40.0, 0.0, 1.0)));
        assert!(!w.between(ear, Vec3::new(40.0, 30.0, 1.0)), "past its end");
        assert!(!w.between(ear, Vec3::new(10.0, 0.0, 1.0)), "in front of it");
        assert!(!w.between(ear, Vec3::new(20.0, 0.0, 1.0)), "inside it");
        assert!(!w.between(Vec3::new(0.0, 0.0, 60.0), Vec3::new(40.0, 0.0, 30.0)), "over it");
    }

    #[test]
    fn an_engine_changes_up_and_comes_back_to_idle() {
        for kind in [Kind::Car, Kind::Heavy, Kind::Moto] {
            let (tops, red, idle, _, _) = kind.gearbox();
            let mut d = Drive::at(kind, 0.0);
            let (mut changes, mut last) = (0, d.gear);
            for i in 0..1200 {
                d.step(kind, (i as f32 / 60.0 * 3.0).min(50.0), 1.0 / 60.0);
                changes += (d.gear != last) as i32;
                last = d.gear;
                assert!(d.rpm >= idle * 0.98 && d.rpm <= red, "{kind:?} {}", d.rpm);
            }
            // (up only, one gear after the other: no hunting between two)
            assert!(d.gear >= 1 && d.gear < tops.len() && changes == d.gear as i32, "{kind:?} gear {} after {changes} changes", d.gear);
            for _ in 0..600 {
                d.step(kind, 0.0, 1.0 / 60.0);
            }
            assert!(d.gear == 0 && (d.rpm - idle).abs() < idle * 0.05 && d.load < 0.05);
        }
    }

    #[test]
    fn the_loops_close() {
        let s = make_synth();
        for c in [&s.wind, &s.cobbles, &s.moto, &s.wail, &s.yelp] {
            let (v, n) = (&c.samples, c.samples.len());
            let step = |a: i16, b: i16| (a as i32 - b as i32).abs();
            let most = v.windows(2).map(|w| step(w[0], w[1])).max().unwrap();
            assert!(step(v[n - 1], v[0]) <= most, "a click where the loop turns");
        }
    }

    #[test]
    fn horns_take_turns() {
        let mut h = Horns::default();
        assert!(h.may(1, 10.0));
        assert!(!h.may(2, 10.1), "not two in the same instant");
        assert!(h.may(2, 10.5));
        assert!(!h.may(3, 10.95), "two at once at most");
        assert!(h.may(3, 11.1));
        assert!(!h.may(1, 12.5), "not the same one again so soon");
        assert!(h.may(1, 15.5));
    }
}
