//! Who gets in and out of the cars of the traffic at the kerb. A driver who has parked walks off, a passenger may too;
//! one from the pavement comes for the car before it leaves,
//! and it does not leave near the eye before somebody has sat down in it. The map's parked cars that join the traffic get their
//! driver the same way. At a double-parked car somebody gets out, or whoever it waited for gets in.

use super::own_cars::{self, Ask};
use super::OoTraffic;
use glam::{DVec2, DVec3};
use omsi_sim::ai_traffic::curb::{dice, Phase};
use omsi_sim::ai_traffic::model::{car_foot, AiCar, Footprint};
use omsi_sim::people::car_doors::{door, way_round, Boarding, REGARDLESS};
use omsi_sim::people::pednet::crosses_street;
use omsi_sim::people::{PeopleSim, State, World};
use std::collections::HashMap;

/// From standing to the door opening (s).
const OPENS: f32 = 2.5;
/// Only for cars this near the eye (m).
const SEEN: f64 = 150.0;
/// Whoever gets in comes from this near (m); a double-parked car waits for them at most so long (s); a parked one
/// looks for its driver so long before it means to leave, and again so often while there is none.
const COMES: f64 = 32.0;
const WAITS: f32 = 45.0;
const BEFORE: f32 = 14.0;
const AGAIN: f32 = 0.5;
/// Somebody who does not get there is let go (s).
const GIVES_UP: f32 = 40.0;
/// Whoever gets no nearer for so long goes through what holds them (s).
const HELD: f32 = 4.0;
/// Getting out of one of our own cars (its doors open): the time a gap must last, how long the door stands ajar at
/// least when there is none, after how long a short one will do, and when they stay in the car after all (s).
const GAP: f32 = 4.0;
const SHOWS: f32 = 1.6;
const ENOUGH: f32 = 25.0;
const STAYS_IN: f32 = 70.0;
/// The door is opened for whoever is this near it (m), and shut so long after them (s).
const REACHES: f64 = 1.6;
const AFTER: f32 = 0.7;

#[derive(Default)]
struct Car {
    /// it drove in here (else it is one of the map's parked cars)
    came: bool,
    stands: Option<f32>,
    out: bool,
    asked: Option<f32>,
    look: f32,
    boarded: bool,
}

struct Walk {
    person: u32,
    way: Vec<DVec2>,
    at: usize,
    since: f32,
    /// into which car, and at which side of it
    into: Option<u64>,
    side: f64,
    /// how near the next point it has been, and when it last got nearer
    near: (f64, f32),
    /// one of our own cars: which, and by which of its seats
    own: Option<(u64, usize)>,
    /// they are getting in or out right now
    boards: bool,
}

/// The door `own` is got in by, to be shut at `when` (`Riders::shuts`).
fn behind(t: &OoTraffic, own: Option<(u64, usize)>, when: f32) -> Option<(u64, usize, f32)> {
    let (car, seat) = own?;
    Some((car, own_cars::body(t, car)?.model.seats.get(seat)?.door as usize, when))
}

/// Somebody about to get out of one of our own cars: first a look, then the door.
struct Alights {
    car: u64,
    seat: usize,
    door: usize,
    since: f32,
    ajar: Option<f32>,
}

/// What whoever wants to get out does with the door after `waited` s in all and `ajar` s with it ajar; `gap`: nobody
/// comes for a while, `now`: nobody is upon them this moment. None: they stay in the car.
fn opens(waited: f32, ajar: Option<f32>, gap: bool, now: bool) -> Option<Ask> {
    match ajar {
        None if gap => Some(Ask::Open),
        None if waited > STAYS_IN => None,
        None => Some(if now { Ask::Ajar } else { Ask::Shut }),
        Some(a) if a >= SHOWS && (gap || (waited > ENOUGH && now)) => Some(Ask::Open),
        Some(_) if waited > STAYS_IN => None,
        Some(_) => Some(Ask::Ajar),
    }
}

/// Where somebody stands to get in or out by `seat` of one of our cars (beside the opening, behind the open door) and
/// where their hip is on it.
fn place(c: &AiCar, m: &own_cars::Model, seat: usize) -> Option<(DVec2, DVec3, f64)> {
    let s = m.seats.get(seat)?;
    let d = m.door(s.door as usize)?;
    let foot = car_foot(c, 0.0);
    let (at, side) = (c.vehicle.position, d.side as f64);
    let y = d.hinge[1] as f64 - d.len as f64 * if d.slides > 0.0 { 0.5 } else { 0.8 };
    let stand = at.truncate() + foot.right * (side * (m.size[0] as f64 * 0.5 + 0.45)) + foot.fwd * y;
    let hip = at.truncate() + foot.right * s.hip[0] as f64 + foot.fwd * s.hip[1] as f64;
    Some((stand, hip.extend(at.z + s.hip[2] as f64), side))
}

/// The figure (its address) and the clothes of whoever sits, or sat, on a seat of a car.
pub type Wears = HashMap<(u64, usize), (usize, usize)>;

pub(super) fn worn_by(p: &omsi_sim::people::Person) -> (usize, usize) {
    (std::sync::Arc::as_ptr(&p.ty) as usize, p.variant)
}

/// Where somebody stands at the driver's door: of one of ours (`own`: the seat) behind the open door.
pub(super) fn stands_at(c: &AiCar, side: f64, own: Option<usize>) -> DVec2 {
    own.and_then(|s| place(c, own_cars::model_of(&c.vehicle.ty.def)?, s)).map_or_else(|| door(&car_foot(c, 0.0), side), |s| s.0)
}

/// Somebody new on the road out of a car: the one who sat there (`worn`), as far as one knows.
pub(super) fn step_out(sim: &mut PeopleSim, world: &dyn World, at: DVec3, heading: f64, worn: Option<(usize, usize)>) -> Option<usize> {
    if !sim.pool_room() {
        return None;
    }
    let kind = worn.and_then(|w| super::car_seats::kind(&sim.types, w.0));
    let i = sim.spawn_as(world, at, heading, State::Standing, kind)?;
    if let Some(w) = worn.filter(|_| kind.is_some()) {
        sim.people[i].variant = w.1;
    }
    Some(i)
}

pub(super) fn boarding(c: &AiCar, side: f64, z: f64, from: f64, out: bool, own: Option<usize>) -> Boarding {
    let mut b = Boarding::new(&car_foot(c, 0.0), side, z, hip(c), from, out);
    if let Some((at, seat, _)) = own.and_then(|s| place(c, own_cars::model_of(&c.vehicle.ty.def)?, s)) {
        (b.at, b.seat) = (at.extend(z), seat);
    }
    b
}

/// Which side the driver of `c` gets out on (+1 the car's right): of one of ours where its wheel is, else away from the
/// pavement at `kerb`.
pub(super) fn driver_side(c: &AiCar, kerb: f64) -> f64 {
    own_cars::model_of(&c.vehicle.ty.def).and_then(|m| m.seats.first()).map_or(-kerb, |s| f64::from(s.hip[0].signum()))
}

/// The seat of a car over the road (m): higher in a van or a lorry.
pub(super) fn hip(c: &AiCar) -> f64 {
    if let Some(s) = own_cars::model_of(&c.vehicle.ty.def).and_then(|m| m.seats.first()) {
        return s.hip[2] as f64;
    }
    let h = c.vehicle.ty.def.bounding_box.map_or(1.5, |b| b[2]) as f64;
    // (the head of a tall one stays under the roof)
    0.36 + ((h - 1.45) * 0.7).clamp(-0.06, 0.8)
}

#[derive(Default)]
pub struct Riders {
    cars: HashMap<u64, Car>,
    walks: Vec<Walk>,
    alights: Vec<Alights>,
    /// Doors of our own cars to shut: car, door, when.
    shuts: Vec<(u64, usize, f32)>,
    /// Who stands at the kerb where a car is going to double-park, waiting for it: car, person, where, facing.
    waiting: HashMap<u64, (u32, DVec2, f64)>,
    /// Who sits where, as they look on foot.
    pub wears: Wears,
}

impl Riders {
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic) {
        let now = t.sim.time;
        let there = |id: &u64| t.sim.index_of.get(id).copied().filter(|&k| t.sim.cars.get(k).is_some_and(|c| c.id == *id && c.curb.is_some()));
        self.cars.retain(|id, _| there(id).is_some());
        self.go_on(sim, t, now);
        self.alight(sim, world, t, now);
        self.shut(t, now);
        self.hold_waiting(sim, t);
        let Some(eye) = sim.eye.as_ref().map(|e| e.pos.truncate()) else { return };
        let kerb = -t.sim.net.oncoming_sign() as f64;
        for k in 0..t.sim.cars.len() {
            let c = &t.sim.cars[k];
            let Some(curb) = c.curb.as_ref() else { continue };
            let (id, phase, until, z) = (c.id, curb.phase, curb.until, c.vehicle.position.z);
            // (a flat tyre: its driver is `breakdown`'s; who comes to help stays in)
            if c.rider.is_some() || c.is_bus() || c.flat.is_some() || c.helps.is_some() {
                continue;
            }
            let car = self.cars.entry(id).or_default();
            if matches!(phase, Phase::Approach | Phase::In | Phase::DoubleIn) {
                car.came = true;
            }
            if phase == Phase::DoubleIn && dice(id, 61) < 0.45 && !self.waiting.contains_key(&id) && now >= car.look {
                car.look = now + AGAIN;
                self.waits_at_kerb(sim, world, t, k, id, eye);
                continue;
            }
            if !matches!(phase, Phase::Parked | Phase::Double) || (c.vehicle.position.truncate() - eye).length() > SEEN {
                continue;
            }
            let foot = car_foot(c, 0.0);
            let own = own_cars::body(t, id).map(|b| (b.model, b.seats, b.busy()));
            // (it does not drive off with a door open or somebody on the way out)
            if own.is_some_and(|o| o.2) || self.alights.iter().any(|a| a.car == id) {
                if let Some(q) = t.sim.cars[k].curb.as_mut().filter(|q| !q.moved) {
                    q.until = q.until.max(now + 1.5);
                }
            }
            let stands = *car.stands.get_or_insert(now);
            if now - stands < OPENS {
                continue;
            }
            let double = phase == Phase::Double;
            // (at a double-parked car one or the other)
            let waits_for = double && dice(id, 61) < 0.45;
            if car.came && !car.out && !waits_for {
                car.out = true;
                if let Some((m, seats, _)) = own {
                    // (whoever sits there: the driver when it has parked, the others now and then - at a double-parked
                    //  one those on the pavement's side)
                    for (s, seat) in m.seats.iter().enumerate().filter(|(s, _)| seats[*s] > 0) {
                        let goes = if double { s > 0 && seat.hip[0] as f64 * kerb > 0.0 } else { s == 0 || dice(id, 62 + s as u64 * 8) < 0.7 };
                        if goes {
                            self.alights.push(Alights { car: id, seat: s, door: seat.door as usize, since: now + 0.8 * s as f32, ajar: None });
                        }
                    }
                    continue;
                }
                if !double {
                    self.gets_out(sim, world, t, k, &foot, z, -kerb, kerb, now, None);
                }
                if double || dice(id, 62) < 0.4 {
                    self.gets_out(sim, world, t, k, &foot, z, kerb, kerb, now, None);
                }
                continue;
            }
            let car = self.cars.get_mut(&id).unwrap();
            // (one of ours whose driver has stayed at the wheel waits for nobody)
            if !double && own.is_some_and(|o| o.1[0] > 0) && !self.alights.iter().any(|a| a.car == id) {
                car.boarded = true;
            }
            if car.boarded || (double && !waits_for) || (!double && car.came && until - now > BEFORE) {
                continue;
            }
            let asked = *car.asked.get_or_insert(now);
            if double && now - asked > WAITS {
                continue;
            }
            let look = now >= car.look;
            if look {
                car.look = now + AGAIN;
            }
            // (one of ours: to the wheel, which is on its left; into a double-parked one on the pavement's side)
            let seat = own.map(|(m, seats, _)| if double { (1..m.seats.len()).rev().find(|&s| m.seats[s].hip[0] as f64 * kerb > 0.0 && seats[s] == 0).unwrap_or(0) } else { 0 });
            let side = match (own, seat) {
                (Some((m, ..)), Some(s)) => f64::from(m.seats[s].hip[0].signum()),
                _ if double => kerb,
                _ => -kerb,
            };
            let comes = self.walks.iter().any(|w| w.into == Some(id)) || (look && self.gets_in(sim, world, t, id, &foot, z, side, kerb, now, seat));
            // (nobody drives off a parked car but somebody seen to get in: it stands until there is one)
            if comes || !double {
                if let Some(q) = t.sim.cars[k].curb.as_mut().filter(|q| !q.moved) {
                    q.until = q.until.max(now + 2.0);
                }
            }
        }
    }

    /// Those on their way: point after point, in at the last one.
    fn go_on(&mut self, sim: &mut PeopleSim, t: &mut OoTraffic, now: f32) {
        let mut done = Vec::new();
        for (k, w) in self.walks.iter_mut().enumerate() {
            let Some(i) = sim.people.iter().position(|p| p.id == w.person) else {
                done.push(k);
                continue;
            };
            let car = w.into.map(|id| t.sim.index_of.get(&id).and_then(|&j| t.sim.cars.get(j)).is_some_and(|c| c.id == id && c.curb.as_ref().is_some_and(|q| matches!(q.phase, Phase::Parked | Phase::Double))));
            if now - w.since > GIVES_UP || car == Some(false) {
                if let State::Boarding(b) = sim.people[i].state {
                    sim.people[i].position = b.at;
                }
                sim.people[i].state = State::Standing; // (back to the pavement)
                sim.people[i].t_state = 0.0;
                done.push(k);
                self.shuts.extend(behind(t, w.own, now));
                continue;
            }
            if let State::Boarding(b) = sim.people[i].state {
                if !b.done(sim.people[i].t_state) {
                    continue;
                }
                w.boards = false;
                self.shuts.extend(behind(t, w.own, now + AFTER));
                if let Some(id) = w.into {
                    done.push(k);
                    if let Some((car, seat)) = w.own {
                        own_cars::sit(t, car, seat, Some(own_cars::figure(w.person as u64, seat)));
                        self.wears.insert((car, seat), worn_by(&sim.people[i]));
                    }
                    sim.take_in(w.person);
                    log::info!("somebody got into car {id}");
                    if let Some(c) = self.cars.get_mut(&id) {
                        c.boarded = true;
                    }
                    continue;
                }
                sim.people[i].position = b.at; // (out: off to the pavement)
            }
            // (one of ours: the door is opened by who comes for it, when nobody comes by; they wait beside it till it is)
            let to_door = (w.way[w.way.len() - 1] - sim.people[i].position.truncate()).length();
            if let (Some((car, seat)), Some(_)) = (w.own, w.into) {
                let door = own_cars::body(t, car).and_then(|b| b.model.seats.get(seat)).map(|s| s.door as usize);
                if let Some(d) = door.filter(|_| w.at + 1 == w.way.len() && to_door < REACHES) {
                    let is = own_cars::body(t, car).map_or((0.0, Ask::Open), |b| (b.open(d), b.asked(d)));
                    if is.1 != Ask::Open && own_cars::clear_to_open(t, car, d, if now - w.since > 12.0 { 1.2 } else { GAP }) {
                        self.shuts.retain(|s| (s.0, s.1) != (car, d));
                        own_cars::ask_door(t, car, d, Ask::Open);
                    }
                    if is.0 < own_cars::WIDE && to_door < 0.5 {
                        let p = &mut sim.people[i];
                        (p.state, p.t_state, p.vel) = (State::Standing, 0.0, DVec2::ZERO);
                        w.near = (to_door, now);
                        continue;
                    }
                }
            }
            if (w.way[w.at] - sim.people[i].position.truncate()).length() < 0.5 {
                w.at += 1;
                w.near = (f64::MAX, now);
                if w.at == w.way.len() {
                    match w.into.and_then(|id| t.sim.index_of.get(&id)).and_then(|&j| t.sim.cars.get(j)) {
                        Some(c) => {
                            // (at the door: in)
                            w.at -= 1;
                            w.since = now;
                            w.boards = true;
                            let p = &mut sim.people[i];
                            let foot = car_foot(c, 0.0);
                            p.state = State::Boarding(boarding(c, w.side, p.position.z, p.heading, false, w.own.map(|o| o.1)));
                            // (tests: the editor's camera goes there)
                            if let Some(f) = std::env::var_os("FEDITOR_TEST_BOARD") {
                                let (at, out) = (p.position, foot.right * w.side);
                                let _ = std::fs::write(f, format!("{} {} {} {} {}", at.x, at.y, at.z, out.x, out.y));
                            }
                            p.t_state = 0.0;
                        }
                        None => {
                            done.push(k);
                            sim.people[i].state = State::Standing;
                            sim.people[i].t_state = 0.0;
                        }
                    }
                    continue;
                }
            }
            let p = &mut sim.people[i];
            p.state = State::Leaving { to: w.way[w.at].extend(p.position.z) };
            p.t_state = 0.0;
            let d = (w.way[w.at] - p.position.truncate()).length();
            if d < w.near.0 - 0.2 {
                w.near = (d, now);
            }
            if now - w.near.1 > HELD {
                p.ghost = REGARDLESS + 0.5;
            } else if p.stuck > 1.0 || p.ghost > REGARDLESS {
                p.ghost = 1.0;
            }
        }
        for k in done.into_iter().rev() {
            self.walks.swap_remove(k);
        }
    }

    /// Those about to get out of our own cars: they look, leave the door ajar while somebody comes, and get out into a gap.
    fn alight(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic, now: f32) {
        let kerb = -t.sim.net.oncoming_sign() as f64;
        for mut a in std::mem::take(&mut self.alights) {
            let at = t.sim.index_of.get(&a.car).copied().filter(|&k| t.sim.cars.get(k).is_some_and(|c| c.id == a.car && c.curb.as_ref().is_some_and(|q| matches!(q.phase, Phase::Parked | Phase::Double))));
            let Some((k, open)) = at.zip(own_cars::body(t, a.car).map(|b| b.open(a.door))) else {
                self.shuts.push((a.car, a.door, now));
                continue;
            };
            if now < a.since {
                self.alights.push(a); // (one after the other)
                continue;
            }
            // (two of them by one door: one at a time)
            if self.walks.iter().any(|w| w.boards && w.into.is_none() && behind(t, w.own, now).is_some_and(|b| (b.0, b.1) == (a.car, a.door))) {
                self.alights.push(a);
                continue;
            }
            if open >= own_cars::WIDE {
                let (foot, z) = (car_foot(&t.sim.cars[k], 0.0), t.sim.cars[k].vehicle.position.z);
                let side = f64::from(own_cars::body(t, a.car).map_or(0.0, |b| b.model.seats[a.seat].hip[0]).signum());
                if self.gets_out(sim, world, t, k, &foot, z, side, kerb, now, Some(a.seat)) {
                    own_cars::sit(t, a.car, a.seat, None);
                } else {
                    self.shuts.push((a.car, a.door, now + AFTER));
                }
                continue;
            }
            if own_cars::body(t, a.car).is_some_and(|b| b.asked(a.door) == Ask::Open) {
                self.alights.push(a); // (it is opening)
                continue;
            }
            let (gap, clear) = (own_cars::clear_to_open(t, a.car, a.door, GAP), own_cars::clear_to_open(t, a.car, a.door, 1.2));
            let Some(ask) = opens(now - a.since, a.ajar.map(|s| now - s), gap, clear) else {
                self.shuts.push((a.car, a.door, now));
                continue;
            };
            if ask == Ask::Ajar && a.ajar.is_none() {
                a.ajar = Some(now);
            }
            if ask == Ask::Open {
                self.shuts.retain(|s| (s.0, s.1) != (a.car, a.door));
            }
            own_cars::ask_door(t, a.car, a.door, ask);
            self.alights.push(a);
        }
    }

    /// The doors behind those who are in or out; not one somebody else is still using.
    fn shut(&mut self, t: &mut OoTraffic, now: f32) {
        let (alights, walks) = (&self.alights, &self.walks);
        self.shuts.retain(|&(car, door, when)| {
            if now < when {
                return true;
            }
            let uses = |seat: usize| own_cars::body(t, car).and_then(|b| b.model.seats.get(seat)).is_some_and(|s| s.door as usize == door);
            if alights.iter().any(|a| a.car == car && a.door == door && now >= a.since) || walks.iter().any(|w| w.boards && w.own.is_some_and(|o| o.0 == car && uses(o.1))) {
                return true;
            }
            own_cars::ask_door(t, car, door, Ask::Shut);
            false
        });
    }

    /// Somebody from the pavement goes to stand at the kerb where car `k` is about to double-park.
    fn waits_at_kerb(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, k: usize, id: u64, eye: DVec2) {
        let Some((spot, heading, side)) = t.sim.double_spot(k) else { return };
        if (spot.truncate() - eye).length() > SEEN {
            return;
        }
        let h = heading.to_radians();
        let to_kerb = DVec2::new(h.cos(), -h.sin()) * side as f64;
        // (on the pavement there, past the parked cars)
        let Some((lane, along, _)) = sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, spot + (to_kerb * 4.5).extend(0.0), 9.0)) else { return };
        let at = t.sim.net.lanes[lane].at(along).0;
        if crosses_street(&t.sim.net, spot.truncate() + to_kerb * 1.2, at.truncate()) {
            return;
        }
        let who = (0..sim.people.len())
            .filter(|&i| sim.at_leisure(i) && (sim.people[i].position.z - at.z).abs() < 2.0)
            .map(|i| ((sim.people[i].position - at).truncate().length(), i))
            .filter(|&(d, i)| d < 40.0 && !crosses_street(&t.sim.net, sim.people[i].position.truncate(), at.truncate()))
            .min_by(|a, b| a.0.total_cmp(&b.0))
            .map(|w| w.1);
        let away = -to_kerb;
        let face = away.x.atan2(away.y).to_degrees();
        let who = who.or_else(|| (!sim.seen(at) && world.has_ground(at.x, at.y)).then(|| sim.spawn(world, at, face, State::Standing)).flatten());
        let Some(i) = who else { return };
        let p = &mut sim.people[i];
        p.state = State::Leaving { to: at };
        p.t_state = 0.0;
        self.waiting.insert(id, (p.id, at.truncate(), face));
        log::info!("somebody waits at the kerb for car {id}");
    }

    /// Those waiting at the kerb: there, facing the road; on their way again when their car does not come.
    fn hold_waiting(&mut self, sim: &mut PeopleSim, t: &OoTraffic) {
        self.waiting.retain(|id, (who, at, face)| {
            let Some(i) = sim.people.iter().position(|p| p.id == *who) else { return false };
            let comes = t.sim.index_of.get(id).and_then(|&k| t.sim.cars.get(k)).is_some_and(|c| c.id == *id && c.curb.as_ref().is_some_and(|q| matches!(q.phase, Phase::DoubleIn | Phase::Double)));
            let p = &mut sim.people[i];
            if !comes {
                p.state = State::Standing;
                p.t_state = 0.0;
                return false;
            }
            if (p.position.truncate() - *at).length() < 0.6 || matches!(p.state, State::Idle | State::Standing) {
                p.state = State::Idle;
                p.vel = DVec2::ZERO;
                p.heading = *face;
            } else {
                p.t_state = 0.0;
            }
            true
        });
    }

    /// Somebody steps out at the door on `side` and goes to the pavement, where there is one no lane lies before.
    #[allow(clippy::too_many_arguments)]
    fn gets_out(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, k: usize, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32, own: Option<usize>) -> bool {
        let c = &t.sim.cars[k];
        let spot = own.and_then(|s| place(c, own_cars::model_of(&c.vehicle.ty.def)?, s));
        let (at, by) = (spot.map_or_else(|| door(foot, side), |s| s.0), door(foot, kerb));
        let Some((lane, along, _)) = sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, by.extend(z), 14.0)) else { return false };
        let to = t.sim.net.lanes[lane].at(along).0.truncate();
        if crosses_street(&t.sim.net, by, to) {
            return false;
        }
        let out = foot.right * side;
        log::info!("somebody gets out of a car at {:.1}, {:.1}", at.x, at.y);
        let away = out.x.atan2(out.y).to_degrees();
        let worn = own.and_then(|s| self.wears.remove(&(c.id, s)));
        if let Some(i) = step_out(sim, world, at.extend(z), away, worn) {
            let p = &mut sim.people[i];
            p.state = State::Boarding(boarding(c, side, p.position.z, away, true, own));
            // (some of them came for a bus)
            let pid = p.id;
            if dice(pid as u64, 64) < 0.5 {
                sim.to_stop.insert(pid);
            }
            self.walks.push(Walk { person: pid, way: way_round(foot, at, to), at: 0, since: now, into: None, side, near: (f64::MAX, now), own: own.map(|s| (c.id, s)), boards: true });
            return true;
        }
        false
    }

    /// The nearest one on the pavement beside the car comes to its door on `side`.
    #[allow(clippy::too_many_arguments)]
    fn gets_in(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, id: u64, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32, own: Option<usize>) -> bool {
        let by = door(foot, kerb);
        // (whoever has been waiting for this car)
        let meant = self.waiting.remove(&id).and_then(|w| sim.people.iter().position(|p| p.id == w.0));
        let who = (0..sim.people.len())
            .filter(|&i| sim.at_leisure(i) && (sim.people[i].position.z - z).abs() < 2.0 && !self.walks.iter().any(|w| w.person == sim.people[i].id))
            .map(|i| ((sim.people[i].position.truncate() - by).length(), i))
            .filter(|&(d, i)| d < COMES && !crosses_street(&t.sim.net, sim.people[i].position.truncate(), by))
            .min_by(|a, b| a.0.total_cmp(&b.0));
        // (nobody about: somebody walks up from where nobody looks, or so far off that nobody sees them come; along the
        // pavement, or where there is none beside the cars. More than the map is to have if need be: no car without one)
        let far = sim.eye.as_ref().is_some_and(|e| (e.pos.truncate() - by).length() > 90.0);
        let Some(i) = meant.or(who.map(|w| w.1)).or_else(|| {
            let from = [24.0, -24.0, 15.0, -15.0, 30.0, -30.0, 9.0, -9.0].iter().find_map(|m| {
                let beside = by + foot.fwd * *m;
                let paved = sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, beside.extend(z), 8.0)).map(|(lane, along, _)| t.sim.net.lanes[lane].at(along).0);
                let at = paved.unwrap_or(DVec3::from((beside + foot.right * (kerb * 1.2), z)));
                ((at.z - z).abs() < 2.0 && world.has_ground(at.x, at.y) && (far || !sim.seen(at)) && !crosses_street(&t.sim.net, at.truncate(), by)).then_some(at)
            })?;
            let to = by - from.truncate();
            sim.spawn_as(world, from, to.x.atan2(to.y).to_degrees(), State::Standing, None)
        }) else {
            // (no figures at all: nobody to wait for)
            if sim.types.is_empty() {
                self.cars.entry(id).or_default().boarded = true;
            }
            return false;
        };
        let c = t.sim.index_of.get(&id).and_then(|&k| t.sim.cars.get(k)).filter(|c| c.id == id);
        let spot = own.zip(c).and_then(|(s, c)| place(c, own_cars::model_of(&c.vehicle.ty.def)?, s));
        let goal = spot.map_or_else(|| door(foot, side), |s| s.0);
        let p = &mut sim.people[i];
        p.pace = p.pace.max(1.3);
        self.walks.push(Walk { person: p.id, way: way_round(foot, p.position.truncate(), goal), at: 0, since: now, into: Some(id), side, near: (f64::MAX, now), own: own.map(|s| (id, s)), boards: false });
        log::info!("somebody comes to car {id}");
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn they_look_before_they_open() {
        // nobody comes: out at once
        assert_eq!(opens(0.0, None, true, true), Some(Ask::Open));
        // somebody comes: ajar, so that it is seen; upon them already: not even that
        assert_eq!(opens(0.0, None, false, true), Some(Ask::Ajar));
        assert_eq!(opens(0.0, None, false, false), Some(Ask::Shut));
        // a gap: not before the door has been seen for a moment
        assert_eq!(opens(1.0, Some(0.5), true, true), Some(Ask::Ajar));
        assert_eq!(opens(3.0, Some(2.0), true, true), Some(Ask::Open));
        assert_eq!(opens(9.0, Some(8.0), false, true), Some(Ask::Ajar));
        // no end to them: a short gap will do, and never into somebody
        assert_eq!(opens(30.0, Some(28.0), false, true), Some(Ask::Open));
        assert_eq!(opens(30.0, Some(28.0), false, false), Some(Ask::Ajar));
        assert_eq!(opens(80.0, Some(78.0), false, false), None);
        assert_eq!(opens(80.0, None, false, false), None);
    }
}
