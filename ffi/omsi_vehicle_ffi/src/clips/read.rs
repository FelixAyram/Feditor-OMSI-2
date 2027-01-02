//! A file of animations as its tool wrote it - glTF / GLB, FBX (Mixamo) or BVH (motion capture) - and which of its bones
//! is which limb, by the names the usual skeletons have.

use std::path::Path;

use glam::{Affine3A, EulerRot, Mat3A, Quat, Vec3};

pub type Trs = (Vec3, Quat, Vec3);

/// Moments a second a clip is kept with, and the longest that is kept (s).
pub const RATE: f32 = 30.0;
const LONGEST: f32 = 30.0;
/// A file above this is not for this (bytes).
const HEAVIEST: u64 = 200 << 20;

pub struct Skeleton {
    pub names: Vec<String>,
    /// (a parent need not come before its children)
    pub parent: Vec<Option<usize>>,
    pub rest: Vec<Trs>,
}

pub struct Motion {
    pub name: String,
    pub seconds: f32,
    /// per moment every bone's place under its parent
    pub moments: Vec<Vec<Trs>>,
}

pub struct File {
    pub skeleton: Skeleton,
    pub motions: Vec<Motion>,
}

impl Skeleton {
    /// Every bone in the file's own space.
    pub fn place(&self, local: &[Trs]) -> Vec<Affine3A> {
        let mut out: Vec<Option<Affine3A>> = vec![None; local.len()];
        for k in 0..local.len() {
            let mut line = vec![k];
            while let Some(p) = self.parent[*line.last().unwrap()].filter(|p| out[*p].is_none() && line.len() <= local.len()) {
                line.push(p);
            }
            for b in line.into_iter().rev() {
                let (t, r, s) = local[b];
                let own = Affine3A::from_scale_rotation_translation(s, r, t);
                out[b] = Some(self.parent[b].and_then(|p| out[p]).map_or(own, |p| p * own));
            }
        }
        out.into_iter().map(Option::unwrap).collect()
    }

    fn depth(&self, mut k: usize) -> usize {
        let mut n = 0;
        while let Some(p) = self.parent[k].filter(|_| n < self.parent.len()) {
            (k, n) = (p, n + 1);
        }
        n
    }
}

/// The joints that are looked for. Those with two sides: left, then right.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[repr(usize)]
pub enum J {
    Hips,
    Neck,
    Head,
    Shoulder,
    Elbow = 5,
    Wrist = 7,
    Index = 9,
    Pinky = 11,
    Hip = 13,
    Knee = 15,
    Ankle = 17,
    Toe = 19,
}
pub const JOINTS: usize = 21;
pub type Found = [Option<usize>; JOINTS];

/// Which joint a bone of this name is, and how sure that is (less is surer).
fn joint(name: &str) -> Option<(usize, u8)> {
    let name = name.rsplit([':', '|']).next().unwrap_or(name);
    // words: at every mark and where a capital follows a small letter
    let mut words: Vec<String> = vec![String::new()];
    let mut small = false;
    for c in name.chars() {
        if !c.is_ascii_alphabetic() {
            words.push(String::new());
            small = false;
            continue;
        }
        if c.is_ascii_uppercase() && small {
            words.push(String::new());
        }
        small = c.is_ascii_lowercase();
        words.last_mut().unwrap().push(c.to_ascii_lowercase());
    }
    words.retain(|w| !w.is_empty() && !matches!(w.as_str(), "def" | "bip" | "mixamorig" | "valve" | "biped" | "cc" | "base" | "bone" | "jnt" | "joint" | "j" | "c" | "b"));
    if words.iter().any(|w| matches!(w.as_str(), "ik" | "fk" | "ctrl" | "control" | "pole" | "target" | "twist" | "roll" | "end" | "nub" | "site" | "helper" | "share" | "attach" | "weapon" | "socket")) {
        return None;
    }
    let mut side = None;
    words.retain(|w| {
        let is = match w.as_str() { "l" | "left" => Some(0), "r" | "right" => Some(1), _ => None };
        side = side.or(is);
        is.is_none()
    });
    let mut w = words.concat();
    for (k, s) in ["left", "right"].into_iter().enumerate() {
        if side.is_none() && w.contains(s) {
            (side, w) = (Some(k), w.replace(s, ""));
        }
    }
    let of = |j: J, sure: u8| Some((j as usize, sure));
    let two = |j: J, sure: u8| side.map(|s| (j as usize + s, sure));
    match w.as_str() {
        "hips" | "pelvis" => of(J::Hips, 0),
        "hip" if side.is_none() => of(J::Hips, 1),
        "neck" | "necklower" => of(J::Neck, 0),
        "head" => of(J::Head, 0),
        "upperarm" | "uparm" | "shldr" | "humerus" => two(J::Shoulder, 0),
        "arm" => two(J::Shoulder, 1),
        "shoulder" => two(J::Shoulder, 3),
        "forearm" | "lowerarm" | "lowarm" | "elbow" | "radius" => two(J::Elbow, 0),
        "hand" | "wrist" => two(J::Wrist, 0),
        "handindex" | "index" | "indexfinger" | "findex" | "indexproximal" => two(J::Index, 0),
        "handpinky" | "pinky" | "pinkyfinger" | "little" | "littleproximal" | "fpinky" => two(J::Pinky, 0),
        "thigh" | "upleg" | "upperleg" | "femur" => two(J::Hip, 0),
        "hip" | "hipjoint" => two(J::Hip, 2),
        "shin" | "calf" | "lowerleg" | "lowleg" | "knee" | "tibia" => two(J::Knee, 0),
        "leg" => two(J::Knee, 1),
        "foot" | "ankle" => two(J::Ankle, 0),
        "toe" | "toes" | "toebase" | "ball" => two(J::Toe, 0),
        _ => None,
    }
}

/// The joints of `s`; None where it is not somebody with a head, two arms and two legs.
pub fn joints(s: &Skeleton) -> Option<Found> {
    let mut best: [Option<(u8, usize, usize)>; JOINTS] = [None; JOINTS];
    for (k, n) in s.names.iter().enumerate() {
        let Some((j, sure)) = joint(n) else { continue };
        let is = (sure, s.depth(k), k); // (of two the nearer to the root: a limb may be in two parts)
        if best[j].is_none_or(|b| is < b) {
            best[j] = Some(is);
        }
    }
    let f: Found = best.map(|b| b.map(|b| b.2));
    let needs = [J::Shoulder, J::Elbow, J::Wrist, J::Hip, J::Knee, J::Ankle].into_iter().all(|j| f[j as usize].is_some() && f[j as usize + 1].is_some());
    (needs && (f[J::Neck as usize].is_some() || f[J::Head as usize].is_some())).then_some(f)
}

pub fn file(path: &Path) -> Result<File, String> {
    let size = std::fs::metadata(path).map_err(|e| e.to_string())?.len();
    if size > HEAVIEST {
        return Err("too big".into());
    }
    let bytes = std::fs::read(path).map_err(|e| e.to_string())?;
    let stem = path.file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
    let mut f = match path.extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).as_deref() {
        Some("glb" | "gltf") => gltf(&bytes, path)?,
        Some("fbx") => fbx(&bytes)?,
        Some("bvh") => bvh(&String::from_utf8_lossy(&bytes))?,
        _ => return Err("not a .glb, .gltf, .fbx or .bvh".into()),
    };
    // (Mixamo calls every one "mixamo.com": then the file's own name says more)
    let one = f.motions.len() == 1;
    for m in &mut f.motions {
        if m.name.trim().is_empty() || (one && (m.name.contains("mixamo.com") || m.name.starts_with("Take 0"))) {
            m.name = stem.clone();
        }
    }
    f.motions.retain(|m| m.moments.len() > 1 && m.moments.iter().flatten().all(|(t, r, s)| t.is_finite() && r.is_finite() && s.is_finite()));
    if f.motions.is_empty() { Err("no animation in it".into()) } else { Ok(f) }
}

fn count(seconds: f32) -> usize {
    (seconds.clamp(0.0, LONGEST) * RATE).round() as usize + 1
}

fn gltf(bytes: &[u8], path: &Path) -> Result<File, String> {
    use ::gltf::animation::util::ReadOutputs;
    let doc = ::gltf::Gltf::from_slice(bytes).map_err(|e| e.to_string())?;
    let mut buffers: Vec<Vec<u8>> = Vec::new();
    for b in doc.buffers() {
        buffers.push(match b.source() {
            ::gltf::buffer::Source::Bin => doc.blob.clone().unwrap_or_default(),
            ::gltf::buffer::Source::Uri(u) => {
                // (beside it, nowhere else)
                let name = Path::new(u);
                if u.starts_with("data:") || name.components().any(|c| !matches!(c, std::path::Component::Normal(_))) {
                    return Err("its data is not in a file beside it: use .glb".into());
                }
                std::fs::read(path.with_file_name(name)).map_err(|e| format!("{u}: {e}"))?
            }
        });
    }
    let n = doc.nodes().count();
    let mut s = Skeleton { names: vec![String::new(); n], parent: vec![None; n], rest: Vec::with_capacity(n) };
    for node in doc.nodes() {
        s.names[node.index()] = node.name().unwrap_or("").to_string();
        for c in node.children() {
            s.parent[c.index()] = Some(node.index());
        }
        let (t, r, k) = node.transform().decomposed();
        s.rest.push((t.into(), Quat::from_array(r).normalize(), k.into()));
    }
    let mut motions = Vec::new();
    for a in doc.animations() {
        enum Keys {
            Move(Vec<Vec3>),
            Turn(Vec<Quat>),
            Size(Vec<Vec3>),
        }
        let mut lines: Vec<(usize, Vec<f32>, Keys, bool)> = Vec::new();
        let mut seconds = 0f32;
        for c in a.channels() {
            let r = c.reader(|b| buffers.get(b.index()).map(|b| b.as_slice()));
            let (Some(times), Some(out)) = (r.read_inputs(), r.read_outputs()) else { continue };
            let times: Vec<f32> = times.collect();
            // (a cubic one: the middle of each three, straight between them)
            let (cubic, step) = match c.sampler().interpolation() {
                ::gltf::animation::Interpolation::CubicSpline => (true, false),
                ::gltf::animation::Interpolation::Step => (false, true),
                _ => (false, false),
            };
            fn thin<T>(i: impl Iterator<Item = T>, cubic: bool) -> Vec<T> {
                if cubic { i.skip(1).step_by(3).collect() } else { i.collect() }
            }
            let (keys, n) = match out {
                ReadOutputs::Translations(i) => { let v = thin(i.map(Vec3::from), cubic); let n = v.len(); (Keys::Move(v), n) }
                ReadOutputs::Rotations(i) => { let v = thin(i.into_f32().map(Quat::from_array), cubic); let n = v.len(); (Keys::Turn(v), n) }
                ReadOutputs::Scales(i) => { let v = thin(i.map(Vec3::from), cubic); let n = v.len(); (Keys::Size(v), n) }
                _ => continue,
            };
            if times.is_empty() || n != times.len() || times.iter().any(|t| !t.is_finite()) {
                continue;
            }
            seconds = seconds.max(*times.last().unwrap());
            lines.push((c.target().node().index(), times, keys, step));
        }
        let moments = (0..count(seconds)).map(|k| {
            let t = k as f32 / RATE;
            let mut now = s.rest.clone();
            for (node, times, keys, step) in &lines {
                let b = times.partition_point(|x| *x <= t);
                let (i, j) = (b.saturating_sub(1), b.min(times.len() - 1));
                let f = if *step || i == j { 0.0 } else { ((t - times[i]) / (times[j] - times[i]).max(1e-6)).clamp(0.0, 1.0) };
                match keys {
                    Keys::Move(v) => now[*node].0 = v[i].lerp(v[j], f),
                    Keys::Turn(v) => now[*node].1 = v[i].normalize().slerp(v[j].normalize(), f),
                    Keys::Size(v) => now[*node].2 = v[i].lerp(v[j], f),
                }
            }
            now
        });
        motions.push(Motion { name: a.name().unwrap_or("").to_string(), seconds: seconds.min(LONGEST), moments: moments.collect() });
    }
    Ok(File { skeleton: s, motions })
}

fn fbx(bytes: &[u8]) -> Result<File, String> {
    let opts = ufbx::LoadOpts { target_axes: ufbx::CoordinateAxes::right_handed_y_up(), target_unit_meters: 1.0, ignore_geometry: true, ..Default::default() };
    let scene = ufbx::load_memory(bytes, opts).map_err(|e| e.description.to_string())?;
    let v = |v: ufbx::Vec3| Vec3::new(v.x as f32, v.y as f32, v.z as f32);
    let trs = |t: ufbx::Transform| (v(t.translation), Quat::from_xyzw(t.rotation.x as f32, t.rotation.y as f32, t.rotation.z as f32, t.rotation.w as f32).normalize(), v(t.scale));
    let at = |id: u32| scene.nodes.iter().position(|n| n.element.typed_id == id);
    let s = Skeleton {
        names: scene.nodes.iter().map(|n| n.element.name.to_string()).collect(),
        parent: scene.nodes.iter().map(|n| n.parent.as_ref().and_then(|p| at(p.element.typed_id))).collect(),
        rest: scene.nodes.iter().map(|n| trs(n.local_transform)).collect(),
    };
    let mut motions = Vec::new();
    for a in scene.anim_stacks.iter() {
        let seconds = ((a.time_end - a.time_begin) as f32).min(LONGEST);
        let moments = (0..count(seconds)).map(|k| scene.nodes.iter().map(|n| trs(ufbx::evaluate_transform(&a.anim, n, a.time_begin + (k as f32 / RATE) as f64))).collect());
        motions.push(Motion { name: a.element.name.to_string(), seconds, moments: moments.collect() });
    }
    Ok(File { skeleton: s, motions })
}

fn bvh(text: &str) -> Result<File, String> {
    let mut w = text.split_whitespace();
    let mut s = Skeleton { names: Vec::new(), parent: Vec::new(), rest: Vec::new() };
    let mut channels: Vec<(usize, u8)> = Vec::new(); // (bone, 0..3 a move, 3..6 a turn)
    let (mut stack, mut end) = (Vec::<usize>::new(), 0usize);
    let num = |w: Option<&str>| w.and_then(|x| x.parse::<f32>().ok()).filter(|x| x.is_finite()).ok_or("a number is missing");
    loop {
        match w.next().ok_or("it ends too soon")? {
            "ROOT" | "JOINT" => {
                s.names.push(w.next().unwrap_or("").to_string());
                s.parent.push(stack.last().copied());
                s.rest.push((Vec3::ZERO, Quat::IDENTITY, Vec3::ONE));
                if w.next() != Some("{") {
                    return Err("not as a .bvh is".into());
                }
                stack.push(s.names.len() - 1);
            }
            "End" => {
                (w.next(), w.next());
                end += 1;
            }
            "OFFSET" => {
                let v = Vec3::new(num(w.next())?, num(w.next())?, num(w.next())?);
                if let Some(k) = stack.last().filter(|_| end == 0) {
                    s.rest[*k].0 = v;
                }
            }
            "CHANNELS" => {
                let k = *stack.last().ok_or("not as a .bvh is")?;
                for _ in 0..num(w.next())? as usize {
                    let c = w.next().unwrap_or("").to_ascii_lowercase();
                    let axis = match c.as_bytes().first() { Some(b'x') => 0, Some(b'y') => 1, Some(b'z') => 2, _ => return Err("an unknown channel".into()) };
                    channels.push((k, axis + if c.ends_with("rotation") { 3 } else { 0 }));
                }
            }
            "}" => if end > 0 { end -= 1 } else { stack.pop(); },
            "MOTION" => break,
            _ => {}
        }
    }
    let (mut frames, mut each) = (0usize, 1.0 / 30.0f32);
    while let Some(x) = w.next() {
        match x {
            "Frames:" => frames = num(w.next())? as usize,
            "Time:" => {
                each = num(w.next())?.max(1e-3);
                break;
            }
            _ => {}
        }
    }
    if channels.is_empty() || frames > 1_000_000 {
        return Err("not as a .bvh is".into());
    }
    let all: Vec<f32> = w.map_while(|x| x.parse().ok()).collect();
    let frames = frames.min(all.len() / channels.len());
    if frames < 2 {
        return Err("no animation in it".into());
    }
    let seconds = ((frames - 1) as f32 * each).min(LONGEST);
    let moments = (0..count(seconds)).map(|k| {
        let f = ((k as f32 / RATE / each).round() as usize).min(frames - 1);
        let mut now = s.rest.clone();
        let mut moved = vec![false; now.len()];
        for ((b, c), x) in channels.iter().zip(&all[f * channels.len()..]) {
            if *c < 3 {
                // (the place itself, not how far from the offset)
                if !std::mem::replace(&mut moved[*b], true) {
                    now[*b].0 = Vec3::ZERO;
                }
                now[*b].0[*c as usize] = *x;
            } else {
                let axis = [Vec3::X, Vec3::Y, Vec3::Z][*c as usize - 3];
                now[*b].1 = (now[*b].1 * Quat::from_axis_angle(axis, x.to_radians())).normalize();
            }
        }
        now
    });
    let moments = moments.collect();
    Ok(File { skeleton: s, motions: vec![Motion { name: String::new(), seconds, moments }] })
}

/// The turn without the size.
pub fn turn(m: &Affine3A) -> Quat {
    let c = m.matrix3;
    let x = c.x_axis.normalize_or_zero();
    let y = (c.y_axis - x * x.dot(c.y_axis)).normalize_or_zero();
    let q = Quat::from_mat3a(&Mat3A::from_cols(x, y, x.cross(y)));
    if q.is_finite() { q.normalize() } else { Quat::from_euler(EulerRot::XYZ, 0.0, 0.0, 0.0) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_usual_skeletons_are_known() {
        let is = |n: &str| joint(n).map(|j| j.0);
        for (names, j) in [
            (["mixamorig:LeftArm", "DEF-upper_arm.L", "upperarm_l", "LeftArm", "Bip01 L UpperArm", "lShldr"], J::Shoulder),
            (["mixamorig:LeftForeArm", "DEF-forearm.L", "lowerarm_l", "LeftForeArm", "Bip01 L Forearm", "LeftElbow"], J::Elbow),
            (["mixamorig:LeftUpLeg", "DEF-thigh.L", "thigh_l", "LeftUpLeg", "Bip01 L Thigh", "lThigh"], J::Hip),
            (["mixamorig:LeftLeg", "DEF-shin.L", "calf_l", "LeftLeg", "Bip01 L Calf", "lShin"], J::Knee),
            (["mixamorig:LeftFoot", "DEF-foot.L", "foot_l", "LeftFoot", "Bip01 L Foot", "lFoot"], J::Ankle),
        ] {
            for n in names {
                assert_eq!(is(n), Some(j as usize), "{n}");
            }
        }
        assert_eq!(is("RightHand"), Some(J::Wrist as usize + 1));
        assert_eq!(is("mixamorig:RightHandIndex1"), Some(J::Index as usize + 1));
        assert_eq!(is("pelvis"), Some(0));
        for n in ["ik_foot_l", "LeftUpLegTwist", "HeadTop_End", "Armature", "camera"] {
            assert_eq!(is(n), None, "{n}");
        }
    }
}
