//! C ABI over openOMSI's own vehicle simulation, so the Feditor editor drives exactly what
//! openOMSI drives: the bus scripts, the rigid body, the gearbox, the sound set and the
//! auto-start (Shift+U). openOMSI (https://github.com/openOMSI-org/openOMSI) is used unmodified
//! from `third_party/openOMSI`; GNU AGPL-3.0, see NOTICE.md.
//!
//! The editor keeps rendering, the camera, the map (ground heights + obstacle boxes) and the
//! keyboard; everything a bus does comes from here. See `include/omsi/vehicle/oo_vehicle.h`.

use std::ffi::{CStr, c_char, c_void};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, OnceLock};

use glam::{DVec2, DVec3, Vec3};
use omsi_sim::{Controls, KeyboardAxes, VehicleInstance, VehicleType};

// ---------------------------------------------------------------- logging into the editor's log

pub type OoLogFn = extern "C" fn(level: i32, msg: *const c_char);

static LOG_FN: OnceLock<OoLogFn> = OnceLock::new();

struct Forward;
impl log::Log for Forward {
    fn enabled(&self, m: &log::Metadata) -> bool {
        m.level() <= log::Level::Info
    }
    fn log(&self, r: &log::Record) {
        if !self.enabled(r.metadata()) {
            return;
        }
        if let Some(f) = LOG_FN.get() {
            let level = match r.level() {
                log::Level::Error => 2,
                log::Level::Warn => 1,
                _ => 0,
            };
            let text = format!("openOMSI: {}\0", r.args()).replace('\u{0}', " ");
            let mut bytes = text.into_bytes();
            if let Some(last) = bytes.last_mut() {
                *last = 0;
            }
            f(level, bytes.as_ptr() as *const c_char);
        }
    }
    fn flush(&self) {}
}
static FORWARD: Forward = Forward;

pub(crate) fn say(level: i32, msg: &str) {
    match level {
        2 => log::error!("{msg}"),
        1 => log::warn!("{msg}"),
        _ => log::info!("{msg}"),
    }
}

fn guard<T>(fallback: T, f: impl FnOnce() -> T) -> T {
    match catch_unwind(AssertUnwindSafe(f)) {
        Ok(v) => v,
        Err(e) => {
            let what = e
                .downcast_ref::<&str>()
                .map(|s| s.to_string())
                .or_else(|| e.downcast_ref::<String>().cloned())
                .unwrap_or_else(|| "panic".into());
            say(2, &format!("panic caught at the C boundary: {what}"));
            fallback
        }
    }
}

unsafe fn cstr<'a>(p: *const c_char) -> Option<&'a str> {
    if p.is_null() {
        return None;
    }
    unsafe { CStr::from_ptr(p) }.to_str().ok()
}

// ---------------------------------------------------------------- process-wide state

struct Global {
    root: PathBuf,
    audio: omsi_audio::AudioEngine,
    bindings: Vec<String>,
}
static GLOBAL: OnceLock<Global> = OnceLock::new();

/// Writes what the capture engine mixes as time goes by; the log says when its first sample was.
fn sound_to_file(file: &str) {
    use std::io::Write;
    let (Some(g), Ok(f)) = (GLOBAL.get(), std::fs::File::create(file)) else { return };
    let mut f = std::io::BufWriter::new(f);
    let (t0, mut done) = (std::time::Instant::now(), 0usize);
    let unix = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0.0, |d| d.as_secs_f64());
    say(0, &format!("sound file: begins at {unix:.3}"));
    loop {
        std::thread::sleep(std::time::Duration::from_millis(5));
        let due = (t0.elapsed().as_secs_f64() * 48_000.0) as usize;
        let n = due.saturating_sub(done).min(48_000);
        done += n;
        let bytes: Vec<u8> = g.audio.render_capture(n).iter().flat_map(|x| x.to_le_bytes()).collect();
        if f.write_all(&bytes).is_err() || f.flush().is_err() {
            return;
        }
    }
}

/// The matrix fonts of `Fonts/*.oft` for every vehicle's script: without them `GetFontIndex` answers -1 and the
/// destination signs a script writes itself (`STTextOut`) stay empty.
static FONTS: OnceLock<Arc<parking_lot::Mutex<omsi_sim::texttex::FontLibrary>>> = OnceLock::new();
pub(crate) fn fonts() -> Option<Arc<parking_lot::Mutex<omsi_sim::texttex::FontLibrary>>> {
    let g = GLOBAL.get()?;
    Some(FONTS.get_or_init(|| Arc::new(parking_lot::Mutex::new(omsi_sim::texttex::FontLibrary::new(&g.root)))).clone())
}
/// Those a vehicle's script asks for, read where its type is read: not in the step that puts it on the road.
pub(crate) fn warm_fonts(ty: &VehicleType) {
    let Some(lib) = fonts() else { return };
    for name in ty.program.literal_arguments("getfontindex") {
        let _ = lib.lock().load(&name);
    }
}

/// The game's picture decoder for the simulation (as omsi-app registers it at start).
fn decode_picture(path: &Path) -> Result<omsi_sim::image_decode::DecodedImage, String> {
    omsi_texture::decode_file(path)
        .map(|i| omsi_sim::image_decode::DecodedImage { width: i.width, height: i.height, rgba: i.rgba, has_alpha: i.has_alpha })
        .map_err(|e| e.to_string())
}

fn default_output_device_name() -> String {
    use cpal::traits::{DeviceTrait, HostTrait};
    cpal::default_host()
        .default_output_device()
        .and_then(|d| d.name().ok())
        .unwrap_or_else(|| "(none)".into())
}

/// The log callback, the first one given (the controllers start before any bus).
fn install_log(log_fn: Option<OoLogFn>) {
    if let Some(f) = log_fn {
        if LOG_FN.set(f).is_ok() {
            let _ = log::set_logger(&FORWARD);
            log::set_max_level(log::LevelFilter::Info);
        }
    }
}

/// Install the log callback (may be null) and open the OMSI 2 content and the audio device.
/// Returns 1 on success. Safe to call more than once (later calls only report).
#[unsafe(no_mangle)]
pub extern "C" fn oo_init(omsi_root: *const c_char, log_fn: Option<OoLogFn>) -> i32 {
    install_log(log_fn);
    guard(0, || {
        if GLOBAL.get().is_some() {
            return 1;
        }
        let Some(root) = (unsafe { cstr(omsi_root) }) else {
            say(2, "oo_init: no OMSI 2 root");
            return 0;
        };
        let root = PathBuf::from(root);
        omsi_sim::image_decode::install(decode_picture);
        omsi_cfg::add_content_root(root.clone());
        let archives = root.join("Archives");
        if archives.is_dir() {
            omsi_cfg::vfs::mount_dir_zips(&archives);
        }
        // (FEDITOR_SOUND_FILE=<file>: the sound goes there, 48 kHz stereo floats, not to the speakers - for the test films)
        let to_file = std::env::var("FEDITOR_SOUND_FILE").ok().filter(|f| !f.is_empty());
        let audio = if to_file.is_some() { omsi_audio::AudioEngine::capture(48_000) } else { omsi_audio::AudioEngine::new() };
        say(
            0,
            &format!(
                "audio: {} on '{}' ({} Hz)",
                if audio.enabled { "device open" } else { "NO DEVICE (silent)" },
                default_output_device_name(),
                audio.sample_rate()
            ),
        );
        let kb = root.join("Inputs").join("keyboard.cfg");
        let bindings: Vec<String> = omsi_content::KeyboardCfg::load(&kb)
            .unwrap_or_default()
            .with_game_defaults()
            .vehicles
            .into_iter()
            .map(|b| b.action)
            .fold(Vec::new(), |mut acc, a| {
                if !acc.iter().any(|n: &String| n.eq_ignore_ascii_case(&a)) {
                    acc.push(a);
                }
                acc
            });
        say(0, &format!("keyboard.cfg: {} vehicle actions", bindings.len()));
        let _ = GLOBAL.set(Global { root, audio, bindings });
        if let Some(f) = to_file {
            std::thread::spawn(move || sound_to_file(&f));
        }
        1
    })
}

// ---------------------------------------------------------------- one bus

pub type OoGroundFn = extern "C" fn(user: *mut c_void, x: f64, y: f64, out_z: *mut f64) -> i32;

#[derive(Clone, Copy)]
struct GroundCb {
    f: OoGroundFn,
    user: *mut c_void,
}
// The editor calls oo_tick on its main thread and the callback answers there.
unsafe impl Send for GroundCb {}
unsafe impl Sync for GroundCb {}

pub struct OoBus {
    v: VehicleInstance,
    axes: KeyboardAxes,
    sounds: Option<omsi_audio::SoundSet>,
    startup: Option<omsi_sim::startup::StartUp>,
    startup_t: f32,
    held: Vec<String>,
    /// auto-start attempts in a row (retried while the engine does not really run)
    autostart_tries: u32,
    /// seconds since an auto-start ended, while we check the engine stays running
    verify_t: Option<f32>,
    /// the starter trigger the auto-start used (from its report), for re-cranking
    starter: Option<String>,
    /// a re-crank in progress: seconds the starter has been held
    crank_t: Option<f32>,
    /// analog pedals and steering (an autopilot / a controller), over the keyboard axes
    analog: Option<(f32, f32, f32)>,
    /// a controller's clutch pedal, beside the key's
    pad_clutch: Option<f32>,
    /// what a crash sets, as it was when the bus was new (`oo_repair`)
    fresh: Vec<(String, f32)>,
    /// what its tyres sound like on the ground they roll on
    tyres: traffic::tyre_sound::TyreSound,
    /// how worn it is (`oo_set_wear`)
    wear: traffic::wear::Wear,
    /// a train or a tram: the track it is bound to
    rail: Option<Box<rail_drive::RailDrive>>,
    /// a car or a motorbike of the traffic, driven by the player
    car: Option<Box<car_drive::CarDrive>>,
    /// the air in the cabin and the mist it leaves on the panes (openOMSI `condensation`)
    cabin: omsi_weather::condensation::CabinAir,
}

/// An engine "running" that is really turning by itself: some mods (the Iguazu) raise
/// `engine_on` as soon as the starter turns, which openOMSI's auto-start takes for a start.
const RUNNING_RPM: f32 = 400.0;
/// Up to here the driver keeps the foot on the throttle while starting (idle governors of mod
/// engines only take over from ~500 rpm).
const ASSIST_RPM: f32 = 650.0;

/// "engine started (<trigger> held 1.4 s)" in openOMSI's auto-start report -> <trigger>.
fn starter_from_report(report: &[String]) -> Option<String> {
    report.iter().rev().find_map(|r| {
        let rest = r.strip_prefix("engine started (")?;
        let end = rest.find(" held")?;
        Some(rest[..end].to_string())
    })
}

/// Ready to drive once the engine runs: parking brake off and an automatic into D (with the foot on
/// the brake, as openOMSI's auto-start does it), whichever way the engine got started.
fn ensure_ready(b: &mut OoBus) -> Vec<String> {
    let mut done = Vec::new();
    if b.v.var("bremse_feststell").unwrap_or(0.0) > 0.5 {
        for t in ["parking_brake_release", "parking_brake_toggle"] {
            if b.v.ty.program.trigger(t).is_some() {
                b.v.trigger(t);
                b.v.trigger(&format!("{t}_off"));
                done.push(format!("parking brake released ({t})"));
                break;
            }
        }
    }
    if b.v.ty.program.trigger("automatic_D").is_some() && b.v.var("antrieb_getr_gangvorwahl").is_none_or(|g| g < 3.5) {
        let brake = b.v.var("Brake");
        b.v.set_var("Brake", 1.0);
        if b.v.ty.program.trigger("automatic_N").is_some() && b.v.var("cockpit_gangN").is_some_and(|n| n < 0.5) {
            b.v.trigger("automatic_N");
            b.v.trigger("automatic_N_off");
        }
        b.v.trigger("automatic_D");
        b.v.trigger("automatic_D_off");
        if let Some(x) = brake {
            b.v.set_var("Brake", x);
        }
        done.push("gear D".to_string());
    }
    done
}

fn begin_startup(b: &mut OoBus) {
    let Some(g) = global() else { return };
    let s = omsi_sim::startup::StartUp::new(&b.v, &g.bindings);
    say(
        0,
        &format!(
            "auto-start{}: {}",
            if b.autostart_tries > 0 { format!(" (try {})", b.autostart_tries + 1) } else { String::new() },
            if s.shutting_down() { "switching the vehicle off" } else { "putting the vehicle into service" }
        ),
    );
    b.startup = Some(s);
    b.startup_t = 0.0;
    b.verify_t = None;
}

mod car_drive;
pub mod car_driver;
mod car_specs;
mod rail_drive;
mod traffic;
mod traits;
mod wheels;
mod duty;
mod controllers;
mod control_names;
mod street_water;
mod wild;
mod phone;

/// The depot file (.hof) a bus of the folder `bus_dir` runs with on the map of `map_dir`: the one the map's ailists
/// depot groups name (before it, the map's own `<map>.hof` when it has one), from the bus's own folder first, else
/// anywhere (HOFs/, maps, vehicles); else the bus folder's depot file that belongs to the map by name (openOMSI `depot_like`, the map folder's name as the hint).
pub(crate) fn find_depot(map_dir: &std::path::Path, bus_dir: &std::path::Path) -> Option<omsi_vehicle::Hof> {
    let mut names: Vec<String> = Vec::new();
    if let Ok(lists) = omsi_map::ailists::AiLists::load(&map_dir.join("ailists.cfg")) {
        for g in &lists.groups {
            if let Some(h) = &g.hof {
                let h = h.trim();
                let h = if h.to_ascii_lowercase().ends_with(".hof") { &h[..h.len() - 4] } else { h };
                if !h.is_empty() && !names.iter().any(|n| n.eq_ignore_ascii_case(h)) {
                    names.push(h.to_string());
                }
            }
        }
    }
    // A generated map brings its own depot file, `<map>/<map>.hof`, while its ailists name Grundorf's (the game wants a
    // depot it knows): the bus ran with Grundorf's destinations and stops. The copy put in the bus's folder goes first.
    let own = map_dir.file_name().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
    let own_file = map_dir.join(format!("{own}.hof"));
    let mut hof = if own_file.is_file() {
        omsi_vehicle::hof::depot_in(bus_dir, &own).or_else(|| omsi_vehicle::Hof::load(&own_file).ok())
    } else {
        None
    };
    if hof.is_none() {
        hof = names.iter().find_map(|n| omsi_vehicle::hof::depot_in(bus_dir, n));
    }
    if hof.is_none() {
        hof = names.iter().find_map(|n| omsi_vehicle::hof::depot_anywhere(n));
    }
    if hof.is_none() {
        let hint = map_dir.file_name().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
        hof = omsi_vehicle::hof::depot_like(bus_dir, &[hint.as_str()]);
    }
    hof
}

/// The player's bus on the map of `map_dir`: its depot file (.hof - termini, codes, sign texts, as OMSI asks for
/// one when a bus is put out) and a destination on its signs: `line` / `terminus` (a terminus' texture id) when
/// given, else the depot's first real terminus, set as if the driver had typed it. Without a depot the IBIS had
/// nothing to show and every sign stayed blank. Returns 1 when a depot file was found.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_set_depot(bus: *mut OoBus, map_dir: *const c_char, line: *const c_char, terminus: *const c_char) -> i32 {
    let Some(map_dir) = (unsafe { cstr(map_dir) }) else { return 0 };
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    let terminus = unsafe { cstr(terminus) }.unwrap_or("").to_string();
    with_bus(bus, 0, |b| {
        let bus_dir = b.v.ty.def.path.parent().map(std::path::Path::to_path_buf).unwrap_or_default();
        let Some(hof) = find_depot(std::path::Path::new(map_dir), &bus_dir) else {
            say(1, &format!("player bus: no depot file (.hof) for {} on this map", bus_dir.display()));
            return 0;
        };
        let hof = std::sync::Arc::new(hof);
        b.v.host.hof = Some(hof.clone());
        if let Some(k) = b.v.ty.program.str_var("Linie") {
            if !line.is_empty() {
                b.v.state.str_vars[k as usize] = line.clone();
            }
        }
        if !terminus.is_empty() {
            omsi_sim::timetable_run::set_ai_destination(&mut b.v, Some(&hof), &line, &terminus, &[]);
        } else if let Some(ti) = hof.termini.iter().position(|t| !t.all_exit && !t.display_name().trim().is_empty()) {
            omsi_sim::timetable_run::set_ai_destination_at(&mut b.v, &hof, &line, ti, &[]);
        }
        say(0, &format!("player bus: depot file with {} termini", hof.termini.len()));
        1
    })
}

/// The search of `oo_bus_set_depot` by itself, for a worker: the file found is remembered (`depot_anywhere`), and the
/// main thread then only loads it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_find_depot(map_dir: *const c_char, bus_path: *const c_char) -> i32 {
    guard(0, || {
        let (Some(map_dir), Some(bus)) = (unsafe { cstr(map_dir) }, unsafe { cstr(bus_path) }) else { return 0 };
        let Some(g) = global() else { return 0 };
        let p = Path::new(bus);
        let full = if p.is_absolute() { p.to_path_buf() } else { omsi_cfg::resolve_path(&g.root, bus) };
        find_depot(Path::new(map_dir), full.parent().unwrap_or(Path::new(""))).is_some() as i32
    })
}

/// Copy `s` into the C buffer (NUL-terminated, cut to fit); returns the length written.
fn write_cstr(s: &str, buf: *mut c_char, cap: usize) -> usize {
    if buf.is_null() || cap == 0 {
        return 0;
    }
    let bytes = s.as_bytes();
    let n = bytes.len().min(cap - 1);
    unsafe {
        std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, n);
        *buf.add(n) = 0;
    }
    n
}

fn global() -> Option<&'static Global> {
    GLOBAL.get()
}

/// Load `bus_path` and put it at (x, y, z) heading `heading_deg` (clockwise from north, the
/// editor's convention). Null on failure (the reason goes to the log).
#[unsafe(no_mangle)]
pub extern "C" fn oo_spawn(bus_path: *const c_char, x: f64, y: f64, z: f64, heading_deg: f64) -> *mut OoBus {
    guard(std::ptr::null_mut(), || {
        let Some(g) = global() else {
            say(2, "oo_spawn before oo_init");
            return std::ptr::null_mut();
        };
        let Some(path) = (unsafe { cstr(bus_path) }) else { return std::ptr::null_mut() };
        let p = Path::new(path);
        let full = if p.is_absolute() { p.to_path_buf() } else { omsi_cfg::resolve_path(&g.root, path) };
        // a train by its .zug: the first car is the one driven, the others hang behind it
        let zug = full.extension().is_some_and(|e| e.eq_ignore_ascii_case("zug"));
        let consist = if zug { traffic::train_cars(&g.root, &full) } else { None };
        let first = consist.as_ref().and_then(|c| c.first()).map(|c| c.0.def.path.clone()).unwrap_or_else(|| full.clone());
        let own_car = full.extension().is_some_and(|e| e.eq_ignore_ascii_case("ovh"));
        let vt = match VehicleType::load(&g.root, &first) {
            Ok(mut t) => {
                if own_car {
                    car_drive::prepare(&mut t.def);
                }
                Arc::new(t)
            }
            Err(e) => {
                say(2, &format!("cannot load {path}: {e}"));
                return std::ptr::null_mut();
            }
        };
        let mut host = omsi_sim::VehicleHost::new(Default::default());
        host.font_lib = fonts();
        let mut v = VehicleInstance::new(vt.clone(), host);
        v.position = DVec3::new(x, y, z);
        v.heading = heading_deg;
        // its paint: OMSI's vehicle dialog always has a repaint picked - the first of the `[CTC]` folders'
        // `.cti` items - and sets `Colorscheme` and the item's `[setvar]`s before `{init}` (0x70a174).
        // Without one the AGG300 showed its CTC placeholders (`VAN_A_trans.tga`: alpha 0, its windows gone).
        let scheme = if vt.paint_schemes.is_empty() { None } else { Some(0) };
        v.host.paint_scheme = Some(scheme);
        v.apply_paint_vars(scheme);
        let on_rails = vt.def.is_rail();
        if !on_rails {
            v.enable_rigid_body();
        }
        match consist {
            Some(cars) => {
                for (car, turned) in cars.into_iter().skip(1) {
                    v.attach_trailer_ex(car, turned);
                }
            }
            None => attach_coupled_parts(&g.root, &mut v),
        }
        let mut sounds = None;
        if let Some(rel) = &vt.def.sound {
            let path = omsi_cfg::resolve_path(vt.def.dir(), rel);
            match omsi_vehicle::SoundCfg::load(&path) {
                Ok(cfg) => {
                    let cfg = cfg.chosen_for(&v.number());
                    let dir = path.parent().map(|p| p.to_path_buf()).unwrap_or_default();
                    say(0, &format!("sound config {}: {} sounds", path.display(), cfg.sounds.len()));
                    let ss = omsi_audio::SoundSet::new(&g.audio, &cfg, &dir);
                    v.host.snapshot_triggers = ss.curve_triggers().into_iter().collect();
                    sounds = Some(ss);
                }
                Err(e) => say(1, &format!("sound config {}: {e}", path.display())),
            }
        }
        say(0, &format!("spawned {} at ({x:.1}, {y:.1}, {z:.2}) heading {heading_deg:.1}", vt.def.path.display()));
        let fresh = v.damage_vars();
        let mut car = (own_car && !on_rails).then(|| Box::new(car_drive::CarDrive::new(&vt.def)));
        if let (Some(c), Some(rb)) = (car.as_mut(), v.rigid.as_mut()) {
            c.build(rb);
        }
        Box::into_raw(Box::new(OoBus {
            v,
            axes: KeyboardAxes::default(),
            sounds,
            startup: None,
            startup_t: 0.0,
            held: Vec::new(),
            autostart_tries: 0,
            verify_t: None,
            starter: None,
            crank_t: None,
            analog: None,
            pad_clutch: None,
            fresh,
            tyres: Default::default(),
            wear: Default::default(),
            rail: on_rails.then(Default::default),
            car,
            cabin: Default::default(),
        }))
    })
}

/// The `[couple_back]` chain behind `v` (articulated rear sections, trailers), as openOMSI's
/// `spawn::load_coupled_parts`: each part from the folder of the one before it, turned round when
/// the file says so, the chain closed where a part comes back; towed by openOMSI's trailer
/// kinematics, its meshes animated from the front section's variables.
fn attach_coupled_parts(root: &Path, v: &mut VehicleInstance) {
    let front = v.ty.clone();
    for (part, reversed) in coupled_behind(&front, |file| VehicleType::load(root, file).map(Arc::new).map_err(|e| e.to_string())) {
        v.attach_trailer_ex(part, reversed);
    }
}

/// The parts of `attach_coupled_parts`, each with whether it is turned round; `load` reads one.
pub(crate) fn coupled_behind(front: &Arc<VehicleType>, mut load: impl FnMut(&Path) -> Result<Arc<VehicleType>, String>) -> Vec<(Arc<VehicleType>, bool)> {
    use omsi_vehicle::vehicle::{MAX_COUPLED_PARTS, chain_has_part, next_coupled};
    let mut out = Vec::new();
    let mut lead = front.clone();
    let mut lead_rev = false;
    let mut seen = vec![lead.def.path.clone()];
    for _ in 0..MAX_COUPLED_PARTS {
        let Some((path, reversed)) = next_coupled(&lead.def, lead_rev, true) else { break };
        if chain_has_part(&seen, &path) {
            break;
        }
        match load(&path) {
            Ok(t) => {
                say(0, &format!("coupled behind {}: {} ({} meshes{})", lead.def.path.display(), path.display(), t.meshes.len(), if reversed { ", reversed" } else { "" }));
                out.push((t.clone(), reversed));
                seen.push(path);
                lead = t;
                lead_rev = reversed;
            }
            Err(e) => {
                say(1, &format!("coupled part {}: {e}", path.display()));
                break;
            }
        }
    }
    out
}

/// Mesh `i` of the whole train: (None = the front section | Some(part), mesh of that part).
fn train_mesh(b: &OoBus, i: usize) -> Option<(Option<usize>, usize)> {
    let n0 = b.v.ty.meshes.len();
    if i < n0 {
        return Some((None, i));
    }
    let mut k = i - n0;
    for (ti, t) in b.v.trailers.iter().enumerate() {
        let n = t.ty.meshes.len();
        if k < n {
            return Some((Some(ti), k));
        }
        k -= n;
    }
    None
}

/// Number of sections coupled behind the bus (articulated rear sections, trailers).
#[unsafe(no_mangle)]
pub extern "C" fn oo_section_count(bus: *mut OoBus) -> i32 {
    with_bus(bus, 0, |b| b.v.trailers.len() as i32)
}

/// Section `s` behind the bus: its .bus file (UTF-8) and its meshes' range in the train's mesh
/// indices (oo_mesh_*). Returns 1, 0 when out of range.
#[unsafe(no_mangle)]
pub extern "C" fn oo_section_info(bus: *mut OoBus, s: i32, buf: *mut c_char, cap: usize, first: *mut i32, count: *mut i32) -> i32 {
    with_bus(bus, 0, |b| {
        if s < 0 || s as usize >= b.v.trailers.len() {
            return 0;
        }
        let mut f = b.v.ty.meshes.len();
        for t in b.v.trailers.iter().take(s as usize) {
            f += t.ty.meshes.len();
        }
        let t = &b.v.trailers[s as usize];
        if !buf.is_null() && cap > 0 {
            let p = t.ty.def.path.to_string_lossy();
            let bytes = p.as_bytes();
            let n = bytes.len().min(cap - 1);
            unsafe {
                std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, n);
                *buf.add(n) = 0;
            }
        }
        if !first.is_null() {
            unsafe { *first = f as i32 };
        }
        if !count.is_null() {
            unsafe { *count = t.ty.meshes.len() as i32 };
        }
        1
    })
}

/// The body of coupled section s in the world (as `oo_body_matrix`) and its `[boundingbox]` (width, length, height,
/// centre x, y, z). Returns 0 when there is no such section or it has no box.
#[unsafe(no_mangle)]
pub extern "C" fn oo_section_body(bus: *mut OoBus, s: i32, out16: *mut f32, box6: *mut f32) -> i32 {
    if out16.is_null() || box6.is_null() || s < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some(t) = b.v.trailers.get(s as usize) else { return 0 };
        let Some(bb) = t.ty.def.bounding_box else { return 0 };
        let m = glam::Mat4::from_translation(t.position.as_vec3()) * t.body_rotation();
        unsafe {
            std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out16, 16);
            std::ptr::copy_nonoverlapping(bb.as_ptr(), box6, 6);
        }
        1
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_despawn(bus: *mut OoBus) {
    if bus.is_null() {
        return;
    }
    guard((), || {
        let mut b = unsafe { Box::from_raw(bus) };
        if let Some(g) = global() {
            b.tyres.stop(&g.audio);
            b.wear.stop(&g.audio);
            if let Some(r) = b.rail.as_mut() {
                r.sound.stop(&g.audio);
            }
        }
        drop(b)
    });
}

fn with_bus<T>(bus: *mut OoBus, fallback: T, f: impl FnOnce(&mut OoBus) -> T) -> T {
    if bus.is_null() {
        return fallback;
    }
    guard(fallback, || f(unsafe { &mut *bus }))
}

/// The triggers a name of Inputs/keyboard.cfg stands for where no script has it (see `oo_key`).
pub(crate) fn key_aliases(name: &str) -> &'static [&'static str] {
    const ALIASES: &[(&str, &[&str])] = &[
        ("blinker_left_set", &["kw_blinker_links", "blinker_links", "cp_blinker_links"]),
        ("blinker_right_set", &["kw_blinker_rechts", "blinker_rechts", "cp_blinker_rechts"]),
        ("blinker_off", &["kw_blinker_aus", "blinker_aus", "cp_blinker_aus"]),
        ("blinker_warn_toggle", &["kw_blinker_warn", "blinker_warn", "cp_warnblinker_toggle"]),
        ("parking_brake_toggle", &["parking_brake_mouse", "cp_feststellbremse_toggle"]),
    ];
    ALIASES.iter().find(|(a, _)| a.eq_ignore_ascii_case(name)).map(|(_, l)| *l).unwrap_or(&[])
}

/// Ground height under (x, y) from the editor (terrain, roads, surface objects).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_ground(bus: *mut OoBus, f: Option<OoGroundFn>, user: *mut c_void) {
    with_bus(bus, (), |b| {
        b.v.ground = f.map(|f| {
            let cb = GroundCb { f, user };
            Arc::new(move |x: f64, y: f64| {
                let cb = cb;
                let mut z = 0.0f64;
                if (cb.f)(cb.user, x, y, &mut z) != 0 { Some(z) } else { None }
            }) as Arc<dyn Fn(f64, f64) -> Option<f64> + Send + Sync>
        });
    })
}

/// One obstacle box in the world: centre, half extents (x across, y along), heading
/// (radians, clockwise from north), height range, map object id.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoBox {
    pub cx: f64,
    pub cy: f64,
    pub half_x: f64,
    pub half_y: f64,
    pub heading: f64,
    pub z0: f64,
    pub z1: f64,
    pub id: i64,
    pub pole_mass_t: f32,
    pub pole_load_kn: f32,
}

/// Replace the obstacles the bus collides with (the editor sends the ones near the bus).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_obstacles(bus: *mut OoBus, boxes: *const OoBox, n: usize) {
    with_bus(bus, (), |b| {
        let mut world = omsi_sim::collision::CollisionWorld::default();
        if !boxes.is_null() {
            for o in unsafe { std::slice::from_raw_parts(boxes, n) } {
                world.add(omsi_sim::collision::Obb {
                    center: DVec2::new(o.cx, o.cy),
                    half: DVec2::new(o.half_x, o.half_y),
                    heading: o.heading,
                    z0: o.z0,
                    z1: o.z1,
                    velocity: DVec2::ZERO,
                    mass: 0.0,
                    pole: (o.pole_mass_t > 0.0).then_some((o.pole_mass_t, o.pole_load_kn)),
                    id: o.id,
                });
            }
        }
        b.v.collision = Some(Arc::new(world));
    })
}

/// Whether faces the tyres cannot climb (kerbs, steps, walls of the ground) stop the bus like walls.
/// Off: the tyres roll up / over them (the editor's default - only the obstacles sent above are solid).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_wheel_walls(bus: *mut OoBus, on: i32) {
    with_bus(bus, (), |b| {
        b.v.wheel_walls = on != 0;
    })
}

/// The traffic's cars near the bus as what they are, moving and with a weight of their own (`on` = 0: none), and what
/// the bus ran into since the last call handed to those cars (they are pushed, dented). With no step of either under way.
#[unsafe(no_mangle)]
pub extern "C" fn oo_meet_traffic(bus: *mut OoBus, t: *mut traffic::OoTraffic, on: i32) {
    with_bus(bus, (), |b| {
        let hits = b.v.take_dynamic_impacts();
        b.v.dynamic_boxes = traffic::meet(t, b.v.position, on != 0, hits);
        // (their own shapes too, worked out once for each model, for where the boxes come near: with the bus's own)
        b.v.dynamic_shapes = Arc::new(if on != 0 && !b.v.hulls.is_empty() { traffic::shapes(t, b.v.position) } else { Vec::new() });
    })
}

/// The bus's own shape for its collisions, from its meshes, mirrors and all (0: the `[boundingbox]` of its file).
/// Returns how many outlines it has (0: none could be made, the box stays).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_precise_collision(bus: *mut OoBus, on: i32) -> i32 {
    with_bus(bus, 0, |b| b.v.set_precise_collision(on != 0) as i32)
}

/// The outlines of `oo_set_precise_collision` for drawing: 6 floats a line (from x, y, z to x, y, z in the bus's
/// frame), at most `cap` lines. Returns how many there are.
#[unsafe(no_mangle)]
pub extern "C" fn oo_precise_lines(bus: *mut OoBus, out: *mut f32, cap: usize) -> usize {
    with_bus(bus, 0, |b| {
        let mut v: Vec<[f32; 6]> = Vec::new();
        for h in b.v.hulls.iter() {
            for (i, p) in h.pts.iter().enumerate() {
                let q = h.pts[(i + 1) % h.pts.len()];
                v.push([p.x, p.y, h.z0, q.x, q.y, h.z0]);
                v.push([p.x, p.y, h.z1, q.x, q.y, h.z1]);
                v.push([p.x, p.y, h.z0, p.x, p.y, h.z1]);
            }
        }
        if !out.is_null() {
            unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len().min(cap) * 6) };
        }
        v.len()
    })
}

/// Whether crashes break the bus (its scripts' damage, its glass).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_crash_damage(bus: *mut OoBus, on: i32) {
    with_bus(bus, (), |b| b.v.crash_damage = on != 0)
}

/// Put right all that crashes broke. Returns how many of the scripts' values had to be set back by hand.
#[unsafe(no_mangle)]
pub extern "C" fn oo_repair(bus: *mut OoBus) -> i32 {
    with_bus(bus, 0, |b| {
        let fresh = b.fresh.clone();
        if let Some(c) = b.v.rigid.as_mut().and_then(|rb| rb.car.as_mut()) {
            c.mend();
        }
        b.v.repair_all(&fresh) as i32
    })
}

/// A keyboard.cfg action pressed or released: pedals and steering go to openOMSI's keyboard
/// axes, everything else to the scripts (the `_off` trigger on release), as openOMSI's player.
#[unsafe(no_mangle)]
pub extern "C" fn oo_key(bus: *mut OoBus, action: *const c_char, pressed: i32) {
    let Some(name) = (unsafe { cstr(action) }) else { return };
    with_bus(bus, (), |b| {
        let pressed = pressed != 0;
        if let Some(a) = omsi_sim::engine_action(name) {
            b.axes.set(a, pressed);
            return;
        }
        if b.car.as_mut().is_some_and(|c| c.key(name, pressed)) {
            return;
        }
        // (its horn is the traffic's)
        let name = if b.car.is_some() && ["horn", "hupe"].iter().any(|w| name.to_ascii_lowercase().contains(w)) { "ev_AI_Horn" } else { name };
        // (a train scripted for the timetable alone has no reverser: the gear keys are it, standing still)
        if b.rail.is_some() && pressed && b.v.ty.program.trigger(name).is_none() && b.v.physics.speed.abs() < 0.3 {
            let back = ["automatic_r", "getriebe_r", "gang_r"].iter().any(|k| name.to_ascii_lowercase().starts_with(k));
            let on = ["automatic_d", "automatic_n"].iter().any(|k| name.to_ascii_lowercase().starts_with(k));
            if back || on {
                b.v.set_engine_var("rail_reverse", if back { 1.0 } else { 0.0 });
                say(0, if back { "rail: reverse" } else { "rail: forward" });
                return;
            }
        }
        // Inputs/keyboard.cfg names some actions as no script does (openOMSI player.rs ACTION_ALIASES): the
        // indicators are `kw_blinker_*` in every stock bus while the key file says `blinker_left_set`; the
        // original tries these triggers in turn. Without, the indicators, the hazards and the parking brake
        // key did nothing.
        let own = b.v.ty.program.trigger(name).is_some();
        let aliases = key_aliases(name);
        if pressed {
            if !b.held.iter().any(|h| h.eq_ignore_ascii_case(name)) {
                b.held.push(name.to_string());
            }
            if !b.v.trigger(name) && !aliases.iter().any(|a| b.v.trigger(a)) {
                say(0, &format!("action {name}: no such trigger in this bus"));
            }
        } else {
            b.held.retain(|h| !h.eq_ignore_ascii_case(name));
            if own {
                b.v.trigger(&format!("{name}_off"));
            } else {
                // (the `_off` of the alias that took the press; an own trigger releases with its own `_off`
                //  only - an alias's would undo it, openOMSI #420)
                for a in aliases {
                    if b.v.ty.program.trigger(a).is_some() {
                        b.v.trigger(&format!("{a}_off"));
                        break;
                    }
                }
            }
        }
    })
}

/// openOMSI's auto-start (Shift+U): electrics on, starter held until the engine runs, gear
/// selected. Pressing it again on a running bus switches it off, as in openOMSI.
#[unsafe(no_mangle)]
pub extern "C" fn oo_autostart(bus: *mut OoBus) {
    with_bus(bus, (), |b| {
        // A start already under way (or re-cranking / checking that the engine holds) carries on: pressed
        // again meanwhile, a new StartUp saw the power on and the engine catching and switched the bus OFF -
        // "sometimes it does not start". Only one going on for long (20 s: a bus whose switches never get
        // there) is begun again, as openOMSI's player does.
        if let Some(c) = b.car.as_mut() {
            c.engine = true;
            return;
        }
        // (a train whose scripts are for the timetable only: nothing to start, its pedals move it)
        if b.rail.is_some() && !["starter", "cp_starter", "kw_starter", "engine_start", "cp_batterietrennschalter_toggle", "electric_toggle"].iter().any(|t| b.v.ty.program.trigger(t).is_some()) {
            say(0, "auto-start: this train needs none");
            return;
        }
        let starting = b.startup.as_ref().is_some_and(|s| !s.shutting_down()) && b.startup_t < 20.0;
        if starting || b.crank_t.is_some() || b.verify_t.is_some() {
            say(0, "auto-start: already putting the vehicle into service");
            return;
        }
        b.autostart_tries = 0;
        begin_startup(b);
    })
}

/// One frame: auto-start, keyboard axes, controls, scripts + physics, then the sound set with
/// the camera as the listener (forward = view direction, world axes).
#[unsafe(no_mangle)]
pub extern "C" fn oo_tick(bus: *mut OoBus, dt: f32, lx: f32, ly: f32, lz: f32, fx: f32, fy: f32, fz: f32) {
    with_bus(bus, (), |b| {
        let dt = dt.clamp(0.0, 0.1);
        // Driver's foot during the auto-start: many mod engines (the Iguazu's ISBe: no injection under
        // 500 rpm without the pedal) only catch with throttle while the starter turns. openOMSI's
        // auto-start cranks without it; we hold half throttle while the starter is engaged and the
        // engine has not caught.
        let mut assist_throttle = 0.0f32;
        if let (Some(mut s), Some(g)) = (b.startup.take(), global()) {
            b.startup_t += dt;
            let rpm = omsi_sim::startup::engine_rpm(&b.v).unwrap_or(0.0);
            if !s.shutting_down() && omsi_sim::startup::power_on(&b.v) && rpm < ASSIST_RPM {
                assist_throttle = 0.5;
            }
            if s.tick(&mut b.v, &g.bindings, dt) && b.startup_t < 45.0 {
                b.startup = Some(s);
            } else {
                let running = omsi_sim::startup::engine_running(&b.v);
                // ready to drive: let go of the parking brake (the scripts' own release trigger)
                if running && !s.shutting_down() && b.v.var("bremse_feststell").unwrap_or(0.0) > 0.5 {
                    for t in ["parking_brake_release", "parking_brake_toggle"] {
                        if b.v.ty.program.trigger(t).is_some() {
                            b.v.trigger(t);
                            b.v.trigger(&format!("{t}_off"));
                            s.report.push(format!("parking brake released ({t})"));
                            break;
                        }
                    }
                }
                say(0, &format!("auto-start finished: {} (engine running: {running})", s.report.join(", ")));
                if !s.shutting_down() && b.rail.is_none() {
                    b.verify_t = Some(0.0);
                    if let Some(st) = starter_from_report(&s.report) {
                        b.starter = Some(st);
                    }
                }
            }
        } else if let Some(t) = b.crank_t.as_mut() {
            // re-crank: the auto-start's own starter held, throttle on, until the engine runs
            *t += dt;
            let rpm = omsi_sim::startup::engine_rpm(&b.v).unwrap_or(0.0);
            assist_throttle = 0.6;
            if rpm >= ASSIST_RPM || *t > 8.0 {
                if let Some(st) = b.starter.clone() {
                    b.v.trigger(&format!("{st}_off"));
                }
                say(0, &format!("re-crank released at {rpm:.0} rpm"));
                b.crank_t = None;
                b.verify_t = Some(0.0);
            }
        } else if let Some(t) = b.verify_t.as_mut() {
            // a start that does not hold: the engine below RUNNING_RPM a few seconds after the
            // auto-start is cranked again (with the foot on the throttle), up to three times
            *t += dt;
            let rpm = omsi_sim::startup::engine_rpm(&b.v).unwrap_or(0.0);
            if omsi_sim::startup::power_on(&b.v) && rpm < ASSIST_RPM {
                assist_throttle = 0.5;
            }
            if rpm >= RUNNING_RPM {
                if *t > 3.0 {
                    b.verify_t = None;
                    let done = ensure_ready(b);
                    say(0, &format!("engine running ({rpm:.0} rpm){}", if done.is_empty() { String::new() } else { format!(": {}", done.join(", ")) }));
                }
            } else if *t > 2.0 {
                b.verify_t = None;
                if b.autostart_tries < 3 {
                    b.autostart_tries += 1;
                    match b.starter.clone() {
                        Some(st) => {
                            say(1, &format!("engine at {rpm:.0} rpm after the auto-start: cranking again ({st})"));
                            b.v.trigger(&st);
                            b.crank_t = Some(0.0);
                        }
                        None => {
                            say(1, &format!("engine at {rpm:.0} rpm after the auto-start: auto-start again"));
                            begin_startup(b);
                        }
                    }
                } else {
                    say(1, "engine would not start after 4 tries");
                }
            }
        }
        b.axes.speed_kmh = b.v.physics.velocity_kmh();
        b.axes.lock_curvature = b.v.ty.def.inv_min_turn_radius;
        b.axes.update(dt);
        let keys = b.analog.is_none();
        if let Some(w) = b.car.as_mut().and_then(|c| c.works.as_mut()) {
            w.keys(&mut b.axes, keys, b.v.physics.speed, dt);
        }
        let (thr, brk, steer) = match b.analog {
            Some((t, br, st)) => (t.max(b.axes.throttle), br.max(b.axes.brake), st),
            None => (b.axes.throttle, b.axes.brake, b.axes.steering),
        };
        let (thr, brk) = b.wear.pedals(thr, brk, dt);
        b.v.set_controls(Controls { throttle: thr.max(assist_throttle), brake: brk, clutch: b.axes.clutch.max(b.pad_clutch.unwrap_or(0.0)), steering: steer });
        if let Some(c) = b.car.as_mut() {
            let eye = DVec3::new(lx as f64, ly as f64, lz as f64) - b.v.position;
            c.seen_from(b.v.body_rotation().transpose().transform_vector3(eye.as_vec3()));
            let clutch = b.v.physics.controls.clutch;
            c.before(&mut b.v, thr, brk, clutch, keys, dt);
        }
        match b.rail.take() {
            Some(mut r) => {
                r.before(&mut b.v);
                b.v.update(dt);
                r.after(&mut b.v, dt);
                b.rail = Some(r);
            }
            None => b.v.update(dt),
        }
        if let Some(g) = global() {
            g.audio.follow_device();
            let fwd = Vec3::new(fx, fy, fz).normalize_or(Vec3::Y);
            let right = fwd.cross(Vec3::Z).normalize_or(Vec3::X);
            g.audio.set_listener(omsi_audio::mixer::Listener { position: Vec3::new(lx, ly, lz), forward: fwd, right, ..Default::default() });
            let fired: Vec<String> = std::mem::take(&mut b.v.host.fired_triggers);
            let fired_vars: Vec<(String, Vec<f32>)> = std::mem::take(&mut b.v.host.fired_trigger_vars);
            if let Some(ss) = b.sounds.as_mut() {
                let xf = b.v.world_transform();
                let v = &b.v;
                let at_fire = |t: &str, n: &str| -> Option<f32> {
                    let vals = &fired_vars.iter().rev().find(|(k, _)| k.eq_ignore_ascii_case(t))?.1;
                    v.var_slot(n).and_then(|i| vals.get(i).copied())
                };
                ss.update_fired(&g.audio, &|n| v.var(n), &xf, &fired, &at_fire);
            }
            b.tyres.update(&g.audio, &b.v, dt);
            b.wear.sound(&g.audio, &b.v, thr, b.tyres.heard(), dt);
            if let Some(r) = b.rail.as_mut() {
                r.sound.update(&g.audio, b.v.physics.velocity_kmh(), Vec3::new(lx, ly, lz), b.tyres.heard(), dt);
            }
        }
    })
}

/// The body's world matrix (model frame → world), 16 floats in glam column order — which is
/// DirectXMath's row-vector matrix in row-major order, ready for XMLoadFloat4x4.
#[unsafe(no_mangle)]
pub extern "C" fn oo_body_matrix(bus: *mut OoBus, out16: *mut f32) -> i32 {
    if out16.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let rot = b.v.body_rotation();
        let m = glam::Mat4::from_translation(b.v.position.as_vec3()) * rot;
        unsafe { std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out16, 16) };
        1
    })
}

/// Put the bus at (x, y, z) with `heading_deg`, standing (the editor carried it like an object). Its rigid
/// body is placed there too and its trailers follow straight behind on the next step.
#[unsafe(no_mangle)]
pub extern "C" fn oo_teleport(bus: *mut OoBus, x: f64, y: f64, z: f64, heading_deg: f64) -> i32 {
    with_bus(bus, 0, |b| {
        b.v.position = DVec3::new(x, y, z);
        b.v.heading = heading_deg;
        b.v.set_speed(0.0);
        if let Some(rb) = b.v.rigid.as_mut() {
            rb.place(b.v.position, b.v.heading);
        }
        for t in b.v.trailers.iter_mut() {
            t.realign();
        }
        if let Some(r) = b.rail.as_mut() {
            r.lift();
        }
        1
    })
}

/// Whether it runs on rails: 0 no, 1 yes, 2 yes and it stands on a track.
#[unsafe(no_mangle)]
pub extern "C" fn oo_is_rail(bus: *mut OoBus) -> i32 {
    with_bus(bus, 0, |b| b.rail.as_ref().map_or(0, |r| 1 + r.on_track() as i32))
}

/// The tracks around it, in place of those from before: `n` of them, each its owner's id, path and number of points
/// in `ids` (3 numbers), its points (x, y, z) one after the other in `pts`.
#[unsafe(no_mangle)]
pub extern "C" fn oo_rail_tracks(bus: *mut OoBus, ids: *const i64, n: usize, pts: *const f32) -> i32 {
    if n > 0 && (ids.is_null() || pts.is_null()) {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some(r) = b.rail.as_mut() else { return 0 };
        let mut lanes = Vec::with_capacity(n * 2);
        let mut at = 0usize;
        for k in 0..n {
            let [id, path, np] = [0, 1, 2].map(|j| unsafe { *ids.add(k * 3 + j) });
            let np = np.max(0) as usize;
            let p: Vec<DVec3> = (0..np).map(|i| { let q = unsafe { std::slice::from_raw_parts(pts.add((at + i) * 3), 3) }; DVec3::new(q[0] as f64, q[1] as f64, q[2] as f64) }).collect();
            at += np;
            if p.len() > 1 {
                lanes.extend(rail_drive::lanes_of(id, path.max(0) as u16, p));
            }
        }
        r.set_net(lanes);
        n as i32
    })
}

/// Position (model origin) and heading / pitch / bank in degrees.
#[unsafe(no_mangle)]
pub extern "C" fn oo_pose(bus: *mut OoBus, out: *mut f64) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let p = b.v.position;
        let vals = [p.x, p.y, p.z, b.v.heading, b.v.pitch as f64, b.v.bank as f64];
        unsafe { std::ptr::copy_nonoverlapping(vals.as_ptr(), out, 6) };
        1
    })
}

/// Slot of script variable `name` (case-insensitive), -1 when the bus has none.
#[unsafe(no_mangle)]
pub extern "C" fn oo_var_slot(bus: *mut OoBus, name: *const c_char) -> i32 {
    let Some(name) = (unsafe { cstr(name) }) else { return -1 };
    with_bus(bus, -1, |b| b.v.var_slot(name).map(|i| i as i32).unwrap_or(-1))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_var_at(bus: *mut OoBus, slot: i32) -> f32 {
    with_bus(bus, 0.0, |b| if slot < 0 { 0.0 } else { b.v.state.vars.get(slot as usize).copied().unwrap_or(0.0) })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_var(bus: *mut OoBus, name: *const c_char, fallback: f32) -> f32 {
    let Some(name) = (unsafe { cstr(name) }) else { return fallback };
    with_bus(bus, fallback, |b| b.v.var(name).unwrap_or(fallback))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_set_var(bus: *mut OoBus, name: *const c_char, value: f32) -> i32 {
    let Some(name) = (unsafe { cstr(name) }) else { return 0 };
    with_bus(bus, 0, |b| {
        if name.eq_ignore_ascii_case("Dirt_Norm") {
            b.v.dirt = value.clamp(0.0, 1.0); // (the body's own: written to the variable every frame)
        }
        b.v.set_var(name, value) as i32
    })
}

/// How worn it is: shares of the pull and of the brakes (1 as new), the gearbox's howl 0..1, and `dry`: nothing left to
/// drive on (the throttle does nothing).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_wear(bus: *mut OoBus, power: f32, brakes: f32, gears: f32, dry: i32) {
    let ok = |v: f32, lo: f32| if v.is_finite() { v.clamp(lo, 1.0) } else { 1.0 };
    with_bus(bus, (), |b| {
        (b.wear.power, b.wear.brakes, b.wear.gears, b.wear.dry) = (ok(power, 0.1), ok(brakes, 0.2), if gears.is_finite() { gears.clamp(0.0, 1.0) } else { 0.0 }, dry != 0);
    })
}

/// The map's time of day (s since midnight), what the bus's scripts read as `Time`: its displays' clocks. It runs on by
/// itself; only a jump (more than two seconds off) is taken over.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_time(bus: *mut OoBus, seconds: f64) -> i32 {
    with_bus(bus, 0, |b| {
        let clock = &mut b.v.host.clock;
        if seconds.is_finite() && (clock.time - seconds).abs() > 2.0 {
            clock.time = seconds.rem_euclid(86400.0);
        }
        1
    })
}

/// The weather the bus's scripts read: `PrecipType` (0 none, 1 rain, 2 snow), `PrecipRate` (0 … 1) and
/// `StreetCond` (0 dry, 1 wet, 2 snow) - the wet glass, the wipers' film, the spray and the wet-lane sounds.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_weather(bus: *mut OoBus, precip_type: f32, precip_rate: f32, street_cond: f32) -> i32 {
    with_bus(bus, 0, |b| {
        b.v.host.precip_type = precip_type;
        b.v.host.precip_rate = precip_rate.clamp(0.0, 1.0);
        b.v.host.street_cond = street_cond.clamp(0.0, 2.0);
        1
    })
}

/// The water each wheel stands in, 3 floats each: how fast it flows (x, y; world, m/s) and how deep it is (m). In the order of
/// `oo_wheel_state`, then those of the sections behind (`oo_section_wheels`); `count` wheels, 0: dry. It holds that wheel back
/// and takes some of its grip at speed; deep water lifts the vehicle and a current takes it along.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_water(bus: *mut OoBus, water: *const f32, count: i32) {
    let waters: Vec<Vec3> = if water.is_null() || count <= 0 {
        Vec::new()
    } else {
        let given = unsafe { std::slice::from_raw_parts(water, count.min(64) as usize * 3) };
        let whole = |w: &[f32]| w.iter().all(|x| x.is_finite());
        given.chunks_exact(3).map(|w| if whole(w) { Vec3::new(w[0].clamp(-4.0, 4.0), w[1].clamp(-4.0, 4.0), w[2].clamp(0.0, 1.5)) } else { Vec3::ZERO }).collect()
    };
    with_bus(bus, (), |b| b.v.host.waters = waters)
}

/// Where the wheels of the sections behind the bus stand, section after section, axle after axle, left and right: 4 floats
/// each, the lowest point of the tyre (world) and half its width. Returns how many (`cap` at most); none for a rail vehicle.
#[unsafe(no_mangle)]
pub extern "C" fn oo_section_wheels(bus: *mut OoBus, out: *mut f32, cap: i32) -> i32 {
    if out.is_null() || cap <= 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        if b.v.ty.def.is_rail() {
            return 0;
        }
        let out = unsafe { std::slice::from_raw_parts_mut(out, cap as usize * 4) };
        let mut n = 0;
        for t in &b.v.trailers {
            let turned = t.body_rotation();
            for a in &t.ty.def.axles {
                let outer = a.max_width.max(0.6);
                let inner = if a.min_width > 0.0 && a.min_width < outer { a.min_width } else { outer * 0.7 };
                for side in [-1.0f32, 1.0] {
                    let Some(w) = out.get_mut(n * 4..n * 4 + 4) else { return n as i32 };
                    let p = t.position + turned.transform_vector3(Vec3::new(side * (outer + inner) * 0.25, a.long, -t.ground_lift())).as_dvec3();
                    w.copy_from_slice(&[p.x as f32, p.y as f32, p.z as f32, ((outer - inner) * 0.25).clamp(0.12, 0.4)]);
                    n += 1;
                }
            }
        }
        n as i32
    })
}

/// The air outside for the buses spawned from now on: `temp` and `dew` (the dew point) in degrees C. What the scripts
/// see at `{init}`: an engine, a cabin and the thermometers start at it.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_ambient(temp: f32, dew: f32) {
    omsi_sim::host::set_ambient_weather(temp, omsi_content::weather::absolute_humidity(temp, dew));
}

/// The air outside a bus: `Weather_Temperature`, `Weather_AbsHum` and the wind (m/s, world) of its scripts.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_air(bus: *mut OoBus, temp: f32, dew: f32, wind_x: f32, wind_y: f32) -> i32 {
    with_bus(bus, 0, |b| {
        b.v.host.temperature = temp;
        b.v.host.abs_humidity = omsi_content::weather::absolute_humidity(temp, dew);
        b.v.host.wind = Vec3::new(wind_x, wind_y, 0.0);
        1
    })
}

/// The mist on the inner side of the bus's panes, `dt` seconds on with `riders` aboard: `out` = its optical depth on the
/// windscreen, the sides and the rear pane, and how far the defroster has cleared the windscreen (0 ... 1).
#[unsafe(no_mangle)]
pub extern "C" fn oo_cabin_air(bus: *mut OoBus, dt: f32, riders: i32, out: *mut f32) -> i32 {
    with_bus(bus, 0, |b| {
        use omsi_weather::condensation::{CabinInputs, dew_point_of};
        // (the heating scripts count them: their breath dampens the cabin air; a train has them from `rail_drive`)
        if b.rail.is_none() {
            b.v.host.humans_count = riders.max(0) as f32;
        }
        let v = &b.v;
        let [x, y, z] = v.ty.def.bounding_box.map(|bb| [bb[0], bb[1], bb[2]]).unwrap_or([2.5, 12.0, 3.1]);
        // (the doors as the stock scripts name them; a bus without them: shut)
        let doors_open = (0..4).filter(|i| v.var(&format!("door_{}", i * 2)).is_some_and(|d| d > 0.5)).count();
        let temp = v.host.temperature;
        let inputs = CabinInputs {
            outside: temp,
            dew_point: dew_point_of(v.host.abs_humidity.max(0.0)).min(temp),
            speed: v.physics.speed.abs(),
            engine: omsi_sim::startup::engine_running(v),
            people: riders.max(0) as usize + 1,
            doors_open,
            precip: v.host.precip_type > 0.5 && v.host.precip_rate > 0.05,
            volume: x * y * z * 0.75,
            skin: 2.0 * (x * y + y * z + z * x),
            vehicle: Arc::as_ptr(&v.ty) as usize,
            position: v.position,
            scripted: v.scripted_cabin_air(),
        };
        b.cabin.step(dt, &inputs);
        if !out.is_null() {
            unsafe { std::ptr::copy_nonoverlapping(b.cabin.appearance().as_ptr(), out, 4) };
        }
        1
    })
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct OoStatus {
    pub speed_kmh: f32,
    pub engine_rpm: f32,
    pub engine_running: i32,
    pub power_on: i32,
    pub autostart_running: i32,
    pub voices: i32,
    pub audio_ok: i32,
    pub throttle: f32,
    pub brake: f32,
    pub steering: f32,
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_status(bus: *mut OoBus, out: *mut OoStatus) -> i32 {
    if out.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let g = global();
        let s = OoStatus {
            speed_kmh: b.v.physics.velocity_kmh(),
            engine_rpm: omsi_sim::startup::engine_rpm(&b.v).unwrap_or(0.0),
            engine_running: omsi_sim::startup::engine_running(&b.v) as i32,
            power_on: omsi_sim::startup::power_on(&b.v) as i32,
            autostart_running: b.startup.is_some() as i32,
            voices: g.map(|g| g.audio.voice_count() as i32).unwrap_or(0),
            audio_ok: g.map(|g| g.audio.enabled as i32).unwrap_or(0),
            throttle: b.axes.throttle,
            brake: b.axes.brake,
            steering: b.axes.steering,
        };
        let s = match b.car.as_ref() {
            Some(c) => OoStatus { engine_rpm: c.rpm, engine_running: c.engine as i32, power_on: 1, autostart_running: 0, ..s },
            None => s,
        };
        unsafe { *out = s };
        1
    })
}

static TEST_LOCK: Mutex<()> = Mutex::new(());
#[doc(hidden)]
pub fn test_lock() -> std::sync::MutexGuard<'static, ()> {
    TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner())
}


// ---------------------------------------------------------------- meshes as openOMSI poses them

/// Number of meshes openOMSI animates for this bus (LOD 0, model.cfg order).
#[unsafe(no_mangle)]
pub extern "C" fn oo_mesh_count(bus: *mut OoBus) -> i32 {
    // the front section's meshes, then each coupled section's (see oo_section_info)
    with_bus(bus, 0, |b| (b.v.ty.meshes.len() + b.v.trailers.iter().map(|t| t.ty.meshes.len()).sum::<usize>()) as i32)
}

/// The paint of the player's train mesh i: its scheme's texture swaps as "<default texture, lower case>\t<file>\n"
/// lines (openOMSI `scheme_substitutions`). A coupled section takes the scheme of the same name as the front's
/// (the AGG300's three `.cti` folders list the same adverts), else the same index. Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_paint(bus: *mut OoBus, i: i32, buf: *mut c_char, cap: usize) -> usize {
    with_bus(bus, 0, |b| {
        let Some((part, _)) = train_mesh(b, i.max(0) as usize) else { return 0 };
        let front = b.v.host.paint_scheme.flatten();
        let ty = match part {
            None => &b.v.ty,
            Some(t) => &b.v.trailers[t].ty,
        };
        let scheme = match (part, front) {
            (None, s) => s,
            (Some(_), Some(s)) => b
                .v
                .ty
                .paint_schemes
                .get(s)
                .and_then(|p| ty.paint_schemes.iter().position(|q| q.name.eq_ignore_ascii_case(&p.name)))
                .or((s < ty.paint_schemes.len()).then_some(s)),
            _ => None,
        };
        let Some(s) = scheme else { return 0 };
        let mut out = String::new();
        for (from, to) in ty.scheme_substitutions(s, omsi_texture::find_texture).0 {
            out.push_str(&from);
            out.push('\t');
            out.push_str(&to);
            out.push('\n');
        }
        write_cstr(&out, buf, cap)
    })
}

/// How many repaints (`.cti` schemes) the bus has.
#[unsafe(no_mangle)]
pub extern "C" fn oo_paint_count(bus: *mut OoBus) -> i32 {
    with_bus(bus, 0, |b| b.v.ty.paint_schemes.len() as i32)
}

/// The name of repaint k (its `[item]` name); the one in use when k < 0. Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_paint_name(bus: *mut OoBus, k: i32, buf: *mut c_char, cap: usize) -> usize {
    with_bus(bus, 0, |b| {
        let i = if k < 0 { b.v.host.paint_scheme.flatten() } else { Some(k as usize) };
        match i.and_then(|i| b.v.ty.paint_schemes.get(i)) {
            Some(p) => write_cstr(&p.name, buf, cap),
            None => 0,
        }
    })
}

/// Puts the repaint named `name` on (case ignored; OMSI's vehicle dialog: `Colorscheme` and its `[setvar]`s).
/// Returns its index, -1 when the bus has none of that name.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_paint(bus: *mut OoBus, name: *const c_char) -> i32 {
    let Some(name) = (unsafe { cstr(name) }) else { return -1 };
    with_bus(bus, -1, |b| {
        let Some(i) = b.v.ty.paint_schemes.iter().position(|p| p.name.trim().eq_ignore_ascii_case(name.trim())) else {
            return -1;
        };
        b.v.host.paint_scheme = Some(Some(i));
        b.v.apply_paint_vars(Some(i));
        i as i32
    })
}

/// The text a `[texttexture]` / `[texttexture_enh]` field shows now (UTF-8): a script string variable of the
/// player's bus, or the number of a built-in string (openOMSI `text_texture_string`). Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_texttex_string(bus: *mut OoBus, field: *const c_char, buf: *mut c_char, cap: usize) -> usize {
    if field.is_null() {
        return 0;
    }
    let field = unsafe { CStr::from_ptr(field) }.to_string_lossy().into_owned();
    with_bus(bus, 0, |b| write_cstr(&b.v.text_texture_string(field.trim()), buf, cap))
}

/// Mesh i's .o3d path (UTF-8, NUL-terminated); returns the length, 0 when out of range.
#[unsafe(no_mangle)]
pub extern "C" fn oo_mesh_file(bus: *mut OoBus, i: i32, buf: *mut c_char, cap: usize) -> usize {
    if buf.is_null() || cap == 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some((part, k)) = train_mesh(b, i.max(0) as usize) else { return 0 };
        let ty = match part {
            None => &b.v.ty,
            Some(t) => &b.v.trailers[t].ty,
        };
        let Some(m) = ty.meshes.get(k) else { return 0 };
        let s = m.file.to_string_lossy();
        let bytes = s.as_bytes();
        let n = bytes.len().min(cap - 1);
        unsafe {
            std::ptr::copy_nonoverlapping(bytes.as_ptr(), buf as *mut u8, n);
            *buf.add(n) = 0;
        }
        n
    })
}

/// Mesh i in the world (body pose x its animation; shadow blobs laid on the wheels' plane), as a
/// DirectXMath row-vector matrix in row-major order (glam's column order).
#[unsafe(no_mangle)]
pub extern "C" fn oo_mesh_world(bus: *mut OoBus, i: i32, out16: *mut f32) -> i32 {
    if out16.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some((part, k)) = train_mesh(b, i as usize) else { return 0 };
        let m = match part {
            None => glam::Mat4::from_translation(b.v.position.as_vec3()) * b.v.mesh_local_transform(k),
            Some(t) => {
                let tp = &b.v.trailers[t];
                glam::Mat4::from_translation(tp.position.as_vec3()) * tp.mesh_local_transform(k)
            }
        };
        unsafe { std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out16, 16) };
        1
    })
}

/// As `oo_mesh_world`, and in `lo3` what the floats of its place leave out (m): the place is the sum of both.
#[unsafe(no_mangle)]
pub extern "C" fn oo_mesh_world_exact(bus: *mut OoBus, i: i32, out16: *mut f32, lo3: *mut f32) -> i32 {
    if out16.is_null() || lo3.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some((part, k)) = train_mesh(b, i as usize) else { return 0 };
        let (place, local) = match part {
            None => (b.v.position, b.v.mesh_local_transform(k)),
            Some(t) => (b.v.trailers[t].position, b.v.trailers[t].mesh_local_transform(k)),
        };
        let m = glam::Mat4::from_translation(place.as_vec3()) * local;
        let lo = (place + local.w_axis.truncate().as_dvec3() - m.w_axis.truncate().as_dvec3()).as_vec3();
        unsafe {
            std::ptr::copy_nonoverlapping(m.to_cols_array().as_ptr(), out16, 16);
            std::ptr::copy_nonoverlapping(lo.to_array().as_ptr(), lo3, 3);
        }
        1
    })
}

/// Whether mesh i is shown ([visible] / [visible_range] conditions on the script variables).
#[unsafe(no_mangle)]
pub extern "C" fn oo_mesh_visible(bus: *mut OoBus, i: i32) -> i32 {
    with_bus(bus, 1, |b| {
        let Some((part, k)) = train_mesh(b, i.max(0) as usize) else { return 0 };
        let v = &b.v;
        let ty = match part {
            None => &v.ty,
            Some(t) => &v.trailers[t].ty,
        };
        let Some(m) = ty.meshes.get(k) else { return 0 };
        // (a coupled section's meshes go by the front section's variables, as it animates)
        ty.model.meshes.get(m.def_index).and_then(|d| d.visible_by(|n| v.var(n))).unwrap_or(true) as i32
    })
}

/// Analog controls over the keys (throttle 0..1, brake 0..1, steering -1 left .. +1 right);
/// active = 0 hands control back to the keyboard axes.
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_analog(bus: *mut OoBus, active: i32, throttle: f32, brake: f32, steering: f32) {
    with_bus(bus, (), |b| {
        b.analog = (active != 0).then_some((throttle.clamp(0.0, 1.0), brake.clamp(0.0, 1.0), steering.clamp(-1.0, 1.0)));
        if let Some(w) = b.car.as_mut().and_then(|c| c.works.as_mut()) {
            w.pedals = false;
        }
    })
}

/// Full lock curvature (1/m) of the bus, for an autopilot's steering.
#[unsafe(no_mangle)]
pub extern "C" fn oo_inv_min_turn_radius(bus: *mut OoBus) -> f32 {
    with_bus(bus, 0.1, |b| b.v.ty.def.inv_min_turn_radius)
}

// ---------------------------------------------------------------- audio probe (loopback)

/// Record what reaches every output device (WASAPI loopback) for `seconds` on a background
/// thread: logs each device's level once a second and writes `<wav_dir>/oo_loopback_<n>.wav`
/// (16-bit) per device. Proves whether the sound leaves the program and where it goes.
#[unsafe(no_mangle)]
pub extern "C" fn oo_audio_probe(seconds: f32, wav_dir: *const c_char) -> i32 {
    let dir = unsafe { cstr(wav_dir) }.map(PathBuf::from);
    guard(0, || {
        std::thread::spawn(move || {
            if catch_unwind(AssertUnwindSafe(|| loopback_all(seconds, dir))).is_err() {
                say(2, "audio probe panicked");
            }
        });
        1
    })
}

struct Rec {
    name: String,
    channels: usize,
    rate: u32,
    buf: Arc<Mutex<Vec<f32>>>,
    _stream: cpal::Stream,
}

fn loopback_all(seconds: f32, dir: Option<PathBuf>) {
    use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
    let host = cpal::default_host();
    let default_name = host.default_output_device().and_then(|d| d.name().ok()).unwrap_or_default();
    let devices: Vec<cpal::Device> = match host.output_devices() {
        Ok(d) => d.collect(),
        Err(e) => {
            say(2, &format!("audio probe: no output devices: {e}"));
            return;
        }
    };
    let mut recs: Vec<Rec> = Vec::new();
    for (n, d) in devices.into_iter().enumerate() {
        let name = d.name().unwrap_or_else(|_| format!("device {n}"));
        let Ok(cfg) = d.default_output_config() else { continue };
        let channels = cfg.channels() as usize;
        let rate = cfg.sample_rate().0;
        let buf = Arc::new(Mutex::new(Vec::<f32>::new()));
        let b2 = buf.clone();
        let format = cfg.sample_format();
        let stream = match format {
            cpal::SampleFormat::F32 => d.build_input_stream(
                &cfg.into(),
                move |data: &[f32], _: &cpal::InputCallbackInfo| {
                    b2.lock().unwrap_or_else(|e| e.into_inner()).extend_from_slice(data)
                },
                |e| say(1, &format!("audio probe stream error: {e}")),
                None,
            ),
            cpal::SampleFormat::I16 => d.build_input_stream(
                &cfg.into(),
                move |data: &[i16], _: &cpal::InputCallbackInfo| {
                    b2.lock().unwrap_or_else(|e| e.into_inner()).extend(data.iter().map(|&x| x as f32 / 32768.0))
                },
                |e| say(1, &format!("audio probe stream error: {e}")),
                None,
            ),
            f => {
                say(1, &format!("audio probe: {name}: sample format {f:?} not handled"));
                continue;
            }
        };
        match stream {
            Ok(s) => {
                if s.play().is_ok() {
                    let tag = if name == default_name { " (default)" } else { "" };
                    say(0, &format!("audio probe: listening to {name}{tag}"));
                    recs.push(Rec { name, channels, rate, buf, _stream: s });
                }
            }
            Err(e) => say(1, &format!("audio probe: cannot loop back {name}: {e}")),
        }
    }
    let mut kept: Vec<Vec<f32>> = vec![Vec::new(); recs.len()];
    let secs = seconds.clamp(1.0, 120.0) as usize;
    for s in 0..secs {
        std::thread::sleep(std::time::Duration::from_secs(1));
        let mut line = format!("audio probe t={}s:", s + 1);
        for (k, r) in recs.iter().enumerate() {
            let chunk: Vec<f32> = std::mem::take(&mut *r.buf.lock().unwrap_or_else(|e| e.into_inner()));
            let rms = if chunk.is_empty() { 0.0 } else { (chunk.iter().map(|x| x * x).sum::<f32>() / chunk.len() as f32).sqrt() };
            let peak = chunk.iter().fold(0f32, |m, x| m.max(x.abs()));
            line += &format!(" [{} rms={rms:.4} peak={peak:.3} n={}]", r.name, chunk.len());
            kept[k].extend_from_slice(&chunk);
        }
        say(0, &line);
    }
    if let Some(dir) = dir {
        for (k, r) in recs.iter().enumerate() {
            let path = dir.join(format!("oo_loopback_{k}.wav"));
            if write_wav(&path, &kept[k], r.channels, r.rate).is_ok() {
                say(0, &format!("audio probe: wrote {} ({})", path.display(), r.name));
            }
        }
    }
}

fn write_wav(path: &Path, samples: &[f32], channels: usize, rate: u32) -> std::io::Result<()> {
    use std::io::Write;
    let ch = channels.max(1) as u16;
    let data_len = (samples.len() * 2) as u32;
    let mut f = std::io::BufWriter::new(std::fs::File::create(path)?);
    f.write_all(b"RIFF")?;
    f.write_all(&(36 + data_len).to_le_bytes())?;
    f.write_all(b"WAVEfmt ")?;
    f.write_all(&16u32.to_le_bytes())?;
    f.write_all(&1u16.to_le_bytes())?;
    f.write_all(&ch.to_le_bytes())?;
    f.write_all(&rate.to_le_bytes())?;
    f.write_all(&(rate * ch as u32 * 2).to_le_bytes())?;
    f.write_all(&(ch * 2).to_le_bytes())?;
    f.write_all(&16u16.to_le_bytes())?;
    f.write_all(b"data")?;
    f.write_all(&data_len.to_le_bytes())?;
    for &x in samples {
        f.write_all(&((x.clamp(-1.0, 1.0) * 32767.0) as i16).to_le_bytes())?;
    }
    Ok(())
}


/// Log openOMSI's own report of the bus's sound set: every entry heard (level, pitch), ready but
/// silent, or off and why (no clip, viewpoint, condition, volume curve, frequency).
#[unsafe(no_mangle)]
pub extern "C" fn oo_sound_report(bus: *mut OoBus) {
    with_bus(bus, (), |b| {
        let Some(g) = global() else { return };
        let Some(ss) = b.sounds.as_ref() else {
            say(1, "sound report: the bus has no sound set");
            return;
        };
        let v = &b.v;
        let lines = ss.report(&g.audio, &|n| v.var(n));
        let heard = lines.iter().filter(|l| l.contains(" heard")).count();
        let no_clip = lines.iter().filter(|l| l.contains("no clip")).count();
        say(0, &format!("sound report: {} entries, {heard} heard, {no_clip} without clip, voices {}, listener {:?}",
            lines.len(), g.audio.voice_count(), g.audio.listener_position()));
        for l in lines.iter().filter(|l| l.contains(" heard")) {
            say(0, &format!("  {l}"));
        }
    })
}


/// Log the rigid body's wheels (ground, compression, load, walls met, step force) and the body.
#[unsafe(no_mangle)]
pub extern "C" fn oo_debug_wheels(bus: *mut OoBus) {
    with_bus(bus, (), |b| {
        let Some(rb) = b.v.rigid.as_ref() else {
            say(1, "debug: no rigid body");
            return;
        };
        say(0, &format!("debug body: pos {:?} vel {:?} omega {:?} holding {} speed {:.2} km/h",
            rb.position, rb.velocity, rb.omega, rb.holding, b.v.physics.velocity_kmh()));
        for (i, w) in rb.wheels.iter().enumerate() {
            say(0, &format!("  wheel {i}: ground_z {:.3} seen {} on_ground {} touch {:?} compression {:.3} load {:.0} walls {} step_force {:.0} spin {:.2} locked {} slipping {} lat_defl {:.3}",
                w.ground_z, w.ground_seen, w.on_ground, w.touch, w.compression, w.load, w.walls.len(), w.step_force, w.spin, w.locked, w.slipping, w.lat_defl));
            for f in w.walls.iter().take(3) {
                say(0, &format!("    wall {f:?}"));
            }
        }
    })
}

/// The lit lamps (`[light_enh]`, `[light_enh_2]`) of a vehicle and the sections it tows, in the world:
/// x, y, z, direction x, y, z (0 for an omni light), r, g, b (0..1), size x level. A lamp is lit while its
/// script variable is (headlights, brake, blinkers, reversing light: what openOMSI shows as the lamp's glow).
pub(crate) fn vehicle_lamps(v: &VehicleInstance, out: &mut Vec<[f32; 10]>, cap: usize) {
    let level = |n: &str| -> f32 {
        if n.trim().is_empty() {
            1.0
        } else {
            v.var(n).unwrap_or(0.0).clamp(0.0, 1.0)
        }
    };
    let norm = |c: [f32; 3]| if c.iter().any(|x| *x > 1.0) { [c[0] / 255.0, c[1] / 255.0, c[2] / 255.0] } else { c };
    let mut part = |pos: DVec3, ty: &VehicleType, xf: &dyn Fn(usize) -> glam::Mat4| {
        for (mi, me) in ty.meshes.iter().enumerate() {
            let Some(d) = ty.model.meshes.get(me.def_index) else { continue };
            if d.light_enh.is_empty() && d.light_enh_2.is_empty() {
                continue;
            }
            if !d.visible_by(|n| v.var(n)).unwrap_or(true) {
                continue;
            }
            let m = glam::Mat4::from_translation(pos.as_vec3()) * xf(mi);
            for l in &d.light_enh_2 {
                let lv = level(&l.variable);
                if lv < 0.05 || out.len() >= cap {
                    continue;
                }
                let p = m.transform_point3(Vec3::from(l.pos));
                let dir = if l.omni { Vec3::ZERO } else { m.transform_vector3(Vec3::from(l.dir)).normalize_or_zero() };
                let c = norm(l.color);
                out.push([p.x, p.y, p.z, dir.x, dir.y, dir.z, c[0], c[1], c[2], l.size.max(0.05) * lv]);
            }
            for l in &d.light_enh {
                let lv = level(&l.variable);
                if lv < 0.05 || out.len() >= cap {
                    continue;
                }
                let p = m.transform_point3(Vec3::from(l.pos));
                let c = norm(l.color);
                out.push([p.x, p.y, p.z, 0.0, 0.0, 0.0, c[0], c[1], c[2], l.size.max(0.05) * lv]);
            }
        }
    };
    part(v.position, &v.ty, &|i| v.mesh_local_transform(i));
    for tp in &v.trailers {
        part(tp.position, &tp.ty, &|i| tp.mesh_local_transform(i));
    }
}

/// `[smoothskin]` train mesh i as its `[setbone]` bones hold it now (openOMSI `skin_vertices`: the bones move
/// the vertices first, the mesh's own motion comes on top - Omsi.exe's order): 6 floats a vertex (position,
/// normal) in the mesh's own frame, in the file's vertex order. Returns the vertex count (0: not skinned, or
/// more than `cap`).
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_skinned(bus: *mut OoBus, i: i32, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some((part, k)) = train_mesh(b, i.max(0) as usize) else { return 0 };
        let n_vars = b.v.state.vars.len();
        let got = match part {
            None => b.v.skinned(k),
            Some(t) => b.v.trailers.get_mut(t).and_then(|tp| tp.skinned(k, n_vars)),
        };
        let Some((pos, nrm)) = got else { return 0 };
        if pos.len() > cap {
            return 0;
        }
        let dst = unsafe { std::slice::from_raw_parts_mut(out, pos.len() * 6) };
        for (v, p) in pos.iter().enumerate() {
            let n = nrm.get(v).copied().unwrap_or(Vec3::Z);
            dst[v * 6..v * 6 + 6].copy_from_slice(&[p.x, p.y, p.z, n.x, n.y, n.z]);
        }
        pos.len()
    })
}

/// The bus's lit `[light_enh]` / `[light_enh_2]` coronas (see `vehicle_lamps`), 10 floats each: glows to draw at
/// the lamps, never lights. Returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_coronas(bus: *mut OoBus, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let mut v = Vec::new();
        vehicle_lamps(&b.v, &mut v, cap);
        if let Some(r) = &b.rail {
            r.sound.glows(&mut v, cap); // (the sparks of its flanges)
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 10) };
        v.len()
    })
}

/// The bus's lit `[interiorlight]`s (front section, then each coupled section), 8 floats each: world x y z,
/// range (m), r g b (0..1), level (its variable, 0..1). They light only the meshes that name them in
/// `[illumination_interior]` (openOMSI 06_lights.wgsl: OMSI's Direct3D point light, 1 / (d² / range²)).
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_interior_lights(bus: *mut OoBus, out: *mut f32, cap: usize) -> usize {
    if out.is_null() || cap == 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let mut v: Vec<[f32; 8]> = Vec::new();
        // (lamp: position, range, colour, variable)
        let mut part = |lamps: Vec<([f32; 3], f32, [f32; 3], String)>, origin: DVec3, rot: glam::Mat4, val: &dyn Fn(&str) -> f32| {
            for (pos, range, color, var) in lamps {
                if v.len() >= cap {
                    return;
                }
                let lv = val(var.trim()).clamp(0.0, 1.0);
                if lv < 0.02 {
                    continue;
                }
                let p = origin.as_vec3() + rot.transform_point3(Vec3::from(pos));
                let c = color;
                let c = if c.iter().any(|x| *x > 1.0) { [c[0] / 255.0, c[1] / 255.0, c[2] / 255.0] } else { c };
                v.push([p.x, p.y, p.z, range.max(0.1), c[0], c[1], c[2], lv]);
            }
        };
        let val = |n: &str| -> f32 { b.v.var(n).unwrap_or(0.0) };
        let lamps = b.v.ty.model.interior_lights.iter().map(|l| (l.pos, l.range, l.color, l.variable.clone())).collect();
        part(lamps, b.v.position, b.v.body_rotation(), &val);
        for t in &b.v.trailers {
            let tval = |n: &str| -> f32 { t.run_var(n).unwrap_or_else(|| b.v.var(n).unwrap_or(0.0)) };
            let lamps = t.ty.model.interior_lights.iter().map(|l| (l.pos, l.range, l.color, l.variable.clone())).collect();
            part(lamps, t.position, t.body_rotation(), &tval);
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 8) };
        v.len()
    })
}

/// The bus's lit lamps (see `vehicle_lamps`), 10 floats each, at most `cap`. Returns how many.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_lamps(bus: *mut OoBus, out: *mut f32, cap: usize) -> usize {
    if out.is_null() {
        return 0;
    }
    with_bus(bus, 0, |b| {
        // The player's bus lights the world with its headlights only: the `[spotlight]` its `Spot_Select`
        // picks (-1 off), as Omsi.exe's one player spot (openOMSI omsi-scene lights.rs). Its `[light_enh]` /
        // `[light_enh_2]` are coronas - glows that light nothing; fed as lamps, the thirty saloon ceiling
        // lamps of the AGG300 lit the street and the trees through its own roof.
        let mut v: Vec<[f32; 10]> = Vec::new();
        let sel = b.v.var("Spot_Select").unwrap_or(-1.0);
        if sel >= 0.0 && cap > 0 {
            if let Some(sp) = b.v.ty.model.spotlights.get(sel as usize) {
                let s = sp.values;
                let body = b.v.body_rotation();
                let p = b.v.position.as_vec3() + body.transform_point3(Vec3::new(s[0], s[1], s[2]));
                let d = body.transform_vector3(Vec3::new(s[3], s[4], s[5])).normalize_or_zero();
                let c = if s[6] > 1.0 || s[7] > 1.0 || s[8] > 1.0 { [s[6] / 255.0, s[7] / 255.0, s[8] / 255.0] } else { [s[6], s[7], s[8]] };
                // (a left and a right lamp at the bus's front corners, the spot's colour)
                let half = b.v.ty.def.bounding_box.map(|bb| bb[0] * 0.5 * 0.8).unwrap_or(1.0);
                let side = body.transform_vector3(Vec3::X).normalize_or_zero() * half;
                for q in [p - side, p + side] {
                    if v.len() < cap {
                        v.push([q.x, q.y, q.z, d.x, d.y, d.z, c[0], c[1], c[2], 0.6]);
                    }
                }
            }
        }
        unsafe { std::ptr::copy_nonoverlapping(v.as_ptr() as *const f32, out, v.len() * 10) };
        v.len()
    })
}
