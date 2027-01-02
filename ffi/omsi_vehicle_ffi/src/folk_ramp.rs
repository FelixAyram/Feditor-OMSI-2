//! Wheelchairs and the buses' steps: the ramp as the bus's own scripts have it, who lends a hand where there is none, and
//! the hands on the wheels. Part of `folk`.

use super::life::{place_of, walks_on};
use super::*;
use omsi_sim::vehicle::VehicleInstance;

/// Words over their heads (`Event::what` of `SAYS`).
pub const WHO_LIFTS_ME: i32 = 7;
pub const I_PUSH: i32 = 8;

/// Somebody kind comes from no further than this (m), and this long is waited for them (s).
const NEAR_BY: f64 = 30.0;
pub const COMES: f64 = 25.0;
/// The driver who said they put the ramp down has this long for it (s).
pub const DOWN: f64 = 45.0;

/// The ramp of the player's bus: the variables of its scripts that have it in their name, against what they were while
/// the bus drove (or when it was first seen).
#[derive(Default)]
pub struct Ramp {
    slots: Vec<usize>,
    rest: Vec<f32>,
    /// there is one; it is down
    pub has: bool,
    pub out: bool,
}

/// Whether variable `name` (lower case) tells where a ramp is: none of its switches, lamps and sounds.
fn tells(name: &str) -> bool {
    const NOT: [&str; 17] = ["tramp", "switch", "_sw", "sw_", "sound", "snd", "light", "licht", "lamp", "button", "btn", "taster", "trigger", "warn", "timer", "schalter", "lock"];
    (name.contains("ramp") || name.contains("rollstuhllift") || name.contains("wheelchairlift")) && !NOT.iter().any(|n| name.contains(n))
}

impl Ramp {
    /// Another bus.
    pub fn of(v: &VehicleInstance) -> Ramp {
        let slots: Vec<usize> = v.var_index().iter().filter(|(n, _)| tells(n) && v.script_stores(n)).map(|(_, k)| *k as usize).collect();
        let rest = slots.iter().map(|&k| v.state.vars.get(k).copied().unwrap_or(0.0)).collect();
        Ramp { has: !slots.is_empty(), slots, rest, out: false }
    }
    pub fn read(&mut self, v: &VehicleInstance) {
        if self.slots.is_empty() {
            return;
        }
        let is = |k: usize| v.state.vars.get(k).copied().filter(|x| x.is_finite()).unwrap_or(0.0);
        if v.physics.speed.abs() > 1.5 {
            for (r, &k) in self.rest.iter_mut().zip(&self.slots) {
                *r = is(k);
            }
        }
        self.out = self.slots.iter().zip(&self.rest).any(|(&k, r)| (is(k) - r).abs() > 0.6);
    }
}

/// Somebody who pushes a wheelchair in.
pub struct Lift {
    who: u32,
    pub(super) to: u32,
    since: f64,
    there: bool,
}

/// Where the hands are on the wheels: how far round from the top, ahead (rad), and how far off the axle (m).
pub fn stroke(rolled: f32) -> Vec2 {
    let t = (rolled / 0.95).rem_euclid(1.0);
    let ease = |x: f32| x * x * (3.0 - 2.0 * x);
    if t < 0.5 {
        Vec2::new(-0.35 + 1.45 * ease(t * 2.0), 0.285)
    } else {
        // (back over the wheel, off it)
        let k = (t - 0.5) * 2.0;
        Vec2::new(1.1 - 1.45 * ease(k), 0.285 + 0.07 * (k * std::f32::consts::PI).sin())
    }
}

/// The place of it in the figure's own frame.
pub fn on_wheel(side: usize, s: Vec2) -> Vec3 {
    Vec3::new(if side == 0 { -0.33 } else { 0.33 }, -0.08 + s.y * s.x.sin(), 0.29 + s.y * s.x.cos())
}

impl Folk {
    /// Somebody pushes the wheelchair of `id`.
    pub(super) fn is_pushed(&self, id: u32) -> bool {
        self.pushed == Some(id) || self.lifts.iter().any(|h| h.to == id && h.there)
    }
    pub(super) fn pushes(&self, id: u32) -> bool {
        self.lifts.iter().any(|h| h.who == id && h.there)
    }

    /// Who waits for a hand gets one from whoever strolls by: they come, push the wheelchair in and go on.
    pub(super) fn lifting(&mut self, sim: &mut PeopleSim) {
        let now = sim.time;
        let needy: Vec<u32> = self.lives.iter().filter(|(id, l)| matches!(l.wait, Wait::Hand { .. }) && !self.lifts.iter().any(|h| h.to == **id)).map(|(id, _)| *id).collect();
        for to in needy {
            let Some(at) = place_of(sim, to).map(|i| sim.people[i].position) else { continue };
            let who = (0..sim.people.len())
                .filter(|&i| {
                    let q = &sim.people[i];
                    sim.at_leisure(i) && q.age > 14.0 && (q.position - at).length() < NEAR_BY && !self.lifts.iter().any(|h| h.who == q.id) && !self.more.fallen.contains_key(&q.id) && self.lives.get(&q.id).is_none_or(|l| l.kind == Kind::Plain && l.body.is_none())
                })
                .min_by(|&a, &b| (sim.people[a].position - at).length().total_cmp(&(sim.people[b].position - at).length()));
            if let Some(i) = who {
                let id = sim.people[i].id;
                self.lifts.push(Lift { who: id, to, since: now, there: false });
                self.say(SAYS, id, I_PUSH, 0.0, "");
            }
        }
        let mut lifts = std::mem::take(&mut self.lifts);
        lifts.retain_mut(|h| {
            let Some(i) = place_of(sim, h.who) else { return false };
            let chair = place_of(sim, h.to).filter(|&k| sim.people[k].place == Place::Ground && now - h.since < COMES * 2.0);
            let (Some(k), Some(l)) = (chair, self.lives.get_mut(&h.to)) else {
                walks_on(&mut sim.people[i]);
                return false;
            };
            if !h.there && !matches!(l.wait, Wait::Hand { .. }) || self.more.fallen.contains_key(&h.who) {
                walks_on(&mut sim.people[i]);
                return false;
            }
            let chair = sim.people[k].heading;
            let c = chair.to_radians();
            let behind = sim.people[k].position - DVec2::new(c.sin(), c.cos()).extend(0.0) * 0.75;
            let q = &mut sim.people[i];
            let d = (behind - q.position).truncate();
            if h.there {
                // (hands on the handles, right behind it)
                q.state = State::Idle;
                q.vel = d.clamp_length_max(1.0);
                q.position = behind;
                q.heading = chair;
            } else if d.length() > 0.5 {
                q.pace = q.pace.max(1.7);
                q.state = State::Leaving { to: behind };
                q.t_state = 0.0;
                if q.stuck > 1.0 {
                    q.ghost = 1.0;
                }
            } else {
                h.there = true;
                l.wait = Wait::No;
            }
            true
        });
        self.lifts = lifts;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_ramp_is_told_from_its_switches() {
        assert!(["rampe", "door_ramp_pos", "klapprampe_aus"].iter().all(|n| tells(n)));
        assert!(!["cp_rampe_sw", "rampe_taster", "trampolin", "snd_ramp", "door_1", "rampe_lampe"].iter().any(|n| tells(n)));
    }

    #[test]
    fn the_hands_go_round_with_the_wheel_without_a_jump() {
        let mut was = on_wheel(1, stroke(0.0));
        for k in 1..400 {
            let p = on_wheel(1, stroke(k as f32 * 0.005));
            assert!((p - was).length() < 0.03, "{k}: {was} {p}");
            assert!(p.z > 0.35 && p.y.abs() < 0.3);
            was = p;
        }
    }
}
