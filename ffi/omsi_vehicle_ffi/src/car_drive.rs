//! A car, van or motorbike of the AI traffic (`.ovh`) the player drives. Its scripts are made for the traffic: no
//! ignition, no gearbox, a torque of a few newtons. Here are the engine, the brakes and the lamps the scripts lack; the
//! vehicle stands on its wheels as a bus does (openOMSI's rigid body).

use crate::traffic::car_lamps::Now;
use crate::traffic::own_cars::{self, Ask, Body};
use glam::Vec3;
use omsi_sim::VehicleInstance;
use omsi_sim::rigid::RigidBody;
use omsi_vehicle::Vehicle as VehicleDef;

use crate::car_driver::Driver;

const G: f32 = 9.81;
const GEARS: [f32; 6] = [0.0, 18.0, 36.0, 58.0, 84.0, 112.0];

pub struct CarDrive {
    /// Two wheels, one behind the other: it leans by its own script.
    pub two: bool,
    pub engine: bool,
    reverse: bool,
    /// How long the brake has been held standing still (s): then it goes backwards.
    held: f32,
    mass: f32,
    radius: f32,
    power: f32,
    top: f32,
    pub rpm: f32,
    /// 0 none, 1 left, 2 right, 3 both
    blinker: u8,
    lights: bool,
    clock: f32,
    /// How hard its tyres pull (g), the air it pushes (N per (m/s)^2), the part of its top speed the engine gives out
    /// over, and how hard it stops (g).
    grip: f32,
    air: f32,
    fades: f32,
    stops: f32,
    /// One of the editor's own cars: its doors and who sits in it.
    own: Option<Box<Body>>,
    /// Who is at the wheel as the editor says (0 nobody); None: the player, while the engine runs.
    driver: Option<u8>,
    /// The eye is at the wheel: no figure around it.
    inside: bool,
    /// Engine, box and tyres of a car (None: two wheels or a lorry, which `forces` moves).
    pub works: Option<Driver>,
}

fn is_two(def: &VehicleDef) -> bool {
    !def.axles.is_empty() && def.axles.iter().all(|a| a.max_width < 0.7)
}

/// What the traffic never needed of the vehicle's file: driven wheels, and for two wheels a stand wide enough not to
/// fall over.
pub fn prepare(def: &mut VehicleDef) {
    if !def.axles.iter().any(|a| a.driven) {
        if let Some(a) = def.axles.iter_mut().min_by(|a, b| a.long.total_cmp(&b.long)) {
            a.driven = true;
        }
    }
    if is_two(def) {
        for a in &mut def.axles {
            (a.max_width, a.min_width) = (0.62, 0.42);
        }
        def.cog_height = def.cog_height.clamp(0.1, 0.22);
    }
}

impl CarDrive {
    pub fn new(def: &VehicleDef) -> Self {
        let mass = if def.mass > 0.02 { def.mass * 1000.0 } else { 1200.0 };
        let name = def.path.file_stem().map(|s| s.to_string_lossy().to_lowercase()).unwrap_or_default();
        let two = def.axles.iter().all(|a| a.max_width < 0.7);
        // a bicycle or a kick scooter has no engine to speak of
        let slow = ["bici", "fahrrad", "monopatin", "eroller", "escooter"].iter().any(|w| name.contains(w));
        let (power, top) = match (slow, two) {
            (true, _) => (450.0, 7.8),
            (_, true) => (mass * 62.0, 33.0),
            _ => ((mass * 55.0).clamp(30_000.0, 220_000.0), if mass > 3500.0 { 27.0 } else { 46.0 }),
        };
        let radius = def.axles.iter().find(|a| a.driven).map_or(0.3, |a| a.wheel_diameter * 0.5).max(0.1);
        let mut car = Self {
            two,
            engine: false,
            reverse: false,
            held: 0.0,
            mass,
            radius,
            power,
            top,
            rpm: 0.0,
            blinker: 0,
            lights: false,
            clock: 0.0,
            grip: 0.42,
            air: 0.42,
            fades: 0.15,
            stops: 0.82,
            own: None,
            driver: None,
            inside: false,
            works: crate::car_specs::of(def).map(Driver::new),
        };
        // one of ours: as its sheet says
        if let Some(m) = own_cars::model_of(def) {
            (car.power, car.top) = (m.power_kw * 1000.0 * 0.86, m.top_kmh / 3.6);
            let sporty = m.class == "deportivo";
            (car.grip, car.stops) = if sporty { (0.62, 1.0) } else { (0.47, 0.92) };
            // (what holds it back at its top speed is what the engine gives there)
            (car.air, car.fades) = (0.8 * car.power / car.top.powi(3), 0.06);
            let mut body = Body::new(m);
            body.mine = true;
            car.own = Some(Box::new(body));
        }
        car
    }

    /// The body as a car on its own tyres (two wheels and lorries stay as they were).
    pub fn build(&mut self, rb: &mut RigidBody) {
        if !self.works.as_mut().is_some_and(|w| w.build(rb)) {
            self.works = None;
        }
    }

    /// The driver's pedals to the car's works; false: it has none.
    pub fn command(&mut self, rb: &mut RigidBody, throttle: f32, brake: f32, clutch: f32, dt: f32) -> bool {
        let Some(w) = self.works.as_mut() else { return false };
        w.command(rb, &mut self.engine, throttle, brake, clutch, dt);
        (self.rpm, self.reverse) = (rb.car.as_ref().map_or(0.0, |c| c.revs()), w.reversing(rb));
        true
    }

    #[cfg(test)]
    pub fn top_kmh(&self) -> f32 {
        self.top * 3.6
    }

    pub fn own(&self) -> Option<&Body> {
        self.own.as_deref()
    }

    pub fn own_mut(&mut self) -> Option<&mut Body> {
        self.own.as_deref_mut()
    }

    /// The editor asks a door of one of ours to shut, stand ajar or open; false: it has no such door.
    pub fn ask_door(&mut self, door: usize, ask: Ask) -> bool {
        let Some(b) = self.own.as_mut().filter(|b| b.model.door(door).is_some()) else { return false };
        b.ask(door, ask);
        true
    }

    pub fn sit(&mut self, seat: usize, who: u8) {
        let Some(b) = self.own.as_mut().filter(|b| seat < b.model.seats.len()) else { return };
        if seat == 0 {
            self.driver = Some(who.min(2));
        } else {
            b.seats[seat] = who.min(2);
        }
    }

    /// Where the eye is in the vehicle's frame.
    pub fn seen_from(&mut self, eye: Vec3) {
        let Some(b) = &self.own else { return };
        let Some(s) = b.model.seats.first() else { return };
        let head = Vec3::from(s.hip) + Vec3::new(0.0, -0.05, 0.66);
        // (once in, a little further out before the figure is back)
        self.inside = (eye - head).length() < if self.inside { 0.75 } else { 0.6 };
    }

    /// The wheels' torque (N m) and the brakes' force (N) for the pedals; forward speed `v` in m/s.
    pub fn forces(&mut self, throttle: f32, brake: f32, v: f32, dt: f32) -> (f32, f32) {
        // standing with the brake held it goes into reverse, with the throttle forwards again
        if v.abs() < 0.4 && throttle < 0.05 && brake > 0.3 && !self.reverse {
            self.held += dt;
            if self.held > 0.7 {
                self.reverse = true;
            }
        } else if !self.reverse {
            self.held = 0.0;
        }
        if self.reverse && throttle > 0.05 && v > -0.6 {
            (self.reverse, self.held) = (false, 0.0);
        }
        let (gas, stop) = if self.reverse { (brake * 0.6, throttle) } else { (throttle, brake) };
        let gas = if self.engine { gas } else { 0.0 };
        let top = if self.reverse { self.top.min(8.0) } else { self.top };
        let speed = v.abs();
        // pulls as hard as the tyres hold, then as the power gives, and no further than its top speed
        let pull = (self.power / speed.max(1.0)).min(self.grip * self.mass * G) * gas * ((top - speed) / (top * self.fades)).clamp(0.0, 1.0);
        let drag = self.air * speed * speed + if gas < 0.05 { 0.035 * self.mass * G * (speed / 2.0).min(1.0) } else { 0.0 };
        let parked = if speed < 0.5 && gas < 0.02 { 0.25 * self.mass * G } else { 0.0 };
        let gear = GEARS.iter().rposition(|&g| speed * 3.6 >= g).unwrap_or(0);
        let (lo, hi) = (GEARS[gear], GEARS.get(gear + 1).copied().unwrap_or(190.0));
        let to = if !self.engine { 0.0 } else { 850.0 + (if gear == 0 { 0.0 } else { 900.0 }) + (speed * 3.6 - lo) / (hi - lo) * 2300.0 + 500.0 * gas };
        self.rpm += (to - self.rpm) * (dt * 5.0).min(1.0);
        ((if self.reverse { -pull } else { pull }) * self.radius, self.stops * self.mass * G * stop + drag + parked)
    }

    /// The driver's switches; true when `action` was one of them.
    pub fn key(&mut self, action: &str, pressed: bool) -> bool {
        // ("link", left, stands in "blinker" too)
        let a = action.to_ascii_lowercase().replace("blinker", "blk").replace("warnblink", "warnblk");
        let has = |w: &[&str]| w.iter().any(|w| a.contains(w));
        let turn = |b: &mut u8, to: u8| *b = if *b == to { 0 } else { to };
        if has(&["blk"]) {
            if pressed {
                match () {
                    _ if has(&["left", "link"]) => turn(&mut self.blinker, 1),
                    _ if has(&["right", "recht"]) => turn(&mut self.blinker, 2),
                    _ if has(&["warn"]) => turn(&mut self.blinker, 3),
                    _ => self.blinker = 0,
                }
            }
            return true;
        }
        // (OMSI's own L is "kw_scheinwerfer_toggle". Not the saloon's, the driver's lamp, nor the high beam)
        if has(&["light", "licht", "scheinwerfer"]) && !has(&["inner", "innen", "cabin", "interior", "fahrer", "deck", "unten", "oben", "fern", "high"]) {
            self.lights ^= pressed;
            return true;
        }
        // (a bus's door keys: the driver's door of one of ours)
        if self.own.is_some() && has(&["door", "tuer", "puerta"]) {
            if pressed {
                let k = usize::from(has(&["2", "aft", "hint"]));
                let b = self.own.as_mut().unwrap();
                let ask = if b.asked(k) == Ask::Shut { Ask::Open } else { Ask::Shut };
                b.ask(k, ask);
            }
            return true;
        }
        if self.works.as_mut().is_some_and(|w| w.lever_key(action, pressed, false)) {
            return true;
        }
        if has(&["engine_start", "starter", "electric_toggle", "engine_stop", "engine_toggle"]) {
            self.engine ^= pressed;
            return true;
        }
        false
    }

    /// Before the vehicle's own step.
    pub fn before(&mut self, v: &mut VehicleInstance, throttle: f32, brake: f32, clutch: f32, keys: bool, dt: f32) {
        self.clock += dt;
        let steer = v.physics.controls.steering;
        let mut works = false;
        if let Some(rb) = v.rigid.as_mut() {
            works = self.command(rb, throttle, brake, clutch, dt);
            let steer = self.works.as_ref().map(|w| w.steering(rb, steer, keys));
            let half = v.ty.def.bounding_box.map_or(2.1, |b| b[1] * 0.5);
            let draft = super::car_driver::draft(rb, half, &v.dynamic_boxes);
            if let Some(c) = rb.car.as_mut() {
                // (the wake is ragged: it comes and goes softly)
                c.draft += (draft - c.draft) * (dt * 2.5).min(1.0);
                c.input.steer = steer;
            }
        }
        v.own_drive = Some(if works { (0.0, 0.0) } else { self.forces(throttle, brake, v.physics.speed, dt) });
        let on = |b: bool| if b { 1.0 } else { 0.0 };
        let stopping = match v.rigid.as_ref().and_then(|r| r.car.as_ref()) {
            Some(c) => c.input.brake,
            None if self.reverse => throttle,
            None => brake,
        } > 0.02;
        for (name, x) in [
            ("AI_Engine", on(self.engine)),
            ("AI_Light", on(self.lights)),
            ("AI_Brakelight", on(stopping)),
            ("AI_Blinker_L", on(self.blinker & 1 != 0)),
            ("AI_Blinker_R", on(self.blinker & 2 != 0)),
            ("lights_rueckfahr", on(self.reverse)),
        ] {
            v.set_engine_var(name, x);
        }
        let Some(b) = self.own.as_mut() else { return };
        // (no driving with a door open)
        if v.physics.speed.abs() > 2.5 {
            b.shut_all();
        }
        if let Some(e) = b.turn(dt) {
            v.host.fired_triggers.push(e.to_string());
        }
        let driver = self.driver.unwrap_or(self.engine as u8);
        b.seats[0] = if self.inside { 0 } else { driver };
        let beat = own_cars::blinks(self.clock);
        b.dials = [v.physics.speed.abs() * 3.6, self.rpm / 1000.0];
        let about = Now { clock: self.clock, night: self.lights, driven: true, taken: b.seats[1..].iter().any(|s| *s != 0), speed: v.physics.speed.abs() };
        b.lamps.show(v, &about);
        b.show(v, 0.0, [beat && self.blinker & 1 != 0, beat && self.blinker & 2 != 0], (self.rpm / 3000.0).min(if self.works.is_some() { 2.4 } else { 1.6 }));
    }

    #[cfg(test)]
    pub fn reversing(&self) -> bool {
        self.reverse
    }
}

// ---------------------------------------------------------------- the doors and seats of the player's car (one of ours)

/// `ask`: 0 shut, 1 ajar, 2 open. 1 done, -1 not one of our own cars or no such door.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_door(bus: *mut crate::OoBus, door: i32, ask: i32) -> i32 {
    let ask = [Ask::Shut, Ask::Ajar, Ask::Open][ask.clamp(0, 2) as usize];
    crate::with_bus(bus, -1, |b| {
        let (Some(c), Ok(k)) = (b.car.as_mut(), usize::try_from(door)) else { return -1 };
        if c.ask_door(k, ask) { 1 } else { -1 }
    })
}

/// How far door `door` is open, 0..1 (-1: not one of our own cars).
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_door_open(bus: *mut crate::OoBus, door: i32) -> f32 {
    crate::with_bus(bus, -1.0, |b| b.car.as_ref().and_then(|c| c.own()).map_or(-1.0, |o| o.open(usize::try_from(door).unwrap_or(9))))
}

/// Seat `seat`: the hip x y z in the car's frame, the way it faces and how far its back leans (deg). Returns the door it
/// is reached by, -1: no such seat.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_seat(bus: *mut crate::OoBus, seat: i32, out5: *mut f32) -> i32 {
    crate::with_bus(bus, -1, |b| {
        let Some(s) = b.car.as_ref().and_then(|c| c.own()).zip(usize::try_from(seat).ok()).and_then(|(o, k)| o.model.seats.get(k)) else { return -1 };
        if !out5.is_null() {
            let v = [s.hip[0], s.hip[1], s.hip[2], s.yaw_deg, s.back_deg];
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out5, 5) };
        }
        s.door as i32
    })
}

/// Who is seen on seat `seat` (0 nobody, 1 or 2 a figure). Without it the wheel has somebody while the engine runs.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_sit(bus: *mut crate::OoBus, seat: i32, who: i32) {
    crate::with_bus(bus, (), |b| {
        if let (Some(c), Ok(k)) = (b.car.as_mut(), usize::try_from(seat)) {
            c.sit(k, who.clamp(0, 2) as u8);
        }
    })
}

#[cfg(test)]
#[path = "car_tests.rs"]
pub(crate) mod car_tests;

#[cfg(test)]
mod tests {
    use super::*;
    use omsi_vehicle::vehicle::Axle;

    fn def(mass: f32, width: f32) -> VehicleDef {
        let axle = |long| Axle { long, max_width: width, min_width: width, wheel_diameter: 0.6, ..Default::default() };
        VehicleDef { mass, axles: vec![axle(1.2), axle(-1.3)], ..Default::default() }
    }

    /// Straight on, the pedals held: (speed after `secs`, metres done).
    fn run(c: &mut CarDrive, v: &mut f32, throttle: f32, brake: f32, secs: f32) -> f32 {
        let (mut way, dt) = (0.0, 1.0 / 60.0);
        for _ in 0..(secs / dt) as usize {
            let (torque, stop) = c.forces(throttle, brake, *v, dt);
            let push = torque / c.radius / c.mass * dt;
            let held = stop / c.mass * dt;
            *v += push;
            *v = if v.abs() <= held { 0.0 } else { *v - held * v.signum() };
            way += *v * dt;
        }
        way
    }

    #[test]
    fn a_car_drives_as_a_car() {
        let mut d = def(1.1, 1.6);
        prepare(&mut d);
        assert!(d.axles[1].driven && d.axles[1].max_width == 1.6);
        let mut c = CarDrive::new(&d);
        c.engine = true;
        let mut v = 0.0;
        run(&mut c, &mut v, 1.0, 0.0, 10.0);
        assert!((18.0..40.0).contains(&v), "{v} m/s after ten seconds");
        run(&mut c, &mut v, 1.0, 0.0, 90.0);
        assert!(v < c.top + 0.5 && v > 30.0, "{v}");
        v = 13.9;
        let way = run(&mut c, &mut v, 0.0, 1.0, 5.0);
        assert!(v.abs() < 8.1 && (8.0..18.0).contains(&way.max(8.0)), "stopped in {way}");
    }

    #[test]
    fn the_brake_held_standing_goes_backwards_and_the_throttle_forwards_again() {
        let mut c = CarDrive::new(&def(1.1, 1.6));
        c.engine = true;
        let mut v = 0.0;
        run(&mut c, &mut v, 0.0, 1.0, 0.4);
        assert!(v == 0.0 && !c.reversing());
        run(&mut c, &mut v, 0.0, 1.0, 4.0);
        assert!(c.reversing() && v < -1.5 && v > -8.5, "{v}");
        run(&mut c, &mut v, 1.0, 0.0, 6.0);
        assert!(!c.reversing() && v > 3.0, "{v}");
    }

    #[test]
    fn a_motorbike_stands_and_a_bicycle_is_slow() {
        let mut d = def(0.24, 0.3);
        prepare(&mut d);
        assert!(CarDrive::new(&d).two && d.axles[0].max_width > 0.6 && d.cog_height < 0.3);
        let mut b = def(0.09, 0.3);
        b.path = "bici_paseo.ovh".into();
        let mut c = CarDrive::new(&b);
        c.engine = true;
        let mut v = 0.0;
        run(&mut c, &mut v, 1.0, 0.0, 60.0);
        assert!(v < 8.0 && v > 3.0, "{v}");
    }

    #[test]
    fn without_its_engine_it_stays_and_the_switches_work() {
        let mut c = CarDrive::new(&def(1.1, 1.6));
        let mut v = 0.0;
        run(&mut c, &mut v, 1.0, 0.0, 3.0);
        assert_eq!(v, 0.0);
        assert!(c.key("blinker_left_set", true) && c.blinker == 1);
        assert!(c.key("blinker_warn_toggle", true) && c.blinker == 3);
        assert!(c.key("blinker_off", true) && c.blinker == 0);
        assert!(!c.key("horn", true));
        // (the names of OMSI's own keyboard.cfg)
        assert!(c.key("kw_scheinwerfer_toggle", true) && c.lights);
        assert!(!c.key("cp_fahrerlicht_toggle", true) && !c.key("cp_licht_unterdeck_toggle", true) && !c.key("kw_fernlicht_toggle", true) && c.lights);
        assert!(c.key("kw_scheinwerfer_toggle", false) && c.lights, "let go");
        assert!(c.key("kw_standlicht_toggle", true) && !c.lights);
    }

    fn ours(file: &str) -> VehicleDef {
        let m = own_cars::models().iter().find(|m| m.file == file).unwrap();
        VehicleDef { path: format!("O/Vehicles/Feditor_Coches/{file}").into(), ..def(m.mass_kg / 1000.0, m.track) }
    }

    #[test]
    fn the_doors_of_our_own_answer_and_the_others_have_none() {
        let mut c = CarDrive::new(&ours("sedan_a.ovh"));
        assert!(c.key("door_front", true) && c.own().unwrap().asked(0) == Ask::Open);
        assert!(c.key("door_front", true) && c.own().unwrap().asked(0) == Ask::Shut);
        assert!(c.ask_door(3, Ask::Ajar) && c.own().unwrap().busy());
        assert!(!CarDrive::new(&ours("hatch_a.ovh")).ask_door(3, Ask::Open));
        let mut other = CarDrive::new(&def(1.1, 1.6));
        assert!(!other.key("door_front", true) && !other.ask_door(0, Ask::Open) && other.own().is_none());
    }

    #[test]
    fn nobody_sits_around_the_eye() {
        let mut c = CarDrive::new(&ours("sedan_a.ovh"));
        let hip = Vec3::from(c.own().unwrap().model.seats[0].hip);
        c.seen_from(hip + Vec3::new(0.0, 0.0, 0.7));
        assert!(c.inside);
        c.seen_from(hip + Vec3::new(-4.0, -6.0, 2.0));
        assert!(!c.inside);
    }
}
