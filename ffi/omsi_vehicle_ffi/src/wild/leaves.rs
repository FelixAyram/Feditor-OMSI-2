//! Leaves: those that fall from the trees near the view, by the season and the wind, and those that lie under them. What
//! lies under a tree follows from the tree's number and the month alone: the same carpet each time one comes by.

use super::{Around, Dice, OoWildPlace, OoWildThing, at, place, shape::Shape};
use glam::{Vec2, Vec3};
use std::collections::HashMap;

/// How far off leaves fall, and how far off they lie (m).
const FALL: f32 = 45.0;
const LIE: f32 = 60.0;
/// Patches on the ground at the most, and of one tree.
pub const PATCHES: usize = 140;
const OF_TREE: usize = 9;
const COLOURS: [u32; 6] = [0xC98A1E, 0xB4541C, 0x8A4A22, 0xD9B33A, 0x6F7B35, 0x5E4A2C];

/// By month: how much falls, how much lies, 0..1. (The pictures of the trees have the seasons of the north too.)
pub fn falling(month: i32) -> f32 {
    [0.02, 0.01, 0.01, 0.02, 0.03, 0.03, 0.04, 0.07, 0.35, 1.0, 0.75, 0.15][(month.clamp(1, 12) - 1) as usize]
}
pub fn lying(month: i32) -> f32 {
    [0.3, 0.22, 0.1, 0.05, 0.05, 0.06, 0.08, 0.12, 0.45, 0.9, 1.0, 0.6][(month.clamp(1, 12) - 1) as usize]
}

/// The colours a leaf may have then: indices of COLOURS.
fn colours(month: i32) -> &'static [usize] {
    match month {
        9 | 10 => &[0, 3, 1, 4, 0],
        11 => &[0, 1, 2, 5, 2],
        12 | 1..=3 => &[2, 5],
        _ => &[4, 4, 5],
    }
}

struct Leaf {
    pos: Vec3,
    vel: Vec3,
    colour: usize,
    spin: f32,
    turn: f32,
    /// it lies for so long yet; below 0: in the air
    lies: f32,
}

struct Patch {
    pos: Vec3,
    slope: Vec2,
    heading: f32,
    mesh: i32,
    size: f32,
}

#[derive(Default)]
pub struct Leaves {
    air: Vec<Leaf>,
    due: f32,
    patches: HashMap<(i64, u8), Patch>,
    month: i32,
    wait: f32,
    dice: Option<Dice>,
}

fn flat(p: &OoWildPlace) -> Vec2 {
    Vec2::new(p.x, p.y)
}

impl Leaves {
    pub fn clear(&mut self) {
        self.air.clear();
        self.patches.clear();
    }

    pub fn step(&mut self, a: &Around) {
        let dt = a.view.dt.clamp(0.0, 0.1);
        let eye = a.eye.truncate();
        let month = a.view.month.clamp(1, 12);
        if self.month != month {
            self.month = month;
            self.patches.clear();
        }
        self.lay(a, eye, dt);
        if dt <= 0.0 {
            return;
        }
        let mut dice = self.dice.take().unwrap_or(Dice::new(23));
        let wind = Vec2::new(a.view.wind_x, a.view.wind_y);
        let blow = wind.length();
        let most = a.view.most_leaves.max(0) as usize;
        let near: Vec<&OoWildPlace> = a.places.iter().filter(|p| p.kind == place::TREE && flat(p).distance(eye) < FALL).collect();
        if !near.is_empty() {
            // (a leaf a second from a tree of October in still air, five in a storm)
            self.due += dt * falling(month) * near.len().min(20) as f32 * (0.9 + (blow * blow * 0.03).min(4.0)) * if blow > 1.0 { 1.0 } else { 0.7 };
            while self.due >= 1.0 {
                self.due -= 1.0;
                if self.air.len() >= most {
                    continue;
                }
                let t = near[dice.below(near.len())];
                let c = colours(month);
                let q = flat(t) + dice.disc(t.heading * 0.5);
                self.air.push(Leaf {
                    pos: q.extend(t.z + t.size * dice.range(0.35, 0.9)),
                    vel: Vec3::ZERO,
                    colour: c[dice.below(c.len())],
                    spin: dice.range(1.5, 5.0),
                    turn: dice.f() * 6.28,
                    lies: -1.0,
                });
            }
        }
        for l in &mut self.air {
            if l.lies >= 0.0 {
                l.lies -= dt;
                // (a strong wind takes them along the ground)
                if blow > 6.0 {
                    let q = l.pos.truncate() + wind * 0.25 * dt * (0.6 + 0.4 * (l.turn * 9.0 + l.lies * 2.0).sin());
                    match (a.ground)(q, l.pos.z) {
                        Some(z) if (z - l.pos.z).abs() < 0.3 => l.pos = q.extend(z + 0.015),
                        _ => {}
                    }
                }
                continue;
            }
            l.turn += l.spin * dt;
            // it rocks as it comes down, and the wind has it
            let rock = Vec2::new((l.turn * 1.3).sin(), (l.turn * 1.1 + 1.0).cos()) * 0.7;
            let want = (wind * 0.6 + rock).extend(-(0.75 + 0.35 * (l.turn * 2.0).sin()));
            l.vel += (want - l.vel) * (dt * 2.5).min(1.0);
            l.pos += l.vel * dt;
            // (the ground is only asked for near it)
            if let Some(z) = (a.ground)(l.pos.truncate(), l.pos.z.min(a.eye.z)).filter(|z| *z < l.pos.z + 0.6)
                && l.pos.z <= z + 0.02
            {
                l.pos.z = z + 0.015;
                l.lies = dice.range(5.0, 18.0);
            }
        }
        self.air.retain(|l| (l.lies < 0.0 || l.lies > dt) && l.pos.truncate().distance(eye) < FALL + 25.0 && l.pos.z > a.eye.z - 60.0);
        self.air.truncate(most);
        self.dice = Some(dice);
    }

    /// The carpets, a few new patches a picture.
    fn lay(&mut self, a: &Around, eye: Vec2, dt: f32) {
        self.wait -= dt;
        if self.wait > 0.0 {
            return;
        }
        let mut trees: Vec<(f32, &OoWildPlace)> = a.places.iter().filter(|p| p.kind == place::TREE).map(|p| (flat(p).distance(eye), p)).filter(|t| t.0 < LIE).collect();
        trees.sort_by(|p, q| p.0.total_cmp(&q.0));
        let there: std::collections::HashSet<i64> = trees.iter().map(|t| t.1.id).collect();
        self.patches.retain(|k, p| there.contains(&k.0) || p.pos.truncate().distance(eye) < LIE && !a.places.is_empty() && a.place(k.0).is_some());
        let share = lying(self.month) * a.view.leaves.clamp(0.0, 3.0);
        let (mut left, mut of_all) = (3, 0);
        for (_, t) in trees {
            let n = ((share * (t.heading * 0.9).clamp(2.0, OF_TREE as f32) + Dice::new(t.id as u64).f()) as usize).min(OF_TREE);
            for k in 0..n as u8 {
                of_all += 1;
                if of_all > PATCHES {
                    self.patches.remove(&(t.id, k));
                    continue;
                }
                if self.patches.contains_key(&(t.id, k)) {
                    continue;
                }
                if left == 0 {
                    return; // (the next ones in the next picture)
                }
                let mut dice = Dice::new(t.id as u64 ^ (k as u64 + 1) << 40);
                dice.next();
                let q = flat(t) + dice.disc(t.heading * 0.62 + 0.4);
                let g = |d: Vec2| (a.ground)(q + d, t.z).filter(|z| (z - t.z).abs() < 2.5);
                let (Some(z), Some(x1), Some(y1)) = (g(Vec2::ZERO), g(Vec2::new(0.5, 0.0)), g(Vec2::new(0.0, 0.5))) else {
                    left -= 1;
                    continue;
                };
                left -= 1;
                let c = colours(self.month);
                let slope = Vec2::new(x1 - z, y1 - z) * 2.0;
                // (over a kerb's edge it would hang in the air: small there)
                let even = slope.abs().max_element() < 0.16;
                self.patches.insert(
                    (t.id, k),
                    Patch {
                        pos: q.extend(z),
                        slope: if even { slope } else { Vec2::ZERO },
                        heading: dice.f() * 6.28,
                        mesh: 3200 + (c[dice.below(c.len())] * 10 + dice.below(3)) as i32,
                        size: if even { dice.range(0.75, 1.25) } else { 0.3 },
                    },
                );
            }
        }
        self.wait = 0.7;
    }

    pub fn show(&self, a: &Around, out: &mut Vec<OoWildThing>) {
        for l in &self.air {
            let m = if l.lies >= 0.0 { at(l.pos, l.turn, 0.0, 0.0) } else { at(l.pos, l.turn * 0.6, l.turn * 1.3, (l.turn * 0.9).sin()) };
            out.push(OoWildThing { mesh: 3100 + l.colour as i32, m: m.to_cols_array() });
        }
        for p in self.patches.values().filter(|p| p.pos.truncate().distance(a.eye.truncate()) < LIE) {
            let (s, c) = p.heading.sin_cos();
            // the slope along its own axes
            let (ahead, right) = (p.slope.dot(Vec2::new(s, c)), p.slope.dot(Vec2::new(c, -s)));
            let m = at(p.pos, p.heading, ahead.atan(), -right.atan()) * glam::Mat4::from_scale(Vec3::splat(p.size));
            out.push(OoWildThing { mesh: p.mesh, m: m.to_cols_array() });
        }
    }
}

/// Which of the sixteen photographed leaves have which of COLOURS.
const PHOTOS: [&[usize]; 6] = [&[1, 7, 3], &[2, 8, 4], &[10, 12, 11], &[3, 1, 7], &[0, 6], &[5, 11, 15]];

fn leaf(s: &mut Shape, p: Vec3, a: f32, l: f32, curl: f32) {
    let (sn, cs) = a.sin_cos();
    let (along, across) = (Vec3::new(sn, cs, 0.0) * l, Vec3::new(cs, -sn, 0.0) * l);
    s.face(&[p - along - across + Vec3::Z * curl, p - along + across, p + along + across + Vec3::Z * curl, p + along - across]);
}

/// 0..10 a leaf, by colour.
pub fn one(k: i32) -> Option<Shape> {
    let hex = *COLOURS.get(k as usize)?;
    let mut s = Shape::default();
    s.leaf(hex, PHOTOS[k as usize][0]);
    leaf(&mut s, Vec3::ZERO, 0.0, 0.07, 0.02);
    Some(s)
}

/// A metre of ground with some forty five leaves: colour * 10 + which.
pub fn patch(k: i32) -> Option<Shape> {
    let (c, v) = (k / 10, k % 10);
    COLOURS.get(c as usize).filter(|_| v < 3)?;
    let mut dice = Dice::new(k as u64 + 5);
    dice.next();
    let mut s = Shape::default();
    let other = (c as usize + 1) % 4 + if c > 3 { 2 } else { 0 };
    for (c, n) in [(c as usize, 11), (other, 4)] {
        for _ in 0..3 {
            s.leaf(COLOURS[c], PHOTOS[c][dice.below(PHOTOS[c].len())]);
            for _ in 0..n {
                let q = dice.disc(0.85);
                leaf(&mut s, q.extend(dice.range(0.012, 0.03)), dice.f() * 6.28, dice.range(0.045, 0.08), dice.range(0.0, 0.02));
            }
        }
    }
    Some(s)
}

#[cfg(test)]
mod tests {
    use super::super::{LEAVES, OoWild, OoWildView};
    use super::*;

    fn trees() -> Vec<OoWildPlace> {
        (0..12).map(|k| OoWildPlace { id: 100 + k, kind: place::TREE, x: (k % 4) as f32 * 9.0, y: (k / 4) as f32 * 9.0, z: 0.0, heading: 6.0, size: 10.0 }).collect()
    }
    fn seen(w: &mut OoWild, month: i32, wind: f32, s: f32) -> (usize, usize) {
        let v = OoWildView { z: 1.7, dt: 0.05, hour: 12.0, month, wind_x: wind, what: LEAVES, most_leaves: 60, leaves: 1.0, ..Default::default() };
        let mut air = 0;
        for _ in 0..(s / 0.05) as usize {
            air += w.frame(v, &[], &|_, _| Some(0.0)).iter().filter(|t| t.mesh < 3200 && t.m[14] > 0.1).count();
        }
        (air, w.out.iter().filter(|t| t.mesh >= 3200).count())
    }

    #[test]
    fn they_fall_in_autumn_and_more_in_the_wind() {
        let new = || OoWild { places: trees(), ..Default::default() };
        let (july, lie7) = seen(&mut new(), 7, 1.5, 40.0);
        let (october, lie10) = seen(&mut new(), 10, 1.5, 40.0);
        let (storm, _) = seen(&mut new(), 7, 12.0, 40.0);
        assert!(october > july * 5 && storm > july, "{july} {october} {storm}");
        assert!(lie10 > lie7 * 3 && lie10 <= PATCHES, "{lie7} {lie10}");
    }

    #[test]
    fn the_same_carpet_each_time_and_a_cap() {
        let carpet = || {
            let mut w = OoWild { places: trees(), ..Default::default() };
            seen(&mut w, 11, 0.0, 10.0);
            let mut all: Vec<_> = w.out.iter().filter(|t| t.mesh >= 3200).map(|t| (t.mesh, (t.m[12] * 1000.0) as i32, (t.m[13] * 1000.0) as i32)).collect();
            all.sort();
            all
        };
        assert!(carpet().len() > 20 && carpet() == carpet());
        let mut w = OoWild { places: (0..400).map(|k| OoWildPlace { x: (k % 20) as f32 * 4.0 - 40.0, y: (k / 20) as f32 * 4.0 - 40.0, id: 7 + k, ..trees()[0] }).collect(), ..Default::default() };
        let v = OoWildView { z: 1.7, dt: 0.05, month: 10, wind_x: 15.0, what: LEAVES, most_leaves: 60, leaves: 3.0, ..Default::default() };
        for _ in 0..800 {
            assert!(w.frame(v, &[], &|_, _| Some(0.0)).len() <= 60 + PATCHES);
        }
        assert!(w.out.iter().flat_map(|t| t.m).all(f32::is_finite));
    }
}
