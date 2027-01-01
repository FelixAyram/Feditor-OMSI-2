//! Who sits at the wheel: the five traits every driver has (`crate::traits`, the same list as the people on foot) in the
//! numbers openOMSI's planner drives by, and how long waiting gets on their nerves. Part of `traffic`.
//!
//! - patience: how long he gives way before he takes his turn, how soon he sounds his horn;
//! - hurry: how fast he goes, how hard he sets off, whether he goes over on amber;
//! - kindness: whom he lets go first, the room he leaves;
//! - attention: how fast he reacts, from how far off he sees an open door;
//! - boldness: the gap he takes at a crossing, how close he drives up, how fast he goes round a bend.

use std::collections::HashMap;

use omsi_sim::ai_traffic::curb::Character;
use omsi_sim::ai_traffic::model::AiCar;
use omsi_sim::traffic::AiState;

use super::routines::{Trip, in_rain, today};
use super::{OoTraffic, with_t};
use crate::traits::{Traits, between};

/// Seconds between two looks at how somebody feels.
const LOOK: f32 = 0.5;

/// What a driver's nerves are laid on: his own numbers, and how fed up he is (0..1).
#[derive(Debug, Clone, Copy)]
struct Nerves {
    fed_up: f32,
    headway: f32,
    accept_gap: f32,
    honk: f32,
    desire: f32,
    /// the rain his numbers are for
    rain: f32,
}

#[derive(Default)]
pub struct Drivers {
    nerves: HashMap<u64, Nerves>,
    next: f32,
}

/// What sort he is for those who only tell three apart (who gives way nose to nose, how soon he toots).
pub fn nature(t: &Traits) -> Character {
    if (t.hurry + t.boldness + (1.0 - t.kindness)) / 3.0 > 0.66 {
        Character::Rough
    } else if t.kindness > 0.68 {
        Character::Kind
    } else {
        Character::Usual
    }
}

/// `v` times `lo` for a trait of 0, itself for one of 0.5, times `hi` for 1.
fn by(v: &mut f32, t: f32, lo: f32, hi: f32) {
    *v *= if t < 0.5 { between(lo, 1.0, t * 2.0) } else { between(1.0, hi, t * 2.0 - 1.0) };
}

/// The planner's numbers bent by who he is, after the mood of the traffic (`curb::temper`). A `heavy` one and a bus's
/// driver by half: they are at work.
pub fn shape(st: &mut AiState, t: &Traits, work: bool) {
    let calm = |v: f32| if work { 0.5 + (v - 0.5) * 0.5 } else { v };
    let (patience, hurry, kindness, attention, boldness) = (calm(t.patience), calm(t.hurry), calm(t.kindness), calm(t.attention), calm(t.boldness));
    by(&mut st.min_gap, boldness, 1.25, 0.75);
    by(&mut st.min_gap, kindness, 0.92, 1.15);
    by(&mut st.headway, (hurry + boldness) * 0.5, 1.45, 0.62);
    st.headway = st.headway.clamp(0.6, 2.9);
    by(&mut st.desire, hurry, 0.86, 1.16);
    st.desire = st.desire.clamp(0.68, 1.45);
    by(&mut st.accel, hurry, 0.8, 1.35);
    by(&mut st.decel, boldness, 0.88, 1.2);
    by(&mut st.accept_gap, boldness, 1.4, 0.68);
    by(&mut st.accept_gap, kindness, 0.92, 1.12);
    st.accept_gap = st.accept_gap.clamp(1.6, 8.0);
    by(&mut st.lat_accel, boldness, 0.86, 1.15);
    by(&mut st.reaction, attention, 1.6, 0.6);
    st.reaction = st.reaction.clamp(0.15, 1.7);
    by(&mut st.amber_factor, hurry, 0.3, 1.8);
    by(&mut st.honk_factor, patience, 0.35, 2.2);
    st.honk_factor = st.honk_factor.max(0.2);
}

/// Seconds he gives way before he takes his turn, and how many others he lets go first at the most.
pub fn gives_way(t: &Traits) -> (f32, u8) {
    (between(2.5, 8.0, t.patience * 0.7 + t.kindness * 0.3), 1 + (t.kindness * 2.99) as u8)
}

/// How fed up he is `dt` seconds on: held up by the others, rolling, or waiting at a light (that is nobody's fault).
pub fn fed_up(was: f32, t: &Traits, held: bool, rolling: bool, dt: f32) -> f32 {
    let v = if held {
        was + dt / between(12.0, 70.0, t.patience)
    } else if rolling {
        was - dt / between(60.0, 20.0, t.patience)
    } else {
        was
    };
    v.clamp(0.0, 1.0)
}

/// Somebody new at the wheel, or the mood of the traffic was changed and his numbers were set anew. (A bus's driver's and
/// a rider's are not, then: they keep theirs.)
/// `trip`: what he is out for, `rain`: how hard it rains.
pub fn meet(d: &mut Drivers, c: &mut AiCar, trip: Option<&Trip>, rain: f32) {
    let t = today(Traits::driver(c.seed), trip);
    c.nature = nature(&t);
    c.care = t.attention;
    if (c.is_bus() || c.rider.is_some()) && d.nerves.contains_key(&c.id) {
        return;
    }
    if c.rider.is_some() {
        // (a rider's way of riding is his rush's: `two_wheels`)
        by(&mut c.state.reaction, t.attention, 1.4, 0.7);
        by(&mut c.state.honk_factor, t.patience, 0.5, 2.0);
    } else {
        let heavy = c.is_bus() || c.vehicle.ty.def.mass > 6.0;
        shape(&mut c.state, &t, heavy);
    }
    let n = Nerves { fed_up: 0.0, headway: c.state.headway, accept_gap: c.state.accept_gap, honk: c.state.honk_factor, desire: c.state.desire, rain };
    d.nerves.insert(c.id, n);
    if c.rider.is_none() && !c.is_bus() {
        feel(c, &n);
    }
}

/// His numbers as they are now: by how fed up he is and by the rain.
fn feel(c: &mut AiCar, n: &Nerves) {
    let (slower, further) = in_rain(n.rain);
    c.state.headway = n.headway * (1.0 - 0.25 * n.fed_up) * further;
    c.state.accept_gap = (n.accept_gap * (1.0 - 0.35 * n.fed_up)).max(1.5) * (1.0 + 0.2 * n.rain);
    c.state.honk_factor = (n.honk * (1.0 - 0.5 * n.fed_up)).max(0.2);
    c.state.desire = n.desire * slower;
}

/// Twice a second: who has been held up for long drives up closer, takes a smaller gap and is sooner at the horn, and
/// calms down again on the move.
pub fn nerves(t: &mut OoTraffic, dt: f32) {
    let rain = t.routines.rain;
    let d = &mut t.drivers;
    d.next -= dt;
    if d.next > 0.0 {
        return;
    }
    let span = LOOK - d.next.max(-LOOK);
    d.next = LOOK;
    if d.nerves.len() > t.sim.cars.len() * 2 + 64 {
        let on: std::collections::HashSet<u64> = t.sim.cars.iter().map(|c| c.id).collect();
        d.nerves.retain(|id, _| on.contains(id));
    }
    for c in &mut t.sim.cars {
        if c.at_curb() || c.is_bus() || c.rider.is_some() {
            continue;
        }
        let Some(n) = d.nerves.get_mut(&c.id) else { continue };
        let v = c.vehicle.physics.speed.abs();
        let now = fed_up(n.fed_up, &Traits::driver(c.seed), v < 1.0 && !c.light_hold && !c.why.0.is_empty(), v > 4.0, span);
        if now == n.fed_up && (rain - n.rain).abs() < 0.02 {
            continue;
        }
        (n.fed_up, n.rain) = (now, rain);
        let n = *n;
        feel(c, &n);
    }
}

/// Who drives vehicle `id`, for the editor's window: patience, hurry, kindness, attention, boldness and how fed up he
/// is, 0..1 each. 0: it is not there, or nobody drives it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_car_driver(t: *mut OoTraffic, id: u64, out6: *mut f32) -> i32 {
    if out6.is_null() {
        return 0;
    }
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id && !c.is_rail()) else { return 0 };
        let w = today(Traits::driver(c.seed), t.routines.trip(id));
        let v = [w.patience, w.hurry, w.kindness, w.attention, w.boldness, t.drivers.nerves.get(&id).map_or(0.0, |n| n.fed_up)];
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out6, 6) };
        1
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn numbers(t: Traits, work: bool) -> AiState {
        let mut st = AiState::new(0, 0.0, 1);
        shape(&mut st, &t, work);
        st
    }

    #[test]
    fn nobody_in_particular_drives_as_before() {
        let (a, b) = (AiState::new(0, 0.0, 1), numbers(Traits::default(), false));
        for (x, y) in [(a.min_gap, b.min_gap), (a.headway, b.headway), (a.desire, b.desire), (a.accel, b.accel), (a.accept_gap, b.accept_gap), (a.reaction, b.reaction), (a.honk_factor, b.honk_factor)] {
            assert!((x - y).abs() < 1e-5, "{x} {y}");
        }
        assert_eq!(nature(&Traits::default()), Character::Usual);
    }

    #[test]
    fn each_trait_tells_in_the_driving() {
        let of = |f: fn(&mut Traits, f32), v: f32| {
            let mut t = Traits::default();
            f(&mut t, v);
            numbers(t, false)
        };
        let both = |f: fn(&mut Traits, f32)| (of(f, 0.0), of(f, 1.0));
        let (a, b) = both(|t, v| t.patience = v);
        assert!(b.honk_factor > a.honk_factor * 3.0);
        let (a, b) = both(|t, v| t.hurry = v);
        assert!(b.desire > a.desire * 1.2 && b.accel > a.accel && b.headway < a.headway && b.amber_factor > a.amber_factor);
        let (a, b) = both(|t, v| t.kindness = v);
        assert!(b.min_gap > a.min_gap && b.accept_gap > a.accept_gap);
        let (a, b) = both(|t, v| t.attention = v);
        assert!(b.reaction < a.reaction * 0.5);
        let (a, b) = both(|t, v| t.boldness = v);
        assert!(b.accept_gap < a.accept_gap && b.min_gap < a.min_gap && b.lat_accel > a.lat_accel);
    }

    #[test]
    fn always_within_what_the_planner_can_drive() {
        let mut kinds = [0; 3];
        for id in 0..20_000 {
            let t = Traits::driver(id);
            let (st, bus) = (numbers(t, false), numbers(t, true));
            assert!((0.6..=2.9).contains(&st.headway) && (0.15..=1.7).contains(&st.reaction) && (0.68..=1.45).contains(&st.desire));
            assert!(st.min_gap > 0.9 && st.accept_gap >= 1.6);
            assert!((bus.desire - 1.0).abs() <= (st.desire - 1.0).abs() + 1e-5, "at work he keeps himself in hand");
            let (secs, others) = gives_way(&t);
            assert!((2.5..=8.0).contains(&secs) && (1..=3).contains(&others));
            kinds[match nature(&t) {
                Character::Rough => 0,
                Character::Usual => 1,
                Character::Kind => 2,
            }] += 1;
        }
        assert!(kinds[0] > 1000 && kinds[2] > 1000 && kinds[1] > 8000, "{kinds:?}");
    }

    #[test]
    fn waiting_gets_on_his_nerves_and_driving_calms_him() {
        let (hot, cool) = (Traits { patience: 0.0, ..Default::default() }, Traits { patience: 1.0, ..Default::default() });
        let wait = |t: &Traits| (0..40).fold(0.0, |v, _| fed_up(v, t, true, false, 0.5));
        assert!(wait(&hot) == 1.0 && wait(&cool) < 0.35);
        // (a red light is nobody's fault)
        assert_eq!(fed_up(0.4, &hot, false, false, 5.0), 0.4);
        assert!(fed_up(0.4, &cool, false, true, 5.0) < fed_up(0.4, &hot, false, true, 5.0));
    }
}
