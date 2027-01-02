//! What each driver is out for, by the hour of the day: to work, home, to school, shopping, delivering, out for the
//! evening, looking for a fare. It tells in where he drives (towards a goal, `AiState::heading_for`), when he looks for
//! a place to park (once he is there), how long he stays, and in how much of a hurry he is. And rain: everybody drives
//! slower and keeps further back. Part of `traffic`.

use std::collections::HashMap;

use glam::DVec2;
use omsi_sim::ai_traffic::curb::{Phase, dice};
use omsi_sim::ai_traffic::model::AiCar;

use super::{OoTraffic, next_rng, with_t};
use crate::traits::{Traits, between};

/// Seconds between two looks at who has got where.
const LOOK: f32 = 0.5;
/// He is there this near to his goal (m), and looks for a place no matter where after so many seconds on the way.
const THERE: f64 = 130.0;
const LONG_WAY: f32 = 120.0;
/// Nothing free there for this long: he has something else to do (s).
const NO_PLACE: f32 = 90.0;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[repr(i32)]
pub enum Errand {
    Work = 1,
    Home = 2,
    School = 3,
    Shopping = 4,
    Delivery = 5,
    Fare = 6,
    Out = 7,
}

/// What sort of vehicle it is, as far as that says what it is out for.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Car,
    Taxi,
    Van,
}

#[derive(Clone, Copy, Debug)]
pub struct Trip {
    pub errand: Errand,
    pub late: bool,
    goal: Option<DVec2>,
    since: f32,
    there: Option<f32>,
    parked: bool,
}

#[derive(Default)]
pub struct Routines {
    trips: HashMap<u64, Trip>,
    next: f32,
    /// 0 dry .. 1 pouring
    pub rain: f32,
}

/// 1 from hour `a` to `b` (past midnight too), fading out within `soft` hours on either side.
fn within(h: f32, a: f32, b: f32, soft: f32) -> f32 {
    let half = (b - a).rem_euclid(24.0) * 0.5;
    let off = ((h - (a + half) + 12.0).rem_euclid(24.0) - 12.0).abs();
    (1.0 - (off - half) / soft).clamp(0.0, 1.0)
}

/// How many are out for each thing at hour `h`, against one another.
fn weights(h: f32) -> [(Errand, f32); 5] {
    [
        (Errand::Work, 0.06 + within(h, 6.5, 9.0, 1.0) + 0.3 * within(h, 13.0, 14.5, 0.8) + 0.25 * within(h, 21.0, 22.0, 0.7)),
        (Errand::Home, 0.12 + within(h, 17.0, 20.0, 1.2) + 0.3 * within(h, 12.0, 14.0, 0.7) + 0.5 * within(h, 22.0, 4.0, 1.0)),
        (Errand::School, 0.4 * within(h, 7.3, 8.3, 0.4) + 0.3 * within(h, 12.0, 13.2, 0.4) + 0.4 * within(h, 16.0, 17.2, 0.4)),
        (Errand::Shopping, 0.6 * within(h, 9.5, 20.0, 1.0)),
        (Errand::Out, 0.08 + 0.5 * within(h, 20.0, 1.5, 1.5)),
    ]
}

/// What somebody is out for at hour `h`; `x` 0..1 is his throw.
pub fn errand(kind: Kind, h: f32, x: f32) -> Errand {
    match kind {
        Kind::Taxi => return Errand::Fare,
        Kind::Van => return Errand::Delivery,
        Kind::Car => {}
    }
    let w = weights(h);
    let mut left = x.clamp(0.0, 1.0) * w.iter().map(|w| w.1).sum::<f32>();
    for (e, k) in w {
        if left < k {
            return e;
        }
        left -= k;
    }
    Errand::Home
}

/// Who he is today: late for work or school in more of a hurry, with the evening before him in less.
pub fn today(mut t: Traits, trip: Option<&Trip>) -> Traits {
    let Some(trip) = trip else { return t };
    let more = match trip.errand {
        Errand::Work | Errand::School if trip.late => 0.3,
        Errand::Delivery => 0.12,
        Errand::Shopping | Errand::Out => -0.12,
        _ => 0.0,
    };
    t.hurry = (t.hurry + more).clamp(0.0, 1.0);
    t
}

/// Seconds he stays where he has parked. (Nobody works for ten minutes: but a kerb where all stood for hours would
/// be a kerb where nothing happens.)
fn stays(e: Errand, x: f32) -> f32 {
    let (lo, hi) = match e {
        Errand::School => (20.0, 60.0),
        Errand::Delivery => (25.0, 80.0),
        Errand::Fare => (30.0, 120.0),
        Errand::Shopping => (70.0, 220.0),
        Errand::Out => (120.0, 280.0),
        Errand::Work | Errand::Home => (160.0, 380.0),
    };
    between(lo, hi, x)
}

fn kind(c: &AiCar) -> Kind {
    let m = c.vehicle.ty.def.mass;
    // (tonnes; a few files give kilograms)
    let tonnes = if m > 100.0 { m / 1000.0 } else { m };
    match c.state.veh_type {
        1 => Kind::Taxi,
        3 => Kind::Van,
        _ if tonnes > 2.4 => Kind::Van,
        _ => Kind::Car,
    }
}

/// Is it one that has somewhere to go of its own? (Not a bus, a train, a rider or a siren.)
fn has_way(c: &AiCar) -> bool {
    !c.is_bus() && !c.is_rail() && c.rider.is_none() && !c.on_call && c.state.route.is_empty()
}

/// Somebody new at the wheel: what he is out for. Who has a trip keeps it.
pub fn meet(r: &mut Routines, c: &AiCar, hour: f32, now: f32) {
    if has_way(c) && !r.trips.contains_key(&c.id) {
        let e = errand(kind(c), hour, dice(c.seed, 121));
        r.trips.insert(c.id, Trip { errand: e, late: dice(c.seed, 122) < 0.35, goal: None, since: now, there: None, parked: false });
    }
}

impl Routines {
    pub fn trip(&self, id: u64) -> Option<&Trip> {
        self.trips.get(&id)
    }
}

/// A place to go to, `x` and `y` 0..1 two throws: rather on ahead than back, `far` for one who drives on past here.
fn goal(at: DVec2, heading_deg: f64, far: bool, x: f32, y: f32) -> DVec2 {
    // (up to 110 degrees to either side, most of them well ahead)
    let side = (x as f64 * 2.0 - 1.0) * if far { 50.0 } else { 110.0 };
    let h = (heading_deg + side).to_radians();
    let d = if far { 2500.0 } else { 250.0 + 650.0 * y as f64 };
    at + DVec2::new(h.sin(), h.cos()) * d
}

/// Twice a second: goals for those without one, a place to park for who has got there, and what next for who leaves.
pub fn step(t: &mut OoTraffic, dt: f32) {
    t.routines.next -= dt;
    if t.routines.next > 0.0 {
        return;
    }
    t.routines.next = LOOK;
    let (now, hour, park) = (t.sim.time, (t.sim.day_time / 3600.0) as f32, t.sim.curbside.behaviour.park);
    if t.routines.trips.len() > t.sim.cars.len() * 2 + 64 {
        let on: std::collections::HashSet<u64> = t.sim.cars.iter().map(|c| c.id).collect();
        t.routines.trips.retain(|id, _| on.contains(id));
    }
    for c in &mut t.sim.cars {
        let Some(trip) = t.routines.trips.get_mut(&c.id) else { continue };
        if !has_way(c) {
            // (sent out with its siren on: it goes where it is called)
            c.state.heading_for = None;
            continue;
        }
        let mut throw = || (next_rng(&mut t.rng) % 1_000_000) as f32 / 1_000_000.0;
        if let Some(k) = &c.curb {
            // (one that stopped for a flat tyre has not got there)
            trip.parked |= k.phase == Phase::Parked && c.flat.is_none();
            continue;
        }
        if trip.parked {
            // back at the wheel, and on to the next thing
            *trip = Trip { errand: errand(kind(c), hour, throw()), late: false, goal: None, since: now, there: None, parked: false };
        }
        let at = c.vehicle.position.truncate();
        // (the same throw as `curb_look` makes: one who never parks here is on his way through)
        let parks = dice(c.id, 21) < park;
        if trip.there.is_some_and(|s| now - s > NO_PLACE) {
            (trip.goal, trip.there) = (None, None);
        }
        let to = match trip.goal {
            Some(g) => g,
            None => {
                let g = goal(at, c.vehicle.heading, !parks, throw(), throw());
                (trip.goal, trip.since) = (Some(g), now);
                g
            }
        };
        if (to - at).length() < THERE || (parks && now - trip.since > LONG_WAY) {
            if parks {
                trip.there.get_or_insert(now);
            } else {
                trip.goal = None;
            }
        }
        c.state.heading_for = Some(to);
        c.arrived = Some(trip.there.is_some());
        c.stays_for = Some(stays(trip.errand, dice(c.id, 43)));
    }
}

/// How much slower everybody drives, and how much further back he keeps, in rain of 0..1.
pub fn in_rain(rain: f32) -> (f32, f32) {
    let r = rain.clamp(0.0, 1.0);
    (1.0 - 0.18 * r, 1.0 + 0.45 * r)
}

/// Where deep water lies on the streets: `n` times x, y, the height of its surface and how deep it is (m). Instead of
/// those of the last call; none: it has run off.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_deep(t: *mut OoTraffic, spots: *const f32, n: usize) {
    with_t(t, (), |t| {
        t.sim.deep.clear();
        if !spots.is_null() {
            let all = unsafe { std::slice::from_raw_parts(spots, n.min(4096) * 4) };
            t.sim.deep.extend(all.chunks_exact(4).filter(|q| q.iter().all(|v| v.is_finite())).map(|q| omsi_sim::ai_traffic::deep::Deep { at: glam::DVec3::new(q[0] as f64, q[1] as f64, q[2] as f64), depth: q[3] }));
        }
    })
}

/// How hard it rains: 0 dry .. 1 pouring.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_rain(t: *mut OoTraffic, rain: f32) {
    with_t(t, (), |t| t.routines.rain = if rain.is_finite() { rain.clamp(0.0, 1.0) } else { 0.0 })
}

/// What the driver of vehicle `id` is out for, for the editor's window (`Errand`); 0: nothing of his own. `out2` (may be
/// null): whether he is late, and whether he has got there.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_errand(t: *mut OoTraffic, id: u64, out2: *mut i32) -> i32 {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return 0 };
        let flat = super::flats::state(c);
        if flat != 0 || !has_way(c) {
            if !out2.is_null() {
                unsafe { std::ptr::write_bytes(out2, 0, 2) };
            }
            return flat;
        }
        let Some(trip) = t.routines.trip(c.id) else { return 0 };
        if !out2.is_null() {
            let v = [(trip.late && matches!(trip.errand, Errand::Work | Errand::School)) as i32, (trip.there.is_some() || c.parks_now() || trip.parked) as i32];
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out2, 2) };
        }
        trip.errand as i32
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn share(h: f32, e: Errand) -> f32 {
        (0..1000).filter(|k| errand(Kind::Car, h, *k as f32 / 1000.0) == e).count() as f32 / 1000.0
    }

    #[test]
    fn the_hour_says_what_most_are_out_for() {
        assert!(share(7.5, Errand::Work) > 0.45 && share(18.5, Errand::Home) > 0.45);
        assert!(share(7.8, Errand::School) > 0.1 && share(3.0, Errand::School) == 0.0);
        assert!(share(11.0, Errand::Shopping) > 0.4 && share(3.0, Errand::Shopping) == 0.0);
        assert!(share(23.0, Errand::Out) > 0.3 && share(23.0, Errand::Work) < 0.15);
        for h in 0..24 {
            assert_eq!(errand(Kind::Taxi, h as f32, 0.5), Errand::Fare);
            assert_eq!(errand(Kind::Van, h as f32, 0.5), Errand::Delivery);
        }
    }

    #[test]
    fn midnight_is_no_edge() {
        assert_eq!(within(23.9, 22.0, 4.0, 1.0), 1.0);
        assert_eq!(within(0.1, 22.0, 4.0, 1.0), 1.0);
        assert_eq!(within(12.0, 22.0, 4.0, 1.0), 0.0);
        assert!((within(21.5, 22.0, 4.0, 1.0) - 0.5).abs() < 1e-4);
    }

    #[test]
    fn late_for_work_is_in_a_hurry() {
        let trip = |errand, late| Trip { errand, late, goal: None, since: 0.0, there: None, parked: false };
        let h = |t: Option<Trip>| today(Traits::default(), t.as_ref()).hurry;
        assert_eq!(h(None), 0.5);
        assert!(h(Some(trip(Errand::Work, true))) > h(Some(trip(Errand::Work, false))));
        assert!(h(Some(trip(Errand::Out, true))) < 0.5);
    }

    #[test]
    fn goals_lie_ahead_and_in_reach() {
        for k in 0..100 {
            let x = k as f32 / 100.0;
            let g = goal(DVec2::ZERO, 90.0, false, x, x);
            assert!((249.0..901.0).contains(&g.length()));
            let f = goal(DVec2::ZERO, 90.0, true, x, x);
            assert!(f.x > 1500.0, "who drives through goes on eastwards: {f:?}");
        }
    }

    #[test]
    fn rain_slows_and_spaces_them() {
        assert_eq!(in_rain(0.0), (1.0, 1.0));
        let (v, gap) = in_rain(1.0);
        assert!(v < 0.9 && gap > 1.3 && in_rain(9.0) == (v, gap));
    }
}
