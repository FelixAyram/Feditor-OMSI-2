//! What is drawn of the traffic between two of its steps. The traffic ticks 40 to 60 times a second at best, and what a
//! step works out comes a picture or two later; the screen shows 60 to 240 pictures a second. Every vehicle keeps where
//! its body and each of its coaches stood after the last steps, each with the moment it stood there, and the pictures
//! show a moment a little back that always lies between two of them: place and turn both, at any frame rate.
//!
//! How far back is no constant: it follows how old the newest step gets before the next one comes (`Playout`), and it
//! changes by running the shown time a little faster or slower, never by a jump. A step that comes late is bridged along
//! the last movement, and what that was off by goes away over a tenth of a second (`Track`).
//!
//! No traffic is touched here: the editor's main thread owns it, a step may be under way.

use std::collections::{HashMap, VecDeque};

use glam::{DVec3, Mat3, Mat4, Quat, Vec3};

use crate::guard;

/// The shown time runs this much faster or slower at the most to get where it should be.
const HASTE: f64 = 0.12;
/// Off by more than this (s) - the editor stood still - it is put there.
const LOST: f64 = 0.4;
/// Never further back than this (s).
const MOST_BACK: f64 = 0.22;
/// How fast a movement drawn on past the last step comes to rest (s): that far it goes at the most.
const COAST: f64 = 0.12;
/// How fast what was drawn wrong goes away (s).
const MEND: f64 = 0.10;
/// Put somewhere else, not driven there: more than this (m) and faster than this (m/s) between two steps.
const PUT: (f64, f64) = (3.0, 90.0);
/// Steps kept: enough for `MOST_BACK` at 60 a second.
const KEPT: usize = 16;

/// The moment the pictures show, on the traffic's own clock.
#[derive(Debug, Clone)]
pub struct Playout {
    play: f64,
    /// How far behind the clock it is meant to be.
    back: f64,
    newest: f64,
    on: bool,
}

impl Default for Playout {
    fn default() -> Self {
        Playout { play: 0.0, back: 0.04, newest: 0.0, on: false }
    }
}

impl Playout {
    /// The step that brings the traffic to `covers` is there, at `now` on the clock.
    pub fn arrived(&mut self, now: f64, covers: f64) {
        if self.on && covers > self.newest {
            // (how old the newest one was when this came: that far back there is always one on either side)
            let old = (now - self.newest + 0.002).clamp(0.0, MOST_BACK);
            // (up soon, down slowly: one long step in a while is not worth a change to and fro)
            self.back += (old - self.back) * if old > self.back { 0.5 } else { 0.01 };
        }
        self.newest = covers;
    }

    /// The next picture, `dt` seconds after the last one, at `now` on the clock. The moment it shows.
    pub fn step(&mut self, now: f64, dt: f64) -> f64 {
        let want = now - self.back;
        let next = self.play + dt.max(0.0);
        if !self.on || (want - next).abs() > LOST {
            self.play = want;
            self.on = true;
        } else {
            let most = dt.max(0.0) * HASTE;
            self.play = next + ((want - next) * 0.1).clamp(-most, most);
        }
        self.play
    }

    pub fn now(&self) -> f64 {
        self.play
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Pose {
    pub at: DVec3,
    pub turn: Quat,
}

impl Pose {
    fn between(a: &Pose, b: &Pose, k: f64) -> Pose {
        Pose { at: a.at.lerp(b.at, k), turn: a.turn.slerp(b.turn, k as f32) }
    }

    /// `b` and as much again of the way from `a` to it as `k` says.
    fn beyond(a: &Pose, b: &Pose, k: f64) -> Pose {
        let (axis, angle) = short(b.turn * a.turn.conjugate()).to_axis_angle();
        Pose { at: b.at + (b.at - a.at) * k, turn: (Quat::from_axis_angle(axis, angle * k as f32) * b.turn).normalize() }
    }

    pub fn of(m: &Mat4) -> Pose {
        let (_, turn, at) = m.to_scale_rotation_translation();
        Pose { at: at.as_dvec3(), turn }
    }

    pub fn matrix(&self) -> Mat4 {
        Mat4::from_rotation_translation(self.turn, self.at.as_vec3())
    }
}

/// The same turn the short way round.
fn short(q: Quat) -> Quat {
    if q.w < 0.0 { -q } else { q }
}

#[derive(Debug, Clone, Default)]
struct State {
    t: f64,
    parts: Vec<Pose>,
}

/// Where one vehicle stood after its last steps: its body and each of its coaches or trailers.
#[derive(Debug, Clone, Default)]
pub struct Track {
    states: VecDeque<State>,
    /// What the picture was off by when a late step came in (place, turn), one a part, and when.
    off: Vec<(DVec3, Quat)>,
    off_t: f64,
}

impl Track {
    /// It stood so at `t`; `play` is the moment the last picture showed.
    pub fn push(&mut self, t: f64, parts: &[Pose], play: f64) {
        let Some(last) = self.states.back() else {
            self.states.push_back(State { t, parts: parts.to_vec() });
            return;
        };
        if t <= last.t + 1e-6 {
            return;
        }
        let moved = match (last.parts.first(), parts.first()) {
            (Some(a), Some(b)) => (b.at - a.at).length(),
            _ => 0.0,
        };
        if last.parts.len() != parts.len() || (moved > PUT.0 && moved > PUT.1 * (t - last.t)) {
            self.states.clear();
            self.off.clear();
            self.states.push_back(State { t, parts: parts.to_vec() });
            return;
        }
        // (drawn on past the last step: from there it goes on, not from where it turns out to be)
        let shown = (play > last.t).then(|| self.at(play)).flatten();
        let mut state = if self.states.len() >= KEPT { self.states.pop_front().unwrap_or_default() } else { State::default() };
        state.t = t;
        state.parts.clear();
        state.parts.extend_from_slice(parts);
        self.states.push_back(state);
        if let Some(shown) = shown {
            self.off.clear();
            let new = self.raw(play);
            self.off.extend(shown.iter().zip(&new).map(|(a, b)| (a.at - b.at, short(a.turn * b.turn.conjugate()).normalize())));
            self.off_t = play;
        }
    }

    /// Where its parts are at `t`.
    pub fn at(&self, t: f64) -> Option<Vec<Pose>> {
        if self.states.is_empty() {
            return None;
        }
        let mut out = self.raw(t);
        let keep = (-(t - self.off_t).max(0.0) / MEND).exp();
        if keep > 0.005 {
            for (p, (d, q)) in out.iter_mut().zip(&self.off) {
                p.at += *d * keep;
                p.turn = (Quat::IDENTITY.slerp(*q, keep as f32) * p.turn).normalize();
            }
        }
        Some(out)
    }

    fn raw(&self, t: f64) -> Vec<Pose> {
        let s = &self.states;
        let (first, last) = (&s[0], &s[s.len() - 1]);
        if s.len() == 1 || t <= first.t {
            return first.parts.clone();
        }
        if t >= last.t {
            let before = &s[s.len() - 2];
            let coast = COAST * (1.0 - (-(t - last.t) / COAST).exp());
            let k = coast / (last.t - before.t);
            return before.parts.iter().zip(&last.parts).map(|(a, b)| Pose::beyond(a, b, k)).collect();
        }
        let i = s.partition_point(|x| x.t <= t).clamp(1, s.len() - 1);
        let (a, b) = (&s[i - 1], &s[i]);
        let k = (t - a.t) / (b.t - a.t);
        a.parts.iter().zip(&b.parts).map(|(a, b)| Pose::between(a, b, k)).collect()
    }
}

/// How often a vehicle's meshes (doors, wheels, needles) are worked out anew, in steps: its place is not touched by
/// it, that comes with every step. `away` m from the eye; `ever`: they have been before. 0: not at all.
///
/// Seen: every step within `near`, then less and less often down to every `every`th. Not seen, but in a mirror or
/// throwing its shadow into the picture (`close`): every sixth. Else not at all, until it comes into the picture.
pub fn mesh_rate(away: f32, near: f32, every: u32, seen: bool, close: bool, ever: bool) -> u32 {
    if !seen {
        return if !ever || close { 6 } else { 0 };
    }
    let near = near.max(1.0);
    if every <= 1 || away <= near {
        return 1;
    }
    let far = ((away - near) / (1.5 * near)).min(1.0);
    (2 + (far * (every - 1) as f32) as u32).min(every)
}

/// Which vehicles' meshes are due: counted from when they last were, so that another rate neither has one wait a
/// whole round of it nor work out two in a row, and one that comes into the picture is due at once.
#[derive(Default)]
pub struct Due {
    last: HashMap<u64, u32>,
}

impl Due {
    pub fn ask(&mut self, id: u64, turn: u32, away: f32, near: f32, every: u32, seen: bool, close: bool) -> bool {
        let was = self.last.get(&id).copied();
        let rate = mesh_rate(away, near, every, seen, close, was.is_some());
        let due = match was {
            _ if rate == 0 => false,
            // (the first time each on its own beat: a street full of new ones does not come in one step)
            None => seen || turn.wrapping_add(id as u32) % rate == 0,
            Some(w) => turn.wrapping_sub(w) >= rate,
        };
        if due {
            self.last.insert(id, turn);
        }
        due
    }

    /// Those that are not on the road any more are forgotten.
    pub fn keep(&mut self, on_road: impl Fn(u64) -> bool) {
        self.last.retain(|id, _| on_road(*id));
    }
}

/// A mesh of its own movement (a wheel, a door) `k` (0..1) of the way from `a` to `b`, both in the frame of its part. It
/// turns about the axis it really turned about: the .o3d of a wheel has its middle at the car's, so its hub is a metre
/// and more away, and turn and place each half way on their own had it stand on the roof half a turn later.
pub fn mesh_between(a: &Mat4, b: &Mat4, k: f32) -> Mat4 {
    if k >= 1.0 || a.determinant().abs() < 1e-9 {
        return *b;
    }
    let by = *b * a.inverse();
    let m = Mat3::from_mat4(by);
    let rigid = (m.transpose() * m).abs_diff_eq(Mat3::IDENTITY, 0.01) && m.determinant() > 0.0;
    if !rigid {
        // (it grows or is squashed: no turn to be found in it)
        return Mat4::from_cols(a.x_axis.lerp(b.x_axis, k), a.y_axis.lerp(b.y_axis, k), a.z_axis.lerp(b.z_axis, k), a.w_axis.lerp(b.w_axis, k));
    }
    let way = by.w_axis.truncate();
    let (axis, angle) = short(Quat::from_mat3(&m).normalize()).to_axis_angle();
    if angle < 1e-3 {
        return Mat4::from_rotation_translation(Quat::from_axis_angle(axis, angle * k), way * k) * *a;
    }
    let along = axis * axis.dot(way);
    let across = way - along;
    // (the point that stays where it is)
    let hub = 0.5 * (across + axis.cross(across) / (0.5 * angle).tan());
    let turn = Quat::from_axis_angle(axis, angle * k);
    Mat4::from_rotation_translation(turn, hub - turn * hub + along * k) * *a
}

// ------------------------------------------------------------------ the editor's side

/// The editor's main thread owns it.
#[derive(Default)]
pub struct OoSmooth {
    clock: Playout,
    cars: HashMap<u64, Track>,
}

fn with_s<T>(s: *mut OoSmooth, fallback: T, f: impl FnOnce(&mut OoSmooth) -> T) -> T {
    if s.is_null() {
        return fallback;
    }
    guard(fallback, || f(unsafe { &mut *s }))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_create() -> *mut OoSmooth {
    Box::into_raw(Box::default())
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_destroy(s: *mut OoSmooth) {
    if !s.is_null() {
        drop(unsafe { Box::from_raw(s) });
    }
}

/// Everything forgotten (another map, the traffic switched off).
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_clear(s: *mut OoSmooth) {
    with_s(s, (), |s| *s = OoSmooth::default())
}

/// A step's result is there: it brings the traffic to `covers`, the clock stands at `now`. Before its cars.
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_arrived(s: *mut OoSmooth, now: f64, covers: f64) {
    with_s(s, (), |s| s.clock.arrived(now, covers))
}

/// Vehicle `id` as that step left it at `t`: `n` matrices (16 floats, as `oo_traffic_car_parts`).
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_push(s: *mut OoSmooth, t: f64, id: u64, parts: *const f32, n: i32) {
    if parts.is_null() || n <= 0 {
        return;
    }
    let m = unsafe { std::slice::from_raw_parts(parts, n as usize * 16) };
    with_s(s, (), |s| {
        let poses: Vec<Pose> = m.chunks_exact(16).map(|c| Pose::of(&Mat4::from_cols_slice(c))).collect();
        let play = s.clock.now();
        s.cars.entry(id).or_default().push(t, &poses, play);
    })
}

/// The next picture: `dt` seconds after the last, the clock at `now`. The moment it shows.
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_step(s: *mut OoSmooth, now: f64, dt: f64) -> f64 {
    with_s(s, now, |s| s.clock.step(now, dt))
}

/// Vehicle `id`'s parts in this picture (16 floats each, `cap` parts at most); how many, 0: not known.
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_pose(s: *mut OoSmooth, id: u64, out: *mut f32, cap: i32) -> i32 {
    if out.is_null() || cap <= 0 {
        return 0;
    }
    with_s(s, 0, |s| {
        let Some(parts) = s.cars.get(&id).and_then(|c| c.at(s.clock.now())) else { return 0 };
        let n = parts.len().min(cap as usize);
        for (k, p) in parts.iter().take(n).enumerate() {
            unsafe { std::ptr::copy_nonoverlapping(p.matrix().to_cols_array().as_ptr(), out.add(k * 16), 16) };
        }
        n as i32
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_forget(s: *mut OoSmooth, id: u64) {
    with_s(s, (), |s| {
        s.cars.remove(&id);
    })
}

/// `mesh_between` for the editor (16 floats each).
#[unsafe(no_mangle)]
pub extern "C" fn oo_smooth_mesh(a: *const f32, b: *const f32, k: f32, out: *mut f32) {
    if a.is_null() || b.is_null() || out.is_null() {
        return;
    }
    let of = |p: *const f32| Mat4::from_cols_slice(unsafe { std::slice::from_raw_parts(p, 16) });
    let m = mesh_between(&of(a), &of(b), k);
    unsafe { std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out, 16) };
}

/// A point carried with a part from where it stood (`from`) to where it is drawn (`to`).
#[allow(dead_code)]
pub fn carried(from: &Pose, to: &Pose, p: DVec3) -> DVec3 {
    to.at + (to.turn * (from.turn.conjugate() * (p - from.at).as_vec3())).as_dvec3()
}

#[cfg(test)]
mod tests {
    use super::*;

    const V: f64 = 14.0;

    fn yaw(a: f64) -> Quat {
        Quat::from_rotation_z(a as f32)
    }

    /// From `a` to `b` (rad, about the vertical). (`angle_between` is good for a thousandth only.)
    fn turned(a: Quat, b: Quat) -> f64 {
        let q = short(b * a.conjugate());
        2.0 * (q.z as f64).atan2(q.w as f64)
    }

    /// On a bend of 20 m radius, 14 m/s; a coach 10 m behind.
    fn bend(t: f64) -> Vec<Pose> {
        let at = |s: f64| {
            let a = s / 20.0;
            Pose { at: DVec3::new(1000.0 + 20.0 * a.cos(), 2000.0 + 20.0 * a.sin(), 30.0), turn: yaw(a) }
        };
        vec![at(V * t), at(V * t - 10.0)]
    }

    /// Runs the pictures at `fps` against steps that take `took(k)` seconds; the worst unevenness: how far a
    /// picture's step was from the one before it (m), and the same of the turn (rad).
    fn run(fps: f64, secs: f64, took: impl Fn(usize) -> f64, way: impl Fn(f64) -> Vec<Pose>) -> (f64, f64) {
        let dt = 1.0 / fps;
        let (mut clock, mut car) = (Playout::default(), Track::default());
        let (mut now, mut covers, mut done, mut k) = (0.0f64, 0.0f64, 0.0f64, 0usize);
        let mut seen: Vec<Pose> = Vec::new();
        while now < secs {
            now += dt;
            if now >= done && now - covers >= 0.0155 {
                clock.arrived(now, covers);
                car.push(covers, &way(covers), clock.now());
                covers = now;
                done = now + took(k);
                k += 1;
            }
            let play = clock.step(now, dt);
            if let Some(p) = car.at(play) {
                if now > 1.5 {
                    seen.push(p[1]);
                }
            }
        }
        let mut worst = (0.0f64, 0.0f64);
        for w in seen.windows(3) {
            let (a, b) = (w[1].at - w[0].at, w[2].at - w[1].at);
            worst.0 = worst.0.max((b - a).length());
            worst.1 = worst.1.max((turned(w[0].turn, w[1].turn) - turned(w[1].turn, w[2].turn)).abs());
        }
        worst
    }

    #[test]
    fn a_bend_is_even_at_any_frame_rate() {
        for fps in [40.0, 60.0, 75.0, 144.0, 240.0] {
            let (m, r) = run(fps, 6.0, |_| 0.004, bend);
            let step = V / fps;
            // (as the steps alone left it, a picture stood or went two or three steps at once: 100 % and more)
            assert!(m < step * 0.30, "{fps} fps: {m:.4} m of {step:.4}");
            assert!(r < step / 20.0 * 0.35, "{fps} fps: turn {r:.5}");
        }
    }

    #[test]
    fn a_late_step_is_no_jump() {
        // (one step in forty takes a tenth of a second)
        let (m, _) = run(144.0, 12.0, |k| if k % 40 == 39 { 0.1 } else { 0.004 }, bend);
        assert!(m < V / 144.0 * 0.6, "{m:.4} m");
        // and what a stopping car was drawn on by comes back gently
        let stop = |t: f64| vec![Pose { at: DVec3::new((V * t).min(V * 3.0), 0.0, 0.0), turn: Quat::IDENTITY }; 2];
        let (m, _) = run(144.0, 6.0, |k| if k % 10 == 9 { 0.1 } else { 0.004 }, stop);
        assert!(m < V / 144.0 * 1.2, "{m:.4} m");
    }

    #[test]
    fn shown_time_never_goes_back_nor_leaps() {
        let mut c = Playout::default();
        let (mut now, mut was) = (0.0, f64::MIN);
        for k in 0..4000 {
            let dt = 1.0 / 120.0;
            now += dt;
            if k % (2 + (k / 500) % 9) == 0 {
                c.arrived(now, now - 0.02);
            }
            let p = c.step(now, dt);
            if k > 0 {
                assert!(p - was >= dt * (1.0 - HASTE) - 1e-9 && p - was <= dt * (1.0 + HASTE) + 1e-9, "{k}: {}", p - was);
            }
            was = p;
        }
        assert!(now - was < MOST_BACK + 0.05);
        // (the pause: neither does it creep on)
        let p = c.step(now, 0.0);
        assert_eq!(p, c.step(now, 0.0));
    }

    #[test]
    fn put_somewhere_else_it_is_there() {
        let mut car = Track::default();
        let at = |x: f64| [Pose { at: DVec3::new(x, 0.0, 0.0), turn: Quat::IDENTITY }];
        car.push(0.0, &at(0.0), 0.0);
        car.push(0.02, &at(0.3), 0.0);
        car.push(0.04, &at(500.0), 0.03);
        assert_eq!(car.at(0.03).unwrap()[0].at.x, 500.0, "not swept there");
        // (a coach more or less: from anew)
        car.push(0.06, &[at(500.3)[0], at(490.0)[0]], 0.05);
        assert_eq!(car.at(0.05).unwrap().len(), 2);
    }

    #[test]
    fn a_turn_goes_the_short_way() {
        let mut car = Track::default();
        let at = |a: f64| [Pose { at: DVec3::ZERO, turn: yaw(a) }];
        car.push(0.0, &at(3.1), 0.0);
        car.push(0.02, &at(-3.1), 0.0);
        let q = car.at(0.01).unwrap()[0].turn;
        assert!(turned(yaw(std::f64::consts::PI), q).abs() < 1e-3);
        // (drawn on: a little further the same way, not all the way round)
        let q = car.at(0.03).unwrap()[0].turn;
        assert!((0.001..0.05).contains(&turned(yaw(-3.1), q)));
    }

    #[test]
    fn meshes_come_as_often_as_they_are_seen() {
        assert_eq!(mesh_rate(30.0, 100.0, 4, true, true, true), 1);
        assert_eq!(mesh_rate(900.0, 100.0, 4, true, false, true), 4);
        assert_eq!(mesh_rate(900.0, 100.0, 1, true, false, true), 1);
        assert_eq!(mesh_rate(300.0, 100.0, 4, false, false, true), 0, "nobody sees it");
        assert!(mesh_rate(300.0, 100.0, 4, false, false, false) > 0, "it has none yet");
        let mut was = 0;
        for d in 0..600 {
            let r = mesh_rate(d as f32, 100.0, 12, true, false, true);
            assert!(r >= was, "less often the further away");
            was = r;
        }
    }

    #[test]
    fn into_the_picture_at_once_and_no_gap_when_the_rate_changes() {
        let mut d = Due::default();
        let far = 400.0;
        // seen near by for a while, then behind one's back
        for turn in 0..10 {
            assert!(d.ask(7, turn, 20.0, 100.0, 6, true, true));
        }
        for turn in 10..200 {
            assert!(!d.ask(7, turn, far, 100.0, 6, false, false));
        }
        assert!(d.ask(7, 200, far, 100.0, 6, true, false), "back in the picture");
        // near and far by turns: never longer than the slowest rate without
        let mut last = 200;
        for turn in 201..2000 {
            let away = if (turn / 7) % 2 == 0 { 50.0 } else { far };
            if d.ask(7, turn, away, 100.0, 6, true, false) {
                last = turn;
            }
            assert!(turn - last < 6);
        }
        d.keep(|_| false);
        assert!(d.last.is_empty());
    }

    #[test]
    fn a_wheel_stays_on_its_axle_between_two_updates() {
        let hub = Vec3::new(0.7, -1.3, 0.3);
        // (as a script turns it: about the hub, the mesh's own middle being the car's; the right one is mirrored)
        let wheel = |a: f32, up: f32, side: f32| {
            Mat4::from_translation(hub + Vec3::Z * up) * Mat4::from_rotation_x(a) * Mat4::from_translation(-hub) * Mat4::from_scale(Vec3::new(side, 1.0, 1.0))
        };
        for side in [1.0f32, -1.0] {
            for turn in [0.0f32, 0.0005, 0.3, 1.1, 2.2, 3.0, -2.5] {
                let (a, b) = (wheel(0.4, 0.0, side), wheel(0.4 + turn, 0.0, side));
                let mesh_hub = Vec3::new(hub.x * side, hub.y, hub.z);
                for k in [0.0f32, 0.25, 0.5, 0.9, 1.0] {
                    let m = mesh_between(&a, &b, k);
                    assert!((m.transform_point3(mesh_hub) - hub).length() < 2e-3, "turned {turn}, {k} of the way");
                    let p = mesh_hub + Vec3::Y * 0.3;
                    assert!((m.transform_point3(p) - wheel(0.4 + turn * k, 0.0, side).transform_point3(p)).length() < 2e-3);
                }
            }
        }
        // on a bump as well: up and down with it, not elsewhere
        let m = mesh_between(&wheel(0.0, 0.0, 1.0), &wheel(2.0, 0.04, 1.0), 0.5);
        assert!((m.transform_point3(hub) - hub).length() < 0.05);
        // one that is put away (all of it nought) is where it is told
        assert_eq!(mesh_between(&Mat4::ZERO, &Mat4::IDENTITY, 0.5), Mat4::IDENTITY);
    }

    #[test]
    fn who_rides_goes_with_the_vehicle() {
        let (a, b) = (Pose { at: DVec3::new(10.0, 0.0, 0.0), turn: yaw(0.0) }, Pose { at: DVec3::new(20.0, 5.0, 0.0), turn: yaw(std::f64::consts::FRAC_PI_2) });
        let p = carried(&a, &b, DVec3::new(11.0, 0.0, 1.0));
        assert!((p - DVec3::new(20.0, 6.0, 1.0)).length() < 1e-5);
        let v: Vec3 = a.matrix().transform_point3(Vec3::X);
        assert!((v - Vec3::new(11.0, 0.0, 0.0)).length() < 1e-5);
    }
}
