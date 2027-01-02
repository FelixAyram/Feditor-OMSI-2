//! The town the people on foot live in: how many there are for the place and the hour, what each is out for (to work, a
//! walk, a run), the rain (umbrellas, a roof to wait under, quicker steps) and the police on their beat. Part of `folk`.
//! Nothing here runs in the dry with nobody about; who does what follows from the person's number and the clock alone.

use std::collections::HashSet;
use std::sync::Arc;

use omsi_sim::people::pednet::crosses_street;
use omsi_sim::traffic::Network;

use super::life::{place_of, walks_on};
use super::*;
use crate::traits::Traits;

/// How many are about at each hour, against an ordinary midday.
const HOURS: [f32; 24] = [0.12, 0.07, 0.05, 0.04, 0.06, 0.15, 0.4, 0.8, 1.1, 1.0, 0.95, 1.0, 1.15, 1.15, 1.0, 1.0, 1.1, 1.3, 1.35, 1.15, 0.8, 0.55, 0.35, 0.2];
/// Who stops on the way, at once at the most.
const STOPS: usize = 14;
/// A call for a policeman every time their beat changes, this often (of 1).
const CALLED: f32 = 0.05;

pub fn by_hour(hour: f64) -> f32 {
    let h = hour.rem_euclid(24.0);
    let k = h.floor();
    let (a, b) = (HOURS[k as usize % 24], HOURS[(k as usize + 1) % 24]);
    a + (b - a) * (h - k) as f32
}

/// How busy a place is by the buses that call there in an hour of the day: 1 an ordinary street with eight, a third at
/// the edge of town, 2.5 before a big station.
pub fn by_place(buses_an_hour: f32) -> f32 {
    (0.45 + 0.5 * (1.0 + buses_an_hour.max(0.0) / 4.0).ln()).min(3.0)
}

/// How many of those who would be about stay in for the weather (`rain` 0..1).
pub fn by_weather(rain: f32, snow: bool) -> f32 {
    1.0 - rain.clamp(0.0, 1.0) * if snow { 0.3 } else { 0.5 }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Out {
    /// To work or home: quick, stops for nothing.
    Work,
    Errand,
    /// For the walk: slow, stops often.
    Walk,
    Run,
}

/// What somebody is out for at that hour.
pub fn out_for(id: u32, t: &Traits, age: f32, hour: f64, wet: bool) -> Out {
    let h = hour.rem_euclid(24.0);
    let r = dice(id as u64, 540);
    let rush = (6.5..9.5).contains(&h) || (16.5..19.5).contains(&h);
    if !wet && (16.0..55.0).contains(&age) && ((6.0..9.0).contains(&h) || (17.5..21.5).contains(&h)) && r < 0.035 {
        Out::Run
    } else if rush && (18.0..66.0).contains(&age) && r < 0.35 + 0.4 * t.hurry {
        Out::Work
    } else if r > if (15.0..22.0).contains(&h) { 0.68 } else { 0.82 } {
        Out::Walk
    } else {
        Out::Errand
    }
}

#[derive(Clone, Copy)]
struct Stop {
    until: f64,
    /// What they do with their hands: 0 nothing, 1 the watch, 2 the phone.
    hands: u8,
}

/// Under a roof, or on the way there.
#[derive(Clone, Copy)]
struct Shelter {
    at: DVec3,
    face: f64,
    since: f64,
    until: f64,
}

#[derive(Clone, Copy, PartialEq)]
enum Beat {
    Walks,
    Stands,
    /// On the radio; then they are off in a hurry.
    Called,
    Hurries,
}

#[derive(Default)]
pub struct City {
    pub rain: f32,
    pub snow: bool,
    /// How many police are wanted near the player.
    pub police: usize,
    /// The figures that have a uniform (their type's address).
    pub uniforms: HashSet<usize>,
    /// Places under a roof: where, and which way one looks out.
    pub roofs: Arc<Vec<(DVec3, f64)>>,
    /// Since when it rains, or has not.
    wet: Option<f64>,
    dry_since: f64,
    /// Under a roof as they stand.
    covered: HashSet<u32>,
    stops: HashMap<u32, Stop>,
    shelters: HashMap<u32, Shelter>,
    /// Who has been under a roof, or found none: they walk on in the wet.
    soaked: HashSet<u32>,
    /// Their own step (m/s), the hour's part left out.
    paces: HashMap<u32, f64>,
    beats: HashMap<u32, (Beat, f64)>,
    next: f64,
    next_beat: f64,
}

impl City {
    pub fn is_police(&self, id: u32) -> bool {
        self.beats.contains_key(&id)
    }

    /// Who stands about for a while: they come back to the pavements, nobody has to take their place.
    pub fn standing(&self) -> usize {
        self.stops.len() + self.shelters.len() + self.beats.values().filter(|b| matches!(b.0, Beat::Stands | Beat::Called)).count()
    }

    pub fn weather(&mut self, rain: f32, snow: bool) {
        (self.rain, self.snow) = (if rain.is_finite() { rain.clamp(0.0, 1.0) } else { 0.0 }, snow);
    }

    /// Has an umbrella with them: most when it rains, few in the snow.
    fn has_umbrella(&self, id: u32) -> bool {
        !self.is_police(id) && dice(id as u64, 541) < if self.snow { 0.15 } else { 0.62 }
    }

    /// Is it up? Not everybody opens it at the first drop, nor shuts it at the last.
    pub fn umbrella(&self, id: u32, time: f64) -> bool {
        let slow = 1.0 + 11.0 * dice(id as u64, 542) as f64;
        let out = match self.wet {
            Some(since) => time - since > slow,
            None => self.dry_since > 0.0 && time - self.dry_since < slow,
        };
        out && self.has_umbrella(id) && !self.covered.contains(&id)
    }

    /// What somebody who stopped, or a policeman, does with their hands: which (`Fx::hands`) and how far into it.
    pub fn hands(&self, id: u32, time: f64) -> Option<(u8, f32)> {
        let left = |until: f64| (((until - time) * 2.0).clamp(0.0, 1.0)) as f32;
        if let Some((Beat::Called, until)) = self.beats.get(&id) {
            return Some((4, left(*until)));
        }
        self.stops.get(&id).filter(|s| s.hands != 0).map(|s| (s.hands, left(s.until)))
    }
}

/// On a pavement known to cross nothing.
fn safe(sim: &PeopleSim, net: Option<&Network>, q: &Person) -> bool {
    let State::Strolling(w) = &q.state else { return false };
    let Some(l) = w.legs.get(w.leg) else { return false };
    let (Some(net), Some(ped)) = (net, &sim.ped) else { return false };
    w.held <= 0.0 && net.lanes.get(l.lane).is_some_and(|n| n.traffic_light.is_none()) && ped.crossings.get(&l.lane).is_some_and(|c| c.is_empty())
}

fn stands(q: &mut Person) {
    (q.state, q.vel) = (State::Idle, DVec2::ZERO);
}

impl Folk {
    pub(super) fn town(&mut self, sim: &mut PeopleSim, net: Option<&Network>) {
        let now = sim.time;
        let c = &mut self.city;
        match (c.rain > 0.02, c.wet) {
            (true, None) => c.wet = Some(now),
            (false, Some(_)) => (c.wet, c.dry_since) = (None, now),
            _ => {}
        }
        if now < c.next && now > c.next - 5.0 {
            return;
        }
        c.next = now + 0.5;
        let there: HashSet<u32> = sim.people.iter().map(|q| q.id).collect();
        c.stops.retain(|id, _| there.contains(id));
        c.paces.retain(|id, _| there.contains(id));
        c.beats.retain(|id, _| there.contains(id));
        c.shelters.retain(|id, _| there.contains(id));
        c.soaked.retain(|id| there.contains(id));
        let wet = c.wet.is_some();
        c.covered.clear();
        if wet && !c.roofs.is_empty() {
            for q in sim.people.iter().filter(|q| q.place == Place::Ground && q.vel.length_squared() < 0.04) {
                if c.roofs.iter().any(|r| (r.0 - q.position).truncate().length_squared() < 0.81 && (r.0.z - q.position.z).abs() < 1.5) {
                    c.covered.insert(q.id);
                }
            }
        }
        if !wet {
            c.soaked.clear();
        }
        self.paces(sim, wet);
        self.stops(sim, net, wet);
        self.shelters(sim, net, wet);
        self.beats(sim, net);
    }

    /// Somebody lies on the ground, or goes to whoever does.
    fn busy(&self, id: u32) -> bool {
        self.more.fallen.contains_key(&id) || self.more.helps(id) || self.lives.get(&id).is_some_and(|l| l.body.is_some())
    }

    fn paces(&mut self, sim: &mut PeopleSim, wet: bool) {
        let hour = sim.time_of_day / 3600.0;
        for i in 0..sim.people.len() {
            let id = sim.people[i].id;
            // (their own step is theirs once `gait` has given it to them)
            if !sim.at_leisure(i) || !self.lives.get(&id).is_some_and(|l| l.paced) || self.busy(id) {
                continue;
            }
            let c = &mut self.city;
            let up = c.umbrella(id, sim.time);
            let q = &mut sim.people[i];
            let own = *c.paces.entry(id).or_insert(q.pace);
            let want = match c.beats.get(&id) {
                Some((Beat::Hurries, _)) => 2.5,
                Some(_) => own.min(1.05),
                None => match out_for(id, &Traits::person(id).aged(q.age), q.age, hour, wet) {
                    Out::Run => 2.4 + 0.7 * dice(id as u64, 543) as f64,
                    Out::Work => own * 1.18,
                    Out::Errand => own,
                    Out::Walk => own * 0.86,
                },
            };
            // (without an umbrella one makes haste)
            q.pace = want * if !wet || c.is_police(id) { 1.0 } else if up { 1.06 } else { 1.3 };
        }
    }

    /// Now and then somebody stops: a message, the hour, a look round.
    fn stops(&mut self, sim: &mut PeopleSim, net: Option<&Network>, wet: bool) {
        const EACH: f64 = 40.0;
        let (now, hour) = (sim.time, sim.time_of_day / 3600.0);
        let over: Vec<u32> = self.city.stops.iter().filter(|(id, s)| s.until <= now || self.busy(**id)).map(|(id, _)| *id).collect();
        for id in over {
            self.city.stops.remove(&id);
            if let Some(i) = place_of(sim, id).filter(|&i| matches!(sim.people[i].state, State::Idle)).filter(|_| !self.busy(id)) {
                walks_on(&mut sim.people[i]);
            }
        }
        for i in 0..sim.people.len() {
            if self.city.stops.len() >= STOPS {
                break;
            }
            let q = &sim.people[i];
            let (id, age) = (q.id, q.age);
            let at = now + id as f64 * 7.31;
            // (once in each turn of theirs, as it begins)
            if at.rem_euclid(EACH) > 0.6 || !sim.at_leisure(i) || self.city.is_police(id) || self.busy(id) {
                continue;
            }
            if !self.lives.get(&id).is_some_and(|l| l.kind == Kind::Plain) || wet && !self.city.umbrella(id, now) {
                continue;
            }
            let often = match out_for(id, &Traits::person(id).aged(age), age, hour, wet) {
                Out::Walk => 0.24,
                Out::Errand => 0.09,
                _ => 0.0,
            };
            let turn = (at / EACH).floor() as u64;
            let throw = |salt: u64| dice(id as u64 ^ turn << 20, salt);
            if throw(544) >= often || !safe(sim, net, q) {
                continue;
            }
            let r = throw(545);
            let (hands, long) = if r < 0.55 { (2, 9.0 + 22.0 * throw(546) as f64) } else if r < 0.7 { (1, 3.0) } else { (0, 5.0 + 9.0 * throw(546) as f64) };
            let q = &mut sim.people[i];
            if hands == 0 {
                // (something over there)
                let h = q.heading.to_radians() + (throw(547) as f64 - 0.5) * 3.6;
                let to = q.position + DVec3::new(h.sin(), h.cos(), 0.0) * 12.0;
                if let Some(l) = self.lives.get_mut(&id) {
                    l.gaze = Some((to, now + long));
                }
            }
            stands(q);
            self.city.stops.insert(id, Stop { until: now + long, hands });
        }
    }

    /// Who is caught without an umbrella near a roof waits there till it is over, or till they have had enough.
    fn shelters(&mut self, sim: &mut PeopleSim, net: Option<&Network>, wet: bool) {
        let now = sim.time;
        let mut all = std::mem::take(&mut self.city.shelters);
        all.retain(|&id, s| {
            let Some(i) = place_of(sim, id) else { return false };
            if self.busy(id) || !matches!(sim.people[i].state, State::Idle | State::Leaving { .. } | State::Standing) {
                return false;
            }
            if !wet {
                s.until = s.until.min(now + 2.0 + 14.0 * dice(id as u64, 548) as f64);
            }
            // (whoever waits for the bus there goes before)
            let taken = sim.people.iter().any(|o| o.id != id && matches!(o.state, State::Pax(_)) && (o.position - s.at).truncate().length_squared() < 0.16);
            let q = &mut sim.people[i];
            let d = (s.at - q.position).truncate();
            if now > s.until || taken || d.length() > 0.5 && now - s.since > 30.0 {
                walks_on(q);
                return false;
            }
            if d.length() > 0.35 {
                (q.state, q.t_state, q.pace) = (State::Leaving { to: s.at }, 0.0, 2.0);
                if q.stuck > 1.0 {
                    q.ghost = 1.0;
                }
            } else {
                stands(q);
                q.heading = s.face;
            }
            true
        });
        self.city.shelters = all;
        if !wet || self.city.rain < 0.25 || self.city.snow || self.city.roofs.is_empty() {
            return;
        }
        let Some(net) = net else { return };
        let roofs = self.city.roofs.clone();
        let mut new = 0;
        for i in 0..sim.people.len() {
            let (id, at) = (sim.people[i].id, sim.people[i].position);
            if new >= 3 || self.city.shelters.len() >= 24 {
                break;
            }
            if !sim.at_leisure(i) || self.city.has_umbrella(id) || self.city.is_police(id) || self.city.soaked.contains(&id) || self.busy(id) {
                continue;
            }
            // (their mind is made up before the first roof: not everybody minds)
            if dice(id as u64, 549) > 0.7 {
                self.city.soaked.insert(id);
                continue;
            }
            let free = |r: &DVec3| {
                !sim.people.iter().any(|o| o.id != id && (o.position - *r).truncate().length_squared() < 0.3) && !self.city.shelters.values().any(|s| (s.at - *r).truncate().length_squared() < 0.3)
            };
            let best = roofs
                .iter()
                .filter(|r| (r.0 - at).truncate().length_squared() < 900.0 && (r.0.z - at.z).abs() < 2.0)
                .filter(|r| free(&r.0) && !crosses_street(net, at.truncate(), r.0.truncate()))
                .min_by(|a, b| (a.0 - at).length_squared().total_cmp(&(b.0 - at).length_squared()));
            let Some(&(to, face)) = best else { continue };
            self.city.soaked.insert(id);
            (sim.people[i].state, sim.people[i].t_state) = (State::Leaving { to }, 0.0);
            self.city.shelters.insert(id, Shelter { at: to, face, since: now, until: now + 90.0 + 240.0 * dice(id as u64, 550) as f64 });
            new += 1;
        }
    }

    /// The police on foot: a walk, a stand at some corner, and now and then a call.
    fn beats(&mut self, sim: &mut PeopleSim, net: Option<&Network>) {
        let now = sim.time;
        let ids: Vec<u32> = self.city.beats.keys().copied().collect();
        let hurt: Vec<DVec3> = self.more.fallen.values().map(|f| f.place()).collect();
        for id in ids {
            let (Some(i), Some(&(beat, until))) = (place_of(sim, id), self.city.beats.get(&id)) else { continue };
            if self.busy(id) {
                continue;
            }
            let still = matches!(beat, Beat::Stands | Beat::Called);
            let wanted = still && hurt.iter().any(|h| (*h - sim.people[i].position).length() < 40.0);
            if now < until && !wanted {
                if beat == Beat::Stands {
                    // (they look about, slowly)
                    let q = &mut sim.people[i];
                    let turn = ((now + id as f64) / 6.0).floor() as u64;
                    let h = q.heading.to_radians() + (dice(id as u64 ^ turn << 20, 551) as f64 - 0.5) * 2.4;
                    let to = q.position + DVec3::new(h.sin(), h.cos(), 0.0) * 15.0;
                    if let Some(l) = self.lives.get_mut(&id) {
                        l.gaze = Some((to, now + 1.0));
                    }
                }
                continue;
            }
            let r = dice(id as u64 ^ (now as u64) << 20, 552);
            let next = if wanted {
                (Beat::Walks, now + 30.0)
            } else {
                match beat {
                    Beat::Called => (Beat::Hurries, now + 45.0),
                    Beat::Walks if !safe(sim, net, &sim.people[i]) => (Beat::Walks, now + 1.0),
                    Beat::Walks if r < CALLED => (Beat::Called, now + 6.0),
                    Beat::Walks => (Beat::Stands, now + 25.0 + 70.0 * dice(id as u64 ^ (now as u64) << 20, 553) as f64),
                    _ => (Beat::Walks, now + 40.0 + 60.0 * r as f64),
                }
            };
            let q = &mut sim.people[i];
            match next.0 {
                Beat::Stands | Beat::Called => stands(q),
                _ if still && matches!(q.state, State::Idle) => walks_on(q),
                _ => {}
            }
            self.city.beats.insert(id, next);
        }
        if now < self.city.next_beat && now > self.city.next_beat - 5.0 {
            return;
        }
        self.city.next_beat = now + 2.0;
        if self.city.beats.len() >= self.city.police || self.city.uniforms.is_empty() {
            return;
        }
        // (somebody nobody looks at puts the uniform on)
        let new = (0..sim.people.len()).find(|&i| {
            let q = &sim.people[i];
            let hidden = !sim.seen(q.position) || sim.eye.is_some_and(|e| (e.pos - q.position).length() > 130.0);
            hidden
                && sim.at_leisure(i)
                && self.city.uniforms.contains(&(Arc::as_ptr(&q.ty) as usize))
                && kind_of(q.id, q.age, self.share) == Kind::Plain
                && !self.city.is_police(q.id)
                && !self.city.stops.contains_key(&q.id)
                && !self.more.alone.contains(&q.id)
                && !self.busy(q.id)
        });
        if let Some(i) = new {
            let id = sim.people[i].id;
            self.more.alone.insert(id);
            self.city.beats.insert(id, (Beat::Walks, now + 20.0 + 30.0 * dice(id as u64, 554) as f64));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_station_at_the_rush_is_full_and_the_edge_of_town_at_night_is_not() {
        assert!((by_place(8.0) * by_hour(11.0) - 1.0).abs() < 0.02);
        assert!(by_place(200.0) * by_hour(18.0) > 3.0);
        assert!(by_place(0.0) * by_hour(3.0) < 0.05);
        assert!((by_hour(23.999) - by_hour(0.0)).abs() < 0.01);
        assert!(by_weather(1.0, false) < by_weather(1.0, true) && by_weather(0.0, false) == 1.0);
    }

    #[test]
    fn most_go_to_work_in_the_morning_and_nobody_runs_in_the_rain() {
        let share = |hour: f64, wet: bool, what: Out| (1..4000u32).filter(|&id| out_for(id, &Traits::person(id), 35.0, hour, wet) == what).count() as f32 / 4000.0;
        assert!(share(8.0, false, Out::Work) > 0.4);
        assert_eq!(share(12.0, false, Out::Work), 0.0);
        assert!(share(8.0, false, Out::Run) > 0.01 && share(8.0, false, Out::Run) < 0.06);
        assert_eq!(share(8.0, true, Out::Run), 0.0);
        assert!(share(18.5, false, Out::Walk) > share(12.0, false, Out::Walk));
    }

    #[test]
    fn umbrellas_go_up_one_after_the_other_and_come_down_again() {
        let mut c = City { wet: Some(100.0), rain: 0.8, ..Default::default() };
        let up = |c: &City, time: f64| (1..1000u32).filter(|&id| c.umbrella(id, time)).count();
        assert_eq!(up(&c, 100.5), 0);
        let (some, all) = (up(&c, 105.0), up(&c, 115.0));
        assert!(some > 100 && some < all && (540..700).contains(&all));
        c.covered.extend(1..1000);
        assert_eq!(up(&c, 115.0), 0);
        c.covered.clear();
        (c.wet, c.dry_since) = (None, 200.0);
        assert!(up(&c, 200.5) == all && up(&c, 206.0) < all && up(&c, 213.0) == 0);
    }

    #[test]
    fn nobody_has_an_umbrella_up_who_never_saw_rain() {
        let c = City::default();
        assert!((1..500u32).all(|id| !c.umbrella(id, 3.0)));
    }

    #[derive(Default)]
    struct Flat {
        objects: omsi_sim::world_data::ObjectPlaces,
        collision: Arc<omsi_sim::collision::CollisionWorld>,
        parked: Arc<Vec<omsi_sim::collision::Obb>>,
    }

    impl World for Flat {
        fn root(&self) -> &std::path::Path {
            std::path::Path::new("/nonexistent")
        }
        fn map_dir(&self) -> &std::path::Path {
            self.root()
        }
        fn walk_height(&self, _: f64, _: f64) -> Option<f64> {
            Some(0.0)
        }
        fn walk_height_near(&self, _: f64, _: f64, _: f64) -> Option<f64> {
            Some(0.0)
        }
        fn has_ground(&self, _: f64, _: f64) -> bool {
            true
        }
        fn stop_exit_weight(&self, _: i64) -> f32 {
            0.0
        }
        fn stop_enter(&self, _: i64) -> (f32, f32) {
            (0.0, 0.0)
        }
        fn stop_side(&self, _: i64) -> f32 {
            0.0
        }
        fn stop_length(&self, _: i64) -> f32 {
            0.0
        }
        fn bus_stops(&self) -> &[(i64, DVec3, f64, String)] {
            &[]
        }
        fn waiting_places(&self) -> &[(i64, DVec3, f64, f32)] {
            &[]
        }
        fn object_positions(&self) -> &omsi_sim::world_data::ObjectPlaces {
            &self.objects
        }
        fn collision(&self) -> &Arc<omsi_sim::collision::CollisionWorld> {
            &self.collision
        }
        fn parked_boxes(&self) -> &Arc<Vec<omsi_sim::collision::Obb>> {
            &self.parked
        }
        fn tiles_generation(&self) -> u64 {
            0
        }
    }

    /// Twenty on a pavement of 200 m, nobody looking.
    fn street() -> (PeopleSim, Network, Folk) {
        use omsi_sim::human::HumanType;
        use omsi_sim::people::pednet::{Leg, PedNet, PedWalk};
        use omsi_sim::traffic::LaneKind;
        static N: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
        let dir = std::env::temp_dir().join(format!("feditor-town-{}-{}", std::process::id(), N.fetch_add(1, std::sync::atomic::Ordering::Relaxed)));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("person.hum"), "[model]\nmodel.cfg\n").unwrap();
        std::fs::write(dir.join("model.cfg"), "").unwrap();
        let ty = Arc::new(HumanType::load(&dir.join("person.hum")).unwrap());
        std::fs::remove_dir_all(&dir).unwrap();
        let mut net = Network::default();
        net.lanes.push(omsi_sim::traffic::LaneBuilder::polyline(vec![DVec3::ZERO, DVec3::Y * 200.0], LaneKind::Sidewalk, 2.5));
        let mut sim = PeopleSim::new(std::path::Path::new("/nonexistent"), 60);
        let mut ped = PedNet::build(&net);
        ped.crossings.insert(0, Vec::new());
        sim.ped = Some(ped);
        sim.types.push(ty);
        let mut folk = Folk::new(0.0, true);
        for k in 0..20 {
            let at = DVec3::new(0.0, 5.0 + 9.0 * k as f64, 0.0);
            let walk = PedWalk::new(vec![Leg { lane: 0, a: 5.0, b: 200.0 }], true, 0.4);
            let i = sim.spawn_as(&Flat::default(), at, 0.0, State::Strolling(walk), Some(0)).unwrap();
            let mut l = Life::new(Kind::Plain);
            l.paced = true;
            folk.lives.insert(sim.people[i].id, l);
        }
        sim.time_of_day = 12.0 * 3600.0;
        (sim, net, folk)
    }

    /// What sixty people on a pavement cost, by the clock: `cargo test --release --lib -- bench_ --ignored --nocapture
    /// --test-threads 1`.
    #[test]
    #[ignore = "a measurement"]
    fn bench_pavement() {
        use omsi_sim::people::pednet::{Leg, PedWalk};
        let (mut sim, net, mut folk) = street();
        let _ = &net;
        let (world, mut took, mut n) = (Flat::default(), Vec::new(), 0);
        for step in 0..3000usize {
            sim.time += 0.05;
            let t = std::time::Instant::now();
            folk.step(&mut sim, &world, None, None, 0.05, Me::default(), 0, &[], &[]);
            if step > 200 {
                took.push(t.elapsed().as_secs_f64() * 1e6);
                n += sim.people.len();
            }
        }
        let mean = took.iter().sum::<f64>() / took.len() as f64;
        took.sort_by(f64::total_cmp);
        println!("BENCH pavement people={} mean={mean:.1}us p50={:.1} p99={:.1}", n / took.len(), took[took.len() / 2], took[took.len() * 99 / 100]);
    }

    #[test]
    fn some_who_stroll_have_a_dog_and_keep_it() {
        let (sim, _, mut folk) = street();
        folk.dog_share = 0.4;
        folk.walks_dogs(&sim);
        let with = |sim: &PeopleSim, folk: &Folk| -> Vec<u32> { sim.people.iter().filter(|p| folk.fx(p, 0.0).is_some_and(|f| f.lead)).map(|p| p.id).collect() };
        let first = with(&sim, &folk);
        assert!((1..=12).contains(&first.len()), "{first:?}");
        // (more would have one now, but not those who came without)
        folk.dog_share = 0.9;
        folk.walks_dogs(&sim);
        assert_eq!(with(&sim, &folk), first);
        folk.dog_share = 0.0;
        folk.walks_dogs(&sim);
        assert!(with(&sim, &folk).is_empty());
    }

    fn goes_on(sim: &mut PeopleSim, net: &Network, folk: &mut Folk, secs: f64, mut each: impl FnMut(&PeopleSim, &Folk)) {
        use omsi_sim::people::pednet::{Leg, PedWalk};
        for _ in 0..(secs * 4.0) as usize {
            sim.time += 0.25;
            folk.town(sim, Some(net));
            for q in &mut sim.people {
                // (openOMSI's part: they get where they go, and back to the pavement)
                match q.state {
                    State::Leaving { to } => q.position += (to - q.position).clamp_length_max(0.5),
                    State::Standing => q.state = State::Strolling(PedWalk::new(vec![Leg { lane: 0, a: 5.0, b: 200.0 }], true, 0.4)),
                    _ => {}
                }
            }
            each(sim, folk);
        }
    }

    #[test]
    fn some_stop_on_the_way_and_all_walk_on() {
        let (mut sim, net, mut folk) = street();
        let (mut most, mut all) = (0, HashSet::new());
        goes_on(&mut sim, &net, &mut folk, 900.0, |sim, folk| {
            let still = sim.people.iter().filter(|q| matches!(q.state, State::Idle)).count();
            assert_eq!(still, folk.city.standing());
            most = most.max(still);
            all.extend(folk.city.stops.keys().copied());
        });
        assert!(all.len() > 8 && most < 12, "{} stopped, {most} at once", all.len());
    }

    #[test]
    fn who_has_no_umbrella_waits_under_a_roof_and_goes_when_it_is_over() {
        let (mut sim, net, mut folk) = street();
        folk.city.roofs = Arc::new((0..4).map(|k| (DVec3::new(1.5, 60.0 + 20.0 * k as f64, 0.0), 90.0)).collect());
        folk.city.weather(0.8, false);
        let mut most = 0;
        goes_on(&mut sim, &net, &mut folk, 60.0, |sim, folk| {
            most = most.max(folk.city.shelters.len());
            for id in folk.city.shelters.keys() {
                assert!(!folk.city.has_umbrella(*id) && !folk.city.umbrella(*id, sim.time));
            }
        });
        let dry = sim.people.iter().filter(|q| (q.position.x - 1.5).abs() < 0.4 && matches!(q.state, State::Idle)).count();
        assert!((1..=4).contains(&most) && dry == most, "{most} went, {dry} there");
        folk.city.weather(0.0, false);
        goes_on(&mut sim, &net, &mut folk, 20.0, |_, _| {});
        assert!(folk.city.shelters.is_empty());
    }

    #[test]
    fn the_police_walk_and_stand_and_no_more_than_were_asked_for() {
        let (mut sim, net, mut folk) = street();
        folk.city.uniforms.insert(Arc::as_ptr(&sim.types[0]) as usize);
        folk.city.police = 3;
        let mut seen = [0usize; 4];
        goes_on(&mut sim, &net, &mut folk, 3600.0, |_, folk| {
            assert!(folk.city.beats.len() <= 3);
            for (b, _) in folk.city.beats.values() {
                seen[match b { Beat::Walks => 0, Beat::Stands => 1, Beat::Called => 2, Beat::Hurries => 3 }] += 1;
            }
        });
        assert!(folk.city.beats.len() == 3 && seen.iter().all(|n| *n > 0), "{seen:?}");
        assert!(folk.city.beats.keys().all(|id| !folk.city.has_umbrella(*id)));
    }
}
