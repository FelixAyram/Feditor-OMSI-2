//! What makes the people on foot somebody: how each walks, waits and answers a horn (`crate::traits`), those who stop for a
//! word, the families, whoever goes to help; and those a vehicle has run down (`ragdoll`). Part of `folk`, near the player
//! only. Without anybody knocked down the falls cost a look into an empty list.

use omsi_sim::collision::Obb;
use omsi_sim::people::pax::Pax;
use omsi_sim::people::pednet::crosses_street;

use super::ragdoll::{Blow, Fallen, Hull, Now, Stage};
use super::*;
use crate::traits::{Traits, between};

/// Bodies worked out at once at the most, all those on the ground with them, and how far from the eye (m): the others go
/// over as they always did.
const FALLING: usize = 6;
const DOWN: usize = 12;
const SEEN_FALL: f64 = 60.0;

/// The crowd (`omsi_sim::crowd`) keeps whoever is on foot this far from a vehicle, theirs and a little (m): nearer than
/// that nobody ever is after its step.
const AT_ARMS: f64 = 0.3;
/// Slower than this (m/s) a vehicle pushes people aside, it does not knock them down.
const KNOCKS: f64 = 2.2;
/// What there is under a bus (m): who lies flat has room there.
const UNDER: f64 = 0.36;
/// The same under a car, and how high its bonnet is.
const UNDER_CAR: f64 = 0.3;
const BONNET: f64 = 0.95;

/// Words over somebody's head (`Event::what` of `SAYS`).
pub const FINE_AGAIN: i32 = 1;
pub const ARE_YOU_WELL: i32 = 2;
pub const ALL_RIGHT_ALL_RIGHT: i32 = 3;
pub const GOOD_DAY: i32 = 4;
pub const HELP_ME: i32 = 5;
pub const RUN_DOWN: i32 = 6;

struct Help {
    who: u32,
    to: u32,
    since: f64,
    there: Option<f64>,
}

struct Chat {
    who: [u32; 2],
    until: f64,
}

struct Family {
    head: u32,
    who: u32,
    /// Beside the head of it, to the right (m).
    side: f64,
}

#[derive(Default)]
pub struct More {
    pub fallen: HashMap<u32, Fallen>,
    helps: Vec<Help>,
    chats: Vec<Chat>,
    families: Vec<Family>,
    /// Who was asked already whether they have a family with them.
    pub(super) alone: std::collections::HashSet<u32>,
    next_look: f64,
    next_family: f64,
    next_word: f64,
    heard: f32,
}

pub(super) fn place_of(sim: &PeopleSim, id: u32) -> Option<usize> {
    sim.people.iter().position(|q| q.id == id)
}

fn heading_to(d: DVec2) -> f64 {
    d.x.atan2(d.y).to_degrees()
}

/// Back to walking: they look for the pavement at once.
pub(super) fn walks_on(q: &mut Person) {
    q.state = State::Standing;
    q.t_state = 4.0;
}

/// The player's vehicle, section by section.
pub fn sections(bus: Option<&PlayerBusView>) -> Vec<Hull> {
    let Some(b) = bus else { return Vec::new() };
    let bb = b.bounding_box.unwrap_or([2.5, 12.0, 3.0, 0.0, 0.0, 1.5]);
    let way = |deg: f64| {
        let h = deg.to_radians();
        (DVec2::new(h.sin(), h.cos()), DVec2::new(h.cos(), -h.sin()))
    };
    let one = |pos: DVec3, deg: f64, half: DVec2, centre: DVec2| {
        let (fwd, right) = way(deg);
        // (somebody hit by a car goes over its bonnet; its whole height was a wall that pushed them on)
        let high = (bb[2] as f64).max(0.6);
        let (under, high) = if half.x > 1.1 { (UNDER, high) } else if half.x > 0.55 && high < 1.9 { (UNDER_CAR, BONNET) } else { (0.0, high) };
        Hull { mid: pos.truncate() + right * centre.x + fwd * centre.y, fwd, half, z0: pos.z + under, z1: pos.z + high, vel: fwd * b.speed as f64 }
    };
    let mut out = vec![one(b.position, b.heading, DVec2::new(bb[0] as f64 * 0.5, bb[1] as f64 * 0.5), DVec2::new(bb[3] as f64, bb[4] as f64))];
    if let Some(c) = &b.cabin {
        out.extend(c.trailers.iter().map(|t| one(t.pos, t.heading, t.half, t.centre)));
    }
    out
}

/// What it weighs (t), by its size: only whether it is a bus, a car or two wheels counts.
fn weighs(parts: &[Hull]) -> f64 {
    let area: f64 = parts.iter().map(|p| p.half.x * p.half.y * 4.0).sum();
    if area > 14.0 { 12.0 } else if parts.first().is_some_and(|p| p.half.x < 0.55) { 0.2 } else { 1.4 }
}

/// Which side of `b` somebody at `p` comes out at, and how far; none: it does not touch them.
fn out_of(b: &Hull, p: DVec3) -> Option<(DVec2, f64)> {
    let right = DVec2::new(b.fwd.y, -b.fwd.x);
    let d = p.truncate() - b.mid;
    let (x, y) = (d.dot(right), d.dot(b.fwd));
    let (gx, gy) = (b.half.x + 0.22 - x.abs(), b.half.y + 0.22 - y.abs());
    (gx > 0.0 && gy > 0.0 && (p.z - b.z0).abs() < 2.2).then(|| if gx < gy { (right * x.signum(), gx) } else { (b.fwd * y.signum(), gy) })
}

/// The same for a vehicle on the move, `dt` seconds after the people were where they are: whom its front (its back, going
/// backwards) has reached goes that way, however far it came in the step.
fn runs_into(b: &Hull, p: DVec3, dt: f64) -> Option<(DVec2, f64)> {
    let v = b.vel.dot(b.fwd);
    let d = p.truncate() - b.mid;
    let ahead = d.dot(b.fwd) * v.signum() - b.half.y;
    let before = v.abs() >= KNOCKS && d.dot(DVec2::new(b.fwd.y, -b.fwd.x)).abs() < b.half.x + 0.1 && (p.z - b.z0).abs() < 2.2;
    if before && ahead < AT_ARMS && ahead + v.abs() * dt * 1.5 > -0.05 {
        return Some((b.fwd * v.signum(), (0.22 - ahead).max(0.0)));
    }
    out_of(b, p)
}

/// The box of something that does not move.
fn wall(o: &Obb) -> Hull {
    Hull { mid: o.center, fwd: DVec2::new(o.heading.sin(), o.heading.cos()), half: o.half, z0: o.z0, z1: o.z1, vel: o.velocity }
}

/// How far (rad) they turn the head to see `to`, and never further than a neck does.
pub fn glance(heading: f64, from: DVec3, to: DVec3) -> f32 {
    let d = (to - from).truncate();
    if d.length_squared() < 0.04 {
        return 0.0;
    }
    let a = (heading_to(d) - heading + 180.0).rem_euclid(360.0) - 180.0;
    // (behind them: they do not wring their neck)
    if a.abs() > 130.0 { 0.0 } else { a.to_radians().clamp(-1.1, 1.1) as f32 }
}

/// What somebody who waits does with their hands at `time`: 1 looks at the watch, 2 at the phone; and how far into it
/// they are (0..1). Always the same for the same person and moment: nothing is kept.
pub fn idles(id: u32, t: &Traits, time: f64) -> (u8, f32) {
    const EACH: f64 = 9.0;
    let at = time + id as f64 * 1.73;
    let (turn, into) = ((at / EACH).floor(), at.rem_euclid(EACH) as f32);
    let r = dice(id as u64 ^ ((turn as i64 as u64) << 20), 520);
    let (what, long) = if r < 0.06 + 0.3 * t.hurry * t.hurry {
        (1, 2.6)
    } else if r > 0.72 + 0.25 * t.attention {
        (2, EACH as f32)
    } else {
        return (0, 0.0);
    };
    (what, (into * 2.5).min((long - into) * 2.5).clamp(0.0, 1.0))
}

impl More {
    pub(super) fn helps(&self, id: u32) -> bool {
        self.helps.iter().any(|h| h.who == id)
    }
}

impl Folk {
    /// Everything a body can run into: the player's vehicle, the traffic and what is parked. Nothing while nobody is down.
    pub(super) fn around(&self, world: &dyn World, t: Option<&OoTraffic>, mine: &[Hull]) -> Vec<Hull> {
        let mut at: Vec<DVec3> = self.more.fallen.values().map(|f| f.place()).collect();
        at.extend(self.lives.values().filter_map(|l| l.body.map(|b| b.pos)));
        if at.is_empty() {
            return Vec::new();
        }
        let near = |mid: DVec2, long: f64, z: f64| at.iter().any(|a| (a.truncate() - mid).length() < long + 6.0 && (a.z - z).abs() < 5.0);
        let mut out = mine.to_vec();
        if let Some(t) = t {
            for f in t.sim.footprints() {
                if near(f.center, f.half_len, f.z) {
                    // (somebody thrown up lands on a bonnet; before a bus's front there is nothing to land on)
                    let (z0, high) = if f.half_w > 1.1 { (UNDER, 3.0) } else { (UNDER_CAR, BONNET) };
                    out.push(Hull { mid: f.center, fwd: f.fwd, half: DVec2::new(f.half_w, f.half_len), z0: f.z + z0, z1: f.z + high, vel: f.fwd * f.speed as f64 });
                }
            }
        }
        // (the open doors of the cars are among these: `people`)
        out.extend(world.parked_boxes().iter().filter(|o| near(o.center, o.half.length(), o.z0)).map(wall));
        out
    }

    /// Whom the traffic has run down since the last step.
    /// Before the people's own step, as `run_into`: it moves whoever a fast car has reached further than they are looked for.
    pub fn struck(&mut self, sim: &mut PeopleSim, t: &mut OoTraffic, own: u32) {
        for s in std::mem::take(&mut t.strikes) {
            let who = (0..sim.people.len())
                .filter(|&i| matches!(sim.people[i].place, Place::Ground) && sim.people[i].puppet.is_none() && !sim.people[i].remote && !matches!(sim.people[i].state, State::Boarding(_)))
                .map(|i| ((sim.people[i].position - s.at).length(), i))
                .filter(|w| w.0 < 0.6)
                .min_by(|a, b| a.0.total_cmp(&b.0));
            let Some((_, i)) = who else { continue };
            let (id, age) = (sim.people[i].id, sim.people[i].age);
            if self.more.fallen.contains_key(&id) || self.lives.get(&id).is_some_and(|l| l.body.is_some()) {
                continue; // (they lie there: `Fallen` feels the vehicle itself)
            }
            let share = self.share;
            let mut l = self.lives.remove(&id).unwrap_or_else(|| Life::new(kind_of(id, age, share)));
            l.seen = self.turn;
            self.knock(sim, &mut l, i, Blow { dir: s.dir, speed: s.speed as f64, mass: s.mass as f64 }, false, DVec3::ZERO);
            self.lives.insert(id, l);
            self.own_hit |= id == own;
            if self.me.on || sim.eye.is_some_and(|e| (e.pos - s.at).length() < 40.0) {
                self.say(SAYS, id, RUN_DOWN, s.speed * 3.6, "");
            }
        }
    }

    /// Person `i` goes over, `clear` of what hit them.
    fn knock(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, blow: Blow, mine: bool, clear: DVec3) {
        let (id, now) = (sim.people[i].id, sim.time);
        sim.release(i);
        l.wait = Wait::No;
        let at = sim.people[i].position + clear;
        let close = sim.eye.is_none_or(|e| (e.pos - at).length() < SEEN_FALL);
        let room = self.more.fallen.len() < DOWN && self.more.fallen.values().filter(|f| f.moves()).count() < FALLING;
        if close && room && !matches!(l.kind, Kind::Chair | Kind::Pram | Kind::Baby) {
            let q = &sim.people[i];
            let bones = omsi_sim::human::slots_from_omsi(&q.anim.bones(&q.ty.omsi));
            if bones.iter().all(|b| b.is_finite()) {
                let turn = Quat::from_rotation_z((-q.heading).to_radians() as f32);
                let mut f = Fallen::new(&q.ty.rig, &bones, at, turn, q.vel, blow, dice(id as u64, 517));
                f.mine = mine;
                self.more.fallen.insert(id, f);
            }
        }
        if !self.more.fallen.contains_key(&id) {
            let v = blow.speed;
            let up = (1.0 + 0.16 * v).min(3.6);
            let r = dice(id as u64, (now * 10.0) as u64) as f64 - 0.5;
            let vel = blow.dir * v * 0.85 + DVec2::new(blow.dir.y, -blow.dir.x) * r * 2.0;
            l.body = Some(Body { pos: at + DVec3::Z * 0.05, vel: vel.clamp_length_max(14.0).extend(up), axis: vel.normalize_or(blow.dir), angle: 0.0, spin: 1.5 + v * 0.22, lies: 0.0, up: 0.0, stay: 2.5 + 3.0 * dice(id as u64, 517), mine });
        }
        sim.people[i].state = State::Idle;
        sim.people[i].vel = DVec2::ZERO;
        // whoever sees it turns round
        for q in &sim.people {
            if q.id == id || (q.position - at).length_squared() > 18.0 * 18.0 {
                continue;
            }
            if let Some(o) = self.lives.get_mut(&q.id) {
                o.gaze = Some((at, now + between(2.0, 8.0, Traits::person(q.id).attention) as f64));
            }
        }
    }

    /// Those on the ground, one step on. True: person `i` is one of them.
    pub(super) fn falls(&mut self, sim: &mut PeopleSim, world: &dyn World, l: &mut Life, i: usize, around: &[Hull], dt: f32) -> bool {
        let id = sim.people[i].id;
        if let Some(b) = l.body {
            self.tumbles_on(sim, world, l, i, b, around, dt);
            return true;
        }
        let Some(mut f) = self.more.fallen.remove(&id) else { return false };
        let ty = sim.people[i].ty.clone();
        let at = f.place();
        let mut near: Vec<Hull> = around.iter().filter(|b| (b.mid - at.truncate()).length() < b.half.length() + 3.0 && (b.z0 - at.z).abs() < 4.0).copied().collect();
        if f.moves() {
            // (walls, posts and shelters; not the box of what they stood in or on)
            let here = Obb::from_box([5.0, 5.0, 2.0, 0.0, 0.0, 1.0], at, 0.0);
            near.extend(world.collision().obstacles_near(&here).iter().map(wall).filter(|h| h.z1 > at.z + 0.2 && !h.holds(at + DVec3::Z * 0.9, 0.0)));
        }
        let ground = |x: f64, y: f64, was: f64| world.walk_height_near(x, y, was).unwrap_or(was);
        let now = f.step(&ty.rig, dt, &ground, &near);
        let p = &mut sim.people[i];
        (p.vel, p.state, p.t_state, p.stuck) = (DVec2::ZERO, State::Idle, 0.0, 0.0);
        p.position = f.place();
        match now {
            Now::Up => {
                (p.position, p.heading) = (f.feet(&ty.rig), f.heading());
                walks_on(p);
                if f.mine {
                    self.say(ANGRY, id, 0, 0.0, "");
                } else if f.helped {
                    self.say(SAYS, id, FINE_AGAIN, 0.0, "");
                }
                return true;
            }
            Now::NeedsHelp => self.say(SAYS, id, HELP_ME, f.kmh, ""),
            _ => {}
        }
        if f.stage != Stage::Falls {
            p.heading = f.heading();
        }
        self.more.fallen.insert(id, f);
        true
    }

    /// Who is drawn as a body: where, how it is turned, and the limbs for a skin of their own.
    pub fn lies(&self, q: &Person) -> Option<(DVec3, Quat)> {
        self.more.fallen.get(&q.id).map(|f| f.shape(&q.ty.rig).root(&q.ty.rig))
    }
    pub fn limbs(&self, q: &Person, stands: &Bones) -> Option<Bones> {
        self.more.fallen.get(&q.id).map(|f| f.bones(&q.ty.rig, stands))
    }

    /// The fall as it was before (`tumbles`), against whatever comes.
    fn tumbles_on(&mut self, sim: &mut PeopleSim, world: &dyn World, l: &mut Life, i: usize, mut q: Body, around: &[Hull], dt: f32) {
        self.tumbles(sim, world, i, &mut q, dt);
        if q.up <= 0.0 {
            for b in around {
                if q.angle > 1.2 && b.z0 - q.pos.z > 0.25 {
                    continue; // (flat on the ground: it goes over them)
                }
                let Some((n, g)) = out_of(b, q.pos) else { continue };
                q.pos += (n * g).extend(0.0);
                let (push, is) = (b.vel.dot(n).max(0.0), q.vel.truncate().dot(n));
                if is < push {
                    q.vel += (n * (push - is)).extend(0.0);
                }
                if b.vel.length() > 0.3 {
                    q.lies = 0.0;
                }
            }
        }
        sim.people[i].position = q.pos;
        if q.up > 1.8 {
            l.body = None;
            sim.people[i].state = State::Standing;
            sim.people[i].t_state = 0.0;
            if q.mine {
                self.say(ANGRY, sim.people[i].id, 0, 0.0, "");
            }
        } else {
            l.body = Some(q);
        }
    }

    /// The player's vehicle, all its sections, and the people on the road. Before the people's own step, the vehicle where it
    /// is now and they where the last one left them: in it the crowd puts everybody clear of the vehicle, and looked for
    /// afterwards nobody was ever hit: it pushed them along before it. `own`: the customer (`fares`).
    pub fn run_into(&mut self, sim: &mut PeopleSim, bus: Option<&PlayerBusView>, dt: f32, own: u32) {
        if dt <= 0.0 || bus.is_none_or(|b| b.speed.abs() < 0.4) {
            return;
        }
        let parts = sections(bus);
        for i in 0..sim.people.len() {
            let q = &sim.people[i];
            if q.puppet.is_some() || q.remote || !matches!(q.place, Place::Ground) || matches!(q.state, State::Boarding(_)) {
                continue;
            }
            if matches!(q.state, State::Pax(ref p) if matches!(p.task, Task::WalkingToBus)) {
                continue;
            }
            let (id, age, at) = (q.id, q.age, q.position);
            let Some((b, n, g)) = parts.iter().find_map(|b| runs_into(b, at, dt as f64).map(|(n, g)| (*b, n, g))) else { continue };
            if self.more.fallen.contains_key(&id) || self.lives.get(&id).is_some_and(|l| l.body.is_some()) {
                continue; // (they lie there: `Fallen` feels the vehicle itself)
            }
            let kind = if id == own { Kind::Plain } else { kind_of(id, age, self.share) };
            let mut l = self.lives.remove(&id).unwrap_or_else(|| Life::new(kind));
            l.seen = self.turn;
            self.meets(sim, &mut l, i, &parts, (b, n, g));
            self.own_hit |= id == own && (l.body.is_some() || self.more.fallen.contains_key(&id));
            self.lives.insert(id, l);
        }
    }

    /// Person `i` and section `b` of `parts`, that puts them out at `n`, `g` further.
    fn meets(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, parts: &[Hull], (b, n, g): (Hull, DVec2, f64)) {
        let (at, v) = (sim.people[i].position, b.vel.length());
        // (whoever stands at a stop and is brushed by a side that slides past only steps back)
        if b.vel.dot(n) < KNOCKS {
            l.brace = 0.9;
            let to = at + (n * (g + 0.05)).extend(0.0);
            sim.people[i].position = to;
            sim.people[i].heading = heading_to(-n);
            if let Some(p) = sim.pax_mut(i) {
                p.pos = to;
            }
            return;
        }
        let blow = Blow { dir: (b.vel * 0.85 + n * 0.8).normalize_or(n), speed: v, mass: weighs(parts) };
        self.knock(sim, l, i, blow, true, (n * g).extend(0.0));
        self.say(HIT, sim.people[i].id, 0, v as f32 * 3.6, "");
    }

    /// How somebody walks, once: brisk or slow as they are.
    pub(super) fn gait(&self, sim: &mut PeopleSim, l: &mut Life, i: usize) {
        if std::mem::replace(&mut l.paced, true) {
            return;
        }
        let q = &mut sim.people[i];
        let k = between(0.86, 1.2, Traits::person(q.id).aged(q.age).hurry);
        match &mut q.state {
            State::Strolling(_) => q.pace *= k as f64,
            State::Pax(p) => p.walk_speed *= k,
            _ => l.paced = false,
        }
    }

    /// Where the head is turned.
    pub(super) fn eyes(&self, sim: &PeopleSim, l: &mut Life, i: usize, dt: f32) {
        if l.gaze.is_some_and(|g| g.1 < sim.time) {
            l.gaze = None;
        }
        if l.gaze.is_none() && l.turned == 0.0 {
            return;
        }
        let q = &sim.people[i];
        let want = l.gaze.map_or(0.0, |g| glance(q.heading, q.position, g.0));
        l.turned += (want - l.turned) * (dt / 0.22).min(1.0);
        if want == 0.0 && l.turned.abs() < 0.01 {
            l.turned = 0.0;
        }
    }

    /// What the people do with one another, after everybody's own.
    pub(super) fn together(&mut self, sim: &mut PeopleSim, world: &dyn World, t: Option<&OoTraffic>) {
        self.horns(sim, t);
        self.helping(sim, t);
        self.chatting(sim, t);
        self.families(sim, world);
        self.doorways(sim);
        let lives = &self.lives;
        self.more.fallen.retain(|id, _| lives.contains_key(id));
        self.more.alone.retain(|id| lives.contains_key(id));
    }

    /// Who hears a horn looks; who is in no mood says so.
    fn horns(&mut self, sim: &PeopleSim, t: Option<&OoTraffic>) {
        let Some(t) = t else { return };
        let last = self.more.heard;
        let news: Vec<(DVec2, f32)> = t.sim.heard.iter().filter(|h| h.1 > last || h.1 + 60.0 < last).copied().collect();
        if news.is_empty() {
            return;
        }
        self.more.heard = news.iter().map(|h| h.1).fold(f32::MIN, f32::max);
        for (at, _) in news {
            for q in &sim.people {
                let d = (q.position.truncate() - at).length();
                if d > 24.0 || !matches!(q.place, Place::Ground) {
                    continue;
                }
                let t = Traits::person(q.id).aged(q.age);
                let Some(l) = self.lives.get_mut(&q.id) else { continue };
                if t.attention < 0.2 && d > 6.0 {
                    continue; // (the head elsewhere)
                }
                l.gaze = Some((at.extend(q.position.z), sim.time + between(0.9, 3.2, t.attention) as f64));
                if d < 14.0 && t.patience < 0.4 && t.kindness < 0.5 && sim.time > self.more.next_word {
                    self.more.next_word = sim.time + 25.0;
                    let id = q.id;
                    self.say(SAYS, id, ALL_RIGHT_ALL_RIGHT, 0.0, "");
                }
            }
        }
    }

    /// Whoever cannot get up alone is helped by somebody kind who walks by.
    fn helping(&mut self, sim: &mut PeopleSim, t: Option<&OoTraffic>) {
        if self.more.fallen.is_empty() && self.more.helps.is_empty() {
            return;
        }
        let now = sim.time;
        let needy = self.more.fallen.iter().find(|(id, f)| f.stage == Stage::Sits && f.kmh >= 35.0 && !f.helped && !self.more.helps.iter().any(|h| h.to == **id)).map(|(id, f)| (*id, f.place()));
        if let Some((to, at)) = needy {
            let who = (0..sim.people.len())
                .filter(|&i| {
                    let q = &sim.people[i];
                    sim.at_leisure(i)
                        && (q.position - at).length() < 25.0
                        && self.lives.get(&q.id).is_some_and(|l| l.kind == Kind::Plain)
                        && !self.more.helps.iter().any(|h| h.who == q.id)
                        && q.age > 14.0
                        && (Traits::person(q.id).kindness > 0.55 || self.city.is_police(q.id))
                        && !t.is_some_and(|t| crosses_street(&t.sim.net, q.position.truncate(), at.truncate()))
                })
                .min_by(|&a, &b| {
                    // (the police before the others)
                    let far = |i: usize| (sim.people[i].position - at).length() - if self.city.is_police(sim.people[i].id) { 25.0 } else { 0.0 };
                    far(a).total_cmp(&far(b))
                });
            if let Some(i) = who {
                let id = sim.people[i].id;
                self.more.helps.push(Help { who: id, to, since: now, there: None });
                self.say(SAYS, id, ARE_YOU_WELL, 0.0, "");
            }
        }
        let mut helps = std::mem::take(&mut self.more.helps);
        helps.retain_mut(|h| {
            let Some(i) = place_of(sim, h.who) else { return false };
            if self.more.fallen.contains_key(&h.who) || self.lives.get(&h.who).is_some_and(|l| l.body.is_some()) {
                return false; // (now they need help themselves)
            }
            let Some(f) = self.more.fallen.get_mut(&h.to).filter(|f| f.stage != Stage::Falls && now - h.since < 40.0) else {
                walks_on(&mut sim.people[i]);
                return false;
            };
            let to = f.place();
            let q = &mut sim.people[i];
            let d = (to - q.position).truncate();
            if h.there.is_none() && d.length() > 1.05 {
                q.pace = q.pace.max(1.6);
                q.state = State::Leaving { to };
                q.t_state = 0.0;
                if q.stuck > 1.0 {
                    q.ghost = 1.0;
                }
                return true;
            }
            let since = *h.there.get_or_insert(now);
            q.state = State::Idle;
            q.vel = DVec2::ZERO;
            q.heading = heading_to(d);
            if let Some(l) = self.lives.get_mut(&h.who) {
                l.stoops = 0.3;
            }
            f.helped |= now - since > 2.2;
            true
        });
        self.more.helps = helps;
    }

    /// Two who wait side by side say a word or two; two who meet on the pavement now and then stop for one.
    fn chatting(&mut self, sim: &mut PeopleSim, t: Option<&OoTraffic>) {
        let now = sim.time;
        let fallen = &self.more.fallen;
        let lives = &self.lives;
        self.more.chats.retain(|c| {
            let at: Vec<usize> = c.who.iter().filter_map(|id| place_of(sim, *id)).collect();
            let hurt = c.who.iter().any(|id| fallen.contains_key(id) || lives.get(id).is_some_and(|l| l.body.is_some()));
            if at.len() == 2 && now < c.until && !hurt {
                return true;
            }
            for i in at {
                if matches!(sim.people[i].state, State::Idle) && !fallen.contains_key(&sim.people[i].id) {
                    walks_on(&mut sim.people[i]);
                }
            }
            false
        });
        if now < self.more.next_look {
            return;
        }
        self.more.next_look = now + 1.0;
        let Some(eye) = sim.eye.map(|e| e.pos) else { return };
        let free = |i: usize| {
            let q = &sim.people[i];
            (q.position - eye).length() < 45.0 && q.age > 12.0 && self.lives.get(&q.id).is_some_and(|l| l.kind != Kind::Chair && l.gaze.is_none() && l.wait == Wait::No && l.body.is_none()) && !fallen.contains_key(&q.id)
        };
        let waits: Vec<usize> = (0..sim.people.len()).filter(|&i| matches!(&sim.people[i].state, State::Pax(p) if p.task == Task::WaitingForBus) && sim.people[i].vel.length() < 0.1 && free(i)).take(40).collect();
        let mut pairs = Vec::new();
        for (k, &i) in waits.iter().enumerate() {
            for &j in &waits[k + 1..] {
                let (a, b) = (&sim.people[i], &sim.people[j]);
                if (a.position - b.position).length() < 1.7 && Traits::person(a.id).kindness + Traits::person(b.id).kindness > 0.8 && dice(a.id as u64 ^ (b.id as u64) << 24, now as u64) < 0.06 {
                    pairs.push((i, j, 5.0 + 12.0 * dice(a.id as u64, now as u64) as f64));
                }
            }
        }
        // (on a pavement known to cross nothing)
        let safe = |q: &Person| {
            let State::Strolling(w) = &q.state else { return false };
            let Some(l) = w.legs.get(w.leg) else { return false };
            let (Some(t), Some(ped)) = (t, &sim.ped) else { return false };
            w.held <= 0.0 && t.sim.net.lanes.get(l.lane).is_some_and(|n| n.traffic_light.is_none()) && ped.crossings.get(&l.lane).is_some_and(|c| c.is_empty())
        };
        let mut meet = None;
        if self.more.chats.len() < 4 {
            let out: Vec<usize> = (0..sim.people.len()).filter(|&i| sim.at_leisure(i) && sim.people[i].vel.length() > 0.4 && free(i) && safe(&sim.people[i])).take(60).collect();
            'all: for (k, &i) in out.iter().enumerate() {
                for &j in &out[k + 1..] {
                    let (a, b) = (&sim.people[i], &sim.people[j]);
                    let calm = Traits::person(a.id).hurry.max(Traits::person(b.id).hurry) < 0.65;
                    if calm && a.vel.dot(b.vel) < 0.0 && (a.position - b.position).length() < 2.4 && dice(a.id as u64 ^ (b.id as u64) << 24, 531) < 0.12 {
                        meet = Some((i, j));
                        break 'all;
                    }
                }
            }
        }
        let (at, id) = (|i: usize| sim.people[i].position, |i: usize| sim.people[i].id);
        let looks: Vec<(u32, DVec3, f64)> = pairs.iter().flat_map(|&(i, j, s)| [(id(i), at(j), now + s), (id(j), at(i), now + s)]).collect();
        for (id, to, until) in looks {
            if let Some(l) = self.lives.get_mut(&id) {
                l.gaze = Some((to, until));
                l.talks = until;
            }
        }
        if let Some((i, j)) = meet {
            let until = now + 9.0 + 18.0 * dice(sim.people[i].id as u64, now as u64) as f64;
            for (a, b) in [(i, j), (j, i)] {
                let to = sim.people[b].position;
                let q = &mut sim.people[a];
                (q.state, q.vel, q.heading) = (State::Idle, DVec2::ZERO, heading_to((to - q.position).truncate()));
                if let Some(l) = self.lives.get_mut(&q.id) {
                    l.gaze = Some((to, until));
                    l.talks = until;
                }
            }
            self.more.chats.push(Chat { who: [sim.people[i].id, sim.people[j].id], until });
        }
    }

    /// Some who walk have somebody with them: side by side along the pavement, to the stop, and in together.
    fn families(&mut self, sim: &mut PeopleSim, world: &dyn World) {
        let now = sim.time;
        if now >= self.more.next_family && self.more.families.len() < 6 {
            self.more.next_family = now + 2.0;
            let Some(eye) = sim.eye.map(|e| e.pos) else { return };
            let head = (0..sim.people.len()).find(|&i| {
                let q = &sim.people[i];
                sim.at_leisure(i) && (20.0..62.0).contains(&q.age) && (30.0..95.0).contains(&(q.position - eye).length()) && !sim.seen(q.position) && !self.more.alone.contains(&q.id) && self.lives.get(&q.id).is_some_and(|l| matches!(l.kind, Kind::Plain | Kind::Pram))
            });
            if let Some(i) = head {
                let (id, at, h, pace) = (sim.people[i].id, sim.people[i].position, sim.people[i].heading, sim.people[i].pace);
                self.more.alone.insert(id);
                if pace < 1.5 && dice(id as u64, 530) < 0.22 {
                    let young: Vec<usize> = (0..sim.pool_types.min(sim.types.len())).filter(|&k| sim.types[k].def.age.is_some_and(|a| (5..16).contains(&a))).collect();
                    let right = DVec2::new(h.to_radians().cos(), -h.to_radians().sin());
                    for (n, side) in [0.7, -0.7].into_iter().enumerate() {
                        if n == 1 && dice(id as u64, 532) > 0.35 || !sim.pool_room() {
                            break;
                        }
                        let kind = young.get((dice(id as u64, 533 + n as u64) * young.len() as f32) as usize).copied();
                        let to = at + (right * side).extend(0.0);
                        if let Some(k) = sim.spawn_as(world, to, h, State::Leaving { to }, kind) {
                            let who = sim.people[k].id;
                            sim.people[k].pace = pace;
                            self.more.alone.insert(who);
                            self.more.families.push(Family { head: id, who, side });
                        }
                    }
                }
            }
        }
        if self.more.families.is_empty() {
            return;
        }
        let mut families = std::mem::take(&mut self.more.families);
        families.retain(|f| {
            let Some(i) = place_of(sim, f.who) else { return false };
            if self.more.fallen.contains_key(&f.who) || self.lives.get(&f.who).is_some_and(|l| l.body.is_some()) {
                return true;
            }
            if !matches!(sim.people[i].state, State::Leaving { .. } | State::Standing | State::Idle) {
                return false; // (they wait for the bus themselves)
            }
            let head = place_of(sim, f.head).map(|j| &sim.people[j]).filter(|q| matches!(q.place, Place::Ground) && !matches!(q.state, State::Boarding(_)));
            let Some(head) = head.filter(|q| (q.position - sim.people[i].position).length() < 30.0) else {
                walks_on(&mut sim.people[i]);
                return false;
            };
            let (at, vel, h, pace) = (head.position, head.vel, head.heading, head.pace);
            if let State::Pax(p) = &head.state {
                let (stop, dest, line) = (p.stop, p.dest.clone(), p.line);
                let Some((stop, k)) = stop.and_then(|s| sim.take_spot(s).map(|k| (s, k))) else {
                    walks_on(&mut sim.people[i]);
                    return false;
                };
                let late = sim.rand_f();
                let q = &mut sim.people[i];
                let mut pax = Pax::new((q.pace as f32).clamp(0.9, 1.4), late);
                (pax.stop, pax.spot, pax.dest, pax.line) = (Some(stop), Some(k), dest, line);
                (pax.pos, pax.yaw) = (q.position, q.heading.to_radians());
                q.state = State::Pax(Box::new(pax));
                sim.set_task(i, Task::WalkingToBusstop, &[], &hashbrown::HashMap::new(), world);
                return false;
            }
            let r = h.to_radians();
            let (fwd, right) = (DVec2::new(r.sin(), r.cos()), DVec2::new(r.cos(), -r.sin()));
            let to = at + (right * f.side - fwd * 0.2 + vel * 0.6).extend(0.0);
            let q = &mut sim.people[i];
            let d = (to - q.position).truncate().length();
            if d < 0.4 && vel.length() < 0.1 {
                (q.state, q.vel, q.heading) = (State::Idle, DVec2::ZERO, h);
            } else {
                q.state = State::Leaving { to };
                q.pace = (pace * if d > 1.6 { 1.35 } else { 1.05 }).clamp(0.7, 2.1);
                if q.stuck > 1.5 {
                    q.ghost = 1.0;
                }
            }
            q.t_state = 0.0;
            true
        });
        self.more.families = families;
    }

    /// Before the open doors of the player's bus nobody stands who does not get on: they make room for those who get off.
    fn doorways(&mut self, sim: &mut PeopleSim) {
        let buses = sim.last_buses.clone();
        let Some(b) = buses.iter().find(|b| b.id == BusId::Player).filter(|b| b.speed.abs() < 0.3) else { return };
        let open = |list: &[bool], k: usize| list.get(k).copied().unwrap_or(false);
        let doors = b.cabin.entries.iter().enumerate().filter(|(k, _)| open(&b.entry_open, *k)).chain(b.cabin.exits.iter().enumerate().filter(|(k, _)| open(&b.exit_open, *k)));
        let at: Vec<(DVec3, DVec3)> = doors.map(|(_, d)| (b.world(d.inside), b.world(d.wait))).collect();
        if at.is_empty() {
            return;
        }
        let dt = self.dt;
        for q in &mut sim.people {
            let State::Pax(p) = &mut q.state else { continue };
            if p.task != Task::WaitingForBus || !matches!(q.place, Place::Ground) {
                continue;
            }
            for (inside, wait) in &at {
                let out = (*wait - *inside).truncate().normalize_or_zero();
                let (d, along) = ((q.position - *inside).truncate(), DVec2::new(out.y, -out.x));
                let (far, side) = (d.dot(out), d.dot(along));
                if out != DVec2::ZERO && (0.0..2.2).contains(&far) && side.abs() < 0.85 && (q.position.z - wait.z).abs() < 1.5 {
                    let step = along * (if side < 0.0 { -0.9 } else { 0.9 } * dt as f64);
                    q.position += step.extend(0.0);
                    (p.pos.x, p.pos.y) = (q.position.x, q.position.y);
                    break;
                }
            }
        }
    }

    /// Somebody gets in: the friendly ones greet the driver.
    pub(super) fn greets(&mut self, sim: &PeopleSim, i: usize) {
        let id = sim.people[i].id;
        if sim.time > self.more.next_word && Traits::person(id).kindness > 0.55 && dice(id as u64, 534) < 0.45 {
            self.more.next_word = sim.time + 14.0;
            self.say(SAYS, id, GOOD_DAY, 0.0, "");
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_glance_goes_the_short_way_and_never_behind() {
        let o = DVec3::ZERO;
        assert!((glance(0.0, o, DVec3::X) - 1.1).abs() < 1e-6, "to the right, as far as the neck goes");
        assert!((glance(350.0, o, DVec3::new(0.0, 5.0, 0.0)) - 10f32.to_radians()).abs() < 1e-5, "over north");
        assert_eq!(glance(0.0, o, -DVec3::Y), 0.0);
        assert_eq!(glance(0.0, o, o), 0.0);
    }

    #[test]
    fn who_is_late_looks_at_the_watch_and_hands_come_and_go_gently() {
        let late = Traits { hurry: 1.0, ..Default::default() };
        let calm = Traits { hurry: 0.0, ..Default::default() };
        let often = |t: &Traits| (0..4000).filter(|&k| idles(k % 40, t, k as f64 * 9.0 + 1.0).0 == 1).count();
        assert!(often(&late) > often(&calm) * 2);
        for id in 0..30 {
            let mut was = idles(id, &late, 0.0);
            for k in 1..6000 {
                let is = idles(id, &late, k as f64 / 60.0);
                assert!(is.0 != was.0 || (is.1 - was.1).abs() < 0.06, "{is:?} after {was:?}");
                assert!(is.0 == was.0 || (is.1.max(was.1) < 0.06), "changes with the hands down: {is:?} after {was:?}");
                was = is;
            }
        }
    }

    /// The crowd keeps everybody clear of a vehicle; its front hits them all the same, at any speed and frame rate.
    #[test]
    fn a_bus_hits_whoever_stands_before_it_though_the_crowd_makes_room() {
        use omsi_sim::crowd::{self, Block, CrowdParams, Walker};
        for kmh in [9.0, 16.0, 30.0, 60.0] {
            for fps in [20.0, 40.0, 60.0, 144.0] {
                for x in [0.0, 0.8, -1.0] {
                    let (v, dt) = (kmh / 3.6, 1.0 / fps);
                    let mut b = Hull { mid: DVec2::ZERO, fwd: DVec2::Y, half: DVec2::new(1.3, 6.45), z0: UNDER, z1: 3.0, vel: DVec2::Y * v };
                    let mut w = [Walker::new(DVec2::new(x, 8.0), 0.28, 0)];
                    let mut hit = None;
                    for _ in 0..(3.0 * fps) as usize {
                        b.mid.y += v * dt;
                        let at = w[0].pos.extend(0.0);
                        if let Some((n, g)) = runs_into(&b, at, dt) {
                            hit = Some((n, at + (n * g).extend(0.0)));
                            break;
                        }
                        let block = Block { center: b.mid, half: b.half, heading: 0.0, vel: b.vel };
                        crowd::step(&mut w, &[block], &CrowdParams::default(), dt);
                    }
                    let Some((n, to)) = hit else { panic!("{kmh} km/h, {fps} a second, {x} m off the middle: pushed along, not hit") };
                    assert!(n == DVec2::Y && to.y > b.mid.y + b.half.y + 0.2, "{kmh} km/h, {fps} a second: {n} {to}");
                }
            }
        }
    }

    #[test]
    fn a_vehicle_only_knocks_down_with_its_front() {
        let b = |v: f64| Hull { mid: DVec2::ZERO, fwd: DVec2::Y, half: DVec2::new(1.3, 6.45), z0: UNDER, z1: 3.0, vel: DVec2::Y * v };
        assert!(runs_into(&b(8.0), DVec3::new(1.58, 6.0, 0.0), 0.017).is_none(), "beside it, as the crowd leaves them");
        assert_eq!(runs_into(&b(8.0), DVec3::new(1.4, 0.0, 0.0), 0.017).unwrap().0, DVec2::X);
        assert!(runs_into(&b(8.0), DVec3::new(0.0, -6.75, 0.0), 0.017).is_none(), "behind it");
        assert_eq!(runs_into(&b(-3.0), DVec3::new(0.0, -6.7, 0.0), 0.017).unwrap().0, -DVec2::Y, "backing up");
        assert!(runs_into(&b(1.0), DVec3::new(0.0, 6.73, 0.0), 0.017).is_none(), "crawling it pushes");
    }

    #[test]
    fn a_vehicle_pushes_out_at_the_nearest_side() {
        let b = Hull { mid: DVec2::ZERO, fwd: DVec2::Y, half: DVec2::new(1.25, 6.0), z0: 0.0, z1: 3.0, vel: DVec2::Y * 8.0 };
        let (n, g) = out_of(&b, DVec3::new(0.2, 6.1, 0.0)).unwrap();
        assert!((n - DVec2::Y).length() < 1e-9 && (g - 0.12).abs() < 1e-9);
        assert!((out_of(&b, DVec3::new(-1.3, 0.0, 0.0)).unwrap().0 + DVec2::X).length() < 1e-9);
        assert!(out_of(&b, DVec3::new(0.0, 6.1, 4.0)).is_none(), "on a bridge over it");
    }
}
