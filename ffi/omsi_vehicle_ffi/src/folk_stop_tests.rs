//! The player's bus at a stop with the editor at the wheel: nobody asks it anything, and it can always leave.

use std::path::Path;
use std::sync::Arc;

use omsi_sim::collision::{CollisionWorld, Obb};
use omsi_sim::people::cabin::{Cabin, CabinAir};
use omsi_sim::people::pax::{Pax, PaxStop};
use omsi_sim::people::{CabinView, DutyTrip, State};
use omsi_sim::world_data::ObjectPlaces;

use super::*;

#[derive(Default)]
struct Flat {
    collision: Arc<CollisionWorld>,
    parked: Arc<Vec<Obb>>,
    objects: ObjectPlaces,
}

#[rustfmt::skip]
impl World for Flat {
    fn root(&self) -> &Path { Path::new("/nonexistent") }
    fn map_dir(&self) -> &Path { self.root() }
    fn walk_height(&self, _: f64, _: f64) -> Option<f64> { Some(0.0) }
    fn walk_height_near(&self, _: f64, _: f64, _: f64) -> Option<f64> { Some(0.0) }
    fn has_ground(&self, _: f64, _: f64) -> bool { true }
    fn stop_exit_weight(&self, _: i64) -> f32 { 0.5 }
    fn stop_enter(&self, _: i64) -> (f32, f32) { (1.0, 0.0) }
    fn stop_side(&self, _: i64) -> f32 { 1.0 }
    fn stop_length(&self, _: i64) -> f32 { 30.0 }
    fn bus_stops(&self) -> &[(i64, DVec3, f64, String)] { &[] }
    fn waiting_places(&self) -> &[(i64, DVec3, f64, f32)] { &[] }
    fn object_positions(&self) -> &ObjectPlaces { &self.objects }
    fn collision(&self) -> &Arc<CollisionWorld> { &self.collision }
    fn parked_boxes(&self) -> &Arc<Vec<Obb>> { &self.parked }
    fn tiles_generation(&self) -> u64 { 0 }
}

const STOP: i64 = 42;

/// A bus at its stop, its doors open, and who waits there: (id, whether it goes where they want).
fn at_a_stop(name: &str, who: &[(u32, bool)]) -> (PeopleSim, PlayerBusView) {
    let dir = std::env::temp_dir().join(format!("feditor-stop-{name}-{}", std::process::id()));
    std::fs::create_dir_all(&dir).unwrap();
    let places: String = (0..8).map(|k| format!("[passpos]\n{}\n{}\n1\n0.45\n0\n", if k % 2 == 0 { -0.8 } else { 0.8 }, k as f32 - 5.0)).collect();
    for (file, text) in [
        ("paths.cfg", "[pathpnt]\n1.1\n4\n0.4\n[pathpnt]\n0\n4\n0.4\n[pathpnt]\n0\n-4\n0.4\n[pathlink]\n0\n1\n[pathlink]\n1\n2\n".to_string()),
        ("cabin.cfg", format!("[entry]\n0\n{{noticketsale}}\n[exit]\n0\n{places}")),
        ("person.hum", "[model]\nmodel.cfg\n".into()),
        ("model.cfg", String::new()),
    ] {
        std::fs::write(dir.join(file), text).unwrap();
    }
    let bb = [2.5, 11.0, 3.0, 0.0, 0.0, 1.5];
    let def = omsi_vehicle::Vehicle { path: dir.join("bus.bus"), passenger_cabin: Some("cabin.cfg".into()), paths: Some("paths.cfg".into()), bounding_box: Some(bb), ..Default::default() };
    let cabin = Arc::new(Cabin::load_train(&[(&def, Vec3::ZERO, f32::INFINITY)]).unwrap());
    let ty = Arc::new(omsi_sim::human::HumanType::load(&dir.join("person.hum")).unwrap());
    std::fs::remove_dir_all(&dir).unwrap();

    let mut sim = PeopleSim::new(Path::new("/nonexistent"), 50);
    sim.types = vec![ty.clone()];
    sim.pool_types = 1;
    let world = Flat::default();
    let line = |n: &str| (n.to_string(), [n.to_string()].into_iter().collect());
    sim.stops.insert(STOP, PaxStop {
        name: "Here".into(), alias: String::new(), pos: DVec3::new(2.6, 0.0, 0.0), heading: 0.0, side: 0, gather: DVec3::new(3.2, 3.0, 0.0),
        spots: Vec::new(), taken: Vec::new(), enter_max: 1.0, enter_min: 0.0, length: 30.0, lane: None, was_near: true, near: true,
        clock_ms: 0.0, want: who.len(), factor: 1.0, buses: Vec::new(), dests: Vec::new(), lines: vec![line("End"), line("Elsewhere")],
    });
    for (k, &(id, goes)) in who.iter().enumerate() {
        let at = DVec3::new(4.0, k as f64 * 1.5, 0.0);
        let i = sim.spawn_as(&world, at, 0.0, State::Idle, None).unwrap();
        let mut p = Pax::new(1.1, 0.5);
        (p.task, p.stop, p.pos, p.line) = (Task::WaitingForBus, Some(STOP), at, Some(!goes as usize));
        p.dest = Some(if goes { "End" } else { "Elsewhere" }.into());
        (sim.people[i].id, sim.people[i].age, sim.people[i].state) = (id, 40.0, State::Pax(Box::new(p)));
    }
    sim.duty = Some((Arc::new(DutyTrip { name: "t".into(), departure: 0.0, terminus: "End".into(), public: true, stops: vec![(STOP, "Here".into(), true), (43, "Middle".into(), true), (44, "End".into(), true)] }), 0, false));
    let view = PlayerBusView {
        position: DVec3::ZERO, heading: 0.0, rot: Mat4::IDENTITY, speed: 0.0, speed_kmh: 0.0, a_trans: Vec3::ZERO, bounding_box: Some(bb), interior: 0.0,
        air: CabinAir::default(), given_ticket: None, terminus: None, tt_stop: None, act_busstop: String::new(), route: None,
        cabin: Some(CabinView { entry_open: vec![true; cabin.entries.len()], exit_open: vec![true; cabin.exits.len()], trailers: Vec::new(), places_off: Vec::new() }),
    };
    sim.player_cabin = Some(cabin);
    (sim, view)
}

/// `secs` at the stop. Returns what was asked.
fn stand(sim: &mut PeopleSim, folk: &mut Folk, view: &PlayerBusView, secs: f32) -> Vec<i32> {
    let world = Flat::default();
    let mut asked = Vec::new();
    for _ in 0..(secs / 0.05) as i32 {
        sim.tick_inner(0.05, &world, Some(view), None);
        folk.step(sim, &world, Some(view), None, 0.05, Me::default(), 0, &[], &["Elsewhere".into(), "Nowhere".into()]);
        asked.extend(folk.events.drain(..).filter(|e| e.kind == ASKS).map(|e| e.what));
    }
    asked
}

fn one(kind: Kind) -> u32 {
    // (and of those who ask whether the bus goes somewhere, or which line it is)
    (1..).find(|&i| kind_of(i, 40.0, 1.0) == kind && dice(i as u64, 503) < 0.14 && dice(i as u64, 506) < 0.7).unwrap()
}

fn inside(sim: &PeopleSim, id: u32) -> bool {
    sim.people.iter().any(|q| q.id == id && matches!(q.place, Place::Bus(BusId::Player, _)))
}

#[test]
fn nobody_asks_a_bus_the_editor_drives() {
    let (chair, blind, broad) = (one(Kind::Chair), one(Kind::Blind), one(Kind::Broad));
    let other = (broad + 1..).find(|&i| kind_of(i, 40.0, 1.0) == Kind::Chair && i != chair).unwrap();
    let who = [(chair, true), (blind, true), (broad, true), (other, false)];

    // the player at the wheel: they ask
    let (mut sim, view) = at_a_stop("player", &who);
    let mut folk = Folk::new(1.0, true);
    assert!(!stand(&mut sim, &mut folk, &view, 20.0).is_empty(), "the questions are for the player");

    // the editor takes the wheel in the middle of a question: it is dropped, and no other comes
    folk.driven = true;
    let asked = stand(&mut sim, &mut folk, &view, 1.0);
    assert!(asked.is_empty() && folk.open.is_none(), "{asked:?}");
    assert!(folk.lives.values().all(|l| !matches!(l.wait, Wait::Asked { .. } | Wait::Helps { .. })));

    // the editor at the wheel from the start: all of those it takes are in within the minute, without a word
    let (mut sim, view) = at_a_stop("editor", &who);
    let mut folk = Folk::new(1.0, true);
    folk.driven = true;
    let asked = stand(&mut sim, &mut folk, &view, 50.0);
    assert!(asked.is_empty(), "asked {asked:?}");
    for (id, goes) in who {
        assert_eq!(inside(&sim, id), goes, "{id} {:?}", kind_of(id, 40.0, 1.0));
    }
    // (whom it does not take waits on)
    assert!(sim.people.iter().any(|q| q.id == other && matches!(&q.state, State::Pax(p) if p.task == Task::WaitingForBus)));
}

#[test]
fn a_bus_the_editor_drives_is_let_go_after_a_minute() {
    // one after the other they come to the stop, without end
    let (mut sim, mut view) = at_a_stop("late", &[(1, true)]);
    let mut folk = Folk::new(0.0, true);
    folk.driven = true;
    stand(&mut sim, &mut folk, &view, STOP_MOST + 1.0);
    let world = Flat::default();
    for k in 0..3u32 {
        let at = DVec3::new(4.0, k as f64, 0.0);
        let i = sim.spawn_as(&world, at, 0.0, State::Idle, None).unwrap();
        let mut p = Pax::new(1.1, 0.5);
        (p.task, p.stop, p.pos, p.line, p.dest) = (Task::WaitingForBus, Some(STOP), at, Some(0), Some("End".into()));
        (sim.people[i].id, sim.people[i].state) = (100 + k, State::Pax(Box::new(p)));
    }
    stand(&mut sim, &mut folk, &view, 20.0);
    assert!((100..103).all(|id| !inside(&sim, id)), "nobody else gets on");
    let goes = |q: &Person| matches!(&q.state, State::Pax(p) if matches!(p.task, Task::ToBus | Task::WalkingToBus));
    assert!(!sim.people.iter().any(goes), "nobody at its doors");
    // it is off, and the next one takes them
    (view.speed, view.speed_kmh, view.position.y) = (8.0, 28.8, 200.0);
    stand(&mut sim, &mut folk, &view, 1.0);
    assert!(folk.left.is_empty());
    let kept = sim.people.iter().filter(|q| (100..103).contains(&q.id)).filter(|q| matches!(&q.state, State::Pax(p) if p.transfer_from.is_none())).count();
    assert_eq!(kept, 3, "they wait for the next bus");
}

#[test]
fn a_wheelchair_waits_for_the_ramp_or_for_a_hand() {
    let chair = one(Kind::Chair);
    // the ramp of the bus is down: straight in, without a word
    let (mut sim, view) = at_a_stop("ramp", &[(chair, true)]);
    let mut folk = Folk::new(1.0, true);
    (folk.ramp.has, folk.ramp.out) = (true, true);
    let asked = stand(&mut sim, &mut folk, &view, 30.0);
    assert!(!asked.contains(&RAMP_IN), "{asked:?}");
    assert!(inside(&sim, chair));

    // it is up: they ask, and stay out until it comes down
    let (mut sim, view) = at_a_stop("no-ramp", &[(chair, true)]);
    let mut folk = Folk::new(1.0, true);
    folk.ramp.has = true;
    let asked = stand(&mut sim, &mut folk, &view, 14.0);
    assert!(asked.contains(&RAMP_IN) && !inside(&sim, chair), "{asked:?}");
    folk.ramp.out = true;
    stand(&mut sim, &mut folk, &view, 20.0);
    assert!(inside(&sim, chair));

    // none, and nobody about: the driver is asked twice, and in the end they are lifted in
    let (mut sim, view) = at_a_stop("none", &[(chair, true)]);
    let mut folk = Folk::new(1.0, true);
    let asked = stand(&mut sim, &mut folk, &view, 170.0);
    assert_eq!(asked.iter().filter(|w| **w == RAMP_IN).count(), 2, "{asked:?}");
    assert!(inside(&sim, chair));

    // somebody who comes by pushes them in
    let of = |kind: Kind| (1..).find(|&i| kind_of(i, 40.0, 0.5) == kind).unwrap();
    let (chair, plain) = (of(Kind::Chair), of(Kind::Plain));
    let (mut sim, view) = at_a_stop("hand", &[(chair, true)]);
    let world = Flat::default();
    let mut folk = Folk::new(0.5, false);
    let i = sim.spawn_as(&world, DVec3::new(9.0, -6.0, 0.0), 0.0, State::Idle, None).unwrap();
    (sim.people[i].id, sim.people[i].age) = (plain, 40.0);
    let mut pushed = false;
    for _ in 0..(40.0 / 0.05) as i32 {
        // (at leisure as the helpers see it; there is no pavement here to stroll on)
        let free = sim.people.iter_mut().find(|q| q.id == plain && matches!(q.state, State::Idle | State::Standing)).filter(|_| !folk.pushes(plain));
        if let Some(q) = free {
            q.state = State::Strolling(omsi_sim::people::pednet::PedWalk::new(Vec::new(), true, 0.0));
        }
        folk.step(&mut sim, &world, Some(&view), None, 0.05, Me::default(), 0, &[], &[]);
        if let Some(q) = sim.people.iter_mut().find(|q| q.id == plain && matches!(q.state, State::Strolling(_))) {
            q.state = State::Idle;
        }
        sim.tick_inner(0.05, &world, Some(&view), None);
        pushed |= folk.pushes(plain) && folk.is_pushed(chair);
    }
    assert!(pushed && inside(&sim, chair), "pushed {pushed}");
    assert!(folk.lifts.is_empty() && !inside(&sim, plain));
}

/// What twelve people cost who wait, board and ride, by the clock.
#[test]
#[ignore = "a measurement"]
fn bench_bus_at_a_stop() {
    let who: Vec<(u32, bool)> = (1..=12).map(|k| (k * 37, k % 3 != 0)).collect();
    let (mut sim, view) = at_a_stop("bench", &who);
    let mut folk = Folk::new(0.3, false);
    let (world, mut took) = (Flat::default(), Vec::new());
    for _ in 0..4000 {
        let t = std::time::Instant::now();
        sim.tick_inner(0.05, &world, Some(&view), None);
        folk.step(&mut sim, &world, Some(&view), None, 0.05, Me::default(), 0, &[], &[]);
        took.push(t.elapsed().as_secs_f64() * 1e6);
    }
    let mean = took.iter().sum::<f64>() / took.len() as f64;
    took.sort_by(f64::total_cmp);
    println!("BENCH stop people={} mean={mean:.1}us p50={:.1} p99={:.1}", sim.people.len(), took[took.len() / 2], took[took.len() * 99 / 100]);
}
