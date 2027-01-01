//! The mates of a refuse lorry (the editor's story): they ride on its rear steps, get down, walk where they are told with
//! or without a bin in their hands, and climb up again. The editor says where, from its own thread at any moment
//! (`Ask`); the people's step does it. They are nobody else's: the crowd, the traffic and the stops leave them alone
//! (`remote`, openOMSI's word for somebody moved from outside).

use glam::{DVec2, DVec3, Vec3};
use omsi_sim::ai_traffic::model::Footprint;
use omsi_sim::people::car_doors::way_round;
use omsi_sim::people::{Place, PeopleSim, PlayerBusView, State, World};

pub const MOST: usize = 4;
/// Up on the step, or down from it (s).
const CLIMBS: f64 = 0.7;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Ask {
    /// Off, for good.
    Leave,
    /// Walk to that point of the map and look `heading` there (degrees), at so many m/s.
    Go(DVec3, f64, f64),
    /// Stand on the player's vehicle at that point of its frame, looking `heading` in it.
    Ride(Vec3, f64),
}

/// Where they are with it, for the editor.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(i32)]
pub enum At {
    #[default]
    None = 0,
    There = 1,
    Walks = 2,
    Rides = 3,
}

#[derive(Default)]
pub struct Mate {
    pub who: u32,
    pub at: At,
    ask: Option<Ask>,
    way: Vec<DVec2>,
    /// From where they climb, since when.
    from: DVec3,
    since: f64,
    /// Both hands before them.
    pub hands: bool,
}

#[derive(Default)]
pub struct Crew {
    pub mates: [Mate; MOST],
}

fn foot_of(b: &PlayerBusView) -> Footprint {
    let bb = b.bounding_box.unwrap_or([2.5, 9.0, 3.4, 0.0, 0.0, 1.7]);
    let h = b.heading.to_radians();
    let (fwd, right) = (DVec2::new(h.sin(), h.cos()), DVec2::new(h.cos(), -h.sin()));
    let center = b.position.truncate() + fwd * bb[4] as f64 + right * bb[3] as f64;
    Footprint { car: 0, center, fwd, right, half_len: bb[1] as f64 * 0.5, half_w: bb[0] as f64 * 0.5, speed: b.speed, z: b.position.z }
}

fn on_board(b: &PlayerBusView, p: Vec3) -> DVec3 {
    b.position + b.rot.transform_vector3(p).as_dvec3()
}

fn towards(d: DVec2) -> f64 {
    d.x.atan2(d.y).to_degrees()
}

fn turn(is: f64, to: f64, most: f64) -> f64 {
    is + ((to - is + 540.0).rem_euclid(360.0) - 180.0).clamp(-most, most)
}

impl Crew {
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, bus: Option<&PlayerBusView>, dt: f64, asks: &[(usize, Ask, bool)]) {
        for &(k, ask, hands) in asks {
            let Some(m) = self.mates.get_mut(k) else { continue };
            m.hands = hands;
            if m.ask == Some(ask) {
                continue;
            }
            if ask == Ask::Leave {
                m.leave(sim);
                continue;
            }
            m.ask = Some(ask);
            m.way.clear();
            m.since = sim.time;
            if let Some(q) = sim.people.iter().find(|q| q.id == m.who && m.who != 0) {
                m.from = q.position;
                m.at = At::Walks;
            }
        }
        for m in &mut self.mates {
            m.step(sim, world, bus, dt);
        }
    }

    /// Who rides, where on the vehicle and which way they look there.
    pub fn riders(&self, now: f64) -> Vec<(u32, Vec3, f64)> {
        let up = |m: &&Mate| m.at == At::Rides && now - m.since >= CLIMBS;
        self.mates.iter().filter(up).filter_map(|m| if let Some(Ask::Ride(p, h)) = m.ask { Some((m.who, p, h)) } else { None }).collect()
    }

    pub fn of(&self, id: u32) -> Option<&Mate> {
        self.mates.iter().find(|m| m.who == id && id != 0)
    }
}

impl Mate {
    fn leave(&mut self, sim: &mut PeopleSim) {
        if let Some(p) = sim.people.iter_mut().find(|q| q.id == self.who && self.who != 0) {
            // (one of the passers-by from now on)
            p.remote = false;
            p.vel = DVec2::ZERO;
            p.state = State::Standing;
            p.t_state = 0.0;
        }
        *self = Self::default();
    }

    fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, bus: Option<&PlayerBusView>, dt: f64) {
        let Some(ask) = self.ask else { return };
        let mut i = sim.people.iter().position(|q| q.id == self.who && self.who != 0);
        if i.is_none() {
            // (new, or the map was read again under them)
            let (at, h) = match ask {
                Ask::Go(p, h, _) => (p, h),
                Ask::Ride(p, h) => match bus {
                    Some(b) => (on_board(b, p), b.heading + h),
                    None => return,
                },
                Ask::Leave => return,
            };
            i = sim.spawn_as(world, at, h, State::Idle, None);
            let Some(i) = i else {
                self.at = At::None;
                return;
            };
            self.who = sim.people[i].id;
            self.at = if matches!(ask, Ask::Ride(..)) { At::Rides } else { At::There };
            self.since = sim.time - CLIMBS;
        }
        let Some(i) = i else { return };
        let now = sim.time;
        let p = &mut sim.people[i];
        (p.remote, p.state, p.place) = (true, State::Idle, Place::Ground);
        match ask {
            Ask::Ride(local, h) => {
                let Some(b) = bus else {
                    p.vel = DVec2::ZERO;
                    return;
                };
                let to = on_board(b, local);
                if self.at != At::Rides {
                    // to the foot of the step, half a metre behind it
                    let behind = on_board(b, local - Vec3::Y * 0.5).truncate();
                    if !self.walk(sim, i, world, Some(b), behind, 1.7, dt) {
                        return;
                    }
                    self.at = At::Rides;
                    (self.since, self.from) = (now, sim.people[i].position);
                }
                let p = &mut sim.people[i];
                let f = ((now - self.since) / CLIMBS).clamp(0.0, 1.0);
                p.position = if f < 1.0 { self.from.lerp(to, f * f * (3.0 - 2.0 * f)) } else { to };
                p.heading = turn(p.heading, b.heading + h, if f < 1.0 { 360.0 * dt } else { 360.0 });
                p.vel = DVec2::ZERO;
            }
            Ask::Go(to, h, pace) => {
                if self.at == At::There && (p.position - to).truncate().length() > 0.35 {
                    self.at = At::Walks;
                }
                if self.at == At::There || self.walk(sim, i, world, bus, to.truncate(), pace, dt) {
                    self.at = At::There;
                    let p = &mut sim.people[i];
                    p.vel = DVec2::ZERO;
                    p.heading = turn(p.heading, h, 300.0 * dt);
                }
            }
            Ask::Leave => {}
        }
    }

    /// A step of the way to `to`, round the vehicle; true: there.
    #[allow(clippy::too_many_arguments)]
    fn walk(&mut self, sim: &mut PeopleSim, i: usize, world: &dyn World, bus: Option<&PlayerBusView>, to: DVec2, pace: f64, dt: f64) -> bool {
        let p = &mut sim.people[i];
        let here = p.position.truncate();
        if self.way.last().is_none_or(|l| (*l - to).length() > 0.3) {
            // (a hair narrower than it is: the steps and the comb are right at its end)
            self.way = bus.map_or_else(
                || vec![to],
                |b| {
                    let mut f = foot_of(b);
                    f.half_len -= 0.4;
                    way_round(&f, here, to)
                },
            );
        }
        while self.way.first().is_some_and(|q| (*q - here).length() < if self.way.len() > 1 { 0.35 } else { 0.06 }) {
            self.way.remove(0);
        }
        let Some(&next) = self.way.first() else {
            self.way.push(to);
            p.vel = DVec2::ZERO;
            return true;
        };
        let d = next - here;
        let speed = pace.min(d.length() / dt.max(0.001)).min(if self.way.len() > 1 { pace } else { 0.4 + d.length() * 2.5 });
        // (they turn first and walk then)
        let off = ((towards(d) - p.heading + 540.0).rem_euclid(360.0) - 180.0).abs();
        p.heading = turn(p.heading, towards(d), 420.0 * dt);
        let speed = speed * (1.0 - (off - 25.0).clamp(0.0, 65.0) / 65.0);
        p.vel = d.normalize_or_zero() * speed;
        let at = here + p.vel * dt;
        let z = world.walk_height_near(at.x, at.y, p.position.z).unwrap_or(p.position.z);
        p.position = at.extend(p.position.z + (z - p.position.z) * (dt * 12.0).min(1.0));
        false
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn turns_the_short_way() {
        assert!((turn(350.0, 10.0, 5.0) - 355.0).abs() < 1e-9);
        assert!((turn(10.0, 350.0, 5.0) - 5.0).abs() < 1e-9);
        assert!((turn(0.0, 3.0, 90.0) - 3.0).abs() < 1e-9);
        assert!((towards(DVec2::new(1.0, 0.0)) - 90.0).abs() < 1e-9);
    }
}
