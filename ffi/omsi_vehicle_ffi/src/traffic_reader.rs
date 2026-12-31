//! What the traffic needs from the disk, read on threads of its own: a bus with its rear section took the
//! step it was read in from half a second to 14 s, and every car stood still meanwhile. The step asks, goes
//! on without it, and asks again.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, mpsc};
use std::time::Instant;

use omsi_sim::VehicleType;
use omsi_sim::traffic::TrafficLightController;
use omsi_vehicle::Hof;

use crate::{guard, say};

/// What is coupled behind a vehicle, nearest first, each with whether it is turned round.
pub type Parts = Vec<(Arc<VehicleType>, bool)>;

/// A timetable bus with all it takes to put one on the road.
pub struct Bus {
    pub ty: Arc<VehicleType>,
    pub parts: Arc<Parts>,
    /// Its depot file: the termini, codes and texts its signs show.
    pub hof: Option<Arc<Hof>>,
}

type Job = Box<dyn FnOnce() + Send>;

/// Jobs done one after the other on a thread that starts with the first of them; what is still to be done
/// when this goes is left.
#[derive(Default)]
pub struct Worker {
    left: Arc<AtomicBool>,
    jobs: Option<mpsc::Sender<Job>>,
}

impl Worker {
    pub fn run(&mut self, job: impl FnOnce() + Send + 'static) {
        if self.jobs.is_none() {
            let (tx, rx) = mpsc::channel::<Job>();
            let left = self.left.clone();
            let started = std::thread::Builder::new().name("traffic reader".into()).spawn(move || {
                for job in rx {
                    if left.load(Ordering::Relaxed) {
                        return;
                    }
                    guard((), job);
                }
            });
            if started.is_err() {
                return guard((), job);
            }
            self.jobs = Some(tx);
        }
        if let Some(tx) = &self.jobs {
            let _ = tx.send(Box::new(job));
        }
    }
}

impl Drop for Worker {
    fn drop(&mut self) {
        self.left.store(true, Ordering::Relaxed);
    }
}

pub fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

/// What has been read, by file (a depot file by the vehicle's folder); None: it cannot be.
#[derive(Default)]
struct Shelf {
    types: Mutex<HashMap<PathBuf, Option<Arc<VehicleType>>>>,
    parts: Mutex<HashMap<PathBuf, Arc<Parts>>>,
    hofs: Mutex<HashMap<PathBuf, Option<Arc<Hof>>>>,
    buses: Mutex<HashMap<String, Option<Arc<Bus>>>>,
    /// Crossings' light programs, by their `.sco`.
    lights: Mutex<HashMap<String, Option<TrafficLightController>>>,
    paints: Mutex<HashMap<Paint, Arc<String>>>,
}

/// A vehicle file and the paint scheme it is in.
type Paint = (PathBuf, Option<usize>);

impl Shelf {
    fn vehicle(&self, root: &Path, file: &Path) -> Result<Arc<VehicleType>, String> {
        let known = lock(&self.types).get(file).cloned();
        if let Some(t) = known {
            return t.ok_or_else(|| "it could not be read before".to_string());
        }
        let read = VehicleType::load_ai(root, file).map(Arc::new).map_err(|e| e.to_string());
        if let Ok(t) = &read {
            crate::warm_fonts(t);
        }
        lock(&self.types).insert(file.to_path_buf(), read.as_ref().ok().cloned());
        read
    }

    fn behind(&self, root: &Path, front: &Arc<VehicleType>) -> Arc<Parts> {
        let known = lock(&self.parts).get(&front.def.path).cloned();
        if let Some(p) = known {
            return p;
        }
        let parts: Arc<Parts> = Arc::new(crate::coupled_behind(front, |file| self.vehicle(root, file)));
        lock(&self.parts).insert(front.def.path.clone(), parts.clone());
        parts
    }

    /// What hangs on `front` one way, nearest first, as its couplings say (openOMSI `coupled_chain`).
    fn unit(&self, root: &Path, front: &Arc<VehicleType>, turned: bool, toward_back: bool) -> Parts {
        use omsi_vehicle::vehicle::{MAX_COUPLED_PARTS, chain_has_part, next_coupled};
        let (mut lead, mut rev) = (front.clone(), turned);
        let mut seen = vec![lead.def.path.clone()];
        let mut out = Parts::new();
        while out.len() < MAX_COUPLED_PARTS {
            let Some((path, r)) = next_coupled(&lead.def, rev, toward_back) else { break };
            if chain_has_part(&seen, &path) {
                break;
            }
            let Ok(t) = self.vehicle(root, &path) else { break };
            out.push((t.clone(), r));
            seen.push(path);
            (lead, rev) = (t, r);
        }
        out
    }

    /// A train: the cars its `.zug` lists (file, turned round or not), each with the others of its unit.
    fn train(&self, root: &Path, file: &str) -> Option<Bus> {
        let p = Path::new(file); // (the player's comes with its whole path)
        let text = std::fs::read(if p.is_absolute() { p.to_path_buf() } else { omsi_cfg::resolve_path(root, file) }).ok()?;
        let text: String = text.iter().map(|b| *b as char).collect();
        let lines: Vec<&str> = text.lines().map(str::trim).filter(|l| !l.is_empty()).collect();
        let mut cars = Parts::new();
        for c in lines.chunks(2) {
            match self.vehicle(root, &omsi_cfg::resolve_path(root, c[0])) {
                Ok(t) => cars.push((t, c.get(1).is_some_and(|f| *f == "1"))),
                Err(e) => say(1, &format!("traffic: train {file}: {}: {e}", c[0])),
            }
        }
        let ty = cars.first()?.0.clone();
        let mut parts = self.unit(root, &ty, false, true);
        for (t, turned) in &cars[1..] {
            let mut front = self.unit(root, t, *turned, false);
            front.reverse();
            parts.extend(front);
            parts.push((t.clone(), *turned));
            parts.extend(self.unit(root, t, *turned, true));
        }
        Some(Bus { ty, parts: Arc::new(parts), hof: None })
    }

    /// The depot file (.hof) a timetable bus of type `ty` runs with on this map: the one the map's ailists depot
    /// groups name ([aigroup_depot] / its hof), from the bus's own folder first, else anywhere (HOFs/, maps,
    /// vehicles); else the bus folder's depot file that belongs to the map by name (openOMSI `depot_like`, the
    /// map folder's name as the hint).
    fn depot(&self, map_dir: &Path, ty: &VehicleType) -> Option<Arc<Hof>> {
        let dir = ty.def.path.parent().map(Path::to_path_buf).unwrap_or_default();
        let known = lock(&self.hofs).get(&dir).cloned();
        if let Some(h) = known {
            return h;
        }
        let hof = crate::find_depot(map_dir, &dir).map(Arc::new);
        let what = hof.as_ref().map(|h| format!("with {} termini", h.termini.len())).unwrap_or_else(|| "none".into());
        say(0, &format!("traffic: timetable buses of {} use depot file {what}", dir.display()));
        lock(&self.hofs).insert(dir, hof.clone());
        hof
    }
}

/// The cars of a `.zug`, the first one first, each with whether it is turned round.
pub fn train_cars(root: &Path, file: &Path) -> Option<Parts> {
    let bus = Shelf::default().train(root, &file.to_string_lossy())?;
    // (each file once, read as the player's vehicle is, not as the traffic's)
    let mut known: HashMap<PathBuf, Arc<VehicleType>> = HashMap::new();
    let mut cars = Parts::new();
    for (t, turned) in std::iter::once((&bus.ty, false)).chain(bus.parts.iter().map(|p| (&p.0, p.1))) {
        let whole = match known.get(&t.def.path) {
            Some(w) => w.clone(),
            None => {
                let w = VehicleType::load(root, &t.def.path).map(Arc::new).unwrap_or_else(|_| t.clone());
                known.insert(t.def.path.clone(), w.clone());
                w
            }
        };
        cars.push((whole, turned));
    }
    Some(cars)
}

pub struct Reader {
    root: PathBuf,
    map_dir: PathBuf,
    shelf: Arc<Shelf>,
    /// The timetable's buses, and what is coupled behind the random traffic's: neither waits for the other.
    buses: Worker,
    others: Worker,
    /// Light programs and paint: a moment each, and a street or a car waits for them.
    small: Worker,
    asked: HashSet<String>,
    asked_parts: HashSet<PathBuf>,
    asked_lights: HashSet<String>,
    asked_paints: HashSet<Paint>,
}

impl Reader {
    /// `types`: the random traffic's. Those with nothing behind them, nearly all, may drive at once.
    pub fn new<'a>(root: &Path, map_dir: &Path, types: impl Iterator<Item = &'a Arc<VehicleType>>) -> Reader {
        let shelf = Shelf::default();
        for ty in types {
            if omsi_vehicle::vehicle::next_coupled(&ty.def, false, true).is_none() {
                lock(&shelf.parts).insert(ty.def.path.clone(), Arc::default());
            }
        }
        Reader {
            root: root.to_path_buf(),
            map_dir: map_dir.to_path_buf(),
            shelf: Arc::new(shelf),
            buses: Worker::default(),
            others: Worker::default(),
            small: Worker::default(),
            asked: HashSet::new(),
            asked_parts: HashSet::new(),
            asked_lights: HashSet::new(),
            asked_paints: HashSet::new(),
        }
    }

    /// What is coupled behind a vehicle of type `ty`; None: still being read.
    pub fn parts(&mut self, ty: &Arc<VehicleType>) -> Option<Arc<Parts>> {
        let known = lock(&self.shelf.parts).get(&ty.def.path).cloned();
        if known.is_none() && self.asked_parts.insert(ty.def.path.clone()) {
            let (shelf, root, ty) = (self.shelf.clone(), self.root.clone(), ty.clone());
            self.others.run(move || {
                let t0 = Instant::now();
                guard((), || {
                    shelf.behind(&root, &ty);
                });
                // (whatever became of it: the front alone, rather than asking for ever)
                lock(&shelf.parts).entry(ty.def.path.clone()).or_default();
                say(0, &format!("traffic: {} read whole in {} ms (on the reader's thread)", ty.def.path.display(), t0.elapsed().as_millis()));
            });
        }
        known
    }

    /// The timetable bus of file `file` (`ty`: when the random traffic has it already). None: still being
    /// read; Some(None): it cannot be.
    pub fn bus(&mut self, file: &str, ty: Option<Arc<VehicleType>>) -> Option<Option<Arc<Bus>>> {
        let known = lock(&self.shelf.buses).get(file).cloned();
        if known.is_none() && self.asked.insert(file.to_string()) {
            let (shelf, root, map_dir, file) = (self.shelf.clone(), self.root.clone(), self.map_dir.clone(), file.to_string());
            self.buses.run(move || {
                let t0 = Instant::now();
                let bus = guard(None, || {
                    if file.to_ascii_lowercase().ends_with(".zug") {
                        return shelf.train(&root, &file).map(Arc::new);
                    }
                    let ty = match ty {
                        Some(ty) => ty,
                        None => match shelf.vehicle(&root, &omsi_cfg::resolve_path(&root, &file)) {
                            Ok(ty) => ty,
                            Err(e) => {
                                say(1, &format!("traffic: timetable bus {file}: {e}"));
                                return None;
                            }
                        },
                    };
                    let parts = shelf.behind(&root, &ty);
                    let hof = shelf.depot(&map_dir, &ty);
                    Some(Arc::new(Bus { ty, parts, hof }))
                });
                say(0, &format!("traffic: timetable bus {file} read in {} ms (on the reader's thread)", t0.elapsed().as_millis()));
                lock(&shelf.buses).insert(file, bus);
            });
        }
        known
    }

    /// The light program of the crossing `file` (its `.sco`'s `[trafficlight]`s). None: still being read;
    /// Some(None): it has none.
    pub fn lights(&mut self, file: &str) -> Option<Option<TrafficLightController>> {
        let known = lock(&self.shelf.lights).get(file).cloned();
        if known.is_none() && self.asked_lights.insert(file.to_string()) {
            let (shelf, file) = (self.shelf.clone(), file.to_string());
            self.small.run(move || {
                let program = guard(None, || {
                    let sco = omsi_scenery::SceneryObject::load(Path::new(&file)).ok().filter(|s| !s.traffic_lights.is_empty())?;
                    let program = sco.traffic_lights.iter().map(|l| (l.phases.iter().map(|p| (p.state, p.duration)).collect(), l.approach_dist)).collect();
                    Some(TrafficLightController::from_program(program, sco.traffic_lights_group, &sco.traffic_light_stop, &sco.traffic_light_jump))
                });
                lock(&shelf.lights).insert(file, program);
            });
        }
        known
    }

    /// The texture swaps of a vehicle of type `ty` in its scheme `scheme`, as lines "<default texture, lower
    /// case>\t<file>\n" (openOMSI `scheme_substitutions`; no scheme: the model's own look,
    /// `default_substitutions`). None: still being looked for.
    pub fn paint(&mut self, ty: &Arc<VehicleType>, scheme: Option<usize>) -> Option<Arc<String>> {
        let key = (ty.def.path.clone(), scheme);
        let known = lock(&self.shelf.paints).get(&key).cloned();
        if known.is_none() && self.asked_paints.insert(key.clone()) {
            let (shelf, root, ty) = (self.shelf.clone(), self.root.clone(), ty.clone());
            self.small.run(move || {
                let lines = guard(String::new(), || {
                    let map = match scheme {
                        Some(s) => ty.scheme_substitutions(s, omsi_texture::find_texture).0,
                        None => ty.default_substitutions(&root),
                    };
                    let mut s = String::new();
                    for (from, to) in map {
                        s.push_str(&from);
                        s.push('\t');
                        s.push_str(&to);
                        s.push('\n');
                    }
                    s
                });
                lock(&shelf.paints).insert(key, Arc::new(lines));
            });
        }
        known
    }

    /// Those of `files` that have been read.
    pub fn here(&self, files: &[String]) -> Vec<Arc<Bus>> {
        let buses = lock(&self.shelf.buses);
        files.iter().filter_map(|f| buses.get(f).cloned().flatten()).collect()
    }
}
