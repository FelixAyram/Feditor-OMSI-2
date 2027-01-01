//! The driver of a car with a flat tyre (`traffic_flats`), near the eye: gets out, goes round to the wheel on the
//! pavement's side and changes it, or stands on the pavement with the phone until help has been; then gets in again.
//! Part of `traffic`, beside `car_people`.

use glam::DVec2;
use omsi_sim::ai_traffic::curb::{Phase, dice};
use omsi_sim::ai_traffic::model::car_foot;
use omsi_sim::people::car_doors::way_round;
use omsi_sim::people::{PeopleSim, State, World};

use super::OoTraffic;
use super::car_people::{self, Wears};
use super::folk::{Busy, Folk};
use super::own_cars::{self, Ask};

/// Only this near the eye (m); from standing to the door (s); back in the car so long before it leaves (s).
const SEEN: f64 = 120.0;
const OPENS: f32 = 2.5;
const BACK: f32 = 14.0;
/// Somebody who does not get there in so long is let go (s).
const GIVES_UP: f32 = 45.0;

#[derive(Clone, Copy, PartialEq, Debug)]
enum Does {
    Sits,
    GetsOut,
    /// to the wheel, or to where he waits
    Goes,
    /// changes it, or waits
    Is,
    Returns,
    GetsIn,
}

struct Stop {
    car: u64,
    who: u32,
    does: Does,
    since: f32,
    way: Vec<DVec2>,
}

#[derive(Default)]
pub struct Breakdowns {
    stops: Vec<Stop>,
    /// Those who are back at the wheel, and those nobody was let out of: not again.
    done: std::collections::HashSet<u64>,
}

/// Which way somebody at `at` looks towards `to` (degrees).
fn towards(at: DVec2, to: DVec2) -> f64 {
    let d = to - at;
    d.x.atan2(d.y).to_degrees()
}

impl Breakdowns {
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic, folk: &mut Folk, wears: &mut Wears) {
        let now = t.sim.time;
        let Some(eye) = sim.eye.as_ref().map(|e| e.pos.truncate()) else { return };
        for c in t.sim.cars.iter().filter(|c| c.flat.is_some_and(|f| !f.fixed)) {
            let stands = c.curb.as_ref().is_some_and(|k| matches!(k.phase, Phase::Parked | Phase::Double) && k.t > OPENS && k.until - t.sim.time > BACK + 20.0);
            if stands && (c.vehicle.position.truncate() - eye).length() < SEEN && !self.done.contains(&c.id) && !self.stops.iter().any(|s| s.car == c.id) {
                self.stops.push(Stop { car: c.id, who: 0, does: Does::Sits, since: now, way: Vec::new() });
            }
        }
        if self.done.len() > 64 {
            self.done.retain(|id| t.sim.index_of.contains_key(id));
        }
        let mut stops = std::mem::take(&mut self.stops);
        stops.retain_mut(|s| {
            let stays = self.one(s, sim, world, t, folk, wears, now);
            if !stays {
                folk.busy.remove(&s.who);
                self.done.insert(s.car);
                own_cars::ask_door(t, s.car, 0, Ask::Shut);
            }
            stays
        });
        self.stops = stops;
    }

    /// False: it is over.
    #[allow(clippy::too_many_arguments)]
    fn one(&self, s: &mut Stop, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic, folk: &mut Folk, wears: &mut Wears, now: f32) -> bool {
        let kerb = -t.sim.net.oncoming_sign() as f64;
        let i = sim.people.iter().position(|p| p.id == s.who);
        let k = t.sim.cars.iter().position(|c| c.id == s.car && c.curb.as_ref().is_some_and(|q| matches!(q.phase, Phase::Parked | Phase::Double)));
        // (the car is gone, or he does not get there: he goes his way on foot, and the car gets its driver back)
        let lost = k.is_none() || (s.does != Does::Sits && i.is_none()) || (!matches!(s.does, Does::Is | Does::Sits) && now - s.since > GIVES_UP);
        let Some(k) = k.filter(|_| !lost) else {
            if let Some(i) = i {
                if let State::Boarding(b) = sim.people[i].state {
                    sim.people[i].position = b.at;
                }
                (sim.people[i].state, sim.people[i].t_state) = (State::Standing, 0.0);
            }
            // (not into one that hangs on a truck's hook: he goes on foot)
            if !t.sim.cars.iter().any(|c| c.id == s.car && c.tow.is_some()) {
                own_cars::sit(t, s.car, 0, Some(own_cars::figure(s.car, 0)));
            }
            return false;
        };
        let own = own_cars::body(t, s.car).is_some();
        let (foot, side, z, spare, until) = {
            let c = &mut t.sim.cars[k];
            let side = car_people::driver_side(c, kerb);
            let spare = c.flat.is_some_and(|f| f.spare);
            let q = c.curb.as_mut().unwrap();
            // (it does not leave without him)
            if s.does != Does::Sits {
                q.until = q.until.max(now + 2.0);
            }
            let until = q.until;
            (car_foot(c, 0.0), side, c.vehicle.position.z, spare, until)
        };
        let seat = own.then_some(0);
        let go = |s: &mut Stop, does: Does| (s.does, s.since) = (does, now);
        match s.does {
            Does::Sits => {
                if own {
                    if own_cars::body(t, s.car).is_some_and(|b| b.open(0) < own_cars::WIDE) {
                        if own_cars::clear_to_open(t, s.car, 0, 3.0) {
                            own_cars::ask_door(t, s.car, 0, Ask::Open);
                        }
                        return now - s.since < 60.0;
                    }
                } else if now - s.since < 1.0 {
                    return true;
                }
                let c = &t.sim.cars[k];
                let at = car_people::stands_at(c, side, seat);
                let away = towards(DVec2::ZERO, foot.right * side);
                let Some(i) = car_people::step_out(sim, world, at.extend(z), away, wears.get(&(s.car, 0)).copied()) else { return false };
                s.who = sim.people[i].id;
                sim.people[i].state = State::Boarding(car_people::boarding(c, side, sim.people[i].position.z, away, true, seat));
                sim.people[i].t_state = 0.0;
                own_cars::sit(t, s.car, 0, None);
                go(s, Does::GetsOut);
            }
            Does::GetsOut | Does::GetsIn => {
                let p = &mut sim.people[i.unwrap()];
                let State::Boarding(b) = p.state else { return s.does == Does::GetsOut };
                if !b.done(p.t_state) {
                    return true;
                }
                if s.does == Does::GetsIn {
                    wears.insert((s.car, 0), car_people::worn_by(p));
                    own_cars::sit(t, s.car, 0, Some(own_cars::figure(s.car, 0)));
                    sim.take_in(s.who);
                    return false;
                }
                p.position = b.at;
                own_cars::ask_door(t, s.car, 0, Ask::Shut);
                // the wheel on the pavement's side, fore or aft; or a few steps off, clear of the car
                let end = if dice(s.car, 135) < 0.5 { 0.62 } else { -0.62 };
                let (off, along) = if spare { (0.42, end) } else { (1.3, 0.2) };
                let to = foot.center + foot.right * (kerb * (foot.half_w + off)) + foot.fwd * (foot.half_len * along);
                s.way = way_round(&foot, p.position.truncate(), to);
                go(s, Does::Goes);
            }
            Does::Goes | Does::Returns => {
                let p = &mut sim.people[i.unwrap()];
                let Some(&to) = s.way.first() else {
                    if s.does == Does::Goes {
                        (p.state, p.vel) = (State::Idle, DVec2::ZERO);
                        go(s, Does::Is);
                    } else {
                        if own && own_cars::body(t, s.car).is_some_and(|b| b.open(0) < own_cars::WIDE) {
                            own_cars::ask_door(t, s.car, 0, Ask::Open);
                            (p.state, p.vel) = (State::Idle, DVec2::ZERO);
                            return true;
                        }
                        p.state = State::Boarding(car_people::boarding(&t.sim.cars[k], side, p.position.z, p.heading, false, seat));
                        p.t_state = 0.0;
                        go(s, Does::GetsIn);
                    }
                    return true;
                };
                if (to - p.position.truncate()).length() < 0.4 {
                    s.way.remove(0);
                } else {
                    (p.state, p.t_state) = (State::Leaving { to: to.extend(p.position.z) }, 0.0);
                    if p.stuck > 1.0 {
                        p.ghost = 1.0;
                    }
                }
            }
            Does::Is => {
                let p = &mut sim.people[i.unwrap()];
                (p.state, p.vel) = (State::Idle, DVec2::ZERO);
                let at = p.position.truncate();
                let wheel = foot.center + foot.fwd * (at - foot.center).dot(foot.fwd);
                p.heading = towards(at, if spare { wheel } else { at + foot.right * -kerb - foot.fwd * 0.6 });
                folk.busy.insert(s.who, if spare { Busy::Wheel } else { Busy::Phone });
                if until - now < BACK {
                    folk.busy.remove(&s.who);
                    s.way = way_round(&foot, at, car_people::stands_at(&t.sim.cars[k], side, seat));
                    go(s, Does::Returns);
                }
            }
        }
        true
    }
}
