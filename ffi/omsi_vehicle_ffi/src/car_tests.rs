//! The manoeuvres of a proving ground for the player's cars, on flat ground, without a map: `tabla` prints the figures.

use super::*;
use glam::DVec3;
use omsi_sim::rigid::{GroundProbe, RigidBody, car::CarSpec};

pub struct Rig {
    pub rb: RigidBody,
    pub car: CarDrive,
    pub t: f32,
    /// The furthest its nose stood off the way it went (deg), since it was last set to 0.
    pub worst: f32,
    old: bool,
    /// Height of the ground at a place, and what it is made of ([surface] id).
    pub ground: fn(f64, f64) -> f64,
    pub clutch: f32,
}

pub fn asset(file: &str) -> std::path::PathBuf {
    std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets/own_cars").join(file)
}

impl Rig {
    pub fn new(file: &str, old: bool) -> Rig {
        let mut def = VehicleDef::load(&asset(file)).unwrap();
        def.path = format!("O/Vehicles/Feditor_Coches/{file}").into();
        prepare(&mut def);
        let mut rb = RigidBody::from_definition(&def, &[]);
        let mut car = CarDrive::new(&def);
        if !old {
            car.build(&mut rb);
            // (a wheel and pedals: nothing eases what is asked for)
            car.works.as_mut().unwrap().pedals = true;
        } else {
            rb.set_volume(true);
            rb.set_strips(true);
        }
        rb.place(DVec3::ZERO, 0.0);
        car.engine = true;
        let mut r = Rig { rb, car, t: 0.0, worst: 0.0, old, ground: |_, _| 0.0, clutch: 0.0 };
        r.go(0.0, 0.0, 0.0, 1.0);
        r
    }

    /// One picture; positive steering is to the right.
    pub fn frame(&mut self, gas: f32, brake: f32, steer: f32, dt: f32) {
        let g = self.ground;
        let flat = move |x: f64, y: f64, top: f64| {
            let z = g(x, y);
            if z <= top { GroundProbe { below: Some(z), above: None } } else { GroundProbe { below: None, above: Some(z) } }
        };
        let v = self.rb.forward_speed();
        if self.old {
            let (torque, stop) = self.car.forces(gas, brake, v, dt);
            self.rb.step(dt, torque, &[stop / 4.0; 4], steer, &flat);
        } else {
            self.car.command(&mut self.rb, gas, brake, self.clutch, dt);
            self.rb.step(dt, 0.0, &[0.0; 4], steer, &flat);
        }
        self.t += dt;
        self.worst = self.worst.max(self.beta().abs());
    }

    pub fn go(&mut self, gas: f32, brake: f32, steer: f32, secs: f32) {
        for _ in 0..(secs * 60.0).round() as usize {
            self.frame(gas, brake, steer, 1.0 / 60.0);
        }
    }

    pub fn v(&self) -> f32 {
        self.rb.forward_speed()
    }

    pub fn speed(&self) -> f32 {
        self.rb.velocity.truncate().length()
    }

    pub fn beta(&self) -> f32 {
        if self.speed() < 2.0 {
            return 0.0;
        }
        self.rb.velocity.dot(self.rb.orientation.mul_vec3(Vec3::X)).atan2(self.v()).to_degrees()
    }

    /// Up to `kmh` straight on, as fast as it goes (false: it does not reach it).
    pub fn reach(&mut self, kmh: f32) -> bool {
        let from = self.t;
        while self.v() * 3.6 < kmh {
            self.frame(1.0, 0.0, 0.0, 1.0 / 60.0);
            if self.t - from > 90.0 {
                return false;
            }
        }
        true
    }

    /// The steering (share of the lock) for a road wheel's angle.
    pub fn lock(&self, deg: f32) -> f32 {
        (deg.to_radians().tan() / 2.65 / self.rb.inv_min_turn_radius).clamp(-1.0, 1.0)
    }

    /// The foot that keeps `kmh`.
    pub fn cruise(&self, kmh: f32) -> f32 {
        (0.25 + (kmh / 3.6 - self.v()) * 0.35).clamp(0.0, 1.0)
    }
}

pub fn accelerate(file: &str, old: bool) -> f32 {
    let mut r = Rig::new(file, old);
    let from = r.t;
    if r.reach(100.0) { r.t - from } else { f32::NAN }
}

/// Metres from 100 km/h to a stand, and how far it came off its line (m).
pub fn stop(file: &str, old: bool) -> (f32, f32) {
    let mut r = Rig::new(file, old);
    if !r.reach(100.0) {
        return (f32::NAN, 0.0);
    }
    let from = r.rb.position;
    while r.v() > 0.2 && r.t < 200.0 {
        r.frame(0.0, 1.0, 0.0, 1.0 / 60.0);
    }
    let way = r.rb.position - from;
    (way.y as f32, way.x.abs() as f32)
}

/// The most it holds round a bend at 80 km/h (g), turning in slowly.
pub fn bend(file: &str, old: bool) -> (f32, f32) {
    let mut r = Rig::new(file, old);
    r.reach(80.0);
    r.worst = 0.0;
    let (mut best, mut mean) = (0.0f32, 0.0f32);
    for i in 0..900 {
        let gas = r.cruise(80.0);
        let deg = i as f32 / 900.0 * 14.0;
        r.frame(gas, 0.0, r.lock(deg), 1.0 / 60.0);
        mean += (r.v() * -r.rb.omega.z / 9.81 - mean) * 0.05;
        best = best.max(mean);
    }
    (best, r.worst)
}

/// Full brakes from 100 km/h in a bend of half a g: the worst angle of its nose (deg).
pub fn brake_in_bend(file: &str, old: bool) -> f32 {
    let mut r = Rig::new(file, old);
    r.reach(100.0);
    let mut steer = 0.0;
    for _ in 0..180 {
        let now = r.v() * -r.rb.omega.z / 9.81;
        steer = (steer + (0.5 - now) * 0.0025f32).clamp(0.0, 0.5);
        r.frame(r.cruise(100.0), 0.0, steer, 1.0 / 60.0);
    }
    r.worst = 0.0;
    while r.v() > 3.0 && r.t < 200.0 {
        r.frame(0.0, 1.0, steer, 1.0 / 60.0);
    }
    r.worst
}

/// A swerve at 120 km/h (or what it gives): over to 5 degrees and back in 1.4 s, held a moment, straight: the worst angle.
pub fn swerve(file: &str, old: bool) -> f32 {
    let mut r = Rig::new(file, old);
    r.reach(120.0f32.min(r.car.top_kmh() * 0.9));
    r.worst = 0.0;
    let from = r.t;
    while r.t - from < 5.0 {
        let t = r.t - from;
        let a = if t < 1.05 { (t / 1.4 * std::f32::consts::TAU).sin() } else if t < 1.55 { -1.0 } else { 0.0 };
        r.frame(0.0, 0.0, r.lock(5.0 * a), 1.0 / 60.0);
    }
    r.worst
}

/// Off the throttle and hard on the wheel at 90 km/h.
pub fn lift(file: &str, old: bool) -> f32 {
    let mut r = Rig::new(file, old);
    r.reach(90.0);
    r.go(1.0, 0.0, r.lock(3.5), 1.5);
    r.worst = 0.0;
    r.go(0.0, 0.0, r.lock(8.0), 3.0);
    r.worst
}

pub fn table(old: bool) -> String {
    let mut s = String::from("| coche | 0-100 (s) | 100-0 (m) | curva 80 km/h (g) | ángulo en esa curva (°) | frenar en curva (°) | volantazo (°) | soltar y girar (°) |\n|---|---|---|---|---|---|---|---|\n");
    for m in files() {
        let (way, _) = stop(m.file, old);
        let (g, b) = bend(m.file, old);
        s += &format!("| {} | {:.1} | {:.1} | {:.2} | {:.0} | {:.0} | {:.0} | {:.0} |\n", m.file.trim_end_matches(".ovh"), accelerate(m.file, old), way, g, b, brake_in_bend(m.file, old), swerve(m.file, old), lift(m.file, old));
    }
    s
}

fn files() -> impl Iterator<Item = &'static own_cars::Model> {
    // (the lorries of the service are other vehicles; one whose files are not here yet is none)
    own_cars::models().iter().filter(|m| m.mass_kg <= 3500.0 && std::path::Path::new(concat!(env!("CARGO_MANIFEST_DIR"), "/../../assets/own_cars")).join(m.file).is_file())
}

fn aided(m: &own_cars::Model) -> CarSpec {
    crate::car_specs::own(m)
}

#[test]
fn they_pull_as_their_class_does() {
    for m in files() {
        let s = accelerate(m.file, false);
        // (a sports car of 145 kW in 5 to 6 s, the old one of 30 kW in 25)
        let per_kw = m.mass_kg / m.power_kw;
        let usual = 0.62 * per_kw + 2.2;
        assert!((s / usual - 1.0).abs() < 0.45 && (4.5..28.0).contains(&s), "{}: {s:.1} s, usual {usual:.1}", m.file);
    }
}

#[test]
fn they_reach_the_speed_of_their_sheet() {
    for m in files() {
        let mut r = Rig::new(m.file, false);
        r.go(1.0, 0.0, 0.0, 150.0);
        let share = r.v() * 3.6 / m.top_kmh;
        assert!((0.9..1.07).contains(&share), "{}: {:.0} of {} km/h", m.file, r.v() * 3.6, m.top_kmh);
    }
}

#[test]
fn they_stop_straight_and_as_short_as_their_brakes_say() {
    for m in files() {
        let (way, off) = stop(m.file, false);
        let s = aided(m);
        let most = if s.abs { 46.0 } else { 70.0 };
        assert!((33.0..most).contains(&way) && off < if s.abs { 0.8 } else { 2.5 }, "{}: {way:.1} m, {off:.2} m off its line", m.file);
    }
}

#[test]
fn none_spins() {
    for m in files() {
        let (g, a) = bend(m.file, false);
        assert!((0.6..1.12).contains(&g) && a < 25.0, "{}: {g:.2} g, {a:.0} deg", m.file);
        let b = brake_in_bend(m.file, false);
        assert!(b < 12.0, "{}: braking in a bend {b:.0} deg", m.file);
        let w = swerve(m.file, false);
        assert!(w < if aided(m).esp { 10.0 } else { 35.0 }, "{}: the swerve {w:.0} deg", m.file);
        let l = lift(m.file, false);
        assert!(l < if aided(m).esp { 9.0 } else { 25.0 }, "{}: off the throttle {l:.0} deg", m.file);
    }
}

/// The keys: hard over at speed, with the brakes and with the throttle to the floor.
#[test]
fn the_keys_held_do_not_throw_it_round() {
    for m in files() {
        for (gas, brake) in [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0)] {
            let mut r = Rig::new(m.file, false);
            r.reach(110.0f32.min(m.top_kmh * 0.85));
            r.car.works.as_mut().unwrap().pedals = false;
            r.worst = 0.0;
            let mut axes = omsi_sim::KeyboardAxes::default();
            for k in 0..240 {
                (axes.right_key, axes.left_key) = (k < 60, (60..150).contains(&k));
                let w = r.car.works.as_mut().unwrap();
                w.keys(&mut axes, true, r.rb.forward_speed(), 1.0 / 60.0);
                let steer = w.steering(&r.rb, axes.steering, true);
                r.frame(gas, brake, steer, 1.0 / 60.0);
            }
            assert!(r.worst < if aided(m).esp { 12.0 } else { 40.0 }, "{}: gas {gas} brake {brake}: {:.0} deg", m.file, r.worst);
        }
    }
}

#[test]
fn the_picture_rate_changes_nothing() {
    for file in ["hatch_a.ovh", "deportivo_b.ovh"] {
        let run = |fps: f32| {
            let mut r = Rig::new(file, false);
            for (gas, brake, deg, secs) in [(1.0, 0.0, 0.0, 6.0), (0.3, 0.0, 3.0, 2.0), (0.0, 0.6, -2.0, 1.0)] {
                let l = r.lock(deg);
                for _ in 0..(secs * fps).round() as usize {
                    r.frame(gas, brake, l, 1.0 / fps);
                }
            }
            (r.rb.origin(), r.v())
        };
        let (a, b) = (run(30.0), run(144.0));
        let apart = (a.0 - b.0).length();
        assert!(apart < 1.5 && (a.1 - b.1).abs() < 0.4, "{file}: {apart:.2} m, {} and {} m/s", a.1, b.1);
    }
}

#[test]
fn it_stands_on_a_hill_and_still_on_the_flat() {
    let mut r = Rig::new("sedan_a.ovh", false);
    r.go(0.0, 0.0, 0.0, 1.0);
    let at = r.rb.origin();
    let mut shook = 0.0f32;
    for _ in 0..300 {
        r.frame(0.0, 0.0, 0.0, 1.0 / 60.0);
        shook = shook.max(r.rb.velocity.length()).max(r.rb.omega.length());
    }
    assert!((r.rb.origin() - at).length() < 0.003 && shook < 0.01, "{:?} {shook}", r.rb.origin() - at);
    // 12 %, sideways and lengthways, its brakes on
    r.ground = |x, y| 0.12 * y + 0.05 * x;
    r.rb.place(DVec3::ZERO, 0.0);
    r.go(0.0, 0.0, 0.0, 3.0);
    let at = r.rb.origin();
    r.go(0.0, 0.0, 0.0, 10.0);
    assert!((r.rb.origin() - at).length() < 0.03, "{:?}", r.rb.origin() - at);
}

#[test]
fn a_kerb_is_climbed_slowly_and_a_bump_does_not_throw_it() {
    let mut r = Rig::new("suv_a.ovh", false);
    r.ground = |_, y| if y > 8.0 { 0.12 } else { 0.0 };
    for _ in 0..600 {
        let gas = r.cruise(12.0) * 0.8;
        r.frame(gas, 0.0, 0.0, 1.0 / 60.0);
    }
    assert!(r.rb.origin().y > 11.0 && r.rb.origin().z > 0.0, "{:?}", r.rb.origin());
    // a street's hump 8 cm high at 50 km/h
    let mut r = Rig::new("hatch_b.ovh", false);
    r.ground = |_, y| if (150.0..153.0).contains(&y) { 0.08 * ((y - 150.0) / 3.0 * std::f64::consts::PI).sin() } else { 0.0 };
    let (mut high, mut tilt) = (0.0f64, 0.0f32);
    let z0 = r.rb.origin().z;
    while r.rb.origin().y < 190.0 && r.t < 60.0 {
        r.frame(r.cruise(50.0), 0.0, 0.0, 1.0 / 60.0);
        high = high.max(r.rb.origin().z - z0);
        tilt = tilt.max(r.rb.heading_pitch_bank().1.abs());
    }
    assert!(high < 0.2 && tilt < 6.0, "{high} m, {tilt} deg");
}

fn stops_on(surface: u8, wet: f32) -> f32 {
    let mut r = Rig::new("hatch_b.ovh", false);
    r.reach(80.0);
    r.rb.friction = if wet > 0.0 { 0.6 } else { 0.85 };
    r.rb.wetness = wet;
    r.rb.wheels.iter_mut().for_each(|w| w.surface = surface);
    let from = r.rb.position.y;
    while r.v() > 0.3 && r.t < 120.0 {
        r.frame(0.0, 1.0, 0.0, 1.0 / 60.0);
    }
    (r.rb.position.y - from) as f32
}

#[test]
fn the_ground_and_the_rain_are_felt() {
    let (dry, wet, cobbles, grass, snow) = (stops_on(0, 0.0), stops_on(0, 1.0), stops_on(2, 0.0), stops_on(4, 0.0), stops_on(6, 0.0));
    assert!((22.0..30.0).contains(&dry), "{dry}");
    assert!((1.25..2.1).contains(&(wet / dry)), "wet {wet} dry {dry}");
    assert!(cobbles > dry * 1.12 && grass > cobbles * 1.2 && snow > grass * 1.15, "{dry} {cobbles} {grass} {snow}");
}

#[test]
fn brakes_fade_when_they_are_cooked_and_come_back() {
    let mut r = Rig::new("clasico_c.ovh", false);
    let mut ways = Vec::new();
    for _ in 0..12 {
        r.reach(130.0);
        let from = r.rb.position;
        while r.v() > 8.0 {
            r.frame(0.0, 0.42, 0.0, 1.0 / 60.0);
        }
        ways.push((r.rb.position - from).length());
    }
    let hot = r.rb.car.as_ref().unwrap().wheels[0].disc_c;
    assert!(hot > 380.0 && hot < 800.0, "{hot} degrees");
    assert!(ways[11] > ways[0] * 1.08, "{ways:?}");
    for _ in 0..(420 * 20) {
        r.frame(r.cruise(60.0), 0.0, 0.0, 0.05);
    }
    let cool = r.rb.car.as_ref().unwrap().wheels[0].disc_c;
    assert!(cool < 160.0, "{cool}");
    assert_eq!(omsi_sim::rigid::car::fade(200.0), 1.0);
}

#[test]
fn it_goes_backwards_with_the_brake_pressed_anew_and_not_at_a_red_light() {
    let mut r = Rig::new("sedan_d.ovh", false);
    r.reach(40.0);
    r.go(0.0, 1.0, 0.0, 6.0);
    assert!(r.v().abs() < 0.05 && !r.car.reversing(), "{}", r.v());
    r.go(0.0, 0.0, 0.0, 0.3);
    r.go(0.0, 1.0, 0.0, 4.0);
    assert!(r.car.reversing() && (-8.6..-1.5).contains(&r.v()), "{}", r.v());
    r.go(1.0, 0.0, 0.0, 6.0);
    assert!(!r.car.reversing() && r.v() > 3.0, "{}", r.v());
}

#[test]
fn a_box_by_hand_and_its_clutch() {
    let mut r = Rig::new("hatch_b.ovh", false);
    r.car.works.as_mut().unwrap().pedals = false;
    let gear = |r: &Rig| r.rb.car.as_ref().unwrap().gear;
    let key = |r: &mut Rig, a: &str, back: bool| {
        assert!(r.car.works.as_mut().unwrap().lever_key(a, true, back));
        r.car.works.as_mut().unwrap().lever_key(a, false, back);
    };
    // an H lever: it stays in its gate, whatever the revs, and takes no gear that would burst the engine
    assert!(r.car.works.as_mut().unwrap().lever_key("kw_s_1", true, true));
    r.go(1.0, 0.0, 0.0, 6.0);
    let rpm = r.rb.car.as_ref().unwrap().revs();
    assert!(gear(&r) == 1 && rpm > 5900.0 && rpm < 6700.0, "{} {rpm}", gear(&r));
    r.car.works.as_mut().unwrap().lever_key("kw_s_1", false, true);
    r.go(0.0, 0.0, 0.0, 0.5);
    assert_eq!(gear(&r), 0);
    // paddles
    key(&mut r, "kw_s_2", false);
    r.go(0.5, 0.0, 0.0, 1.0);
    key(&mut r, "gear_up", false);
    r.go(1.0, 0.0, 0.0, 1.0);
    assert_eq!(gear(&r), 3);
    r.reach(120.0);
    key(&mut r, "kw_s_1", false);
    r.go(0.0, 0.0, 0.0, 0.4);
    assert_eq!(gear(&r), 3, "first at 120 km/h");
    // with the clutch: down it drops nothing on the wheels, up at a stand without the throttle it stalls
    let mut r = Rig::new("hatch_b.ovh", false);
    r.car.works.as_mut().unwrap().pedals = true;
    r.clutch = 1.0;
    r.car.works.as_mut().unwrap().lever_key("kw_s_1", true, true);
    r.go(0.6, 0.0, 0.0, 1.0);
    assert!(gear(&r) == 1 && r.v().abs() < 0.1 && r.rb.car.as_ref().unwrap().revs() > 3000.0, "{} {}", gear(&r), r.v());
    r.go(0.0, 0.0, 0.0, 2.0);
    r.clutch = 0.0;
    r.go(0.0, 0.3, 0.0, 1.5);
    assert!(!r.car.engine, "it stalls");
    r.clutch = 1.0;
    r.car.engine = true;
    r.go(0.35, 0.0, 0.0, 0.5);
    for k in 0..90 {
        r.clutch = 1.0 - k as f32 / 90.0;
        r.frame(0.35, 0.0, 0.0, 1.0 / 60.0);
    }
    r.go(0.35, 0.0, 0.0, 1.0);
    assert!(r.car.engine && r.v() > 3.0, "{}", r.v());
}

#[test]
fn each_is_another_car() {
    // the engine, the driven wheels, the weight: no two alike in how they pull and hold
    let all: Vec<(f32, f32)> = ["hatch_a.ovh", "clasico_c.ovh", "deportivo_b.ovh", "furgo_b.ovh"].iter().map(|f| (accelerate(f, false), bend(f, false).0)).collect();
    for i in 0..all.len() {
        for j in i + 1..all.len() {
            assert!((all[i].0 - all[j].0).abs() > 0.8 || (all[i].1 - all[j].1).abs() > 0.05, "{all:?}");
        }
    }
}

#[test]
fn the_rim_comes_back_to_the_middle_and_is_quiet_standing() {
    for file in ["hatch_b.ovh", "clasico_d.ovh", "deportivo_a.ovh"] {
        let mut r = Rig::new(file, false);
        let rim = |r: &Rig| r.car.works.as_ref().unwrap().rim(&r.rb).unwrap();
        for _ in 0..60 {
            r.frame(0.0, 0.0, 0.3, 1.0 / 60.0);
            assert_eq!(rim(&r), 0.0);
        }
        r.reach(80.0);
        // straight on: next to nothing, and no rattle
        let (mut most, mut step, mut was) = (0.0f32, 0.0f32, rim(&r));
        for _ in 0..180 {
            r.frame(r.cruise(80.0), 0.0, 0.0, 1.0 / 60.0);
            let x = rim(&r);
            (most, step, was) = (most.max(x.abs()), step.max((x - was).abs()), x);
        }
        assert!(most < 0.06 && step < 0.05, "{file}: {most} {step}");
        // a bend to the right pulls back to the left, more the tighter it is; sliding it gets lighter
        let mut at = Vec::new();
        for deg in [1.0, 2.0, 3.5, 16.0] {
            for _ in 0..90 {
                r.frame(r.cruise(80.0), 0.0, r.lock(deg), 1.0 / 60.0);
            }
            at.push(rim(&r));
        }
        assert!(at[0] < -0.04 && at[1] < at[0] && at[2] < -0.2 && at.iter().all(|x| *x > -0.86), "{file}: {at:?}");
        assert!(at[3].abs() < at[2].abs(), "{file}: {at:?}");
    }
}

/// The body of a car as its sheet has it, changed by `f`.
fn changed(file: &'static str, f: impl Fn(&mut CarSpec)) -> Rig {
    let mut r = Rig::new(file, false);
    let w = r.car.works.as_mut().unwrap();
    f(&mut w.spec);
    w.build(&mut r.rb);
    r
}

/// The pull (g) round a bend with the wheel at `deg` for 4 s at `kmh`, and the yaw it ends with.
fn round(r: &mut Rig, kmh: f32, deg: f32, gas: Option<f32>) -> f32 {
    r.reach(kmh);
    let l = r.lock(deg);
    let (mut sum, mut n) = (0.0, 0);
    for k in 0..180 {
        let g = gas.unwrap_or_else(|| r.cruise(kmh));
        r.frame(g, 0.0, l, 1.0 / 60.0);
        if k > 90 {
            sum += r.v() * -r.rb.omega.z / 9.81;
            n += 1;
        }
    }
    sum / n as f32
}

#[test]
fn camber_helps_in_the_bend_and_costs_braking() {
    let bend = |c: f32| [4.0, 5.0, 6.0, 7.0].map(|deg| round(&mut changed("deportivo_b.ovh", |s| s.camber = [c, c]), 90.0, deg, None)).into_iter().fold(0.0, f32::max);
    let brake = |c: f32| {
        let mut r = changed("deportivo_b.ovh", |s| s.camber = [c, c]);
        r.reach(100.0);
        let from = r.rb.position.y;
        r.go(0.0, 1.0, 0.0, 6.0);
        (r.rb.position.y - from) as f32
    };
    let (none, some) = (bend(1.0), bend(-2.5));
    assert!(some > none * 1.004, "{none} {some} g");
    let (none, much) = (brake(0.0), brake(-5.0));
    assert!(much > none * 1.015, "{none} {much} m");
}

#[test]
fn tyres_warm_up_from_outside_in_and_their_pressure_follows() {
    let mut r = Rig::new("deportivo_b.ovh", false);
    r.reach(80.0);
    let first = r.rb.car.as_ref().unwrap().wheels[0].clone();
    // left bends hard on the grip: the front tyres
    let l = r.lock(-7.0);
    for _ in 0..(60 * 25) {
        r.frame(r.cruise(80.0), 0.0, l, 1.0 / 60.0);
    }
    let c = r.rb.car.as_ref().unwrap();
    let outer = c.wheels.iter().zip(&r.rb.wheels).find(|(_, w)| w.attach.x > 0.0 && w.attach.y > 1.0).unwrap().0;
    assert!(outer.tread_c > first.tread_c + 15.0 && outer.tread_c < 180.0, "{} {}", first.tread_c, outer.tread_c);
    assert!(outer.tread_c > outer.core_c && outer.core_c > first.core_c + 2.0 && outer.bar > first.bar, "{outer:?}");
    // the outer edge works harder on a tyre that leans out
    assert!((outer.strips[2] - outer.strips[0]) * outer.lean > 0.0, "{outer:?}");
    // and it cools quicker outside
    let (t, k) = (outer.tread_c, outer.core_c);
    r.go(0.1, 0.0, 0.0, 20.0);
    let c = r.rb.car.as_ref().unwrap();
    let now = c.wheels.iter().zip(&r.rb.wheels).find(|(_, w)| w.attach.x > 0.0 && w.attach.y > 1.0).unwrap().0;
    assert!(t - now.tread_c > (k - now.core_c).max(0.0) + 3.0, "{t} {} {k} {}", now.tread_c, now.core_c);
}

#[test]
fn locked_wheels_wear_flat_and_are_felt_and_new_ones_are_round() {
    let mut r = Rig::new("clasico_c.ovh", false);
    let shake = |r: &mut Rig| {
        r.reach(80.0);
        let (mut most, mut least) = (0.0f32, f32::MAX);
        for _ in 0..240 {
            r.frame(r.cruise(80.0), 0.0, 0.0, 1.0 / 240.0);
            let l = r.rb.wheels.iter().filter(|w| w.attach.y > 0.5).map(|w| w.load).sum::<f32>();
            (most, least) = (most.max(l), least.min(l));
        }
        most - least
    };
    let round = shake(&mut r);
    for _ in 0..3 {
        r.reach(110.0);
        r.go(0.0, 1.0, 0.0, 6.0);
    }
    let flat = r.rb.car.as_ref().unwrap().wheels.iter().map(|w| w.flat).fold(0.0, f32::max);
    assert!((0.3..=4.0).contains(&flat), "{flat} mm");
    let felt = shake(&mut r);
    assert!(felt > round * 1.5, "{round} {felt} N");
    r.rb.car.as_mut().unwrap().new_tyres();
    assert!(r.rb.car.as_ref().unwrap().wheels.iter().all(|w| w.flat == 0.0 && w.wear == 0.0));
    // with ABS none
    let mut r = Rig::new("hatch_b.ovh", false);
    r.reach(110.0);
    r.go(0.0, 1.0, 0.0, 6.0);
    assert!(r.rb.car.as_ref().unwrap().wheels.iter().all(|w| w.flat < 0.1));
}

#[test]
fn a_day_of_driving_wears_little_and_a_worn_tyre_is_bad_in_the_wet() {
    let mut r = Rig::new("hatch_b.ovh", false);
    round(&mut r, 60.0, 2.0, None);
    r.go(0.4, 0.0, 0.0, 30.0);
    assert!(r.rb.car.as_ref().unwrap().wheels.iter().all(|w| w.wear < 0.002), "{:?}", r.rb.car.as_ref().unwrap().wheels[0]);
    let stop = |wear: f32, wet: f32| {
        let mut r = Rig::new("hatch_b.ovh", false);
        r.reach(80.0);
        r.rb.car.as_mut().unwrap().wheels.iter_mut().for_each(|w| w.wear = wear);
        (r.rb.wetness, r.rb.friction) = (wet, if wet > 0.0 { 0.6 } else { 0.85 });
        let from = r.rb.position.y;
        r.go(0.0, 1.0, 0.0, 9.0);
        (r.rb.position.y - from) as f32
    };
    let (dry, wet) = (stop(0.95, 0.0) / stop(0.0, 0.0), stop(0.95, 1.0) / stop(0.0, 1.0));
    assert!((1.0..1.12).contains(&dry) && wet > 1.18, "{dry} {wet}");
}

#[test]
fn a_turbo_takes_its_time() {
    let pull = |turbo: f32| {
        let mut r = changed("deportivo_b.ovh", |s| s.turbo = turbo);
        r.car.works.as_mut().unwrap().pedals = false;
        r.car.works.as_mut().unwrap().lever_key("kw_s_3", true, false);
        r.reach(60.0);
        r.go(0.0, 0.0, 0.0, 1.0);
        let v = r.v();
        r.go(1.0, 0.0, 0.0, 0.5);
        let early = r.v() - v;
        r.go(1.0, 0.0, 0.0, 2.5);
        let v = r.v();
        r.go(1.0, 0.0, 0.0, 0.5);
        (early, r.v() - v)
    };
    let (with, without) = (pull(0.45), pull(0.0));
    assert!(with.0 < without.0 * 0.85 && (with.1 / without.1 - 1.0).abs() < 0.12, "{with:?} {without:?}");
}

#[test]
fn a_limited_slip_puts_more_down_out_of_a_bend() {
    let out = |lsd: f32| {
        let mut r = changed("deportivo_a.ovh", |s| (s.lsd, s.lsd_coast, s.preload) = (lsd, lsd * 0.5, 60.0 * lsd));
        round(&mut r, 35.0, 9.0, None);
        let l = r.lock(9.0);
        let mut apart = 0.0f32;
        for _ in 0..40 {
            r.frame(1.0, 0.0, l, 1.0 / 60.0);
            let w: Vec<f32> = r.rb.wheels.iter().filter(|w| w.driven).map(|w| w.spin * w.radius).collect();
            apart = apart.max((w[0] - w[1]).abs());
        }
        apart
    };
    let (open, tied) = (out(0.0), out(0.6));
    assert!(tied < open * 0.8, "{open} {tied} m/s");
}

#[test]
fn behind_a_lorry_there_is_less_air() {
    let mut r = Rig::new("hatch_b.ovh", false);
    r.reach(100.0);
    let at = |gap: f64, off: f64, wide: f64, high: f64, v: f64| omsi_sim::collision::Obb {
        center: r.rb.position.truncate() + glam::DVec2::new(off, 2.0 + gap + 4.0),
        half: glam::DVec2::new(wide * 0.5, 4.0),
        heading: 0.0,
        z0: 0.0,
        z1: high,
        velocity: glam::DVec2::new(0.0, v),
        mass: 9000.0,
        pole: None,
        id: -5,
    };
    let d = |o| crate::car_driver::draft(&r.rb, 2.0, &[o]);
    let (near, far, car, beside, coming, stands) = (d(at(6.0, 0.0, 2.5, 3.6, 27.0)), d(at(40.0, 0.0, 2.5, 3.6, 27.0)), d(at(6.0, 0.0, 1.8, 1.4, 27.0)), d(at(6.0, 3.5, 2.5, 3.6, 27.0)), d(at(6.0, 0.0, 2.5, 3.6, -27.0)), d(at(6.0, 0.0, 2.5, 3.6, 0.0)));
    assert!(near > 0.3 && far < near * 0.4 && car < near * 0.7 && car > 0.1 && beside == 0.0 && coming == 0.0 && stands == 0.0, "{near} {far} {car} {beside}");
    // and it coasts further
    let coast = |draft: f32| {
        let mut r = Rig::new("hatch_b.ovh", false);
        r.reach(120.0);
        for _ in 0..300 {
            r.rb.car.as_mut().unwrap().draft = draft;
            r.frame(0.0, 0.0, 0.0, 1.0 / 60.0);
        }
        r.v()
    };
    assert!(coast(0.4) > coast(0.0) + 0.4);
}

#[test]
fn a_crash_bends_it_and_the_repair_mends_it() {
    let mut r = Rig::new("hatch_b.ovh", false);
    let at: Vec<glam::Vec3> = r.rb.wheels.iter().map(|w| w.attach).collect();
    let nose = glam::Vec3::new(0.75, at.iter().map(|w| w.y).fold(f32::MIN, f32::max) + 0.7, 0.5);
    let hit = |r: &mut Rig, kj: f32| r.rb.car.as_mut().unwrap().hurt(nose, kj * 1000.0, &at);
    hit(&mut r, 4.0);
    assert!(r.rb.car.as_ref().unwrap().toe == [0.0; 4] && r.rb.car.as_ref().unwrap().health == 1.0, "a parking knock");
    hit(&mut r, 90.0);
    let strays = |r: &mut Rig| {
        r.reach(60.0);
        let (x, h) = (r.rb.position.x, r.rb.heading_pitch_bank().0);
        for _ in 0..240 {
            r.frame(r.cruise(60.0), 0.0, 0.0, 1.0 / 60.0);
        }
        ((r.rb.position.x - x) as f32, (r.rb.heading_pitch_bank().0 - h) as f32)
    };
    let bent = strays(&mut r);
    assert!(bent.1.abs() > 1.5, "{bent:?}");
    assert!((0.35..1.0).contains(&r.rb.car.as_ref().unwrap().health));
    for _ in 0..20 {
        hit(&mut r, 300.0);
    }
    let c = r.rb.car.as_ref().unwrap();
    assert!(c.health >= 0.35 && c.toe.iter().all(|t| t.abs() <= 0.0701), "it still drives");
    r.rb.car.as_mut().unwrap().mend();
    let mut r = Rig::new("hatch_b.ovh", false);
    r.rb.car.as_mut().unwrap().mend();
    let straight = strays(&mut r);
    assert!(straight.1.abs() < 0.3, "{straight:?}");
}

#[test]
fn the_shafts_give_when_the_throttle_is_stamped_on_and_settle() {
    let mut r = Rig::new("hatch_b.ovh", false);
    r.car.works.as_mut().unwrap().pedals = false;
    r.car.works.as_mut().unwrap().lever_key("kw_s_2", true, false);
    r.reach(35.0);
    r.go(0.0, 0.0, 0.0, 1.5);
    let mut pull = Vec::new();
    for _ in 0..240 {
        let v = r.v();
        // (two whole steps of the physics: at 120 pictures a second it is two of them or three)
        r.frame(1.0, 0.0, 0.0, 0.008);
        pull.push((r.v() - v) * 125.0);
    }
    let end = pull[90..130].iter().sum::<f32>() / 40.0;
    let marks: Vec<f32> = pull.iter().step_by(6).map(|a| (a * 10.0).round() / 10.0).collect();
    let most = pull[..60].iter().copied().fold(0.0, f32::max);
    assert!(end > 1.0 && (1.03..1.8).contains(&(most / end)), "peak {most} settles {end}: {marks:?}");
    let left = pull[90..130].iter().map(|a| (a - end).abs()).fold(0.0, f32::max);
    assert!(left < 0.15 * end, "still ringing by {left} of {end}: {marks:?}");
}

/// `kmh` straight on, then a second with this deep water (m) under the left and the right wheels.
fn through_water(kmh: f32, left: f32, right: f32, brake: f32) -> Rig {
    let mut r = Rig::new("hatch_b.ovh", false);
    r.reach(kmh);
    r.worst = 0.0;
    for w in &mut r.rb.wheels {
        w.water = if w.attach.x > 0.0 { right } else { left };
    }
    r.go(0.0, brake, 0.0, 1.0);
    r
}

#[test]
fn a_puddle_holds_a_car_back_and_pulls_to_its_side() {
    let (dry, both, right) = (through_water(70.0, 0.0, 0.0, 0.0), through_water(70.0, 0.1, 0.1, 0.0), through_water(70.0, 0.0, 0.1, 0.0));
    assert!(both.v() < dry.v() - 0.5, "{} {}", both.v(), dry.v());
    assert!(right.v() < dry.v() - 0.2 && right.v() > both.v(), "{} {} {}", right.v(), dry.v(), both.v());
    let turn = |r: &Rig| (r.rb.heading_pitch_bank().0 + 180.0).rem_euclid(360.0) - 180.0;
    assert!(turn(&both).abs() < 0.3 && turn(&right) > turn(&both) + 0.1, "{} {}", turn(&right), turn(&both));
    // and it is over with the puddle
    let mut r = right;
    r.rb.wheels.iter_mut().for_each(|w| w.water = 0.0);
    r.go(0.0, 0.0, 0.0, 1.0);
    assert!(r.rb.wheels.iter().all(|w| w.water_now == 0.0 && w.mu_scale > 0.9));
    assert!(r.worst < 20.0, "{}", r.worst);
}

#[test]
fn a_car_floats_up_at_speed_and_stays_afloat_sideways() {
    // brakes and steering do next to nothing in deep water at 110, at 40 they hold
    let slows = |kmh: f32, deep: f32| kmh / 3.6 - through_water(kmh, deep, deep, 1.0).v();
    assert!(slows(110.0, 0.02) < 0.55 * slows(110.0, 0.0), "{} {}", slows(110.0, 0.02), slows(110.0, 0.0));
    assert!(slows(40.0, 0.02) > 0.8 * slows(40.0, 0.0), "{} {}", slows(40.0, 0.02), slows(40.0, 0.0));
    // going the same way over the ground with its side first: no more grip than nose first
    let grip = |turned: f64| {
        let mut r = through_water(110.0, 0.02, 0.02, 0.0);
        let v = r.rb.velocity;
        r.rb.place(r.rb.origin(), turned);
        r.rb.velocity = v;
        r.frame(0.0, 0.0, 0.0, 0.008);
        r.rb.wheels[0].mu_scale
    };
    assert!((grip(90.0) - grip(0.0)).abs() < 0.03, "{} {}", grip(90.0), grip(0.0));
}

/// How long a second of driving takes to work out (ms).
#[test]
#[ignore = "a measurement"]
fn costo() {
    let mut r = Rig::new("hatch_b.ovh", false);
    let t = std::time::Instant::now();
    r.go(0.7, 0.0, 0.05, 20.0);
    println!("{:.3} ms por cuadro de 60", t.elapsed().as_secs_f64() * 1000.0 / 1200.0);
}

#[test]
#[ignore = "prints the figures"]
fn tabla() {
    println!("{}", table(std::env::var_os("ANTES").is_some()));
}

#[test]
#[ignore = "swerves only"]
fn volantazos() {
    let v: Vec<f32> = files().filter(|m| !aided(m).esp).map(|m| swerve(m.file, false)).collect();
    println!("V mean {:.1} worst {:.0} | {}", v.iter().sum::<f32>() / v.len() as f32, v.iter().fold(0.0f32, |a, b| a.max(*b)), v.iter().map(|x| format!("{x:.0}")).collect::<Vec<_>>().join(" "));
}

#[test]
#[ignore = "prints one car's run"]
fn traza() {
    for file in std::env::var("COCHES").unwrap_or("hatch_a.ovh sedan_d.ovh".into()).split(' ') {
        let mut r = Rig::new(file, false);
        println!("{file}: {:?}", r.rb.wheels.iter().map(|w| (w.compression, w.load)).collect::<Vec<_>>());
        for k in 0..100 {
            let c = r.rb.car.as_ref().unwrap();
            println!("{:5.1} s v {:5.1} gear {} rpm {:5.0} along {:?} disc {:3.0} tread {:3.0} {:?}", k as f32 * 0.25, r.v() * 3.6, c.gear, c.revs(), c.wheels.iter().map(|w| (w.along * 100.0).round()).collect::<Vec<_>>(), c.wheels[0].disc_c, c.wheels[0].tread_c, c.lamps);
            r.go(if k < 70 { 1.0 } else { 0.0 }, if k < 70 { 0.0 } else { 1.0 }, 0.0, 0.25);
        }
    }
}
