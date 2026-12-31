//! A car of the traffic, a bus or a train that runs somebody down: where on its body, which way it pushes and how fast.
//! The fall is the people's own (`people`): they take `OoTraffic::strikes` after the traffic's step.

use glam::{DVec2, DVec3};

use super::OoTraffic;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Strike {
    /// Where the person stood, as in `TrafficSim::people`.
    pub at: DVec3,
    /// The point of the body that hit them, at about hip height.
    pub point: DVec3,
    /// Which way they are pushed (of length 1).
    pub dir: DVec2,
    /// How fast the body came at them (m/s).
    pub speed: f32,
    /// The vehicle, and what it weighs (t).
    pub car: u64,
    pub mass: f32,
}

/// Somebody's radius (m).
const BODY: f64 = 0.24;
/// Below this (m/s) one is pushed aside, not knocked down.
const LEAST: f64 = 1.2;
/// From this speed on its front reaches so far (m): the people's step keeps everybody 0.28 clear of a vehicle, and with many
/// steps a second a slow car came no nearer in one of them: it pushed them along before it.
const REACH: (f64, f64) = (2.2, 0.3);
/// The same vehicle does not hit somebody at the same place again for so long (s), and how near that is (m).
const AGAIN: (f32, f64) = (3.0, 4.0);

/// A body on the road as seen from above.
#[derive(Debug, Clone, Copy)]
pub struct Block {
    pub center: DVec2,
    pub fwd: DVec2,
    pub half_len: f64,
    pub half_w: f64,
    /// Its speed along `fwd` (m/s).
    pub v: f64,
}

/// Does `b` hit somebody at `p` who goes at `pv`? The point on its outline, the push and the speed of it.
pub fn hits(b: &Block, p: DVec2, pv: DVec2) -> Option<(DVec2, DVec2, f64)> {
    let right = DVec2::new(b.fwd.y, -b.fwd.x);
    let rel = p - b.center;
    let (y, x) = (rel.dot(b.fwd), rel.dot(right));
    let before = if b.v.abs() >= REACH.0 { REACH.1 } else { BODY };
    if y * b.v.signum() > b.half_len + before || y * b.v.signum() < -b.half_len - BODY || x.abs() > b.half_w + BODY {
        return None;
    }
    let closing = |n: DVec2| (b.fwd * b.v - pv).dot(n);
    // (where it comes from counts, not only which side is nearest: at 15 m/s a step takes the bumper 30 cm on)
    let lead = b.fwd * b.v.signum();
    let depth = b.half_len - y * b.v.signum();
    let front = depth < (b.v.abs() * 0.12 + 0.6).min(b.half_len) && x.abs() < b.half_w + BODY * 0.5;
    let (n, point) = if front {
        // (off the middle of the bonnet they go off to that side)
        let n = (lead + right * (0.55 * x / b.half_w.max(0.3))).normalize();
        (n, b.center + lead * b.half_len + right * x.clamp(-b.half_w, b.half_w))
    } else {
        let n = right * if x < 0.0 { -1.0 } else { 1.0 };
        (n, b.center + n * b.half_w + b.fwd * y.clamp(-b.half_len, b.half_len))
    };
    let v = closing(if front { lead } else { n });
    (v > LEAST).then_some((point, n, v))
}

/// After each step: who has been run down. Nobody on foot, or nobody driving: nothing to do.
pub fn look(t: &mut OoTraffic) {
    let now = t.sim.time;
    t.struck.retain(|s| now - s.2 < AGAIN.0);
    if t.sim.people.is_empty() {
        t.strikes.clear();
        return;
    }
    // (not taken for a while: the people are switched off)
    if t.strikes.len() > 64 {
        t.strikes.clear();
    }
    for f in t.sim.footprints() {
        if (f.speed.abs() as f64) < LEAST {
            continue;
        }
        let b = Block { center: f.center, fwd: f.fwd, half_len: f.half_len, half_w: f.half_w, v: f.speed as f64 };
        for (p, pv, _) in &t.sim.people {
            let d = p.truncate() - b.center;
            if d.length_squared() > (b.half_len + 2.0).powi(2) || (p.z - f.z).abs() > 1.8 {
                continue;
            }
            let Some((at, dir, speed)) = hits(&b, p.truncate(), *pv) else { continue };
            let Some(c) = t.sim.cars.get(f.car) else { continue };
            if t.struck.iter().any(|s| s.0 == c.id && (s.1 - *p).length() < AGAIN.1) {
                continue;
            }
            t.struck.push((c.id, *p, now));
            let mass = (c.vehicle.ty.def.mass as f32).clamp(0.08, 200.0);
            // (a bonnet at knee to hip height, a bus's front up to the chest)
            let high = if mass > 5.0 { 1.0 } else { 0.7 };
            t.strikes.push(Strike { at: *p, point: at.extend(p.z + high), dir, speed: speed as f32, car: c.id, mass });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn car(v: f64) -> Block {
        Block { center: DVec2::ZERO, fwd: DVec2::Y, half_len: 2.2, half_w: 0.9, v }
    }

    #[test]
    fn from_the_front_they_go_the_way_the_car_goes() {
        let (at, dir, v) = hits(&car(10.0), DVec2::new(0.0, 2.3), DVec2::ZERO).unwrap();
        assert!((at - DVec2::new(0.0, 2.2)).length() < 1e-9 && (dir - DVec2::Y).length() < 1e-9 && (v - 10.0).abs() < 1e-9);
        // off the corner: forwards and out to that side
        let (_, dir, _) = hits(&car(10.0), DVec2::new(0.8, 2.3), DVec2::ZERO).unwrap();
        assert!(dir.x > 0.3 && dir.y > 0.7 && (dir.length() - 1.0).abs() < 1e-9);
        // backing up: backwards
        let (at, dir, _) = hits(&car(-3.0), DVec2::new(0.0, -2.3), DVec2::ZERO).unwrap();
        assert!(dir.y < -0.9 && at.y < 0.0);
    }

    /// As the frame goes: the car moves, whoever it hits is looked for, the crowd makes room.
    #[test]
    fn a_car_hits_whoever_stands_before_it_at_any_frame_rate() {
        use omsi_sim::crowd::{self, CrowdParams, Walker};
        for kmh in [9.0, 16.0, 30.0, 50.0, 90.0] {
            for fps in [20.0, 60.0, 144.0, 240.0] {
                for x in [0.0, 0.6, -0.8] {
                    let (v, dt) = (kmh / 3.6, 1.0 / fps);
                    let mut b = car(v);
                    let mut w = [Walker::new(DVec2::new(x, 6.0), 0.28, 0)];
                    let hit = (0..(4.0 * fps) as usize).find_map(|_| {
                        b.center.y += v * dt;
                        let hit = hits(&b, w[0].pos, w[0].vel);
                        let block = crowd::Block { center: b.center, half: DVec2::new(b.half_w, b.half_len), heading: 0.0, vel: b.fwd * v };
                        crowd::step(&mut w, &[block], &CrowdParams::default(), dt);
                        hit
                    });
                    let Some((_, n, is)) = hit else { panic!("{kmh} km/h, {fps} a second, {x} m off the middle: pushed along, not hit") };
                    assert!(n.y > 0.7 && is > v * 0.6, "{kmh} km/h, {fps} a second: {n} at {is}");
                }
            }
        }
    }

    #[test]
    fn who_walks_along_beside_or_is_only_touched_is_not_run_down() {
        assert!(hits(&car(10.0), DVec2::new(1.5, 0.0), DVec2::ZERO).is_none(), "beside it");
        assert!(hits(&car(10.0), DVec2::new(1.0, -1.0), DVec2::ZERO).is_none(), "it slides by");
        assert!(hits(&car(1.0), DVec2::new(0.0, 2.3), DVec2::ZERO).is_none(), "at walking pace");
        assert!(hits(&car(3.0), DVec2::new(0.0, 2.3), DVec2::Y * 2.5).is_none(), "he runs ahead of it");
        // into its side, running
        let (_, dir, v) = hits(&car(8.0), DVec2::new(1.0, -1.0), DVec2::new(-3.0, 0.0)).unwrap();
        assert!(dir.x > 0.99 && (v - 3.0).abs() < 1e-9);
    }
}
