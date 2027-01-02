//! The driven bus's tyres as heard: every simulated wheel has sounds of its own, made here from noise and tones
//! (no files, no licence), on top of the bus's own sound set.
//!
//! What a tyre sounds like comes from what it does (`mix`): how fast it rolls, how much stands on it, its pressure and
//! temperature, what it rolls on and how coarse and pitted that is (the editor reads it out of the texture and its
//! material maps, `oo_tyre_surface`), the water on the road, how much it slides; and each step the wheel is knocked
//! by - a kerb, a hole, a joint - is a thump by the speed the suspension goes in at.

use std::sync::{Arc, OnceLock};

use glam::Vec3;
use omsi_audio::soundset::{Heard, cab_lowpass_hz};
use omsi_audio::{AudioEngine, Clip, VoiceParams};
use omsi_sim::VehicleInstance;

use super::traffic_audio::{Layer, Noise, RATE, WIDE, ease, loop_high, loop_low, once, thumps, to_clip};
use crate::{OoBus, with_bus};

/// The surfaces, numbered as OMSI's `[surface]`; from 8 on they are the editor's own.
const CONCRETE: usize = 1;
const PAVING: usize = 10;
const GRATE: usize = 11;
const SURFACES: usize = 12;

/// What a surface makes a tyre sound of: hum of the tread, low roar, stones, gravel, soft ground, metal.
const SOUND_OF: [[f32; 6]; SURFACES] = [
    [1.00, 0.45, 0.0, 0.0, 0.0, 0.0],  // asphalt
    [1.20, 0.35, 0.0, 0.0, 0.0, 0.0],  // concrete
    [0.35, 0.90, 1.0, 0.0, 0.0, 0.0],  // cobblestone
    [0.20, 0.85, 0.0, 0.30, 0.45, 0.0], // dirt
    [0.05, 0.35, 0.0, 0.0, 0.95, 0.0], // grass
    [0.15, 0.70, 0.0, 1.00, 0.15, 0.0], // gravel
    [0.08, 0.30, 0.0, 0.25, 0.75, 0.0], // snow
    [0.00, 0.35, 0.0, 0.15, 1.00, 0.0], // deep snow
    [0.45, 0.45, 0.0, 0.0, 0.0, 1.0],  // metal
    [0.30, 0.75, 0.45, 0.0, 0.0, 0.0], // wood
    [0.85, 0.50, 0.32, 0.0, 0.0, 0.0], // paving slabs: their joints run into a patter
    [0.35, 0.45, 0.0, 0.0, 0.0, 1.0],  // a grate, a manhole's lid
];

struct Clips {
    hum: Arc<Clip>,
    roar: Arc<Clip>,
    stones: Arc<Clip>,
    gravel: Arc<Clip>,
    soft: Arc<Clip>,
    metal: Arc<Clip>,
    wet: Arc<Clip>,
    /// Holes and pits in the surface, at 40 km/h.
    pits: Arc<Clip>,
    squeal: Arc<Clip>,
    thump: Arc<Clip>,
    /// The lid of a manhole as the wheel comes onto it.
    clang: Arc<Clip>,
    /// Water pushed aside by a wheel that stands in it, and the splash as it goes in.
    slosh: Arc<Clip>,
    plunge: Arc<Clip>,
}

fn band(seconds: usize, low: f32, high: f32, seed: u32) -> Vec<f32> {
    let mut n = Noise(seed);
    let mut v: Vec<f32> = (0..RATE * seconds).map(|_| n.next()).collect();
    loop_low(&mut v, low);
    loop_low(&mut v, low * 1.6);
    loop_high(&mut v, high);
    let top = v.iter().fold(1.0e-6f32, |m, x| m.max(x.abs()));
    v.iter_mut().for_each(|x| *x /= top);
    v
}

fn add(mut v: Vec<f32>, w: &[f32], k: f32) -> Vec<f32> {
    let top = w.iter().fold(1.0e-6f32, |m, x| m.max(x.abs()));
    v.iter_mut().zip(w).for_each(|(x, y)| *x += y / top * k);
    v
}

fn make_clips() -> Clips {
    // (the blocks of the tread run through the hum, unevenly spaced as they are cut)
    let tread = thumps(RATE * 3, 540, &[(430.0, 0.0035, 1.0), (890.0, 0.002, 0.5)], (0.001, 0.2), 0.12, 0.25, 0x1357_9BDF);
    let hum = add(band(3, 1250.0, 240.0, 0x3C6E_F372), &tread, 0.3);
    let roar = band(4, 260.0, 35.0, 0x6A09_E667);
    let mut stones = thumps(RATE * 3, 255, &[(88.0, 0.014, 1.0), (196.0, 0.008, 0.7)], (0.003, 0.45), 0.17, 0.4, 0x2468_ACE1);
    loop_low(&mut stones, 1300.0);
    let gravel = thumps(RATE * 2, 1500, &[(2300.0, 0.0012, 1.0), (3900.0, 0.0007, 0.7)], (0.0015, 0.8), 0.95, 0.9, 0x510E_527F);
    let gravel = add(gravel.iter().map(|x| x * 0.4).collect(), &band(2, 900.0, 160.0, 0x9B05_688C), 0.35);
    // (grass, earth and snow: noise that comes and goes)
    let mut soft = band(4, 1000.0, 110.0, 0x1F83_D9AB);
    let n = soft.len() as f32;
    for (i, x) in soft.iter_mut().enumerate() {
        let t = i as f32 / n * std::f32::consts::TAU;
        *x *= 0.72 + 0.16 * (t * 9.0).sin() + 0.12 * (t * 23.0).sin();
    }
    let metal = thumps(RATE * 2, 64, &[(310.0, 0.035, 1.0), (870.0, 0.022, 0.6), (1510.0, 0.012, 0.4)], (0.002, 0.3), 0.1, 0.3, 0x5BE0_CD19);
    let wet = band(3, 7500.0, 2100.0, 0x7137_4491);
    let mut pits = thumps(RATE * 4, 46, &[(58.0, 0.03, 1.0), (135.0, 0.014, 0.6)], (0.004, 0.5), 0.9, 0.7, 0x428A_2F98);
    loop_low(&mut pits, 900.0);
    // (whole turns in the clip's two seconds, or the loop clicks)
    let squeal: Vec<f32> = (0..RATE * 2)
        .map(|i| {
            let t = i as f32 / RATE as f32 * std::f32::consts::TAU;
            let shake = 5.0 * (t * 3.0).sin();
            (t * 742.0 + shake).sin() + 0.6 * (t * 1113.0 + shake * 1.5).sin() + 0.35 * (t * 1484.0 + shake * 2.0).sin()
        })
        .collect();
    let squeal = add(squeal.iter().map(|x| x * 0.4).collect(), &band(2, 2600.0, 700.0, 0xB5C0_FBCF), 0.35);
    let mut thump = thumps(RATE / 3, 1, &[(52.0, 0.035, 1.0), (118.0, 0.016, 0.7)], (0.005, 0.6), 0.0, 0.0, 0x3956_C25B);
    thump.rotate_left(RATE / 6);
    loop_low(&mut thump, 1500.0);
    // (iron in its frame: partials in no whole ratio, and the dull knock of the seat under it)
    let mut clang = thumps(RATE / 2, 1, &[(92.0, 0.020, 1.0), (415.0, 0.045, 0.5), (968.0, 0.030, 0.35), (1730.0, 0.016, 0.2)], (0.002, 0.4), 0.0, 0.0, 0x1283_5B01);
    clang.rotate_left(RATE / 4);
    let mut slosh = band(4, 950.0, 130.0, 0x59F1_11F1);
    let n = slosh.len() as f32;
    for (i, x) in slosh.iter_mut().enumerate() {
        let t = i as f32 / n * std::f32::consts::TAU;
        *x *= 0.55 + 0.25 * (t * 13.0 + 1.1 * (t * 5.0).sin()).sin() + 0.20 * (t * 31.0).sin();
    }
    let slosh = add(slosh, &band(4, 3200.0, 900.0, 0x923F_82A4), 0.22);
    let plunge: Vec<f32> = add(band(1, 1400.0, 90.0, 0xAB1C_5ED5), &band(1, 5200.0, 1500.0, 0xD807_AA98), 0.45)
        .into_iter()
        .enumerate()
        .map(|(i, x)| {
            let t = i as f32 / RATE as f32;
            x * (t / 0.018).min(1.0) * (-t / 0.17).exp() * (1.0 - t).max(0.0)
        })
        .collect();
    Clips {
        hum: to_clip(hum, 0.8),
        roar: to_clip(roar, 0.9),
        stones: to_clip(stones, 0.85),
        gravel: to_clip(gravel, 0.8),
        soft: to_clip(soft, 0.8),
        metal: to_clip(metal, 0.7),
        wet: to_clip(wet, 0.7),
        pits: to_clip(pits, 0.9),
        squeal: to_clip(squeal, 0.6),
        thump: to_clip(thump, 0.95),
        clang: to_clip(clang, 0.85),
        slosh: to_clip(slosh, 0.85),
        plunge: to_clip(plunge, 0.9),
    }
}

/// Made on a thread of their own when first wanted; none until they are.
fn clips() -> Option<&'static Clips> {
    static MADE: OnceLock<Clips> = OnceLock::new();
    static ASKED: std::sync::Once = std::sync::Once::new();
    ASKED.call_once(|| {
        let _ = std::thread::Builder::new().name("tyre-clips".into()).spawn(|| {
            let _ = MADE.set(make_clips());
        });
    });
    MADE.get()
}

/// One tyre, as its sound depends on it.
#[derive(Clone, Copy)]
struct Rolling {
    kmh: f32,
    /// Load by what stands on it at rest, pressure by the one it should have, both 1 when all is well.
    load: f32,
    pressure: f32,
    /// °C.
    temp: f32,
    /// How coarse the surface is and how full of holes, 0..1; water on it 0..1; how much the tyre slides 0..1.
    coarse: f32,
    holes: f32,
    wet: f32,
    slide: f32,
}

/// Loudness and pitch of each sound of a tyre: hum, roar, stones, gravel, soft, metal, wet, pits, squeal.
type Mix = [(f32, f32); 9];

fn mix(share: &[f32; SURFACES], r: &Rolling) -> Mix {
    let mut of = [0.0f32; 6];
    for (k, s) in share.iter().enumerate() {
        for (o, x) in of.iter_mut().zip(SOUND_OF[k]) {
            *o += x * s;
        }
    }
    let v = r.kmh / 50.0;
    let go = |power: f32, most: f32| v.powf(power).min(most);
    // a warm tyre is softer: less of the tread is heard (about 0.1 dB a degree), and lower
    let warm = 10f32.powf(-(r.temp - 20.0).clamp(-30.0, 90.0) * 0.004);
    let tone = 1.0 - (r.temp - 20.0).clamp(-30.0, 90.0) * 0.0008;
    // hard ones drum and ring, soft ones roar and lie on more of the road
    let p = r.pressure.clamp(0.0, 1.8);
    let hard = 0.55 + 0.45 * p;
    let limp = (1.0 - p).clamp(0.0, 1.0);
    let load = r.load.clamp(0.0, 3.0).sqrt();
    let snowy = share[6] + share[7];
    let hum = of[0] * (1.0 - 0.35 * r.coarse) * go(1.5, 2.4) * warm * hard * (1.0 - 0.4 * r.wet);
    let roar = of[1] * (0.45 + 1.25 * r.coarse) * go(1.1, 1.9) * (1.0 + 0.9 * limp);
    let road = 1.0 - snowy;
    // a flat tyre flaps, once a turn and more
    let flap = ((0.55 - p) * 2.0).clamp(0.0, 1.0) * go(0.6, 1.3);
    let turn = r.kmh / 40.0;
    [
        (0.42 * hum * load, (0.62 + 0.38 * v).clamp(0.55, 1.9) * tone * (0.92 + 0.08 * p) * (1.0 - 0.12 * r.coarse) * (1.0 + 0.12 * share[CONCRETE])),
        (0.62 * roar * load, (0.75 + 0.25 * v).clamp(0.7, 1.4) * (1.0 - 0.12 * limp)),
        (0.80 * of[2] * (0.6 + 0.6 * r.coarse) * go(0.8, 1.5) * load * hard, turn.clamp(0.2, 2.2)),
        (0.62 * of[3] * go(0.7, 1.4) * load, (0.7 + 0.35 * v).clamp(0.6, 1.5) * (1.0 - 0.4 * snowy)),
        (0.55 * of[4] * go(0.9, 1.5) * load, (0.6 + 0.45 * v).clamp(0.55, 1.5)),
        (0.60 * of[5] * go(0.7, 1.3) * load * hard, turn.clamp(0.3, 2.0)),
        (0.55 * r.wet * road * go(1.4, 1.8), (0.8 + 0.22 * v).clamp(0.75, 1.35)),
        ((0.75 * r.holes * go(0.9, 1.5) * load * hard).max(0.9 * flap * load), turn.clamp(0.2, 2.2)),
        // (loose, soft or wet ground does not squeal; a hot tyre sooner than a cold one)
        (
            0.5 * r.slide * r.slide * (share[0] + share[1] + 0.4 * share[2] + 0.8 * share[PAVING]) * (1.0 - r.wet).max(0.0) * (0.7 + 0.006 * r.temp).min(1.3),
            (1.05 - 0.15 * (load - 1.0)).clamp(0.8, 1.15) * tone,
        ),
    ]
}

/// Loudness and pitch of the water a wheel pushes, `depth` m of it: nothing in what only wets the tread, the louder and
/// the lower the deeper.
fn in_water(depth: f32, kmh: f32) -> (f32, f32) {
    let deep = ((depth - 0.012) / 0.14).clamp(0.0, 1.0);
    let v = kmh / 30.0;
    (0.95 * deep.sqrt() * v.powf(0.9).min(1.6), (0.85 + 0.25 * v - 0.25 * deep).clamp(0.6, 1.35))
}

/// The temperature after `dt` s: bending warms it (the more the softer and the more loaded), sliding a lot, the air
/// cools it. About 35 degrees over the air at 80 km/h, reached in a quarter of an hour.
fn heat(temp: f32, air: f32, kmh: f32, load: f32, pressure: f32, slide_ms: f32, wet: f32, dt: f32) -> f32 {
    let bend = 0.0017 * kmh * load.clamp(0.0, 3.0) / pressure.clamp(0.3, 1.5).powf(0.8);
    let cool = (temp - air) / 600.0 * (1.0 + kmh / 60.0) * (1.0 + 2.0 * wet);
    (temp + (bend + 0.9 * slide_ms.min(12.0) * load.clamp(0.0, 3.0) - cool) * dt).clamp(-40.0, 160.0)
}

const AIR: f32 = 20.0;

struct Wheel {
    /// What it rolls on: as last told, and eased.
    kind: usize,
    told: (f32, f32),
    share: [f32; SURFACES],
    coarse: f32,
    holes: f32,
    temp: f32,
    travel: Option<f32>,
    rest: f32,
    slab: f32,
    /// Since the last joint of the paving (m); already told that it came onto a lid.
    joint: f32,
    on_lid: bool,
    layers: [Layer; 9],
    heard: f32,
    water: Layer,
    /// How deep it stood, eased: what it stands in over that is the step into a pool.
    waded: f32,
    splashed: f32,
}

impl Default for Wheel {
    fn default() -> Self {
        let mut share = [0.0; SURFACES];
        share[0] = 1.0;
        Wheel {
            kind: 0,
            told: (0.35, 0.0),
            share,
            coarse: 0.35,
            holes: 0.0,
            temp: AIR,
            travel: None,
            rest: 0.0,
            slab: 0.0,
            joint: 0.0,
            on_lid: false,
            layers: Default::default(),
            heard: 0.0,
            water: Default::default(),
            waded: 0.0,
            splashed: 0.0,
        }
    }
}

/// The tyres of one bus.
#[derive(Default)]
pub(crate) struct TyreSound {
    on: bool,
    pub(super) volume: f32,
    /// The ear inside the bus (0..1), and how open that is.
    cabin: f32,
    open: f32,
    wheels: Vec<Wheel>,
}

impl TyreSound {
    /// How loud, how far inside the ear is, how open that is: for a train's wheels, which are no tyres (`on` is never
    /// set for them).
    pub(crate) fn heard(&self) -> (f32, f32, f32) {
        (self.volume, self.cabin, self.open)
    }

    pub(crate) fn stop(&mut self, audio: &AudioEngine) {
        for w in &mut self.wheels {
            w.layers.iter_mut().for_each(|l| l.stop(audio));
            w.water.stop(audio);
            w.travel = None;
        }
    }

    pub(crate) fn update(&mut self, audio: &AudioEngine, v: &VehicleInstance, dt: f32) {
        let Some(rb) = v.rigid.as_ref().filter(|rb| !rb.volume.is_empty() || rb.car.is_some()) else { return self.stop(audio) };
        if dt < 1.0e-4 {
            return;
        }
        let n = if rb.car.is_some() { rb.wheels.len() } else { rb.volume.len().min(rb.wheels.len()) };
        self.wheels.resize_with(n, Wheel::default);
        let kmh = v.physics.velocity_kmh().abs();
        let street = v.host.street_cond;
        let wet = if street <= 1.0 { street } else { (2.0 - street).max(0.0) };
        let snow = (street - 1.0).clamp(0.0, 1.0);
        let made = if self.on { clips() } else { None };
        let inside = self.cabin * (1.0 - self.open);
        let h = Heard {
            gain: self.volume * (1.0 - 0.55 * inside) / (n as f32 / 4.0).max(1.0).sqrt(),
            pitch: 1.0,
            // (the floor lets more through than a shut window: they stand right under it)
            lowpass_hz: if inside > 0.02 { cab_lowpass_hz(0.38 + 0.57 * (1.0 - inside)) } else { 0.0 },
            own_doppler: true,
            wide: WIDE,
            placed: true,
        };
        for (i, w) in self.wheels.iter_mut().enumerate() {
            let (tyre, wheel) = (rb.volume.get(i), &rb.wheels[i]);
            let own = rb.car.as_ref().and_then(|c| c.wheels.get(i));
            let rest = tyre.map_or(wheel.rest_load, |t| t.rest_load()).max(500.0);
            let load = if wheel.on_ground { wheel.load / rest } else { 0.0 };
            // (a car's: it begins to squeal a little before its peak, 0.09 of slip here)
            let (slip, angle) = match (tyre, own) {
                _ if !wheel.on_ground => (0.0, 0.0),
                (Some(t), _) => (t.slip.abs(), t.slip_angle.abs()),
                (_, Some(o)) => (o.slip * 0.105, 0.0),
                _ => (0.0, 0.0),
            };
            let slide_ms = (slip.hypot(angle.sin()) - 0.04).max(0.0) * kmh / 3.6;
            // (warm air inside presses harder)
            let pressure = tyre.map_or(1.0, |t| t.setup.psi / t.setup.psi_nominal.max(1.0)) * (273.0 + w.temp) / (273.0 + AIR);
            w.temp = heat(w.temp, AIR, kmh, load, pressure, slide_ms, wet, dt);

            // snow lies on whatever is under it; the change from one surface to the next takes the tyre's own length
            let k = ease(dt, (1.2 / (kmh / 3.6).max(1.0)).clamp(0.03, 0.3));
            for (s, x) in w.share.iter_mut().enumerate() {
                let own = if s == w.kind { 1.0 } else { 0.0 };
                let want = own * (1.0 - snow) + if s == 6 { snow } else { 0.0 };
                *x += (want - *x) * k;
            }
            w.coarse += (w.told.0 - w.coarse) * k;
            w.holes += (w.told.1 * (1.0 - 0.8 * snow) - w.holes) * k;

            let travel = wheel.compression;
            let knock = w.travel.replace(travel).map_or(0.0, |was| (travel - was) / dt);
            w.rest = (w.rest - dt).max(0.0);
            w.heard += ((wheel.on_ground as i32 as f32) - w.heard) * ease(dt, 0.05);
            let depth = wheel.water_now.max(0.0);
            let into = depth - w.waded;
            w.waded += into * ease(dt, 0.35);
            w.splashed = (w.splashed - dt).max(0.0);
            let Some(c) = made else { continue };

            let r = Rolling {
                kmh,
                load,
                pressure,
                temp: w.temp,
                coarse: w.coarse,
                holes: w.holes,
                wet: wet.max((depth / 0.006).min(1.0)), // (a puddle on a road that has dried)
                slide: ((slip.hypot(angle.sin()) - 0.09) / 0.35).clamp(0.0, 1.0) * (kmh / 12.0).min(1.0),
            };
            let at = Some(match tyre {
                Some(t) => t.point.as_vec3() + Vec3::Z * 0.1,
                None => (rb.position + rb.orientation.mul_vec3(wheel.attach - rb.cog).as_dvec3()).as_vec3() - Vec3::Z * (wheel.radius - 0.1),
            });
            let say = |gain: f32, pitch: f32| VoiceParams { gain, pitch, position: at, range: 3.5, ..Default::default() };
            let all = [&c.hum, &c.roar, &c.stones, &c.gravel, &c.soft, &c.metal, &c.wet, &c.pits, &c.squeal];
            let moving = ((kmh - 0.6) / 3.0).clamp(0.0, 1.0) * w.heard;
            for ((layer, clip), (gain, pitch)) in w.layers.iter_mut().zip(all).zip(mix(&w.share, &r)) {
                layer.play(audio, clip, say(gain * moving, pitch), &h, dt);
            }
            let (gain, pitch) = in_water(depth, kmh);
            w.water.play(audio, &c.slosh, say(gain * moving, pitch), &h, dt);
            if into > 0.025 && kmh > 6.0 && w.splashed <= 0.0 {
                w.splashed = 0.45;
                let gain = (into / 0.10).min(1.0).sqrt() * (kmh / 35.0).clamp(0.15, 1.2);
                once(audio, c.plunge.clone(), say(gain, (1.15 - 2.0 * into).clamp(0.7, 1.15)), &h);
            }
            // a step: harder tyres knock harder and higher
            if knock > 0.42 && load > 1.15 && kmh > 2.0 && w.rest <= 0.0 {
                w.rest = 0.13;
                let gain = ((knock - 0.3) / 1.5).clamp(0.1, 1.0) * (0.65 + 0.35 * pressure.min(1.5));
                once(audio, c.thump.clone(), say(gain, 0.8 + 0.25 * pressure.clamp(0.2, 1.5)), &h);
            }
            // a lid or a grate: it knocks in its frame as the wheel comes onto it (told once, however long it stays)
            let lid = w.kind == GRATE;
            if lid && !w.on_lid && kmh > 3.0 && snow < 0.5 {
                let gain = 0.55 * moving * (kmh / 40.0).clamp(0.25, 1.1) * load.clamp(0.3, 2.0).sqrt();
                once(audio, c.clang.clone(), say(gain, 0.92 + 0.16 * (i as f32 * 0.37).fract()), &h);
            }
            w.on_lid = lid;
            // the joints of a pavement, one each half metre: heard one by one at a walking pace, a patter of the
            // `stones` layer once they run together
            w.joint += kmh / 3.6 * dt;
            if w.joint > 0.5 {
                w.joint %= 0.5;
                let gain = 0.16 * w.share[PAVING] * moving * (1.0 - kmh / 16.0).max(0.0) * load.clamp(0.0, 2.0).sqrt();
                if gain > 0.02 {
                    once(audio, c.thump.clone(), say(gain, 1.6), &h);
                }
            }
            // the joints between slabs of concrete, one each 5 m
            w.slab += kmh / 3.6 * dt;
            if w.slab > 5.0 {
                w.slab %= 5.0;
                let gain = 0.22 * w.share[CONCRETE] * moving * (kmh / 60.0).min(1.3) * (0.6 + 0.4 * pressure.min(1.5));
                if gain > 0.02 {
                    once(audio, c.thump.clone(), say(gain, 1.35), &h);
                }
            }
        }
        if !self.on {
            for w in &mut self.wheels {
                w.layers.iter_mut().for_each(|l| l.stop(audio));
                w.water.stop(audio);
            }
        }
    }
}

/// The tyres' own sounds on or off, how loud (0..1), how far the ear is inside the bus (0..1) and how open that is.
#[unsafe(no_mangle)]
pub extern "C" fn oo_tyre_sound(bus: *mut OoBus, on: i32, volume: f32, cabin: f32, open: f32) {
    with_bus(bus, (), |b| {
        let t = &mut b.tyres;
        t.on = on != 0 && volume > 0.0;
        t.volume = volume.clamp(0.0, 1.0);
        t.cabin = cabin.clamp(0.0, 1.0);
        t.open = open.clamp(0.0, 1.0);
    })
}

/// What wheel `i` rolls on: OMSI's `[surface]` numbers (8 metal, 9 wood, 10 paving slabs, 11 a grate or a lid), how coarse and how pitted (0..1).
#[unsafe(no_mangle)]
pub extern "C" fn oo_tyre_surface(bus: *mut OoBus, i: i32, kind: i32, coarse: f32, holes: f32) {
    with_bus(bus, (), |b| {
        if let Some(w) = usize::try_from(i).ok().and_then(|i| b.tyres.wheels.get_mut(i)) {
            w.kind = (kind.max(0) as usize).min(SURFACES - 1);
            w.told = (coarse.clamp(0.0, 1.0), holes.clamp(0.0, 1.0));
        }
        // (a car's grip goes by it too: metal and planks are as slippery as a smooth floor)
        if let (Some(w), Ok(k)) = (b.v.rigid.as_mut().filter(|r| r.car.is_some()).and_then(|r| r.wheels.get_mut(i.max(0) as usize)), u8::try_from(kind)) {
            w.surface = match k {
                8 | 9 | 11 => 2,
                10 => 1,
                k => k.min(7),
            };
        }
    })
}

/// Tyre `i` now: temperature (°C), how many of its sounds are on. Returns 0 when there is no such wheel.
#[unsafe(no_mangle)]
pub extern "C" fn oo_tyre_state(bus: *mut OoBus, i: i32, out_temp: *mut f32, out_sounds: *mut i32) -> i32 {
    with_bus(bus, 0, |b| {
        let Some(w) = usize::try_from(i).ok().and_then(|i| b.tyres.wheels.get(i)) else { return 0 };
        unsafe {
            if !out_temp.is_null() {
                *out_temp = w.temp;
            }
            if !out_sounds.is_null() {
                *out_sounds = (w.layers.iter().filter(|l| l.playing()).count() + w.water.playing() as usize) as i32;
            }
        }
        1
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn on(kind: usize, r: Rolling) -> Mix {
        let mut share = [0.0; SURFACES];
        share[kind] = 1.0;
        mix(&share, &r)
    }
    const USUAL: Rolling = Rolling { kmh: 50.0, load: 1.0, pressure: 1.0, temp: 20.0, coarse: 0.35, holes: 0.0, wet: 0.0, slide: 0.0 };
    fn loud(m: &Mix) -> f32 {
        m.iter().map(|x| x.0 * x.0).sum::<f32>().sqrt()
    }

    #[test]
    fn each_surface_has_a_sound_of_its_own() {
        let main = |k: usize| {
            let m = on(k, USUAL);
            (0..9).max_by(|a, b| m[*a].0.total_cmp(&m[*b].0)).unwrap()
        };
        assert_eq!([main(0), main(1), main(2), main(4), main(5), main(8), main(PAVING), main(GRATE)], [0, 0, 2, 4, 3, 5, 0, 5]);
        // (paving patters, asphalt does not, cobbles far more)
        assert!(on(0, USUAL)[2].0 == 0.0 && on(PAVING, USUAL)[2].0 > 0.1 && on(2, USUAL)[2].0 > 2.0 * on(PAVING, USUAL)[2].0);
        for k in 0..SURFACES {
            let l = loud(&on(k, USUAL));
            assert!((0.2..1.3).contains(&l), "surface {k}: {l}");
        }
    }

    #[test]
    fn speed_pressure_heat_water_and_holes_are_heard() {
        let at = |f: &dyn Fn(&mut Rolling)| {
            let mut r = USUAL;
            f(&mut r);
            on(0, r)
        };
        let usual = on(0, USUAL);
        assert!(loud(&at(&|r| r.kmh = 20.0)) < loud(&usual) * 0.5);
        assert!(loud(&at(&|r| r.kmh = 90.0)) > loud(&usual) * 1.5);
        assert!(at(&|r| r.kmh = 90.0)[0].1 > usual[0].1);
        assert!(at(&|r| r.temp = 70.0)[0].0 < usual[0].0);
        assert!(at(&|r| r.pressure = 0.6)[1].0 > usual[1].0 && at(&|r| r.pressure = 0.6)[0].0 < usual[0].0);
        assert!(usual[7].0 == 0.0 && at(&|r| r.pressure = 0.1)[7].0 > 0.3, "a flat one flaps");
        assert!(at(&|r| r.wet = 1.0)[6].0 > 0.4 && usual[6].0 == 0.0);
        assert!(at(&|r| r.holes = 1.0)[7].0 > 0.5);
        assert!(at(&|r| r.coarse = 1.0)[1].0 > usual[1].0 * 1.5);
        assert!(at(&|r| r.slide = 1.0)[8].0 > 0.3 && at(&|r| (r.slide, r.wet) = (1.0, 1.0))[8].0 == 0.0);
        for m in on(0, Rolling { kmh: 0.0, ..USUAL }) {
            assert!(m.0.is_finite() && m.0 < 0.01 && m.1 > 0.0);
        }
    }

    #[test]
    fn a_tyre_warms_up_and_cools_down() {
        let mut t = AIR;
        for _ in 0..36_000 {
            t = heat(t, AIR, 80.0, 1.0, 1.0, 0.0, 0.0, 0.1);
        }
        assert!((45.0..65.0).contains(&t), "{t}");
        let mut soft = AIR;
        for _ in 0..36_000 {
            soft = heat(soft, AIR, 80.0, 1.0, 0.6, 0.0, 0.0, 0.1);
        }
        assert!(soft > t + 5.0);
        for _ in 0..72_000 {
            t = heat(t, AIR, 0.0, 1.0, 1.0, 0.0, 0.0, 0.1);
        }
        assert!((t - AIR).abs() < 1.0, "{t}");
        assert!(heat(AIR, AIR, 60.0, 1.0, 1.0, 8.0, 0.0, 1.0) > AIR + 5.0, "a slide heats it at once");
    }

    #[test]
    fn the_loops_close() {
        let c = make_clips();
        for (k, c) in [&c.hum, &c.roar, &c.stones, &c.gravel, &c.soft, &c.metal, &c.wet, &c.pits, &c.squeal, &c.slosh].into_iter().enumerate() {
            let (v, n) = (&c.samples, c.samples.len());
            let step = |a: i16, b: i16| (a as i32 - b as i32).abs();
            let most = v.windows(2).map(|w| step(w[0], w[1])).max().unwrap();
            assert!(step(v[n - 1], v[0]) <= most, "a click where loop {k} turns");
        }
        let t = &c.thump.samples;
        let peak = (0..t.len()).max_by_key(|i| (t[*i] as i32).abs()).unwrap();
        assert!(peak < t.len() / 8, "the thump comes at once: {peak} of {}", t.len());
        let p = &c.plunge.samples;
        let peak = (0..p.len()).max_by_key(|i| (p[*i] as i32).abs()).unwrap();
        assert!(peak < p.len() / 5 && (p[p.len() - 1] as i32).abs() < 200, "the splash comes at once and dies away: {peak}");
    }

    #[test]
    fn deep_water_is_heard_by_its_depth() {
        assert_eq!(in_water(0.0, 40.0).0, 0.0);
        assert_eq!(in_water(0.008, 40.0).0, 0.0, "a wet road has its own sound");
        assert!(in_water(0.05, 30.0).0 > 0.3 && in_water(0.15, 30.0).0 > in_water(0.05, 30.0).0);
        assert!(in_water(0.15, 30.0).1 < in_water(0.05, 30.0).1, "deeper sounds lower");
        assert!(in_water(0.15, 5.0).0 < in_water(0.15, 30.0).0 * 0.4 && in_water(0.15, 0.0).0 == 0.0);
        let most = in_water(9.0, 300.0);
        assert!(most.0 < 1.7 && most.1.is_finite());
    }
}
