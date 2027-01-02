//! Animations out of files for the people (the mode "animaciones de archivo"): a clip of any human skeleton is kept as
//! where its limbs point, moment by moment, and any figure of the game then does the same with its own limbs - its steps
//! as long as its own walk, its feet on the ground. What a clip does not say stays as it was: a figure that walks with a
//! bag still has the bag, whoever sits keeps the seat.

mod read;

use std::collections::HashMap;
use std::f32::consts::TAU;
use std::ffi::c_char;
use std::path::Path;
use std::sync::{Arc, OnceLock, RwLock};

use glam::{Affine3A, Mat3, Quat, Vec2, Vec3};
use omsi_sim::human::{Rig, SLOTS};
use read::{J, JOINTS, RATE};

type Bones = [Affine3A; SLOTS];

/// What people do, each with its clip or none. The numbers are the editor's (mod_clips.inc.cpp).
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(usize)]
pub enum Act {
    Walk,
    Run,
    Stand,
    Sit,
    Talk,
    Phone,
    Wave,
    /// down at a wheel
    Work,
    Carry,
    /// both hands on the wheels of a wheelchair
    Chair,
}
pub const ACTS: usize = 10;

/// One moment: where everything points, in the figure's frame (x to its right, y ahead, z up). Left, then right.
#[derive(Clone, Copy, Debug)]
struct Moment {
    /// from the hips to the neck, and across the hips and the shoulders to the right
    up: Vec3,
    hips: Vec3,
    shoulders: Vec3,
    head: Quat,
    /// upper arm, forearm, the hand, what its palm faces
    arm: [[Vec3; 4]; 2],
    /// thigh, shin, foot
    leg: [[Vec3; 3]; 2],
    /// the lower foot over the ground, in leg lengths
    low: f32,
}

impl Moment {
    fn mix(&self, b: &Moment, f: f32) -> Moment {
        let v = |a: Vec3, b: Vec3| a.lerp(b, f).normalize_or(b);
        let mut m = *b;
        (m.up, m.hips, m.shoulders) = (v(self.up, b.up), v(self.hips, b.hips), v(self.shoulders, b.shoulders));
        m.head = self.head.slerp(b.head, f);
        for s in 0..2 {
            for k in 0..4 {
                m.arm[s][k] = v(self.arm[s][k], b.arm[s][k]);
            }
            for k in 0..3 {
                m.leg[s][k] = v(self.leg[s][k], b.leg[s][k]);
            }
        }
        m.low = self.low + (b.low - self.low) * f;
        m
    }
}

pub struct Clip {
    seconds: f32,
    moments: Vec<Moment>,
    /// strides in it, and where in one it starts: the right foot is furthest ahead at `first` (0..1 of a stride)
    strides: f32,
    first: f32,
    /// from one foot to the other at the widest, in leg lengths
    step: f32,
}

/// `v` of every moment as strides: how many there are, and how far into one the crest is.
fn beat(v: &[f32]) -> (f32, f32) {
    let n = v.len().max(1) as f32;
    let mut best = (1.0, 0.0, 0.0);
    for k in 1..=12 {
        let s = v.iter().enumerate().fold(Vec2::ZERO, |s, (i, x)| s + Vec2::from_angle(TAU * k as f32 * i as f32 / n) * *x);
        if s.length() > best.2 * 1.15 {
            best = (k as f32, (s.to_angle() / TAU).rem_euclid(1.0), s.length());
        }
    }
    (best.0, best.1)
}

/// A turn that takes `along` to `to` and, as far as that leaves it free, `side` to `facing`.
fn turned(along: Vec3, side: Vec3, to: Vec3, facing: Vec3) -> Quat {
    let axes = |d: Vec3, p: Vec3| {
        let d = d.normalize_or(Vec3::X);
        let p = (p - d * p.dot(d)).normalize_or(d.any_orthonormal_vector());
        Mat3::from_cols(d, p, d.cross(p))
    };
    Quat::from_mat3(&(axes(to, facing) * axes(along, side).transpose())).normalize()
}

fn about(at: Vec3, q: Quat, from: Vec3) -> Affine3A {
    Affine3A::from_translation(at) * Affine3A::from_quat(q) * Affine3A::from_translation(-from)
}

impl Clip {
    fn new(s: &read::Skeleton, m: &read::Motion) -> Option<Clip> {
        let j = read::joints(s)?;
        let all: Vec<Vec<Affine3A>> = m.moments.iter().map(|l| s.place(l)).collect();
        let rest = s.place(&s.rest);
        let at = |w: &[Affine3A], k: usize| j[k].map(|b| Vec3::from(w[b].translation));
        let mid = |w: &[Affine3A], k: J| at(w, k as usize).zip(at(w, k as usize + 1)).map_or(Vec3::ZERO, |(a, b)| (a + b) * 0.5);
        let top = |w: &[Affine3A]| at(w, J::Neck as usize).or(at(w, J::Head as usize)).unwrap_or(Vec3::Y);
        // the rest is of use where somebody stands in it
        let length = (rest_leg(&rest, &j, 0) + rest_leg(&rest, &j, 1)) * 0.5;
        if !(length.is_finite() && length > 1e-4) {
            return None;
        }
        // which way is up: along y (glTF, FBX and most .bvh) or z (some .bvh)
        let tall = top(&rest) - mid(&rest, J::Ankle);
        let z_up = tall.length() > 1.2 * length && tall.z > 0.9 * tall.length();
        let level = |v: Vec3| if z_up { v } else { Vec3::new(v.x, -v.z, v.y) };
        // which way is ahead: across the hips and the shoulders, over all of it
        let across = |w: &[Affine3A]| {
            let d = |k: J| at(w, k as usize + 1).zip(at(w, k as usize)).map_or(Vec3::ZERO, |(r, l)| level(r - l).normalize_or_zero());
            (d(J::Hip) + d(J::Shoulder)).truncate()
        };
        let facing = |x: Vec2| x.try_normalize().map(|x| Quat::from_rotation_z(-x.to_angle()));
        let ahead = facing(all.iter().map(|w| across(w)).sum())?;
        let stands = level(tall).normalize_or_zero().z > 0.9 && tall.length() > 1.2 * length;
        let rest_ahead = facing(across(&rest)).filter(|_| stands);
        // (the hips' middle leans a little over the ankles and the neck behind it: that is its build, not what it does)
        let build = rest_ahead.map_or(Quat::IDENTITY, |a| {
            Quat::from_rotation_arc((a * level(top(&rest) - mid(&rest, J::Hip))).normalize_or(Vec3::Z), Vec3::Z)
        });
        let base = if z_up { Quat::IDENTITY } else { Quat::from_rotation_x(std::f32::consts::FRAC_PI_2) };
        let rest_head = j[J::Head as usize].zip(rest_ahead).map(|(h, a)| a * base * read::turn(&rest[h]));
        let fig = |w: &[Affine3A], k: usize| at(w, k).map(|p| ahead * level(p));
        let get = |w: &[Affine3A], k: J, s: usize| fig(w, k as usize + s).unwrap_or(Vec3::ZERO);
        // the ground is where the feet come lowest
        let low = |k: J| all.iter().flat_map(|w| [0, 1].map(|s| fig(w, k as usize + s).map_or(f32::MAX, |p| p.z))).fold(f32::MAX, f32::min);
        let (ankle, toe) = (low(J::Ankle), low(J::Toe));
        let mut moments: Vec<Moment> = all
            .iter()
            .map(|w| {
                let hip = (get(w, J::Hip, 0) + get(w, J::Hip, 1)) * 0.5;
                let up = (ahead * level(top(w)) - hip).normalize_or(Vec3::Z);
                let shoulders = (get(w, J::Shoulder, 1) - get(w, J::Shoulder, 0)).normalize_or(Vec3::X);
                let chest = turned(Vec3::Z, Vec3::X, up, shoulders);
                let arm = [0, 1].map(|s| {
                    let (a, b, c) = (get(w, J::Shoulder, s), get(w, J::Elbow, s), get(w, J::Wrist, s));
                    let (upper, fore) = ((b - a).normalize_or(Vec3::NEG_Z), (c - b).normalize_or(Vec3::NEG_Z));
                    let own = if s == 0 { -1.0 } else { 1.0 };
                    let (hand, palm) = match (fig(w, J::Index as usize + s), fig(w, J::Pinky as usize + s)) {
                        (Some(i), Some(p)) => (((i + p) * 0.5 - c).normalize_or(fore), (i - c).cross(p - c).normalize_or(Vec3::X) * own),
                        // (towards the body where the arm hangs, down or ahead where it is up)
                        _ => (fore, (Vec3::X * -own * (-fore.z).max(0.0) + Vec3::NEG_Z * (1.0 - fore.z.abs()) + Vec3::Y * fore.z.max(0.0)).normalize_or(Vec3::NEG_Z)),
                    };
                    [upper, fore, hand, palm]
                });
                let leg = [0, 1].map(|s| {
                    let (a, b, c) = (get(w, J::Hip, s), get(w, J::Knee, s), get(w, J::Ankle, s));
                    let shin = (c - b).normalize_or(Vec3::NEG_Z);
                    let foot = fig(w, J::Toe as usize + s).map_or(Vec3::Y, |t| {
                        // (the joint of the toes lies lower than the ankle where the foot is flat)
                        let d = t - c;
                        let flat = ((ankle - toe) / d.length().max(1e-5)).clamp(-0.9, 0.9).asin();
                        let pitch = (d.z / d.length().max(1e-5)).clamp(-1.0, 1.0).asin() + flat;
                        let way = d.truncate().normalize_or(Vec2::Y);
                        (way * pitch.cos()).extend(pitch.sin())
                    });
                    [(b - a).normalize_or(Vec3::NEG_Z), shin, foot]
                });
                let over = |k: J, g: f32| [0, 1].into_iter().filter_map(|s| fig(w, k as usize + s)).map(|p| p.z - g).fold(f32::MAX, f32::min);
                let head = j[J::Head as usize].zip(rest_head).map_or(chest, |(h, r)| ahead * base * read::turn(&w[h]) * r.inverse());
                // (somebody lying down in the rest, a head that looks behind: as the chest then)
                let head = if head.angle_between(chest) > 1.3 { chest } else { head };
                Moment { up: build * up, hips: (get(w, J::Hip, 1) - get(w, J::Hip, 0)).normalize_or(Vec3::X), shoulders, head, arm, leg, low: (over(J::Ankle, ankle).min(over(J::Toe, toe)) / length).max(0.0) }
            })
            .collect();
        let apart: Vec<f32> = all.iter().map(|w| (get(w, J::Ankle, 1) - get(w, J::Ankle, 0)).y / length).collect();
        // (the last moment is the first again)
        let (strides, first) = beat(&apart[..apart.len() - 1]);
        let step = apart.iter().fold(0f32, |m, a| m.max(a.abs()));
        moments.iter_mut().for_each(|m| if m.low < 0.03 { m.low = 0.0 });
        if moments.iter().any(|m| !m.up.is_finite() || !m.head.is_finite() || !m.low.is_finite()) {
            return None;
        }
        Some(Clip { seconds: m.seconds.max(0.1), moments, strides, first, step })
    }

    /// The eyes level over all of it: some packs have their figure look at the ground before it.
    fn level_eyes(mut self) -> Clip {
        let down = self.moments.iter().map(|m| -(m.head * Vec3::Y).z.clamp(-1.0, 1.0).asin()).sum::<f32>() / self.moments.len() as f32;
        for m in &mut self.moments {
            m.head *= Quat::from_rotation_x(down);
        }
        self
    }

    /// `f` 0..1 of it, and round again.
    fn at(&self, f: f32) -> Moment {
        let n = self.moments.len() - 1;
        let x = f.rem_euclid(1.0) * n as f32;
        let k = (x as usize).min(n - 1);
        self.moments[k].mix(&self.moments[k + 1], x - k as f32)
    }

    /// At `t` seconds; what does not end as it began goes to and fro, so that nobody jumps.
    fn when(&self, t: f32) -> Moment {
        let (a, b) = (&self.moments[0], &self.moments[self.moments.len() - 1]);
        let off = (0..2).map(|s| (0..2).map(|k| a.arm[s][k].angle_between(b.arm[s][k]).max(a.leg[s][k].angle_between(b.leg[s][k]))).fold(0f32, f32::max)).fold(0f32, f32::max);
        let f = t / self.seconds;
        if off < 0.25 { self.at(f) } else { self.at(0.999 * (1.0 - (f.rem_euclid(2.0) - 1.0).abs())) }
    }

    /// At the game's own walking phase (0..2, a stride each 1): the same foot ahead. Legs that step `long` leg lengths.
    fn walking(&self, phase: f32, long: Option<f32>) -> Moment {
        let mut m = self.at((phase - ahead_at() + self.first) / self.strides);
        if let Some(k) = long.map(|l| (l / self.step.max(0.05)).clamp(0.35, 1.5)) {
            for v in m.leg.iter_mut().flat_map(|l| l[..2].iter_mut()) {
                *v = Vec3::new(v.x, v.y * k, v.z).normalize_or(Vec3::NEG_Z);
            }
        }
        m
    }
}

fn rest_leg(w: &[Affine3A], j: &read::Found, s: usize) -> f32 {
    let p = |k: J| j[k as usize + s].map_or(Vec3::ZERO, |b| Vec3::from(w[b].translation));
    (p(J::Knee) - p(J::Hip)).length() + (p(J::Ankle) - p(J::Knee)).length()
}

/// Where in a stride of Omsi's own walk the right foot is furthest ahead (0..1): asked of the walk itself.
fn ahead_at() -> f32 {
    static AT: OnceLock<f32> = OnceLock::new();
    *AT.get_or_init(|| {
        use omsi_sim::human_omsi::{AnimInput, OmsiAnim, OmsiRig};
        let links = vec![0.09, 0.0, 0.92, 0.09, 0.0, 0.5, 0.0, 1.05, 0.18, 0.0, 1.42, 0.45, 0.0, 1.42, 0.0, 1.5, 0.7, 0.0, 1.42, 0.8, 0.0, 1.42];
        let rig = OmsiRig::new(&omsi_content::Human { height: 1.75, feet_dist: 0.18, seat_height: 0.5, links, walk_param: [1.4, 66.0, 1.0, 1.0, 0.0], ..Default::default() });
        let apart: Vec<f32> = (0..32)
            .map(|k| {
                let mut a = OmsiAnim::default();
                a.phase = k as f32 / 32.0;
                a.advance(&rig, &AnimInput { kind: 1, speed: 1.2, room_height: 50.0, dt_ms: 16.0, ..Default::default() });
                let b = a.bones(&rig);
                let foot = |s: usize| b[2 + s].transform_point3(Vec3::new(if s == 0 { -0.09 } else { 0.09 }, 0.0, 0.08)).y;
                foot(1) - foot(0)
            })
            .collect();
        beat(&apart).1
    })
}

/// The figure `rig` as `m` has it, standing at its own feet.
fn whole(rig: &Rig, m: &Moment) -> Bones {
    let mut b = [Affine3A::IDENTITY; SLOTS];
    // the hips go half the way with the back, all of it where somebody lies or kneels low
    let lean = m.up.angle_between(Vec3::Z);
    let part = 0.5 + 0.5 * ((lean - 0.7) / 0.7).clamp(0.0, 1.0);
    let hips = turned(Vec3::Z, Vec3::X, Vec3::Z.lerp(m.up, part), m.hips);
    let chest = turned(Vec3::Z, Vec3::X, m.up, m.shoulders);
    let mut legs = [(Quat::IDENTITY, Quat::IDENTITY, Quat::IDENTITY); 2];
    let mut lowest = f32::MAX;
    for s in 0..2 {
        let [thigh, shin, foot] = m.leg[s];
        // (the knee points where the leg bends to, and where the foot does)
        let knee = (thigh - shin) * 2.0 + foot * 0.3;
        let (a, c) = (rig.knee[s] - rig.hip[s], rig.ankle[s] - rig.knee[s]);
        let q = (turned(a, Vec3::Y, thigh, knee), turned(c, Vec3::Y, shin, knee), turned(Vec3::Y, Vec3::Z, foot, -shin));
        let ankle = hips * (rig.hip[s] - rig.pelvis) + q.0 * a + q.1 * c;
        for y in [rig.heel, rig.toe] {
            lowest = lowest.min((ankle + q.2 * Vec3::new(0.0, y, -rig.ankle_h)).z);
        }
        // (a knee on the ground)
        lowest = lowest.min((hips * (rig.hip[s] - rig.pelvis) + q.0 * a).z - 0.05 * rig.scale);
        legs[s] = q;
    }
    let pelvis = Vec3::new(rig.pelvis.x, rig.pelvis.y, rig.sole - lowest + m.low * rig.leg());
    b[8] = about(pelvis, hips, rig.pelvis);
    b[9] = about(b[8].transform_point3(rig.waist), chest, rig.waist);
    for s in 0..2 {
        b[s] = about(b[8].transform_point3(rig.hip[s]), legs[s].0, rig.hip[s]);
        b[2 + s] = about(b[s].transform_point3(rig.knee[s]), legs[s].1, rig.knee[s]);
        b[13 + s] = about(b[2 + s].transform_point3(rig.ankle[s]), legs[s].2, rig.ankle[s]);
        b[15 + s] = b[13 + s];
    }
    upper(rig, &mut b, m, 1.0, true);
    b
}

/// The arms and the head alone, on a body that does something else, by `amount`.
fn upper(rig: &Rig, b: &mut Bones, m: &Moment, amount: f32, head: bool) {
    // (as they are to the chest, which may lean here and not there)
    let (_, chest, _) = b[9].to_scale_rotation_translation();
    let to = chest * turned(Vec3::Z, Vec3::X, m.up, m.shoulders).inverse();
    let put = |b: &mut Bones, slot: usize, q: Quat, from: Vec3, at: Vec3| {
        let (_, was, _) = b[slot].to_scale_rotation_translation();
        b[slot] = about(at, was.slerp(q, amount), from);
    };
    for s in 0..2 {
        let [up, fore, hand, palm] = m.arm[s].map(|v| to * v);
        let (root, elbow, wrist) = (rig.shoulder[s], rig.elbow[s], rig.wrist[s]);
        // (the rest: arms out, palms down, the elbows bend ahead; straight, the palm says which way it is turned)
        let bend = (fore - up) * 3.0 + palm.cross(up) * if s == 0 { 0.3 } else { -0.3 };
        let q0 = turned(elbow - root, Vec3::Y, up, bend);
        let low = wrist - elbow;
        let bent = Quat::from_rotation_arc((q0 * low).normalize_or(Vec3::X), fore) * q0;
        let q2 = turned(low, Vec3::NEG_Z, hand, palm);
        let q1 = bent.slerp(turned(low, Vec3::NEG_Z, fore, palm), 0.6);
        let at = b[9].transform_point3(root);
        put(b, 4 + s, q0, root, at);
        let at = b[4 + s].transform_point3(elbow);
        put(b, 6 + s, q1, elbow, at);
        let at = b[6 + s].transform_point3(wrist);
        put(b, 11 + s, q2, wrist, at);
    }
    if head {
        let at = b[9].transform_point3(rig.head_pivot);
        put(b, 10, to * m.head, rig.head_pivot, at);
    }
}

#[derive(Default)]
struct Library {
    on: bool,
    clips: [Option<Arc<Clip>>; ACTS],
}

static LIBRARY: RwLock<Library> = RwLock::new(Library { on: false, clips: [const { None }; ACTS] });

fn clip(a: Act) -> Option<Arc<Clip>> {
    let l = LIBRARY.read().ok()?;
    l.clips[a as usize].clone().filter(|_| l.on)
}

/// One of the poses many share, where a clip has it: walking or running at `phase`, or standing.
pub fn shared(rig: &Rig, a: Act, phase: f32, speed: f32) -> Option<Bones> {
    let c = clip(a)?;
    Some(whole(rig, &if a == Act::Stand { c.at(0.0) } else { c.walking(phase, stride(rig, a, speed)) }))
}

/// How far a step goes, in leg lengths (a run's as the clip has it: both feet are off the ground in between).
fn stride(rig: &Rig, a: Act, speed: f32) -> Option<f32> {
    (a == Act::Walk).then(|| rig.walk_step * (speed / 1.2).clamp(0.2, 1.3) / (rig.thigh + rig.shin))
}

/// What somebody near the eye did last, so that they go over into the next instead of jumping.
#[derive(Default)]
pub struct Near {
    was: HashMap<u32, Was>,
}
struct Was {
    act: Act,
    since: f64,
    from: Option<Moment>,
    last: Moment,
    seen: f64,
}
/// (s)
const OVER: f64 = 0.3;

impl Near {
    /// The bones of `id` doing `a` with their whole body; None: as the game has it.
    pub fn whole(&mut self, rig: &Rig, id: u32, a: Act, phase: f32, speed: f32, time: f64) -> Option<Bones> {
        let Some(c) = clip(a) else {
            self.was.remove(&id);
            return None;
        };
        let mut m = match a {
            Act::Walk | Act::Run | Act::Carry => c.walking(phase, stride(rig, if a == Act::Run { a } else { Act::Walk }, speed)),
            // (not all of them the same at once)
            _ => c.when((time * (0.92 + 0.16 * (id % 7) as f64 / 6.0) + (id % 101) as f64 * 0.37).rem_euclid(3600.0) as f32),
        };
        let w = self.was.entry(id).or_insert(Was { act: a, since: time, from: None, last: m, seen: time });
        if time - w.seen > 1.0 || time < w.seen {
            (w.act, w.from) = (a, None);
        }
        if w.act != a {
            (w.act, w.since, w.from) = (a, time, Some(w.last));
        }
        if let Some(f) = w.from.filter(|_| time - w.since < OVER) {
            m = f.mix(&m, ((time - w.since) / OVER) as f32);
        }
        (w.last, w.seen) = (m, time);
        if self.was.len() > 400 {
            self.was.retain(|_, w| time - w.seen < 2.0 && w.seen <= time);
        }
        Some(whole(rig, &m))
    }
}

/// The arms and the head of somebody who does `a` with them, `t` seconds into it. False: there is no clip for it.
pub fn arms(rig: &Rig, b: &mut Bones, a: Act, t: f64, amount: f32) -> bool {
    let Some(c) = clip(a) else { return false };
    upper(rig, b, &c.when(t.rem_euclid(3600.0) as f32), amount.clamp(0.0, 1.0), !matches!(a, Act::Carry | Act::Chair));
    true
}

/// What a clip of this name is for. By the words people give them; the first that fits.
fn meant(name: &str) -> i32 {
    let n = name.to_ascii_lowercase();
    let has = |w: &[&str]| w.iter().any(|w| n.contains(w));
    if has(&["wheelchair", "wheel chair", "silla de ruedas"]) {
        Act::Chair as i32
    } else if has(&["carry", "carrying", "holding box", "llevar", "cargar"]) {
        Act::Carry as i32
    } else if has(&["phone", "texting", "telefono", "teléfono", "celular"]) {
        Act::Phone as i32
    } else if has(&["wave", "waving", "hello", "greet", "hail", "saludar", "saludo"]) {
        Act::Wave as i32
    } else if has(&["sit", "sentad"]) {
        if has(&["enter", "exit", "stand", "to "]) { -1 } else { Act::Sit as i32 }
    } else if has(&["kneel", "fixing", "repair", "working", "trabaj", "arregl", "rueda"]) {
        Act::Work as i32
    } else if has(&["sneak", "crouch", "crawl", "swim", "climb", "zombie", "sword", "pistol", "gun", "backward", "strafe", "turn", "jump", "roll", "death", "punch"]) {
        -1
    } else if has(&["walk", "caminar", "camina"]) {
        Act::Walk as i32
    } else if has(&["run", "jog", "sprint", "correr"]) {
        Act::Run as i32
    } else if has(&["talk", "conversation", "hablar", "charla"]) {
        Act::Talk as i32
    } else if has(&["idle", "standing", "breathing", "parado", "quieto"]) {
        Act::Stand as i32
    } else {
        -1
    }
}

fn path_of(p: *const c_char) -> Option<std::path::PathBuf> {
    (!p.is_null()).then(|| Path::new(unsafe { std::ffi::CStr::from_ptr(p) }.to_string_lossy().as_ref()).to_path_buf())
}

/// What is in a file of animations: a line for each, "what it is for (-1 nothing known)|seconds|name", into `out`. How many;
/// 0: none that fits a person, and `out` says why.
#[unsafe(no_mangle)]
pub extern "C" fn oo_clips_read(path: *const c_char, out: *mut c_char, cap: usize) -> i32 {
    crate::guard(0, || {
        let Some(p) = path_of(path) else { return 0 };
        let (n, text) = match read::file(&p) {
            Err(e) => (0, e),
            Ok(f) if read::joints(&f.skeleton).is_none() => (0, "no human skeleton in it".into()),
            Ok(f) => {
                let mut text = String::new();
                let mut n = 0;
                for m in &f.motions {
                    // (a line too long for `out` would be cut)
                    let l = format!("{}|{:.1}|{}\n", meant(&m.name), m.seconds, m.name.replace(['\n', '\r'], " "));
                    if text.len() + l.len() + 1 < cap {
                        text.push_str(&l);
                        n += 1;
                    }
                }
                (n, text)
            }
        };
        if !out.is_null() && cap > 0 {
            crate::write_cstr(&text, out, cap);
        }
        n
    })
}

/// The clip `name` of the file `path` for act `act`; without a path, as the game has it. 1: it is there.
#[unsafe(no_mangle)]
pub extern "C" fn oo_clips_set(act: i32, path: *const c_char, name: *const c_char) -> i32 {
    crate::guard(0, || {
        if !(0..ACTS as i32).contains(&act) {
            return 0;
        }
        let c = path_of(path).filter(|p| !p.as_os_str().is_empty()).and_then(|p| {
            let f = read::file(&p).map_err(|e| log::warn!("clips: {}: {e}", p.display())).ok()?;
            let name = unsafe { crate::cstr(name) }?;
            let m = f.motions.iter().find(|m| m.name.replace(['\n', '\r'], " ") == name)?;
            let c = Clip::new(&f.skeleton, m)?;
            Some(Arc::new(if act == Act::Phone as i32 || act == Act::Work as i32 { c } else { c.level_eyes() }))
        });
        let there = c.is_some() as i32;
        if let Ok(mut l) = LIBRARY.write() {
            l.clips[act as usize] = c;
        }
        there
    })
}

/// The mode itself. The poses many share change with it: the editor makes them anew.
#[unsafe(no_mangle)]
pub extern "C" fn oo_clips_on(on: i32) {
    crate::guard((), || {
        if let Ok(mut l) = LIBRARY.write() {
            l.on = on != 0;
        }
    })
}

#[cfg(test)]
#[path = "tests.rs"]
mod tests;
