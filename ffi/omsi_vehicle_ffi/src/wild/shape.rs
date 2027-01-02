//! The meshes of what lives and lies in the streets, made here: few triangles, plain colours, no file and no texture.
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
}

impl Shape {
    /// What comes from here on has this colour.
    pub fn colour(&mut self, hex: u32) -> &mut Self {
        let c = |s: u32| ((hex >> s) & 255) as f32 / 255.0;
        self.parts.push(Part { first: self.i.len() as u32, count: 0, rgb: [c(16), c(8), c(0)] });
        self
    }

    fn put(&mut self, p: Vec3, n: Vec3) -> u32 {
        self.v.push([p.x, p.y, p.z, n.x, n.y, n.z, 0.0, 0.0]);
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
        let b: Vec<u32> = p.iter().map(|q| self.put(*q, n)).collect();
        for k in 1..b.len() - 1 {
            self.tri(b[0], b[k], b[k + 1]);
        }
        self
    }

    /// A smooth skin over rings: each a centre and its half width and half height across the way to the next one.
    pub fn skin(&mut self, rings: &[(Vec3, Vec2)], sides: usize) -> &mut Self {
        let first = self.v.len() as u32;
        for (k, &(c, r)) in rings.iter().enumerate() {
            let way = (rings[(k + 1).min(rings.len() - 1)].0 - rings[k.saturating_sub(1)].0).normalize_or(Vec3::Y);
            let side = way.cross(if way.z.abs() > 0.95 { Vec3::Y } else { Vec3::Z }).normalize();
            let up = side.cross(way);
            for s in 0..sides {
                let (sn, cs) = (s as f32 / sides as f32 * std::f32::consts::TAU).sin_cos();
                let n = (side * cs / r.x.max(1e-3) + up * sn / r.y.max(1e-3)).normalize();
                self.put(c + side * cs * r.x + up * sn * r.y, n);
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
                let c = self.put(rings[k].0, Vec3::Y * way);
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

    /// Turned about the x axis through `about` (radians, nose up), from vertex `from` on.
    pub fn pitch(&mut self, from: usize, about: Vec3, a: f32) -> &mut Self {
        let q = glam::Quat::from_rotation_x(a);
        for v in &mut self.v[from..] {
            let p = q * (Vec3::new(v[0], v[1], v[2]) - about) + about;
            let n = q * Vec3::new(v[3], v[4], v[5]);
            v[..6].copy_from_slice(&[p.x, p.y, p.z, n.x, n.y, n.z]);
        }
        self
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
