//! Rain water on the streets (Feditor): a square of cells round the view that rain falls into. The water runs down the
//! real shape of what lies under each cell, gathers in its hollows and against its kerbs, and wheels push it aside.
//!
//! Shallow water as Bates, Horritt and Fewtrell (2010) simplify it for floods: between every two cells a flow with its
//! own inertia, driven by the difference of the two water levels and slowed by the ground's friction (that part implicit,
//! so a film a tenth of a millimetre thick is as stable as a pond). No cell gives away more than it has, so depths never
//! fall below zero and what leaves one cell is what arrives in the next.
//!
//! It knows nothing of the map: the editor says how high each cell is (`oo_water_ground`) and on which thread it runs
//! (one of its own, `mod_street_water.inc.cpp`). `include/omsi/vehicle/oo_vehicle.h` has the C side.

use std::collections::{BinaryHeap, HashMap};

const G: f32 = 9.81;
/// Manning's n squared: 0.016 for asphalt (FHWA HEC-22: 0.013 to 0.016), 0.05 for earth and grass (thin sheets through grass
/// have more, 0.15 to 0.24, a ditch 0.03). The 0.6 fits h^2.5, which needs no cube root, to his h^(7/3) between 1 and 10 cm;
/// at 1 mm it comes to what a laminar film does. (Half of each: a face adds up its two cells.)
const FRICTION_ROAD: f32 = 0.5 * G * 0.000256 * 0.6;
const FRICTION_SOIL: f32 = 0.5 * G * 0.0025 * 0.6;
/// Under this (m) a face lets nothing through.
const FILM: f32 = 1e-5;
/// Water deeper than this over a face flows as if it were this deep (keeps the steps few).
const FACE_MAX: f32 = 1.2;
/// The fastest it runs (m/s).
const V_MAX: f32 = 3.0;
/// Share of a cell a wave may cross in one step.
const COURANT: f32 = 0.45;
/// What a wave loses a second whatever its depth: a pond rocked by a bus lies still again after some seconds.
const CALM: f32 = 0.3;
/// A current that runs down with the ground this steep or more loses nothing of the sort, only what the ground's friction
/// takes: held back too, the water in a gutter ran at a third of its speed and stood three times as deep.
const RUNS: f32 = 0.004;
/// Where there is no ground: a wall higher than any map.
const WALL: f32 = 1.0e6;
/// Cells a side of a block the picture is drawn in.
pub const BLOCK: usize = 16;
/// Cells a side of a square its flow is told for (what a wheel stirs up by itself is mostly lost in it).
pub const FLOW: usize = 4;
/// A block with water deeper than this (m) somewhere has a surface of its own to be drawn.
const SURFACE_FROM: f32 = 0.018;

/// What a cell is made of (bits).
pub const ROAD: u8 = 1;
/// A roof over it (a tunnel, under a bridge): no rain falls there.
pub const COVER: u8 = 2;
/// The road's author marked it with puddles: its small hollows are deeper.
pub const DENTS: u8 = 4;

/// How much comes and goes, metres of water a second.
#[derive(Clone, Copy, Debug)]
struct Rates {
    /// The heaviest rain.
    rain: f32,
    /// What a road loses however little is on it (it dries, its joints and drains take it).
    road: f32,
    /// What earth and grass drink.
    soil: f32,
    /// From this depth on the drains take a share of the rest, that much a second.
    drain_from: f32,
    drain: f32,
    /// With no rain falling the drains catch up: a share of all the water a second.
    after: f32,
    /// The most rain a cell just come into the square is taken to have had.
    column: f32,
}

// Real rain (10 mm in an hour) would take an evening to make a puddle: this one falls some 30 to 100 times as fast.
const PUDDLES: Rates = Rates { rain: 1.0e-4, road: 1.2e-5, soil: 2.0e-4, drain_from: 0.025, drain: 0.05, after: 0.004, column: 0.012 };
const FLOOD: Rates = Rates { rain: 3.5e-4, road: 1.2e-5, soil: 6.0e-5, drain_from: 0.30, drain: 0.02, after: 0.004, column: 0.12 };

/// A wheel's way since the last step.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct OoWaterWheel {
    /// From and to (world, m).
    pub x0: f32,
    pub y0: f32,
    pub x1: f32,
    pub y1: f32,
    /// Half its width, how high its lowest point is (world, m), how fast it goes (m/s).
    pub half: f32,
    pub bottom: f32,
    pub speed: f32,
}

/// So many blocks the square has left are remembered (some 1.5 KB each).
const REMEMBERED: usize = 3072;

/// The water on a block the square has gone away from.
struct Left {
    /// The ground (not a number: none known) and the depth on it, and the rain there had been (`column`).
    bed: [f32; BLOCK * BLOCK],
    h: [f32; BLOCK * BLOCK],
    column: f32,
    turn: u64,
}

pub struct OoWater {
    n: usize,
    cell: f32,
    /// The south-west corner, in cells from the world's origin.
    cx: i64,
    cy: i64,
    placed: bool,
    /// Heights are kept against this one (f32 has little left for millimetres 500 m up).
    z0: f32,
    z0_set: bool,
    bed: Vec<f32>,
    h: Vec<f32>,
    /// Flow (m2/s) to the next cell east and north.
    qx: Vec<f32>,
    qy: Vec<f32>,
    foam: Vec<f32>,
    kind: Vec<u8>,
    /// The editor has said what is there (also when it was: nothing).
    known: Vec<bool>,
    /// Just come in: its water is still to be guessed (`settle`).
    fresh: Vec<bool>,
    any_fresh: bool,
    share: Vec<f32>,
    rates: Rates,
    /// How much rain has fallen on a cell nothing runs off or to (m).
    column: f32,
    deepest: f32,
    /// By the block's place in the world.
    left: HashMap<(i64, i64), Box<Left>>,
    turn: u64,
}

/// What the ground of a kind of cell holds water back with.
#[inline(always)]
fn rough(kind: u8) -> f32 {
    if kind & ROAD != 0 { FRICTION_ROAD } else { FRICTION_SOIL }
}
/// The flow through one face after `dt`: `kg` = g dt / cell, `kf` = friction dt, `kc` = what a wave loses, `kr` = 1 / the
/// step from cell to cell from which on it is a current (`RUNS`).
#[inline(always)]
#[allow(clippy::too_many_arguments)]
fn face(b0: f32, h0: f32, b1: f32, h1: f32, q: f32, kg: f32, kf: f32, kc: f32, kr: f32) -> f32 {
    let (s0, s1) = (b0 + h0, b1 + h1);
    let hf = (s0.max(s1) - b0.max(b1)).min(FACE_MAX);
    let on = if hf > FILM { 1.0 } else { 0.0 };
    let hf = hf.max(FILM);
    // (downhill for the ground and for the water's surface alike)
    let way = 1.0f32.copysign(q);
    let runs = (((b0 - b1) * way).min((s0 - s1) * way) * kr).max(0.0).min(1.0);
    let q = (q - kg * hf * (s1 - s0)) / (1.0 + kc * (1.0 - runs) + kf * q.abs() / (hf * hf * hf.sqrt()));
    let most = V_MAX * hf;
    on * q.max(-most).min(most)
}

/// 0..1, the same for the same place on every machine.
fn hash(x: i64, y: i64) -> f32 {
    let mut z = (x as u64).wrapping_mul(0x9e37_79b9_7f4a_7c15) ^ (y as u64).wrapping_mul(0xc2b2_ae3d_27d4_eb4f);
    z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
    ((z ^ (z >> 31)) >> 40) as f32 / (1u64 << 24) as f32
}
fn noise(x: f64, y: f64) -> f32 {
    let (ix, iy) = (x.floor(), y.floor());
    let ease = |t: f32| t * t * (3.0 - 2.0 * t);
    let (u, v) = (ease((x - ix) as f32), ease((y - iy) as f32));
    let (ix, iy) = (ix as i64, iy as i64);
    let row = |j: i64| hash(ix, j) * (1.0 - u) + hash(ix + 1, j) * u;
    row(iy) * (1.0 - v) + row(iy + 1) * v
}
/// How deep a worn road is hollowed at a place (m). The maps' roads are as flat as a table: without this the rain lay on
/// them as one even film. The same two sizes of patches the painted puddles had.
fn dent(x: f64, y: f64, kind: u8) -> f32 {
    if kind & ROAD == 0 {
        return 0.0;
    }
    let p = noise(x * 0.16, y * 0.16) * 0.65 + noise(x * 0.63, y * 0.63) * 0.35;
    let t = ((p - 0.50) / 0.25).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t) * if kind & DENTS != 0 { 0.020 } else { 0.010 }
}

impl OoWater {
    pub fn new(n: usize, cell: f32) -> OoWater {
        let n = (n.clamp(64, 512) / BLOCK) * BLOCK;
        let all = n * n;
        OoWater {
            n,
            cell: cell.clamp(0.1, 2.0),
            cx: 0,
            cy: 0,
            placed: false,
            z0: 0.0,
            z0_set: false,
            bed: vec![WALL; all],
            h: vec![0.0; all],
            qx: vec![0.0; all],
            qy: vec![0.0; all],
            foam: vec![0.0; all],
            kind: vec![0; all],
            known: vec![false; all],
            fresh: vec![false; all],
            any_fresh: false,
            share: vec![1.0; all],
            rates: PUDDLES,
            column: 0.0,
            deepest: 0.0,
            left: HashMap::new(),
            turn: 0,
        }
    }

    pub fn set_flood(&mut self, flood: bool) {
        self.rates = if flood { FLOOD } else { PUDDLES };
    }

    /// Moves the square; what stays inside keeps its place in the world, water and all.
    pub fn place(&mut self, cx: i64, cy: i64) {
        let (dx, dy) = (cx - self.cx, cy - self.cy);
        if self.placed && dx == 0 && dy == 0 {
            return;
        }
        if self.placed {
            self.remember(dx, dy);
        }
        let n = self.n as i64;
        let keep = self.placed && dx.abs() < n && dy.abs() < n;
        fn shift<T: Copy>(v: &mut Vec<T>, n: i64, dx: i64, dy: i64, none: T, keep: bool) {
            let mut out = vec![none; v.len()];
            if keep {
                let (x0, x1) = ((-dx).max(0), (n - dx).min(n));
                for y in (-dy).max(0)..(n - dy).min(n) {
                    let (to, from) = ((y * n + x0) as usize, ((y + dy) * n + x0 + dx) as usize);
                    let len = (x1 - x0) as usize;
                    out[to..to + len].copy_from_slice(&v[from..from + len]);
                }
            }
            *v = out;
        }
        shift(&mut self.bed, n, dx, dy, WALL, keep);
        for v in [&mut self.h, &mut self.qx, &mut self.qy, &mut self.foam] {
            shift(v, n, dx, dy, 0.0, keep);
        }
        shift(&mut self.kind, n, dx, dy, 0, keep);
        shift(&mut self.known, n, dx, dy, false, keep);
        shift(&mut self.fresh, n, dx, dy, false, keep);
        if !keep {
            self.z0_set = false;
            self.deepest = 0.0;
        }
        (self.cx, self.cy, self.placed) = (cx, cy, true);
    }

    /// What goes out of the square when it moves by dx, dy is kept, for when somebody comes back.
    fn remember(&mut self, dx: i64, dy: i64) {
        let (n, b) = (self.n as i64, BLOCK as i64);
        self.turn += 1;
        for y in 0..n {
            for x in 0..n {
                let i = (y * n + x) as usize;
                if (dx..dx + n).contains(&x) && (dy..dy + n).contains(&y) || !self.known[i] || self.bed[i] == WALL || self.fresh[i] {
                    continue;
                }
                let (wx, wy) = (self.cx + x, self.cy + y);
                let k = (wy.rem_euclid(b) * b + wx.rem_euclid(b)) as usize;
                let to = self.left.entry((wx.div_euclid(b), wy.div_euclid(b))).or_insert_with(|| Box::new(Left { bed: [f32::NAN; BLOCK * BLOCK], h: [0.0; BLOCK * BLOCK], column: 0.0, turn: 0 }));
                (to.bed[k], to.h[k], to.column, to.turn) = (self.bed[i] + self.z0, self.h[i], self.column, self.turn);
            }
        }
        if self.left.len() > REMEMBERED {
            // (the oldest third)
            let mut turns: Vec<u64> = self.left.values().map(|l| l.turn).collect();
            turns.sort_unstable();
            let old = turns[turns.len() / 3];
            self.left.retain(|_, l| l.turn > old);
        }
    }

    /// The water cell `i` had when the square left it, with what has dried since: `None` where it never was, or where
    /// the ground is another by now. `guess`: what it would have by the rain alone.
    fn recall(&self, i: usize, guess: f32) -> Option<f32> {
        let (b, n) = (BLOCK as i64, self.n);
        let (wx, wy) = (self.cx + (i % n) as i64, self.cy + (i / n) as i64);
        let l = self.left.get(&(wx.div_euclid(b), wy.div_euclid(b)))?;
        let k = (wy.rem_euclid(b) * b + wx.rem_euclid(b)) as usize;
        if !((self.bed[i] + self.z0 - l.bed[k]).abs() < 0.05) {
            return None;
        }
        // (it has rained on: no less than what was there)
        Some(if self.column >= l.column { if self.column > l.column * 1.2 { l.h[k].max(guess) } else { l.h[k] } } else { l.h[k] * self.column / l.column })
    }

    /// The ground in this rectangle (world, m) is to be looked at again; the water on it stays.
    pub fn forget(&mut self, x0: f32, y0: f32, x1: f32, y1: f32) {
        let n = self.n as i64;
        let at = |v: f32, c: i64| ((v / self.cell).floor() as i64).saturating_sub(c);
        let (ax, bx) = (at(x0, self.cx).max(0), at(x1, self.cx).min(n - 1));
        for y in at(y0, self.cy).max(0)..=at(y1, self.cy).min(n - 1) {
            for x in ax..=bx {
                self.known[(y * n + x) as usize] = false;
            }
        }
    }

    pub fn missing(&self, out: &mut [i32]) -> usize {
        let mut k = 0;
        for (i, known) in self.known.iter().enumerate() {
            if !known {
                if k == out.len() {
                    break;
                }
                out[k] = i as i32;
                k += 1;
            }
        }
        k
    }

    fn centre(&self, i: usize) -> (f64, f64) {
        let c = self.cell as f64;
        (((self.cx + (i % self.n) as i64) as f64 + 0.5) * c, ((self.cy + (i / self.n) as i64) as f64 + 0.5) * c)
    }

    /// What lies at cell `i`: its height (not a number: nothing at all) and what it is.
    pub fn ground(&mut self, i: usize, z: f32, kind: u8) {
        if i >= self.bed.len() {
            return;
        }
        self.known[i] = true;
        self.kind[i] = kind;
        let was = self.bed[i];
        if !z.is_finite() || z.abs() > 1.0e5 {
            (self.bed[i], self.h[i], self.fresh[i]) = (WALL, 0.0, false);
            return;
        }
        if !self.z0_set {
            (self.z0, self.z0_set) = (z.floor(), true);
        }
        let (x, y) = self.centre(i);
        let bed = z - self.z0 - dent(x, y, kind);
        self.bed[i] = bed;
        // new here, or another street above or below the one there was: other water
        if was == WALL || (bed - was).abs() > 0.5 {
            (self.h[i], self.qx[i], self.qy[i], self.foam[i]) = (0.0, 0.0, 0.0, 0.0);
            self.fresh[i] = true;
            self.any_fresh = true;
        }
    }

    /// How high water would stand on every cell before it runs over (priority flood, Barnes et al. 2014).
    fn spill(&self) -> Vec<f32> {
        let n = self.n;
        let mut level = vec![f32::NAN; n * n];
        let mut open: BinaryHeap<(i32, u32)> = BinaryHeap::new(); // (lowest first: the height in tenths of a mm, negative)
        let mut pit: Vec<u32> = Vec::new();
        let key = |z: f32| -((z * 1.0e4) as i32);
        for k in 0..n {
            for i in [k, (n - 1) * n + k, k * n, k * n + n - 1] {
                if level[i].is_nan() && self.bed[i] != WALL {
                    level[i] = self.bed[i];
                    open.push((key(level[i]), i as u32));
                }
            }
        }
        while let Some(i) = pit.pop().or_else(|| open.pop().map(|(_, i)| i)) {
            let i = i as usize;
            let (x, y, z) = (i % n, i / n, level[i]);
            for (there, j) in [(x > 0, i.wrapping_sub(1)), (x + 1 < n, i + 1), (y > 0, i.wrapping_sub(n)), (y + 1 < n, i + n)] {
                if !there || !level[j].is_nan() || self.bed[j] == WALL {
                    continue;
                }
                if self.bed[j] <= z {
                    level[j] = z;
                    pit.push(j as u32);
                } else {
                    level[j] = self.bed[j];
                    open.push((key(level[j]), j as u32));
                }
            }
        }
        level
    }

    /// Gives what has just come into the square the water it would have by now: a street driven to must not lie dry until
    /// the bus is there. Its hollows are filled as far as the rain so far goes.
    pub fn settle(&mut self) {
        if !std::mem::take(&mut self.any_fresh) {
            return;
        }
        // (how much lies on what was already here, roads and earth apart)
        let mut sum = [(0.0f64, 0u32); 2];
        for i in 0..self.h.len() {
            if self.bed[i] != WALL && !self.fresh[i] && self.kind[i] & COVER == 0 {
                let s = &mut sum[(self.kind[i] & ROAD) as usize];
                *s = (s.0 + self.h[i] as f64, s.1 + 1);
            }
        }
        let mean = sum.map(|(s, k)| if k > 200 { (s / k as f64) as f32 } else { self.column * 0.3 });
        let level = if self.column > 1e-5 { self.spill() } else { Vec::new() };
        for i in 0..self.h.len() {
            if !std::mem::take(&mut self.fresh[i]) || level.is_empty() || self.kind[i] & COVER != 0 || self.bed[i] == WALL {
                continue;
            }
            let hollow = if level[i].is_nan() { 0.0 } else { (level[i] - self.bed[i]).max(0.0) };
            let guess = hollow.min(self.column * 5.0).max(mean[(self.kind[i] & ROAD) as usize].min(self.column));
            self.h[i] = self.recall(i, guess).unwrap_or(guess);
        }
    }

    /// Rain in and what the ground and the drains take out.
    fn weather(&mut self, dt: f32, rain: f32) {
        let r = self.rates;
        let after = if rain > 0.0 { 0.0 } else { r.after };
        let falls = rain * r.rain;
        self.column = (self.column + (falls - if rain > 0.0 { r.road } else { r.road + after * self.column }) * dt).clamp(0.0, r.column);
        for ((h, kind), bed) in self.h.iter_mut().zip(&self.kind).zip(&self.bed) {
            let get = if kind & COVER != 0 || *bed == WALL { 0.0 } else { falls };
            let lose = if kind & ROAD != 0 { r.road } else { r.soil };
            let drains = (*h - r.drain_from).max(0.0) * r.drain + *h * after;
            *h = (*h + (get - lose - drains) * dt).max(0.0);
        }
    }

    /// One step of the flow. The sum of all depths does not change in here.
    fn flow(&mut self, dt: f32) {
        let n = self.n;
        let (kg, kw, kr, kc) = (G * dt / self.cell, CALM * dt, 1.0 / (RUNS * self.cell), dt / self.cell);
        for y in 0..n {
            let row = y * n..(y + 1) * n;
            let (b, h, k, q) = (&self.bed[row.clone()], &self.h[row.clone()], &self.kind[row.clone()], &mut self.qx[row]);
            for (((q, b), h), k) in q.iter_mut().zip(b.windows(2)).zip(h.windows(2)).zip(k.windows(2)) {
                *q = face(b[0], h[0], b[1], h[1], *q, kg, (rough(k[0]) + rough(k[1])) * dt, kw, kr);
            }
            q[n - 1] = 0.0;
        }
        {
            let m = n * (n - 1);
            let (b0, b1, h0, h1) = (&self.bed[..m], &self.bed[n..], &self.h[..m], &self.h[n..]);
            let (k0, k1) = (&self.kind[..m], &self.kind[n..]);
            for ((((((q, b0), b1), h0), h1), k0), k1) in self.qy[..m].iter_mut().zip(b0).zip(b1).zip(h0).zip(h1).zip(k0).zip(k1) {
                *q = face(*b0, *h0, *b1, *h1, *q, kg, (rough(*k0) + rough(*k1)) * dt, kw, kr);
            }
            self.qy[m..].fill(0.0);
        }
        // nobody gives more than there is
        for y in 0..n {
            for x in 0..n {
                let i = y * n + x;
                let west = if x > 0 { self.qx[i - 1] } else { 0.0 };
                let south = if y > 0 { self.qy[i - n] } else { 0.0 };
                let out = (self.qx[i].max(0.0) + (-west).max(0.0) + self.qy[i].max(0.0) + (-south).max(0.0)) * kc;
                self.share[i] = if out > self.h[i] { self.h[i] / out } else { 1.0 };
            }
        }
        for i in 0..n * n {
            if self.qx[i] != 0.0 {
                self.qx[i] *= if self.qx[i] > 0.0 { self.share[i] } else { self.share[i + 1] };
            }
            if self.qy[i] != 0.0 {
                self.qy[i] *= if self.qy[i] > 0.0 { self.share[i] } else { self.share[i + n] };
            }
        }
        for y in 0..n {
            for x in 0..n {
                let i = y * n + x;
                let west = if x > 0 { self.qx[i - 1] } else { 0.0 };
                let south = if y > 0 { self.qy[i - n] } else { 0.0 };
                self.h[i] = (self.h[i] + (west - self.qx[i] + south - self.qy[i]) * kc).max(0.0);
            }
        }
    }

    /// Where the ground falls away outwards the square's edge is no wall.
    fn edges(&mut self, dt: f32) {
        let n = self.n;
        let keep = 1.0 - (0.6 * dt / self.cell).min(0.9);
        for k in 0..n {
            for (i, inner) in [(k, 2 * n + k), ((n - 1) * n + k, (n - 3) * n + k), (k * n, k * n + 2), (k * n + n - 1, k * n + n - 3)] {
                if self.bed[inner] != WALL && self.bed[i] < self.bed[inner] - 0.002 {
                    self.h[i] *= keep;
                }
            }
        }
    }

    /// The next `dt` seconds with `rain` (0..1) falling.
    pub fn step(&mut self, dt: f32, rain: f32) {
        let dt = if dt.is_finite() { dt.clamp(0.0, 0.1) } else { 0.0 };
        if dt <= 0.0 {
            return;
        }
        self.weather(dt, if rain.is_finite() { rain.clamp(0.0, 1.0) } else { 0.0 });
        self.deepest = self.h.iter().fold(0.0, |a: f32, h| a.max(*h));
        if self.deepest > FILM {
            let wave = (G * self.deepest.min(FACE_MAX)).sqrt().max(1.0);
            let parts = (dt * wave / (COURANT * self.cell)).ceil().clamp(1.0, 8.0) as usize;
            for _ in 0..parts {
                self.flow(dt / parts as f32);
            }
            self.edges(dt);
        } else {
            self.qx.fill(0.0);
            self.qy.fill(0.0);
        }
        let fade = (-0.9 * dt).exp();
        for f in self.foam.iter_mut() {
            *f *= fade;
        }
    }

    /// Wheels through it: what they roll over goes to both sides, with some of their speed. Nothing is lost.
    pub fn wheels(&mut self, wheels: &[OoWaterWheel]) {
        let n = self.n as i64;
        let (c, ox, oy) = (self.cell, self.cx as f64 * self.cell as f64, self.cy as f64 * self.cell as f64);
        for w in wheels {
            let (x0, y0) = ((w.x0 as f64 - ox) as f32 / c, (w.y0 as f64 - oy) as f32 / c); // (in cells from the corner)
            let (x1, y1) = ((w.x1 as f64 - ox) as f32 / c, (w.y1 as f64 - oy) as f32 / c);
            let (dx, dy) = (x1 - x0, y1 - y0);
            let len = dx.hypot(dy);
            let v = w.speed.abs();
            if !(len > 1e-3 && len < 20.0 && v > 0.3 && v < 100.0 && w.half.is_finite()) {
                continue;
            }
            let (fx, fy) = (dx / len, dy / len);
            let half = (w.half / c).clamp(0.05, 2.0);
            let reach = half + 0.4;
            let (ax, bx) = (((x0.min(x1) - reach).floor() as i64).max(0), ((x0.max(x1) + reach).floor() as i64).min(n - 1));
            let (ay, by) = (((y0.min(y1) - reach).floor() as i64).max(0), ((y0.max(y1) + reach).floor() as i64).min(n - 1));
            for y in ay..=by {
                for x in ax..=bx {
                    let i = (y * n + x) as usize;
                    let h = self.h[i];
                    if h < 2e-4 || w.bottom > self.z0 + self.bed[i] + h {
                        continue;
                    }
                    let (px, py) = (x as f32 + 0.5 - x0, y as f32 + 0.5 - y0);
                    let (along, right) = (px * fx + py * fy, px * fy - py * fx);
                    if right.abs() > reach || along < -0.5 || along > len + 0.5 {
                        continue;
                    }
                    let side = if right >= 0.0 { 1.0 } else { -1.0 };
                    let (sx, sy) = (fy * side, -fx * side);
                    let away = reach + 0.6 - right.abs();
                    let (tx, ty) = ((x as f32 + 0.5 + sx * away).floor() as i64, (y as f32 + 0.5 + sy * away).floor() as i64);
                    if tx < 0 || ty < 0 || tx >= n || ty >= n || (tx, ty) == (x, y) {
                        continue;
                    }
                    let t = (ty * n + tx) as usize;
                    if self.bed[t] == WALL || self.bed[t] > self.bed[i] + h + 0.2 {
                        continue; // (a wall beside it: it comes back)
                    }
                    let push = (0.15 + 0.06 * v).min(0.8) * (0.12 / h).min(1.0);
                    let moved = h * push;
                    self.h[i] -= moved;
                    self.h[t] += moved;
                    let run = moved * (0.25 * v).min(1.5);
                    self.qx[t] += sx * run;
                    self.qy[t] += sy * run;
                    let white = (v * 0.05).min(0.8) * (h * 40.0).min(1.0);
                    self.foam[i] = self.foam[i].max(white);
                    self.foam[t] = self.foam[t].max(white * 0.7);
                }
            }
        }
    }

    /// The picture: n x n texels of (height of the water's surface, depth, foam, roof over it), then a row that begins with
    /// (x and y of the corner, cell, 1). `out` holds n * (n + 1) * 4 floats. Where it is dry beside water the surface goes
    /// on level under the ground, so what is drawn ends where the ground comes out of it. Returns the blocks with a surface.
    pub fn picture(&self, out: &mut [f32], blocks: &mut [u16]) -> usize {
        let n = self.n;
        if out.len() < n * (n + 1) * 4 {
            return 0;
        }
        for y in 0..n {
            for x in 0..n {
                let i = y * n + x;
                let (bed, h) = (self.bed[i], self.h[i]);
                let mut top = bed + h;
                if h < 0.001 {
                    let (mut s, mut k) = (0.0, 0.0);
                    for yy in y.saturating_sub(1)..=(y + 1).min(n - 1) {
                        for xx in x.saturating_sub(1)..=(x + 1).min(n - 1) {
                            let j = yy * n + xx;
                            if self.h[j] > 0.004 {
                                s += self.bed[j] + self.h[j];
                                k += 1.0;
                            }
                        }
                    }
                    if k > 0.0 {
                        top = top.min(s / k);
                    }
                }
                let top = if bed == WALL { -WALL } else { self.z0 + top };
                let roof = (self.kind[i] & COVER != 0) as u8 as f32;
                out[i * 4..i * 4 + 4].copy_from_slice(&[top, h, self.foam[i].min(1.0), roof]);
            }
        }
        let last = &mut out[n * n * 4..n * (n + 1) * 4];
        last.fill(0.0);
        last[..4].copy_from_slice(&[(self.cx as f64 * self.cell as f64) as f32, (self.cy as f64 * self.cell as f64) as f32, self.cell, 1.0]);
        let mut k = 0;
        for by in 0..n / BLOCK {
            for bx in 0..n / BLOCK {
                let (x0, y0) = (bx * BLOCK, by * BLOCK);
                let wet = (y0..=(y0 + BLOCK).min(n - 1)).any(|y| self.h[y * n + x0..=y * n + (x0 + BLOCK).min(n - 1)].iter().any(|h| *h > SURFACE_FROM));
                if wet && k < blocks.len() {
                    blocks[k] = (bx | by << 8) as u16;
                    k += 1;
                }
            }
        }
        k
    }

    /// How fast the water goes (x, y; m/s) in every square of `FLOW` x `FLOW` cells, row after row from the south-west: what
    /// flows there over what stands there. A film under 2 mm takes nothing along. `out` holds 2 floats a square.
    pub fn flows(&self, out: &mut [f32]) -> usize {
        let (n, m) = (self.n, self.n / FLOW);
        if out.len() < m * m * 2 {
            return 0;
        }
        for (k, v) in out.chunks_exact_mut(2).take(m * m).enumerate() {
            let (x0, y0) = (k % m * FLOW, k / m * FLOW);
            let (mut h, mut x_way, mut y_way) = (0.0f32, 0.0f32, 0.0f32);
            for y in y0..y0 + FLOW {
                for x in x0..x0 + FLOW {
                    let i = y * n + x;
                    let (west, south) = (if x > 0 { self.qx[i - 1] } else { 0.0 }, if y > 0 { self.qy[i - n] } else { 0.0 });
                    h += self.h[i];
                    x_way += 0.5 * (west + self.qx[i]);
                    y_way += 0.5 * (south + self.qy[i]);
                }
            }
            let deep = h > 0.002 * (FLOW * FLOW) as f32;
            v.copy_from_slice(&if deep { [(x_way / h).clamp(-V_MAX, V_MAX), (y_way / h).clamp(-V_MAX, V_MAX)] } else { [0.0, 0.0] });
        }
        m * m
    }

    /// All of it (m3).
    pub fn volume(&self) -> f64 {
        self.h.iter().map(|h| *h as f64).sum::<f64>() * (self.cell as f64) * (self.cell as f64)
    }
}

// ---------------------------------------------------------------------------------------------------------- C ABI

fn with<T>(w: *mut OoWater, none: T, f: impl FnOnce(&mut OoWater) -> T) -> T {
    if w.is_null() {
        return none;
    }
    // (one thread at a time has it: the editor's water thread)
    crate::guard(none, || f(unsafe { &mut *w }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_create(n: i32, cell: f32) -> *mut OoWater {
    crate::guard(std::ptr::null_mut(), || Box::into_raw(Box::new(OoWater::new(n.max(0) as usize, if cell.is_finite() { cell } else { 0.4 }))))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_destroy(w: *mut OoWater) {
    if !w.is_null() {
        crate::guard((), || drop(unsafe { Box::from_raw(w) }));
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_size(w: *mut OoWater) -> i32 {
    with(w, 0, |w| w.n as i32)
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_place(w: *mut OoWater, cx: i64, cy: i64, flood: i32) {
    with(w, (), |w| {
        w.place(cx, cy);
        w.set_flood(flood != 0);
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_forget(w: *mut OoWater, x0: f32, y0: f32, x1: f32, y1: f32) {
    with(w, (), |w| w.forget(x0, y0, x1, y1))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_missing(w: *mut OoWater, out: *mut i32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with(w, 0, |w| w.missing(unsafe { std::slice::from_raw_parts_mut(out, cap) }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_ground(w: *mut OoWater, cells: *const i32, z: *const f32, kinds: *const u8, count: usize) {
    if cells.is_null() || z.is_null() || kinds.is_null() || count == 0 {
        return;
    }
    with(w, (), |w| {
        let (cells, z, kinds) = unsafe { (std::slice::from_raw_parts(cells, count), std::slice::from_raw_parts(z, count), std::slice::from_raw_parts(kinds, count)) };
        for ((i, z), kind) in cells.iter().zip(z).zip(kinds) {
            w.ground((*i).max(0) as usize, *z, *kind);
        }
        w.settle();
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_wheels(w: *mut OoWater, wheels: *const OoWaterWheel, count: usize) {
    if wheels.is_null() || count == 0 {
        return;
    }
    with(w, (), |w| w.wheels(unsafe { std::slice::from_raw_parts(wheels, count) }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_water_step(w: *mut OoWater, dt: f32, rain: f32) {
    with(w, (), |w| w.step(dt, rain))
}

/// Returns how many blocks have a surface; `deepest` (m) and `volume` (m3) may be null.
#[unsafe(no_mangle)]
pub extern "C" fn oo_water_picture(w: *mut OoWater, texels: *mut f32, floats: usize, blocks: *mut u16, cap: usize, deepest: *mut f32, volume: *mut f64) -> usize {
    if texels.is_null() || blocks.is_null() {
        return 0;
    }
    with(w, 0, |w| {
        let k = w.picture(unsafe { std::slice::from_raw_parts_mut(texels, floats) }, unsafe { std::slice::from_raw_parts_mut(blocks, cap) });
        if !deepest.is_null() {
            unsafe { *deepest = w.deepest };
        }
        if !volume.is_null() {
            unsafe { *volume = w.volume() };
        }
        k
    })
}

/// How fast the water goes (see `OoWater::flows`): 2 floats for each of (n / 4) x (n / 4) squares. Returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_water_flow(w: *mut OoWater, out: *mut f32, floats: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with(w, 0, |w| w.flows(unsafe { std::slice::from_raw_parts_mut(out, floats) }))
}

#[cfg(test)]
mod tests {
    use super::*;

    const STEP: f32 = 1.0 / 30.0;

    /// 64 x 64 cells of 0.4 m from the world's origin over `z`, bare earth (no hollows of its own).
    fn over(z: impl Fn(f32, f32) -> f32) -> OoWater {
        let mut w = OoWater::new(64, 0.4);
        w.place(0, 0);
        lay(&mut w, 0, z);
        w
    }
    fn lay(w: &mut OoWater, kind: u8, z: impl Fn(f32, f32) -> f32) {
        for i in 0..w.n * w.n {
            if !w.known[i] {
                let (x, y) = w.centre(i);
                w.ground(i, z(x as f32, y as f32), kind);
            }
        }
        w.settle();
    }
    fn sound(w: &OoWater) {
        assert!(w.h.iter().all(|h| h.is_finite() && *h >= 0.0));
        assert!(w.qx.iter().chain(&w.qy).all(|q| q.is_finite() && q.abs() <= V_MAX * FACE_MAX * 1.01));
    }
    /// The flow alone: no rain, nothing drunk, edges closed.
    fn run(w: &mut OoWater, seconds: f32) {
        for _ in 0..(seconds / 0.01) as usize {
            w.flow(0.01);
        }
    }

    #[test]
    fn flowing_keeps_every_litre() {
        let mut w = over(|x, y| 0.4 * (x * 0.9).sin() * (y * 0.7).cos() + 0.02 * x);
        for i in 0..w.h.len() {
            w.h[i] = 0.05 + 0.1 * hash(i as i64, 3);
        }
        let before = w.volume();
        run(&mut w, 60.0);
        sound(&w);
        assert!((w.volume() / before - 1.0).abs() < 1e-3, "{} m3 became {}", before, w.volume());
    }

    #[test]
    fn a_wall_of_water_comes_to_rest_level() {
        let mut w = over(|_, _| 12.0);
        for i in 0..w.h.len() {
            if i % w.n < w.n / 2 {
                w.h[i] = 1.0;
            }
        }
        let before = w.volume();
        for _ in 0..200 * 100 {
            w.flow(0.01);
            assert!(w.h.iter().all(|h| *h < 2.0));
        }
        sound(&w);
        assert!((w.volume() / before - 1.0).abs() < 1e-3);
        let (lo, hi) = w.h.iter().fold((9.0f32, 0.0f32), |(a, b), h| (a.min(*h), b.max(*h)));
        assert!(hi - lo < 0.03, "{lo} .. {hi}");
    }

    #[test]
    fn a_current_runs_as_mannings_formula_says() {
        for (slope, q) in [(0.02f32, 0.03f32), (0.02, 0.005), (0.05, 0.03)] {
            let mut w = over(|x, _| -slope * x);
            w.kind.fill(ROAD | COVER);
            for _ in 0..30 * 90 {
                for y in 0..w.n {
                    w.h[y * w.n] += q * STEP / w.cell;
                }
                w.step(STEP, 0.0);
            }
            sound(&w);
            let (is, by_him) = (w.h[32 * 64 + 32], (0.016 * q / slope.sqrt()).powf(0.6));
            assert!((is / by_him - 1.0).abs() < 0.15, "{slope} {q}: {is} m deep, not {by_him}");
            // (what is told of its flow: down the slope, as fast as that depth runs, and as much of it as came in less what the
            //  street and its drains took on the way, a fifth of the first one's)
            let mut v = vec![0.0; (w.n / FLOW).pow(2) * 2];
            assert_eq!(w.flows(&mut v) * 2, v.len());
            let k = (8 * (w.n / FLOW) + 8) * 2;
            let (r, row) = (w.rates, &w.h[33 * w.n..34 * w.n]);
            let taken: f32 = row[..34].iter().map(|h| (r.road + r.after * h + r.drain * (h - r.drain_from).max(0.0)) * w.cell).sum();
            let deep = row[32..36].iter().sum::<f32>() / 4.0;
            let (through, by_him) = (v[k] * deep, deep.powf(2.0 / 3.0) * slope.sqrt() / 0.016);
            assert!((through / (q - taken) - 1.0).abs() < 0.02, "{slope} {q}: {through} m2/s go by, {taken} were taken");
            assert!((v[k] / by_him - 1.0).abs() < 0.15 && v[k + 1].abs() < 0.01, "{slope} {q}: {} m/s down and {} across, not {by_him}", v[k], v[k + 1]);
        }
    }

    #[test]
    fn rain_ends_up_at_the_lowest_place() {
        // a bowl round (12.8, 12.8)
        let mut w = over(|x, y| 0.03 * (x - 12.8).hypot(y - 12.8));
        w.kind.fill(ROAD);
        for _ in 0..30 * 120 {
            w.step(STEP, 1.0);
        }
        sound(&w);
        let at = |x: usize, y: usize| w.h[y * w.n + x];
        assert!(at(32, 32) > 0.02, "{}", at(32, 32));
        assert!(at(32, 32) > 8.0 * at(4, 32) && at(32, 32) > 8.0 * at(32, 60));
        assert_eq!(w.h.iter().fold(0.0f32, |a, h| a.max(*h)), w.h[31 * 64 + 31].max(at(31, 32)).max(at(32, 31)).max(at(32, 32)));
    }

    #[test]
    fn a_kerb_holds_the_water_on_the_street() {
        // a street with its crown in the middle falling 2.5 % to kerbs 12 cm high
        let street = |x: f32, _: f32| if (8.0..16.0).contains(&x) { -0.025 * (x - 12.0).abs() } else { 0.02 };
        let mut w = over(street);
        w.set_flood(true);
        w.kind.fill(ROAD | COVER);
        for y in 0..64 {
            for x in 20..40 {
                w.kind[y * 64 + x] = ROAD; // (it rains on the street only)
            }
        }
        for _ in 0..30 * 60 {
            w.step(STEP, 1.0);
        }
        sound(&w);
        let row = |x: usize| w.h[32 * 64 + x];
        assert!(row(20) > 0.02 && row(39) > 0.02, "{} {}", row(20), row(39));
        assert!(row(20) > 2.0 * row(29), "the gutter {} the crown {}", row(20), row(29));
        assert!(row(12) < 1e-4 && row(48) < 1e-4);
    }

    #[test]
    fn an_hour_of_the_worst_rain_stays_calm() {
        let mut w = over(|x, y| 0.6 * (x * 0.35).sin() + 0.4 * (y * 0.5).cos() - 0.03 * y);
        w.set_flood(true);
        for k in 0..30 * 60 * 20 {
            w.step(STEP, 1.0);
            if k % 3000 == 0 {
                sound(&w);
            }
        }
        sound(&w);
        assert!(w.deepest < 2.0, "{}", w.deepest);
        // and it dries again
        for _ in 0..30 * 60 * 25 {
            w.step(STEP, 0.0);
        }
        assert!(w.deepest < 0.005, "{}", w.deepest);
    }

    #[test]
    fn moving_the_square_moves_no_water() {
        let bowl = |x: f32, y: f32| 0.05 * (x - 15.0).hypot(y - 13.0);
        let mut w = over(bowl);
        for _ in 0..30 * 60 {
            w.step(STEP, 1.0);
        }
        let at = |w: &OoWater, x: i64, y: i64| w.h[((y - w.cy) * 64 + x - w.cx) as usize];
        let before: Vec<f32> = (20..60).flat_map(|y| (20..60).map(move |x| (x, y))).map(|(x, y)| at(&w, x, y)).collect();
        w.place(16, 16);
        assert!(w.missing(&mut [0; 4096]) == 64 * 64 - 48 * 48);
        let after: Vec<f32> = (20..60).flat_map(|y| (20..60).map(move |x| (x, y))).map(|(x, y)| at(&w, x, y)).collect();
        assert_eq!(before, after);
        lay(&mut w, 0, bowl);
        sound(&w);
        w.place(100_000, 0); // (far away: another place altogether)
        assert!(w.volume() == 0.0 && w.missing(&mut [0; 4096]) == 4096);
    }

    #[test]
    fn a_street_come_to_has_its_puddles_already() {
        let hole = |x: f32, y: f32| if (x - 30.0).hypot(y - 12.0) < 1.5 { -0.1 } else { 0.0 };
        let mut w = over(hole);
        w.kind.fill(ROAD);
        for _ in 0..30 * 90 {
            w.step(STEP, 1.0);
        }
        w.place(32, 0);
        lay(&mut w, ROAD, hole);
        let in_hole = ((12.0 / 0.4) as usize) * 64 + (30.0 / 0.4) as usize - 32;
        assert!(w.h[in_hole] > 0.02, "{}", w.h[in_hole]);
        // (no more than the rain there has been would bring)
        assert!(w.h[in_hole] <= 5.0 * PUDDLES.column + 1e-6);
    }

    #[test]
    fn a_street_come_back_to_has_the_water_it_had() {
        let hole = |x: f32, y: f32| if (x - 10.0).hypot(y - 12.0) < 1.5 { -0.1 } else { 0.0 };
        let mut w = over(hole);
        w.kind.fill(ROAD);
        for _ in 0..30 * 40 {
            w.step(STEP, 1.0);
        }
        let before = w.h.clone();
        let i = ((12.0 / 0.4) as usize) * 64 + (10.0 / 0.4) as usize;
        assert!(before[i] > 0.005, "{}", before[i]);
        // round the corner and back; then far away and back, and once it has dried
        for (x, y) in [(48, 7), (100_000, -300)] {
            w.place(x, y);
            lay(&mut w, ROAD, hole);
            w.place(0, 0);
            lay(&mut w, ROAD, hole);
            assert!(w.h.iter().zip(&before).all(|(a, b)| (a - b).abs() < 1e-6), "from {x}, {y}");
        }
        w.place(100_000, 0);
        lay(&mut w, ROAD, hole);
        for _ in 0..30 * 120 {
            w.step(STEP, 0.0);
        }
        w.place(0, 0);
        lay(&mut w, ROAD, hole);
        assert!(w.h[i] < before[i] * 0.8, "{} of {}", w.h[i], before[i]);
        // other ground by now: as if nobody had been there
        w.place(100_000, 0);
        w.place(0, 0);
        lay(&mut w, ROAD, |_, _| 3.0);
        assert!(w.recall(i, 0.0).is_none());
        sound(&w);
        for k in 0..400 {
            w.place(k * 1000, 0);
            lay(&mut w, ROAD, hole);
        }
        assert!(w.left.len() <= REMEMBERED);
    }

    #[test]
    fn under_a_roof_it_stays_dry() {
        let mut w = over(|_, _| 0.0);
        w.kind.fill(ROAD | COVER);
        for _ in 0..30 * 30 {
            w.step(STEP, 1.0);
        }
        assert!(w.volume() == 0.0);
    }

    #[test]
    fn a_wheel_parts_the_water_and_loses_none() {
        let mut w = over(|_, _| 50.0);
        w.h.fill(0.05);
        let before = w.volume();
        let wheel = |k: f32| OoWaterWheel { x0: 4.0 + k, y0: 12.6, x1: 4.4 + k, y1: 12.6, half: 0.14, bottom: 50.0, speed: 12.0 };
        for k in 0..30 {
            w.wheels(&[wheel(k as f32 * 0.4)]);
        }
        assert!((w.volume() / before - 1.0).abs() < 1e-4);
        let col = |y: usize| w.h[y * 64 + 24];
        let track = (0..64).map(col).fold(9.0f32, f32::min);
        let beside = (0..64).map(col).fold(0.0f32, f32::max);
        assert!(track < 0.02 && beside > 0.06, "{track} {beside}");
        assert!(w.foam.iter().any(|f| *f > 0.3));
        // it runs together again behind it
        run(&mut w, 40.0);
        sound(&w);
        let (lo, hi) = w.h.iter().fold((9.0f32, 0.0f32), |(a, b), h| (a.min(*h), b.max(*h)));
        assert!(hi - lo < 0.01, "{lo} .. {hi}");
        // one that stands, one over a bridge and one gone mad do nothing
        let h = w.h.clone();
        w.wheels(&[OoWaterWheel { speed: 0.0, ..wheel(1.0) }, OoWaterWheel { bottom: 55.0, ..wheel(1.0) }, OoWaterWheel { x1: f32::NAN, ..wheel(1.0) }]);
        assert_eq!(h, w.h);
    }

    #[test]
    fn the_picture_says_where_it_is_and_which_blocks_have_water() {
        let mut w = over(|_, _| 3.0);
        w.place(16, -32);
        lay(&mut w, 0, |_, _| 3.0);
        w.h[20 * 64 + 20] = 0.2;
        let (mut t, mut b) = (vec![0.0; 64 * 65 * 4], [0u16; 16]);
        assert_eq!(w.picture(&mut t, &mut b), 1);
        assert_eq!(b[0], 1 | 1 << 8);
        assert_eq!(&t[64 * 64 * 4..64 * 64 * 4 + 4], &[6.4, -12.8, 0.4, 1.0]);
        let px = &t[(20 * 64 + 20) * 4..][..4];
        assert!((px[0] - 3.2).abs() < 1e-5 && px[1] == 0.2);
        assert_eq!(w.picture(&mut [0.0; 8], &mut b), 0);
    }
}
