//! What a train is heard by on its rails, besides its own sound set: the knock of every wheel over the joint between
//! two pieces of track (harder and faster with its speed, deeper under a heavy car, the left and the right rail each on
//! their own), the squeal of the flanges in a tight bend and of wheels that slide, and the sparks steel strikes from
//! steel there.

use std::collections::{HashMap, VecDeque};
use std::sync::{Arc, OnceLock};

use glam::{DVec3, Vec3};
use omsi_audio::soundset::{Heard, cab_lowpass_hz};
use omsi_audio::{AudioEngine, Clip, VoiceParams};
use omsi_sim::VehicleInstance;
use omsi_sim::traffic::Network;
use omsi_sim::ai_traffic::model::AiCar;

use super::traffic_audio::{Layer, RATE, WIDE, loop_low, once, thumps, to_clip};

/// Joints are kept this far behind the first axle (m): a long train's length.
const KEPT: f64 = 400.0;
/// Nobody hears a knock from farther away (m), nor more than so many of them in one step.
const EAR: f32 = 140.0;
const MOST: usize = 16;
const SPARKS: usize = 56;
/// Of all the wheels that rub, so many nearest the camera strike them (the renderer takes only so many glows).
const STRIKERS: usize = 6;

/// The joints a train has come over, by the distance it had run when its reference point was there.
#[derive(Default)]
pub(crate) struct Joints(VecDeque<Joint>);

#[derive(Clone, Copy)]
struct Joint {
    u: f64,
    /// How hard the wheels take it, 1: a plain one.
    hard: f32,
    /// How much later the gap of the left and of the right rail comes (m): the two are never cut square.
    late: [f32; 2],
}

/// How hard the wheels take the joint from the end of one piece of track to the start of the next (place, heading
/// deg): a step in height, a kink or a gap between the two makes it worse.
pub(crate) fn hardness(from: (DVec3, f32), to: (DVec3, f32)) -> f32 {
    let d = to.0 - from.0;
    let kink = ((to.1 - from.1 + 540.0).rem_euclid(360.0) - 180.0).abs();
    let share = |x: f32, most: f32| (x / most).min(1.0);
    0.85 + 0.6 * share(d.z.abs() as f32, 0.01) + 0.4 * share(kink, 1.0) + 0.25 * share(d.truncate().length() as f32, 0.03)
}

impl Joints {
    pub(crate) fn clear(&mut self) {
        self.0.clear();
    }

    /// One at `u`, `hard` to go over (see [`hardness`]), at `place` in the world: every train finds it the same.
    pub(crate) fn add(&mut self, u: f64, hard: f32, place: DVec3) {
        if !self.0.iter().any(|j| (j.u - u).abs() < 0.5) {
            let k = ((place.x * 4.0).round() as i64).wrapping_mul(73_856_093) ^ ((place.y * 4.0).round() as i64).wrapping_mul(19_349_663);
            let skew = (k.rem_euclid(101) as f32 / 100.0 - 0.5) * 0.24;
            self.0.push_back(Joint { u, hard, late: [skew.max(0.0), (-skew).max(0.0)] });
        }
    }

    /// Those now too far behind or, backing up, ahead of the train are forgotten.
    pub(crate) fn keep(&mut self, u: f64, first: f64) {
        self.0.retain(|j| j.u > u - KEPT && j.u < u + first + 2.0);
    }

    /// Did a wheel `off` ahead of the reference point (behind: negative), on the left (0) or right (1) rail, go over one
    /// between `from` and `to`? How hard it was.
    pub(crate) fn crossed(&self, from: f64, to: f64, off: f64, side: usize) -> Option<f32> {
        let (a, b) = if from < to { (from + off, to + off) } else { (to + off, from + off) };
        self.0.iter().find(|j| (j.u + j.late[side] as f64) > a && (j.u + j.late[side] as f64) <= b).map(|j| j.hard)
    }
}

/// One wheel over one joint: where, and how many tonnes stand on its axle.
#[derive(Clone, Copy)]
pub(crate) struct Knock {
    pub at: Vec3,
    pub tonnes: f32,
    /// The part of the train: 0 the front one.
    pub part: usize,
    /// How hard the joint was.
    pub hard: f32,
    /// -1 the left wheel, 1 the right one, and how far ahead of its car's middle it runs (m).
    pub side: f32,
    pub ahead: f32,
}

/// Every wheel of `v` and of what it pulls that went over a joint, with the weight of the car and of the people in it.
pub(crate) fn knocks(v: &VehicleInstance, joints: &Joints, from: f64, to: f64, out: &mut Vec<Knock>) {
    if joints.0.is_empty() || (to - from).abs() < 1e-6 {
        return;
    }
    let mut part = |k: usize, axles: &[omsi_vehicle::Axle], mass: f32, pos: DVec3, (heading, body): (f64, f64), behind: f64| {
        let tonnes = mass / 1000.0;
        let turn = if ((body - heading).rem_euclid(360.0) - 180.0).abs() < 90.0 { -1.0 } else { 1.0 };
        // (a car without axles in its file still runs on two bogies)
        let two = [6.0, 4.0, -4.0, -6.0];
        let longs: Vec<f32> = if axles.is_empty() { two.to_vec() } else { axles.iter().map(|a| a.long).collect() };
        let h = heading.to_radians();
        for l in &longs {
            // (a car coupled the other way round: its first axle runs last)
            let l = *l * turn;
            for (i, side) in [-1.0f32, 1.0].into_iter().enumerate() {
                let Some(hard) = joints.crossed(from, to, l as f64 - behind, i) else { continue };
                let at = pos + DVec3::new(h.sin(), h.cos(), 0.0) * l as f64 + DVec3::new(h.cos(), -h.sin(), 0.0) * (0.75 * side) as f64 + DVec3::Z * 0.2;
                out.push(Knock { at: at.as_vec3(), tonnes: (tonnes / longs.len() as f32).clamp(2.0, 30.0), part: k, hard, side, ahead: l });
            }
        }
    };
    part(0, &v.ty.def.axles, v.ty.def.mass_kg() + v.rail_ride.load_kg, v.position, (v.heading, v.body_heading()), 0.0);
    let (mut behind, mut was) = (0.0, v.position);
    for (k, t) in v.trailers.iter().enumerate() {
        behind += (t.position - was).length();
        was = t.position;
        part(k + 1, &t.ty.def.axles, t.ty.def.mass_kg() + t.rail_ride.load_kg, t.position, (t.heading, t.body_heading()), behind);
    }
}

/// The bodies feel their wheels' knocks: the car drops at that end and to that side; a heavy one less.
pub(crate) fn shake(v: &mut VehicleInstance, list: &[Knock], speed: f32) {
    let fast = (speed.abs() / 20.0).min(1.5);
    for k in list {
        let drop = 0.006 * fast * k.hard * (12.0 / k.tonnes).sqrt().min(1.5);
        let ride = if k.part == 0 { Some(&mut v.rail_ride) } else { v.trailers.get_mut(k.part - 1).map(|t| &mut t.rail_ride) };
        if let Some(r) = ride {
            r.kick(-drop, -drop * k.ahead / 40.0, drop * k.side * 0.7);
        }
    }
}

struct Clips {
    knock: Arc<Clip>,
    squeal: Arc<Clip>,
}

fn clips() -> Option<&'static Clips> {
    static MADE: OnceLock<Clips> = OnceLock::new();
    static ASKED: std::sync::Once = std::sync::Once::new();
    ASKED.call_once(|| {
        let _ = std::thread::Builder::new().name("rail-clips".into()).spawn(|| {
            // the wheel drops into the gap and hits the next rail: a dull body and a short ring of steel
            let n = RATE * 2 / 5;
            let mut v = thumps(n, 1, &[(64.0, 0.05, 1.0), (128.0, 0.03, 0.8), (415.0, 0.02, 0.35), (1180.0, 0.011, 0.16)], (0.004, 0.7), 0.0, 0.0, 0x71E3_0A5D);
            v.rotate_left(n / 2);
            loop_low(&mut v, 2600.0);
            // (whole turns in two seconds, or the loop clicks)
            let squeal: Vec<f32> = (0..RATE * 2)
                .map(|i| {
                    let t = i as f32 / RATE as f32 * std::f32::consts::TAU;
                    let shake = 2.5 * (t * 2.0).sin() + 0.8 * (t * 7.0).sin();
                    let swell = 0.6 + 0.4 * (t * 1.5 * 2.0).sin();
                    ((t * 2310.0 + shake).sin() + 0.5 * (t * 3465.0 + shake * 1.5).sin() + 0.3 * (t * 4620.0 + shake * 2.0).sin()) * swell
                })
                .collect();
            let _ = MADE.set(Clips { knock: to_clip(v, 0.95), squeal: to_clip(squeal, 0.45) });
        });
    });
    MADE.get()
}

fn play_knocks(audio: &AudioEngine, list: &[Knock], kmh: f32, ear: Vec3, h: &Heard) {
    let Some(c) = clips() else { return };
    let fast = (kmh.abs() / 70.0).powf(0.7).clamp(0.0, 1.5);
    if fast < 0.04 {
        return;
    }
    let mut near: Vec<(f32, &Knock)> = list.iter().map(|k| ((k.at - ear).length(), k)).filter(|k| k.0 < EAR).collect();
    near.sort_by(|a, b| a.0.total_cmp(&b.0));
    for (_, k) in near.into_iter().take(MOST) {
        let heavy = k.tonnes / 14.0;
        // (two wheels make what one axle did; each rail rings a little on its own)
        let gain = (0.5 * fast * heavy.powf(0.4) * k.hard).clamp(0.02, 1.4);
        let pitch = ((1.0 / heavy).powf(0.22) * (0.92 + 0.12 * fast) * (1.0 + 0.035 * k.side)).clamp(0.7, 1.45);
        once(audio, c.knock.clone(), VoiceParams { gain, pitch, position: Some(k.at), range: 7.0, ..Default::default() }, h);
    }
}

struct Spark {
    at: Vec3,
    vel: Vec3,
    left: f32,
    whole: f32,
}

/// The player's train on its rails.
#[derive(Default)]
pub(crate) struct RailSound {
    pub list: Vec<Knock>,
    /// How hard the flanges press in the bend (0..1), where the outer rail is under the axles, and the way it goes.
    pub grind: f32,
    pub rubs: Vec<Vec3>,
    pub going: Vec3,
    /// How hard its wheels slide or spin on the rails (0..1), where they do, and what their rims throw backwards or ahead.
    slide: f32,
    slips: Vec<Vec3>,
    thrown: Vec3,
    /// What the steel gives off there: friction force times speed, 1: a shower.
    heat: [f32; 2],
    squeal: Layer,
    sparks: Vec<Spark>,
    due: [f32; 2],
    seed: u32,
    pub ear: Vec3,
}

impl RailSound {
    pub(crate) fn stop(&mut self, audio: &AudioEngine) {
        self.squeal.stop(audio);
    }

    fn chance(&mut self) -> f32 {
        self.seed = self.seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        (self.seed >> 8) as f32 / (1u32 << 24) as f32
    }

    /// `volume`, `cabin`, `open` as the tyres have them.
    pub(crate) fn update(&mut self, audio: &AudioEngine, kmh: f32, ear: Vec3, (volume, cabin, open): (f32, f32, f32), dt: f32) {
        self.ear = ear;
        self.burn(dt);
        if volume <= 0.0 {
            self.list.clear();
            return self.stop(audio);
        }
        let inside = cabin * (1.0 - open);
        let h = Heard {
            gain: volume * (1.0 - 0.4 * inside),
            pitch: 1.0,
            lowpass_hz: if inside > 0.02 { cab_lowpass_hz(0.38 + 0.57 * (1.0 - inside)) } else { 0.0 },
            own_doppler: true,
            wide: WIDE,
            placed: true,
        };
        self.heard(audio, kmh, ear, &h, dt);
    }

    fn heard(&mut self, audio: &AudioEngine, kmh: f32, ear: Vec3, h: &Heard, dt: f32) {
        let list = std::mem::take(&mut self.list);
        play_knocks(audio, &list, kmh, ear, h);
        let Some(c) = clips() else { return };
        let at = self.rubs.iter().chain(&self.slips).copied().min_by(|a, b| (*a - ear).length_squared().total_cmp(&(*b - ear).length_squared()));
        let pitch = 0.85 + 0.25 * (kmh.abs() / 60.0).min(1.0);
        // (a wheel that slides howls lower than a flange)
        let (gain, pitch) = if self.slide > self.grind { (0.4 * self.slide, 0.62 + 0.12 * (kmh.abs() / 60.0).min(1.0)) } else { (0.5 * self.grind, pitch) };
        self.squeal.play(audio, &c.squeal, VoiceParams { gain, pitch, position: at.or(Some(ear)), range: 6.0, ..Default::default() }, h, dt);
    }

    fn burn(&mut self, dt: f32) {
        for s in &mut self.sparks {
            s.left -= dt;
            s.vel.z -= 9.8 * dt;
            s.at += s.vel * dt;
        }
        self.sparks.retain(|s| s.left > 0.0);
        for i in 0..2 {
            let ear = self.ear;
            let near = |a: &Vec3, b: &Vec3| (*a - ear).length_squared().total_cmp(&(*b - ear).length_squared());
            if self.heat[i] >= 0.08 {
                if i == 0 { self.rubs.sort_by(near) } else { self.slips.sort_by(near) }
            }
            let (n, base) = if i == 0 { (self.rubs.len(), self.going) } else { (self.slips.len(), self.thrown) };
            if self.heat[i] < 0.08 || n == 0 {
                continue;
            }
            let n = n.min(STRIKERS);
            self.due[i] += dt * 200.0 * self.heat[i].min(2.0);
            while self.due[i] >= 1.0 {
                self.due[i] -= 1.0;
                if self.sparks.len() >= SPARKS {
                    continue;
                }
                let k = ((self.chance() * n as f32) as usize).min(n - 1);
                let side = Vec3::new(self.chance() - 0.5, self.chance() - 0.5, 0.0) * 2.4;
                let vel = base * (0.55 + 0.3 * self.chance()) + side + Vec3::Z * (0.6 + 2.0 * self.chance());
                let whole = 0.12 + 0.3 * self.chance();
                let at = if i == 0 { self.rubs[k] } else { self.slips[k] };
                self.sparks.push(Spark { at, vel, left: whole, whole });
            }
        }
    }

    /// A few more where a wheel hits a joint hard at speed.
    pub(crate) fn strike(&mut self, list: &[Knock], speed: f32, wet: f32) {
        for k in list {
            let blow = k.hard * (speed.abs() / 22.0).powi(2) * (k.tonnes / 12.0).sqrt() * (1.0 - 0.7 * wet.clamp(0.0, 1.0));
            if blow < 1.0 || self.sparks.len() >= SPARKS || self.chance() > 0.25 * blow {
                continue;
            }
            for _ in 0..2 {
                let vel = self.going * 0.7 + Vec3::new(self.chance() - 0.5, self.chance() - 0.5, 0.0) * 2.0 + Vec3::Z * (0.4 + 1.4 * self.chance());
                let whole = 0.1 + 0.15 * self.chance();
                self.sparks.push(Spark { at: k.at - Vec3::Z * 0.12, vel, left: whole, whole });
            }
        }
    }

    pub(crate) fn burning(&self) -> usize {
        self.sparks.len()
    }

    /// What its wheels rub on the rails now: `bend` the curvature it is in (1/m, positive to the right), `slip` how
    /// much faster than the train its wheels turn (m/s).
    pub(crate) fn press(&mut self, v: &VehicleInstance, bend: f32, speed: f32, slip: f32) {
        let side = speed * speed * bend.abs();
        // (a bend under 300 m grinds at a walk already; a wide one only when it is taken too fast)
        let tight = ((bend.abs() - 1.0 / 300.0) * 90.0).clamp(0.0, 0.5) * (speed.abs() / 6.0).min(1.0);
        // (a railway's raised outer rail carries the first m/s² of it, a street's flat track nothing)
        let held = if omsi_sim::rail::RailClass::of(&v.ty.def) == Some(omsi_sim::rail::RailClass::Tram) { 0.7 } else { 1.6 };
        let want = (tight + (side - held).clamp(0.0, 1.0)).min(1.0);
        self.grind += (want - self.grind) * 0.06;
        self.slide = ((slip.abs() - 0.2) / 3.0).clamp(0.0, 1.0);
        self.rubs.clear();
        self.slips.clear();
        self.heat = [0.0; 2];
        if self.grind <= 0.03 && self.slide <= 0.0 {
            return;
        }
        // friction: the weight on the axle, times how fast steel runs over steel; a wet rail takes the most of it
        let axle = (v.ty.def.mass_kg() + v.rail_ride.load_kg) / 1000.0 / v.ty.def.axles.len().max(1) as f32;
        let force = (axle.clamp(2.0, 25.0) / 12.0).sqrt() * (1.0 - 0.7 * v.host.street_cond.clamp(0.0, 1.0));
        self.heat = [(self.grind - 0.35).max(0.0) * 1.6 * (speed.abs() / 12.0).min(1.6) * force, self.slide * (slip.abs() / 4.0).min(1.8) * force];
        let (grind, slide) = (self.grind > 0.03, self.slide > 0.0);
        let out = -bend.signum() as f64 * 0.75;
        let (rubs, slips) = (&mut self.rubs, &mut self.slips);
        let mut under = |pos: DVec3, heading: f64, axles: &[omsi_vehicle::Axle]| {
            let h = heading.to_radians();
            let (f, r) = (DVec3::new(h.sin(), h.cos(), 0.0), DVec3::new(h.cos(), -h.sin(), 0.0));
            for a in axles {
                let mid = pos + f * a.long as f64 + DVec3::Z * 0.08;
                if grind {
                    rubs.push((mid + r * out).as_vec3());
                }
                // (spinning, only the driven ones; sliding, whatever is braked)
                if slide && (a.driven || slip * speed < 0.0) {
                    slips.extend([-0.75, 0.75].map(|x| (mid + r * x).as_vec3()));
                }
            }
        };
        under(v.position, v.heading, &v.ty.def.axles);
        v.trailers.iter().take(6).for_each(|t| under(t.position, t.heading, &t.ty.def.axles));
        let h = v.heading.to_radians();
        let ahead = Vec3::new(h.sin() as f32, h.cos() as f32, 0.0);
        self.going = ahead * speed;
        // (the rim goes backwards under a wheel that spins, on with the train under one that slides)
        self.thrown = ahead * if slip * speed < 0.0 { speed } else { -slip };
    }

    /// The sparks as lamps' glows: x y z, no direction, r g b, size.
    pub(crate) fn glows(&self, out: &mut Vec<[f32; 10]>, cap: usize) {
        for s in self.sparks.iter().take(cap.saturating_sub(out.len())) {
            let hot = (s.left / s.whole).clamp(0.0, 1.0);
            out.push([s.at.x, s.at.y, s.at.z, 0.0, 0.0, 0.0, 1.0, 0.45 + 0.45 * hot, 0.12 + 0.5 * hot * hot, 0.05 + 0.07 * hot]);
        }
    }
}

/// An AI train near the camera.
#[derive(Default)]
struct AiRail {
    joints: Joints,
    /// The lane whose end is known already, and how far it had run.
    lane: Option<usize>,
    from: f64,
    fx: RailSound,
}

/// The AI's trains near the ear.
#[derive(Default)]
pub(super) struct AiRails {
    near: HashMap<u64, AiRail>,
    logged: f32,
    knocked: usize,
}

impl AiRails {
    /// Their wheels on the rails in a step: who knocks, what their bodies feel of it, what grinds.
    pub(super) fn ride(&mut self, cars: &mut [AiCar], net: &Network, ear: DVec3, dt: f32, audio: Option<&AudioEngine>) {
        let is_near = |c: &AiCar| c.is_rail() && ((c.vehicle.position - ear).length() < 600.0);
        if !self.near.is_empty() {
            self.near.retain(|id, r| {
                let stays = cars.iter().any(|c| c.id == *id && is_near(c));
                if let (false, Some(a)) = (stays, audio) {
                    r.fx.stop(a);
                }
                stays
            });
        }
        static LOG: OnceLock<bool> = OnceLock::new();
        let log = *LOG.get_or_init(|| std::env::var_os("FEDITOR_RAIL_LOG").is_some());
        self.logged += dt;
        let say = log && self.logged >= 2.0;
        if say {
            self.logged = 0.0;
        }
        for c in cars.iter_mut().filter(|c| is_near(c)) {
            let u = c.state.odometer as f64;
            let r = self.near.entry(c.id).or_insert_with(|| AiRail { from: u, ..Default::default() });
            // the joint at the end of the lane it is on, known before its first axle is there
            if let (Some(n), Some(lane)) = (c.state.upcoming().next().and_then(|n| net.lanes.get(n)), net.lanes.get(c.state.lane)) {
                if r.lane != Some(c.state.lane) {
                    r.lane = Some(c.state.lane);
                    let to = n.at(0.0);
                    r.joints.add(u + (lane.length() - c.state.s) as f64, hardness(lane.at(lane.length()), to), to.0);
                }
            }
            r.joints.keep(u, 1.0e9);
            let from = std::mem::replace(&mut r.from, u);
            let had = r.fx.list.len();
            if (u - from).abs() < 20.0 {
                knocks(&c.vehicle, &r.joints, from, u, &mut r.fx.list);
            }
            let speed = c.state.speed;
            let bend = net.lanes.get(c.state.lane).map_or(0.0, |l| l.curvature_at(c.state.s));
            r.fx.press(&c.vehicle, bend, speed, 0.0);
            let new = r.fx.list[had..].to_vec();
            shake(&mut c.vehicle, &new, speed);
            r.fx.strike(&new, speed, c.vehicle.host.street_cond);
            r.fx.ear = ear.as_vec3();
            r.fx.burn(dt);
            self.knocked += new.len();
            if say {
                let ride = &c.vehicle.rail_ride;
                crate::say(0, &format!("rail ride, AI {} ({} cars): {:.1} km/h, {} wheel knocks, bogies {:.2}/{:.2} deg, roll {:.2} pitch {:.2} deg, heave {:.1} side {:.1} mm, load {:.0} kg, grind {:.2}, {} sparks",
                    c.vehicle.ty.def.path.file_name().map(|n| n.to_string_lossy()).unwrap_or_default(), 1 + c.vehicle.trailers.len(), speed * 3.6, self.knocked,
                    ride.yaw[0], ride.yaw[1], ride.lean[1], ride.lean[0], ride.lean[2] * 1000.0, ride.lean[3] * 1000.0, ride.load_kg, r.fx.grind, r.fx.burning()));
            }
        }
        if say {
            self.knocked = 0;
        }
    }

    pub(super) fn sound(&mut self, cars: &[AiCar], audio: &AudioEngine, ear: DVec3, h: &Heard, dt: f32) {
        for (id, r) in &mut self.near {
            if let Some(c) = cars.iter().find(|c| c.id == *id) {
                r.fx.heard(audio, c.state.speed * 3.6, ear.as_vec3(), h, dt);
            }
        }
    }

    pub(super) fn stop(&mut self, audio: &AudioEngine) {
        self.near.drain().for_each(|(_, mut r)| r.fx.stop(audio));
    }

    /// The sparks of train `id`.
    pub(super) fn glows(&self, id: u64, out: &mut Vec<[f32; 10]>, cap: usize) {
        if let Some(r) = self.near.get(&id) {
            r.fx.glows(out, cap);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_wheel_knocks_once_over_a_joint() {
        let mut j = Joints::default();
        j.add(10.0, 1.0, DVec3::new(31.0, 7.0, 0.0));
        j.add(10.2, 1.0, DVec3::ZERO); // (the same one)
        for off in [6.0, 4.0, -4.0, -6.0, -80.0] {
            for side in 0..2 {
                let n = (0..1000).filter(|i| j.crossed(*i as f64 * 0.1, (*i + 1) as f64 * 0.1, off, side).is_some()).count();
                assert_eq!(n, 1, "{off}");
            }
        }
        // the two rails are not cut square: one side is first
        let at = |side| (0..200_000).find(|i| j.crossed(*i as f64 * 1e-3, (*i + 1) as f64 * 1e-3, 0.0, side).is_some()).unwrap();
        assert!(at(0) != at(1) && (at(0) as i32 - at(1) as i32).abs() <= 125, "{} {}", at(0), at(1));
        j.keep(500.0, 6.0);
        assert!(j.crossed(0.0, 500.0, 0.0, 0).is_none());
    }

    #[test]
    fn a_step_or_a_kink_makes_a_joint_harder() {
        let a = (DVec3::ZERO, 10.0);
        let plain = hardness(a, a);
        let step = hardness(a, (DVec3::Z * 0.008, 10.0));
        let kink = hardness((DVec3::ZERO, 359.8), (DVec3::ZERO, 0.6));
        assert!(plain < 1.0 && step > plain + 0.4 && kink > plain + 0.2 && kink < plain + 0.4, "{plain} {step} {kink}");
    }

    #[test]
    fn sparks_fly_with_the_friction_and_go_out() {
        let shower = |heat: [f32; 2]| {
            let mut r = RailSound { heat, rubs: vec![Vec3::ZERO], slips: vec![Vec3::X], going: Vec3::Y * 15.0, seed: 7, ..Default::default() };
            (0..60).for_each(|_| r.burn(1.0 / 60.0));
            let mut out = Vec::new();
            r.glows(&mut out, 64);
            r.heat = [0.0; 2];
            (0..60).for_each(|_| r.burn(1.0 / 60.0));
            assert!(r.sparks.is_empty());
            out.len()
        };
        let (none, some, many) = (shower([0.0; 2]), shower([0.3, 0.0]), shower([1.0, 1.0]));
        assert!(none == 0 && some >= 3 && many > some && many <= SPARKS, "{none} {some} {many}");
    }
}
