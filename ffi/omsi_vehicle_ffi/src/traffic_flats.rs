//! Flat tyres: now and then a car of the traffic gets one. Its driver looks for a place where he is in nobody's way
//! (`ai_traffic::curb`, `out_of_the_way`), changes the wheel if there is a spare in the boot, else rings for help: a
//! breakdown truck comes from out of sight (one that is installed, else one of our own vans) and stands by it for a
//! while. The driver on foot is `breakdown`. Part of `traffic`.

use std::collections::HashMap;

use glam::{DVec2, DVec3};
use omsi_sim::ai_traffic::curb::{Flat, Phase, dice};
use omsi_sim::ai_traffic::model::AiCar;
use omsi_sim::ai_traffic::control::Removal;
use omsi_sim::ai_traffic::tow::Puller;
use omsi_sim::traffic::LaneKind;

use super::{OoTraffic, life, next_rng, own_cars, with_t};
use crate::say;

const LOOK: f32 = 0.5;
/// Whoever has found no place for so long has got somewhere on the rim: the next one may have his (s).
const LIMPS: f32 = 150.0;
/// This many at once with a flat tyre, at the most.
const AT_ONCE: usize = 3;
/// Help is sent this long after the car has stopped, and tried again so often; how long it works there (s).
const RINGS: f32 = 20.0;
const AGAIN: f32 = 5.0;
const WORKS: f32 = 55.0;
/// A breakdown truck of the traffic has the car on its cable so long after it has stopped ahead of it (s).
const CHAINS: f32 = 18.0;
/// ... and if nobody gets through for so long, the driver has managed by himself.
const NO_HELP: f32 = 300.0;
/// The log says so often how far it is on its way (s).
const TELLS: f32 = 30.0;

#[derive(Clone, Copy)]
struct Help {
    since: f32,
    next: f32,
    truck: Option<u64>,
    works: bool,
    /// Since when it stands there; it has the car on its hook, or is none that could.
    at: f32,
    tried: bool,
    /// When the log says next how it goes.
    told: f32,
}

pub struct Flats {
    /// The player has been called to this one: nobody else comes.
    pub mine: Option<u64>,
    /// Out of a hundred cars.
    pub pct: f32,
    next: f32,
    /// When a car gets its flat tyre; infinity: it does not.
    due: HashMap<u64, f32>,
    help: HashMap<u64, Help>,
}

impl Default for Flats {
    fn default() -> Self {
        Self { mine: None, pct: 1.0, next: 0.0, due: HashMap::new(), help: HashMap::new() }
    }
}

/// Does car `id` get one at `pct` in a hundred, how long after it came, and has it got a spare?
fn fate(id: u64, pct: f32) -> Option<(f32, bool)> {
    // (`dice` counts in ten thousandths)
    (dice(id, 131) * 100.0 < pct).then(|| (15.0 + 75.0 * dice(id, 132), dice(id, 133) < 0.6))
}

/// A car that may have one: small enough for a place at the kerb, with nothing else in hand.
fn may(c: &AiCar) -> bool {
    let m = c.vehicle.ty.def.mass;
    !c.is_bus() && !c.is_rail() && c.rider.is_none() && !c.on_call && c.helps.is_none() && c.state.route.is_empty()
        && c.towing.is_none() && c.vehicle.trailers.is_empty() && c.state.length <= 5.7 && !(4.5..100.0).contains(&m) && m < 4500.0
}

fn stands(c: &AiCar) -> bool {
    c.curb.as_ref().is_some_and(|k| matches!(k.phase, Phase::Parked | Phase::Double))
}

pub fn step(t: &mut OoTraffic, center: DVec3, forward: DVec3, dt: f32) {
    t.flats.next -= dt;
    if t.flats.next > 0.0 {
        return;
    }
    t.flats.next = LOOK;
    let (now, pct) = (t.sim.time, t.flats.pct);
    if t.flats.due.len() > t.sim.cars.len() * 2 + 64 {
        let on: std::collections::HashSet<u64> = t.sim.cars.iter().map(|c| c.id).collect();
        t.flats.due.retain(|id, _| on.contains(id));
    }
    for c in t.sim.cars.iter_mut().filter(|c| c.curb.is_none() && c.flat.is_some_and(|f| now - f.since > LIMPS)) {
        c.flat = None;
        say(0, &format!("traffic: car {} found no place to stand with its flat tyre", c.id));
    }
    let mut flat = t.sim.cars.iter().filter(|c| c.flat.is_some()).count();
    for c in t.sim.cars.iter_mut().filter(|c| may(c)) {
        let due = t.flats.due.entry(c.id).or_insert_with(|| fate(c.id, pct).map_or(f32::INFINITY, |f| now + f.0));
        if now < *due || flat >= AT_ONCE || c.flat.is_some() || c.curb.is_some() {
            continue;
        }
        *due = f32::INFINITY; // (one is enough)
        let Some((_, spare)) = fate(c.id, 100.0) else { continue };
        c.flat = Some(Flat { spare, takes: if spare { 70.0 + 45.0 * dice(c.id, 134) } else { NO_HELP }, fixed: false, since: now });
        c.curb_next = now;
        flat += 1;
        say(0, &format!("traffic: car {} has a flat tyre ({})", c.id, if spare { "a spare in the boot" } else { "no spare" }));
    }
    help(t, now, center, DVec2::new(forward.x, forward.y).normalize_or_zero());
    beacons(t);
}

/// Those without a spare who have stopped: help on the way, and at work.
fn help(t: &mut OoTraffic, now: f32, center: DVec3, f2: DVec2) {
    let mine = t.flats.mine;
    let need: Vec<(u64, usize, DVec3)> = t.sim.cars.iter().filter(|c| Some(c.id) != mine && c.flat.is_some_and(|f| !f.spare && !f.fixed) && stands(c)).map(|c| (c.id, c.state.lane, c.vehicle.position)).collect();
    let sim = &t.sim;
    t.flats.help.retain(|id, h| {
        let on = need.iter().any(|n| n.0 == *id);
        if !on {
            let how = match sim.cars.iter().find(|c| c.id == *id) {
                None => "it has left the road",
                Some(c) if c.tow.is_some() => "it is towed",
                Some(_) => "it drives on",
            };
            say(0, &format!("traffic: help for car {id} is over after {:.0} s: {how} (truck {:?}, there: {})", now - h.since, h.truck, h.works));
        }
        on
    });
    for (id, lane, at) in need {
        let h = *t.flats.help.entry(id).or_insert(Help { since: now, next: now + RINGS, truck: None, works: false, at: now, tried: false, told: now + TELLS });
        let truck = h.truck.and_then(|k| t.sim.cars.iter().position(|c| c.id == k && c.helps == Some(id)));
        let mut to = h;
        if now >= h.told {
            to.told = now + TELLS;
            let how = match truck.map(|k| &t.sim.cars[k]) {
                Some(c) => {
                    let (off, a) = ((c.vehicle.position - at).truncate(), (t.sim.cars.iter().find(|c| c.id == id).map_or(0.0, |c| c.vehicle.heading)).to_radians());
                    let f = DVec2::new(a.sin(), a.cos());
                    format!("truck {} is {:.0} m ahead, {:.1} m to the side, {:.1} m/s, stands {:.0} s ({}), at the kerb: {:?}, there: {}, hooked: {}", c.id, off.dot(f), off.dot(DVec2::new(f.y, -f.x)), c.state.speed, c.stopped, c.why.0, c.curb.as_ref().map(|q| q.phase), h.works, h.tried)
                }
                None if h.truck.is_some() => "the truck has given up".to_string(),
                None => "nobody could be sent yet".to_string(),
            };
            say(0, &format!("traffic: help for car {id} after {:.0} s: {how}", now - h.since));
        }
        match truck {
            Some(k) if !h.works && stands(&t.sim.cars[k]) => {
                // (there: both leave when it is done)
                (to.works, to.at) = (true, now);
                for id in [id, t.sim.cars[k].id] {
                    if let Some(q) = t.sim.cars.iter_mut().find(|c| c.id == id).and_then(|c| c.curb.as_mut()) {
                        q.until = now + WORKS + if id == h.truck.unwrap_or(0) { 6.0 } else { 0.0 };
                    }
                }
            }
            Some(k) if h.works && !h.tried && now - h.at > CHAINS => {
                let tid = t.sim.cars[k].id;
                // (somebody driving by between the two: again in a moment, for as long as it stands there)
                to.tried = !t.sim.cars[k].wrecker || t.sim.hook_up(id, Puller::Truck(tid));
                if to.tried && t.sim.cars[k].wrecker {
                    nobody_in(t, id);
                    say(0, &format!("traffic: car {id} goes on the hook of truck {tid}"));
                }
            }
            // (somebody is on his way: the driver waits for him, within reason)
            Some(_) if !h.works && now - h.since < NO_HELP * 2.0 => {
                if let Some(q) = t.sim.cars.iter_mut().find(|c| c.id == id).and_then(|c| c.curb.as_mut()) {
                    q.until = q.until.max(now + 20.0);
                }
            }
            None if !h.works && now >= h.next && now - h.since < NO_HELP * 0.9 => {
                to.next = now + AGAIN;
                to.truck = send(t, id, lane, at, center, f2);
            }
            _ => {}
        }
        t.flats.help.insert(id, to);
    }
}

/// Nobody sits in a car that is towed.
fn nobody_in(t: &mut OoTraffic, id: u64) {
    for seat in 0..4 {
        own_cars::sit(t, id, seat, None);
    }
    own_cars::ask_door(t, id, 0, own_cars::Ask::Shut);
}

/// A breakdown truck by its name.
fn tows(file: &str) -> bool {
    let f = file.to_lowercase();
    ["grua", "grúa", "abschlepp", "towtruck", "tow_truck", "pannenhilfe", "adac", "auxilio"].iter().any(|k| f.contains(k))
}

/// The amber lights of a truck of ours, going round while it helps.
fn beacons(t: &mut OoTraffic) {
    let all: Vec<(u64, bool)> = t.sim.cars.iter().filter(|c| own_cars::model_of(&c.vehicle.ty.def).is_some_and(|m| m.class == "grua")).map(|c| (c.id, c.helps.is_some() || c.towing.is_some())).collect();
    for (id, on) in all {
        if let Some(b) = own_cars::body_mut(t, id) {
            b.lamps.state = on as u8;
        }
    }
}

/// Help for car `id` on lane `lane`: put on the road out of sight, with its way there laid out.
fn send(t: &mut OoTraffic, id: u64, lane: usize, at: DVec3, center: DVec3, f2: DVec2) -> Option<u64> {
    let small = |ty: &omsi_sim::VehicleType| !(4.5..100.0).contains(&ty.def.mass) && ty.def.mass < 4500.0;
    let of = |f: &dyn Fn(&omsi_sim::VehicleType) -> bool| t.sim.types.iter().find(|x| x.2 == LaneKind::Street && small(&x.0) && f(&x.0)).map(|x| x.0.clone());
    let ty = of(&|x| own_cars::model_of(&x.def).is_some_and(|m| m.class == "grua"))
        .or_else(|| of(&|x| x.def.path.to_str().is_some_and(tows)))
        .or_else(|| of(&|x| own_cars::model_of(&x.def).is_some_and(|m| m.class == "furgoneta")))
        .or_else(|| of(&|x| own_cars::model_of(&x.def).is_some_and(|m| m.class == "pickup")))?;
    // where it can come from: an ordinary street, out of sight and not right beside the car
    // (sorted out first: of a dozen lanes drawn from all there are hardly one ever was, and nobody came for minutes)
    let mut from: Vec<(usize, f32)> = Vec::new();
    for li in t.sim.net.lanes_starting_near(at, 420.0) {
        let l = &t.sim.net.lanes[li];
        if li == lane || l.kind != LaneKind::Street || l.density <= 0.0 || l.no_cars || l.length() < 12.0 || l.traffic_light.is_some() || l.source == 2 {
            continue;
        }
        let s = l.length() * 0.4;
        let pos = l.at(s).0;
        let eye = (pos - center).truncate();
        let seen = eye.length() < 80.0 || (eye.length() < 280.0 && eye.normalize_or_zero().dot(f2) > 0.3);
        if !seen && (pos - at).length() >= 90.0 {
            from.push((li, s));
        }
    }
    // (from near by first: through a few hundred metres of queues and red lights it took longer than anybody waits)
    from.sort_by(|a, b| {
        let off = |x: &(usize, f32)| (t.sim.net.lanes[x.0].at(x.1).0 - at).length_squared();
        off(a).total_cmp(&off(b))
    });
    for k in 0..12 {
        if from.is_empty() {
            break;
        }
        let (most, few) = if k < 8 { (450.0, 12) } else { (900.0, usize::MAX) };
        let (li, s) = from.remove((next_rng(&mut t.rng) % from.len().min(few) as u64) as usize);
        let (pos, heading) = t.sim.net.lanes[li].at(s);
        if !t.sim.spawn_clear(&ty, pos, heading as f64) || !t.sim.spawn_gap(pos) {
            continue;
        }
        let Some(mut way) = t.sim.net.shortest_path(li, lane) else { continue };
        if way.iter().map(|&l| t.sim.net.lanes[l].length()).sum::<f32>() > most {
            continue;
        }
        // (and straight on for a bit: it stops ahead of the car)
        let (mut on, mut at) = (0.0, lane);
        while on < 130.0 && way.len() < 400 {
            let net = &t.sim.net;
            let h = net.lanes[at].end_heading();
            let turn = |l: &usize| (net.lanes[*l].start_heading() - h + 540.0).rem_euclid(360.0) - 180.0;
            let Some(&l) = net.lanes[at].next.iter().filter(|&&l| net.lanes[l].kind == LaneKind::Street && !way.contains(&l)).min_by(|a, b| turn(a).abs().total_cmp(&turn(b).abs())) else { break };
            way.push(l);
            on += net.lanes[l].length();
            at = l;
        }
        let parts = t.reader.parts(&ty)?;
        let seed = next_rng(&mut t.rng);
        let scheme = if ty.paint_schemes.is_empty() { None } else { own_cars::scheme(&t.sim, &ty, seed >> 8) };
        let vehicle = life::new_vehicle(t, &ty, scheme, &parts);
        let truck = t.sim.place_car(vehicle, LaneKind::Street, li, s, ty, seed, scheme, None, None, None);
        let OoTraffic { sim, .. } = t;
        let c = sim.cars.iter_mut().find(|c| c.id == truck)?;
        c.state.set_route(&sim.net, way, s);
        c.wrecker = own_cars::model_of(&c.vehicle.ty.def).is_some_and(|m| m.class == "grua") || c.vehicle.ty.def.path.to_str().is_some_and(tows);
        (c.helps, c.curb_next) = (Some(id), 0.0);
        say(0, &format!("traffic: help for car {id} is on its way ({truck})"));
        return Some(truck);
    }
    None
}

/// What the editor's window says of car `c`: 8 looks for a place with a flat tyre, 9 its wheel is changed, 10 waits for
/// help, 11 is the help, 12 a truck with a car on its hook, 13 that car; 0 none of it.
pub fn state(c: &AiCar) -> i32 {
    match c.flat {
        _ if c.towing.is_some() => 12,
        _ if c.tow.is_some() => 13,
        _ if c.helps.is_some() => 11,
        Some(f) if f.fixed => 0,
        Some(f) if stands(c) => if f.spare { 9 } else { 10 },
        Some(_) => 8,
        None => 0,
    }
}

/// How many of a hundred cars get a flat tyre (0..20).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_set_flats(t: *mut OoTraffic, pct: f32) {
    with_t(t, (), |t| {
        let pct = if pct.is_finite() { pct.clamp(0.0, 20.0) } else { 0.0 };
        if pct != t.flats.pct {
            t.flats.pct = pct;
            t.flats.due.clear();
        }
    })
}

// ---- the player's own breakdown truck

/// A car for the player to tow within `radius` m of x, y: one that has broken down there, else one put there at the kerb
/// (not `near` m or less from it). It waits for him alone, until `oo_traffic_tow_end`. Its id, 0: none, no street there
/// (ask again). `out4`: x, y, z and the way it faces (deg).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tow_call(t: *mut OoTraffic, x: f64, y: f64, radius: f64, near: f64, out4: *mut f64) -> u64 {
    with_t(t, 0, |t| {
        let at = DVec2::new(x, y);
        let off = |c: &AiCar| (c.vehicle.position.truncate() - at).length();
        let there = t.sim.cars.iter().filter(|c| c.flat.is_some_and(|f| !f.spare && !f.fixed) && stands(c) && !t.flats.help.get(&c.id).is_some_and(|h| h.truck.is_some()));
        let found = there.filter(|c| (near..radius).contains(&off(c))).min_by(|a, b| off(a).total_cmp(&off(b))).map(|c| c.id);
        let Some(id) = found.or_else(|| break_down(t, at, radius, near)) else { return 0 };
        t.flats.mine = Some(id);
        let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) else { return 0 };
        if let Some(q) = c.curb.as_mut() {
            q.until = f32::INFINITY;
        }
        if !out4.is_null() {
            let p = c.vehicle.position;
            unsafe { std::ptr::copy_nonoverlapping([p.x, p.y, p.z, c.vehicle.heading].as_ptr(), out4, 4) };
        }
        id
    })
}

/// One of our own cars (else any of the map's) broken down at the kerb of a street round there.
fn break_down(t: &mut OoTraffic, at: DVec2, radius: f64, near: f64) -> Option<u64> {
    let fits = |ty: &omsi_sim::VehicleType| {
        let m = own_cars::model_of(&ty.def);
        ty.def.mass < 4500.0 && !(3.0..100.0).contains(&ty.def.mass) && ty.def.bounding_box.is_some_and(|b| (2.8..5.2).contains(&b[1])) && m.is_none_or(|m| m.class != "grua")
    };
    let all: Vec<_> = t.sim.types.iter().filter(|x| x.2 == LaneKind::Street && fits(&x.0)).map(|x| x.0.clone()).collect();
    let own: Vec<_> = all.iter().filter(|x| own_cars::model_of(&x.def).is_some()).cloned().collect();
    let from = if own.is_empty() { all } else { own };
    if from.is_empty() {
        return None;
    }
    let ty = from[(next_rng(&mut t.rng) % from.len() as u64) as usize].clone();
    let lanes = t.sim.net.lanes_starting_near(at.extend(0.0), radius + 150.0);
    let mut places: Vec<(f64, usize, f32)> = Vec::new();
    for li in lanes {
        let l = &t.sim.net.lanes[li];
        if l.kind != LaneKind::Street || l.density <= 0.0 || l.no_cars || l.source == 2 || l.length() < 50.0 {
            continue;
        }
        let mut s = 16.0;
        while s < l.length() - 36.0 {
            let d = (l.at(s).0.truncate() - at).length();
            if (near..radius).contains(&d) {
                places.push((d, li, s));
            }
            s += 9.0;
        }
    }
    places.sort_by(|a, b| a.0.total_cmp(&b.0));
    for (_, li, s) in places.into_iter().take(60) {
        let (pos, heading) = t.sim.net.lanes[li].at(s);
        if !t.sim.spawn_clear(&ty, pos, heading as f64) {
            continue;
        }
        let parts = t.reader.parts(&ty)?;
        let seed = next_rng(&mut t.rng);
        let scheme = if ty.paint_schemes.is_empty() { None } else { own_cars::scheme(&t.sim, &ty, seed >> 8) };
        let vehicle = life::new_vehicle(t, &ty, scheme, &parts);
        let id = t.sim.place_car(vehicle, LaneKind::Street, li, s, ty.clone(), seed, scheme, None, None, None);
        let i = t.sim.cars.iter().position(|c| c.id == id)?;
        if t.sim.broken_here(i) {
            say(0, &format!("traffic: car {id} has broken down, the player is called"));
            return Some(id);
        }
        let _ = t.sim.take_off(i, Removal::Finished);
    }
    None
}

/// Where the hook of the player's truck is and the way that faces (deg); `on` 0: he has none. Before each step.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tow_hook(t: *mut OoTraffic, on: i32, x: f64, y: f64, heading: f64) {
    with_t(t, (), |t| t.sim.player_hook = (on != 0 && x.is_finite() && y.is_finite()).then_some((DVec2::new(x, y), heading)))
}

/// Car `id` on the cable of the player's truck. 1: it is.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tow_start(t: *mut OoTraffic, id: u64) -> i32 {
    with_t(t, 0, |t| {
        let ok = t.sim.hook_up(id, Puller::Player);
        if ok {
            nobody_in(t, id);
        }
        ok as i32
    })
}

/// The player is through with car `id`. 0: he does not come (somebody else may); 1: it is delivered, and gone once
/// nobody sees it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tow_end(t: *mut OoTraffic, id: u64, delivered: i32) {
    with_t(t, (), |t| {
        if t.flats.mine == Some(id) {
            t.flats.mine = None;
        }
        let now = t.sim.time;
        let Some(c) = t.sim.cars.iter_mut().find(|c| c.id == id) else { return };
        if c.tow.is_some() {
            t.sim.unhook(id, true); // (left in the road or at the workshop: it goes either way)
        } else if delivered != 0 {
            c.gone = true;
        } else if let Some(q) = c.curb.as_mut() {
            q.until = now + 120.0;
        }
    })
}

/// How car `id` is: 0 gone, 1 it waits, 2 the hook would take it now, 3 on the cable, 4 on the hook and up. `out8`: x, y,
/// z, the way it faces (deg), from its middle to its nose, metres of cable, lifted 0..1, speed (m/s).
#[unsafe(no_mangle)]
pub extern "C" fn oo_traffic_tow_state(t: *mut OoTraffic, id: u64, out8: *mut f64) -> i32 {
    with_t(t, 0, |t| {
        let Some(c) = t.sim.cars.iter().find(|c| c.id == id) else { return 0 };
        let (p, w) = (c.vehicle.position, c.tow);
        if !out8.is_null() {
            let v = [p.x, p.y, p.z, c.vehicle.heading, c.state.front as f64, w.map_or(0.0, |w| w.cable as f64), w.map_or(0.0, |w| w.lift as f64), c.state.speed as f64];
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr(), out8, 8) };
        }
        match w {
            Some(w) if w.lift >= 1.0 => 4,
            Some(_) => 3,
            None if t.sim.player_hook.is_some_and(|(at, h)| t.sim.can_hook(id, Puller::Player, at, h)) => 2,
            None => 1,
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn so_many_in_a_hundred() {
        let n = |pct| (1..=20_000u64).filter(|id| fate(*id, pct).is_some()).count();
        assert_eq!(n(0.0), 0);
        assert!((120..290).contains(&n(1.0)), "{}", n(1.0));
        assert!((850..1150).contains(&n(5.0)), "{}", n(5.0));
        let spare = (1..=1000u64).filter(|id| fate(*id, 100.0).unwrap().1).count();
        assert!((540..660).contains(&spare), "{spare}");
    }

    #[test]
    fn a_breakdown_truck_goes_by_its_name() {
        assert!(tows("Vehicles\\Grua_Ford\\grua.ovh") && tows("Vehicles\\ADAC\\van.ovh"));
        assert!(!tows("Vehicles\\Feditor_Coches\\hatch_a.ovh"));
    }
}
