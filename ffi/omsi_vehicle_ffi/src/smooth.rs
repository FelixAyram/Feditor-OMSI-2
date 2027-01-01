//! Between the pictures: the people are worked out in steps of their own, 40 to 60 a second and never of the same length,
//! and the screen shows its frames whenever it is ready. Shown as the last step left them they stood for a frame, went two
//! steps in the next, and jerked at any frame rate. Here a clock that runs with the screen, a step or two behind, and
//! what lies between the two pictures round it. Part of `people`.

use glam::{DVec3, Quat};

/// How much of the pictures the clock keeps ahead of it at the least (s), and how much faster or slower it may run to
/// keep it: nobody sees five in a hundred. It slows down more than it hurries: with a full street a step takes a fifth of
/// a second, and a clock that could not wait for it stood still and leapt, half of the frames without a move.
const SPARE: f64 = 0.004;
const BEND: f64 = 0.08;
const WAITS: f64 = 0.35;
/// Past the newest picture it goes on for so long along the last two (s), and waits there; further behind than `LOST` it
/// starts anew.
pub const PAST: f64 = 0.2;
const LOST: f64 = 0.9;

/// The moment (of the simulation's clock) the screen shows.
#[derive(Clone, Copy, Debug, Default)]
pub struct PlayClock {
    at: f64,
    /// the least it lately had ahead of it
    low: f64,
    runs: bool,
}

impl PlayClock {
    /// A frame of `dt` seconds later (0: paused); `newest` is the moment of the newest picture there is.
    pub fn advance(&mut self, dt: f64, newest: f64) -> f64 {
        let dt = if dt.is_finite() { dt.clamp(0.0, 0.25) } else { 0.0 };
        if !self.runs || newest - self.at > LOST || self.at - newest > LOST {
            *self = Self { at: newest - 0.02, low: SPARE, runs: true };
            return self.at;
        }
        if dt > 0.0 {
            self.at = (self.at + dt * (1.0 + ((self.low - SPARE) * 2.5).clamp(-WAITS, BEND))).min((newest + PAST).max(self.at));
            self.low = (self.low + dt * 0.04).min(newest - self.at).max(-PAST - 0.05);
        }
        self.at
    }

    /// The moment shown last: the pictures before the one before it are done with.
    pub fn now(&self) -> f64 {
        self.at
    }
}

/// Which of the moments `times` (rising) lie round `at`, and how far between them it is: 0..1, a little over 1 past the
/// last one.
pub fn between(times: &[f64], at: f64) -> Option<(usize, usize, f64)> {
    let n = times.len();
    if n == 0 {
        return None;
    }
    if n == 1 || at <= times[0] {
        return Some((0, 0, 0.0));
    }
    let b = times.iter().position(|t| *t >= at).unwrap_or(n - 1).max(1);
    let (t0, t1) = (times[b - 1], times[b]);
    let gap = t1 - t0;
    if gap < 1e-6 {
        return Some((b, b, 0.0));
    }
    let most = if b == n - 1 { 1.0 + PAST / gap } else { 1.0 };
    Some((b - 1, b, ((at - t0) / gap).clamp(0.0, most)))
}

/// Is the oldest of `n` pictures of no use any more? `second`: the moment of the one after it, `at`: the one shown last.
pub fn done_with(n: usize, second: Option<f64>, at: f64) -> bool {
    n > 64 || n > 3 && second.is_some_and(|t| t < at)
}

/// Somebody in two pictures `gap` seconds apart, `f` of the way from one to the other. Whoever was put somewhere else
/// between them (faster than anybody is thrown) is where the second one has them.
pub fn blend(a: (DVec3, Quat), b: (DVec3, Quat), f: f64, gap: f64) -> (DVec3, Quat) {
    let d = b.0 - a.0;
    if !d.is_finite() || d.length() > (gap * 25.0).max(0.6) {
        return b;
    }
    let f = if d.length() > 1e-9 { f } else { f.min(1.0) };
    // (a turn is not carried on past the newest picture: it would swing back)
    (a.0 + d * f, a.1.slerp(b.1, f.min(1.0) as f32))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn wobble(k: u32) -> f64 {
        ((k.wrapping_mul(2_654_435_761) >> 16) % 1000) as f64 / 1000.0
    }

    /// The editor's own rhythm: a frame, the steps begun at one frame and shown at the start of the next step, and somebody
    /// who walks 1.4 m/s. Returns the longest and the shortest move of a frame against what it should be.
    fn walk(frame: impl Fn(u32) -> f64, every: u32) -> (f64, f64) {
        let (mut clock, mut pics): (PlayClock, Vec<(f64, DVec3)>) = Default::default();
        let (mut now, mut under_way, mut last) = (0.0, None, None::<f64>);
        let (mut most, mut least) = (0.0f64, f64::MAX);
        for k in 0..3000u32 {
            let dt = frame(k);
            now += dt;
            if k % every == 0 {
                if let Some(t) = under_way.replace(now) {
                    pics.push((t, DVec3::X * (1.4 * t)));
                    if pics.len() > 8 {
                        pics.remove(0);
                    }
                }
            }
            let Some(newest) = pics.last() else { continue };
            let at = clock.advance(dt, newest.0);
            let times: Vec<f64> = pics.iter().map(|p| p.0).collect();
            let (a, b, f) = between(&times, at).unwrap();
            let x = blend((pics[a].1, Quat::IDENTITY), (pics[b].1, Quat::IDENTITY), f, times[b] - times[a]).0.x;
            if let Some(was) = last.replace(x).filter(|_| k > 400) {
                let share = (x - was) / (1.4 * dt);
                (most, least) = (most.max(share), least.min(share));
            }
        }
        (most, least)
    }

    #[test]
    fn a_walk_is_even_whatever_the_frames() {
        for every in [1, 2, 3] {
            let (most, least) = walk(|k| 1.0 / 144.0 + 0.003 * wobble(k), every);
            assert!(most < 1.15 && least > 0.85, "every {every}: {least} to {most}");
        }
        let (most, least) = walk(|k| 1.0 / 60.0 + 0.004 * wobble(k), 1);
        assert!(most < 1.15 && least > 0.85, "{least} to {most}");
    }

    #[test]
    fn a_pause_stands_still_and_a_long_gap_starts_anew() {
        let mut c = PlayClock::default();
        let a = c.advance(0.016, 10.0);
        assert_eq!(c.advance(0.0, 10.0), a);
        assert!(a < 10.0 && a > 9.9);
        let b = c.advance(0.016, 50.0);
        assert!((50.0 - b) < 0.1, "{b}");
    }

    #[test]
    fn put_somewhere_else_is_no_flight() {
        let (a, b) = ((DVec3::ZERO, Quat::IDENTITY), (DVec3::X * 40.0, Quat::IDENTITY));
        assert_eq!(blend(a, b, 0.5, 0.02).0, b.0);
        let b = (DVec3::X * 0.04, Quat::from_rotation_z(1.0));
        let m = blend(a, b, 0.5, 0.02);
        assert!((m.0.x - 0.02).abs() < 1e-9 && (m.1.to_axis_angle().1 - 0.5).abs() < 1e-3);
        assert_eq!(between(&[], 1.0), None);
        assert_eq!(between(&[1.0], 5.0), Some((0, 0, 0.0)));
        assert_eq!(between(&[1.0, 2.0, 3.0], 2.5), Some((1, 2, 0.5)));
        assert!((between(&[1.0, 1.02], 9.0).unwrap().2 - 1.0 - PAST / 0.02).abs() < 1e-6);
    }

    /// Steps of a full street: most of them short, some of a fifth of a second and more, the next one begun when it is done.
    #[test]
    fn slow_steps_do_not_stop_anybody() {
        for (share, long) in [(3u32, 0.1), (20, 0.2), (100, 0.14), (100, 0.22)] {
            let (mut clock, mut pics, mut ready): (PlayClock, Vec<f64>, Option<f64>) = Default::default();
            let (mut now, mut owed, mut busy, mut sim, mut last) = (0.0f64, 0.0f64, 0.0f64, 0.0f64, None::<f64>);
            let (mut still, mut leaps, mut n) = (0, 0, 0);
            for k in 0..6000u32 {
                let dt = 1.0 / 60.0 + 0.003 * wobble(k);
                now += dt;
                owed = (owed + dt).min(0.25);
                if owed >= 0.0155 && now >= busy {
                    if let Some(t) = ready {
                        pics.push(t);
                        while done_with(pics.len(), pics.get(1).copied(), clock.now()) {
                            pics.remove(0);
                        }
                    }
                    sim += owed;
                    owed = 0.0;
                    ready = Some(sim);
                    busy = now + if (wobble(k + 77) * 100.0) < share as f64 { long * (0.5 + wobble(k + 5)) } else { 0.012 };
                }
                let Some(&newest) = pics.last() else { continue };
                let (a, b, f) = between(&pics, clock.advance(dt, newest)).unwrap();
                let x = pics[a] + (pics[b] - pics[a]) * f;
                if let Some(was) = last.replace(x).filter(|_| k > 400) {
                    let v = (x - was) / dt;
                    n += 1;
                    still += (v < 0.2) as i32;
                    leaps += (v > 2.0) as i32;
                }
            }
            assert!(still * 200 < n && leaps * 200 < n, "{share} in a hundred of {long} s: {still} still, {leaps} leaps of {n}");
        }
    }
}
