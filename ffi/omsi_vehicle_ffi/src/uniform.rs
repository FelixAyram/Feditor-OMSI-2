//! A figure of OMSI's in a policeman's clothes: the same mesh, its triangles sorted by the limb they belong to and given
//! plain colours, and a cap on the head. No file of the game is changed or needed beyond the figure's own.

use glam::{Vec2, Vec3};
use omsi_sim::human::HumanMesh;

use super::{Bones, Look};

const VEST: &str = "#c3d42e";
const BAND: &str = "#cfd4d8";
const CLOTH: &str = "#1a2340";
const CAP: &str = "#141b33";

const HEAD: usize = 10;

/// The limb a vertex follows most.
fn limb(m: &HumanMesh, v: u32) -> usize {
    let Some(i) = m.skin.get(v as usize) else { return 9 };
    (0..i.n.max(1) as usize).max_by(|a, b| i.weight[*a].total_cmp(&i.weight[*b])).map_or(9, |k| i.slot[k] as usize)
}

/// What a triangle becomes: None stays as it is (the head, the hands, the shoes, hair).
fn cloth(limbs: [usize; 3], z: f32, neck: f32, waist: f32) -> Option<&'static str> {
    let is = |f: fn(usize) -> bool| limbs.iter().filter(|l| f(**l)).count() >= 2;
    if is(|l| l == HEAD || l >= 11) {
        None
    } else if is(|l| l < 4) {
        Some(CLOTH)
    } else if is(|l| (4..8).contains(&l)) {
        Some(CLOTH)
    } else if z > neck - 0.01 {
        None
    } else if z < waist - 0.06 {
        Some(CLOTH)
    } else if (0.10..0.16).contains(&(z - waist)) {
        Some(BAND)
    } else {
        Some(VEST)
    }
}

/// `look` in uniform. None: too little of it is clothes.
pub fn of(look: &Look) -> Option<Look> {
    let rig = &look.ty.rig;
    let mut out = Look { ty: look.ty.clone(), ranges: Vec::new(), indices: Vec::new(), vertices: look.vertices, cap: Vec::new() };
    let mut sorted: Vec<(&'static str, Vec<u32>)> = [VEST, BAND, CLOTH].map(|c| (c, Vec::new())).into();
    // (which mesh a vertex of the look is of)
    let mut starts = Vec::new();
    let mut n = 0u32;
    for m in &look.ty.meshes {
        starts.push(n);
        n += m.data.positions.len() as u32;
    }
    for (first, count, file, alpha) in &look.ranges {
        let at = out.indices.len() as u32;
        for t in look.indices[*first as usize..(first + count) as usize].chunks_exact(3) {
            let k = starts.partition_point(|s| *s <= t[0]) - 1;
            let m = &look.ty.meshes[k];
            let own = [t[0], t[1], t[2]].map(|i| i - starts[k]);
            let z = own.iter().map(|i| m.data.positions[*i as usize].z).sum::<f32>() / 3.0;
            match cloth(own.map(|i| limb(m, i)), z, rig.neck.z, rig.waist.z).filter(|_| *alpha == 0) {
                Some(c) => sorted.iter_mut().find(|s| s.0 == c)?.1.extend_from_slice(t),
                None => out.indices.extend_from_slice(t),
            }
        }
        let n = out.indices.len() as u32 - at;
        if n > 0 {
            out.ranges.push((at, n, file.clone(), *alpha));
        }
    }
    if sorted[0].1.len() < 60 || sorted[2].1.len() < 60 {
        return None;
    }
    let base = out.vertices as u32;
    let (cap, tris) = cap(&look.ty.meshes, rig.head_top, rig.head_pivot.truncate());
    out.vertices += cap.len();
    out.cap = cap;
    sorted.push((CAP, tris.into_iter().map(|i| i + base).collect()));
    for (colour, tris) in sorted.into_iter().filter(|s| !s.1.is_empty()) {
        out.ranges.push((out.indices.len() as u32, tris.len() as u32, colour.into(), 0));
        out.indices.extend(tris);
    }
    Some(out)
}

/// A flat cap with a peak that fits the head, seen from both sides.
fn cap(meshes: &[HumanMesh], top: f32, middle: Vec2) -> (Vec<(Vec3, Vec3)>, Vec<u32>) {
    const N: usize = 20;
    let (mut lo, mut hi) = (Vec2::splat(f32::MAX), Vec2::splat(f32::MIN));
    for m in meshes {
        for (i, p) in m.data.positions.iter().enumerate().filter(|(_, p)| (0.03..0.10).contains(&(top - p.z))) {
            if limb(m, i as u32) == HEAD {
                (lo, hi) = (lo.min(p.truncate()), hi.max(p.truncate()));
            }
        }
    }
    let (mid, half) = if lo.x < hi.x { ((lo + hi) * 0.5, (hi - lo) * 0.5) } else { (middle, Vec2::new(0.08, 0.1)) };
    let half = Vec2::new(half.x.clamp(0.07, 0.125), half.y.clamp(0.085, 0.15)) + 0.010;
    let mut v = Vec::new();
    let mut tris: Vec<u32> = Vec::new();
    let mut quad = |a: u32, b: u32, c: u32, d: u32| tris.extend([a, b, c, a, c, d, c, b, a, d, c, a]);
    // (rings from the brow up: height from the top of the head, how much wider)
    let rings = [(-0.085, 1.0), (-0.045, 1.02), (0.005, 1.26), (0.022, 1.2), (0.032, 0.02)];
    for (k, (z, wide)) in rings.iter().enumerate() {
        for i in 0..N {
            let (s, c) = (i as f32 * std::f32::consts::TAU / N as f32).sin_cos();
            let up = [0.0, -0.3, 0.2, 2.0, 9.0][k];
            v.push((Vec3::new(mid.x + s * half.x * wide, mid.y + c * half.y * wide, top + z), Vec3::new(s, c, up).normalize()));
        }
    }
    let at = |ring: usize, i: usize| (ring * N + i % N) as u32;
    for ring in 0..rings.len() - 1 {
        for i in 0..N {
            quad(at(ring, i), at(ring, i + 1), at(ring + 1, i + 1), at(ring + 1, i));
        }
    }
    // (the peak: ahead is +y)
    let first = v.len() as u32;
    const P: usize = 8;
    for i in 0..=P {
        let a = (i as f32 / P as f32 - 0.5) * 2.1;
        let (s, c) = a.sin_cos();
        let out = 0.07 * (a * 1.45).cos().max(0.0);
        v.push((Vec3::new(mid.x + s * half.x, mid.y + c * half.y, top - 0.078), Vec3::Z));
        v.push((Vec3::new(mid.x + s * (half.x + out), mid.y + c * (half.y + out), top - 0.098), Vec3::Z));
    }
    for i in 0..P as u32 {
        let k = first + i * 2;
        quad(k, k + 1, k + 3, k + 2);
    }
    (v, tris)
}

/// The cap's vertices after those of the figure, 6 floats each, as the head is held.
pub fn cap_on(look: &Look, bones: &Bones, out: &mut Vec<f32>) {
    let head = &bones[HEAD];
    for (p, n) in &look.cap {
        let (p, n) = (head.transform_point3(*p), head.transform_vector3(*n));
        out.extend_from_slice(&[p.x, p.y, p.z, n.x, n.y, n.z]);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_clothes_go_by_the_limb() {
        assert_eq!(cloth([10, 10, 9], 1.6, 1.5, 1.0), None);
        assert_eq!(cloth([11, 11, 6], 0.9, 1.5, 1.0), None);
        assert_eq!(cloth([0, 2, 2], 0.6, 1.5, 1.0), Some(CLOTH));
        assert_eq!(cloth([4, 6, 6], 1.3, 1.5, 1.0), Some(CLOTH));
        assert_eq!(cloth([9, 9, 4], 1.35, 1.5, 1.0), Some(VEST));
        assert_eq!(cloth([9, 9, 9], 1.13, 1.5, 1.0), Some(BAND));
        assert_eq!(cloth([9, 9, 9], 1.52, 1.5, 1.0), None);
    }

    #[test]
    fn the_cap_is_whole_and_sits_on_top() {
        let (v, t) = cap(&[], 1.75, Vec2::ZERO);
        assert!(t.len() % 3 == 0 && t.iter().all(|i| (*i as usize) < v.len()));
        assert!(v.iter().all(|(p, n)| p.is_finite() && (n.length() - 1.0).abs() < 1e-4 && (1.6..1.8).contains(&p.z)));
        // (the peak looks ahead)
        assert!(v.iter().map(|q| q.0.y).fold(f32::MIN, f32::max) > -v.iter().map(|q| q.0.y).fold(f32::MAX, f32::min) + 0.02);
    }
}
