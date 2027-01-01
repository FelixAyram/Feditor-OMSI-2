//! Somebody run down by a vehicle: a body of fourteen points held together by its bones, with joints that bend only as far
//! as they do, that falls, rolls and slides over the ground, the kerbs and the vehicles and comes to rest. Then it lies,
//! sits up and gets to its feet. No engine: a few hundred multiplications a step for each body in the air, nothing for
//! one that lies still, and nothing at all when nobody was hit. Part of `folk`.
//!
//! The figure is openOMSI's: x to its right, y ahead, z up, the origin between its feet; index 0 is the left side.

use glam::{Affine3A, DVec2, DVec3, Mat3, Quat, Vec3};
use omsi_sim::human::{Rig, SLOTS};

pub type Bones = [Affine3A; SLOTS];

const N: usize = 14;
/// Head, shoulders, elbows, wrists, hips, knees, ankles, breastbone.
const HE: usize = 0;
const SL: usize = 1;
const SR: usize = 2;
const EL: usize = 3;
const ER: usize = 4;
const WL: usize = 5;
const WR: usize = 6;
const HL: usize = 7;
const HR: usize = 8;
const KL: usize = 9;
const KR: usize = 10;
const AL: usize = 11;
const AR: usize = 12;
const CH: usize = 13;
/// What they weigh (kg) and how thick the body is there (m).
const MASS: [f64; N] = [5.0, 12.0, 12.0, 2.5, 2.5, 1.5, 1.5, 14.0, 14.0, 6.0, 6.0, 3.5, 3.5, 6.0];
const THICK: [f64; N] = [0.11, 0.10, 0.10, 0.05, 0.05, 0.045, 0.045, 0.12, 0.12, 0.06, 0.06, 0.06, 0.06, 0.06];
const WEIGHS: f64 = 92.0;
const G: f64 = 9.81;
/// The length of a small step (s), how often the joints are gone over in it, and the fastest anything moves (m/s).
const H: f64 = 1.0 / 120.0;
const OVER: usize = 8;
const FASTEST: f64 = 16.0;
/// A body still moving after so long (s) is stopped.
const LONGEST: f64 = 7.0;
/// How long a car takes a body along (s), and how fast it goes off to the side then (m/s).
const HELD: f64 = 0.4;
const ROLLS: f64 = 3.0;

/// A vehicle, or a wall: a box on the ground.
#[derive(Clone, Copy, Debug)]
pub struct Hull {
    pub mid: DVec2,
    pub fwd: DVec2,
    /// Half its width and half its length.
    pub half: DVec2,
    pub z0: f64,
    pub z1: f64,
    pub vel: DVec2,
}

impl Hull {
    fn right(&self) -> DVec2 {
        DVec2::new(self.fwd.y, -self.fwd.x)
    }
    /// Is `p`, `r` thick, in it?
    pub fn holds(&self, p: DVec3, r: f64) -> bool {
        let d = p.truncate() - self.mid;
        d.dot(self.right()).abs() < self.half.x + r && d.dot(self.fwd).abs() < self.half.y + r && p.z < self.z1 + r && p.z > self.z0 - r
    }
    /// Is it over `p`: no room to sit up there?
    fn covers(&self, p: DVec3) -> bool {
        let d = p.truncate() - self.mid;
        d.dot(self.right()).abs() < self.half.x && d.dot(self.fwd).abs() < self.half.y && self.z0 < p.z + 1.2 && self.z1 > p.z
    }
}

struct Ragdoll {
    p: [DVec3; N],
    /// where they were a small step ago
    w: [DVec3; N],
    v: [DVec3; N],
    rods: [(usize, usize, f64); 20],
    /// pairs that come no nearer than this
    apart: [(usize, usize, f64); 8],
    ground: [f64; N],
    /// how many points touch the ground, and for how long it has been all but still
    low: usize,
    rest: f64,
    still: f64,
    age: f64,
    /// how much the joints' limits still push: they let go of a body that comes to rest
    stiff: f64,
    on: bool,
    hit: f64,
    /// whether a car that drives on has touched it in this small step, and for how long it has had it before it or on its bonnet
    touched: bool,
    held: f64,
}

fn dir(v: DVec3, none: DVec3) -> DVec3 {
    v.try_normalize().unwrap_or(none)
}

/// The trunk: the middles of the shoulders and of the hips, up, right and ahead.
fn trunk(p: &[DVec3; N]) -> (DVec3, DVec3, DVec3, DVec3, DVec3) {
    let (ms, mh) = ((p[SL] + p[SR]) * 0.5, (p[HL] + p[HR]) * 0.5);
    let up = dir(ms - mh, DVec3::Z);
    let r = p[SR] - p[SL] + p[HR] - p[HL];
    let r = dir(r - up * r.dot(up), up.any_orthonormal_vector());
    (ms, mh, up, r, up.cross(r))
}

impl Ragdoll {
    fn new(p: [DVec3; N], v: [DVec3; N], floor: f64) -> Self {
        let d = |a: usize, b: usize| (p[a] - p[b]).length();
        const RODS: [(usize, usize); 20] = [
            (SL, SR), (HL, HR), (SL, HL), (SR, HR), (SL, HR), (SR, HL), (CH, SL), (CH, SR), (CH, HL), (CH, HR),
            (HE, SL), (HE, SR), (SL, EL), (SR, ER), (EL, WL), (ER, WR), (HL, KL), (HR, KR), (KL, AL), (KR, AR),
        ];
        let limb = |a: usize, b: usize, c: usize, k: f64| (a, c, k * (d(a, b) + d(b, c)));
        let apart = [
            limb(SL, EL, WL, 0.4), limb(SR, ER, WR, 0.4), limb(HL, KL, AL, 0.42), limb(HR, KR, AR, 0.42),
            (KL, KR, 0.11), (AL, AR, 0.10), (HE, HL, 0.86 * d(HE, HL)), (HE, HR, 0.86 * d(HE, HR)),
        ];
        Self { p, w: p, v, rods: RODS.map(|(a, b)| (a, b, d(a, b))), apart, ground: [floor; N], low: 0, rest: 0.0, still: 0.0, age: 0.0, stiff: 1.0, on: false, hit: 0.0, touched: false, held: 0.0 }
    }

    /// Two points apart by `c` along `n`, the lighter one further: with their speed (`false`), or put there without any.
    fn part(&mut self, a: usize, b: usize, n: DVec3, c: f64, quiet: bool) {
        let k = c / (1.0 / MASS[a] + 1.0 / MASS[b]);
        let (da, db) = (n * (k / MASS[a]), n * (-k / MASS[b]));
        self.p[a] += da;
        self.p[b] += db;
        if quiet {
            self.w[a] += da;
            self.w[b] += db;
        }
    }

    fn put(&mut self, i: usize, d: DVec3) {
        self.p[i] += d;
        self.w[i] += d;
    }

    /// `c` goes no further from `q` along `ax` than `most`.
    fn limit(&mut self, c: usize, q: usize, ax: DVec3, most: f64) {
        let over = (self.p[c] - self.p[q]).dot(ax) - most;
        if over > 0.02 {
            let k = ((over - 0.02) * 0.3).min(0.012) * self.stiff;
            self.part(c, q, ax, -k, true);
        }
    }

    /// The middle of a limb stays on the side `way` of the line between its ends (a knee does not bend forwards).
    fn hinge(&mut self, a: usize, m: usize, e: usize, way: DVec3) {
        if way.length() <= 0.5 {
            return;
        }
        let way = way.normalize();
        let c = -(self.p[m] - (self.p[a] + self.p[e]) * 0.5).dot(way);
        if c > 0.02 {
            let c = ((c - 0.02) * 0.3).min(0.01) * self.stiff;
            self.part(m, a, way, c, true);
            self.part(m, e, way, c, true);
        }
    }

    fn joints(&mut self) {
        let (ms, mh, up, r, f) = trunk(&self.p);
        for (h, k, a, side) in [(HL, KL, AL, -1.0), (HR, KR, AR, 1.0)] {
            let (l, out) = ((self.p[k] - self.p[h]).length(), r * side);
            self.limit(k, h, -f, 0.45 * l);
            self.limit(k, h, up, 0.55 * l);
            self.limit(k, h, out, 0.75 * l);
            self.limit(k, h, -out, 0.4 * l);
            let t = dir(self.p[k] - self.p[h], -up);
            self.hinge(h, k, a, f * -t.dot(up) + up * t.dot(f));
        }
        for (h, k, a, side) in [(SL, EL, WL, -1.0), (SR, ER, WR, 1.0)] {
            let (l, out) = ((self.p[k] - self.p[h]).length(), r * side);
            self.limit(k, h, -f, 0.65 * l);
            self.limit(k, h, -out, 0.55 * l);
            let t = dir(self.p[k] - self.p[h], -up);
            self.hinge(h, k, a, f * t.dot(up) - up * t.dot(f));
        }
        for ax in [f, -f] {
            let over = (self.p[HE] - ms).dot(ax) - 0.14;
            if over > 0.0 {
                self.put(HE, ax * (-(over * 0.3).min(0.01) * self.stiff));
            }
        }
        // (the limbs out of the trunk)
        for k in [EL, ER, WL, WR, KL, KR] {
            let t = ((self.p[k] - mh).dot(up) / (ms - mh).length().max(0.1)).clamp(0.0, 1.0);
            let d = self.p[k] - mh.lerp(ms, t);
            let l = d.length();
            if l < 0.15 {
                let (n, c) = (dir(d, f), ((0.15 - l) * 0.3).min(0.01) * self.stiff);
                self.put(k, n * (c * 0.6));
                for j in [SL, SR, HL, HR] {
                    self.put(j, n * (-c * 0.03));
                }
            }
        }
    }

    /// It slides over something that moves at `v`, pressed on by `c`.
    fn rub(&mut self, i: usize, v: DVec2, c: f64, h: f64) {
        let t = (self.p[i] - self.w[i]).truncate() - v * h;
        let l = t.length();
        if l > 1e-9 {
            self.p[i] -= (t * (0.8 * c / l + 0.015).min(1.0)).extend(0.0);
        }
    }

    /// `left`: seconds of the step still to come: the vehicle is not there yet.
    fn against(&mut self, i: usize, b: &Hull, left: f64, h: f64) {
        let (p, r, ri) = (self.p[i], THICK[i], b.right());
        if p.z > b.z1 + r || p.z < b.z0 - r {
            return;
        }
        let d = p.truncate() - (b.mid - b.vel * left);
        let (x, y) = (d.dot(ri), d.dot(b.fwd));
        let (gx, gy) = (b.half.x + r - x.abs(), b.half.y + r - y.abs());
        if gx <= 0.0 || gy <= 0.0 {
            return;
        }
        let (across, along) = (ri * x.signum(), b.fwd * y.signum());
        // (folded over the front of a car that does not brake it went along for as far as the car did: it rolls off to its side)
        if b.z1 - b.z0 < 0.9 && b.vel.length() > 1.0 {
            self.touched = true;
            if self.held > HELD {
                let hip = ((self.p[HL] + self.p[HR]) * 0.5).truncate() - b.mid;
                let side = if hip.dot(ri) < 0.0 { -ri } else { ri };
                self.put(i, (side * (ROLLS * h / OVER as f64)).extend(0.0));
                let over = b.z1 + r - p.z;
                if over < 0.2 {
                    self.p[i].z += over;
                    self.w[i].z = self.w[i].z.max(self.p[i].z);
                }
                self.hit = self.hit.max(b.vel.length());
                return;
            }
        }
        let over = b.z1 + r - p.z;
        if over < gx.min(gy) {
            // (on its roof: nobody stays up there)
            self.p[i].z += over;
            self.w[i].z = self.w[i].z.max(self.p[i].z);
            self.on = true;
            self.rub(i, b.vel, over * 0.05, h);
            let off = if b.half.x - x.abs() < b.half.y - y.abs() { across } else { along };
            self.p[i] += (off * (4.0 * h * h / OVER as f64)).extend(0.0);
            return;
        }
        // (under a bus there is room for whoever lies flat: it goes over them; pushed on by its front they slid before it
        //  as long as it drove)
        let under = p.z - (b.z0 - r);
        if under < gx.min(gy) && b.z0 - 2.0 * r > self.ground[i] - 0.02 {
            self.p[i].z -= under;
            self.w[i].z = self.w[i].z.min(self.p[i].z);
            return;
        }
        let (n, c) = if gx < gy { (across, gx) } else { (along, gy) };
        self.p[i] += (n * c.min(0.25)).extend(0.0);
        self.hit = self.hit.max(b.vel.length());
        // (it goes on with the vehicle, and is not flung off faster than it comes)
        let more = (self.p[i] - self.w[i]).truncate().dot(n) - b.vel.dot(n) * h;
        if more > 0.0 {
            self.w[i] += (n * more).extend(0.0);
        }
    }

    fn solve(&mut self, hulls: &[Hull], left: f64, h: f64) {
        for (a, b, l) in self.apart {
            let d = self.p[a] - self.p[b];
            if d.length() < l {
                self.part(a, b, dir(d, DVec3::Z), (l - d.length()) * 0.4, true);
            }
        }
        for (a, b, l) in self.rods {
            let d = self.p[a] - self.p[b];
            self.part(a, b, dir(d, DVec3::Z), l - d.length(), false);
        }
        for i in 0..N {
            for b in hulls {
                self.against(i, b, left, h);
            }
            let c = self.ground[i] + THICK[i] - self.p[i].z;
            if c > 0.0 {
                self.p[i].z += c;
                self.w[i].z = self.w[i].z.max(self.p[i].z); // (a body does not bounce)
                self.rub(i, DVec2::ZERO, c, h);
            }
        }
    }

    fn energy(&self) -> f64 {
        (0..N).map(|i| MASS[i] * (self.p[i] - self.w[i]).length_squared()).sum()
    }

    fn small(&mut self, hulls: &[Hull], left: f64, h: f64) {
        self.stiff = (1.0 - self.rest / 0.5).max(0.0);
        let slows = 1.0 - (if self.low < 4 { 0.35 } else { 9.0 + 25.0 * self.rest }) * h;
        for i in 0..N {
            let d = (self.v[i] * h).clamp_length_max(FASTEST * h) * slows.max(0.0);
            self.w[i] = self.p[i];
            self.p[i] += d - DVec3::Z * (G * h * h);
        }
        (self.on, self.touched, self.hit) = (false, false, 0.0);
        let before = self.energy();
        self.joints();
        for _ in 0..OVER {
            self.solve(hulls, left, h);
        }
        // (what the joints push apart must not make it faster than what it was hit by)
        let (now, most) = (self.energy(), before + WEIGHS * (self.hit * h).powi(2) + 0.02 * h * h * WEIGHS);
        let mut slow = if now > most { (most / now).sqrt() } else { 1.0 };
        let fastest = (0..N).map(|i| (self.p[i] - self.w[i]).length()).fold(0.0, f64::max) / h * slow;
        self.low = (0..N).filter(|&i| self.p[i].z <= self.ground[i] + THICK[i] + 0.01).count();
        let mean = (self.energy() / WEIGHS).sqrt() / h * slow;
        if fastest < 0.5 && self.low >= 4 {
            slow *= 0.88;
        }
        for i in 0..N {
            self.v[i] = (self.p[i] - self.w[i]) * (slow / h);
        }
        self.still = if fastest < 0.18 && !self.on { self.still + h } else { 0.0 };
        self.rest = if self.low >= 4 && !self.on && mean < 1.3 { self.rest + h } else { (self.rest - 2.0 * h).max(0.0) };
        self.held = if self.touched { self.held + h } else { (self.held - 0.5 * h).max(0.0) };
        self.age += h;
    }

    /// `dt` seconds on. `ground`: how high it is at a place, given how high it was. True: at rest.
    fn step(&mut self, dt: f64, ground: &dyn Fn(f64, f64, f64) -> f64, hulls: &[Hull]) -> bool {
        let n = (dt / H).round().clamp(1.0, 32.0);
        let h = dt / n;
        if h < 1e-5 {
            return false;
        }
        for i in 0..N {
            // (where it will be about the middle of the step: a kerb is met when it is there)
            let at = self.p[i] + self.v[i] * (dt * 0.5);
            self.ground[i] = ground(at.x, at.y, self.ground[i]);
        }
        for k in 0..n as usize {
            self.small(hulls, dt - h * (k + 1) as f64, h);
            if self.p.iter().any(|p| !p.is_finite()) {
                return true;
            }
            if self.still > 0.4 || self.rest > 1.1 || self.age > LONGEST {
                return true;
            }
        }
        false
    }
}

/// How a figure is held: where its hips are, how the trunk is turned, and where each limb points (in the world: thighs,
/// shins, upper arms, forearms, left before right; the head).
#[derive(Clone, Copy, Debug)]
pub struct Shape {
    hip: DVec3,
    trunk: Quat,
    limbs: [Vec3; 8],
    head: Vec3,
}

fn about(p: Vec3, q: Quat) -> Affine3A {
    Affine3A::from_translation(p) * Affine3A::from_quat(q) * Affine3A::from_translation(-p)
}

impl Shape {
    fn of(rig: &Rig, p: &[DVec3; N]) -> Shape {
        let (ms, mh, up, r, _) = trunk(p);
        let d = |a: usize, b: usize| dir(p[b] - p[a], -DVec3::Z).as_vec3();
        Shape {
            hip: mh,
            // (a figure's shoulders are not straight over its hips: against how they are at rest)
            trunk: (upright(up.as_vec3(), r.as_vec3()) * rest_of(rig).inverse()).normalize(),
            limbs: [d(HL, KL), d(HR, KR), d(KL, AL), d(KR, AR), d(SL, EL), d(SR, ER), d(EL, WL), d(ER, WR)],
            head: dir(p[HE] - ms, up).as_vec3(),
        }
    }

    /// Where the figure's origin is, and its turn: what it is drawn with. The bones are those of `bones`.
    pub fn root(&self, rig: &Rig) -> (DVec3, Quat) {
        (self.hip - (self.trunk * middle(rig)).as_dvec3(), self.trunk)
    }

    pub fn bones(&self, rig: &Rig) -> Bones {
        let back = self.trunk.inverse();
        let mut b = [Affine3A::IDENTITY; SLOTS];
        let mut limb = |slots: &[usize], root: Vec3, next: Vec3, end: Vec3, d1: Vec3, d2: Vec3| {
            let unit = |v: Vec3| v.normalize_or(Vec3::NEG_Z);
            let q1 = Quat::from_rotation_arc(unit(next - root), unit(back * d1));
            let m1 = about(root, q1);
            let q2 = (Quat::from_rotation_arc((q1 * unit(end - next)).normalize(), unit(back * d2)) * q1).normalize();
            let m2 = Affine3A::from_translation(m1.transform_point3(next)) * Affine3A::from_quat(q2) * Affine3A::from_translation(-next);
            b[slots[0]] = m1;
            for &s in &slots[1..] {
                b[s] = m2;
            }
        };
        for s in 0..2 {
            limb(&[s, 2 + s, 13 + s, 15 + s], rig.hip[s], rig.knee[s], rig.ankle[s], self.limbs[s], self.limbs[2 + s]);
            limb(&[4 + s, 6 + s, 11 + s], rig.shoulder[s], rig.elbow[s], rig.wrist[s], self.limbs[4 + s], self.limbs[6 + s]);
        }
        let rest = (head(rig) - (rig.shoulder[0] + rig.shoulder[1]) * 0.5).normalize_or(Vec3::Z);
        let nod = Quat::from_rotation_arc(rest, (back * self.head).normalize_or(rest));
        b[10] = about(rig.head_pivot, nod);
        b
    }

    /// `f` of the way to `to`.
    fn mix(&self, to: &Shape, f: f32) -> Shape {
        let f = f.clamp(0.0, 1.0);
        let turn = |a: Vec3, b: Vec3| {
            // (round the sphere, so that an arm that points the other way does not shrink through the shoulder)
            let q = Quat::from_rotation_arc(a.normalize_or(Vec3::NEG_Z), b.normalize_or(Vec3::NEG_Z));
            (Quat::IDENTITY.slerp(q, f) * a).normalize_or(b)
        };
        let mut limbs = self.limbs;
        for (l, t) in limbs.iter_mut().zip(to.limbs) {
            *l = turn(*l, t);
        }
        Shape { hip: self.hip.lerp(to.hip, f as f64), trunk: self.trunk.slerp(to.trunk, f), limbs, head: turn(self.head, to.head) }
    }
}

fn upright(up: Vec3, right: Vec3) -> Quat {
    Quat::from_mat3(&Mat3::from_cols(right, up.cross(right), up))
}

/// The trunk of the figure as it stands, by its points.
fn rest_of(rig: &Rig) -> Quat {
    let up = ((rig.shoulder[0] + rig.shoulder[1]) * 0.5 - middle(rig)).normalize_or(Vec3::Z);
    let r = rig.shoulder[1] - rig.shoulder[0] + rig.hip[1] - rig.hip[0];
    upright(up, (r - up * r.dot(up)).normalize_or(Vec3::X))
}

fn middle(rig: &Rig) -> Vec3 {
    (rig.hip[0] + rig.hip[1]) * 0.5
}

fn head(rig: &Rig) -> Vec3 {
    Vec3::new(rig.head_pivot.x, rig.head_pivot.y, (rig.head_pivot.z + rig.head_top.max(rig.head_pivot.z + 0.1)) * 0.5)
}

/// The points of a figure with `bones`, drawn at `at` with the turn `q`.
fn points(rig: &Rig, bones: &Bones, at: DVec3, q: Quat) -> [DVec3; N] {
    let w = |slot: usize, p: Vec3| at + (q * bones[slot].transform_point3(p)).as_dvec3();
    let chest = middle(rig).lerp((rig.shoulder[0] + rig.shoulder[1]) * 0.5, 0.65) + Vec3::Y * 0.12;
    [
        w(10, head(rig)), w(9, rig.shoulder[0]), w(9, rig.shoulder[1]), w(4, rig.elbow[0]), w(5, rig.elbow[1]), w(6, rig.wrist[0]), w(7, rig.wrist[1]),
        w(8, rig.hip[0]), w(8, rig.hip[1]), w(0, rig.knee[0]), w(1, rig.knee[1]), w(2, rig.ankle[0]), w(3, rig.ankle[1]), w(9, chest),
    ]
}

/// A moment of getting up: how high the hips are (1: standing), how far ahead they have come (m), how far the trunk leans
/// forwards (rad), and where the limbs point (outwards, ahead, up).
struct Moment {
    high: f32,
    on: f32,
    lean: f32,
    limbs: [[f32; 3]; 4],
}

const SITS: Moment = Moment { high: 0.14, on: 0.0, lean: -0.25, limbs: [[0.15, 0.9, 0.5], [0.05, 0.75, -0.6], [0.35, -0.35, -0.9], [0.1, -0.15, -1.0]] };
const KNEELS: Moment = Moment { high: 0.24, on: 0.0, lean: 0.12, limbs: [[0.15, 0.95, -0.3], [0.0, -1.0, -0.03], [0.1, 0.25, -1.0], [0.0, 0.6, -0.6]] };
const SQUATS: Moment = Moment { high: 0.5, on: 0.3, lean: 0.6, limbs: [[0.12, 0.95, 0.1], [0.0, -0.35, -0.93], [0.05, 0.2, -1.0], [0.0, 0.5, -0.8]] };
const STANDS: Moment = Moment { high: 1.0, on: 0.4, lean: 0.0, limbs: [[0.0, 0.0, -1.0], [0.0, 0.0, -1.0], [0.12, 0.0, -1.0], [0.08, 0.12, -1.0]] };

impl Moment {
    /// On ground `floor` high, near `at`, facing `fwd`.
    fn shape(&self, rig: &Rig, at: DVec2, floor: f64, fwd: DVec2) -> Shape {
        let h = middle(rig).z;
        let (f, r) = (fwd.extend(0.0).as_vec3(), Vec3::new(fwd.y as f32, -fwd.x as f32, 0.0));
        let turn = Quat::from_mat3(&Mat3::from_cols(r, f, Vec3::Z)) * Quat::from_rotation_x(-self.lean);
        let mut limbs = [Vec3::NEG_Z; 8];
        for (k, l) in limbs.iter_mut().enumerate() {
            let ([o, a, u], side) = (self.limbs[k / 2], if k % 2 == 0 { -1.0 } else { 1.0 });
            *l = (r * (o * side) + f * a + Vec3::Z * u).normalize();
        }
        let hip = (at + fwd * (self.on * h / 0.92) as f64).extend(floor + (self.high * h) as f64);
        Shape { hip, trunk: turn.normalize(), limbs, head: (turn * Vec3::Z).normalize() }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Stage {
    Falls,
    Lies,
    /// Sits up from the ground, sits there, and gets up.
    SitsUp,
    Sits,
    GetsUp,
}

/// What a step did.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Now {
    Same,
    /// It has come to rest.
    Rests,
    /// It sits there and does not get up alone.
    NeedsHelp,
    Up,
}

const SIT_UP: f32 = 1.4;
const SQUAT: f32 = 0.8;
const STAND: f32 = 0.9;
/// The first moments go over from the walk, the last ones into standing (s).
const INTO: f32 = 0.12;
const OUT: f32 = 0.3;

pub struct Fallen {
    body: Ragdoll,
    pub stage: Stage,
    /// Seconds in the stage, and all in all.
    t: f32,
    age: f32,
    /// The worst they were hit with (km/h), and 0..1 of their own.
    pub kmh: f32,
    own: f32,
    /// It was the player.
    pub mine: bool,
    /// Somebody helps them up.
    pub helped: bool,
    first: Bones,
    /// How they were when the stage began, and the way they face when they get up.
    from: Shape,
    face: DVec2,
    kneels: bool,
    floor: f64,
}

/// What hit somebody.
#[derive(Clone, Copy, Debug)]
pub struct Blow {
    pub dir: DVec2,
    /// m/s, and the vehicle's weight (t).
    pub speed: f64,
    pub mass: f64,
}

impl Fallen {
    /// Somebody with `bones`, drawn at `at` with the turn `q` and walking at `walks`, is hit. `own`: 0..1, theirs.
    pub fn new(rig: &Rig, bones: &Bones, at: DVec3, q: Quat, walks: DVec2, blow: Blow, own: f32) -> Fallen {
        let p = points(rig, bones, at, q);
        let takes = blow.mass / (blow.mass + 0.075);
        let v = blow.speed.min(FASTEST) * takes;
        let (heavy, waist) = (blow.mass > 5.0, at.z + middle(rig).z as f64 * 1.08);
        // (no two fall alike)
        let shake = |i: usize| ((own as f64 * 57.3 + i as f64 * 0.618_034).fract() - 0.5) * 0.6;
        let side = DVec2::new(blow.dir.y, -blow.dir.x);
        let mut vel = [DVec3::ZERO; N];
        for (i, vel) in vel.iter_mut().enumerate() {
            // (a bonnet takes the legs away, a bus's front the whole of them)
            let k = if heavy || p[i].z < waist { 0.9 } else { 0.55 };
            *vel = (blow.dir * (v * k) + side * shake(i) + walks * 0.5).extend(0.35 + 0.05 * v);
        }
        Fallen {
            body: Ragdoll::new(p, vel, at.z),
            stage: Stage::Falls,
            t: 0.0,
            age: 0.0,
            kmh: (blow.speed * 3.6 * takes) as f32,
            own,
            mine: false,
            helped: false,
            first: *bones,
            from: Shape::of(rig, &p),
            face: DVec2::Y,
            kneels: false,
            floor: at.z,
        }
    }

    pub fn moves(&self) -> bool {
        self.stage == Stage::Falls
    }

    /// Where they are, on the ground.
    pub fn place(&self) -> DVec3 {
        let h = self.hip();
        h.truncate().extend(if self.stage == Stage::Falls { (h.z - 0.9).max(self.floor) } else { self.floor })
    }

    fn hip(&self) -> DVec3 {
        (self.body.p[HL] + self.body.p[HR]) * 0.5
    }

    /// Which way they face when they are up (degrees).
    pub fn heading(&self) -> f64 {
        self.face.x.atan2(self.face.y).to_degrees()
    }

    fn enter(&mut self, s: Stage, rig: &Rig) {
        self.from = self.shape(rig);
        (self.stage, self.t) = (s, 0.0);
    }

    /// Lying so long, sitting so long (s).
    fn lies(&self) -> f32 {
        match self.kmh {
            k if k < 15.0 => 0.5 + 0.9 * self.own,
            k if k < 35.0 => 2.5 + 2.0 * self.own,
            _ => 4.0 + 3.0 * self.own,
        }
    }
    fn sits(&self) -> f32 {
        match self.kmh {
            k if k < 15.0 => 0.3 * self.own,
            k if k < 35.0 => 1.5 + 2.5 * self.own,
            _ => 40.0,
        }
    }

    pub fn step(&mut self, rig: &Rig, dt: f32, ground: &dyn Fn(f64, f64, f64) -> f64, hulls: &[Hull]) -> Now {
        self.t += dt;
        self.age += dt;
        if self.stage != Stage::Falls {
            // (run into again: down they go)
            let s = self.shape(rig);
            let chest = s.hip + (s.trunk * Vec3::Z).as_dvec3() * 0.4;
            if let Some(b) = hulls.iter().find(|b| b.vel.length() > 0.8 && (b.holds(s.hip, 0.12) || b.holds(chest, 0.12))) {
                let (at, q) = s.root(rig);
                let v = b.vel.length();
                let p = points(rig, &s.bones(rig), at, q);
                self.body = Ragdoll::new(p, [DVec3::ZERO; N], self.floor);
                self.kmh = self.kmh.max(v as f32 * 3.6);
                self.helped = false;
                (self.stage, self.t) = (Stage::Falls, 0.0);
            }
        }
        match self.stage {
            Stage::Falls => {
                if self.body.step(dt as f64, ground, hulls) {
                    if self.body.p.iter().any(|p| !p.is_finite()) {
                        return Now::Up; // (never seen; on their feet rather than nowhere)
                    }
                    let (_, mh, up, _, f) = trunk(&self.body.p);
                    self.floor = ground(mh.x, mh.y, self.body.ground[HL].min(self.body.ground[HR]));
                    // on the back they sit up towards their feet, on the belly they come up on their knees
                    self.kneels = f.z < 0.0;
                    let level = up.truncate() * if self.kneels { 1.0 } else { -1.0 };
                    self.face = if level.length() > 0.35 { level } else { f.truncate() }.normalize_or(DVec2::Y);
                    self.from = Shape::of(rig, &self.body.p);
                    (self.stage, self.t) = (Stage::Lies, 0.0);
                    return Now::Rests;
                }
            }
            Stage::Lies if self.t > self.lies() && !hulls.iter().any(|b| b.covers(self.from.hip)) => self.enter(Stage::SitsUp, rig),
            Stage::SitsUp if self.t > SIT_UP => {
                self.enter(Stage::Sits, rig);
                if self.kmh >= 35.0 {
                    return Now::NeedsHelp;
                }
            }
            Stage::Sits if self.t > self.sits() || self.helped => self.enter(Stage::GetsUp, rig),
            Stage::GetsUp if self.t > SQUAT + STAND => return Now::Up,
            _ => {}
        }
        Now::Same
    }

    /// Where they stand in the end.
    pub fn feet(&self, rig: &Rig) -> DVec3 {
        let s = STANDS.shape(rig, self.hip().truncate(), self.floor, self.face);
        s.hip.truncate().extend(self.floor)
    }

    pub fn shape(&self, rig: &Rig) -> Shape {
        let ease = |t: f32| {
            let t = t.clamp(0.0, 1.0);
            t * t * (3.0 - 2.0 * t)
        };
        let at = self.hip().truncate();
        let moment = |m: &Moment| m.shape(rig, at, self.floor, self.face);
        match self.stage {
            Stage::Falls => Shape::of(rig, &self.body.p),
            Stage::Lies => self.from,
            Stage::SitsUp => self.from.mix(&moment(if self.kneels { &KNEELS } else { &SITS }), ease(self.t / SIT_UP)),
            Stage::Sits => {
                // (breathing, the head hanging a little)
                let mut s = self.from;
                let b = 0.02 * (self.t * 2.2).sin() + 0.25 * ease(self.t);
                s.head = (s.head + self.face.extend(0.0).as_vec3() * b).normalize_or(s.head);
                s
            }
            Stage::GetsUp if self.t < SQUAT => self.from.mix(&moment(&SQUATS), ease(self.t / SQUAT)),
            Stage::GetsUp => moment(&SQUATS).mix(&moment(&STANDS), ease((self.t - SQUAT) / STAND)),
        }
    }

    /// The bones for the skin. `stands`: those they would have, standing there.
    pub fn bones(&self, rig: &Rig, stands: &Bones) -> Bones {
        let b = self.shape(rig).bones(rig);
        if self.age < INTO {
            return mixed(&self.first, &b, self.age / INTO);
        }
        let left = SQUAT + STAND - self.t;
        if self.stage == Stage::GetsUp && left < OUT { mixed(&b, stands, 1.0 - left / OUT) } else { b }
    }
}

/// Each bone `f` of the way from one place to another.
pub fn mixed(a: &Bones, b: &Bones, f: f32) -> Bones {
    let f = f.clamp(0.0, 1.0);
    std::array::from_fn(|k| {
        let ((_, qa, ta), (_, qb, tb)) = (a[k].to_scale_rotation_translation(), b[k].to_scale_rotation_translation());
        Affine3A::from_rotation_translation(qa.slerp(qb, f), ta.lerp(tb, f))
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rig() -> Rig {
        let two = |x: f32, y: f32, z: f32| [Vec3::new(-x, y, z), Vec3::new(x, y, z)];
        Rig {
            hip: two(0.09, 0.0, 0.92),
            knee: two(0.09, 0.02, 0.51),
            ankle: two(0.09, -0.03, 0.08),
            shoulder: two(0.18, -0.05, 1.43),
            elbow: two(0.44, -0.04, 1.43),
            wrist: two(0.69, -0.03, 1.43),
            waist: Vec3::new(0.0, 0.0, 1.0),
            neck: Vec3::new(0.0, -0.05, 1.48),
            head_pivot: Vec3::new(0.0, 0.0, 1.5),
            pelvis: Vec3::new(0.0, 0.0, 0.92),
            thigh: 0.41,
            shin: 0.43,
            upper_arm: 0.26,
            forearm: 0.25,
            sole: 0.0,
            ankle_h: 0.08,
            heel: -0.06,
            ball: 0.12,
            toe: 0.2,
            ball_h: 0.03,
            head_top: 1.77,
            seat_lift: 0.1,
            scale: 1.0,
            walk_step: 0.7,
            arm_swing: 1.0,
            hip_sway: 1.0,
        }
    }

    /// Standing with the arms down.
    fn stands(rig: &Rig) -> Bones {
        STANDS.shape(rig, DVec2::ZERO, 0.0, DVec2::Y).bones(rig)
    }

    fn hit(kmh: f64, bus: bool, turn: f32, own: f32) -> (Rig, Fallen) {
        let r = rig();
        let blow = Blow { dir: DVec2::Y, speed: kmh / 3.6, mass: if bus { 12.0 } else { 1.3 } };
        let f = Fallen::new(&r, &stands(&r), DVec3::ZERO, Quat::from_rotation_z(turn), DVec2::ZERO, blow, own);
        (r, f)
    }

    /// The vehicle that hit them, braking, `t` seconds later.
    fn comes(kmh: f64, bus: bool, t: f64) -> Hull {
        let v0 = kmh / 3.6;
        let (v, t) = ((v0 - 6.0 * t).max(0.0), t.min(v0 / 6.0));
        let half = if bus { DVec2::new(1.25, 6.0) } else { DVec2::new(0.9, 2.2) };
        let y = -half.y - 0.55 + v0 * t - 3.0 * t * t;
        Hull { mid: DVec2::new(0.0, y), fwd: DVec2::Y, half, z0: if bus { 0.0 } else { 0.15 }, z1: if bus { 3.0 } else { 0.95 }, vel: DVec2::Y * v }
    }

    fn kerb(_: f64, y: f64, _: f64) -> f64 {
        if y > 3.0 { 0.15 } else { 0.0 }
    }

    #[test]
    fn a_body_falls_slides_and_comes_to_rest_without_flying_apart() {
        for bus in [false, true] {
            for kmh in [10.0, 30.0, 60.0, 110.0] {
                for turn in [0.0f32, 1.6, 3.1, 4.5] {
                    let (_, mut f) = hit(kmh, bus, turn, turn / 5.0);
                    let r = rig();
                    let (mut t, mut top) = (0.0f64, 0.0f64);
                    loop {
                        let dt = if (t * 60.0) as u32 % 3 == 0 { 1.0 / 40.0 } else { 1.0 / 60.0 };
                        t += dt;
                        let was = f.body.p;
                        let now = f.step(&r, dt as f32, &kerb, &[comes(kmh, bus, t)]);
                        for (p, w) in f.body.p.iter().zip(&was) {
                            assert!(p.is_finite());
                            assert!((*p - *w).length() < 30.0 * dt + 0.3, "{kmh} km/h: a jump of {}", (*p - *w).length());
                        }
                        top = top.max(f.body.p[HE].z);
                        if now == Now::Rests {
                            break;
                        }
                        assert!(t < LONGEST + 0.2, "{kmh} km/h, bus {bus}, {turn}: never still");
                    }
                    assert!(top < 3.2, "{kmh} km/h: {top} m high");
                    for (i, p) in f.body.p.iter().enumerate() {
                        assert!(p.z > kerb(0.0, p.y, 0.0) - 0.16, "point {i} in the ground: {p}");
                    }
                    for (a, b, l) in f.body.rods {
                        let is = (f.body.p[a] - f.body.p[b]).length();
                        assert!((is / l - 1.0).abs() < 0.12, "{kmh} km/h: bone {a}-{b} is {is} of {l}");
                    }
                    assert!(f.hip().z - f.floor < 0.75, "lies: {}", f.hip().z);
                }
            }
        }
    }

    /// A bus that drives on goes over whoever lies there: they are not pushed along, nor do they sit up under it.
    #[test]
    fn a_bus_that_does_not_brake_leaves_them_behind() {
        let r = rig();
        for kmh in [16.0, 25.0, 45.0] {
            for turn in [0.0f32, 1.6, 3.1] {
                let (_, mut f) = hit(kmh, true, turn, 0.4);
                let v = kmh / 3.6;
                let (mut t, dt) = (0.0f64, 1.0 / 60.0);
                let mut rested = false;
                while t < 30.0 {
                    t += dt;
                    let b = Hull { mid: DVec2::new(0.0, -6.45 - 0.28 + v * t), fwd: DVec2::Y, half: DVec2::new(1.3, 6.45), z0: 0.36, z1: 3.0, vel: DVec2::Y * v };
                    let now = f.step(&r, dt as f32, &|_, _, _| 0.0, &[b]);
                    rested |= now == Now::Rests;
                    assert!(!b.covers(f.hip()) || matches!(f.stage, Stage::Falls | Stage::Lies), "{kmh} km/h: {:?} under the bus", f.stage);
                    if now == Now::Up || now == Now::NeedsHelp {
                        break;
                    }
                }
                assert!(rested && t < 20.0, "{kmh} km/h, {turn}: not over after {t} s");
                assert!(f.hip().y < v * 3.0 + 2.0, "{kmh} km/h, {turn}: pushed along for {} m", f.hip().y);
            }
        }
    }

    /// The same for a car: over its bonnet or under it, not before it for as long as it drives.
    #[test]
    fn a_car_that_does_not_brake_leaves_them_behind() {
        let r = rig();
        let mut far: Vec<String> = Vec::new();
        for kmh in [10.0, 16.0, 25.0, 45.0, 70.0] {
            for turn in [0.0f32, 1.6, 3.1, 4.5] {
                for x in [0.0, 0.6] {
                    let (_, mut f) = hit(kmh, false, turn, 0.4);
                    let v = kmh / 3.6;
                    let (mut t, dt) = (0.0f64, 1.0 / 60.0);
                    let mut rested = 0.0;
                    while t < 12.0 && rested == 0.0 {
                        t += dt;
                        let b = Hull { mid: DVec2::new(x, -2.2 - 0.28 + v * t), fwd: DVec2::Y, half: DVec2::new(0.9, 2.2), z0: 0.3, z1: 0.95, vel: DVec2::Y * v };
                        if f.step(&r, dt as f32, &|_, _, _| 0.0, &[b]) == Now::Rests {
                            rested = t;
                        }
                    }
                    if rested == 0.0 || rested > 5.0 || f.hip().y > v * 2.5 + 3.0 {
                        far.push(format!("{kmh} km/h, turned {turn}, {x} m off: at rest after {rested:.1} s, {:.1} m on, {:.2} m up", f.hip().y, f.hip().z));
                    }
                }
            }
        }
        assert!(far.is_empty(), "pushed along:\n{}", far.join("\n"));
    }

    #[test]
    fn they_get_up_by_how_hard_it_was_and_the_way_there_is_smooth() {
        let r = rig();
        let arms = stands(&r);
        for (kmh, least, most) in [(8.0, 3.0, 12.0), (25.0, 6.0, 20.0), (60.0, 40.0, 62.0)] {
            let (_, mut f) = hit(kmh, false, 0.7, 0.5);
            let (mut t, dt) = (0.0f32, 1.0f32 / 60.0);
            let mut asked = false;
            let mut was: Option<Vec<DVec3>> = None;
            loop {
                t += dt;
                let now = f.step(&r, dt, &|_, _, _| 0.0, &[]);
                asked |= now == Now::NeedsHelp;
                if now == Now::Up {
                    break;
                }
                let (at, q) = f.shape(&r).root(&r);
                let p = points(&r, &f.bones(&r, &arms), at, q);
                if let Some(w) = was.filter(|_| !f.moves()) {
                    for (i, (a, b)) in p.iter().zip(&w).enumerate() {
                        assert!((*a - *b).length() < 0.12, "{kmh} km/h, {:?}: point {i} jumps {}", f.stage, (*a - *b).length());
                    }
                }
                was = Some(p.to_vec());
                assert!(t < 80.0);
            }
            assert!(t > least && t < most, "{kmh} km/h: up after {t} s");
            assert_eq!(asked, kmh > 35.0);
            // on their feet, exactly where the figure stands then
            let (at, q) = f.shape(&r).root(&r);
            assert!((at - f.feet(&r)).length() < 0.02, "{at} {}", f.feet(&r));
            assert!((q * Vec3::Z).z > 0.999);
            let h = f.heading().to_radians();
            assert!((q * Vec3::Y).dot(Vec3::new(h.sin() as f32, h.cos() as f32, 0.0)) > 0.999);
        }
    }

    #[test]
    fn help_gets_them_up_sooner_and_a_second_vehicle_down_again() {
        let r = rig();
        let (_, mut f) = hit(60.0, false, 0.0, 0.5);
        let mut t = 0.0;
        while f.stage != Stage::Sits {
            f.step(&r, 1.0 / 60.0, &|_, _, _| 0.0, &[]);
            t += 1.0 / 60.0;
            assert!(t < 25.0);
        }
        f.helped = true;
        f.step(&r, 1.0 / 60.0, &|_, _, _| 0.0, &[]);
        assert_eq!(f.stage, Stage::GetsUp);
        let at = f.place();
        let car = Hull { mid: at.truncate(), fwd: DVec2::X, half: DVec2::new(0.9, 2.2), z0: 0.15, z1: 0.95, vel: DVec2::X * 5.0 };
        f.step(&r, 1.0 / 60.0, &|_, _, _| 0.0, &[car]);
        assert!(f.moves());
    }

    #[test]
    fn a_figure_held_by_its_points_is_the_same_figure() {
        let r = rig();
        let q = Quat::from_rotation_z(0.8);
        let p = points(&r, &stands(&r), DVec3::new(500_000.0, 200_000.0, 30.0), q);
        let s = Shape::of(&r, &p);
        let (at, turn) = s.root(&r);
        for (a, b) in p.iter().zip(points(&r, &s.bones(&r), at, turn)) {
            assert!((*a - b).length() < 0.03, "{a} {b}");
        }
    }

    #[test]
    fn nobody_sinks_into_the_ground_getting_up() {
        let r = rig();
        for m in [SITS, KNEELS, SQUATS, STANDS] {
            let s = m.shape(&r, DVec2::ZERO, 0.0, DVec2::Y);
            let (at, q) = s.root(&r);
            for (i, p) in points(&r, &s.bones(&r), at, q).iter().enumerate() {
                assert!(p.z > 0.02, "point {i} at {p}");
            }
        }
    }
}
