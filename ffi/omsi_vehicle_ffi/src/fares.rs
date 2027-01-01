//! The customer of the player who works with a car, a motorbike or on foot (the editor's story): stands at the kerb and
//! waves, walks round the car to its door, sits beside the driver while it drives, gets out and walks off. One at a time.
//! The editor asks from its own thread at any moment (`Box_`), the people's step does it.

use glam::{DVec2, DVec3, Vec3};
use omsi_sim::ai_traffic::model::Footprint;
use omsi_sim::people::car_doors::{Boarding, GETS_IN, REGARDLESS, door, way_round};
use omsi_sim::people::{PeopleSim, PlayerBusView, State, World};

/// What the editor wants of the customer.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Ask {
    /// Stand there, looking `heading` (degrees).
    Wait(DVec3, f64),
    /// Come to the car and get in.
    Board,
    /// Get out and go.
    Alight,
    /// Come up to that point on foot (a courier).
    Come(DVec3),
    /// Off, wherever they are.
    Leave,
}

/// Where they are with it, for the editor.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(i32)]
pub enum At {
    None = 0,
    Waits = 1,
    Walks = 2,
    GetsIn = 3,
    Aboard = 4,
    GetsOut = 5,
    Gone = 6,
    /// At the point they were asked to come to.
    There = 7,
}

pub struct Fares {
    pub who: u32,
    pub at: At,
    way: Vec<DVec2>,
    k: usize,
    since: f64,
    near: (f64, f64),
    side: f64,
    to: Option<DVec3>,
    /// The hip on the seat, in the car's own frame.
    pub seat: Vec3,
}

impl Default for Fares {
    fn default() -> Self {
        Self { who: 0, at: At::None, way: Vec::new(), k: 0, since: 0.0, near: (f64::MAX, 0.0), side: 1.0, to: None, seat: Vec3::ZERO }
    }
}

/// The player's vehicle on the ground.
fn foot_of(b: &PlayerBusView) -> Footprint {
    let bb = b.bounding_box.unwrap_or([1.7, 4.2, 1.5, 0.0, 0.0, 0.75]);
    let h = b.heading.to_radians();
    let (fwd, right) = (DVec2::new(h.sin(), h.cos()), DVec2::new(h.cos(), -h.sin()));
    let center = b.position.truncate() + fwd * bb[4] as f64 + right * bb[3] as f64;
    Footprint { car: 0, center, fwd, right, half_len: bb[1] as f64 * 0.5, half_w: bb[0] as f64 * 0.5, speed: b.speed, z: b.position.z }
}

/// Two wheels: the customer sits behind the driver, astride and higher.
fn narrow(f: &Footprint) -> bool {
    f.half_w < 0.55
}

fn seat_of(b: &PlayerBusView, side: f64) -> DVec3 {
    let f = foot_of(b);
    if narrow(&f) {
        return (f.center - f.fwd * (f.half_len * 0.42)).extend(b.position.z + 0.62);
    }
    let tall = b.bounding_box.map_or(1.5, |q| q[2]) as f64;
    let hip = 0.36 + ((tall - 1.45) * 0.7).clamp(-0.06, 0.8);
    (f.center + f.right * (side * f.half_w * 0.45) - f.fwd * (f.half_len * 0.04)).extend(b.position.z + hip)
}

impl Fares {
    fn start(&mut self, sim: &PeopleSim, at: At) {
        (self.at, self.since, self.k, self.near) = (at, sim.time, 0, (f64::MAX, sim.time));
    }

    fn boarding(&self, b: &PlayerBusView, z: f64, from: f64, out: bool) -> Boarding {
        let f = foot_of(b);
        let seat = seat_of(b, self.side);
        let mut q = Boarding::new(&f, self.side, z, seat.z - z, from, out);
        q.seat = seat;
        q
    }

    /// `kerb`: +1 where one drives on the right (the pavement lies there).
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, bus: Option<&PlayerBusView>, kerb: f64, asks: &[Ask]) {
        for a in asks {
            match *a {
                Ask::Wait(p, h) => {
                    self.release(sim);
                    *self = Self { side: kerb, ..Default::default() };
                    if let Some(i) = sim.spawn_as(world, p, h, State::Idle, None) {
                        self.who = sim.people[i].id;
                        self.start(sim, At::Waits);
                    }
                }
                Ask::Leave => self.release(sim),
                Ask::Come(p) => {
                    self.to = Some(p);
                    self.way = vec![p.truncate()];
                    self.start(sim, At::Walks);
                }
                Ask::Board | Ask::Alight => {
                    let (Some(b), Some(i)) = (bus, sim.people.iter().position(|q| q.id == self.who)) else { continue };
                    if *a == Ask::Board && matches!(self.at, At::Waits | At::Walks) {
                        let f = foot_of(b);
                        self.to = None;
                        self.way = way_round(&f, sim.people[i].position.truncate(), door(&f, self.side));
                        sim.people[i].pace = sim.people[i].pace.max(1.4);
                        self.start(sim, At::Walks);
                    } else if *a == Ask::Alight && self.at == At::Aboard {
                        let f = foot_of(b);
                        let at = door(&f, self.side);
                        let z = world.walk_height_near(at.x, at.y, b.position.z).unwrap_or(b.position.z);
                        let away = f.right * self.side;
                        sim.people[i].state = State::Boarding(self.boarding(b, z, away.x.atan2(away.y).to_degrees(), true));
                        sim.people[i].t_state = 0.0;
                        self.start(sim, At::GetsOut);
                    }
                }
            }
        }
        if self.who == 0 {
            return;
        }
        let Some(i) = sim.people.iter().position(|q| q.id == self.who) else {
            (self.who, self.at) = (0, At::Gone);
            return;
        };
        let now = sim.time;
        match self.at {
            At::Waits => {
                // (looking at the car that comes for them)
                if let Some(d) = bus.map(|b| (b.position - sim.people[i].position).truncate()).filter(|d| d.length() < 60.0 && d.length() > 1.0) {
                    sim.people[i].heading = d.x.atan2(d.y).to_degrees();
                }
            }
            At::Walks => self.walk(sim, i, bus, now),
            At::GetsIn => {
                let Some(b) = bus else { return self.walk_off(sim, i) };
                let p = &mut sim.people[i];
                let State::Boarding(q) = p.state else { return self.walk_off(sim, i) };
                if b.speed.abs() > 0.8 && p.t_state < GETS_IN * 0.5 {
                    // (it drove off under them)
                    p.position = q.at;
                    p.state = State::Idle;
                    self.at = At::Waits;
                } else if q.done(p.t_state) {
                    self.at = At::Aboard;
                }
            }
            At::Aboard => {
                let Some(b) = bus else { return self.walk_off(sim, i) };
                let from = b.heading;
                let q = self.boarding(b, b.position.z, from, false);
                let p = &mut sim.people[i];
                p.state = State::Boarding(q);
                p.t_state = GETS_IN + 1.0;
                let feet = q.seat - DVec3::Z * p.ty.def.seat_height as f64;
                self.seat = b.rot.transpose().transform_vector3((feet - b.position).as_vec3());
            }
            At::GetsOut => {
                let State::Boarding(q) = sim.people[i].state else { return self.walk_off(sim, i) };
                if q.done(sim.people[i].t_state) {
                    sim.people[i].position = q.at;
                    self.walk_off(sim, i);
                }
            }
            At::There => {
                sim.people[i].state = State::Idle;
            }
            At::None | At::Gone => {}
        }
    }

    fn walk(&mut self, sim: &mut PeopleSim, i: usize, bus: Option<&PlayerBusView>, now: f64) {
        let p = &mut sim.people[i];
        let here = p.position.truncate();
        if self.k < self.way.len() && (self.way[self.k] - here).length() < if self.to.is_some() { 1.1 } else { 0.5 } {
            self.k += 1;
            self.near = (f64::MAX, now);
        }
        if self.k >= self.way.len() {
            p.vel = DVec2::ZERO;
            if self.to.is_some() {
                p.state = State::Idle;
                self.at = At::There;
                return;
            }
            let Some(b) = bus else { return self.walk_off(sim, i) };
            // (the car moved meanwhile: after it)
            let f = foot_of(b);
            if b.speed.abs() > 0.5 || (door(&f, self.side) - here).length() > 1.2 {
                p.state = State::Idle;
                if b.speed.abs() < 0.3 {
                    self.way = way_round(&f, here, door(&f, self.side));
                    self.k = 0;
                }
                return;
            }
            let q = self.boarding(b, p.position.z, p.heading, false);
            let p = &mut sim.people[i];
            p.state = State::Boarding(q);
            p.t_state = 0.0;
            p.ghost = 0.0;
            self.start(sim, At::GetsIn);
            return;
        }
        let to = self.way[self.k];
        p.state = State::Leaving { to: to.extend(p.position.z) };
        p.t_state = 0.0;
        let d = (to - here).length();
        if d < self.near.0 - 0.2 {
            self.near = (d, now);
        }
        if now - self.near.1 > 4.0 {
            p.ghost = REGARDLESS + 0.5;
        } else if p.stuck > 1.0 || p.ghost > REGARDLESS {
            p.ghost = 1.0;
        }
    }

    fn walk_off(&mut self, sim: &mut PeopleSim, i: usize) {
        let p = &mut sim.people[i];
        p.state = State::Standing; // (to the nearest pavement, and on along it)
        p.t_state = 0.0;
        p.ghost = 0.0;
        (self.who, self.at) = (0, At::Gone);
    }

    fn release(&mut self, sim: &mut PeopleSim) {
        if let Some(i) = sim.people.iter().position(|q| q.id == self.who && self.who != 0) {
            if let State::Boarding(b) = sim.people[i].state {
                sim.people[i].position = b.at;
            }
            self.walk_off(sim, i);
        }
        (self.who, self.at) = (0, At::None);
    }

    /// Waving down the car that comes: who, and since when (s).
    pub fn waves(&self, now: f64) -> Option<(u32, f64)> {
        (self.at == At::Waits).then_some((self.who, now - self.since))
    }
}
