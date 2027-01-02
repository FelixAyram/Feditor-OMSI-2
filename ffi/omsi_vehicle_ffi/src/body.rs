//! The player's own body, seen as one of the map's people (`humans.txt`): drawn where the editor says and in that very
//! frame, in the same list as everybody else. It is nobody of the simulation's: no one waits for it, seats it or counts
//! it, and they step aside for the player by `oo_people_me` alone. Part of `people`.
//!
//! Threads: the editor's alone, behind a lock of its own: a step that runs is not waited for.

use std::sync::Arc;

use glam::{Affine3A, DVec3, Mat3A, Mat4, Quat, Vec3};
use omsi_sim::human::HumanType;
use omsi_sim::human_omsi::{AnimInput, OmsiAnim};

use super::{Bones, Look, OoPeople, OoPerson, POSE_BARE, Screen, Worn, lock, skinned, with_p};

/// Its id in the picture: the people count up from 1 (or from 1 << 30), those in the cars have the top bit.
pub const ID: u32 = 0x7FFF_FFFE;
const HEAD: usize = 10;
/// The pace follows what is asked within about this long (s): nobody freezes in the middle of a stride.
const EASE: f32 = 0.10;
/// A car's seat over its floor (m), as the drivers of our own cars have it.
const SEAT: f32 = 0.3;

#[derive(Clone, Copy, Default)]
struct Want {
    on: bool,
    bare: bool,
    human: i32,
    at: DVec3,
    heading: f64,
    speed: f32,
    sit: bool,
}

#[derive(Default)]
pub struct Body {
    want: Want,
    anim: OmsiAnim,
    pace: f32,
    /// what it wears now: the look, without the head, the bones it was made for
    worn: Option<(i32, bool, Bones, Arc<Vec<f32>>)>,
}

/// The head drawn in to the neck: nothing of it is left to see, and the collar is closed.
pub fn without_head(ty: &HumanType, bones: &mut Bones) {
    let neck = bones[HEAD].transform_point3(ty.rig.head_pivot);
    bones[HEAD] = Affine3A { matrix3: Mat3A::ZERO, translation: neck.into() };
}

/// One of `n` for the map at `dir`, always the same.
pub fn any_of(dir: &str, n: usize) -> usize {
    let h = dir.bytes().fold(0xcbf2_9ce4_8422_2325u64, |h, b| (h ^ u64::from(b.to_ascii_lowercase())).wrapping_mul(0x0100_0000_01b3));
    // (names that differ in their last letter only came out nearly alike)
    let h = (h ^ (h >> 32)).wrapping_mul(0x9e37_79b9_7f4a_7c15);
    (((h ^ (h >> 29)) >> 24) as usize) % n.max(1)
}

impl Body {
    /// The pace `dt` seconds on. It never turns round without having stood.
    fn walk(&mut self, dt: f32) {
        if dt <= 0.0 {
            return;
        }
        let to = if self.want.sit { 0.0 } else { self.want.speed };
        self.pace += (to - self.pace) * (1.0 - (-dt / EASE).exp());
        if to == 0.0 && self.pace.abs() < 0.05 {
            self.pace = 0.0;
        }
    }

    fn bones(&mut self, ty: &HumanType, dt: f32) -> Bones {
        let dt = if dt.is_finite() { dt.clamp(0.0, 0.1) } else { 0.0 };
        self.walk(dt);
        let mut inp = AnimInput { room_height: 50.0, dt_ms: (dt * 1000.0).max(1.0), ..Default::default() };
        if self.want.sit {
            (inp.kind, inp.seat_height) = (2, SEAT);
        } else if self.pace.abs() > 0.05 {
            (inp.kind, inp.speed, inp.moved) = (1, self.pace, self.pace * dt);
            // (backwards: openOMSI brings the phase back from above 2 only)
            if self.pace < 0.0 && self.anim.phase < 1.0 {
                self.anim.phase += 2.0;
            }
        }
        self.anim.advance(&ty.omsi, &inp);
        let mut bones = omsi_sim::human::slots_from_omsi(&self.anim.bones(&ty.omsi));
        if self.want.bare {
            without_head(ty, &mut bones);
        }
        bones
    }

    /// The player as this frame has them, their skin put behind `skins`. `looks`: those of the figures in their own
    /// clothes; `chosen`: who it is when the editor does not say.
    fn person(&mut self, looks: &[Look], chosen: i32, dt: f32, skins: &mut Vec<Worn>) -> Option<OoPerson> {
        let w = self.want;
        if !w.on || looks.is_empty() {
            self.worn = None;
            return None;
        }
        let look = if w.human < 0 { chosen.max(0) } else { w.human } as usize % looks.len();
        let ty = looks[look].ty.clone();
        let bones = self.bones(&ty, dt);
        if bones.iter().any(|b| !b.is_finite()) {
            self.anim = OmsiAnim::default();
            return None;
        }
        let same = self.worn.as_ref().is_some_and(|o| o.0 == look as i32 && o.1 == w.bare && o.2.iter().zip(&bones).all(|(a, b)| a.abs_diff_eq(*b, 1e-5)));
        if !same {
            let mut skin = Vec::with_capacity(looks[look].vertices * 6);
            skinned(&ty, &bones, w.sit, &mut skin);
            if w.bare {
                // (no normal at all is none the light can be reckoned with)
                for v in skin.chunks_exact_mut(6).filter(|v| v[3] == 0.0 && v[4] == 0.0 && v[5] == 0.0) {
                    v[5] = 1.0;
                }
            }
            self.worn = Some((look as i32, w.bare, bones, Arc::new(skin)));
        }
        let skin = skins.len() as i32;
        skins.push(Worn { from: None, to: self.worn.as_ref()?.3.clone(), f: 1.0 });
        // (sitting, the place is that of the hip on the seat)
        let pos = w.at - DVec3::Z * if w.sit { f64::from(ty.def.seat_height) } else { 0.0 };
        let at = pos.as_vec3();
        Some(OoPerson {
            id: ID,
            look: look as i32,
            // (until the editor has a skin for them on the card)
            pose: if w.bare { POSE_BARE } else if w.sit { super::POSE_SIT + 3 } else { 0 },
            skin,
            // (as those who go with the player: nobody to walk round, and to the millimetre far from the origin)
            bus: u64::MAX,
            lo: (pos - at.as_dvec3()).as_vec3().to_array(),
            interior: 0.0,
            m: Mat4::from_rotation_translation(Quat::from_rotation_z((-w.heading).to_radians() as f32), at).to_cols_array(),
            prop: 0,
            moves: !same as i32,
            rolled: 0.0,
            spare: 0.0,
        })
    }
}

/// The player behind the `n` people already written to `out` (room for `cap`). How many there are then.
pub(super) fn put(p: &OoPeople, screen: &mut Screen, dt: f32, out: *mut OoPerson, n: usize, cap: usize) -> usize {
    if n == 0 {
        screen.skins.clear();
    }
    if n >= cap {
        return n;
    }
    let looks = &p.looks[..p.look_of.len().min(p.looks.len())];
    match lock(&p.body).person(looks, p.chosen, dt, &mut screen.skins) {
        Some(q) => {
            unsafe { out.add(n).write(q) };
            n + 1
        }
        None => n,
    }
}

/// The player's own body, before `oo_people_picture` of every frame: `on` 0 none, 1 whole, 2 without the head (the camera
/// is in it). `human`: 0 .. `oo_people_humans` - 1, -1 one of the grown-ups, always the same on a map. The feet at x, y, z
/// looking `heading` (degrees); `speed` m/s, below 0 backwards; `sit` 1: seated, x, y, z where the hip meets the seat.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_body(p: *mut OoPeople, on: i32, human: i32, x: f64, y: f64, z: f64, heading: f64, speed: f32, sit: i32) {
    let at = DVec3::new(x, y, z);
    let fine = at.is_finite() && heading.is_finite();
    let speed = if speed.is_finite() { speed.clamp(-8.0, 8.0) } else { 0.0 };
    with_p(p, (), |p| {
        let b = &mut *lock(&p.body);
        b.want = Want { on: on != 0 && fine, bare: on == 2, human, at, heading, speed, sit: sit != 0 };
        if !b.want.on {
            b.pace = 0.0;
        }
    })
}

/// How many there are to choose from: the figures of the map, each in every one of its clothes.
#[unsafe(no_mangle)]
pub extern "C" fn oo_people_humans(p: *mut OoPeople) -> i32 {
    with_p(p, 0, |p| p.look_of.len() as i32)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_pace_is_gathered_and_lost_and_a_pause_keeps_it() {
        let mut b = Body { want: Want { on: true, speed: 1.4, ..Default::default() }, ..Default::default() };
        b.walk(0.016);
        assert!(b.pace > 0.0 && b.pace < 1.4, "{}", b.pace);
        (0..60).for_each(|_| b.walk(0.016));
        assert!((b.pace - 1.4).abs() < 0.01);
        b.walk(0.0);
        assert!((b.pace - 1.4).abs() < 0.01);
        b.want.speed = 0.0;
        (0..60).for_each(|_| b.walk(0.016));
        assert_eq!(b.pace, 0.0);
    }

    #[test]
    fn one_at_random_is_the_same_every_time() {
        assert_eq!(any_of("G:/OMSI 2/maps/Berlin", 12), any_of("g:/omsi 2/maps/berlin", 12));
        let all: std::collections::HashSet<usize> = (0..200).map(|k| any_of(&format!("maps/{k}"), 12)).collect();
        assert!(all.len() == 12 && all.iter().all(|k| *k < 12));
        assert_eq!(any_of("x", 0), 0);
    }

    /// With the game installed (FEDITOR_TEST_OMSI its folder).
    #[test]
    fn the_player_is_one_of_the_games_people() {
        let Some(root) = std::env::var_os("FEDITOR_TEST_OMSI").map(std::path::PathBuf::from) else { return };
        let list = std::fs::read(root.join("Humans/humans.txt")).unwrap();
        let mut done = 0;
        for l in String::from_utf8_lossy(&list).lines().map(str::trim).filter(|l| l.ends_with(".hum")) {
            let Ok(ty) = HumanType::load(&omsi_cfg::resolve_path(&root, l)) else { continue };
            let ty = Arc::new(ty);
            let Some(looks) = super::super::looks_of(&ty, &root) else { continue };
            let at = DVec3::new(12_345.678_9, -6_543.210_1, 41.5);
            let mut b = Body { want: Want { on: true, human: -1, at, heading: 90.0, ..Default::default() }, ..Default::default() };
            let frame = |b: &mut Body, dt: f32| {
                let mut skins = Vec::new();
                let q = b.person(&looks, 0, dt, &mut skins).unwrap();
                assert!(q.id == ID && q.skin == 0 && skins[0].to.len() == looks[0].vertices * 6 && skins[0].to.iter().all(|f| f.is_finite()));
                (q, skins[0].to.clone())
            };
            let high = |s: &[f32]| s.chunks(6).map(|v| v[2]).fold(f32::MIN, f32::max);
            let low = |s: &[f32]| s.chunks(6).map(|v| v[2]).fold(f32::MAX, f32::min);
            let (q, stands) = frame(&mut b, 0.016);
            for k in 0..3 {
                assert!((f64::from(q.m[12 + k]) + f64::from(q.lo[k]) - at[k]).abs() < 1e-4, "{l}: not where it was put");
            }
            // (heading 90: they look east)
            assert!(q.m[4] > 0.99, "{l}: {:?}", &q.m[4..7]);
            assert!(low(&stands).abs() < 0.12, "{l}: the feet at {}", low(&stands));
            assert_eq!(frame(&mut b, 0.016).0.moves, 0, "{l}: stands still");
            b.want.speed = 1.4;
            (0..30).for_each(|_| drop(frame(&mut b, 0.016)));
            assert_eq!(frame(&mut b, 0.016).0.moves, 1, "{l}: walks");
            assert_eq!(frame(&mut b, 0.0).0.moves, 0, "{l}: paused");
            b.want.speed = -1.4;
            for _ in 0..200 {
                frame(&mut b, 0.016);
                assert!((0.0..=3.0).contains(&b.anim.phase), "{l}: {}", b.anim.phase);
            }
            b.want.speed = 0.0;
            (0..60).for_each(|_| drop(frame(&mut b, 0.016)));
            b.want.bare = true;
            let (q, bare) = frame(&mut b, 0.016);
            assert!(q.moves == 1 && q.pose == POSE_BARE);
            // (what hangs from the shoulders may stay, a face may not)
            assert!(high(&bare) < high(&stands) - 0.12, "{l}: {} of {}", high(&bare), high(&stands));
            assert!(high(&bare) < ty.rig.head_pivot.z + 0.10, "{l}: {} over the neck at {}", high(&bare), ty.rig.head_pivot.z);
            (b.want.bare, b.want.sit) = (false, true);
            let (q, sits) = frame(&mut b, 0.016);
            assert!(high(&sits) < high(&stands) + 0.02 && (at.z - f64::from(q.m[14]) - f64::from(q.lo[2]) - f64::from(ty.def.seat_height)).abs() < 1e-4);
            b.want.on = false;
            assert!(b.person(&looks, 0, 0.016, &mut Vec::new()).is_none());
            println!("{l}: {:.2} m, without the head {:.2}", high(&stands), high(&bare));
            done += 1;
        }
        assert!(done >= 3, "{done}");
    }
}
