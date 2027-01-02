//! The meshes of what lives and lies in the streets, made here: few triangles, and the
//! places in one picture for all of them (TILES).
//! Metres, z up, y ahead, the feet (or the underside) at z = 0. Every face is there from both sides.

use glam::{Vec2, Vec3};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Part {
    pub first: u32,
    pub count: u32,
    pub rgb: [f32; 3],
}

#[derive(Default, Clone)]
pub struct Shape {
    /// position, normal, uv
    pub v: Vec<[f32; 8]>,
    pub i: Vec<u32>,
    pub parts: Vec<Part>,
    /// the picture is seen through in places
    pub holes: bool,
    tile: usize,
    metres: f32,
}

/// What the picture of all of them (assets/wild/wild.png, made by tools/wild_atlas.py) has in its tiles, eight in a row: each
/// by the colour it stands for, and how many metres of fur, paper ... a tile shows (0: the thing fits it whole). After these
/// the sixteen leaves, from LEAF on.
pub const TILES: [(u32, f32); 47] = [
    // birds: body, wing, its tip, head, beak, legs
    (0x8A8E96, 0.0), (0x9EA2AA, 0.0), (0x3A3D44, 0.0), (0x4C5A58, 0.0), (0x2E2A28, 0.0), (0xA8483C, 0.0),
    (0xF0F0EC, 0.0), (0xA9B0B8, 0.0), (0x1E1F22, 0.0), (0xF4F4F0, 0.0), (0xE0A528, 0.0), (0xD9A24A, 0.0),
    (0x8C7A66, 0.0), (0x6A4F38, 0.0), (0x3C2D22, 0.0), (0x6B5443, 0.0), (0x3A332C, 0.0), (0x8A6A58, 0.0),
    // dogs: coats, backs, paws, the nose, the lead
    (0xC9A468, 0.45), (0xB98F52, 0.45), (0xA9783F, 0.45), (0x2B2622, 0.45), (0xEDEAE2, 0.35), (0xE6E1D6, 0.35),
    (0x6E3F22, 0.45), (0x5C331B, 0.45), (0x8A5A34, 0.45), (0x232222, 0.45), (0x1B1A1A, 0.45), (0x141212, 0.0), (0x8E2A24, 0.0),
    // a rat and its bare skin
    (0x4A423B, 0.2), (0x8C6A62, 0.0),
    // paper, a printed sheet, its print, a can, its lids, a cup, its sleeve, a bag, a bottle, its cap, a box
    (0xE9E6DC, 0.0), (0xDDDAD0, 0.0), (0x6E6B66, 0.0), (0xB3262B, 0.0), (0xC9CBCC, 0.0), (0xF0EEE8, 0.0), (0x7A4B2A, 0.0),
    (0xE4E8EA, 0.0), (0x9CC3C9, 0.0), (0x2D5FA8, 0.0), (0xC79A62, 0.0),
    (0, 0.0), (0, 0.0), (0, 0.0),
];
pub const LEAF: usize = 48;

impl Shape {
    /// What comes from here on is that tile of the picture (and has the colour itself where the picture is missing).
    pub fn leaf(&mut self, hex: u32, which: usize) -> &mut Self {
        self.colour(hex);
        (self.tile, self.metres, self.holes) = (LEAF + which % 16, 0.0, true);
        self
    }

    /// What comes from here on has this colour.
    pub fn colour(&mut self, hex: u32) -> &mut Self {
        if let Some(k) = TILES.iter().position(|t| t.0 == hex) {
            (self.tile, self.metres) = (k, TILES[k].1);
        }
        let c = |s: u32| ((hex >> s) & 255) as f32 / 255.0;
        self.parts.push(Part { first: self.i.len() as u32, count: 0, rgb: [c(16), c(8), c(0)] });
        self
    }

    /// u, v: 0..1 within the tile
    fn put(&mut self, p: Vec3, n: Vec3, u: f32, v: f32) -> u32 {
        const EDGE: f32 = 0.04; // (the tiles do not run into each other in the small pictures)
        let at = |k: usize, t: f32| (k as f32 + EDGE + (1.0 - 2.0 * EDGE) * t.clamp(0.0, 1.0)) / 8.0;
        self.v.push([p.x, p.y, p.z, n.x, n.y, n.z, at(self.tile % 8, u), at(self.tile / 8, v)]);
        self.v.len() as u32 - 1
    }

    fn tri(&mut self, a: u32, b: u32, c: u32) {
        self.i.extend([a, b, c, c, b, a]);
        if let Some(p) = self.parts.last_mut() {
            p.count = self.i.len() as u32 - p.first;
        }
    }

    /// A flat face through these points, in order round it.
    pub fn face(&mut self, p: &[Vec3]) -> &mut Self {
        let n = (p[1] - p[0]).cross(p[2] - p[0]).normalize_or(Vec3::Z);
        let n = if n.z < 0.0 { -n } else { n };
        let x = (p[1] - p[0]).normalize_or(Vec3::X);
        let y = n.cross(x);
        let (lo, hi) = p.iter().fold((Vec2::splat(1e9), Vec2::splat(-1e9)), |(lo, hi), q| {
            let q = Vec2::new(q.dot(x), q.dot(y));
            (lo.min(q), hi.max(q))
        });
        let span = if self.metres > 0.0 { Vec2::splat(self.metres) } else { (hi - lo).max(Vec2::splat(1e-4)) };
        let b: Vec<u32> = p.iter().map(|q| self.put(*q, n, (q.dot(x) - lo.x) / span.x, (q.dot(y) - lo.y) / span.y)).collect();
        for k in 1..b.len() - 1 {
            self.tri(b[0], b[k], b[k + 1]);
        }
        self
    }

    /// A smooth skin over rings: each a centre and its half width and half height across the way to the next one.
    pub fn skin(&mut self, rings: &[(Vec3, Vec2)], sides: usize) -> &mut Self {
        let first = self.v.len() as u32;
        // round it there and back again, so that it meets itself without a seam; along it from the one end to the other
        let wide = rings.iter().fold(0.0, |w: f32, r| w.max(r.1.x + r.1.y)) * 1.57;
        let long: f32 = rings.windows(2).map(|r| r[0].0.distance(r[1].0)).sum();
        let (du, dv) = if self.metres > 0.0 { ((wide / self.metres).min(1.0), 1.0 / long.max(self.metres)) } else { (1.0, 1.0 / long.max(1e-4)) };
        let mut so_far = 0.0;
        for (k, &(c, r)) in rings.iter().enumerate() {
            if k > 0 {
                so_far += c.distance(rings[k - 1].0);
            }
            let way = (rings[(k + 1).min(rings.len() - 1)].0 - rings[k.saturating_sub(1)].0).normalize_or(Vec3::Y);
            let side = way.cross(if way.z.abs() > 0.95 { Vec3::Y } else { Vec3::Z }).normalize();
            let up = side.cross(way);
            for s in 0..sides {
                let (sn, cs) = (s as f32 / sides as f32 * std::f32::consts::TAU).sin_cos();
                let n = (side * cs / r.x.max(1e-3) + up * sn / r.y.max(1e-3)).normalize();
                // (from the belly, 0, to the back, 1)
                let u = ((s as f32 / sides as f32 + 0.25).fract() * 2.0 - 1.0).abs();
                self.put(c + side * cs * r.x + up * sn * r.y, n, (1.0 - u) * du, so_far * dv);
            }
        }
        let n = sides as u32;
        for k in 0..rings.len() as u32 - 1 {
            for s in 0..n {
                let (a, b) = (first + k * n + s, first + k * n + (s + 1) % n);
                self.tri(a, b, b + n);
                self.tri(a, b + n, a + n);
            }
        }
        for (k, way) in [(0, -1.0), (rings.len() - 1, 1.0)] {
            if rings[k].1.max_element() > 0.004 {
                let c = self.put(rings[k].0, Vec3::Y * way, 0.5 * du, if k == 0 { 0.0 } else { so_far * dv });
                let b = first + k as u32 * n;
                for s in 0..n {
                    self.tri(c, b + s, b + (s + 1) % n);
                }
            }
        }
        self
    }

    /// A bar from a to b.
    pub fn bar(&mut self, a: Vec3, b: Vec3, ra: f32, rb: f32, sides: usize) -> &mut Self {
        self.skin(&[(a, Vec2::splat(ra)), (b, Vec2::splat(rb))], sides)
    }

    pub fn scale(&mut self, k: f32) -> &mut Self {
        for v in &mut self.v {
            v[0] *= k;
            v[1] *= k;
            v[2] *= k;
        }
        self
    }

    #[cfg(test)]
    pub fn size(&self) -> (Vec3, Vec3) {
        self.v.iter().fold((Vec3::splat(1e9), Vec3::splat(-1e9)), |(a, b), v| {
            let p = Vec3::new(v[0], v[1], v[2]);
            (a.min(p), b.max(p))
        })
    }
}
