//! What whoever stands in the player's bus holds on to: the bars and poles of the bus's own model, found by their shape
//! (long thin faces all round one axis), and the place on them a hand gets to from where somebody stands. Part of `folk`.

use glam::{Vec2, Vec3};
use omsi_sim::vehicle::VehicleType;

/// A straight bar along `axis` (0 x, 1 y, 2 z), from `a` to `b` in the bus's frame.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Bar {
    pub axis: usize,
    pub a: Vec3,
    pub b: Vec3,
}

/// No bar is thicker, and none shorter (m).
const THICK: f32 = 0.085;
const SHORT: f32 = 0.35;

struct Strip {
    axis: usize,
    lo: f32,
    hi: f32,
    /// across the axis: what the faces span
    min: Vec2,
    max: Vec2,
    /// which ways the faces look, a bit for each quarter
    looks: u8,
}

fn across(v: Vec3, axis: usize) -> Vec2 {
    match axis {
        0 => Vec2::new(v.y, v.z),
        1 => Vec2::new(v.x, v.z),
        _ => Vec2::new(v.x, v.y),
    }
}

fn whole(along: f32, c: Vec2, axis: usize) -> Vec3 {
    match axis {
        0 => Vec3::new(along, c.x, c.y),
        1 => Vec3::new(c.x, along, c.y),
        _ => Vec3::new(c.x, c.y, along),
    }
}

/// The bars among `tris`.
pub fn bars(tris: impl Iterator<Item = [Vec3; 3]>) -> Vec<Bar> {
    let mut all: Vec<Strip> = Vec::new();
    for t in tris {
        let e = [t[1] - t[0], t[2] - t[1], t[0] - t[2]];
        let Some(l) = e.iter().copied().max_by(|a, b| a.length_squared().total_cmp(&b.length_squared())) else { continue };
        let (long, n) = (l.length(), e[0].cross(e[1]));
        if !(0.12..14.0).contains(&long) || n.length() / long > 0.06 || n.length() < 1e-7 {
            continue;
        }
        let d = (l / long).abs();
        let Some(axis) = (0..3).find(|&k| d[k] > 0.985) else { continue };
        let (mut min, mut max, mut lo, mut hi) = (Vec2::MAX, Vec2::MIN, f32::MAX, f32::MIN);
        for v in t {
            let c = across(v, axis);
            (min, max, lo, hi) = (min.min(c), max.max(c), lo.min(v[axis]), hi.max(v[axis]));
        }
        let q = across(n, axis);
        let looks = 1u8 << ((q.x > 0.0) as u8 + 2 * (q.y > 0.0) as u8);
        let fits = |s: &&mut Strip| s.axis == axis && lo < s.hi + 0.12 && hi > s.lo - 0.12 && (s.max.max(max) - s.min.min(min)).max_element() < THICK;
        if let Some(s) = all.iter_mut().find(fits) {
            (s.lo, s.hi, s.min, s.max) = (s.lo.min(lo), s.hi.max(hi), s.min.min(min), s.max.max(max));
            s.looks |= looks;
        } else if all.len() < 6000 {
            all.push(Strip { axis, lo, hi, min, max, looks });
        }
    }
    let round = |s: &&Strip| s.looks.count_ones() >= 3 && s.hi - s.lo > SHORT && (s.max - s.min).min_element() > 0.012;
    all.iter().filter(round).map(|s| { let c = (s.min + s.max) * 0.5; Bar { axis: s.axis, a: whole(s.lo, c, s.axis), b: whole(s.hi, c, s.axis) } }).collect()
}

/// The bars of a whole train, its sections where the front one's straight frame has them: who rides in one stands in that
/// frame too, whatever way the joint is bent.
pub fn of_train(parts: &[(std::sync::Arc<VehicleType>, Vec3)]) -> Vec<Bar> {
    parts.iter().flat_map(|(ty, at)| of(ty).into_iter().map(|b| Bar { axis: b.axis, a: b.a + *at, b: b.b + *at })).collect()
}

/// The bars of one section: those of its doors and whatever else moves left out.
pub fn of(ty: &VehicleType) -> Vec<Bar> {
    let still = ty.meshes.iter().filter(|m| ty.model.meshes.get(m.def_index).is_none_or(|d| d.animations.is_empty() && d.anim_parent.is_none() && !d.is_shadow));
    bars(still.flat_map(|m| m.data.indices.chunks_exact(3).filter_map(|t| Some([*m.data.positions.get(t[0] as usize)?, *m.data.positions.get(t[1] as usize)?, *m.data.positions.get(t[2] as usize)?]))))
}

/// What the seats themselves give to hold on to: the top of each one's back, as a short bar. `seats`: the hip, the way it
/// looks (degrees), its floor.
pub fn of_seats(seats: impl Iterator<Item = (Vec3, f32, f32)>) -> Vec<Bar> {
    seats
        .map(|(hip, rot, floor)| {
            let h = rot.to_radians();
            let (right, fwd) = (Vec2::new(h.cos(), -h.sin()), Vec2::new(h.sin(), h.cos()));
            let c = hip.truncate() - fwd * 0.2;
            let axis = if right.x.abs() > right.y.abs() { 0 } else { 1 };
            let z = (hip.z + 0.52).clamp(floor + 0.9, floor + 1.25);
            let mut half = Vec3::ZERO;
            half[axis] = 0.19;
            Bar { axis, a: c.extend(z) - half, b: c.extend(z) + half }
        })
        .collect()
}

/// `place` for whichever way they may turn for it: the place, and how far round they have to (degrees).
pub fn best(bars: &[Bar], feet: Vec3, heading: f32, arm: f32, tall: f32, id: u32) -> Option<(Vec3, f32)> {
    [0.0f32, 50.0, -50.0, 100.0, -100.0, 150.0, -150.0].into_iter().find_map(|t| place(bars, feet, heading + t, arm, tall, id).map(|p| (p, t)))
}

/// Where somebody who stands at `feet` and looks along `heading` (degrees, the bus's frame) gets hold of a bar: the
/// place on it, in the bus's frame. `arm`: how far a hand gets from the shoulder, `tall`: their size (1: 1.75 m).
pub fn place(bars: &[Bar], feet: Vec3, heading: f32, arm: f32, tall: f32, id: u32) -> Option<Vec3> {
    let h = heading.to_radians();
    let (right, fwd) = (Vec3::new(h.cos(), -h.sin(), 0.0), Vec3::new(h.sin(), h.cos(), 0.0));
    let own = (id % 7) as f32 * 0.035 - 0.1; // (not every hand at the same height)
    let mut best: Option<(f32, Vec3)> = None;
    for b in bars {
        for side in [-1.0, 1.0] {
            let shoulder = feet + right * (side * 0.18 * tall) + Vec3::Z * (1.43 * tall);
            let mut p = shoulder;
            (p.x, p.y, p.z) = match b.axis {
                0 => (shoulder.x.clamp(b.a.x, b.b.x), b.a.y, b.a.z),
                1 => (b.a.x, (shoulder.y + 0.1).clamp(b.a.y, b.b.y), b.a.z),
                _ => (b.a.x, b.a.y, (shoulder.z + own).clamp(b.a.z, b.b.z)),
            };
            let (v, up) = (p - shoulder, p.z - feet.z);
            let (ahead, out) = (v.dot(fwd), v.dot(right) * side);
            let d = v.length();
            if !(0.16..arm).contains(&d) || !(0.85 * tall..2.15 * tall).contains(&up) || ahead < -0.12 || out < -0.2 {
                continue;
            }
            // (rather ahead of them than beside)
            // (and rather a bar at the height of the chest than the back of a seat)
            let score = d - 0.3 * ahead + (1.05 * tall - up).max(0.0) * 0.8;
            if best.is_none_or(|w| score < w.0) {
                best = Some((score, p));
            }
        }
    }
    best.map(|w| w.1)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A tube of eight sides along `axis`.
    fn tube(axis: usize, lo: f32, hi: f32, c: Vec2, r: f32) -> Vec<[Vec3; 3]> {
        let at = |k: i32, z: f32| {
            let a = k as f32 * std::f32::consts::FRAC_PI_4;
            whole(z, c + Vec2::new(a.cos(), a.sin()) * r, axis)
        };
        (0..8).flat_map(|k| [[at(k, lo), at(k + 1, lo), at(k + 1, hi)], [at(k, lo), at(k + 1, hi), at(k, hi)]]).collect()
    }

    #[test]
    fn a_pole_is_a_bar_and_a_wall_is_none() {
        let mut t = tube(2, 0.4, 2.3, Vec2::new(0.3, 1.0), 0.018);
        t.extend(tube(1, -3.0, 2.0, Vec2::new(-0.4, 2.2), 0.018));
        let w = |x: f32, z: f32| Vec3::new(x, 4.0, z);
        t.extend([[w(-1.0, 0.0), w(1.0, 0.0), w(1.0, 2.0)], [w(-1.0, 0.0), w(-1.0, 0.04), w(1.0, 0.04)]]);
        let all = bars(t.into_iter());
        assert_eq!(all.len(), 2, "{all:?}");
        assert!((all[0].a - Vec3::new(0.3, 1.0, 0.4)).length() < 0.01 && (all[1].b - Vec3::new(-0.4, 2.0, 2.2)).length() < 0.01);
        // beside the pole the hand is on it, a long way off there is nothing to hold
        let p = place(&all, Vec3::new(0.0, 0.7, 0.4), 0.0, 0.56, 1.0, 3).unwrap();
        assert!((p.x - 0.3).abs() < 0.01 && (p.y - 1.0).abs() < 0.01, "{p}");
        assert_eq!(place(&all, Vec3::new(1.1, -6.0, 0.4), 0.0, 0.56, 1.0, 3), None);
    }

    #[test]
    fn with_no_bar_about_a_seat_will_do() {
        // (two seats one behind the other, somebody in the aisle beside them who looks away)
        let seats = of_seats([(Vec3::new(0.8, 1.0, 0.85), 0.0, 0.4), (Vec3::new(0.8, 1.8, 0.85), 0.0, 0.4)].into_iter());
        let feet = Vec3::new(0.25, 0.6, 0.4);
        assert_eq!(place(&seats, feet, -90.0, 0.62, 1.0, 3), None);
        let (p, turn) = best(&seats, feet, -90.0, 0.62, 1.0, 3).expect("the back of a seat");
        assert!(turn != 0.0 && (p.z - 1.37).abs() < 0.01 && (0.6..=1.0).contains(&p.x), "{p} {turn}");
    }

    /// FEDITOR_TEST_BUSES=<.bus files, a | between them>: how many bars each has, and how many of its standing places reach one.
    #[test]
    fn bars_of_real_buses() {
        let Ok(all) = std::env::var("FEDITOR_TEST_BUSES") else { return };
        for f in all.split('|') {
            let Ok(ty) = VehicleType::load(std::path::Path::new(&std::env::var("OMSI_ROOT").unwrap_or_default()), std::path::Path::new(f)) else { println!("{f}: not read"); continue };
            let t0 = std::time::Instant::now();
            let b = of(&ty);
            let ms = t0.elapsed().as_millis();
            println!("{f}: {} bars ({ms} ms) {:?}", b.len(), &b[..b.len().min(4)]);
            if let Some(c) = omsi_sim::people::cabin::Cabin::load_train(&[(&ty.def, Vec3::ZERO, f32::INFINITY)]) {
                let stand: Vec<_> = c.seats.iter().filter(|s| !s.seated).collect();
                let n = stand.iter().enumerate().filter(|(k, s)| place(&b, s.pos, s.rot, 0.58, 1.0, *k as u32).is_some()).count();
                println!("  {} standing places, {n} with a bar in reach", stand.len());
            }
        }
    }
}
