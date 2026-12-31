//! What the people do beside openOMSI's own passengers and strollers: those in a wheelchair, with a pram, a baby or a
//! white cane; how the riders of the player's vehicle sway, hold on and fall over; the questions they put to the driver;
//! who gives up a seat to whom; and whoever the player's vehicle runs into. Only near the player, and only what is needed
//! there: nobody else's floor is felt. Part of `people`; one step after openOMSI's own.

use std::collections::HashMap;

use glam::{Affine3A, DVec2, DVec3, Mat4, Quat, Vec2, Vec3};
use omsi_sim::ai_traffic::curb::dice;
use omsi_sim::human::{Rig, SLOTS};
use omsi_sim::people::cabin::BusNow;
use omsi_sim::people::car_doors::{Boarding, door};
use omsi_sim::people::pax::{TICKET_NONE, Task};
use omsi_sim::people::{BusId, PeopleSim, Person, Place, PlayerBusView, State, World};

use super::OoTraffic;

#[path = "folk_life.rs"]
pub mod life;
#[path = "ragdoll.rs"]
mod ragdoll;
use crate::traits::{Traits, between};

type Bones = [Affine3A; SLOTS];

#[derive(Clone, Copy, Debug, PartialEq, Eq, Default)]
pub enum Kind {
    #[default]
    Plain,
    Chair,
    Pram,
    Baby,
    Blind,
    Broad,
}

impl Kind {
    /// What is drawn with them (`OoPerson::prop`).
    pub fn prop(self) -> i32 {
        match self {
            Kind::Chair => 1,
            Kind::Pram => 2,
            Kind::Baby => 3,
            Kind::Blind => 4,
            _ => 0,
        }
    }
}

/// Who somebody is, always the same for the same person: `share` (0..1) of them have one of these.
pub fn kind_of(id: u32, age: f32, share: f32) -> Kind {
    if age < 14.0 || dice(id as u64, 501) >= share {
        return Kind::Plain;
    }
    let d = dice(id as u64, 502);
    let parent = (18.0..58.0).contains(&age);
    match d {
        d if d < 0.27 => Kind::Chair,
        d if d < 0.45 && parent => Kind::Pram,
        d if d < 0.58 && parent => Kind::Baby,
        d if d < 0.72 => Kind::Blind,
        _ => Kind::Broad,
    }
}

/// Who is to have a seat before the others.
fn first(kind: Kind, age: f32) -> bool {
    age >= 65.0 || age < 10.0 || matches!(kind, Kind::Baby | Kind::Blind | Kind::Broad)
}

/// What they ask the driver.
pub const GOES_TO: i32 = 1;
pub const FRONT_DOOR: i32 = 2;
pub const RAMP_IN: i32 = 3;
pub const RAMP_OUT: i32 = 4;
pub const WHICH_LINE: i32 = 5;
pub const PUSH_ME: i32 = 6;

/// What happened, for the editor (`OoFolkEvent::kind`).
pub const ASKS: i32 = 1;
pub const FELL: i32 = 2;
pub const COMPLAINS: i32 = 3;
pub const HIT: i32 = 4;
pub const THANKS: i32 = 5;
pub const DROPPED: i32 = 6;
pub const SEAT_GIVEN: i32 = 7;
pub const ANGRY: i32 = 8;
/// Words over their head (`life::FINE_AGAIN` ...).
pub const SAYS: i32 = 9;

#[derive(Clone, Debug)]
pub struct Event {
    pub kind: i32,
    pub id: u32,
    pub what: i32,
    pub value: f32,
    pub text: String,
}

/// Thrown by a vehicle: a body in the air, on the road, and up again.
#[derive(Clone, Copy)]
struct Body {
    pos: DVec3,
    vel: DVec3,
    /// Which way it goes over (world, level) and how far (radians; a quarter turn lies).
    axis: DVec2,
    angle: f64,
    spin: f64,
    /// Seconds it has lain still, and since it began to get up.
    lies: f32,
    up: f32,
    stay: f32,
    /// It was the player.
    mine: bool,
}

#[derive(Clone, Copy)]
struct Fall {
    dir: Vec2,
    t: f32,
    most: f32,
    at: DVec3,
}

#[derive(Clone, Copy, PartialEq)]
enum Wait {
    No,
    /// Stands where they are until the driver answers.
    Asked { what: i32, at: DVec3, until: f64 },
    /// The ramp goes down, or they are being carried in: until then.
    Works { at: DVec3, until: f64 },
    /// The driver comes to help on foot.
    Helps { at: DVec3, until: f64 },
}

struct Life {
    kind: Kind,
    lean: Vec2,
    turn: Vec2,
    hold: f32,
    lift: f32,
    lift_v: f32,
    fall: Option<Fall>,
    body: Option<Body>,
    /// Hands out against the vehicle that touches them, seconds left.
    brace: f32,
    /// Stepping down from the vehicle, seconds since; how they do it.
    step: f32,
    wait: Wait,
    inside: bool,
    asked: [bool; 8],
    /// The stop they asked for, and whether the vehicle goes there.
    wants: Option<(String, bool)>,
    misled: bool,
    seat2: Option<usize>,
    since: f64,
    moved: bool,
    seen: u32,
    /// What they look at and until when, and how far the head is turned to it (rad, to the right).
    gaze: Option<(DVec3, f64)>,
    turned: f32,
    /// Talks to somebody until then; bends over somebody on the ground, seconds left.
    talks: f64,
    stoops: f32,
    /// Walks at their own pace already.
    paced: bool,
}

impl Life {
    fn new(kind: Kind) -> Self {
        Self {
            kind,
            lean: Vec2::ZERO,
            turn: Vec2::ZERO,
            hold: 0.0,
            lift: 0.0,
            lift_v: 0.0,
            fall: None,
            body: None,
            brace: 0.0,
            step: 9.0,
            wait: Wait::No,
            inside: false,
            asked: [false; 8],
            wants: None,
            misled: false,
            seat2: None,
            since: 0.0,
            moved: false,
            seen: 0,
            gaze: None,
            turned: 0.0,
            talks: 0.0,
            stoops: 0.0,
            paced: false,
        }
    }
}

/// How somebody is drawn beyond their pose.
#[derive(Clone, Copy, Default)]
pub struct Fx {
    pub tilt: Mat4,
    /// What the tilt turns about, over the feet (m).
    pub pivot: f32,
    pub lift: f32,
    pub prop: i32,
    pub broad: bool,
    pub sit: bool,
    pub hold: f32,
    pub brace: f32,
    pub flail: f32,
    pub rail: bool,
    /// The head to the right and down (rad), and the hands: 1 the watch, 2 the phone, 3 talking; how far into it.
    pub look: f32,
    pub nod: f32,
    pub hands: u8,
    pub into: f32,
}

/// The driver on foot.
#[derive(Clone, Copy, Default, Debug)]
pub struct Me {
    pub on: bool,
    pub at: DVec3,
    pub heading: f64,
}

/// The driver of a car that was hit gets out, has a look and gets in again.
struct Look {
    car: u64,
    who: u32,
    stage: u8,
    since: f64,
    way: Vec<DVec2>,
}

#[derive(Default)]
pub struct Folk {
    lives: HashMap<u32, Life>,
    pub events: Vec<Event>,
    /// Who has a question open, and which.
    open: Option<(u32, i32)>,
    pushed: Option<u32>,
    /// Those who asked to be pushed over the road, until when they wait.
    help: Option<(u32, f64)>,
    looks: Vec<Look>,
    acc: Vec2,
    was_a: Vec3,
    turn: u32,
    next_help: f64,
    me: Me,
    /// Nobody complains again before this.
    next_moan: f64,
    pub share: f32,
    /// The customer was knocked down: nobody's customer any more.
    pub own_hit: bool,
    pub questions: bool,
    /// The falls, the helpers, the chats and the families (`folk_life.rs`).
    more: life::More,
    dt: f32,
}

const G: f32 = 9.81;
/// How far from the player's eyes anybody's own things are gone into (m).
const NEAR: f64 = 90.0;

impl Folk {
    pub fn new(share: f32, questions: bool) -> Self {
        Folk { share, questions, ..Default::default() }
    }
    fn say(&mut self, kind: i32, id: u32, what: i32, value: f32, text: &str) {
        if self.events.len() < 64 {
            self.events.push(Event { kind, id, what, value, text: text.to_string() });
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn step(&mut self, sim: &mut PeopleSim, world: &dyn World, bus: Option<&PlayerBusView>, t: Option<&mut OoTraffic>, dt: f32, me: Me, own: u32, answers: &[(u32, i32)], names: &[String]) {
        self.me = me;
        self.turn = self.turn.wrapping_add(1);
        if dt <= 0.0 {
            return;
        }
        self.dt = dt;
        let parts = life::sections(bus);
        let around = self.around(world, t.as_deref(), &parts);
        let eye = sim.eye.map(|e| e.pos);
        // the floor as the riders feel it, its shake left out
        let a = bus.map_or(Vec3::ZERO, |b| b.a_trans);
        self.acc += (a.truncate() - self.acc) * (dt / 0.12).min(1.0);
        let shake = a.z - self.was_a.z;
        self.was_a = a;
        let buses = sim.last_buses.clone();
        let ix: hashbrown::HashMap<BusId, usize> = buses.iter().enumerate().map(|(k, b)| (b.id, k)).collect();
        let mine = ix.get(&BusId::Player).map(|k| &buses[*k]);
        for &(id, answer) in answers {
            self.answer(sim, world, &buses, &ix, id, answer, me);
        }
        for i in 0..sim.people.len() {
            let (id, age) = (sim.people[i].id, sim.people[i].age);
            if sim.people[i].puppet.is_some() || sim.people[i].remote || matches!(sim.people[i].state, State::Boarding(_)) {
                continue;
            }
            let near = eye.is_none_or(|e| (e - sim.people[i].position).length() < NEAR);
            let share = self.share;
            if id == own {
                continue; // (the customer, on foot: `fares` moves them)
            }
            if !near && !self.lives.contains_key(&id) {
                continue;
            }
            let mut l = self.lives.remove(&id).unwrap_or_else(|| Life::new(kind_of(id, age, share)));
            l.seen = self.turn;
            if self.falls(sim, world, &mut l, i, &around, dt) {
                self.lives.insert(id, l);
                continue;
            }
            let aboard = matches!(sim.people[i].place, Place::Bus(BusId::Player, _));
            if aboard {
                if !l.inside {
                    (l.inside, l.since) = (true, sim.time);
                    self.gets_on(sim, &mut l, i, mine, names);
                    self.greets(sim, i);
                }
                self.rides(sim, world, &buses, &ix, &mut l, i, dt, shake, bus);
            } else {
                if l.inside {
                    l.inside = false;
                    l.step = 0.0;
                    if let Some(k) = l.seat2.take() {
                        sim.free_seat(BusId::Player, k);
                    }
                }
                if l.body.is_none() {
                    l.lean *= (1.0 - dt * 4.0).max(0.0);
                    l.hold = (l.hold - dt * 3.0).max(0.0);
                }
                l.step += dt;
                if near {
                    self.at_door(sim, &mut l, i, mine, me);
                    self.gait(sim, &mut l, i);
                    self.eyes(sim, &mut l, i, dt);
                }
            }
            l.brace = (l.brace - dt).max(0.0);
            l.stoops = (l.stoops - dt).max(0.0);
            self.lives.insert(id, l);
        }
        self.pushing(sim, world, me);
        self.asks_for_help(sim, me, bus);
        self.together(sim, world, t.as_deref());
        if let Some(t) = t {
            self.crashes(sim, world, t);
        }
        let turn = self.turn;
        self.lives.retain(|_, l| turn.wrapping_sub(l.seen) < 3);
        // (whoever asked is gone)
        if let Some((id, _)) = self.open.filter(|o| !sim.people.iter().any(|p| p.id == o.0)) {
            self.close(id);
        }
    }

    fn close(&mut self, id: u32) {
        if self.open.is_some_and(|o| o.0 == id) {
            self.open = None;
            self.say(DROPPED, id, 0, 0.0, "");
        }
    }

    /// `what` put to the driver by person `i` (false: somebody else is talking).
    fn ask(&mut self, sim: &PeopleSim, l: &mut Life, i: usize, what: i32, text: &str) -> bool {
        if self.open.is_some() || !self.questions {
            return false;
        }
        let id = sim.people[i].id;
        let at = sim.pax(i).map_or(sim.people[i].position, |p| p.pos);
        l.asked[what as usize] = true;
        l.wait = Wait::Asked { what, at, until: sim.time + between(15.0, 38.0, Traits::person(id).patience) as f64 };
        self.open = Some((id, what));
        self.say(ASKS, id, what, 0.0, text);
        true
    }

    /// Somebody has stepped into the player's vehicle.
    fn gets_on(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, mine: Option<&BusNow>, names: &[String]) {
        let Some(bn) = mine else { return };
        let id = sim.people[i].id;
        l.wait = Wait::No;
        if matches!(l.kind, Kind::Chair | Kind::Pram) {
            // (to the free floor nearest the doors, and there they stay)
            let off = bn.places_off.clone();
            let seats = bn.cabin.seats.clone();
            if let Some(k) = sim.reserve_by_a_door(BusId::Player, &seats, &off, &bn.cabin.entries) {
                if let Some(old) = sim.pax_mut(i).and_then(|p| p.seat.replace(k)) {
                    sim.free_seat(BusId::Player, old);
                }
                if sim.pax(i).is_some_and(|p| p.ticket == TICKET_NONE) {
                    sim.route_to_place(i, bn);
                }
            }
        } else if l.kind == Kind::Broad {
            // (two seats)
            let taken = sim.seats.get(&BusId::Player).cloned().unwrap_or_default();
            let seats = &bn.cabin.seats;
            l.seat2 = sim.pax(i).and_then(|p| p.seat).filter(|&k| seats.get(k).is_some_and(|s| s.seated)).and_then(|k| {
                (0..seats.len())
                    .filter(|&j| j != k && seats[j].seated && !taken.get(j).copied().unwrap_or(false) && (seats[j].pos - seats[k].pos).length() < 0.62)
                    .min_by(|&a, &b| (seats[a].pos - seats[k].pos).length().total_cmp(&(seats[b].pos - seats[k].pos).length()))
            });
            if let (Some(k), Some(v)) = (l.seat2, sim.seats.get_mut(&BusId::Player)) {
                if let Some(s) = v.get_mut(k) {
                    *s = true;
                }
            }
        }
        // "do you go to ...?"
        if l.kind != Kind::Chair && dice(id as u64, 503) < 0.14 {
            if let Some((d, next, false)) = sim.duty.clone() {
                let ahead: Vec<&String> = d.stops.iter().skip(next + 1).filter(|s| s.2).map(|s| &s.1).collect();
                let r = dice(id as u64, 504);
                let pick = |v: &[&String]| v.get((dice(id as u64, 505) * v.len() as f32) as usize).map(|s| s.to_string());
                let others: Vec<&String> = names.iter().filter(|n| !d.stops.iter().any(|s| s.1.trim().eq_ignore_ascii_case(n.trim()))).collect();
                let behind: Vec<&String> = d.stops.iter().take(next).map(|s| &s.1).collect();
                let (name, goes) = if r < 0.55 || (others.is_empty() && behind.is_empty()) {
                    (pick(&ahead), true)
                } else if r < 0.85 && !others.is_empty() {
                    (pick(&others), false)
                } else {
                    (pick(&behind), false)
                };
                if let Some(n) = name.filter(|n| !n.trim().is_empty()) {
                    if self.ask(sim, l, i, GOES_TO, &n) {
                        l.wants = Some((n, goes));
                    }
                }
            }
        }
    }

    /// Before the doors: whoever cannot take the steps asks for the ramp.
    fn at_door(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, mine: Option<&BusNow>, me: Me) {
        let now = sim.time;
        let slow = match l.kind {
            Kind::Chair => 0.85,
            Kind::Blind | Kind::Pram => 0.95,
            Kind::Broad => 0.9,
            _ => 9.0,
        };
        if sim.people[i].pace > slow {
            sim.people[i].pace = slow;
        }
        if let Some(p) = sim.pax_mut(i) {
            p.walk_speed = p.walk_speed.min(slow as f32);
        }
        let comes = sim.pax(i).is_some_and(|p| p.task == Task::WalkingToBus && p.bus == Some(BusId::Player));
        if let (true, Some(bn)) = (comes, mine) {
            if bn.speed.abs() < 0.5 && bn.entry_open.iter().any(|o| *o) {
                if l.kind == Kind::Chair && !l.asked[RAMP_IN as usize] {
                    self.ask(sim, l, i, RAMP_IN, "");
                } else if l.kind == Kind::Blind && !l.asked[WHICH_LINE as usize] && dice(sim.people[i].id as u64, 506) < 0.7 {
                    self.ask(sim, l, i, WHICH_LINE, "");
                }
            }
        }
        self.held(sim, l, i, me, now);
    }

    /// Whoever waits for something stands still.
    fn held(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, me: Me, now: f64) {
        let id = sim.people[i].id;
        let at = match l.wait {
            Wait::No => return,
            Wait::Asked { at, until, what } => {
                if now > until {
                    // (no answer: a shrug, and in or out they go as they can)
                    l.wait = if matches!(what, RAMP_IN | RAMP_OUT) { Wait::Works { at, until: now + 8.0 } } else { Wait::No };
                    self.close(id);
                    self.say(ANGRY, id, what, 1.0, "");
                }
                at
            }
            Wait::Works { at, until } => {
                if now > until {
                    l.wait = Wait::No;
                    self.say(THANKS, id, RAMP_IN, 1.0, "");
                }
                at
            }
            Wait::Helps { at, until } => {
                let by = me.on && (me.at - sim.people[i].position).truncate().length() < 2.6;
                if by || now > until {
                    l.wait = Wait::Works { at, until: now + if by { 3.0 } else { 0.5 } };
                    if by {
                        self.say(THANKS, id, RAMP_IN, 3.0, "");
                    }
                }
                at
            }
        };
        if l.wait == Wait::No {
            return;
        }
        if let Some(p) = sim.pax_mut(i) {
            (p.pos, p.speed, p.moved) = (at, 0.0, 0.0);
            p.jam = 0.0;
        }
        sim.people[i].vel = DVec2::ZERO;
    }

    #[allow(clippy::too_many_arguments)]
    fn rides(&mut self, sim: &mut PeopleSim, world: &dyn World, buses: &[BusNow], ix: &hashbrown::HashMap<BusId, usize>, l: &mut Life, i: usize, dt: f32, shake: f32, bus: Option<&PlayerBusView>) {
        let (id, age, now) = (sim.people[i].id, sim.people[i].age, sim.time);
        let Some(bn) = ix.get(&BusId::Player).map(|k| &buses[*k]) else { return };
        let Some(p) = sim.pax(i) else { return };
        let (task, seat) = (p.task, p.seat);
        let sitting = task == Task::SittingInBus && seat.and_then(|k| bn.cabin.seats.get(k)).is_some_and(|s| s.seated);
        let me = self.me;
        // sway: a stick on a spring, less for who sits or holds on
        let d = |salt| dice(id as u64, salt);
        let old = ((age - 55.0) / 25.0).clamp(0.0, 1.0);
        let moving = bus.is_some_and(|b| b.speed.abs() > 1.0);
        let grips = moving && l.kind != Kind::Chair && (d(507) > 0.2 || old > 0.3);
        let hard = self.acc.length();
        let want = if !sitting && grips || (sitting && hard > 3.4) { 1.0 } else { 0.0 };
        l.hold += (want - l.hold) * (dt / 0.35).min(1.0);
        let gain = if l.kind == Kind::Chair { 0.25 } else if sitting { 0.6 } else { 1.6 - 0.8 * l.hold };
        l.turn += (-self.acc * gain - l.lean * 42.0 - l.turn * 9.0) * dt;
        l.lean = (l.lean + l.turn * dt).clamp_length_max(0.5);
        // a bump lifts whoever sits
        if shake.abs() > 3.5 && sitting && l.lift <= 0.0 && moving {
            l.lift_v = (shake.abs() * 0.12).min(1.3);
        }
        l.lift += l.lift_v * dt;
        l.lift_v -= G * dt;
        if l.lift <= 0.0 {
            (l.lift, l.lift_v) = (0.0, 0.0);
        }
        // over they go
        let stands = if sitting { 5.6 + 2.0 * d(508) } else { 2.7 + 1.5 * d(508) + 2.1 * l.hold } - 0.9 * old;
        if l.fall.is_none() && l.kind != Kind::Chair && hard > stands && moving {
            let dir = (-self.acc).normalize_or(Vec2::Y);
            // (to the side the seats are in the way; whoever sits slides against the one in front or into the aisle)
            let most = if sitting { 0.55 } else if dir.x.abs() > 0.75 { 0.8 } else { 1.42 };
            l.fall = Some(Fall { dir, t: 0.0, most, at: p.pos });
            sim.say_ex(i, "TooBad_B", true);
            if let Some(p) = sim.pax_mut(i) {
                p.discomfort = (p.discomfort + 0.25).min(1.0);
            }
            self.say(FELL, id, sitting as i32, hard, "");
        } else if l.fall.is_none() && moving && now > self.next_moan && hard > (stands * 0.72).max(2.4) && dice(id as u64 ^ (now * 4.0) as u64, 511) < between(0.22, 0.04, Traits::person(id).patience) {
            self.next_moan = now + 9.0;
            self.say(COMPLAINS, id, 0, hard, "");
        }
        if let Some(f) = l.fall.as_mut() {
            f.t += dt;
            let lies = 1.2 + 1.6 * dice(id as u64, 509) + old;
            let k = if f.t < 0.55 { (f.t / 0.55).powi(2) } else if f.t < 0.55 + lies { 1.0 } else { 1.0 - ((f.t - 0.55 - lies) / 1.5).min(1.0) };
            l.lean = f.dir * (f.most * k.max(0.0));
            l.turn = Vec2::ZERO;
            let at = f.at;
            let over = f.t > 2.05 + lies;
            if !sitting {
                if let Some(p) = sim.pax_mut(i) {
                    (p.pos, p.speed, p.moved) = (at, 0.0, 0.0);
                }
                sim.people[i].vel = DVec2::ZERO;
            }
            if over {
                l.fall = None;
            }
        }
        // the ramp, or the way out at the front
        if task == Task::InBusToExit && bn.speed.abs() < 0.5 && bn.exit_open.iter().any(|o| *o) && l.kind == Kind::Chair && !l.asked[RAMP_OUT as usize] && sim.pax(i).is_some_and(|p| matches!(p.st, 5..=7)) {
            self.ask(sim, l, i, RAMP_OUT, "");
        }
        if task == Task::InBusToExit && !l.asked[FRONT_DOOR as usize] && old > 0.2 && l.kind != Kind::Chair && bn.cabin.exits.len() > 1 && moving && d(510) < 0.35 {
            self.ask(sim, l, i, FRONT_DOOR, "");
            l.wait = Wait::No; // (asked from where they are)
            if self.open == Some((id, FRONT_DOOR)) {
                l.since = now;
            }
        }
        if self.open == Some((id, FRONT_DOOR)) && now - l.since > 20.0 {
            self.close(id);
        }
        self.held(sim, l, i, me, now);
        // told wrong: they notice, and are not amused
        if l.misled && now - l.since > 45.0 {
            l.misled = false;
            sim.say_ex(i, "TooBad_C", true);
            self.say(ANGRY, id, GOES_TO, 2.0, "");
            sim.set_task(i, Task::InBusToExit, buses, ix, world);
        }
        if task == Task::SittingInBus && !l.moved && l.fall.is_none() {
            self.seats(sim, l, i, bn, sitting, now);
        }
    }

    /// Who sits where: a seat given up to somebody who needs it more, or another one taken.
    fn seats(&mut self, sim: &mut PeopleSim, l: &mut Life, i: usize, bn: &BusNow, sitting: bool, now: f64) {
        let (id, age) = (sim.people[i].id, sim.people[i].age);
        let places = &bn.cabin.seats;
        let go = |sim: &mut PeopleSim, i: usize, k: usize| {
            let was = sim.pax(i).and_then(|p| p.seat).and_then(|s| places.get(s)).map(|s| s.floor);
            let Some(p) = sim.pax_mut(i) else { return };
            p.seat = Some(k);
            (p.task, p.ticket, p.pax_state, p.sub) = (Task::InBusToPlace, TICKET_NONE, 1.0, 0);
            if let Some(f) = was {
                p.pos = f.as_dvec3();
            }
            p.pt = bn.cabin.omsi_nearest(p.pos.as_vec3(), &bn.cabin.all_points(), false, false, None, None);
            sim.route_to_place(i, bn);
        };
        if !sitting && first(l.kind, age) {
            l.moved = true;
            // (the nearest one who can stand)
            let here = sim.pax(i).map_or(DVec3::ZERO, |p| p.pos);
            let share = self.share;
            let who = (0..sim.people.len())
                .filter(|&j| j != i)
                .filter_map(|j| {
                    let q = &sim.people[j];
                    let p = sim.pax(j).filter(|p| p.inside == Some(BusId::Player) && p.task == Task::SittingInBus)?;
                    let k = p.seat.filter(|&k| places.get(k).is_some_and(|s| s.seated))?;
                    ((14.0..60.0).contains(&q.age) && kind_of(q.id, q.age, share) == Kind::Plain && Traits::person(q.id).kindness > 0.28).then_some(((p.pos - here).length(), j, k))
                })
                .min_by(|a, b| a.0.total_cmp(&b.0));
            let (Some((_, j, k)), Some(mine)) = (who, sim.pax(i).and_then(|p| p.seat)) else { return };
            go(sim, j, mine);
            go(sim, i, k);
            self.say(SEAT_GIVEN, id, 0, 0.0, "");
        } else if sitting && now - l.since > 40.0 + 60.0 * dice(id as u64, 512) as f64 {
            l.moved = true;
            if dice(id as u64, 513) > 0.12 || l.seat2.is_some() {
                return;
            }
            // (the old ones nearer the door, the others wherever)
            let Some(at) = bn.cabin.entries.first().map(|e| e.inside) else { return };
            let taken = sim.seats.get(&BusId::Player).cloned().unwrap_or_default();
            let free: Vec<usize> = (0..places.len())
                .filter(|&k| places[k].seated && !taken.get(k).copied().unwrap_or(false) && !bn.places_off.get(k).copied().unwrap_or(false))
                .collect();
            let k = if age > 60.0 {
                free.iter().copied().min_by(|&a, &b| (places[a].pos - at).length().total_cmp(&(places[b].pos - at).length()))
            } else {
                free.get((dice(id as u64, 514) * free.len() as f32) as usize).copied()
            };
            let (Some(k), Some(old)) = (k, sim.pax(i).and_then(|p| p.seat)) else { return };
            sim.free_seat(BusId::Player, old);
            if let Some(s) = sim.seats.get_mut(&BusId::Player).and_then(|v| v.get_mut(k)) {
                *s = true;
            }
            go(sim, i, k);
        }
    }

    /// The driver's word. 1 yes, 2 no, 3 don't know, 4 take another line; for the ramp 1 it goes down, 2 there is none, 3
    /// the driver comes to help, 4 the others lift them in; 10 push the wheelchair, or let go of it.
    #[allow(clippy::too_many_arguments)]
    fn answer(&mut self, sim: &mut PeopleSim, world: &dyn World, buses: &[BusNow], ix: &hashbrown::HashMap<BusId, usize>, id: u32, answer: i32, me: Me) {
        let now = sim.time;
        if answer == 10 {
            if self.pushed.take().is_some_and(|w| w == id || id == 0) {
                self.say(THANKS, id, PUSH_ME, 1.0, "");
                if let Some(q) = sim.people.iter_mut().find(|q| q.id == id) {
                    q.state = State::Standing;
                    q.t_state = 0.0;
                }
            } else if me.on && sim.people.iter().any(|q| q.id == id && (q.position - me.at).length() < 4.0) {
                self.pushed = Some(id);
                self.help = None;
            }
            return;
        }
        let Some((_, what)) = self.open.filter(|o| o.0 == id) else { return };
        self.open = None;
        let Some(i) = sim.people.iter().position(|q| q.id == id) else { return };
        let Some(mut l) = self.lives.remove(&id) else { return };
        let at = sim.pax(i).map_or(sim.people[i].position, |p| p.pos);
        l.wait = Wait::No;
        match what {
            GOES_TO => {
                let (name, goes) = l.wants.clone().unwrap_or_default();
                let known = answer == 1 || (answer == 3 && dice(id as u64, 515) < 0.5);
                if known {
                    if goes {
                        if let Some(p) = sim.pax_mut(i) {
                            p.dest = Some(name);
                            (p.alt, p.alt_seen, p.line) = (None, false, None);
                        }
                        self.say(THANKS, id, what, 1.0, "");
                    } else {
                        (l.misled, l.since) = (answer == 1, now);
                    }
                } else {
                    // (off again, through the door they came in by if it is an exit too)
                    let right = !goes;
                    self.say(if right { THANKS } else { ANGRY }, id, what, if answer == 4 { 2.0 } else { 1.0 }, "");
                    sim.set_task(i, Task::InBusToExit, buses, ix, world);
                }
            }
            FRONT_DOOR => {
                if let Some(p) = sim.pax_mut(i) {
                    p.front_door = answer == 1;
                }
                self.say(if answer == 1 { THANKS } else { ANGRY }, id, what, 0.5, "");
            }
            RAMP_IN | RAMP_OUT => match answer {
                1 => l.wait = Wait::Works { at, until: now + 5.0 },
                3 => l.wait = Wait::Helps { at, until: now + 60.0 },
                4 => l.wait = Wait::Works { at, until: now + 9.0 },
                _ if what == RAMP_IN => {
                    self.say(ANGRY, id, what, 1.0, "");
                    if let Some(p) = sim.pax_mut(i) {
                        p.shunned = Some(BusId::Player);
                    }
                    if let Some(k) = sim.pax_mut(i).and_then(|p| p.seat.take()) {
                        sim.free_seat(BusId::Player, k);
                    }
                }
                _ => l.wait = Wait::Works { at, until: now + 12.0 },
            },
            _ => {
                if answer == 1 {
                    self.say(THANKS, id, what, 1.0, "");
                }
            }
        }
        self.lives.insert(id, l);
    }

    /// The wheelchair the driver pushes, before them.
    fn pushing(&mut self, sim: &mut PeopleSim, world: &dyn World, me: Me) {
        let Some(id) = self.pushed else { return };
        let Some(q) = sim.people.iter_mut().find(|q| q.id == id).filter(|_| me.on) else {
            self.pushed = None;
            return;
        };
        let h = me.heading.to_radians();
        let to = me.at.truncate() + DVec2::new(h.sin(), h.cos()) * 0.95;
        let z = world.walk_height_near(to.x, to.y, me.at.z).unwrap_or(me.at.z);
        q.state = State::Idle;
        q.vel = DVec2::ZERO;
        q.position = to.extend(q.position.z + (z - q.position.z) * 0.35);
        q.heading = me.heading;
    }

    /// Now and then somebody in a wheelchair cannot get down the kerb and asks whoever is near.
    fn asks_for_help(&mut self, sim: &mut PeopleSim, me: Me, bus: Option<&PlayerBusView>) {
        let now = sim.time;
        if let Some((id, until)) = self.help {
            let Some(i) = sim.people.iter().position(|q| q.id == id) else {
                self.help = None;
                return self.say(DROPPED, id, PUSH_ME, 0.0, "");
            };
            if now > until {
                // (somebody else lent a hand)
                sim.people[i].state = State::Standing;
                sim.people[i].t_state = 0.0;
                self.help = None;
                self.say(DROPPED, id, PUSH_ME, 0.0, "");
            } else {
                sim.people[i].vel = DVec2::ZERO;
                let to = (me.on.then_some(me.at).or(bus.map(|b| b.position)).unwrap_or(sim.people[i].position) - sim.people[i].position).truncate();
                if to.length() > 0.5 {
                    sim.people[i].heading = to.x.atan2(to.y).to_degrees();
                }
            }
            return;
        }
        let Some(at) = me.on.then_some(me.at).or(bus.filter(|b| b.speed.abs() < 0.5).map(|b| b.position)) else { return };
        if now < self.next_help || self.pushed.is_some() || !self.questions {
            return;
        }
        self.next_help = now + 2.0;
        let who = (0..sim.people.len()).find(|&i| {
            let q = &sim.people[i];
            sim.at_leisure(i) && (q.position - at).length() < 22.0 && self.lives.get(&q.id).is_some_and(|l| l.kind == Kind::Chair && !l.asked[PUSH_ME as usize])
        });
        let Some(i) = who else { return };
        let id = sim.people[i].id;
        if let Some(l) = self.lives.get_mut(&id) {
            l.asked[PUSH_ME as usize] = true;
        }
        if dice(id as u64, 516) < 0.6 {
            sim.people[i].state = State::Idle;
            sim.people[i].vel = DVec2::ZERO;
            self.help = Some((id, now + 45.0));
            self.next_help = now + 240.0;
            self.say(ASKS, id, PUSH_ME, 0.0, "");
        }
    }

    /// The plain fall of whoever is not worked out as a body (`life`).
    fn tumbles(&mut self, sim: &mut PeopleSim, world: &dyn World, i: usize, q: &mut Body, dt: f32) {
        let dt = dt as f64;
        let ground = world.walk_height_near(q.pos.x, q.pos.y, q.pos.z).unwrap_or(q.pos.z);
        let flies = q.pos.z > ground + 0.03 || q.vel.z > 0.3;
        if flies {
            q.vel.z -= G as f64 * dt;
            q.angle += q.spin * dt;
        } else {
            if q.vel.z < -1.2 {
                (q.vel.z, q.spin) = (-q.vel.z * 0.28, q.spin * 0.5);
            } else {
                q.vel.z = 0.0;
            }
            q.pos.z = ground;
            let xy = q.vel.truncate();
            let slow = (xy.length() - 6.5 * dt).max(0.0);
            q.vel = (xy.normalize_or_zero() * slow).extend(q.vel.z);
            // (down flat, on the face or the back, whichever is nearer)
            let flat = std::f64::consts::FRAC_PI_2;
            if q.up <= 0.0 {
                q.angle += (flat - q.angle) * (dt * 7.0).min(1.0);
            }
            if slow < 0.1 {
                q.lies += dt as f32;
            }
            if q.lies > q.stay {
                q.up += dt as f32;
                q.angle = flat * (1.0 - (q.up as f64 / 1.8).min(1.0)).powf(0.7);
            }
        }
        q.angle = q.angle.min(5.0);
        q.pos += q.vel * dt;
        sim.people[i].vel = DVec2::ZERO;
        sim.people[i].state = State::Idle;
    }

    /// The drivers of the cars the player ran into.
    fn crashes(&mut self, sim: &mut PeopleSim, world: &dyn World, t: &mut OoTraffic) {
        let now = sim.time;
        for id in std::mem::take(&mut t.sim.player_hits) {
            let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { continue };
            if c.rider.is_some() || c.is_bus() || c.is_rail() || self.looks.len() > 3 || self.looks.iter().any(|w| w.car == id) {
                continue;
            }
            self.looks.push(Look { car: id, who: 0, stage: 0, since: now, way: Vec::new() });
        }
        let kerb = -t.sim.net.oncoming_sign() as f64;
        let mut looks = std::mem::take(&mut self.looks);
        looks.retain_mut(|w| {
            let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == w.car) else {
                return false;
            };
            // (it stays where it is meanwhile)
            c.state.stay = c.state.stay.max(0.4);
            c.stopped = 0.0;
            let foot = omsi_sim::ai_traffic::model::car_foot(c, 0.0);
            let hip = super::car_people::hip(c);
            let (side, z) = (super::car_people::driver_side(c, kerb), c.vehicle.position.z);
            let i = sim.people.iter().position(|p| p.id == w.who);
            if w.stage > 0 && i.is_none() || now - w.since > 40.0 {
                if let Some(i) = i {
                    sim.people[i].state = State::Standing;
                }
                return false;
            }
            match w.stage {
                0 if now - w.since > 1.6 => {
                    let at = door(&foot, side);
                    let out = foot.right * side;
                    let away = out.x.atan2(out.y).to_degrees();
                    let Some(i) = sim.spawn_as(world, at.extend(z), away, State::Idle, None) else { return false };
                    w.who = sim.people[i].id;
                    sim.people[i].state = State::Boarding(Boarding::new(&foot, side, z, hip, away, true));
                    sim.people[i].t_state = 0.0;
                    w.stage = 1;
                    // (forward along the car to its nose, where one sees both)
                    w.way = vec![at + out * 0.5, at + out * 0.5 + foot.fwd * (foot.half_len + 0.6)];
                }
                1 | 2 | 4 => {
                    let p = &mut sim.people[i.unwrap()];
                    if let State::Boarding(b) = p.state {
                        if !b.done(p.t_state) {
                            return true;
                        }
                        if w.stage == 4 {
                            let id = p.id;
                            sim.take_in(id);
                            return false;
                        }
                        p.position = b.at;
                    }
                    let Some(&to) = w.way.first() else {
                        if w.stage == 2 {
                            // back in the driver's seat
                            p.state = State::Boarding(Boarding::new(&foot, side, p.position.z, hip, p.heading, false));
                            p.t_state = 0.0;
                            w.stage = 4;
                        } else {
                            p.state = State::Idle;
                            let look = foot.center - p.position.truncate();
                            p.heading = look.x.atan2(look.y).to_degrees();
                            (w.stage, w.since) = (3, now);
                        }
                        return true;
                    };
                    if (to - p.position.truncate()).length() < 0.45 {
                        w.way.remove(0);
                    } else {
                        p.state = State::Leaving { to: to.extend(p.position.z) };
                        p.t_state = 0.0;
                        if p.stuck > 1.0 {
                            p.ghost = 1.0;
                        }
                    }
                }
                3 => {
                    let p = &mut sim.people[i.unwrap()];
                    p.state = State::Idle;
                    p.vel = DVec2::ZERO;
                    if now - w.since > 5.0 {
                        let at = door(&foot, side);
                        w.way = vec![p.position.truncate() + foot.right * (side * 0.3), at + foot.right * (side * 0.4), at];
                        (w.stage, w.since) = (2, now);
                    }
                }
                _ => {}
            }
            true
        });
        self.looks = looks;
    }

    /// Drawn beyond the pose. None: nothing of the kind.
    pub fn fx(&self, q: &Person, time: f64) -> Option<Fx> {
        let l = self.lives.get(&q.id)?;
        let mut f = Fx { tilt: Mat4::IDENTITY, prop: l.kind.prop(), broad: l.kind == Kind::Broad, sit: l.kind == Kind::Chair, lift: l.lift, hold: l.hold, brace: l.brace, ..Default::default() };
        let over = |dir: DVec2, angle: f32| {
            let axis = Vec3::Z.cross(dir.extend(0.0).as_vec3());
            Mat4::from_axis_angle(axis.normalize_or(Vec3::X), angle)
        };
        if let Some(b) = &l.body {
            f.tilt = over(b.axis, b.angle as f32);
            f.pivot = 0.12;
            f.flail = if b.lies > 0.0 { 0.0 } else { (b.vel.length() as f32 / 6.0).clamp(0.15, 1.0) };
        } else if let Place::Bus(BusId::Player, _) = q.place {
            let h = (q.heading - q.lheading).to_radians();
            let (fwd, right) = (DVec2::new(h.sin(), h.cos()), DVec2::new(h.cos(), -h.sin()));
            let w = right * l.lean.x as f64 + fwd * l.lean.y as f64;
            let a = l.lean.length();
            if a > 0.004 {
                f.tilt = over(w.normalize_or(fwd), a);
            }
            let sits = matches!(&q.state, State::Pax(p) if p.pax_state == 2.0);
            f.pivot = if sits { 0.45 } else { 0.0 };
            f.flail = l.fall.map_or(0.0, |x| if x.t < 0.7 { 0.8 } else { 0.0 });
            // (the pole rather than the strap for the old)
            f.rail = q.age > 60.0;
        } else if l.step < 1.1 {
            // stepping down: the young hop, the old lower themselves with a hand on the rail
            let t = l.step;
            if q.age < 28.0 && l.kind == Kind::Plain && dice(q.id as u64, 518) < 0.4 {
                f.lift = (0.9 * t - 2.4 * t * t).max(0.0) * 1.4;
                f.flail = if t < 0.35 { 0.35 } else { 0.0 };
            } else if dice(q.id as u64, 519) < 0.05 {
                // (missed the step)
                let h = q.heading.to_radians();
                f.tilt = over(DVec2::new(h.sin(), h.cos()), 0.55 * (t * std::f32::consts::PI / 1.1).sin());
                f.flail = 0.6;
            } else if q.age > 60.0 {
                (f.hold, f.rail) = (1.0 - t / 1.1, true);
            }
        }
        if l.stoops > 0.0 && l.body.is_none() {
            // (a hand held out to whoever lies there)
            let h = q.heading.to_radians();
            f.tilt = over(DVec2::new(h.sin(), h.cos()), 0.42 * (l.stoops * 5.0).min(1.0));
            (f.pivot, f.brace) = (0.9, l.stoops);
        }
        f.look = l.turned;
        if q.place == Place::Ground && q.vel.length_squared() < 0.01 && !matches!(f.prop, 1..=3) {
            if l.talks > time {
                let t = (l.talks - time) as f32;
                (f.hands, f.into) = (3, (t * 2.0).min(1.0) * 0.5 * (1.0 + (time as f32 * 0.7 + q.id as f32).sin()));
            } else if matches!(&q.state, State::Pax(p) if p.task == Task::WaitingForBus) {
                (f.hands, f.into) = life::idles(q.id, &Traits::person(q.id), time);
                f.nod = [0.0, 0.32, 0.42, 0.0][f.hands as usize] * f.into;
            }
        }
        (f.tilt != Mat4::IDENTITY || f.lift > 0.0 || f.prop != 0 || f.broad || f.hold > 0.02 || f.brace > 0.0 || f.flail > 0.0 || f.look != 0.0 || f.into > 0.0).then_some(f)
    }
}

/// One arm straight towards `dir` (the figure's own frame), by `amount`, whatever it did before.
pub fn arm(rig: &Rig, bones: &mut Bones, side: usize, dir: Vec3, amount: f32) {
    limb(bones, [4 + side, 6 + side, 11 + side], rig.shoulder[side], rig.elbow[side], dir, amount);
}

/// The forearm bent at the elbow towards `dir`, after `arm`.
pub fn forearm(rig: &Rig, bones: &mut Bones, side: usize, dir: Vec3) {
    let (root, next) = (rig.shoulder[side], rig.elbow[side]);
    let joint = bones[4 + side].transform_point3(next);
    let r = Quat::from_rotation_arc((next - root).normalize_or(Vec3::X), dir.normalize_or(Vec3::Y));
    let m = Affine3A::from_translation(joint) * Affine3A::from_quat(r) * Affine3A::from_translation(-next);
    (bones[6 + side], bones[11 + side]) = (m, m);
}

/// The head bowed by `down` (rad) and turned by `side`, on top of what it does already.
pub fn nod(rig: &Rig, bones: &mut Bones, down: f32, side: f32) {
    let at = rig.head_pivot;
    let r = Quat::from_rotation_z(-side) * Quat::from_rotation_x(-down);
    bones[10] = bones[10] * Affine3A::from_translation(at) * Affine3A::from_quat(r) * Affine3A::from_translation(-at);
}

fn leg(rig: &Rig, bones: &mut Bones, side: usize, dir: Vec3, amount: f32) {
    limb(bones, [side, 2 + side, 13 + side], rig.hip[side], rig.knee[side], dir, amount);
    bones[15 + side] = bones[13 + side];
}

fn limb(bones: &mut Bones, slots: [usize; 3], root: Vec3, next: Vec3, dir: Vec3, amount: f32) {
    let amount = amount.clamp(0.0, 1.0);
    if amount <= 0.001 {
        return;
    }
    let at = bones[slots[0]].transform_point3(root);
    let rest = (next - root).normalize_or(Vec3::X);
    let (_, is, _) = bones[slots[0]].to_scale_rotation_translation();
    let to = Quat::from_rotation_arc(rest, dir.normalize_or(rest));
    let whole = |r: Quat| Affine3A::from_translation(at) * Affine3A::from_quat(r) * Affine3A::from_translation(-root);
    let m = whole(is.slerp(to, amount));
    for s in slots {
        // (the lower parts straighten out with it)
        let (_, r, _) = bones[s].to_scale_rotation_translation();
        let keep = bones[s];
        bones[s] = m;
        if amount < 1.0 && s != slots[0] {
            let k = Affine3A::from_quat(r.slerp(is.slerp(to, amount), amount));
            let joint = m.transform_point3(next);
            let _ = keep;
            bones[s] = Affine3A::from_translation(joint) * k * Affine3A::from_translation(-next);
        }
    }
}

/// The figure's limbs for `f`.
pub fn pose(rig: &Rig, bones: &mut Bones, f: &Fx, id: u32, time: f64) {
    if f.flail <= 0.0 && (f.look.abs() > 0.005 || f.nod > 0.005) {
        nod(rig, bones, f.nod, f.look);
    }
    if f.flail > 0.0 {
        let t = time as f32 * 9.0 + id as f32;
        for side in 0..2 {
            let s = if side == 0 { -1.0 } else { 1.0 };
            let p = t + side as f32 * 2.1;
            arm(rig, bones, side, Vec3::new(s * (0.9 + 0.3 * p.sin()), 0.8 * (p * 0.7).cos(), 0.5 * (p * 1.3).sin()), f.flail);
            leg(rig, bones, side, Vec3::new(s * 0.3, 0.6 * (p * 0.8).sin(), -1.0), f.flail * 0.8);
        }
        return;
    }
    if f.brace > 0.0 {
        let k = (f.brace * 4.0).min(1.0);
        for side in 0..2 {
            arm(rig, bones, side, Vec3::new(0.0, 1.0, 0.08), k);
        }
        return;
    }
    match f.prop {
        // hands on the wheels, on the pram's bar, round the baby; the cane ahead
        1 => {
            for side in 0..2 {
                arm(rig, bones, side, Vec3::new(if side == 0 { -0.25 } else { 0.25 }, 0.35, -1.0), 1.0);
            }
        }
        2 => {
            for side in 0..2 {
                arm(rig, bones, side, Vec3::new(0.0, 0.85, -0.6), 1.0);
            }
        }
        3 => {
            for side in 0..2 {
                let s = if side == 0 { -1.0 } else { 1.0 };
                arm(rig, bones, side, Vec3::new(s * 0.12, 0.3, -1.0), 1.0);
                forearm(rig, bones, side, Vec3::new(-s * 0.75, 0.75, 0.12 + 0.1 * s));
            }
        }
        4 => arm(rig, bones, 1, Vec3::new(0.15 * (time as f32 * 3.0 + id as f32).sin(), 0.75, -0.7), 1.0),
        _ => {}
    }
    if f.hold > 0.02 && !matches!(f.prop, 1 | 3) && !f.sit {
        // (up to the strap, or out to the pole)
        let to = if f.rail { Vec3::new(0.35, 0.9, 0.15) } else { Vec3::new(0.2, 0.45, 1.0) };
        arm(rig, bones, if f.prop == 4 { 0 } else { 1 }, to, f.hold);
    }
    if f.hands != 0 && f.into > 0.02 {
        let t = time as f32 * 2.6 + id as f32;
        // (side, upper arm, forearm: the watch before the chest, the phone in the hand, a hand that talks along)
        let (side, upper, fore) = match f.hands {
            1 => (0, Vec3::new(-0.25, 0.5, -0.85), Vec3::new(0.75, 0.6, 0.25)),
            2 => (1, Vec3::new(0.2, 0.35, -0.92), Vec3::new(-0.25, 0.8, 0.55)),
            _ => (1, Vec3::new(0.3, 0.3, -0.9), Vec3::new(0.15 + 0.25 * t.sin(), 0.8, 0.15 + 0.3 * (t * 1.7).sin())),
        };
        let out = if side == 0 { -1.0 } else { 1.0 };
        arm(rig, bones, side, Vec3::new(0.25 * out, 0.1, -1.0).lerp(upper, f.into), (f.into * 4.0).min(1.0));
        forearm(rig, bones, side, Vec3::new(0.1 * out, 0.2, -1.0).lerp(fore, f.into));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn as_many_as_asked_for_and_always_the_same() {
        let n = (0..20_000u32).filter(|&i| kind_of(i, 40.0, 0.1) != Kind::Plain).count();
        assert!((1700..2300).contains(&n), "{n}");
        assert!((0..500).all(|i| kind_of(i, 8.0, 1.0) == Kind::Plain));
        assert!((0..500).all(|i| kind_of(i, 30.0, 0.5) == kind_of(i, 30.0, 0.5)));
        assert!((0..2000).any(|i| kind_of(i, 30.0, 1.0) == Kind::Chair));
        assert!(!(0..2000).any(|i| kind_of(i, 75.0, 1.0) == Kind::Pram));
    }

    #[test]
    fn a_limb_goes_where_it_is_told_and_stays_on() {
        let mut b: Bones = [Affine3A::IDENTITY; SLOTS];
        let (root, next) = (Vec3::new(0.2, 0.0, 1.4), Vec3::new(0.5, 0.0, 1.4));
        limb(&mut b, [5, 7, 12], root, next, Vec3::Z, 1.0);
        assert!((b[5].transform_point3(root) - root).length() < 1e-4);
        assert!((b[7].transform_point3(next) - (root + Vec3::Z * 0.3)).length() < 1e-4);
        limb(&mut b, [5, 7, 12], root, next, Vec3::Y, 0.5);
        assert!((b[5].transform_point3(next) - b[7].transform_point3(next)).length() < 1e-4, "the elbow holds");
    }
}
