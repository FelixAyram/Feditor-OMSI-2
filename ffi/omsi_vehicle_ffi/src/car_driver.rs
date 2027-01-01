//! What the driver of a car does with it: the pedals and the lever as the player's keys, pad or wheel give them, turned
//! into what `omsi_sim::rigid::car` wants; the settings of the box and the aids; and the figures for the screen.

use omsi_sim::rigid::RigidBody;
use omsi_sim::rigid::car::{CarSpec, Gearbox, Shifting};

/// As the player has it set (`oo_car_setup`), for every car.
#[repr(C)]
#[derive(Clone, Copy, PartialEq)]
pub struct OoCarSetup {
    /// 0 changes by itself, 1 the player changes (the clutch comes with it), 2 and works the clutch.
    pub shifting: i32,
    /// 0 as the car has it, else 3 .. 9.
    pub gears: i32,
    /// The final drive: 1 as the car has it, more = longer gears.
    pub long: f32,
    /// ABS, traction and stability control where the car has them.
    pub aids: i32,
    /// The keys' and the pad's steering stops where the front tyres still hold.
    pub easy_steer: i32,
}

impl Default for OoCarSetup {
    fn default() -> Self {
        OoCarSetup { shifting: 0, gears: 0, long: 1.0, aids: 1, easy_steer: 1 }
    }
}

static SETUP: parking_lot::Mutex<Option<OoCarSetup>> = parking_lot::Mutex::new(None);

pub fn setup() -> OoCarSetup {
    SETUP.lock().unwrap_or_default()
}

/// The state of the car's works for the screen.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct OoCarWorks {
    /// -1 reverse, 0 neutral, 1 ..; how many there are; 0 by itself, 1 by hand, 2 with the clutch.
    pub gear: i32,
    pub gears: i32,
    pub shifting: i32,
    /// Bits: 1 ABS, 2 traction control, 4 stability control: what it has, and what is at work now.
    pub has: i32,
    pub at_work: i32,
    pub stalled: i32,
    pub rpm: f32,
    pub rpm_limit: f32,
    /// The hottest disc and tread (degrees), how much of the brakes is left (0 .. 1).
    pub disc_c: f32,
    pub tread_c: f32,
    pub brakes: f32,
    /// How far past its grip the worst tyre is (1: at its peak), sideways pull (g).
    pub slip: f32,
    pub side_g: f32,
    /// The tread's best temperature; the turbo's pressure (0 .. 1).
    pub best_c: f32,
    pub boost: f32,
    /// Front left, front right, rear left, rear right: tread and carcass (degrees), pressure (bar), tread gone (0 .. 1),
    /// depth of the flat spot (mm).
    pub tyre_c: [f32; 4],
    pub core_c: [f32; 4],
    pub bar: [f32; 4],
    pub wear: [f32; 4],
    pub flat_mm: [f32; 4],
    /// The worst bent wheel (deg), the engine's strength left (0 .. 1), the air missing behind another vehicle (0 .. 1).
    pub bent_deg: f32,
    pub health: f32,
    pub draft: f32,
}

/// What a car has, for a card about it.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct OoCarTech {
    /// 0 front, 1 rear, 2 all four; 0 manual, 1 automatic, 2 two clutches.
    pub drive: i32,
    pub gearbox: i32,
    pub gears: i32,
    pub has: i32,
    pub torque: f32,
    pub rpm_limit: f32,
}

fn has(s: &CarSpec) -> i32 {
    s.abs as i32 | (s.traction as i32) << 1 | (s.esp as i32) << 2
}

pub fn tech(s: &CarSpec) -> OoCarTech {
    OoCarTech {
        drive: if s.drive_front > 0.99 { 0 } else if s.drive_front < 0.01 { 1 } else { 2 },
        gearbox: match s.gearbox {
            Gearbox::Manual => 0,
            Gearbox::Converter => 1,
            Gearbox::Dual => 2,
        },
        gears: s.gears.len() as i32,
        has: has(s),
        torque: s.torque,
        rpm_limit: s.limit,
    }
}

pub struct Driver {
    pub spec: CarSpec,
    as_set: Option<OoCarSetup>,
    /// The gear lever worked by hand since: it wins over "by itself".
    hand: Option<Shifting>,
    /// Drive (1), neutral (0) or reverse (-1) of a box that changes by itself.
    lever: i32,
    /// Reverse taken by the brake held (its pedals change places), and for how long it has been held since pressed anew.
    swapped: bool,
    held: f32,
    fresh: bool,
    /// The gear asked for by hand.
    asked: Option<i32>,
    /// ... or one up or down.
    step: i32,
    handbrake: bool,
    /// Pedals of a wheel: the brake at a red light is a brake for longer.
    pub pedals: bool,
    /// Where the keys have the steering.
    wheel: f32,
}

impl Driver {
    pub fn new(spec: CarSpec) -> Driver {
        Driver { spec, as_set: None, hand: None, lever: 1, swapped: false, held: 0.0, fresh: true, asked: None, step: 0, handbrake: false, pedals: false, wheel: 0.0 }
    }

    pub fn shifting(&self) -> Shifting {
        match (self.hand, setup().shifting) {
            (Some(h), 0) => h,
            (_, 1) => Shifting::Manual,
            (_, 2) => Shifting::Clutch,
            _ => Shifting::Auto,
        }
    }

    /// The body as the settings and the car's sheet have it.
    pub fn build(&mut self, rb: &mut RigidBody) -> bool {
        let s = setup();
        self.as_set = Some(s);
        rb.set_car(self.spec.clone().with_gears(s.gears.max(0) as usize, s.long))
    }

    pub fn reversing(&self, rb: &RigidBody) -> bool {
        rb.car.as_ref().is_some_and(|c| c.gear < 0)
    }

    pub fn is_lever(&self, action: &str) -> bool {
        ["gear_up", "gear_down"].contains(&action) || action.starts_with("kw_s_")
    }

    /// The gear lever: `gear` -1 .. 9 for a gate; true when it was a gear's name.
    pub fn lever_key(&mut self, action: &str, pressed: bool, springs_back: bool) -> bool {
        let a = action.to_ascii_lowercase();
        let up = ["gear_up", "kw_s_plus", "upshift", "gearup", "shift_up", "gang_hoch", "schalten_hoch", "manual_up"].contains(&a.as_str());
        let down = ["gear_down", "kw_s_minus", "downshift", "geardown", "shift_down", "gang_runter", "schalten_runter", "manual_down"].contains(&a.as_str());
        if up || down {
            if pressed {
                self.step_lever(up);
            }
            return true;
        }
        if let Some(gate) = a.strip_prefix("kw_s_") {
            let gate = gate.strip_suffix("_fest").unwrap_or(gate);
            let g = match gate {
                "r" => -1,
                "n" => 0,
                n => match n.parse::<i32>() {
                    Ok(n) => n,
                    Err(_) => return false,
                },
            };
            if self.shifting() == Shifting::Auto {
                // (an H lever is there and used: the box is worked by hand from now on)
                self.hand = Some(if self.pedals { Shifting::Clutch } else { Shifting::Manual });
            }
            if pressed {
                self.asked = Some(g);
            } else if springs_back {
                self.asked = Some(0);
            }
            return true;
        }
        for (names, g) in [(["automatic_d", "getriebe_d", "gang_d"], 1), (["automatic_n", "getriebe_n", "gang_n"], 0), (["automatic_r", "getriebe_r", "gang_r"], -1)] {
            if names.iter().any(|n| a == *n) {
                if pressed {
                    self.hand = None;
                    (self.lever, self.swapped) = (g, false);
                    if self.shifting() != Shifting::Auto {
                        self.asked = Some(g);
                    }
                }
                return true;
            }
        }
        if ["parking_brake", "bremse_feststell", "feststell", "handbrake", "handbremse", "fixbrake"].iter().any(|n| a.contains(n)) {
            if pressed {
                self.handbrake = if a.contains("release") { false } else if a.contains("_set") || a.contains("engage") { true } else { !self.handbrake };
            }
            return true;
        }
        false
    }

    fn step_lever(&mut self, up: bool) {
        self.asked = None;
        if self.shifting() == Shifting::Auto {
            self.lever = (self.lever + if up { 1 } else { -1 }).clamp(-1, 1);
            self.swapped = false;
        } else {
            self.step = if up { 1 } else { -1 };
        }
    }

    /// Before the body's step. `engine` goes off when it stalls. `v` forward (m/s).
    pub fn command(&mut self, rb: &mut RigidBody, engine: &mut bool, gas: f32, brake: f32, clutch: f32, dt: f32) {
        if self.as_set != Some(setup()) || rb.car.is_none() {
            if !self.build(rb) {
                return;
            }
        }
        let v = rb.forward_speed();
        let shifting = self.shifting();
        let slides = (rb.velocity.dot(rb.orientation.mul_vec3(glam::Vec3::X)) / v.max(4.0)).atan().abs();
        let Some(car) = rb.car.as_mut() else { return };
        car.aids = setup().aids != 0;
        if car.stalled {
            *engine = false;
        }
        let (mut gas, mut brake) = (gas, brake);
        let was = car.input.shifting;
        car.input.shifting = shifting;
        if shifting == Shifting::Auto {
            // standing, the brake pressed anew and held goes backwards; the throttle forwards again
            if brake < 0.1 {
                self.fresh = v.abs() < 0.4;
                self.held = 0.0;
            } else if v.abs() > 0.8 {
                self.fresh = false;
            }
            if self.lever == 1 && !self.swapped && self.fresh && *engine && gas < 0.05 && brake > 0.3 && v.abs() < 0.4 {
                self.held += dt;
                if self.held > if self.pedals { 1.8 } else { 0.7 } {
                    self.swapped = true;
                }
            }
            if self.swapped && gas > 0.05 && v > -0.6 {
                (self.swapped, self.held, self.fresh) = (false, 0.0, false);
            }
            if self.swapped {
                (gas, brake) = (brake * 0.6 * ((8.0 + v) / 2.0).clamp(0.0, 1.0), gas);
            }
            car.input.gear = if self.swapped { -1 } else { self.lever };
        } else {
            self.swapped = false;
            if was == Shifting::Auto {
                self.lever = 1;
            }
            let step = std::mem::take(&mut self.step);
            if step != 0 {
                let now = if car.changing() { car.next_gear() } else { car.gear };
                car.shift_to((now + step).clamp(-1, car.gears()), v);
            }
            if let Some(g) = self.asked {
                // (kept asked for until the clutch is down or it is slow enough)
                if g > car.gears() || car.shift_to(g, v) {
                    self.asked = None;
                }
            }
        }
        if setup().easy_steer != 0 && !self.pedals {
            // (keys know only all or nothing: with the tail out the foot comes off)
            gas *= (1.0 - (slides - 0.09) / 0.17).clamp(0.0, 1.0);
        }
        car.input.throttle = if *engine { gas } else { 0.0 };
        car.input.brake = brake;
        car.input.clutch = clutch;
        car.input.engine = *engine;
        car.input.handbrake = self.handbrake as i32 as f32;
        car.input.hold = v.abs() < 0.5 && gas < 0.02 && (shifting != Shifting::Clutch || !*engine);
    }

    /// The keys' own steering: quick to the most the tyres take and quicker back (what a key means is a share of that).
    pub fn keys(&mut self, a: &mut omsi_sim::KeyboardAxes, on: bool, v: f32, dt: f32) {
        a.pedal_speed = 2.2;
        if !on || setup().easy_steer == 0 {
            self.wheel = a.steering;
            return;
        }
        let to = a.right_key as i32 as f32 - a.left_key as i32 as f32;
        let pace = if to == 0.0 { 4.0 } else { 2.3 / (1.0 + v.abs() / 45.0) };
        self.wheel += (to - self.wheel).clamp(-pace * dt, pace * dt);
        a.steering = self.wheel;
    }

    /// The keys and a pad have no feel of the tyres: their steering ends a little past the angle of the most grip.
    pub fn steering(&self, rb: &RigidBody, steer: f32, keys: bool) -> f32 {
        let (Some(car), true) = (rb.car.as_ref(), setup().easy_steer != 0 && !self.pedals) else { return steer };
        let v = rb.velocity.truncate().length();
        if v < 5.0 {
            return steer;
        }
        let base = (rb.wheels[0].attach.y - rb.wheels[2].attach.y).abs();
        let mu = rb.wheels.iter().map(|w| w.mu_scale).sum::<f32>() / 4.0 * car.spec.grip[0];
        // the bend the grip allows, the slip angle of its peak, and into a slide as far as the slide goes
        let side = (rb.velocity.dot(rb.orientation.mul_vec3(glam::Vec3::X)) / v).clamp(-1.0, 1.0).asin();
        let most = base * mu * 9.81 / (v * v) + car.spec.peak_deg.to_radians() * 0.8;
        let all = (base * rb.inv_min_turn_radius).atan();
        let (lo, hi) = ((-most).max(-all), most.min(all));
        // (the whole way of the stick over what is left of it: fine at speed)
        // (a stick or the mouse, and whoever steers by himself, says an angle: only what is too much of it goes)
        let asked = ((base * rb.inv_min_turn_radius) * steer).atan();
        let angle = if !keys { asked.clamp(lo, hi) } else if steer >= 0.0 { hi * steer.min(1.0) } else { -lo * steer.max(-1.0) };
        // (the tail going out, the front wheels turn to where it is going, as a quick hand would)
        let out = side - side.clamp(-0.06, 0.06);
        let angle = (angle + out * 0.8).clamp(-all, all);
        angle.tan() / (base * rb.inv_min_turn_radius)
    }

    pub fn state(&self, rb: &RigidBody) -> Option<OoCarWorks> {
        let c = rb.car.as_ref()?;
        let lamps = c.lamps;
        // (the body has them by axle, whichever comes first)
        let mut at: [usize; 4] = [0, 1, 2, 3];
        at.sort_by(|&a, &b| {
            let (p, q) = (rb.wheels[a].attach, rb.wheels[b].attach);
            if (p.y - q.y).abs() > 0.5 { q.y.total_cmp(&p.y) } else { p.x.total_cmp(&q.x) }
        });
        let each = |f: fn(&omsi_sim::rigid::car::CarWheel) -> f32| at.map(|i| f(&c.wheels[i]));
        let disc = c.wheels.iter().map(|w| w.disc_c).fold(f32::MIN, f32::max);
        Some(OoCarWorks {
            gear: c.gear,
            gears: c.gears(),
            shifting: match c.input.shifting {
                Shifting::Auto => 0,
                Shifting::Manual => 1,
                Shifting::Clutch => 2,
            },
            has: if c.aids { has(&c.spec) } else { 0 },
            at_work: (0..3).map(|i| ((lamps[i] > 0.0) as i32) << i).sum(),
            stalled: c.stalled as i32,
            rpm: c.revs(),
            rpm_limit: c.spec.limit,
            disc_c: disc,
            tread_c: c.wheels.iter().map(|w| w.tread_c).fold(f32::MIN, f32::max),
            brakes: omsi_sim::rigid::car::fade(disc),
            slip: c.wheels.iter().map(|w| w.slip).fold(0.0, f32::max),
            side_g: rb.accel_body.x / 9.81,
            best_c: c.spec.best_c,
            boost: c.boost * (c.spec.turbo > 0.0) as i32 as f32,
            tyre_c: each(|w| w.tread_c),
            core_c: each(|w| w.core_c),
            bar: each(|w| w.bar),
            wear: each(|w| w.wear),
            flat_mm: each(|w| w.flat),
            bent_deg: c.toe.iter().fold(0.0f32, |a, t| a.max(t.abs())).to_degrees(),
            health: c.health,
            draft: c.draft,
        })
    }

    /// What the wheel's rim is to feel of the front tyres (-1 .. 1, + pulls it to the right): their own torque, light in
    /// the middle, heavier in a bend, and lighter again when they begin to slide.
    pub fn rim(&self, rb: &RigidBody) -> Option<f32> {
        let c = rb.car.as_ref()?;
        let front = c.spec.mass * 9.81 * c.spec.front;
        // (the most the two front tyres make at the steering axis is about 0.03 m times their load)
        let x = c.rack / (front * 0.032 * (rb.wheels[0].radius / 0.3).max(0.6));
        let heavy = 0.62 + 0.25 * (1.0 - c.spec.assist.clamp(0.0, 1.0));
        // (standing there is no torque of the tyres' own: nothing shakes)
        let rolling = ((rb.forward_speed().abs() - 0.4) / 3.0).clamp(0.0, 1.0);
        Some((x * heavy / (1.0 + 0.18 * x * x)).clamp(-0.85, 0.85) * rolling)
    }
}

/// The air missing behind the vehicles ahead: most right at the tail of a big one, gone some 40 m behind a car
/// (Hucho, "Aerodynamics of Road Vehicles", on driving in convoy). `boxes`: the traffic near.
pub fn draft(rb: &RigidBody, half_len: f32, boxes: &[omsi_sim::collision::Obb]) -> f32 {
    let fwd = rb.orientation.mul_vec3(glam::Vec3::Y).truncate().normalize_or_zero();
    let v = rb.velocity.truncate().dot(fwd);
    if v < 8.0 {
        return 0.0;
    }
    let mut best = 0.0f32;
    for o in boxes.iter().filter(|o| o.mass > 0.0) {
        let to = (o.center - rb.position.truncate()).as_vec2();
        let (ahead, off) = (to.dot(fwd), to.perp_dot(fwd).abs());
        let gap = ahead - o.half.y as f32 - half_len;
        let theirs = o.velocity.as_vec2().dot(fwd);
        if gap < 0.0 || gap > 80.0 || theirs < 0.4 * v {
            continue;
        }
        let area = (2.0 * o.half.x * (o.z1 - o.z0)) as f32;
        let size = (area / 2.4).sqrt().clamp(0.6, 1.9);
        // (the wake widens as it fades)
        let wide = o.half.x as f32 * 1.3 + 0.04 * gap;
        best = best.max(0.32 * size * (-gap / (13.0 * size)).exp() * (1.0 - (off / wide).powi(2)).max(0.0));
    }
    best.min(0.45)
}

/// How the player's cars change gears and what helps them; from the next step on.
#[unsafe(no_mangle)]
pub extern "C" fn oo_car_setup(s: *const OoCarSetup) {
    if s.is_null() {
        return;
    }
    let s = unsafe { *s };
    let gears = if (3..=9).contains(&s.gears) { s.gears } else { 0 };
    let long = if s.long.is_finite() { s.long.clamp(0.7, 1.4) } else { 1.0 };
    *SETUP.lock() = Some(OoCarSetup { shifting: s.shifting.clamp(0, 2), gears, long, ..s });
}

/// 1 and the state, 0: not a car with works of its own.
#[unsafe(no_mangle)]
pub extern "C" fn oo_car_state(bus: *mut crate::OoBus, out: *mut OoCarWorks) -> i32 {
    crate::with_bus(bus, 0, |b| {
        let Some(s) = b.car.as_ref().and_then(|c| c.works.as_ref()).zip(b.v.rigid.as_ref()).and_then(|(d, rb)| d.state(rb)) else { return 0 };
        if !out.is_null() {
            unsafe { *out = s };
        }
        1
    })
}

/// Four new tyres on the player's car.
#[unsafe(no_mangle)]
pub extern "C" fn oo_car_new_tyres(bus: *mut crate::OoBus) {
    crate::with_bus(bus, (), |b| {
        if let Some(c) = b.v.rigid.as_mut().and_then(|rb| rb.car.as_mut()) {
            c.new_tyres();
        }
    });
}

/// What own car `i` of the catalogue has. 0: no such car.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_cars_tech(i: i32, out: *mut OoCarTech) -> i32 {
    let Some(m) = usize::try_from(i).ok().and_then(|i| crate::traffic::own_cars::models().get(i)) else { return 0 };
    if out.is_null() {
        return 0;
    }
    unsafe { *out = tech(&super::car_specs::own(m)) };
    1
}
