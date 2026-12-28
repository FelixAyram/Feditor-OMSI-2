//! How rough the traffic drives (`FEDITOR_AI_JOLTS`): the change of acceleration a second and that of the
//! steering wheel's turning, every 0.1 s for every car on the road, into the log once a minute.
//! `FEDITOR_AI_ROUGH` has them drive as before 1.38, to compare. Neither set: a look at two flags.

use super::*;
use std::collections::HashMap;
use std::sync::LazyLock;

static LOG: LazyLock<bool> = LazyLock::new(|| std::env::var_os("FEDITOR_AI_JOLTS").is_some());
static ROUGH: LazyLock<bool> = LazyLock::new(|| std::env::var_os("FEDITOR_AI_ROUGH").is_some());

const EVERY: f32 = 0.1;
/// A jolt: this much (m/s³).
const JOLT: f32 = 10.0;
/// A car this young (s) may still be slowed at once before a queue or a red light it was put down at (`AiCar::fresh`,
/// 1.5 s): counted apart, nobody drove that.
const NEW: f32 = 2.0;

#[derive(Clone, Copy)]
struct Was {
    seen: u32,
    v: f32,
    acc: Option<f32>,
    steer: f32,
    turn: Option<f32>,
    /// Seconds since it came on the road.
    age: f32,
}

#[derive(Default)]
pub struct Jolts {
    was: HashMap<u64, Was>,
    look: u32,
    t: f32,
    since: f32,
    acc: Vec<f32>,
    /// Jolts of cars that had just come, not in `acc`.
    new: u32,
    wheel: Vec<f32>,
    /// What the jolts come from: how many, the hardest.
    causes: HashMap<String, (u32, f32)>,
}

fn share(v: &mut [f32], q: f32) -> f32 {
    if v.is_empty() {
        return 0.0;
    }
    let k = ((v.len() - 1) as f32 * q) as usize;
    *v.select_nth_unstable_by(k, |a, b| a.total_cmp(b)).1
}

pub fn before(t: &mut OoTraffic) {
    if *ROUGH {
        for c in &mut t.sim.cars {
            c.state.rough = true;
        }
    }
}

pub fn after(t: &mut OoTraffic, dt: f32) {
    if !*LOG {
        return;
    }
    let j = &mut t.jolts;
    (j.t, j.since) = (j.t + dt, j.since + dt);
    if j.t < EVERY {
        return;
    }
    let span = std::mem::take(&mut j.t);
    j.look += 1;
    for c in &t.sim.cars {
        if c.at_curb() || c.is_rail() {
            continue;
        }
        let (v, steer) = (c.state.speed, c.body.steer);
        let old = j.was.get(&c.id).filter(|w| w.seen + 1 == j.look).copied();
        let (mut acc, mut turn) = (None, None);
        let age = old.map_or(0.0, |w| w.age + span);
        let new = age < NEW || c.fresh > 0.0;
        if let Some(w) = old {
            let (a, r) = ((v - w.v) / span, (steer - w.steer) / span);
            // (standing cars say nothing)
            if v > 0.05 || w.v > 0.05 {
                if let Some(b) = w.acc {
                    let hard = ((a - b) / span).abs();
                    if !new {
                        j.acc.push(hard);
                    } else if hard > JOLT {
                        j.new += 1;
                    }
                    if hard > 50.0 {
                        log::info!("AI_JOLTS spike {hard:.0}: car {} on the road {age:.1} s, {:.1} -> {v:.1} m/s, its body {:.1} ({:.1} m behind, on its way {}, step taken back {}), {}", c.id, w.v, c.state.body.speed, c.state.body.lead, c.state.body.on_way, c.guard.rejected, c.why.0);
                    }
                    if hard > JOLT {
                        let how = if v < 0.3 { "stops" } else if a > b { "eases" } else { "brakes" };
                        let what = if c.off_the_plan() { "by hand" } else if c.rider.is_some() { "rider" } else if c.is_bus() { "bus" } else { "car" };
                        let e = j.causes.entry(format!(
                            "{}{what} {how} {}{}{}",
                            if new { "new " } else { "" },
                            c.why.0,
                            if c.state.emergency { " emergency" } else { "" },
                            if (c.state.body.speed - v).abs() > 0.3 { " body apart" } else { "" }
                        )).or_default();
                        *e = (e.0 + 1, e.1.max(hard));
                    }
                }
                j.wheel.extend(w.turn.map(|b| ((r - b) / span).abs()));
            }
            (acc, turn) = (Some(a), Some(r));
        }
        j.was.insert(c.id, Was { seen: j.look, v, acc, steer, turn, age });
    }
    if j.since >= 60.0 && !j.acc.is_empty() {
        let look = j.look;
        j.was.retain(|_, w| w.seen == look);
        let n = j.acc.len() as f32;
        let mean = j.acc.iter().sum::<f32>() / n;
        let jolts = j.acc.iter().filter(|&&a| a > JOLT).count() as f32 / (n * EVERY / 60.0);
        let (a95, a99, top) = (share(&mut j.acc, 0.95), share(&mut j.acc, 0.99), share(&mut j.acc, 1.0));
        let (w95, w99) = (share(&mut j.wheel, 0.95), share(&mut j.wheel, 0.99));
        log::info!(
            "AI_JOLTS {} {:.0} s, {n:.0} samples: m/s3 mean {mean:.2} p95 {a95:.1} p99 {a99:.1} max {top:.0}, over {JOLT:.0}: {jolts:.2} a car-minute; wheel deg/s2 p95 {w95:.0} p99 {w99:.0}",
            if *ROUGH { "rough" } else { "smooth" },
            j.since
        );
        let mut causes: Vec<_> = j.causes.drain().collect();
        causes.sort_by_key(|c| std::cmp::Reverse(c.1.0));
        let list: Vec<String> = causes.iter().take(10).map(|(k, (n, most))| format!("{n}x {k} (max {most:.0})")).collect();
        log::info!("AI_JOLTS from: {}; {} of cars just come, left out above", list.join("; "), std::mem::take(&mut j.new));
        j.since = 0.0;
        j.acc.clear();
        j.wheel.clear();
    }
}
