//! The dogs of those who walk one (`folk::LEAD`): each keeps beside whoever holds its lead and never gets further than the
//! lead lets it, sniffs here and there, and sits down when they stand. A dog comes and goes with its person.

use super::{Around, Dice, OoWildMover, OoWildThing, at, shape::Shape};
use glam::{Mat4, Quat, Vec2, Vec3};

/// Poses: number = lod * 100 + breed * 20 + pose; the walk in eight.
const WALK: i32 = 8;
const STAND: i32 = 8;
const SIT: i32 = 9;
const SNIFF: i32 = 10;

const LEAD: f32 = 1.7;
const SEEN: f32 = 110.0;
const BREEDS: usize = 5;

struct Dog {
    who: u64,
    breed: usize,
    size: f32,
    pos: Vec3,
    heading: f32,
    speed: f32,
    gait: f32,
    /// how long its person has stood; sniffs for so long yet, and not again before
    still: f32,
    sniffs: f32,
    next: f32,
    side: f32,
    wander: f32,
    hand: Vec3,
    dice: Dice,
}

#[derive(Default)]
pub struct Dogs {
    all: Vec<Dog>,
}

fn wrap(a: f32) -> f32 {
    (a + std::f32::consts::PI).rem_euclid(std::f32::consts::TAU) - std::f32::consts::PI
}

impl Dogs {
    pub fn clear(&mut self) {
        self.all.clear();
    }

    pub fn step(&mut self, a: &Around) {
        let dt = a.view.dt.clamp(0.0, 0.1);
        self.all.retain(|d| a.movers.iter().any(|m| m.kind == 2 && m.id == d.who));
        for m in a.movers.iter().filter(|m| m.kind == 2) {
            let feet = Vec3::new(m.x, m.y, m.z);
            let (s, c) = m.heading.to_radians().sin_cos();
            let (ahead, right) = (Vec2::new(s, c), Vec2::new(c, -s));
            let k = match self.all.iter().position(|d| d.who == m.id) {
                Some(k) => k,
                None => {
                    let mut dice = Dice::new(m.id);
                    dice.next();
                    let side = dice.range(0.35, 0.75);
                    self.all.push(Dog {
                        who: m.id,
                        breed: dice.below(BREEDS),
                        size: dice.range(0.92, 1.08),
                        pos: feet + (right * side + ahead * 0.5).extend(0.0),
                        heading: m.heading.to_radians(),
                        speed: 0.0,
                        gait: 0.0,
                        still: 0.0,
                        sniffs: 0.0,
                        next: dice.range(3.0, 12.0),
                        side,
                        wander: dice.f() * 6.0,
                        hand: feet,
                        dice,
                    });
                    self.all.len() - 1
                }
            };
            let d = &mut self.all[k];
            if d.pos.distance(feet) > 6.0 {
                // (its person was put somewhere else)
                d.pos = feet + (right * d.side).extend(0.0);
            }
            d.hand = feet + (right * 0.33 + ahead * 0.24).extend(0.86);
            if dt <= 0.0 {
                continue;
            }
            d.still = if m.speed < 0.15 { d.still + dt } else { 0.0 };
            d.wander += dt;
            d.next -= dt;
            d.sniffs -= dt;
            let here = d.pos.truncate();
            let off = here.distance(feet.truncate());
            if d.next < 0.0 && d.still <= 0.0 && off < 1.0 {
                d.sniffs = d.dice.range(0.8, 2.2);
                d.next = d.sniffs + d.dice.range(5.0, 18.0);
            }
            if off > LEAD - 0.25 {
                d.sniffs = d.sniffs.min(0.0); // (pulled along)
            }
            // where it would be: beside them, a little ahead, now more and now less
            let want = feet.truncate() + right * (d.side + 0.12 * (d.wander * 0.7).sin()) + ahead * (0.55 + 0.35 * (d.wander * 0.43).sin());
            let to = want - here;
            let goes = d.sniffs <= 0.0 && (d.still < 1.0 || to.length() > 0.7);
            let fast = if goes { (m.speed + to.dot(ahead) * 1.6).clamp(0.0, 3.2).max((to.length() - 0.3).clamp(0.0, 1.5)) } else { 0.0 };
            d.speed += (fast - d.speed).clamp(-6.0 * dt, 4.0 * dt);
            if d.speed > 0.05 {
                let aim = want + ahead * (0.8 * m.speed) - here;
                d.heading += wrap(aim.x.atan2(aim.y) - d.heading).clamp(-5.0 * dt, 5.0 * dt);
            }
            let mut q = here + Vec2::new(d.heading.sin(), d.heading.cos()) * d.speed * dt;
            // the lead is as long as it is, and nobody is walked through
            let from = q - feet.truncate();
            let l = from.length();
            if l > LEAD {
                q = feet.truncate() + from / l * LEAD;
            } else if l < 0.34 {
                q = feet.truncate() + from.normalize_or(right) * 0.34;
            }
            d.gait += q.distance(here) / (0.62 * SIZES[d.breed]);
            let z = (a.ground)(q, feet.z).filter(|z| (z - feet.z).abs() < 0.4).unwrap_or(feet.z);
            d.pos = q.extend(d.pos.z + (z - d.pos.z).clamp(-1.5 * dt, 1.5 * dt));
        }
    }

    /// As others see them.
    pub fn tell(&self, out: &mut Vec<OoWildMover>) {
        out.extend(self.all.iter().map(|d| OoWildMover { id: d.who | 1 << 60, x: d.pos.x, y: d.pos.y, z: d.pos.z, speed: 1.0, ..Default::default() }));
    }

    pub fn show(&self, a: &Around, out: &mut Vec<OoWildThing>) {
        for d in &self.all {
            let far = d.pos.distance(a.eye);
            if far > SEEN {
                continue;
            }
            let pose = if d.sniffs > 0.0 && d.speed < 0.3 {
                SNIFF
            } else if d.speed > 0.12 {
                (d.gait * WALK as f32) as i32 % WALK
            } else if d.still > 4.0 {
                SIT
            } else {
                STAND
            };
            let lod = if far > 25.0 { 100 } else { 0 };
            let m = at(d.pos, d.heading, 0.0, 0.0);
            out.push(OoWildThing { mesh: 1000 + lod + d.breed as i32 * 20 + pose, m: (m * Mat4::from_scale(Vec3::splat(d.size))).to_cols_array() });
            if far < 45.0 {
                // the lead: two straight pieces that hang between the hand and the neck, the less the further the dog is
                let k = SIZES[d.breed] * d.size;
                let neck = m.transform_point3(match pose {
                    SNIFF => Vec3::new(0.0, 0.33, 0.4),
                    SIT => Vec3::new(0.0, 0.2, 0.66),
                    _ => Vec3::new(0.0, 0.33, 0.58),
                } * k);
                let slack = (LEAD + 0.15 - d.hand.distance(neck)).clamp(0.02, 0.8);
                let mid = (d.hand + neck) * 0.5 - Vec3::Z * slack * 0.45;
                let mid = mid.with_z(mid.z.max(d.pos.z + 0.04));
                for (p, q) in [(d.hand, mid), (mid, neck)] {
                    let way = q - p;
                    let m = Mat4::from_scale_rotation_translation(Vec3::new(1.0, way.length(), 1.0), Quat::from_rotation_arc(Vec3::Y, way.normalize_or(Vec3::Y)), p);
                    out.push(OoWildThing { mesh: 1900, m: m.to_cols_array() });
                }
            }
        }
    }
}

/// A piece of a lead, 1 m along y.
pub fn lead(k: i32) -> Option<Shape> {
    let mut s = Shape::default();
    s.colour(0x8E2A24).bar(Vec3::ZERO, Vec3::Y, 0.006, 0.006, 3);
    (k == 0).then_some(s)
}

struct Look {
    coat: u32,
    back: u32,
    paws: u32,
    /// how long the legs are, how wide the body, how long the snout (1: a labrador's), ears that stand, a tail that does
    legs: f32,
    girth: f32,
    snout: f32,
    ears_up: bool,
    tail_up: bool,
}

const SIZES: [f32; BREEDS] = [1.0, 1.08, 0.58, 0.55, 0.95];
const LOOKS: [Look; BREEDS] = [
    Look { coat: 0xC9A468, back: 0xB98F52, paws: 0xC9A468, legs: 1.0, girth: 1.0, snout: 1.0, ears_up: false, tail_up: false },
    Look { coat: 0xA9783F, back: 0x2B2622, paws: 0xA9783F, legs: 1.0, girth: 0.95, snout: 1.15, ears_up: true, tail_up: false },
    Look { coat: 0xEDEAE2, back: 0xE6E1D6, paws: 0xEDEAE2, legs: 0.85, girth: 1.15, snout: 0.7, ears_up: true, tail_up: true },
    Look { coat: 0x6E3F22, back: 0x5C331B, paws: 0x8A5A34, legs: 0.5, girth: 0.9, snout: 1.15, ears_up: false, tail_up: false },
    Look { coat: 0x232222, back: 0x1B1A1A, paws: 0x232222, legs: 1.02, girth: 1.0, snout: 1.0, ears_up: false, tail_up: true },
];

pub fn mesh(k: i32) -> Option<Shape> {
    let (far, breed, pose) = (k >= 100, (k % 100 / 20) as usize, k % 20);
    let l = LOOKS.get(breed).filter(|_| k < 200 && pose <= SNIFF)?;
    let (n, cuts) = if far { (6, 0) } else { (9, 1) };
    let r = |x: f32, y: f32| Vec2::new(x, y) * l.girth;
    let p = |x: f32, y: f32, z: f32| Vec3::new(x, y, z);
    let mut s = Shape::default();
    let sits = pose == SIT;
    let hip = 0.43 * l.legs; // (the height of the joints over the ground)
    let (rear, front) = if sits { (0.14, hip + 0.05) } else { (hip, hip) };
    let (ry, fy) = if sits { (-0.13, 0.16) } else { (-0.27, 0.21) };
    // the trunk: a deep chest, half of the height at the withers, and the belly drawn up to the loins
    let at = |t: f32| (ry + (fy - ry) * t, rear + (front - rear) * t);
    let g = l.girth;
    let trunk = |up: f32, k: f32| {
        let (a, b, c) = (at(0.32), at(0.68), at(1.0));
        [
            (p(0.0, ry - 0.095, rear + 0.05 * g + up), r(0.038, 0.045) * k),
            (p(0.0, ry - 0.02, rear + 0.042 * g + up), r(0.088, 0.094) * k),
            (p(0.0, a.0, a.1 + 0.042 * g + up), r(0.082, 0.084) * k),
            (p(0.0, b.0, b.1 + 0.012 * g + up), r(0.101, 0.122) * k),
            (p(0.0, c.0, c.1 + 0.008 * g + up), r(0.098, 0.14) * k),
            (p(0.0, c.0 + 0.085, c.1 + 0.04 * g + up), r(0.066, 0.096) * k),
        ]
    };
    s.colour(l.coat).flow(&trunk(0.0, 1.0), cuts, n);
    if l.back != l.coat {
        // (the same once more, a little higher: the back has its own colour)
        s.colour(l.back).flow(&trunk(0.012, 0.975)[..5], cuts, n);
    }
    // the neck and the head
    let head = match pose {
        SNIFF => p(0.0, fy + 0.27, 0.14),
        SIT => p(0.0, fy + 0.13, front + 0.22),
        _ => p(0.0, fy + 0.2, front + 0.175),
    };
    let way = if pose == SNIFF { p(0.0, 0.75, -0.65) } else { p(0.0, 1.0, -0.14) }.normalize();
    let up = Vec3::X.cross(way).normalize();
    let nape = p(0.0, fy + 0.035, front + 0.045);
    let under = head - way * 0.045 - up * 0.012;
    s.colour(l.coat).flow(&[(nape, r(0.079, 0.1)), (nape.lerp(under, 0.55) + Vec3::Z * if pose == SNIFF { 0.03 } else { 0.0 }, r(0.06, 0.068)), (under, r(0.053, 0.058))], cuts, n.min(8));
    // the skull, the step down before the eyes, the snout as long as the skull
    let long = 0.115 * l.snout;
    s.flow(&[
        (head - way * 0.085, r(0.026, 0.03)),
        (head - way * 0.04, r(0.066, 0.064)),
        (head + way * 0.012, r(0.07, 0.066)),
        (head + way * 0.052 - up * 0.008, r(0.051, 0.05)),
        (head + way * 0.072 - up * 0.021, r(0.036, 0.037)),
        (head + way * (0.065 + long * 0.65) - up * 0.022, r(0.0315, 0.033)),
        (head + way * (0.066 + long) - up * 0.018, r(0.023, 0.026)),
    ], cuts, n);
    let nose = head + way * (0.06 + long) - up * 0.003;
    let skip = usize::from(far); // (a ring less from afar)
    s.colour(0x141212).flow(&[(nose, Vec2::new(0.015, 0.012)), (nose + way * 0.012, Vec2::new(0.0165, 0.0125)), (nose + way * 0.02 - up * 0.003, Vec2::new(0.009, 0.007))][skip..], 0, if far { 4 } else { 6 });
    if !far {
        for side in [-1.0, 1.0f32] {
            let e = head + way * 0.046 + up * 0.026 + Vec3::X * side * 0.041 * g;
            s.skin(&[(e, Vec2::splat(0.0105)), (e + (way + Vec3::X * side * 0.8) * 0.006, Vec2::splat(0.0075)), (e + (way + Vec3::X * side * 0.8) * 0.0085, Vec2::splat(0.003))], 6);
        }
    }
    s.colour(l.back);
    for side in [-1.0, 1.0f32] {
        let x = Vec3::X * side;
        if l.ears_up {
            let e = head - way * 0.03 + x * 0.042 * g + up * 0.045;
            s.flow(&[(e, Vec2::new(0.03, 0.014)), (e + up * 0.05 + x * 0.008, Vec2::new(0.021, 0.009)), (e + up * 0.1 + x * 0.012 + way * 0.006, Vec2::new(0.003, 0.002))], 0, if far { 4 } else { 6 });
        } else {
            // it hangs from the side of the skull, wider below
            let e = head - way * 0.018 + x * 0.055 * g + up * 0.046;
            let row = |down: f32, out: f32, half: f32, on: f32| -> Vec<Vec3> {
                let c = e - up * down + x * out + way * on;
                if far { vec![c - way * half, c + way * half] } else { vec![c - way * half, c + x * 0.008, c + way * half] }
            };
            s.sheet(&[row(0.0, 0.0, 0.03, 0.0), row(0.028, 0.02, 0.036, 0.006), row(0.072, 0.02, 0.03, 0.014), row(0.098, 0.014, 0.011, 0.02)]);
        }
    }
    // the tail
    let t = p(0.0, ry - 0.07, rear + 0.07 * g);
    let tail = if sits {
        [(t, 0.026), (p(0.01, ry - 0.17, 0.07), 0.022), (p(0.03, ry - 0.27, 0.025), 0.016), (p(0.07, ry - 0.35, 0.02), 0.005)]
    } else if l.tail_up {
        [(t, 0.024), (p(0.0, ry - 0.13, rear + 0.17), 0.019), (p(0.0, ry - 0.14, rear + 0.27), 0.014), (p(0.0, ry - 0.1, rear + 0.34), 0.005)]
    } else {
        [(t, 0.029), (p(0.0, ry - 0.16, rear + 0.01), 0.024), (p(0.0, ry - 0.25, rear - 0.07), 0.018), (p(0.0, ry - 0.34, rear - 0.1), 0.005)]
    };
    s.flow(&tail.map(|(p, r)| (p, Vec2::splat(r * (0.75 + 0.25 * l.legs)))), 0, if far { 4 } else { 6 });
    // the legs: a diagonal pair swings together
    let sides = if far { 4 } else { 6 };
    let leg = |r: [(Vec3, Vec2); 5]| if far { vec![r[0], r[2], r[3], r[4]] } else { r.to_vec() };
    let h = l.legs;
    for (is_front, y) in [(true, fy + 0.01), (false, ry)] {
        for side in [-1.0, 1.0f32] {
            let x = side * if is_front { 0.066 } else { 0.06 } * g;
            if sits && !is_front {
                // the thigh lies along the flank, the foot flat ahead of it
                s.colour(l.coat).flow(&[(p(x * 1.1, ry - 0.045, 0.13), r(0.045, 0.07)), (p(x * 1.5, ry + 0.06, 0.13), r(0.052, 0.08)), (p(x * 1.6, ry + 0.16, 0.1), r(0.034, 0.045))], cuts, sides);
                s.bar(p(x * 1.6, ry + 0.17, 0.095), p(x * 1.55, ry + 0.05, 0.035), 0.032 * g, 0.022 * g, sides);
                s.colour(l.paws).flow(&[(p(x * 1.55, ry + 0.02, 0.026), r(0.019, 0.02)), (p(x * 1.6, ry + 0.16, 0.022), r(0.022, 0.019)), (p(x * 1.62, ry + 0.215, 0.018), r(0.026, 0.017)), (p(x * 1.62, ry + 0.245, 0.013), r(0.014, 0.01))], 0, sides);
                continue;
            }
            let turn = pose as f32 / WALK as f32 * std::f32::consts::TAU + if is_front == (side < 0.0) { 0.0 } else { std::f32::consts::PI };
            let (sw, lift) = if pose >= WALK { (0.0, 0.0) } else { (turn.sin() * 0.13 * h, turn.cos().max(0.0) * 0.055 * h) };
            let top = p(x, y, if is_front { front } else { rear });
            let stand = if is_front { 0.012 } else { -0.045 } * h;
            let foot = p(x, y + sw + stand, 0.03 + lift);
            let down = |t: f32, ahead: f32| top.lerp(foot, t) + Vec3::Y * ahead * h;
            s.colour(l.coat);
            if is_front {
                // shoulder, elbow, wrist
                s.flow(&leg([(top + Vec3::Z * 0.05 * g, r(0.03, 0.062)), (down(0.12, -0.008), r(0.041, 0.056)), (down(0.38, -0.02), r(0.03, 0.036)), (down(0.72, 0.006 + lift * 1.1), r(0.0235, 0.0245)), (foot, r(0.022, 0.022))]), cuts, sides);
            } else {
                // thigh, knee, hock
                s.flow(&leg([(top + Vec3::new(0.0, 0.005, 0.06 * g), r(0.036, 0.075)), (down(0.14, 0.022), r(0.047, 0.078)), (down(0.43, 0.056 + lift * 0.6), r(0.034, 0.048)), (down(0.7, -0.028 - lift * 0.5), r(0.02, 0.026)), (foot - Vec3::Y * 0.006, r(0.021, 0.021))]), cuts, sides);
            }
            s.colour(l.paws).flow(&[(foot + p(0.0, -0.024, -0.004), r(0.02, 0.02)), (foot + p(0.0, 0.022, -0.008), r(0.028, 0.021)), (foot + p(0.0, 0.055, -0.014), r(0.017, 0.013))][skip..], 0, sides);
        }
    }
    s.scale(SIZES[breed]);
    Some(s)
}

#[cfg(test)]
mod tests {
    use super::super::{BIRDS, DOGS, OoWild, OoWildPlace, OoWildView, place};
    use super::*;

    fn flat(_: Vec2, _: f32) -> Option<f32> {
        Some(0.0)
    }

    #[test]
    fn it_keeps_beside_them_within_its_lead_and_sits_when_they_stand() {
        let mut w = OoWild::default();
        let v = OoWildView { dt: 0.02, hour: 12.0, what: DOGS, ..Default::default() };
        for who in 1..30u64 {
            let (mut p, mut h) = (Vec2::new(5.0, 5.0), 0.0f32);
            let mut was: Option<Vec3> = None;
            let (mut sniffed, mut lagged) = (false, 0.0f32);
            for k in 0..3000 {
                let t = k as f32 * 0.02;
                // forty seconds of walking with a corner, then they stand
                let pace = if t < 40.0 { 1.3 } else { 0.0 };
                h += if (20.0..21.0).contains(&t) { 1.57 * 0.02 } else { 0.0 };
                p += Vec2::new(h.sin(), h.cos()) * pace * 0.02;
                let m = OoWildMover { id: who, x: p.x, y: p.y, heading: h.to_degrees(), wide: 0.3, long: 0.3, speed: pace, kind: 2, ..Default::default() };
                w.frame(OoWildView { x: p.x, y: p.y, z: 1.7, ..v }, &[m], &flat);
                let d = &w.dogs.all[0];
                let off = d.pos.truncate().distance(p);
                assert!((0.3..=LEAD + 0.01).contains(&off), "{who} at {t}: {off}");
                if let Some(q) = was {
                    assert!(q.distance(d.pos) < 3.6 * 0.02 + 0.03, "{who} at {t} jumps {}", q.distance(d.pos));
                }
                was = Some(d.pos);
                sniffed |= d.sniffs > 0.0;
                lagged = lagged.max(off);
            }
            assert!(sniffed && lagged > 0.9);
            assert!(w.out.iter().any(|q| q.mesh % 10 == SIT && q.mesh >= 1000 && q.mesh < 1900), "{who} sits");
        }
        w.frame(v, &[], &flat);
        assert!(w.out.is_empty());
    }

    #[test]
    fn birds_fly_from_a_dog() {
        let mut w = OoWild { places: vec![OoWildPlace { id: 1, kind: place::SQUARE, x: 30.0, ..Default::default() }], ..Default::default() };
        let v = OoWildView { dt: 0.05, hour: 12.0, what: BIRDS | DOGS, most_birds: 20, ..Default::default() };
        for _ in 0..20 {
            w.frame(v, &[], &flat);
        }
        let low = |w: &OoWild| w.out.iter().filter(|t| t.mesh < 1000 && t.m[14] < 0.01).count();
        let n = low(&w);
        assert!(n >= 5);
        let m = OoWildMover { id: 3, x: 30.0, kind: 2, ..Default::default() };
        for _ in 0..30 {
            w.frame(v, &[m], &flat);
        }
        assert!(low(&w) <= n / 2, "{} of {n}", low(&w));
    }

    #[test]
    fn meshes_stand_on_the_ground() {
        for k in (0..200).filter(|k| k % 20 <= SNIFF) {
            let s = mesh(k).unwrap();
            let (lo, hi) = s.size();
            assert!(lo.z > -0.03 && lo.z < 0.05 && hi.z < 1.0 && hi.y - lo.y < 1.5, "{k}: {lo} {hi}");
            assert!(s.i.len() / 3 < if k < 100 { 1460 } else { 590 }, "{k}: {}", s.i.len() / 3);
            assert!(s.v.iter().flatten().all(|f| f.is_finite()));
        }
    }
}
