//! Who gets in and out of the cars of the traffic at the kerb. A driver who has parked walks off, a passenger may too;
//! one from the pavement comes back for the car before it leaves. The map's parked cars that join the traffic get their
//! driver the same way. At a double-parked car somebody gets out, or whoever it waited for gets in.

use super::OoTraffic;
use glam::DVec2;
use omsi_sim::ai_traffic::curb::{dice, Phase};
use omsi_sim::ai_traffic::model::{car_foot, Footprint};
use omsi_sim::people::car_doors::{door, way_round};
use omsi_sim::people::pednet::crosses_street;
use omsi_sim::people::{PeopleSim, State, World};
use std::collections::HashMap;

/// From standing to the door opening (s).
const OPENS: f32 = 2.5;
/// Only for cars this near the eye (m).
const SEEN: f64 = 150.0;
/// Whoever gets in comes from this near (m); the car waits for them at most so long (s), and looks for a driver so
/// long before it means to leave.
const COMES: f64 = 32.0;
const WAITS: f32 = 45.0;
const BEFORE: f32 = 14.0;
/// Somebody who does not get there is let go (s).
const GIVES_UP: f32 = 40.0;

#[derive(Default)]
struct Car {
    /// it drove in here (else it is one of the map's parked cars)
    came: bool,
    stands: Option<f32>,
    out: bool,
    asked: Option<f32>,
    boarded: bool,
}

struct Walk {
    person: u32,
    way: Vec<DVec2>,
    at: usize,
    since: f32,
    /// into which car
    into: Option<u64>,
}

#[derive(Default)]
pub struct Riders {
    cars: HashMap<u64, Car>,
    walks: Vec<Walk>,
}

impl Riders {
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic) {
        let now = t.sim.time;
        let there = |id: &u64| t.sim.index_of.get(id).copied().filter(|&k| t.sim.cars.get(k).is_some_and(|c| c.id == *id && c.curb.is_some()));
        self.cars.retain(|id, _| there(id).is_some());
        self.go_on(sim, t, now);
        let Some(eye) = sim.eye.as_ref().map(|e| e.pos.truncate()) else { return };
        if sim.ped.is_none() {
            return;
        }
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
                    self.gets_out(sim, world, t, &foot, z, -kerb, kerb, now);
                }
                if double || dice(id, 62) < 0.4 {
                    self.gets_out(sim, world, t, &foot, z, kerb, kerb, now);
                }
                continue;
            }
            let car = self.cars.get_mut(&id).unwrap();
            if car.boarded || (double && !waits_for) || (!double && car.came && until - now > BEFORE) {
                continue;
            }
            let asked = *car.asked.get_or_insert(now);
            if now - asked > WAITS {
                continue;
            }
            let side = if double { kerb } else { -kerb };
            let comes = self.walks.iter().any(|w| w.into == Some(id)) || self.gets_in(sim, world, t, id, &foot, z, side, kerb, now);
            // (nobody about: after a while it goes all the same)
            if comes || (now - asked < 12.0 && !double) {
                if let Some(q) = t.sim.cars[k].curb.as_mut() {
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
                sim.people[i].state = State::Standing; // (back to the pavement)
                sim.people[i].t_state = 0.0;
                done.push(k);
                continue;
            }
            if (w.way[w.at] - sim.people[i].position.truncate()).length() < 0.5 {
                w.at += 1;
                if w.at == w.way.len() {
                    done.push(k);
                    match w.into {
                        Some(id) => {
                            sim.take_in(w.person);
                            log::info!("somebody got into car {id}");
                            if let Some(c) = self.cars.get_mut(&id) {
                                c.boarded = true;
                            }
                        }
                        None => {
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
            if p.stuck > 1.0 {
                p.ghost = 1.0;
            }
        }
        for k in done.into_iter().rev() {
            self.walks.swap_remove(k);
        }
    }

    /// Somebody steps out at the door on `side` and goes to the pavement, where there is one no lane lies before.
    #[allow(clippy::too_many_arguments)]
    fn gets_out(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32) {
        let (at, by) = (door(foot, side), door(foot, kerb));
        let Some((lane, along, _)) = sim.ped.as_ref().and_then(|p| p.nearest(&t.sim.net, by.extend(z), 14.0)) else { return };
        let to = t.sim.net.lanes[lane].at(along).0.truncate();
        if crosses_street(&t.sim.net, by, to) {
            return;
        }
        let out = foot.right * side;
        log::info!("somebody gets out of a car at {:.1}, {:.1}", at.x, at.y);
        if let Some(i) = sim.spawn(world, at.extend(z), out.x.atan2(out.y).to_degrees(), State::Leaving { to: to.extend(z) }) {
            self.walks.push(Walk { person: sim.people[i].id, way: way_round(foot, at, to), at: 0, since: now, into: None });
        }
    }

    /// The nearest one on the pavement beside the car comes to its door on `side`.
    #[allow(clippy::too_many_arguments)]
    fn gets_in(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &OoTraffic, id: u64, foot: &Footprint, z: f64, side: f64, kerb: f64, now: f32) -> bool {
        let by = door(foot, kerb);
        let who = (0..sim.people.len())
            .filter(|&i| sim.at_leisure(i) && (sim.people[i].position.z - z).abs() < 2.0 && !self.walks.iter().any(|w| w.person == sim.people[i].id))
            .map(|i| ((sim.people[i].position.truncate() - by).length(), i))
            .filter(|&(d, i)| d < COMES && !crosses_street(&t.sim.net, sim.people[i].position.truncate(), by))
            .min_by(|a, b| a.0.total_cmp(&b.0));
        // (nobody about: somebody walks up from where nobody looks)
        let Some(i) = who.map(|w| w.1).or_else(|| {
            let from = [24.0, -24.0, 15.0, -15.0].iter().find_map(|m| {
                let (lane, along, _) = sim.ped.as_ref()?.nearest(&t.sim.net, (by + foot.fwd * *m).extend(z), 8.0)?;
                let at = t.sim.net.lanes[lane].at(along).0;
                ((at.z - z).abs() < 2.0 && !sim.seen(at) && !crosses_street(&t.sim.net, at.truncate(), by)).then_some(at)
            })?;
            let to = by - from.truncate();
            sim.spawn(world, from, to.x.atan2(to.y).to_degrees(), State::Standing)
        }) else {
            return false;
        };
        let p = &mut sim.people[i];
        p.pace = p.pace.max(1.3);
        self.walks.push(Walk { person: p.id, way: way_round(foot, p.position.truncate(), door(foot, side)), at: 0, since: now, into: Some(id) });
        log::info!("somebody comes to car {id}");
        true
    }
}

