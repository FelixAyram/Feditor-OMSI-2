//! What else lives and lies in the streets round the view (`oo_wild_*`): nothing of it is in the map, nothing bumps into the
//! bus. The editor says where the view is, who and what moves about and what there is to sit on; it gets back which mesh
//! stands where, and draws equal ones as copies. Everything here has a cap, and with its option off it is not looked at.

mod birds;
mod dogs;
mod leaves;
mod litter;
mod rats;
mod shape;

use glam::{Mat4, Vec2, Vec3};
use shape::Shape;
use std::ffi::c_void;

/// `OoWildView::what`
pub const BIRDS: i32 = 1;
pub const DOGS: i32 = 2;
pub const RATS: i32 = 4;
pub const LITTER: i32 = 8;
pub const LEAVES: i32 = 16;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug)]
pub struct OoWildView {
    pub x: f32,
    pub y: f32,
    pub z: f32,
    pub dt: f32,
    pub hour: f32,
    /// 0..1, and m/s
    pub rain: f32,
    pub wind_x: f32,
    pub wind_y: f32,
    pub month: i32,
    /// what there is to be: the sum of 1 birds, 2 dogs, 4 rats, 8 litter, 16 leaves
    pub what: i32,
    /// so many at a time: birds, leaves in the air, pieces of litter that lie about
    pub most_birds: i32,
    pub most_leaves: i32,
    pub most_litter: i32,
    /// how much lies on the ground, 1 as usual
    pub leaves: f32,
    pub litter: f32,
}

/// Somebody on foot or a vehicle near the view.
#[repr(C)]
#[derive(Clone, Copy, Default, Debug)]
pub struct OoWildMover {
    pub id: u64,
    pub x: f32,
    pub y: f32,
    pub z: f32,
    /// degrees clockwise from north
    pub heading: f32,
    /// half across and half along; m/s
    pub wide: f32,
    pub long: f32,
    pub speed: f32,
    /// 0 somebody, 1 a vehicle, 2 somebody with a dog on a lead (where they are in this very picture)
    pub kind: i32,
}

/// A place of the map.
#[repr(C)]
#[derive(Clone, Copy, Default, Debug)]
pub struct OoWildPlace {
    pub id: i64,
    /// see `place`
    pub kind: i32,
    pub x: f32,
    pub y: f32,
    pub z: f32,
    /// degrees; of a tree: how wide its crown is (m)
    pub heading: f32,
    /// of a tree: how high it is (m)
    pub size: f32,
}

pub mod place {
    pub const PAVEMENT: i32 = 0;
    /// a square, a park, round a fountain or benches
    pub const SQUARE: i32 = 1;
    pub const WATER: i32 = 2;
    /// something high to sit on: roofs, the stops' shelters, cables, signs
    pub const ROOF: i32 = 3;
    /// the roof of a car that is parked
    pub const CAR: i32 = 4;
    /// a bin or a container
    pub const BIN: i32 = 5;
    /// a tree that sheds its leaves
    pub const TREE: i32 = 6;
    /// a bus stop
    pub const STOP: i32 = 7;
    /// the edge of a pavement, where things gather
    pub const KERB: i32 = 8;
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct OoWildThing {
    pub mesh: i32,
    /// row-vector, row-major
    pub m: [f32; 16],
}

#[repr(C)]
#[derive(Clone, Copy, Default, Debug)]
pub struct OoWildPart {
    pub first: u32,
    pub count: u32,
    pub rgba: [f32; 4],
    /// 1: the picture is seen through in places
    pub holes: i32,
}

/// The ground at x, y near height z; not 1: nobody knows yet.
pub type OoWildGroundFn = extern "C" fn(user: *mut c_void, x: f32, y: f32, z: f32, out_z: *mut f32) -> i32;

pub(crate) struct Dice(u64);
impl Dice {
    pub fn new(seed: u64) -> Self {
        Dice(seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1)
    }
    pub fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0.wrapping_mul(0x2545_F491_4F6C_DD1D)
    }
    /// 0..1
    pub fn f(&mut self) -> f32 {
        (self.next() >> 40) as f32 / (1u64 << 24) as f32
    }
    pub fn range(&mut self, a: f32, b: f32) -> f32 {
        a + (b - a) * self.f()
    }
    pub fn below(&mut self, n: usize) -> usize {
        if n == 0 { 0 } else { (self.next() >> 20) as usize % n }
    }
    /// A point of a disc.
    pub fn disc(&mut self, r: f32) -> Vec2 {
        let a = self.f() * std::f32::consts::TAU;
        Vec2::new(a.sin(), a.cos()) * r * self.f().sqrt()
    }
}

/// What the animals see of the world in a step.
pub(crate) struct Around<'a> {
    pub view: OoWildView,
    pub eye: Vec3,
    pub movers: &'a [OoWildMover],
    pub places: &'a [OoWildPlace],
    pub ground: &'a dyn Fn(Vec2, f32) -> Option<f32>,
}

impl Around<'_> {
    pub fn place(&self, id: i64) -> Option<&OoWildPlace> {
        self.places.iter().find(|p| p.id == id)
    }

    /// The nearest thing that would frighten: how far its outline is, less the room its speed asks for.
    pub fn threat(&self, p: Vec3) -> (f32, Vec2) {
        let mut best = (f32::MAX, Vec2::ZERO);
        for m in self.movers {
            let d = p.truncate() - Vec2::new(m.x, m.y);
            if d.x.abs() > 25.0 || d.y.abs() > 25.0 || (p.z - m.z).abs() > 6.0 {
                continue;
            }
            let off = if m.kind != 1 {
                // (who stands still is let be)
                d.length() - 0.25 - if m.speed > 0.3 { 0.5 } else { 0.0 }
            } else {
                let (s, c) = m.heading.to_radians().sin_cos();
                let (along, across) = (d.x * s + d.y * c, d.x * c - d.y * s);
                let ahead = if along > 0.0 { m.speed * 0.9 } else { 0.0 };
                Vec2::new((across.abs() - m.wide).max(0.0), (along.abs() - m.long - ahead).max(0.0)).length() - if m.speed > 0.5 { 0.8 } else { -0.9 }
            };
            if off < best.0 {
                best = (off, d.normalize_or_zero());
            }
        }
        best
    }
}

pub(crate) fn at(p: Vec3, heading: f32, pitch: f32, roll: f32) -> Mat4 {
    Mat4::from_translation(p) * Mat4::from_rotation_z(-heading) * Mat4::from_rotation_x(pitch) * Mat4::from_rotation_y(roll)
}

#[derive(Default)]
pub struct OoWild {
    places: Vec<OoWildPlace>,
    birds: birds::Birds,
    dogs: dogs::Dogs,
    rats: rats::Rats,
    litter: litter::Litter,
    leaves: leaves::Leaves,
    movers: Vec<OoWildMover>,
    out: Vec<OoWildThing>,
}

impl OoWild {
    fn frame(&mut self, view: OoWildView, movers: &[OoWildMover], ground: &dyn Fn(Vec2, f32) -> Option<f32>) -> &[OoWildThing] {
        self.out.clear();
        let eye = Vec3::new(view.x, view.y, view.z);
        // the dogs first: the others keep away from them too
        self.movers.clear();
        self.movers.extend_from_slice(movers);
        if view.what & DOGS != 0 {
            let a = Around { view, eye, movers, places: &self.places, ground };
            self.dogs.step(&a);
            self.dogs.show(&a, &mut self.out);
            self.dogs.tell(&mut self.movers);
        } else {
            self.dogs.clear();
        }
        let a = Around { view, eye, movers: &self.movers, places: &self.places, ground };
        if view.what & RATS != 0 {
            self.rats.step(&a);
            self.rats.show(&a, &mut self.out);
        } else {
            self.rats.clear();
        }
        if view.what & BIRDS != 0 {
            self.birds.step(&a);
            self.birds.show(&a, &mut self.out);
        } else {
            self.birds.clear();
        }
        if view.what & LITTER != 0 {
            self.litter.step(&a);
            self.litter.show(&a, &mut self.out);
        } else {
            self.litter.clear();
        }
        if view.what & LEAVES != 0 {
            self.leaves.step(&a);
            self.leaves.show(&a, &mut self.out);
        } else {
            self.leaves.clear();
        }
        &self.out
    }
}

/// The mesh of a number `OoWildThing::mesh`.
fn mesh(k: i32) -> Option<Shape> {
    match k {
        0..1000 => birds::mesh(k),
        1000..1900 => dogs::mesh(k - 1000),
        1900..2000 => dogs::lead(k - 1900),
        2000..2100 => rats::mesh(k - 2000),
        3000..3100 => litter::mesh(k - 3000),
        3100..3200 => leaves::one(k - 3100),
        3200..3300 => leaves::patch(k - 3200),
        _ => None,
    }
}

// ---------------------------------------------------------------- C ABI

fn with<T>(w: *mut OoWild, none: T, f: impl FnOnce(&mut OoWild) -> T) -> T {
    if w.is_null() {
        return none;
    }
    crate::guard(none, || f(unsafe { &mut *w }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_create() -> *mut OoWild {
    crate::guard(std::ptr::null_mut(), || Box::into_raw(Box::default()))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_destroy(w: *mut OoWild) {
    if !w.is_null() {
        crate::guard((), || drop(unsafe { Box::from_raw(w) }));
    }
}

/// The places near the view, all of them each time.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_places(w: *mut OoWild, p: *const OoWildPlace, n: usize) {
    with(w, (), |w| {
        w.places.clear();
        if !p.is_null() {
            w.places.extend_from_slice(unsafe { std::slice::from_raw_parts(p, n) });
        }
    })
}

/// Whose arm is out just now, to drop something or put it into a bin (for oo_people_set_arms): how many, as many as fit.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_arms(w: *mut OoWild, out: *mut u64, cap: usize) -> usize {
    with(w, 0, |w| {
        let n = if out.is_null() { 0 } else { w.litter.arms.len().min(cap) };
        for (k, id) in w.litter.arms.keys().take(n).enumerate() {
            unsafe { *out.add(k) = *id };
        }
        n
    })
}

/// A frame: returns how many things there are and writes as many as fit.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_frame(
    w: *mut OoWild,
    view: *const OoWildView,
    movers: *const OoWildMover,
    n: usize,
    ground: Option<OoWildGroundFn>,
    user: *mut c_void,
    out: *mut OoWildThing,
    cap: usize,
) -> usize {
    if view.is_null() || out.is_null() {
        return 0;
    }
    with(w, 0, |w| {
        let movers = if movers.is_null() { &[][..] } else { unsafe { std::slice::from_raw_parts(movers, n) } };
        let known = |p: Vec2, z: f32| {
            let mut h = 0.0;
            (ground?(user, p.x, p.y, z, &mut h) == 1).then_some(h)
        };
        let things = w.frame(unsafe { *view }, movers, &known);
        let k = things.len().min(cap);
        unsafe { std::ptr::copy_nonoverlapping(things.as_ptr(), out, k) };
        k
    })
}

/// The mesh `k`: 8 floats a vertex (position, normal, uv). `sizes` gets how many vertices, indices and parts there are; they
/// are written where all three fit. Returns 0 when there is no such mesh.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wild_mesh(k: i32, v: *mut f32, i: *mut u32, parts: *mut OoWildPart, caps: *const usize, sizes: *mut usize) -> i32 {
    crate::guard(0, || {
        let Some(s) = mesh(k) else { return 0 };
        let has = [s.v.len(), s.i.len(), s.parts.len()];
        if !sizes.is_null() {
            unsafe { std::ptr::copy_nonoverlapping(has.as_ptr(), sizes, 3) };
        }
        if v.is_null() || i.is_null() || parts.is_null() || caps.is_null() {
            return 1;
        }
        let caps = unsafe { std::slice::from_raw_parts(caps, 3) };
        if has.iter().zip(caps).all(|(h, c)| h <= c) {
            unsafe {
                std::ptr::copy_nonoverlapping(s.v.as_ptr().cast(), v, has[0] * 8);
                std::ptr::copy_nonoverlapping(s.i.as_ptr(), i, has[1]);
                for (n, p) in s.parts.iter().enumerate() {
                    *parts.add(n) = OoWildPart { first: p.first, count: p.count, rgba: [p.rgb[0], p.rgb[1], p.rgb[2], 1.0], holes: s.holes as i32 };
                }
            }
        }
        1
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    /// What a picture of all this costs in a busy street, by the clock, and how many things and meshes it asks for.
    #[test]
    #[ignore = "a measurement"]
    fn bench_wild() {
        extern "C" fn flat(_: *mut c_void, _: f32, _: f32, _: f32, z: *mut f32) -> i32 {
            unsafe { *z = 0.0 };
            1
        }
        let mut places = Vec::new();
        for k in 0..50 {
            for (n, x) in [-8.0f32, 8.0].into_iter().enumerate() {
                let id = (k * 64 + n * 16) as i64;
                let y = k as f32 * 4.0 - 100.0;
                places.push(OoWildPlace { id: id + 1, kind: place::PAVEMENT, x, y, ..Default::default() });
                places.push(OoWildPlace { id: id + 2, kind: place::KERB, x: x * 0.7, y, ..Default::default() });
                if k % 4 == 0 {
                    places.push(OoWildPlace { id: id + 3, kind: place::TREE, x: x * 1.1, y, heading: 6.0, size: 9.0, ..Default::default() });
                    places.push(OoWildPlace { id: id + 4, kind: place::ROOF, x: x * 2.0, y, z: 9.0, ..Default::default() });
                }
                if k % 8 == 0 {
                    places.push(OoWildPlace { id: id + 5, kind: place::BIN, x: x * 1.2, y, ..Default::default() });
                    places.push(OoWildPlace { id: id + 6, kind: place::SQUARE, x: x * 1.5, y, ..Default::default() });
                }
            }
        }
        for (name, what) in [("all", 31), ("birds", 1), ("dogs", 2), ("rats", 4), ("litter", 8), ("leaves", 16)] {
            let w = oo_wild_create();
            oo_wild_places(w, places.as_ptr(), places.len());
            let v = OoWildView { z: 1.7, dt: 1.0 / 60.0, hour: if what == RATS { 23.0 } else { 12.0 }, wind_x: 3.0, month: 10, what, most_birds: 60, most_leaves: 60, most_litter: 240, leaves: 1.0, litter: 1.0, ..Default::default() };
            let mut out = vec![OoWildThing { mesh: 0, m: [0.0; 16] }; 1024];
            let (mut took, mut things, mut meshes, mut tris) = (Vec::new(), 0, 0, 0);
            let mut size = std::collections::HashMap::new();
            for step in 0..6000 {
                let time = step as f32 / 60.0;
                // (forty people and twelve cars)
                let movers: Vec<OoWildMover> = (0..52)
                    .map(|k| {
                        let (car, s) = (k >= 40, if k % 2 == 0 { 1.0f32 } else { -1.0 });
                        let speed = if car { 9.0 } else { 1.2 };
                        let y = (k as f32 * 13.7 + time * speed).rem_euclid(200.0) - 100.0;
                        OoWildMover { id: k as u64 + 1, x: if car { 3.0 * s } else { 8.5 * s }, y: y * s, z: 0.0, heading: if s > 0.0 { 0.0 } else { 180.0 }, wide: if car { 0.95 } else { 0.3 }, long: if car { 2.3 } else { 0.3 }, speed, kind: if car { 1 } else if k < 8 { 2 } else { 0 } }
                    })
                    .collect();
                let t = std::time::Instant::now();
                let n = oo_wild_frame(w, &v, movers.as_ptr(), movers.len(), Some(flat), std::ptr::null_mut(), out.as_mut_ptr(), out.len());
                if step > 600 {
                    took.push(t.elapsed().as_secs_f64() * 1e6);
                    things += n;
                    let kinds: std::collections::HashSet<i32> = out[..n].iter().map(|o| o.mesh).collect();
                    meshes += kinds.len();
                    tris += out[..n].iter().map(|o| *size.entry(o.mesh).or_insert_with(|| mesh(o.mesh).map_or(0, |s| s.i.len() / 3))).sum::<usize>();
                }
            }
            oo_wild_destroy(w);
            let n = took.len();
            let mean = took.iter().sum::<f64>() / n as f64;
            took.sort_by(f64::total_cmp);
            println!("BENCH wild {name}: mean={mean:.1}us p99={:.1} things={} meshes={} triangles={}", took[n * 99 / 100], things / n, meshes / n, tris / n);
        }
        let all: Vec<Shape> = (0..3300).filter_map(mesh).collect();
        println!("BENCH wild memory: {} meshes, {} vertices, {} indices, {} KB", all.len(), all.iter().map(|s| s.v.len()).sum::<usize>(), all.iter().map(|s| s.i.len()).sum::<usize>(), all.iter().map(|s| s.v.len() * 32 + s.i.len() * 4).sum::<usize>() / 1024);
    }

    #[test]
    fn every_colour_has_its_tile() {
        for k in 0..3300 {
            let Some(s) = mesh(k) else { continue };
            for p in &s.parts {
                let hex = p.rgb.iter().fold(0u32, |h, c| h << 8 | (c * 255.0).round() as u32);
                assert!(s.holes || shape::TILES.iter().any(|t| t.0 == hex), "{k}: {hex:06X}");
            }
            assert!(s.v.iter().all(|v| (0.0..=1.0).contains(&v[6]) && (0.0..=1.0).contains(&v[7])));
        }
    }
}
