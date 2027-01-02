//! Pigeons in groups on squares and pavements, gulls by the water, loose small birds anywhere. Most of them walk about and
//! peck. Whoever comes near makes them fly, one frightening the next: to a roof, a stop, a cable or a parked car, or to
//! another spot of the ground, and after a while they are back. They never come down on a car that moves.

use super::{Around, Dice, OoWildPlace, OoWildThing, at, place, shape::Shape};
use glam::{Vec2, Vec3};

const PIGEON: u8 = 0;
const GULL: u8 = 1;
const SMALL: u8 = 2;

/// Poses of the meshes: number = lod * 100 + kind * 10 + pose
const STAND: i32 = 0;
const PECK: i32 = 1;
const STEP: i32 = 2;
const UP: i32 = 3;
const LEVEL: i32 = 4;
const DOWN: i32 = 5;
const GLIDE: i32 = 6;

/// From the view (m): where they come to, and where nobody keeps them.
const COME: (f32, f32) = (14.0, 85.0);
const GONE: f32 = 150.0;
const SEEN: f32 = 130.0;

#[derive(Clone, Copy, Debug, PartialEq)]
enum To {
    Ground,
    /// a place to sit on
    Perch(i64),
    /// over the water, round and round
    Air,
    /// away for good
    Away,
}

#[derive(Clone, Copy, Debug)]
enum Does {
    Walks { to: Vec2, wait: f32, peck: f32 },
    Sits { on: i64, left: f32 },
    Flies { from: Vec3, to: Vec3, t: f32, takes: f32, high: f32, then: To },
    Circles { about: Vec3, r: f32, a: f32, left: f32 },
}

struct Bird {
    kind: u8,
    flock: u32,
    pos: Vec3,
    heading: f32,
    roll: f32,
    pitch: f32,
    beat: f32,
    /// it has seen something and goes in so many seconds
    fright: Option<f32>,
    size: f32,
    does: Does,
}

struct Flock {
    id: u32,
    home: Vec3,
    room: f32,
}

#[derive(Default)]
pub struct Birds {
    all: Vec<Bird>,
    flocks: Vec<Flock>,
    next: u32,
    come_t: f32,
    look_t: f32,
    begun: bool,
    dice: Option<Dice>,
}

fn speed_of(kind: u8) -> f32 {
    [11.0, 9.0, 8.5][kind as usize]
}

impl Birds {
    pub fn clear(&mut self) {
        if self.begun {
            *self = Birds::default();
        }
    }

    /// How many the hour and the weather leave.
    fn most(a: &Around) -> usize {
        let v = &a.view;
        let night = !(6.0..20.5).contains(&v.hour);
        let share = if night { 0.15 } else { 1.0 } * (1.0 - 0.6 * v.rain.clamp(0.0, 1.0));
        (v.most_birds.clamp(0, 200) as f32 * share) as usize
    }

    pub fn step(&mut self, a: &Around) {
        let mut dice = self.dice.take().unwrap_or(Dice::new(7));
        let dt = a.view.dt.clamp(0.0, 0.1);
        // who is far is forgotten, with all of its group
        let eye = a.eye.truncate();
        self.flocks.retain(|f| f.home.truncate().distance(eye) < GONE);
        let flocks = &self.flocks;
        self.all.retain(|b| b.pos.truncate().distance(eye) < GONE + 30.0 && (b.flock == 0 || flocks.iter().any(|f| f.id == b.flock)));

        self.come_t -= dt;
        if self.come_t <= 0.0 || !self.begun {
            // (the first time all at once, later one group now and then, and those fly in)
            let rounds = if self.begun { 1 } else { 12 };
            let first = !self.begun;
            if !a.places.is_empty() {
                self.begun = true;
            }
            self.come_t = 1.6;
            for _ in 0..rounds {
                self.come(a, &mut dice, first);
            }
            self.leave(a);
        }
        if dt > 0.0 {
            self.look_t -= dt;
            if self.look_t <= 0.0 {
                self.look_t = 0.1;
                self.watch(a, &mut dice);
            }
            for k in 0..self.all.len() {
                let f = self.flocks.iter().find(|f| f.id == self.all[k].flock).map(|f| (f.home, f.room));
                let b = &mut self.all[k];
                b.beat += dt;
                b.step(a, f, &mut dice, dt);
            }
            self.all.retain(|b| !matches!(b.does, Does::Flies { t, takes, then: To::Away, .. } if t >= takes));
        }
        self.dice = Some(dice);
    }

    /// There are more than there should be (it got dark, it rains): a group goes.
    fn leave(&mut self, a: &Around) {
        let most = Self::most(a);
        if self.all.len() <= most + 8 {
            return;
        }
        let Some(f) = self.flocks.pop() else { return };
        for b in self.all.iter_mut().filter(|b| b.flock == f.id) {
            b.flock = 0;
            let way = Vec2::from_angle(f.id as f32);
            b.fly(b.pos + (way * 120.0).extend(35.0), 0.0, To::Away);
        }
    }

    fn come(&mut self, a: &Around, dice: &mut Dice, first: bool) {
        let most = Self::most(a);
        if self.all.len() >= most {
            return;
        }
        let eye = a.eye.truncate();
        // some spot within reach, the squares before the pavements
        let mut best: Option<(f32, &OoWildPlace)> = None;
        for _ in 0..24 {
            let p = &a.places[dice.below(a.places.len())..].first();
            let Some(p) = p.filter(|p| p.kind <= place::WATER) else { continue };
            let d = eye.distance(Vec2::new(p.x, p.y));
            if d < COME.0 || d > COME.1 || self.flocks.iter().any(|f| f.home.truncate().distance(Vec2::new(p.x, p.y)) < 13.0) {
                continue;
            }
            let worth = dice.f() * [1.0, 4.0, 2.0][p.kind.clamp(0, 2) as usize];
            if best.is_none_or(|b| worth > b.0) {
                best = Some((worth, p));
            }
        }
        let Some((_, &p)) = best else { return };
        let here = Vec2::new(p.x, p.y);
        let coast = p.kind == place::WATER || a.places.iter().any(|q| q.kind == place::WATER && here.distance(Vec2::new(q.x, q.y)) < 160.0);
        let (kind, n, room) = match p.kind {
            place::WATER => (GULL, 3 + dice.below(5), 14.0),
            _ if coast && dice.f() < 0.6 => (GULL, 2 + dice.below(4), 4.0),
            place::SQUARE => (PIGEON, 6 + dice.below(9), 5.5),
            _ if dice.f() < 0.6 => (PIGEON, 3 + dice.below(5), 1.6),
            _ => (SMALL, 1 + dice.below(4), 1.8),
        };
        if p.kind != place::WATER && a.threat(Vec3::new(p.x, p.y, p.z)).0 < 3.0 {
            return;
        }
        self.next += 1;
        let id = self.next;
        self.flocks.push(Flock { id, home: Vec3::new(p.x, p.y, p.z), room });
        let from = Vec2::from_angle(dice.f() * 6.3) * 70.0;
        for _ in 0..n.min(most - self.all.len()) {
            let q = here + dice.disc(room);
            let z = (a.ground)(q, p.z).unwrap_or(p.z);
            let mut b = Bird {
                kind,
                flock: id,
                pos: q.extend(z),
                heading: dice.f() * 6.28,
                roll: 0.0,
                pitch: 0.0,
                beat: dice.f() * 9.0,
                fright: None,
                size: dice.range(0.9, 1.12),
                does: Does::Walks { to: q, wait: dice.f() * 3.0, peck: 0.0 },
            };
            if p.kind == place::WATER {
                b.does = Does::Circles { about: here.extend(p.z + dice.range(5.0, 16.0)), r: dice.range(8.0, 24.0), a: dice.f() * 6.28, left: dice.range(20.0, 80.0) };
            } else if !first {
                let to = b.pos;
                b.pos = (q + from + dice.disc(6.0)).extend(z + dice.range(16.0, 24.0));
                b.fly(to, dice.range(0.0, 1.5), To::Ground);
            }
            self.all.push(b);
        }
    }

    /// Who is frightened: those something comes near to, and a moment later those beside them.
    fn watch(&mut self, a: &Around, dice: &mut Dice) {
        let mut scared: Vec<(u32, Vec3)> = Vec::new();
        for b in &mut self.all {
            if b.fright.is_some() {
                continue;
            }
            let near = match b.does {
                Does::Walks { .. } => 1.3,
                // (up there only what is at their height; whatever they sit on stays where it is)
                Does::Sits { on, .. } => match a.place(on) {
                    None => 99.0,
                    Some(p) if p.kind == place::CAR => 0.4,
                    Some(_) => 0.9,
                },
                _ => continue,
            };
            if near > 90.0 || a.threat(b.pos).0 < near {
                b.fright = Some(0.0);
                scared.push((b.flock, b.pos));
            }
        }
        for b in &mut self.all {
            if b.fright.is_some() || !matches!(b.does, Does::Walks { .. }) {
                continue;
            }
            if let Some((_, p)) = scared.iter().find(|(f, p)| *f == b.flock && p.distance(b.pos) < 4.0) {
                // (not each of them minds)
                if dice.f() < 0.8 {
                    b.fright = Some(0.05 + 0.12 * p.distance(b.pos) * dice.range(0.5, 1.5));
                }
            }
        }
    }

    pub fn show(&self, a: &Around, out: &mut Vec<OoWildThing>) {
        for b in &self.all {
            let d = b.pos.distance(a.eye);
            if d > SEEN {
                continue;
            }
            let pose = match b.does {
                Does::Walks { to, wait, peck } => {
                    if peck > 0.0 && (b.beat * 2.6).fract() < 0.55 {
                        PECK
                    } else if wait <= 0.0 && to.distance(b.pos.truncate()) > 0.05 && (b.beat * 4.0).fract() < 0.5 {
                        STEP
                    } else {
                        STAND
                    }
                }
                Does::Sits { .. } => STAND,
                Does::Circles { .. } => if (b.beat * 0.13).fract() < 0.25 { flap(b.beat, 2.6) } else { GLIDE },
                Does::Flies { t, takes, .. } => match b.kind {
                    _ if t < 1.0 || takes - t < 0.7 => flap(b.beat, [8.0, 4.0, 13.0][b.kind as usize]),
                    GULL if (b.beat * 0.3).fract() < 0.6 => GLIDE,
                    PIGEON if (b.beat * 0.45).fract() < 0.18 => GLIDE,
                    _ => flap(b.beat, [6.5, 3.0, 12.0][b.kind as usize]),
                },
            };
            let lod = if d > 28.0 { 100 } else { 0 };
            let m = at(b.pos, b.heading, b.pitch, b.roll) * glam::Mat4::from_scale(Vec3::splat(b.size));
            out.push(OoWildThing { mesh: lod + b.kind as i32 * 10 + pose, m: m.to_cols_array() });
        }
    }
}

fn flap(beat: f32, hz: f32) -> i32 {
    [UP, LEVEL, DOWN, LEVEL][(beat * hz * 4.0) as usize % 4]
}

impl Bird {
    fn fly(&mut self, to: Vec3, wait: f32, then: To) {
        let far = self.pos.distance(to);
        let takes = (far / speed_of(self.kind) + 0.9).max(1.2);
        let high = if then == To::Away { 0.0 } else { (1.0 + far * 0.13).min(9.0) };
        // (a wait is a flight that has not begun)
        self.does = Does::Flies { from: self.pos, to, t: -wait, takes, high, then };
        self.fright = None;
    }

    /// Somewhere to go from here: something to sit on, or the group's ground if it is free.
    fn away(&mut self, a: &Around, home: Option<(Vec3, f32)>, dice: &mut Dice) {
        let here = self.pos.truncate();
        let (_, from) = a.threat(self.pos);
        if dice.f() < 0.75 && !a.places.is_empty() {
            let mut best: Option<(f32, OoWildPlace)> = None;
            for _ in 0..40 {
                let p = a.places[dice.below(a.places.len())];
                if p.kind < place::ROOF || (p.kind == place::CAR && self.kind == SMALL) {
                    continue;
                }
                let d = Vec2::new(p.x, p.y) - here;
                let l = d.length();
                if !(5.0..65.0).contains(&l) || (p.kind == place::CAR && a.threat(Vec3::new(p.x, p.y, p.z)).0 < 1.2) {
                    continue;
                }
                let worth = dice.f() + 0.6 * d.normalize().dot(from) - l * 0.008;
                if best.is_none_or(|b| worth > b.0) {
                    best = Some((worth, p));
                }
            }
            if let Some((_, p)) = best {
                // (side by side along it)
                let along = if p.kind == place::CAR { dice.range(-0.3, 0.3) } else { dice.range(-0.5, 0.5) };
                let (s, c) = p.heading.to_radians().sin_cos();
                self.fly(Vec3::new(p.x + s * along, p.y + c * along, p.z), 0.0, To::Perch(p.id));
                return;
            }
        }
        if let Some((h, r)) = home {
            for k in 0..6 {
                let q = h.truncate() + dice.disc(r.min(6.0)) + if k < 3 { from * 9.0 } else { Vec2::ZERO };
                if let Some(z) = (a.ground)(q, h.z)
                    && (z - h.z).abs() < 0.5
                    && a.threat(q.extend(z)).0 > 3.0
                {
                    self.fly(q.extend(z), 0.0, To::Ground);
                    return;
                }
            }
        }
        // nowhere: a turn in the air over it
        self.does = Does::Flies { from: self.pos, to: self.pos + (from * 14.0).extend(6.0), t: 0.0, takes: 2.2, high: 0.0, then: To::Air };
        self.fright = None;
    }

    fn step(&mut self, a: &Around, home: Option<(Vec3, f32)>, dice: &mut Dice, dt: f32) {
        if let Some(t) = &mut self.fright {
            *t -= dt;
            if *t <= 0.0 {
                self.away(a, home, dice);
            }
        }
        match self.does {
            Does::Walks { mut to, mut wait, mut peck } => {
                self.roll = 0.0;
                self.pitch = 0.0;
                if peck > 0.0 {
                    peck -= dt;
                } else if wait > 0.0 {
                    wait -= dt;
                } else {
                    let here = self.pos.truncate();
                    let d = to - here;
                    let pace = if self.kind == SMALL { 0.45 } else { 0.3 } * dt;
                    if d.length() <= pace.max(0.02) {
                        let (h, r) = home.map_or((here, 2.0), |(h, r)| (h.truncate(), r));
                        to = here + dice.disc(1.1);
                        if to.distance(h) > r {
                            to = h + (to - h).normalize_or_zero() * r * 0.8;
                        }
                        // it eats more than it walks
                        if dice.f() < 0.65 {
                            peck = dice.range(0.8, 3.5);
                        } else {
                            wait = dice.range(0.1, 1.5);
                        }
                    } else {
                        let want = d.x.atan2(d.y);
                        let turn = (want - self.heading + std::f32::consts::PI).rem_euclid(std::f32::consts::TAU) - std::f32::consts::PI;
                        self.heading += turn.clamp(-6.0 * dt, 6.0 * dt);
                        if turn.abs() < 0.9 {
                            let q = here + d.normalize() * pace;
                            match (a.ground)(q, self.pos.z + 0.1) {
                                // (not down a kerb nor up a wall)
                                Some(z) if (z - self.pos.z).abs() < 0.07 => self.pos = q.extend(z),
                                Some(_) => to = here,
                                None => {}
                            }
                        }
                    }
                }
                self.does = Does::Walks { to, wait, peck };
            }
            Does::Sits { on, mut left } => {
                left -= dt;
                if dice.f() < dt * 0.25 {
                    self.heading += dice.range(-1.2, 1.2);
                }
                self.does = Does::Sits { on, left };
                if left <= 0.0 {
                    match home {
                        Some((h, r)) if a.threat(h).0 > 3.0 => {
                            let q = h.truncate() + dice.disc(r.min(6.0));
                            let z = (a.ground)(q, h.z).filter(|z| (z - h.z).abs() < 0.5).unwrap_or(h.z);
                            self.fly(q.extend(z), 0.0, To::Ground);
                        }
                        _ => self.does = Does::Sits { on, left: dice.range(4.0, 12.0) },
                    }
                }
            }
            Does::Flies { from, to, mut t, takes, high, then } => {
                t += dt;
                if t < 0.0 {
                    self.does = Does::Flies { from, to, t, takes, high, then };
                    return;
                }
                let f = (t / takes).min(1.0);
                // slow off the ground and onto it
                let s = f * f * (3.0 - 2.0 * f) * 0.5 + f * 0.5;
                let rise = (std::f32::consts::PI * s).sin().max(0.0).powf(0.7);
                let mut p = from.lerp(to, s) + Vec3::Z * high * rise;
                // a light swing to one side: no straight lines
                let way = (to - from).truncate().normalize_or(Vec2::Y);
                p += (Vec2::new(way.y, -way.x) * (std::f32::consts::PI * s).sin() * (self.size - 1.0) * 30.0).extend(0.0);
                let v = p - self.pos;
                if v.length() > 1e-4 {
                    let want = v.x.atan2(v.y);
                    let turn = (want - self.heading + std::f32::consts::PI).rem_euclid(std::f32::consts::TAU) - std::f32::consts::PI;
                    self.heading += turn * (dt * 7.0).min(1.0);
                    self.roll = (turn * 0.8).clamp(-0.6, 0.6);
                    let climb = (v.z / v.truncate().length().max(0.01)).atan().clamp(-0.5, 0.8);
                    self.pitch += (climb + if f > 0.85 { 0.5 } else { 0.0 } - self.pitch) * (dt * 6.0).min(1.0);
                }
                self.pos = p;
                self.does = Does::Flies { from, to, t, takes, high, then };
                // what it is going to sit on is gone, or something came there: elsewhere
                if f > 0.6 && f < 0.97 {
                    let bad = match then {
                        To::Perch(id) => a.place(id).is_none() || a.threat(to).0 < if a.place(id).is_some_and(|p| p.kind == place::CAR) { 0.4 } else { 0.9 },
                        To::Ground => a.threat(to).0 < 1.3,
                        _ => false,
                    };
                    if bad {
                        self.away(a, home, dice);
                        return;
                    }
                }
                if f >= 1.0 {
                    self.roll = 0.0;
                    self.pitch = 0.0;
                    self.does = match then {
                        To::Perch(id) if a.place(id).is_some() => Does::Sits { on: id, left: dice.range(8.0, 45.0) },
                        To::Away => return,
                        To::Ground => Does::Walks { to: self.pos.truncate(), wait: dice.range(0.2, 1.0), peck: 0.0 },
                        _ => {
                            let r = 9.0;
                            let side = Vec2::new(self.heading.cos(), -self.heading.sin());
                            let c = self.pos.truncate() + side * r;
                            let d = -side;
                            Does::Circles { about: c.extend(self.pos.z + 2.0), r, a: d.x.atan2(d.y), left: dice.range(4.0, 9.0) }
                        }
                    };
                }
            }
            Does::Circles { about, r, a: mut w, mut left } => {
                w += speed_of(self.kind) * 0.7 / r * dt;
                left -= dt;
                let z = about.z + (w * 0.37).sin() * 1.5;
                let p = about.truncate() + Vec2::new(w.sin(), w.cos()) * r;
                let z = self.pos.z + (z - self.pos.z) * dt.min(1.0);
                self.pos = self.pos.lerp(p.extend(z), (dt * 4.0).min(1.0));
                self.pos.z = z;
                self.heading = w + std::f32::consts::FRAC_PI_2;
                self.roll = 0.35;
                self.pitch = 0.0;
                self.does = Does::Circles { about, r, a: w, left };
                if left <= 0.0 {
                    self.away(a, home.filter(|_| self.kind != GULL), dice);
                    if let Does::Flies { then: To::Air, .. } = self.does {
                        self.does = Does::Circles { about, r, a: w, left: 15.0 };
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------- what they look like

struct Look {
    body: u32,
    wing: u32,
    tip: u32,
    head: u32,
    beak: u32,
    legs: u32,
    /// of a body as long as a pigeon's; the wings' reach to one side (m, before it)
    size: f32,
    reach: f32,
}

const LOOKS: [Look; 3] = [
    Look { body: 0x8A8E96, wing: 0x9EA2AA, tip: 0x3A3D44, head: 0x4C5A58, beak: 0x2E2A28, legs: 0xA8483C, size: 1.0, reach: 0.31 },
    Look { body: 0xF0F0EC, wing: 0xA9B0B8, tip: 0x1E1F22, head: 0xF4F4F0, beak: 0xE0A528, legs: 0xD9A24A, size: 1.3, reach: 0.46 },
    Look { body: 0x8C7A66, wing: 0x6A4F38, tip: 0x3C2D22, head: 0x6B5443, beak: 0x3A332C, legs: 0x8A6A58, size: 0.5, reach: 0.25 },
];

pub fn mesh(k: i32) -> Option<Shape> {
    let (far, kind, pose) = (k >= 100, k % 100 / 10, k % 10);
    let l = LOOKS.get(kind as usize).filter(|_| k < 200 && pose <= GLIDE)?;
    let n = if far { 4 } else { 8 };
    let mut s = Shape::default();
    let r = |x: f32, y: f32| Vec2::new(x, y);
    let p = |x: f32, y: f32, z: f32| Vec3::new(x, y, z);
    let flies = pose >= UP;
    // the body: level in the air, a little up in front on the ground
    let (back, belly, chest, neck) = if flies { (0.13, 0.13, 0.135, 0.15) } else { (0.095, 0.115, 0.14, 0.18) };
    s.colour(l.body);
    if far {
        s.skin(&[(p(0.0, -0.11, back), r(0.012, 0.01)), (p(0.0, 0.0, belly), r(0.05, 0.05)), (p(0.0, 0.09, neck), r(0.02, 0.022))], n);
    } else {
        s.skin(&[(p(0.0, -0.12, back), r(0.014, 0.008)), (p(0.0, -0.06, belly), r(0.04, 0.036)), (p(0.0, 0.01, belly + 0.005), r(0.055, 0.053)), (p(0.0, 0.065, chest), r(0.046, 0.05)), (p(0.0, 0.1, neck), r(0.022, 0.026))], n);
    }
    // the tail: a fan, wider in the air
    let w = if flies { 0.055 } else { 0.026 };
    s.colour(l.tip).face(&[p(-0.012, -0.1, back), p(0.012, -0.1, back), p(w, -0.215, back - 0.012), p(-w, -0.215, back - 0.012)]);
    // the head, down to the ground when it pecks, forward at each step
    let head = match pose {
        PECK => p(0.0, 0.15, 0.045),
        STEP => p(0.0, 0.135, 0.225),
        STAND => p(0.0, 0.105, 0.232),
        _ => p(0.0, 0.155, 0.158),
    };
    let way = match pose {
        PECK => p(0.0, 0.35, -1.0).normalize(),
        _ => p(0.0, 1.0, -0.12).normalize(),
    };
    s.colour(l.head);
    s.bar(p(0.0, 0.085, neck - if flies { 0.004 } else { 0.02 }), head - way * 0.01, 0.03, 0.018, n.min(6));
    s.skin(&[(head - way * 0.026, r(0.008, 0.008)), (head, r(0.0235, 0.024)), (head + way * 0.022, r(0.012, 0.012))], n);
    s.colour(l.beak).bar(head + way * 0.018, head + way * if kind == 1 { 0.062 } else { 0.045 }, 0.006, 0.001, 3);
    if flies {
        // the wings in two pieces each, the arm and the hand
        let (arm, hand) = match pose {
            UP => (0.85, 1.15),
            LEVEL => (0.12, -0.05),
            DOWN => (-0.55, -0.95),
            _ => (0.16, 0.05),
        };
        for side in [-1.0, 1.0f32] {
            let at = |x: f32, y: f32| {
                let bend = l.reach * 0.48;
                let (a, h) = (x.min(bend), (x - bend).max(0.0));
                p(side * (0.03 + a * f32::cos(arm) + h * f32::cos(hand)), y, belly + 0.035 + a * f32::sin(arm) + h * f32::sin(hand))
            };
            let e = l.reach;
            s.colour(l.wing).face(&[at(0.0, 0.07), at(e * 0.48, 0.1), at(e * 0.48, -0.055), at(0.0, -0.07)]);
            s.face(&[at(e * 0.48, 0.1), at(e * 0.78, 0.055), at(e * 0.78, -0.065), at(e * 0.48, -0.055)]);
            s.colour(l.tip).face(&[at(e * 0.78, 0.055), at(e, -0.03), at(e * 0.95, -0.08), at(e * 0.78, -0.065)]);
        }
    } else {
        // folded along the body, their tips over the tail
        for side in [-1.0, 1.0f32] {
            let (a, b, c, d) = (p(side * 0.05, 0.06, chest + 0.03), p(side * 0.07, -0.005, belly + 0.02), p(side * 0.018, -0.17, back + 0.006), p(side * 0.042, -0.03, belly + 0.056));
            s.colour(l.wing).face(&[a, b, c, d]);
            if !far && kind == 0 {
                // a pigeon's two dark bars
                let o = Vec3::new(side * 0.003, 0.0, 0.003);
                s.colour(l.tip).face(&[b.lerp(c, 0.3) + o, b.lerp(c, 0.38) + o, d.lerp(c, 0.38) + o, d.lerp(c, 0.3) + o]);
            }
        }
        if !far {
            s.colour(l.legs);
            for side in [-1.0, 1.0f32] {
                let y = if pose == STEP { side * 0.03 } else { 0.0 };
                s.bar(p(side * 0.022, 0.0, 0.07), p(side * 0.024, y, 0.004), 0.004, 0.004, 3);
                s.face(&[p(side * 0.024, y - 0.012, 0.003), p(side * 0.038, y + 0.03, 0.003), p(side * 0.01, y + 0.03, 0.003)]);
            }
        }
    }
    s.scale(l.size);
    Some(s)
}

#[cfg(test)]
mod tests {
    use super::super::{BIRDS, OoWild, OoWildMover, OoWildView};
    use super::*;

    fn town() -> Vec<OoWildPlace> {
        let mut v = Vec::new();
        for k in 0..40 {
            v.push(OoWildPlace { id: k, kind: place::PAVEMENT, x: -60.0 + k as f32 * 3.0, y: 6.0, ..Default::default() });
        }
        v.push(OoWildPlace { id: 100, kind: place::SQUARE, x: 25.0, y: 20.0, ..Default::default() });
        for k in 0..6 {
            v.push(OoWildPlace { id: 200 + k, kind: place::ROOF, x: -50.0 + k as f32 * 20.0, y: 14.0, z: 9.0, heading: 90.0, size: 0.0 });
            v.push(OoWildPlace { id: 300 + k, kind: place::CAR, x: -50.0 + k as f32 * 20.0, y: 3.0, z: 1.45, heading: 90.0, size: 0.0 });
        }
        v
    }
    fn view() -> OoWildView {
        OoWildView { z: 1.7, dt: 0.05, hour: 12.0, month: 6, what: BIRDS, most_birds: 60, ..Default::default() }
    }
    fn flat(_: Vec2, _: f32) -> Option<f32> {
        Some(0.0)
    }
    fn run(w: &mut OoWild, v: OoWildView, movers: &[OoWildMover], s: f32) {
        for _ in 0..(s / v.dt) as usize {
            w.frame(v, movers, &flat);
        }
    }
    fn on_ground(w: &OoWild) -> usize {
        w.birds.all.iter().filter(|b| matches!(b.does, Does::Walks { .. })).count()
    }

    #[test]
    fn most_are_on_the_ground_within_the_cap() {
        let mut w = OoWild { places: town(), ..Default::default() };
        for _ in 0..40 {
            run(&mut w, view(), &[], 3.0);
            assert!(w.birds.all.len() <= 60);
        }
        let (n, g) = (w.birds.all.len(), on_ground(&w));
        assert!(n >= 25 && g * 10 >= n * 7, "{g} of {n}");
        assert!(w.birds.all.iter().filter(|b| matches!(b.does, Does::Walks { .. })).all(|b| b.pos.z == 0.0));
    }

    #[test]
    fn who_walks_through_them_makes_them_fly_and_they_perch_and_come_back() {
        let mut w = OoWild { places: vec![OoWildPlace { id: 1, kind: place::SQUARE, x: 30.0, ..Default::default() }], ..Default::default() };
        run(&mut w, view(), &[], 2.0);
        w.places = town();
        w.birds.flocks.truncate(1);
        let n = w.birds.all.len();
        assert!(n >= 6 && on_ground(&w) == n);
        let one = OoWildMover { x: 30.0, speed: 1.3, ..Default::default() };
        let v = OoWildView { most_birds: n as i32, ..view() };
        let mut perched = 0;
        for _ in 0..8 {
            run(&mut w, v, &[one], 1.0);
            perched = perched.max(w.birds.all.iter().filter(|b| matches!(b.does, Does::Sits { .. })).count());
        }
        assert!(perched >= 2, "{perched} sit");
        assert!(w.birds.all.iter().all(|b| !matches!(b.does, Does::Walks { .. }) || b.pos.distance(Vec3::new(30.0, 0.0, 0.0)) > 1.0));
        run(&mut w, v, &[], 70.0);
        assert!(on_ground(&w) * 10 >= n * 5, "{} of {n} are back", on_ground(&w));
    }

    #[test]
    fn nobody_stays_on_a_car_that_goes() {
        let mut w = OoWild { places: town(), ..Default::default() };
        run(&mut w, view(), &[], 1.0);
        let b = &mut w.birds.all[0];
        b.pos = Vec3::new(-50.0, 3.0, 1.45);
        b.does = Does::Sits { on: 300, left: 99.0 };
        // it drives off under it, though the list of parked cars still has it
        let car = OoWildMover { x: -50.0, y: 3.0, heading: 90.0, wide: 0.9, long: 2.1, speed: 0.6, kind: 1, ..Default::default() };
        run(&mut w, view(), &[car], 0.2);
        assert!(matches!(w.birds.all[0].does, Does::Flies { .. }));
        // and it is not in the list any more
        w.birds.all[1].does = Does::Sits { on: 301, left: 99.0 };
        w.places.retain(|p| p.id != 301);
        run(&mut w, view(), &[], 0.2);
        assert!(matches!(w.birds.all[1].does, Does::Flies { .. }));
    }

    #[test]
    fn gulls_by_the_water_and_few_at_night() {
        let mut w = OoWild { places: (0..30).map(|k| OoWildPlace { id: k, kind: place::WATER, x: 20.0 + k as f32 * 2.0, y: 30.0, ..Default::default() }).collect(), ..Default::default() };
        run(&mut w, view(), &[], 30.0);
        assert!(w.birds.all.len() > 5 && w.birds.all.iter().all(|b| b.kind == GULL));
        run(&mut w, OoWildView { hour: 1.0, ..view() }, &[], 60.0);
        assert!(w.birds.all.len() <= 20, "{}", w.birds.all.len());
        w.frame(OoWildView { what: 0, ..view() }, &[], &flat);
        assert!(w.birds.all.is_empty() && w.out.is_empty());
    }

    #[test]
    fn they_never_jump() {
        let mut w = OoWild { places: town(), ..Default::default() };
        run(&mut w, view(), &[], 1.0);
        let mut was: Vec<Vec3> = Vec::new();
        for k in 0..3000 {
            let one = OoWildMover { x: (k as f32 * 0.07).sin() * 60.0, y: 6.0, speed: 1.3, ..Default::default() };
            w.birds.come_t = 9.0; // (the same ones all along)
            w.frame(view(), &[one], &flat);
            let now: Vec<Vec3> = w.birds.all.iter().map(|b| b.pos).collect();
            if was.len() == now.len() {
                for (a, b) in was.iter().zip(&now) {
                    assert!(a.distance(*b) < 1.9, "{a} {b}");
                }
            }
            was = now;
        }
    }

    #[test]
    fn meshes_are_small_and_stand_on_the_ground() {
        for k in (0..200).filter(|k| k % 10 <= GLIDE && k % 100 < 30) {
            let s = mesh(k).unwrap();
            let (lo, hi) = s.size();
            assert!(s.i.len() / 6 < if k < 100 { 190 } else { 95 }, "{k}: {}", s.i.len() / 6);
            assert!(lo.z > -0.2 && hi.z < 0.8 && hi.y - lo.y < 0.7, "{k}: {lo} {hi}");
            assert_eq!(s.parts.iter().map(|p| p.count).sum::<u32>() as usize, s.i.len());
            assert!(s.v.iter().flatten().all(|f| f.is_finite()));
        }
        assert!(mesh(37).is_none() && mesh(7).is_none());
    }
}
