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
            let pose = if r.waits > 0.0 { 0 } else { 1 + (r.run * 9.0) as i32 % 2 };
            out.push(OoWildThing { mesh: 2000 + pose, m: at(r.pos, r.heading, 0.0, 0.0).to_cols_array() });
        }
    }
}

/// 0 still, its nose up; 1 and 2 running
pub fn mesh(k: i32) -> Option<Shape> {
    if !(0..3).contains(&k) {
        return None;
    }
    let p = |x: f32, y: f32, z: f32| Vec3::new(x, y, z);
    let r = |x: f32, y: f32| Vec2::new(x, y);
    let mut s = Shape::default();
    let (up, long) = [(0.02, 0.0), (0.0, 0.015), (0.008, -0.01)][k as usize];
    s.colour(0x4A423B);
    s.skin(&[(p(0.0, -0.09 - long, 0.035), r(0.012, 0.012)), (p(0.0, -0.055, 0.045), r(0.036, 0.036)), (p(0.0, 0.01, 0.045), r(0.033, 0.034)), (p(0.0, 0.055 + long, 0.046 + up * 0.6), r(0.022, 0.024)), (p(0.0, 0.085 + long, 0.046 + up), r(0.017, 0.018)), (p(0.0, 0.125 + long, 0.036 + up), r(0.005, 0.005))], 7);
    s.colour(0x8C6A62);
    for side in [-1.0, 1.0f32] {
        let e = p(side * 0.01, 0.075 + long, 0.056 + up);
        s.face(&[e, e + p(side * 0.014, -0.004, 0.006), e + p(side * 0.012, -0.004, 0.02), e + p(0.0, 0.0, 0.016)]);
        for (y, d) in [(0.045, 1.0), (-0.06, -1.0)] {
            let swing = [0.0, 0.022, -0.016][k as usize] * d;
            s.bar(p(side * 0.018, y * 0.85, 0.032), p(side * 0.024, y + swing, 0.003), 0.006, 0.004, 3);
        }
    }
    s.bar(p(0.0, -0.095 - long, 0.032), p(0.012, -0.17, 0.014), 0.005, 0.0035, 4);
    s.bar(p(0.012, -0.17, 0.014), p(-0.015, -0.25, 0.01), 0.0035, 0.001, 4);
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
