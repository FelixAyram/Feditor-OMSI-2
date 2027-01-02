//! Rats: a few, at night, about the bins and containers. Out of hiding, a dash, a stop to sniff, and back at once when
//! anybody comes.

use super::{Around, Dice, OoWildThing, at, place, shape::Shape};
use glam::{Vec2, Vec3};

const MOST: usize = 6;
const SEEN: f32 = 48.0;

struct Rat {
    /// the bin it lives under
    home: Vec3,
    pos: Vec3,
    to: Vec2,
    heading: f32,
    run: f32,
    /// hidden or still for so long yet (s)
    hides: f32,
    waits: f32,
    trips: i32,
    flees: bool,
}

#[derive(Default)]
pub struct Rats {
    all: Vec<Rat>,
    next: f32,
    dice: Option<Dice>,
}

pub fn night(hour: f32) -> bool {
    !(5.5..21.5).contains(&hour)
}

impl Rats {
    pub fn clear(&mut self) {
        self.all.clear();
    }

    pub fn step(&mut self, a: &Around) {
        let dt = a.view.dt.clamp(0.0, 0.1);
        let eye = a.eye.truncate();
        let bins = || a.places.iter().filter(|p| p.kind == place::BIN);
        self.all.retain(|r| r.home.truncate().distance(eye) < SEEN + 15.0 && (!night(a.view.hour) || bins().any(|b| r.home.truncate().distance(Vec2::new(b.x, b.y)) < 1.0)));
        if dt <= 0.0 {
            return;
        }
        let mut dice = self.dice.take().unwrap_or(Dice::new(11));
        self.next -= dt;
        if self.next <= 0.0 {
            self.next = 1.0;
            if night(a.view.hour) && self.all.len() < MOST {
                let near: Vec<_> = bins().filter(|b| eye.distance(Vec2::new(b.x, b.y)) < SEEN).collect();
                if !near.is_empty() {
                    let b = near[dice.below(near.len())];
                    let home = Vec3::new(b.x, b.y, b.z);
                    // (one in three bins has any, and two at the most)
                    if (b.id.wrapping_mul(0x9E37_79B9) >> 12) % 3 == 0 && self.all.iter().filter(|r| r.home == home).count() < 2 {
                        self.all.push(Rat { home, pos: home, to: home.truncate(), heading: 0.0, run: 0.0, hides: dice.range(1.0, 15.0), waits: 0.0, trips: 0, flees: false });
                    }
                }
            }
        }
        for r in &mut self.all {
            if r.hides > 0.0 {
                r.hides -= dt;
                if r.hides <= 0.0 {
                    if !night(a.view.hour) || a.threat(r.home).0 < 5.0 || a.view.rain > 0.5 {
                        r.hides = dice.range(4.0, 12.0);
                    } else {
                        r.trips = 2 + dice.below(4) as i32;
                        r.to = r.home.truncate() + dice.disc(3.5);
                    }
                }
                continue;
            }
            if !r.flees && a.threat(r.pos).0 < 3.5 {
                (r.flees, r.waits, r.to) = (true, 0.0, r.home.truncate());
            }
            if r.waits > 0.0 {
                r.waits -= dt;
                continue;
            }
            let here = r.pos.truncate();
            let d = r.to - here;
            let pace = if r.flees { 4.0 } else { 2.2 } * dt;
            if d.length() <= pace {
                if r.trips <= 0 || r.flees {
                    (r.hides, r.flees, r.pos) = (dice.range(8.0, 40.0), false, r.home);
                    continue;
                }
                r.trips -= 1;
                r.waits = dice.range(0.3, 2.8);
                r.to = if r.trips == 0 { r.home.truncate() } else { r.home.truncate() + dice.disc(3.5) };
                continue;
            }
            r.heading = d.x.atan2(d.y);
            r.run += pace;
            let q = here + d.normalize() * pace;
            match (a.ground)(q, r.home.z) {
                Some(z) if (z - r.pos.z).abs() < 0.25 => r.pos = q.extend(z),
                Some(_) => r.to = here,
                None => r.pos = q.extend(r.pos.z),
            }
        }
        self.dice = Some(dice);
    }

    pub fn show(&self, a: &Around, out: &mut Vec<OoWildThing>) {
        for r in self.all.iter().filter(|r| r.hides <= 0.0 && r.pos.distance(a.eye) < SEEN) {
            let pose = if r.waits > 0.0 { 0 } else { 1 + (r.run * 28.0) as i32 % 4 };
            out.push(OoWildThing { mesh: 2000 + pose, m: at(r.pos, r.heading, 0.0, 0.0).to_cols_array() });
        }
    }
}

/// 0 still, its nose up; 1 to 4 running. Twenty two centimetres from nose to rump, the tail nearly as long again, the hind
/// foot four.
pub fn mesh(k: i32) -> Option<Shape> {
    if !(0..5).contains(&k) {
        return None;
    }
    let p = |x: f32, y: f32, z: f32| Vec3::new(x, y, z);
    let r = |x: f32, y: f32| Vec2::new(x, y);
    let mut s = Shape::default();
    // (how far its nose is up, how far it is stretched)
    let (up, long) = [(0.022, 0.0), (0.0, 0.016), (0.003, 0.004), (0.007, -0.01), (0.003, 0.004)][k as usize];
    s.colour(0x4A423B);
    s.flow(&[(p(0.0, -0.098 - long, 0.032), r(0.009, 0.01)), (p(0.0, -0.067 - long * 0.5, 0.043), r(0.032, 0.033)), (p(0.0, -0.018, 0.05 - long * 0.3), r(0.034, 0.037)), (p(0.0, 0.033 + long * 0.5, 0.045 + up * 0.3), r(0.026, 0.028)), (p(0.0, 0.068 + long, 0.045 + up), r(0.0185, 0.0205)), (p(0.0, 0.09 + long, 0.042 + up), r(0.015, 0.0165)), (p(0.0, 0.112 + long, 0.036 + up), r(0.0085, 0.0095)), (p(0.0, 0.124 + long, 0.033 + up), r(0.0035, 0.004))], 1, 9);
    for side in [-1.0, 1.0f32] {
        // the thigh
        let swing = [0.0, -0.03, -0.004, 0.026, 0.006][k as usize];
        s.flow(&[(p(side * 0.018, -0.06, 0.05), r(0.014, 0.022)), (p(side * 0.03, -0.045 + swing * 0.4, 0.032), r(0.013, 0.02)), (p(side * 0.03, -0.058 + swing * 0.8, 0.013), r(0.005, 0.007))], 1, 6);
        s.colour(0x8C6A62);
        let f = p(side * 0.03, -0.062 + swing, 0.005);
        s.flow(&[(f, r(0.0045, 0.0045)), (f + p(side * 0.002, 0.026, -0.0015), r(0.0055, 0.0035)), (f + p(side * 0.003, 0.04, -0.002), r(0.004, 0.0025))], 0, 5);
        let y = 0.045 + long - swing;
        s.flow(&[(p(side * 0.016, 0.045 + long * 0.5, 0.034), r(0.0075, 0.009)), (p(side * 0.021, 0.04 + long - swing * 0.5, 0.018), r(0.0045, 0.0055)), (p(side * 0.02, y, 0.006), r(0.0035, 0.0035)), (p(side * 0.02, y + 0.014, 0.003), r(0.0045, 0.0025))], 0, 5);
        // the ear, round and bare
        let e = p(side * 0.011, 0.073 + long, 0.053 + up);
        let ring: Vec<Vec3> = (0..7).map(|i| (i as f32 * 0.9 - 2.7f32).sin_cos()).map(|(sn, cs)| e + p(side * (0.0045 + sn * 0.0035), -0.001 + sn * 0.0085, 0.008 + cs * 0.0105)).collect();
        s.face(&ring);
        let eye = p(side * 0.0125, 0.093 + long, 0.049 + up);
        s.colour(0x141212).skin(&[(eye, Vec2::splat(0.0032)), (eye + p(side * 0.0022, 0.0006, 0.0006), Vec2::splat(0.0018))], 5);
        s.colour(0x4A423B);
    }
    let t = -0.094 - long;
    s.colour(0x8C6A62).flow(&[(p(0.0, t, 0.031), r(0.0058, 0.0058)), (p(0.008, t - 0.055, 0.014), r(0.0045, 0.0045)), (p(0.016, t - 0.115, 0.007), r(0.0032, 0.0032)), (p(-0.008, t - 0.185, 0.005), r(0.0012, 0.0012))], 1, 5);
    Some(s)
}

#[cfg(test)]
mod tests {
    use super::super::{OoWild, OoWildMover, OoWildPlace, OoWildView, RATS};
    use super::*;

    fn run(w: &mut OoWild, hour: f32, movers: &[OoWildMover], s: f32) -> usize {
        let v = OoWildView { dt: 0.05, hour, what: RATS, ..Default::default() };
        let mut most = 0;
        for _ in 0..(s / 0.05) as usize {
            most = most.max(w.frame(v, movers, &|_, _| Some(0.0)).len());
        }
        most
    }

    #[test]
    fn at_night_by_the_bins_few_and_shy() {
        let mut w = OoWild { places: (0..30).map(|k| OoWildPlace { id: k * 8 + 5, kind: place::BIN, x: 5.0 + k as f32, y: 8.0, ..Default::default() }).collect(), ..Default::default() };
        assert_eq!(run(&mut w, 12.0, &[], 60.0), 0, "not by day");
        let most = run(&mut w, 23.0, &[], 120.0);
        assert!((1..=MOST).contains(&most), "{most}");
        assert!(w.rats.all.iter().all(|r| r.pos.distance(r.home) < 4.0));
        // somebody walks along the bins: they are gone in a moment
        let who: Vec<_> = (0..10).map(|k| OoWildMover { x: 5.0 + 3.0 * k as f32, y: 9.5, speed: 1.2, ..Default::default() }).collect();
        run(&mut w, 23.0, &who, 3.0);
        assert_eq!(run(&mut w, 23.0, &who, 30.0), 0);
        // and with the morning they stay in
        run(&mut w, 23.0, &[], 60.0);
        run(&mut w, 7.0, &[], 30.0);
        assert_eq!(run(&mut w, 7.0, &[], 60.0), 0);
        // no bins, no rats
        w.places.clear();
        assert_eq!(run(&mut w, 23.0, &[], 60.0), 0);
    }
}
