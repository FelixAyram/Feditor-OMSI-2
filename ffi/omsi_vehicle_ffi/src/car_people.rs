//! Who gets in and out of the cars of the traffic at the kerb. A driver who has parked walks off, a passenger may too;
//! one from the pavement comes for the car before it leaves,
//! and it does not leave near the eye before somebody has sat down in it. The map's parked cars that join the traffic get their
//! driver the same way. At a double-parked car somebody gets out, or whoever it waited for gets in.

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
}

/// The seat of a car over the road (m): higher in a van or a lorry.
fn hip(c: &AiCar) -> f64 {
    let h = c.vehicle.ty.def.bounding_box.map_or(1.5, |b| b[2]) as f64;
    // (the head of a tall one stays under the roof)
    0.36 + ((h - 1.45) * 0.7).clamp(-0.06, 0.8)
}

#[derive(Default)]
pub struct Riders {
    cars: HashMap<u64, Car>,
    walks: Vec<Walk>,
    /// Who stands at the kerb where a car is going to double-park, waiting for it: car, person, where, facing.
    waiting: HashMap<u64, (u32, DVec2, f64)>,
}

impl Riders {
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic) {
        let now = t.sim.time;
        let there = |id: &u64| t.sim.index_of.get(id).copied().filter(|&k| t.sim.cars.get(k).is_some_and(|c| c.id == *id && c.curb.is_some()));
        self.cars.retain(|id, _| there(id).is_some());
        self.go_on(sim, t, now);
        self.hold_waiting(sim, t);
        let Some(eye) = sim.eye.as_ref().map(|e| e.pos.truncate()) else { return };
        let kerb = -t.sim.net.oncoming_sign() as f64;
        for k in 0..t.sim.cars.len() {
            let c = &t.sim.cars[k];
            let Some(curb) = c.curb.as_ref() else { continue };
            let (id, phase, until, z) = (c.id, curb.phase, curb.until, c.vehicle.position.z);
            if c.rider.is_some() || c.is_bus() {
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
            let stands = *car.stands.get_or_insert(now);
            if now - stands < OPENS {
                continue;
            }
            let double = phase == Phase::Double;
            // (at a double-parked car one or the other)
            let waits_for = double && dice(id, 61) < 0.45;
            if car.came && !car.out && !waits_for {
                car.out = true;
                if !double {
                    self.gets_out(sim, world, t, k, &foot, z, -kerb, kerb, now);
                }
                if double || dice(id, 62) < 0.4 {
                    self.gets_out(sim, world, t, k, &foot, z, kerb, kerb, now);
                }
                continue;
            }
            let car = self.cars.get_mut(&id).unwrap();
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
            let side = if double { kerb } else { -kerb };
            let comes = self.walks.iter().any(|w| w.into == Some(id)) || (look && self.gets_in(sim, world, t, id, &foot, z, side, kerb, now));
            // (nobody drives off a parked car but somebody seen to get in: it stands until there is one)
            if comes || !double {
                if let Some(q) = t.sim.cars[k].curb.as_mut().filter(|q| !q.moved) {
                    q.until = q.until.max(now + 2.0);
                }
            }
        }
    }

    /// Those on their way: point after point, in at the last one.
    fn go_on(&mut self, sim: &mut PeopleSim, t: &OoTraffic, now: f32) {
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
                continue;
            }
            if let State::Boarding(b) = sim.people[i].state {
                if !b.done(sim.people[i].t_state) {
                    continue;
                }
                if let Some(id) = w.into {
                    done.push(k);
                    sim.take_in(w.person);
                    log::info!("somebody got into car {id}");
                    if let Some(c) = self.cars.get_mut(&id) {
                        c.boarded = true;
                    }
                    continue;
                }
                sim.people[i].position = b.at; // (out: off to the pavement)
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
                            let p = &mut sim.people[i];
                            let foot = car_foot(c, 0.0);
                            p.state = State::Boarding(Boarding::new(&foot, w.side, p.position.z, hip(c), p.heading, false));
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
    fn gets_out(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, k: usize, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32) {
        let (at, by) = (door(foot, side), door(foot, kerb));
        let Some((lane, along, _)) = sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, by.extend(z), 14.0)) else { return };
        let to = t.sim.net.lanes[lane].at(along).0.truncate();
        if crosses_street(&t.sim.net, by, to) {
            return;
        }
        let out = foot.right * side;
        log::info!("somebody gets out of a car at {:.1}, {:.1}", at.x, at.y);
        let away = out.x.atan2(out.y).to_degrees();
        if let Some(i) = sim.spawn(world, at.extend(z), away, State::Standing) {
            let p = &mut sim.people[i];
            p.state = State::Boarding(Boarding::new(foot, side, p.position.z, hip(&t.sim.cars[k]), away, true));
            // (some of them came for a bus)
            let pid = p.id;
            if dice(pid as u64, 64) < 0.5 {
                sim.to_stop.insert(pid);
            }
            self.walks.push(Walk { person: pid, way: way_round(foot, at, to), at: 0, since: now, into: None, side, near: (f64::MAX, now) });
        }
    }

    /// The nearest one on the pavement beside the car comes to its door on `side`.
    #[allow(clippy::too_many_arguments)]
    fn gets_in(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, id: u64, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32) -> bool {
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
        let p = &mut sim.people[i];
        p.pace = p.pace.max(1.3);
        self.walks.push(Walk { person: p.id, way: way_round(foot, p.position.truncate(), door(foot, side)), at: 0, since: now, into: Some(id), side, near: (f64::MAX, now) });
        log::info!("somebody comes to car {id}");
        true
    }
}

