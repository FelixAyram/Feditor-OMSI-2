//! Litter: papers, cans, cups, bags and bottles on the ground, more of it by the kerbs, the stops and the bins, and more in
//! one quarter than in the next. What lies where follows from the place's number: nothing is kept in the map. Some of those
//! who walk by drop something, others put it into a bin that is on their way. Only to look at: nothing runs into it.

use super::{Around, Dice, OoWildThing, at, place, shape::Shape};
use glam::{Vec2, Vec3};
use std::collections::{HashMap, HashSet};

const SEEN: f32 = 60.0;
/// What people dropped lies on, so many pieces at the most.
const DROPPED: usize = 40;
const KINDS: usize = 7;
/// Of each kind how often, in a hundred: a crumpled paper, a sheet, a can, a cup, a bag, a bottle, a box
const OFTEN: [usize; KINDS] = [30, 20, 13, 15, 9, 7, 6];

struct Piece {
    pos: Vec3,
    heading: f32,
    kind: usize,
}

/// Something on its way from a hand.
struct Flies {
    from: Vec3,
    to: Vec3,
    t: f32,
    kind: usize,
    into_bin: bool,
}

/// Who has something to get rid of.
struct Holder {
    kind: usize,
    tidy: bool,
    wait: f32,
    seen: bool,
}

#[derive(Default)]
pub struct Litter {
    lies: HashMap<(i64, u8), Option<Piece>>,
    dropped: Vec<Piece>,
    flies: Vec<Flies>,
    /// by person; None: nothing in their hands
    who: HashMap<u64, Option<Holder>>,
    /// whose arm is out just now, and for how long yet
    pub arms: HashMap<u64, f32>,
    wait: f32,
    dice: Option<Dice>,
}

fn kind(dice: &mut Dice) -> usize {
    let mut k = dice.below(100);
    OFTEN.iter().position(|n| {
        let here = k < *n;
        k = k.saturating_sub(*n);
        here
    }).unwrap_or(0)
}

/// How dirty a street is: 0.25..1.75, one for all of it (the number of its places begins with the spline's).
fn dirt(id: i64) -> f32 {
    0.25 + 1.5 * Dice::new((id >> 20) as u64 ^ 77).f()
}

impl Litter {
    pub fn clear(&mut self) {
        self.lies.clear();
        self.dropped.clear();
        self.flies.clear();
        self.who.clear();
        self.arms.clear();
    }

    pub fn step(&mut self, a: &Around) {
        let dt = a.view.dt.clamp(0.0, 0.1);
        let eye = a.eye.truncate();
        self.lay(a, eye, dt);
        if dt <= 0.0 {
            return;
        }
        let mut dice = self.dice.take().unwrap_or(Dice::new(37));
        self.arms.retain(|_, t| {
            *t -= dt;
            *t > 0.0
        });
        self.who.values_mut().flatten().for_each(|h| h.seen = false);
        let mut there = HashSet::new();
        for m in a.movers.iter().filter(|m| m.kind == 0 && m.id < 1 << 60) {
            there.insert(m.id);
            let h = self.who.entry(m.id).or_insert_with(|| {
                let mut d = Dice::new(m.id ^ 0x77);
                d.next();
                // (one in eight; three of five of them wait for a bin)
                (d.below(8) == 0).then(|| Holder { kind: [0, 0, 1, 2, 3, 3][d.below(6)], tidy: d.f() < 0.6, wait: d.range(4.0, 45.0), seen: true })
            });
            let Some(p) = h else { continue };
            p.wait -= dt;
            if p.wait > 0.0 || m.speed < 0.3 || a.movers.iter().any(|q| q.kind == 2 && q.id == m.id) {
                continue;
            }
            let feet = Vec3::new(m.x, m.y, m.z);
            let (s, c) = m.heading.to_radians().sin_cos();
            let (ahead, right) = (Vec3::new(s, c, 0.0), Vec3::new(c, -s, 0.0));
            let hand = feet + right * 0.35 + ahead * 0.3 + Vec3::Z * 0.95;
            let to = if p.tidy {
                let bin = a.places.iter().filter(|b| b.kind == place::BIN).map(|b| Vec3::new(b.x, b.y, b.z)).find(|b| b.distance(feet) < 2.6 && (*b - feet).dot(ahead) > -0.3);
                bin.map(|b| b + Vec3::Z * 0.85)
            } else if feet.truncate().distance(eye) < SEEN {
                let q = feet + right * dice.range(0.5, 1.1) + ahead * dice.range(0.1, 0.8);
                (a.ground)(q.truncate(), feet.z).filter(|z| (z - feet.z).abs() < 0.4).map(|z| q.with_z(z))
            } else {
                None
            };
            if let Some(to) = to {
                self.flies.push(Flies { from: hand, to, t: -0.25, kind: p.kind, into_bin: p.tidy }); // (the arm goes out first)
                self.arms.insert(m.id, 0.7);
                *h = None;
            }
        }
        if self.who.len() > there.len() + 50 {
            self.who.retain(|id, _| there.contains(id));
        }
        let mut down = Vec::new();
        self.flies.retain_mut(|f| {
            f.t += dt / 0.55;
            if f.t >= 1.0 && !f.into_bin {
                down.push(Piece { pos: f.to, heading: dice.f() * 6.28, kind: f.kind });
            }
            f.t < 1.0
        });
        self.dropped.extend(down);
        let over = self.dropped.len().saturating_sub(DROPPED);
        self.dropped.drain(..over);
        self.dropped.retain(|p| p.pos.truncate().distance(eye) < 150.0);
        self.dice = Some(dice);
    }

    /// What lies about, a few new pieces a picture.
    fn lay(&mut self, a: &Around, eye: Vec2, dt: f32) {
        self.wait -= dt;
        if self.wait > 0.0 {
            return;
        }
        let amount = a.view.litter.clamp(0.0, 4.0);
        let most = a.view.most_litter.max(0) as usize;
        let mut near: Vec<_> = a
            .places
            .iter()
            .filter_map(|p| {
                // how many pieces one may expect here, and how far from the place itself
                let (n, r) = match p.kind {
                    place::PAVEMENT => (0.05, 0.9),
                    place::KERB => (0.16, 0.22),
                    place::STOP => (3.0, 2.6),
                    place::BIN => (1.8, 1.3),
                    place::SQUARE => (1.2, 4.0),
                    _ => return None,
                };
                let d = Vec2::new(p.x, p.y).distance(eye);
                (d < SEEN).then_some((d, p, n, r))
            })
            .collect();
        near.sort_by(|p, q| p.0.total_cmp(&q.0));
        let there: HashSet<i64> = near.iter().map(|p| p.1.id).collect();
        self.lies.retain(|k, _| there.contains(&k.0));
        let (mut left, mut all) = (4, 0);
        for (_, p, n, r) in near {
            let mut dice = Dice::new(p.id as u64 ^ 0x1177);
            dice.next();
            let n = (n * amount * dirt(p.id) * dice.range(0.3, 1.7) + dice.f()).floor().min(12.0) as u8;
            for k in 0..n {
                all += 1;
                if all > most {
                    self.lies.remove(&(p.id, k));
                    continue;
                }
                if self.lies.contains_key(&(p.id, k)) {
                    continue;
                }
                if left == 0 {
                    return;
                }
                left -= 1;
                let mut dice = Dice::new(p.id as u64 ^ (k as u64 + 1) << 44);
                dice.next();
                let q = Vec2::new(p.x, p.y) + dice.disc(r);
                let Some(z) = (a.ground)(q, p.z) else { continue };
                let on = (z - p.z).abs() < 0.5;
                self.lies.insert((p.id, k), on.then(|| Piece { pos: q.extend(z), heading: dice.f() * 6.28, kind: kind(&mut dice) }));
            }
        }
        self.wait = 0.6;
    }

    pub fn show(&self, a: &Around, out: &mut Vec<OoWildThing>) {
        for p in self.lies.values().flatten().chain(&self.dropped) {
            let far = p.pos.distance(a.eye);
            // (a cup is no more than a dot at 45 m, a bag can still be seen at 60)
            if far < if matches!(p.kind, 1 | 4 | 6) { SEEN } else { 45.0 } {
                out.push(OoWildThing { mesh: 3000 + p.kind as i32, m: at(p.pos, p.heading, 0.0, 0.0).to_cols_array() });
            }
        }
        for f in self.flies.iter().filter(|f| f.t >= 0.0) {
            let p = f.from.lerp(f.to, f.t) + Vec3::Z * (f.t * (1.0 - f.t) * 0.9);
            out.push(OoWildThing { mesh: 3000 + f.kind as i32, m: at(p, f.t * 4.0, f.t * 7.0, 0.0).to_cols_array() });
        }
    }
}

pub fn mesh(k: i32) -> Option<Shape> {
    let p = |x: f32, y: f32, z: f32| Vec3::new(x, y, z);
    let mut s = Shape::default();
    let mut dice = Dice::new(k as u64 + 91);
    dice.next();
    match k {
        // a ball of paper
        0 => {
            let n = 6;
            let rings: Vec<_> = (0..5).map(|i| {
                let t = i as f32 / 4.0;
                (p(dice.range(-0.006, 0.006), (t - 0.5) * 0.08, 0.034 + dice.range(-0.004, 0.004)), Vec2::new(dice.range(0.024, 0.036), dice.range(0.022, 0.032)) * (1.1 - (t * 2.0 - 1.0).abs() * 0.75))
            }).collect();
            s.colour(0xE9E6DC).skin(&rings, n);
        }
        // a sheet, a corner of it up
        1 => {
            s.colour(0xDDDAD0).face(&[p(-0.1, -0.14, 0.008), p(0.1, -0.14, 0.01), p(0.1, 0.05, 0.008), p(-0.1, 0.05, 0.016)]);
            s.face(&[p(-0.1, 0.05, 0.016), p(0.1, 0.05, 0.008), p(0.08, 0.14, 0.05), p(-0.09, 0.15, 0.02)]);
            s.colour(0x6E6B66).face(&[p(-0.07, -0.11, 0.0125), p(0.07, -0.11, 0.0145), p(0.07, -0.02, 0.0135), p(-0.07, -0.02, 0.0175)]);
        }
        // a can on its side, trodden on
        2 => {
            s.colour(0xB3262B).skin(&[(p(0.0, -0.05, 0.03), Vec2::new(0.032, 0.03)), (p(0.0, 0.0, 0.024), Vec2::new(0.034, 0.022)), (p(0.0, 0.05, 0.03), Vec2::new(0.032, 0.03))], 8);
            s.colour(0xC9CBCC).bar(p(0.0, -0.0585, 0.03), p(0.0, -0.05, 0.03), 0.026, 0.031, 8).bar(p(0.0, 0.05, 0.03), p(0.0, 0.0585, 0.03), 0.031, 0.026, 8);
        }
        // a paper cup, lying
        3 => {
            s.colour(0xF0EEE8).bar(p(0.0, -0.05, 0.03), p(0.0, 0.05, 0.041), 0.028, 0.041, 8);
            s.colour(0x7A4B2A).bar(p(0.0, -0.02, 0.0335), p(0.0, 0.025, 0.0385), 0.0335, 0.039, 8);
        }
        // a plastic bag
        4 => {
            s.colour(0xE4E8EA).skin(&[(p(0.0, -0.17, 0.02), Vec2::new(0.05, 0.012)), (p(0.02, -0.09, 0.05), Vec2::new(0.13, 0.05)), (p(-0.01, 0.02, 0.06), Vec2::new(0.12, 0.058)), (p(0.01, 0.1, 0.035), Vec2::new(0.08, 0.03)), (p(0.03, 0.15, 0.04), Vec2::new(0.03, 0.02))], 7);
            s.face(&[p(0.0, 0.14, 0.04), p(0.05, 0.14, 0.05), p(0.09, 0.22, 0.02), p(0.05, 0.23, 0.015)]).face(&[p(0.0, 0.14, 0.045), p(0.03, 0.14, 0.05), p(-0.04, 0.22, 0.05), p(-0.07, 0.2, 0.03)]);
        }
        // a plastic bottle
        5 => {
            s.colour(0x9CC3C9).skin(&[(p(0.0, -0.1, 0.034), Vec2::splat(0.03)), (p(0.0, -0.02, 0.031), Vec2::new(0.034, 0.029)), (p(0.0, 0.05, 0.034), Vec2::splat(0.033)), (p(0.0, 0.1, 0.034), Vec2::splat(0.013))], 7);
            s.colour(0x2D5FA8).bar(p(0.0, 0.1, 0.034), p(0.0, 0.118, 0.034), 0.014, 0.014, 6);
        }
        // a box from a takeaway, half open
        6 => {
            s.colour(0xC79A62);
            let (x, y, h) = (0.09, 0.07, 0.05);
            let c = [p(-x, -y, 0.0), p(x, -y, 0.0), p(x, y, 0.0), p(-x, y, 0.0)];
            for q in 0..4 {
                let (a, b) = (c[q], c[(q + 1) % 4]);
                s.face(&[a, b, b * 1.08 + Vec3::Z * h, a * 1.08 + Vec3::Z * h]);
            }
            s.face(&c.map(|q| q + Vec3::Z * 0.006));
            s.face(&[c[3] * 1.08 + Vec3::Z * h, c[2] * 1.08 + Vec3::Z * h, p(x, y + 0.11, 0.11), p(-x, y + 0.11, 0.11)]);
        }
        _ => return None,
    }
    Some(s)
}

#[cfg(test)]
mod tests {
    use super::super::{LITTER, OoWild, OoWildMover, OoWildPlace, OoWildView};
    use super::*;

    fn street() -> Vec<OoWildPlace> {
        let mut all: Vec<_> = (0..60).flat_map(|k| [(place::PAVEMENT, 3.0), (place::KERB, 1.5)].map(|(kind, x)| OoWildPlace { id: (k / 15) << 20 | k << 4 | kind as i64, kind, x, y: k as f32 * 4.0 - 120.0, ..Default::default() })).collect();
        all.push(OoWildPlace { id: 1 << 50, kind: place::STOP, x: 3.0, y: 10.0, ..Default::default() });
        all.push(OoWildPlace { id: 1 << 51, kind: place::BIN, x: 3.0, y: -20.0, ..Default::default() });
        all
    }
    const V: OoWildView = OoWildView { x: 0.0, y: 0.0, z: 1.7, dt: 0.05, hour: 12.0, rain: 0.0, wind_x: 0.0, wind_y: 0.0, month: 6, what: LITTER, most_birds: 0, most_leaves: 0, most_litter: 240, leaves: 1.0, litter: 1.0 };

    #[test]
    fn it_lies_the_same_each_time_most_by_stops_and_kerbs_within_the_cap() {
        let lay = |litter: f32, most_litter: i32| {
            let mut w = OoWild { places: street(), ..Default::default() };
            for _ in 0..600 {
                w.frame(OoWildView { litter, most_litter, ..V }, &[], &|_, _| Some(0.0));
            }
            let mut all: Vec<_> = w.out.iter().map(|t| (t.mesh, (t.m[12] * 1000.0) as i32, (t.m[13] * 1000.0) as i32)).collect();
            all.sort();
            all
        };
        let usual = lay(1.0, 240);
        assert!(usual.len() >= 5 && usual == lay(1.0, 240), "{}", usual.len());
        assert!(lay(4.0, 240).len() > usual.len() * 2);
        assert!(lay(4.0, 12).len() <= 12 && lay(0.0, 240).len() <= 30);
        let kerb = lay(4.0, 240).iter().filter(|p| (p.1 - 1500).abs() < 300).count();
        assert!(kerb >= 4, "{kerb}");
    }

    #[test]
    fn some_drop_it_and_some_use_the_bin() {
        let mut w = OoWild { places: street(), ..Default::default() };
        let (mut fell, mut binned, mut arms) = (0, 0, 0);
        for who in 1..200u64 {
            // along the street and past the bin
            for k in 0..600 {
                let m = OoWildMover { id: who, x: 3.0 + 1.2, y: -50.0 + (k as f32 * 0.13) % 72.0, speed: 1.3, ..Default::default() };
                let before = (w.litter.dropped.len(), w.litter.flies.iter().filter(|f| f.into_bin).count());
                w.frame(OoWildView { dt: 0.1, litter: 0.0, ..V }, &[m], &|_, _| Some(0.0));
                fell += (w.litter.dropped.len() > before.0) as usize;
                binned += (w.litter.flies.iter().filter(|f| f.into_bin).count() > before.1) as usize;
                arms += w.litter.arms.contains_key(&who) as usize;
            }
        }
        assert!(fell > 3 && binned > 1 && fell + binned < 60 && arms > fell, "{fell} {binned} {arms}");
        assert!(w.litter.dropped.len() <= DROPPED);
    }

    #[test]
    fn meshes_are_small_and_lie_on_the_ground() {
        for k in 3000..3300 {
            let Some(s) = super::super::mesh(k) else { continue };
            let (lo, hi) = s.size();
            assert!(lo.z > -0.006 && hi.z < 0.16 && hi.x - lo.x < 2.0, "{k}: {lo} {hi}");
            assert!(s.i.len() / 6 < 200 && s.v.iter().flatten().all(|f| f.is_finite()), "{k}: {}", s.i.len() / 6);
        }
    }
}
