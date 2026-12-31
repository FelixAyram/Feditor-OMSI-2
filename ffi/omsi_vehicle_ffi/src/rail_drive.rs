//! A train or tram the player drives, bound to its track: openOMSI's `omsi-app::rail_drive` over the editor's own
//! rail lanes. The vehicle's physics give its speed along the rails; where it stands and which way it faces come from
//! the lanes. At a fork: the indicator's branch, else the straightest one.
//! From openOMSI (GNU AGPL-3.0, see NOTICE.md), without its scenery switches.

use std::collections::{HashMap, VecDeque};

use glam::DVec3;
use omsi_sim::VehicleInstance;
use omsi_sim::rail::RailClass;
use omsi_sim::traffic::{Lane, LaneBuilder, LaneKey, LaneKind, Network};

use crate::traffic::rail_sound::{Joints, RailSound, hardness, knocks, shake};

/// How much track is kept behind the vehicle (m): a long train's length.
const TRAIL: f64 = 400.0;
/// Farther than this from any track it stays where it was put.
const REACH: f64 = 120.0;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
struct Place {
    lane: usize,
    s: f32,
    /// The vehicle faces the lane's direction (else it drives it backwards).
    along: bool,
}

#[derive(Default)]
pub struct RailDrive {
    net: Network,
    at: Option<Place>,
    /// The track it has come along: (distance travelled, position), oldest first; its coupled parts stand on it.
    trail: VecDeque<(f64, DVec3)>,
    u: f64,
    joints: Joints,
    pub sound: RailSound,
    /// The branch taken at each fork (lane, forward), so that both bogies and the cars take the same one.
    forks: HashMap<(usize, bool), (usize, f64)>,
    lost: bool,
    knocked: usize,
    logged: f32,
    /// Seconds on the track, for `FEDITOR_RAIL_TEST`.
    ran: f32,
}

fn angle_diff(a: f64, b: f64) -> f64 {
    (a - b + 540.0).rem_euclid(360.0) - 180.0
}

fn facing(net: &Network, p: Place) -> (DVec3, f64) {
    let (pos, h) = net.lanes[p.lane].at(p.s);
    (pos, if p.along { h as f64 } else { (h as f64 + 180.0).rem_euclid(360.0) })
}

/// The nearest track within `reach` running within 60° of `heading`, else the nearest one at all.
fn track_for(net: &Network, pos: DVec3, heading: f64, reach: f64) -> Option<Place> {
    let nearest = |within: f64| {
        let mut best: Option<(Place, f64)> = None;
        for (i, l) in net.lanes.iter().enumerate() {
            let Some((s, d)) = l.nearest_point(pos) else { continue };
            if d > reach || best.is_some_and(|b| d >= b.1) || angle_diff(l.at(s).1 as f64, heading).abs() > within {
                continue;
            }
            best = Some((Place { lane: i, s, along: true }, d));
        }
        best
    };
    let mut p = nearest(60.0).or_else(|| nearest(180.0))?.0;
    p.along = angle_diff(net.lanes[p.lane].at(p.s).1 as f64, heading).abs() <= 90.0;
    Some(p)
}

/// The branch the driver's indicator asks for: 1 left, 2 right, else 0.
fn blinker_of(v: &VehicleInstance) -> u8 {
    let on = |n: &str| v.var(n).is_some_and(|x| x > 0.5);
    match v.var("lights_sw_blinker") {
        Some(s) if (0.5..2.5).contains(&s) => s.round() as u8,
        _ => match (on("lights_blinker_l"), on("lights_blinker_r")) {
            (true, false) => 1,
            (false, true) => 2,
            _ => 0,
        },
    }
}

type Forks = HashMap<(usize, bool), (usize, f64)>;

fn pick(net: &Network, forks: &mut Forks, u: f64, lane: usize, forward: bool, blinker: u8) -> Option<usize> {
    let none = Vec::new();
    let to = if forward { &net.lanes[lane].next } else { net.prev.get(lane).unwrap_or(&none) };
    if to.len() <= 1 {
        return to.first().copied();
    }
    if let Some((n, _)) = forks.get(&(lane, forward)) {
        return Some(*n);
    }
    let here = &net.lanes[lane];
    let h0 = if forward { here.at(here.length()).1 } else { here.at(0.0).1 } as f64;
    let mut ways: Vec<(usize, f64)> = to
        .iter()
        .map(|&i| {
            let l = &net.lanes[i];
            // how the branch turns over its first 15 m (positive: right)
            let h1 = if forward { l.at(15.0f32.min(l.length())).1 } else { l.at((l.length() - 15.0).max(0.0)).1 } as f64;
            (i, angle_diff(h1, h0) * if forward { 1.0 } else { -1.0 })
        })
        .collect();
    ways.sort_by(|a, b| a.1.total_cmp(&b.1));
    let n = match blinker {
        1 => ways.first()?.0,
        2 => ways.last()?.0,
        _ => ways.iter().min_by(|a, b| a.1.abs().total_cmp(&b.1.abs()))?.0,
    };
    forks.insert((lane, forward), (n, u));
    Some(n)
}

/// `p` moved `ds` metres the way the vehicle faces; false at the end of the track.
fn step(net: &Network, forks: &mut Forks, u: f64, p: &mut Place, ds: f32, blinker: u8) -> bool {
    let mut d = if p.along { ds } else { -ds };
    for _ in 0..4000 {
        let len = net.lanes[p.lane].length();
        let t = p.s + d;
        let forward = t > len;
        if !forward && t >= 0.0 {
            p.s = t;
            return true;
        }
        let Some(n) = pick(net, forks, u, p.lane, forward, blinker) else {
            p.s = if forward { len } else { 0.0 };
            return false;
        };
        d = if forward { t - len } else { t };
        p.lane = n;
        p.s = if forward { 0.0 } else { net.lanes[n].length() };
    }
    false
}

/// The trail's place at travelled distance `u`; `head`: the vehicle right now, newer than the last sample.
fn point_at(trail: &VecDeque<(f64, DVec3)>, head: (f64, DVec3), u: f64) -> Option<DVec3> {
    let mix = |a: (f64, DVec3), b: (f64, DVec3)| a.1 + (b.1 - a.1) * ((u - a.0) / (b.0 - a.0).max(1e-6)).clamp(0.0, 1.0);
    let newest = *trail.back()?;
    if u >= newest.0 {
        return Some(if head.0 > newest.0 + 1e-9 { mix(newest, head) } else { newest.1 });
    }
    let i = trail.partition_point(|(v, _)| *v < u);
    if i == 0 { None } else { Some(mix(trail[i - 1], trail[i])) }
}

/// One way of a track, `n` points of `pts` (x, y, z).
pub fn lanes_of(id: i64, path: u16, p: Vec<DVec3>) -> [Lane; 2] {
    let back: Vec<DVec3> = p.iter().rev().copied().collect();
    [p, back].map(|q| LaneBuilder::polyline(q, LaneKind::Rail, 1.435)).into_iter().enumerate().map(|(k, mut l)| {
        l.key = Some(LaneKey { tile: (0, 0), id, path });
        l.reversed = k == 1;
        l.source = 1;
        l
    }).collect::<Vec<_>>().try_into().unwrap_or_else(|_| unreachable!())
}

/// The joint over which the track goes on from lane `a` to `b`: where it is, and how hard the wheels take it.
fn joint(net: &Network, a: usize, b: usize, along: bool) -> (DVec3, f32) {
    let end = |l: usize, last: bool| {
        let l = &net.lanes[l];
        l.at(if last { l.length() } else { 0.0 })
    };
    let (from, to) = (end(a, along), end(b, !along));
    (to.0, hardness(from, to))
}

impl RailDrive {
    pub fn on_track(&self) -> bool {
        self.at.is_some()
    }

    /// Where it stands is looked for again (it was carried somewhere else).
    pub fn lift(&mut self) {
        self.at = None;
        self.lost = false;
        self.trail.clear();
        self.forks.clear();
        self.joints.clear();
    }

    /// The tracks around it, those from before replaced: it goes on where it was, on the same one.
    pub fn set_net(&mut self, lanes: Vec<Lane>) {
        let mut net = Network::default();
        net.extend(lanes, omsi_sim::traffic::LINK_TOLERANCE);
        let name = |n: &Network, i: usize| n.lanes[i].key.map(|k| (k.id, k.path, n.lanes[i].reversed));
        let was = std::mem::replace(&mut self.net, net);
        let find = |i: usize| {
            let k = name(&was, i)?;
            (0..self.net.lanes.len()).find(|&j| name(&self.net, j) == Some(k))
        };
        // (a tile on its way in or out: its own track is not among them for a moment, and it would drop to the ground)
        if let Some(p) = self.at {
            let (pos, h) = facing(&was, p);
            if find(p.lane).is_none_or(|l| (facing(&self.net, Place { lane: l, ..p }).0 - pos).length() > 0.5) && track_for(&self.net, pos, h, 3.0).is_none() {
                self.net = was;
                return;
            }
        }
        let forks = std::mem::take(&mut self.forks);
        self.forks = forks.iter().filter_map(|(&(a, f), &(b, u))| Some(((find(a)?, f), (find(b)?, u)))).collect();
        self.lost = false;
        if let Some(p) = self.at {
            let (pos, h) = facing(&was, p);
            self.at = find(p.lane).map(|lane| Place { lane, ..p }).filter(|q| (facing(&self.net, *q).0 - pos).length() < 0.5).or_else(|| track_for(&self.net, pos, h, 3.0));
            if self.at.is_none() {
                self.lift();
            }
        }
    }

    fn attach(&mut self, v: &VehicleInstance) {
        let Some(p) = track_for(&self.net, v.position, v.heading, REACH) else {
            if !self.lost && !self.net.lanes.is_empty() {
                crate::say(1, &format!("rail: no track within {REACH} m of {}", v.ty.def.path.display()));
            }
            self.lost = true;
            return;
        };
        self.lift();
        self.at = Some(p);
        self.u = 0.0;
        // the track behind it, for its coupled parts
        let (mut back, mut on) = (p, p.lane);
        let mut points = vec![(0.0, facing(&self.net, p).0)];
        for k in 1..=(TRAIL * 2.0) as i32 {
            if !step(&self.net, &mut self.forks, 0.0, &mut back, -0.5, 0) {
                break;
            }
            if back.lane != on {
                let (at, hard) = joint(&self.net, back.lane, on, back.along);
                on = back.lane;
                self.joints.add(-0.5 * k as f64, hard, at);
            }
            points.push((-0.5 * k as f64, facing(&self.net, back).0));
        }
        self.trail = points.into_iter().rev().collect();
        crate::say(0, &format!("rail: {} on the track, {:.1} m from where it was put, {} lanes around", v.ty.def.path.display(), (facing(&self.net, p).0 - v.position).length(), self.net.lanes.len()));
    }

    /// What the track is like for the vehicle's dynamics, before its own step.
    pub fn before(&mut self, v: &mut VehicleInstance) {
        if self.at.is_none() {
            self.attach(v);
            self.advance(v, 0.0, 0.0);
        }
        self.test_drive(v);
        let Some(p) = self.at else {
            v.set_speed(0.0); // (no rails: it does not go anywhere)
            return;
        };
        let lane = &self.net.lanes[p.lane];
        let (a, b) = (lane.at((p.s - 5.0).max(0.0)).0, lane.at((p.s + 5.0).min(lane.length())).0);
        let run = (b.truncate() - a.truncate()).length();
        let slope = if run > 0.5 { ((b.z - a.z) / run) as f32 } else { 0.0 };
        let k = lane.curvature_at(p.s).abs();
        v.set_rail_env(Some(omsi_sim::vehicle::RailEnv {
            grade: (if p.along { slope } else { -slope }).clamp(-0.2, 0.2),
            radius: if k > 1e-4 { 1.0 / k } else { f32::INFINITY },
            in_tunnel: false,
            wire: None,
            third_rail: None,
        }));
        if omsi_sim::rail::realistic() {
            // (no map says where its wire hangs: at the height its pantograph reaches, with the usual zigzag)
            let wire = v.pantograph().and_then(|g| g.shape()).map(|g| {
                let standard = if RailClass::of(&v.ty.def) == Some(RailClass::Train) { 5.6 } else { 5.7 };
                let height = if (g.height_at(0.15)..=g.height_at(0.92)).contains(&standard) { standard } else { g.height_at(0.6) };
                omsi_sim::vehicle::Catenary { height, lateral: 0.2 * (self.u * std::f64::consts::TAU / 60.0).sin() as f32, live: true, hard: 0.0, roughness: 1.3 + 0.5 * v.host.street_cond.clamp(0.0, 2.0) }
            });
            v.set_catenary(wire);
        }
    }

    pub fn after(&mut self, v: &mut VehicleInstance, dt: f32) {
        if self.at.is_some() {
            let ds = v.physics.speed * dt;
            self.advance(v, dt, ds);
        } else {
            v.set_speed(0.0);
        }
    }

    fn advance(&mut self, v: &mut VehicleInstance, dt: f32, ds: f32) {
        let Some(mut here) = self.at else { return };
        let blinker = blinker_of(v);
        let u = self.u;
        self.forks.retain(|_, (_, at)| (u - *at).abs() < 60.0);
        let (net, forks) = (&self.net, &mut self.forks);
        let going = step(net, forks, u, &mut here, ds, blinker);
        if !going {
            v.set_speed(0.0);
        }
        let axles = &v.ty.def.axles;
        let mut longs: Vec<f32> = axles.iter().map(|a| a.long).collect();
        longs.sort_by(|a, b| b.total_cmp(a));
        let (first, last) = (longs.first().copied().unwrap_or(0.0), longs.last().copied().unwrap_or(0.0));
        // the joint the first axle comes over: where one piece of track ends and the next begins
        if going && ds > 0.0 {
            let (mut a, mut b) = (self.at.unwrap_or(here), here);
            step(net, forks, u, &mut a, first, blinker);
            step(net, forks, u, &mut b, first, blinker);
            if a.lane != b.lane {
                let past = if b.along { b.s } else { net.lanes[b.lane].length() - b.s };
                let (at, hard) = joint(net, a.lane, b.lane, b.along);
                self.joints.add(u + (ds + first - past.min(ds)) as f64, hard, at);
            }
        }
        let half = v.ty.def.boogies.map(|b| b.abs()).filter(|&b| b > 0.5).or(Some((first - last) * 0.5).filter(|&s| s > 0.5));
        let middle = if v.ty.def.rot_pnt_long != 0.0 {
            v.ty.def.rot_pnt_long
        } else if longs.len() >= 4 {
            (longs[0] + longs[1] + longs[longs.len() - 2] + longs[longs.len() - 1]) * 0.25
        } else {
            0.0
        };
        let (track_pos, track_h) = facing(net, here);
        let (mut pos, mut heading, mut pitch) = (track_pos, track_h, 0.0);
        if let Some(l) = half {
            let (mut f, mut r) = (here, here);
            step(net, forks, u, &mut f, middle + l, blinker);
            step(net, forks, u, &mut r, middle - l, blinker);
            let (pf, pr) = (facing(net, f).0, facing(net, r).0);
            let diff = pf - pr;
            let run = diff.truncate().length();
            if run > 0.05 {
                heading = diff.x.atan2(diff.y).to_degrees().rem_euclid(360.0);
                pitch = (diff.z / run).atan().to_degrees() as f32;
            }
            let a = heading.to_radians();
            pos = (pf + pr) * 0.5 - DVec3::new(a.sin(), a.cos(), 0.0) * middle as f64;
        }
        v.position = pos;
        v.heading = heading;
        v.pitch = pitch;
        v.bank = 0.0;
        let mut c = v.physics.controls;
        c.steering = 0.0; // (the track steers)
        v.set_controls(c);
        let from = self.u;
        if going {
            self.u += ds as f64;
        }
        let u = self.u;
        let bend = net.lanes[here.lane].curvature_at(here.s) * if here.along { 1.0 } else { -1.0 };
        while self.trail.back().is_some_and(|b| b.0 > u) {
            self.trail.pop_back(); // (backing up takes the trail back with it)
        }
        if self.trail.back().is_none_or(|b| u - b.0 > 0.1) {
            self.trail.push_back((u, track_pos));
            while self.trail.front().is_some_and(|f| u - f.0 > TRAIL) {
                self.trail.pop_front();
            }
        }
        {
            let (trail, net) = (&self.trail, &self.net);
            let forks = std::cell::RefCell::new(self.forks.clone());
            // (a part may stand ahead of the vehicle's origin, or farther back than the trail goes)
            let probe = |d: f64| {
                let mut p = here;
                step(net, &mut forks.borrow_mut(), u, &mut p, -d as f32, 0);
                Some(facing(net, p).0)
            };
            let behind = |d: f64| if d < 0.0 { probe(d) } else { point_at(trail, (u, track_pos), u - d).or_else(|| probe(d)) };
            if let Some(l) = half {
                v.rail_bogies([middle + l, middle - l], &behind);
            }
            if !v.trailers.is_empty() {
                v.retrail(dt, &behind);
            }
        }
        self.at = Some(here);
        self.joints.keep(u.max(from), first.max(0.0) as f64);
        if dt > 0.0 {
            knocks(v, &self.joints, from, u, &mut self.sound.list);
            let (speed, slip) = (v.physics.speed, v.rail_slip);
            self.sound.press(v, bend, speed, slip);
            // the bodies on their springs: they lean out of bends, dip under braking, feel the rails and their joints
            shake(v, &self.sound.list, speed);
            let struck = std::mem::take(&mut self.sound.list);
            self.sound.strike(&struck, speed, v.host.street_cond);
            self.sound.list = struck;
            let a_long = v.rail_outcome().map_or(0.0, |o| o.accel);
            let people = v.host.humans_count.max(0.0) * omsi_sim::vehicle::PERSON_KG;
            v.rail_ride_step(dt, speed, slip, a_long, people, 7);
            let out = v.rail_ride.out();
            for (n, x) in [("rail_body_roll", out.roll_deg), ("rail_body_pitch", out.pitch_deg), ("rail_body_heave", out.heave), ("rail_accel_side", out.a_side), ("rail_accel_vert", out.a_vert)] {
                v.set_engine_var(n, x);
            }
            self.ran += dt;
            self.report(v, dt);
        }
    }

    /// Test hook, `FEDITOR_RAIL_TEST`="seconds:what=value;...", from that second on: `speed` the speed held (km/h, below 0
    /// let go), `throttle`, `brake` (0..1), `wet` (0 dry, 1 wet), `people` aboard.
    fn test_drive(&mut self, v: &mut VehicleInstance) {
        static SET: std::sync::OnceLock<Vec<(f32, String, f32)>> = std::sync::OnceLock::new();
        let set = SET.get_or_init(|| {
            let one = |s: &str| {
                let (t, rest) = s.split_once(':')?;
                let (what, x) = rest.split_once('=')?;
                Some((t.trim().parse().ok()?, what.trim().to_string(), x.trim().parse().ok()?))
            };
            std::env::var("FEDITOR_RAIL_TEST").map(|s| s.split(';').filter_map(one).collect()).unwrap_or_default()
        });
        if set.is_empty() {
            return;
        }
        let now = |what: &str| set.iter().rev().find(|(t, w, _)| *t <= self.ran && w == what).map(|x| x.2);
        let mut c = v.physics.controls;
        c.throttle = now("throttle").unwrap_or(c.throttle);
        c.brake = now("brake").unwrap_or(c.brake);
        v.set_controls(c);
        if let Some(w) = now("wet") {
            v.host.street_cond = w;
        }
        if let Some(n) = now("people") {
            v.host.humans_count = n;
        }
        if let Some(kmh) = now("speed").filter(|s| *s >= 0.0) {
            v.set_speed(kmh / 3.6);
        }
    }

    /// `FEDITOR_RAIL_LOG`: every two seconds how it rides.
    fn report(&mut self, v: &VehicleInstance, dt: f32) {
        static ON: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
        if !*ON.get_or_init(|| std::env::var_os("FEDITOR_RAIL_LOG").is_some()) {
            return;
        }
        self.knocked += self.sound.list.len();
        self.logged += dt;
        if self.logged >= 2.0 {
            self.logged = 0.0;
            let (r, n) = (&v.rail_ride, std::mem::take(&mut self.knocked));
            crate::say(0, &format!("rail ride: {:.1} km/h, slip {:.2} m/s, {} wheel knocks, bogies {:.2}/{:.2} deg, roll {:.2} pitch {:.2} deg, heave {:.1} side {:.1} mm, load {:.0} kg, grind {:.2}, {} sparks",
                v.physics.speed * 3.6, v.rail_slip, n, r.yaw[0], r.yaw[1], r.lean[1], r.lean[0], r.lean[2] * 1000.0, r.lean[3] * 1000.0, r.load_kg, self.sound.grind, self.sound.burning()));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn line(id: i64, pts: &[(f64, f64)]) -> [Lane; 2] {
        lanes_of(id, 0, pts.iter().map(|&(x, y)| DVec3::new(x, y, 0.0)).collect())
    }

    /// Two pieces drawn towards each other are one track; a fork goes straight on, or where the indicator says.
    #[test]
    fn it_follows_the_track_over_joins_and_forks() {
        let mut r = RailDrive::default();
        let mut lanes = Vec::new();
        lanes.extend(line(1, &[(0.0, 0.0), (0.0, 100.0)]));
        lanes.extend(line(2, &[(0.0, 200.0), (0.0, 100.0)]));
        lanes.extend(line(3, &[(0.0, 200.0), (0.0, 300.0)]));
        lanes.extend(line(4, &[(0.0, 200.0), (2.0, 220.0), (30.0, 290.0)]));
        r.set_net(lanes);
        let start = track_for(&r.net, DVec3::new(0.5, 10.0, 0.0), 0.0, 5.0).unwrap();
        for (blinker, x) in [(0u8, 0.0), (2, 16.3)] {
            let (mut p, mut forks) = (start, Forks::new());
            assert!(step(&r.net, &mut forks, 0.0, &mut p, 250.0, blinker));
            let at = facing(&r.net, p).0;
            assert!((at.x - x).abs() < 5.0 && at.y > 245.0, "{at:?}");
            assert!(step(&r.net, &mut forks, 0.0, &mut p, -250.0, 0));
            assert!((facing(&r.net, p).0 - DVec3::new(0.0, 10.0, 0.0)).length() < 0.1);
            assert!(!step(&r.net, &mut forks, 0.0, &mut p, 2000.0, blinker), "the end of the track");
        }
    }

    /// Other tracks loaded round it: it stays on its own one, the parallel one 4 m beside it left alone.
    #[test]
    fn new_tracks_around_it_leave_it_where_it_is() {
        let mut r = RailDrive::default();
        r.set_net(line(1, &[(0.0, 0.0), (0.0, 100.0)]).into());
        r.at = track_for(&r.net, DVec3::new(0.0, 60.0, 0.0), 180.0, 5.0);
        let was = facing(&r.net, r.at.unwrap());
        let mut lanes: Vec<Lane> = line(9, &[(4.0, 0.0), (4.0, 100.0)]).into();
        lanes.extend(line(1, &[(0.0, 0.0), (0.0, 100.0)]));
        lanes.extend(line(2, &[(0.0, 100.0), (0.0, 200.0)]));
        r.set_net(lanes);
        assert_eq!(facing(&r.net, r.at.unwrap()), was);
        // its own track missing while a tile is on its way in: it does not fall off, and is on it again once it is back
        r.set_net(line(5, &[(500.0, 0.0), (500.0, 100.0)]).into());
        assert_eq!(facing(&r.net, r.at.unwrap()), was);
        r.set_net(line(1, &[(0.0, 0.0), (0.0, 100.0)]).into());
        assert_eq!(facing(&r.net, r.at.unwrap()), was);
        // carried away, it looks for a track anew
        r.lift();
        assert!(!r.on_track());
    }
}
