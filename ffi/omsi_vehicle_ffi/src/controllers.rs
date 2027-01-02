//! Wheels, pedals, joysticks and gamepads for the editor (Feditor 1.38, mod_controllers): openOMSI's own
//! `omsi_input::controllers` - DirectInput and gilrs, hot plug, `gamectrler.cfg`, dead zones, curves, force
//! feedback - over the C ABI.
//!
//! The devices are read on a thread of their own, so the picture never waits for them and the wheel gets its
//! forces evenly. That thread is also the forces' safety: they need a sign of life from the editor (`oo_ctl_frame`,
//! every frame); without one for `WATCHDOG` - a freeze, a long load, a crash - the wheel is let go.
//! The set-up is kept in a file of Feditor's own. OMSI's and openOMSI's `gamectrler.cfg` are only read, the first time.

use std::collections::{HashMap, VecDeque};
use std::ffi::c_char;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant};

use omsi_input::controllers::{self as ctl, Analog, Connected, Controllers, DeviceCfg, Devices, FfInput, FfTune, Func, HAT_BUTTONS, PadSticks, SimDevice, names_match};
use omsi_input::ffb_calibration::Calibration;
use omsi_input::gamepad_profile;

use crate::{OoBus, OoLogFn, cstr, guard, say, with_bus, write_cstr};

/// No sign of life from the editor for this long: no force.
const WATCHDOG: Duration = Duration::from_millis(250);

// what an event is (oo_ctl_event)
const EV_ACTION: i32 = 1; // an action of the bus or the view, pressed / let go
const EV_REPEAT: i32 = 2; // a held "continuous" button, again
const EV_PAD: i32 = 3; // a gamepad's button by its name, while nobody drives
const EV_RAW: i32 = 4; // "device\tbutton" pressed while a button is being assigned
const EV_SET_UP: i32 = 5; // a device set up by itself: its name
const EV_UNKNOWN: i32 = 6; // a device that is not set up: its name
const EV_TEST: i32 = 7; // the wheel's direction test: pressed = it worked

#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoCtlSettings {
    pub enabled: i32,
    pub ff_enabled: i32,
    pub ff_gain: f32,
    pub ff_road: f32,
    pub ff_engine: f32,
    pub deadzone: f32,
    pub pad_deadzone: f32,
    pub steer_gain: f32,
    pub pedal_throttle: f32,
    pub pedal_brake: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoCtlFrame {
    pub dt: f32,
    pub focused: i32,
    pub driving: i32,
    pub paused: i32,
    pub analog: i32,
    pub capture: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct OoCtlOut {
    pub devices: i32,
    pub pad: i32,
    pub used: i32,
    pub look: [f32; 2],
    pub left: [f32; 2],
    pub right: [f32; 2],
    pub triggers: [f32; 2],
    pub steering: f32,
    pub throttle: f32,
    pub brake: f32,
    pub clutch: f32,
    pub force: f32,
}

#[derive(Clone, Copy)]
struct Input {
    at: Instant,
    focused: bool,
    driving: bool,
    forces: bool,
    capture: bool,
    ff: FfInput,
}

#[derive(Clone, Copy, Default)]
struct Out {
    analog: Analog,
    sticks: Option<PadSticks>,
    devices: usize,
    force: f32,
}

enum Cmd {
    Set { device: String, what: String, index: usize, value: String },
    Test(String),
    Sim(String),
}

struct Shared {
    input: Mutex<Input>,
    settings: Mutex<Option<OoCtlSettings>>,
    out: Mutex<Out>,
    events: Mutex<VecDeque<(i32, String, bool)>>,
    cmds: Mutex<Vec<Cmd>>,
    /// The devices as text for the settings page, and when that last asked for it.
    list: Mutex<(String, Option<Instant>)>,
    stop: AtomicBool,
}

impl Shared {
    fn new() -> Shared {
        Shared {
            input: Mutex::new(Input { at: Instant::now(), focused: false, driving: false, forces: false, capture: false, ff: FfInput::default() }),
            settings: Mutex::new(None),
            out: Mutex::new(Out::default()),
            events: Mutex::new(VecDeque::new()),
            cmds: Mutex::new(Vec::new()),
            list: Mutex::new((String::new(), None)),
            stop: AtomicBool::new(false),
        }
    }

    fn emit(&self, kind: i32, name: &str, down: bool) {
        let mut q = lock(&self.events);
        // (nobody takes them - a long load: presses are dropped, what is let go never is)
        if q.len() < 256 || !down {
            q.push_back((kind, name.to_string(), down));
        }
    }
}

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

/// A stick to edit with: two centred axes and buttons, not a wheel nor pedals (one lying on the desk would
/// push the camera away).
fn edit_joystick(c: &Connected) -> bool {
    let n = c.name.to_ascii_lowercase();
    !c.gamepad && !c.ff_capable && c.buttons > 0 && [0, 1].iter().all(|k| c.axes.iter().any(|(s, _)| s == k))
        && !["wheel", "pedal", "racing", "shift", "gear", "brake", "throttle", "rudder"].iter().any(|w| n.contains(w))
}

/// How soon after a device is there a direction of its hat counts as held from before: a wheel, a virtual joystick
/// or a worn pad may say "up" for ever, and the pointer would go up by itself. It counts once it was seen let go.
const HAT_SETTLE: Duration = Duration::from_millis(1500);

/// The sticks as the hand moves them: one that was off its centre when it came counts from when it was seen near it,
/// and one that rests a little off it (drift) has its centre there.
#[derive(Default)]
struct StickRest {
    free: [bool; 4],
    last: [f32; 4],
    rest: [f32; 4],
    since: [Option<Instant>; 4],
}

impl StickRest {
    fn settle(&mut self, p: &mut PadSticks, now: Instant) {
        const DRIFT: f32 = 0.35; // (further than this it is a hand)
        for (k, v) in p.left.iter_mut().chain(&mut p.right).enumerate() {
            let x = *v;
            if (x - self.last[k]).abs() > 0.02 || self.since[k].is_none() {
                self.last[k] = x;
                self.since[k] = Some(now);
            }
            let still = self.since[k].is_some_and(|t| now.saturating_duration_since(t) >= Duration::from_secs(3));
            if x.abs() < 0.02 {
                self.rest[k] = 0.0;
                self.free[k] = true;
            } else if x.abs() < DRIFT && (still || !self.free[k]) {
                self.rest[k] = x;
                self.free[k] = true;
            }
            let r = self.rest[k];
            *v = match () {
                _ if !self.free[k] => 0.0,
                _ if r == 0.0 || x * r < 0.0 => x,
                _ if x.abs() <= r.abs() + 0.05 => 0.0,
                _ => x,
            };
        }
    }
}

struct Test {
    name: String,
    axis: usize,
    run: Calibration,
    since: Instant,
}

/// The thread's side: the devices and what is held down on them.
struct Worker {
    c: Controllers,
    own: PathBuf,
    held: Vec<String>,
    held_pad: Vec<String>,
    /// Joysticks seen with their stick at rest.
    centred: Vec<String>,
    /// The devices there are and since when.
    since: Vec<(String, Instant)>,
    rest: StickRest,
    test: Option<Test>,
    repeat_t: f32,
    last: Instant,
}

impl Worker {
    fn new(c: Controllers, own: PathBuf) -> Worker {
        Worker { c, own, held: Vec::new(), held_pad: Vec::new(), centred: Vec::new(), since: Vec::new(), rest: StickRest::default(), test: None, repeat_t: 0.0, last: Instant::now() }
    }

    fn save(&self) {
        if self.own.as_os_str().is_empty() {
            return;
        }
        if let Err(e) = ctl::save_cfg_to(&self.own, &self.c.configuration()) {
            say(1, &format!("controllers: the set-up was not saved ({e})"));
        }
    }

    /// One round: read, tell, push. Returns how long to rest until the next one.
    fn step(&mut self, sh: &Shared, now: Instant) -> Duration {
        let dt = now.saturating_duration_since(self.last).as_secs_f32().min(0.1);
        self.last = now;
        let inp = *lock(&sh.input);
        let alive = now.saturating_duration_since(inp.at) < WATCHDOG;
        if let Some(s) = lock(&sh.settings).take() {
            self.settings(&s);
        }
        let cmds = std::mem::take(&mut *lock(&sh.cmds));
        for cmd in cmds {
            self.command(sh, cmd, &inp);
        }
        self.c.set_focus(inp.focused);
        self.c.set_editing(inp.capture);
        let analog = self.c.poll();
        let connected = self.c.connected();
        self.since.retain(|(n, _)| connected.iter().any(|c| c.name == *n));
        for c in &connected {
            if !self.since.iter().any(|(n, _)| *n == c.name) {
                self.since.push((c.name.clone(), now));
            }
        }
        self.tell(sh, &inp, &connected, dt);

        if self.test.is_some() {
            self.test_step(sh, &inp, &connected, now);
        } else {
            let on = alive && inp.focused && inp.forces;
            self.c.feedback(FfInput { on, dt, ..inp.ff });
        }
        *lock(&sh.out) = Out {
            analog: if inp.focused { analog } else { Analog::default() },
            sticks: if inp.focused && !inp.driving {
                let mut p = self.sticks(&connected);
                match &mut p {
                    Some(p) => self.rest.settle(p, now),
                    None => self.rest = StickRest::default(),
                }
                p
            } else {
                None
            },
            devices: connected.len(),
            force: self.c.devices.sim.iter().find(|s| s.ff).map_or(0.0, |s| s.force),
        };
        let watched = {
            let mut l = lock(&sh.list);
            let w = l.1.is_some_and(|t| now.saturating_duration_since(t) < Duration::from_secs(1));
            if w {
                l.0 = list_text(&connected, &self.c.configuration(), &self.c.disabled);
            }
            w
        };
        // (DirectInput takes a force 100 times a second at most: 11 ms is as fast as it is of use)
        Duration::from_millis(match () {
            _ if connected.is_empty() || !inp.focused => 250,
            _ if inp.driving || watched || inp.capture || self.test.is_some() => 11,
            _ => 16,
        })
    }

    fn settings(&mut self, s: &OoCtlSettings) {
        let c = &mut self.c;
        c.enabled = s.enabled != 0;
        c.ff_enabled = s.ff_enabled != 0;
        c.ff_gain = s.ff_gain.clamp(0.0, 1.5);
        c.ff_road = s.ff_road.clamp(0.0, 2.0);
        c.ff_engine = s.ff_engine.clamp(0.0, 2.0);
        c.deadzone = s.deadzone.clamp(0.0, 0.3);
        c.pad_deadzone = s.pad_deadzone.clamp(0.0, 0.4);
        c.steer_gain = s.steer_gain.clamp(0.25, 4.0);
        c.pedal_throttle = s.pedal_throttle.clamp(0.25, 4.0);
        c.pedal_brake = s.pedal_brake.clamp(0.25, 4.0);
    }

    fn tell(&mut self, sh: &Shared, inp: &Input, connected: &[Connected], dt: f32) {
        // the bus's and the view's actions: pressed only while driving, let go always
        let take = inp.driving && inp.focused && !inp.capture;
        for (a, down) in std::mem::take(&mut self.c.actions) {
            if down {
                if take {
                    sh.emit(EV_ACTION, &a, true);
                    self.held.push(a);
                }
            } else if let Some(i) = self.held.iter().position(|h| *h == a) {
                self.held.remove(i);
                sh.emit(EV_ACTION, &a, false);
            }
        }
        if !take {
            for a in self.held.drain(..) {
                sh.emit(EV_ACTION, &a, false);
            }
        }
        self.repeat_t += dt;
        if self.repeat_t >= 0.1 {
            self.repeat_t = 0.0;
            for a in self.c.repeating.iter().filter(|a| self.held.contains(a)) {
                sh.emit(EV_REPEAT, a, true);
            }
        }
        // a gamepad's or a joystick's buttons by what they are, while nobody drives
        let mut pads: Vec<(String, bool)> = std::mem::take(&mut self.c.pad_events)
            .into_iter()
            .map(|(n, b, down)| (n, format!("{b:?}"), down))
            // (held from before it was there: not until it was let go)
            .filter(|(n, b, down)| {
                let new = self.since.iter().find(|(s, _)| s == n).is_none_or(|(_, t)| self.last.saturating_duration_since(*t) < HAT_SETTLE);
                !(*down && new && b.starts_with("DPad"))
            })
            .map(|(_, b, down)| (b, down))
            .collect();
        for (name, n, down) in &self.c.raw_buttons {
            if inp.capture && *down {
                sh.emit(EV_RAW, &format!("{name}\t{n}"), true);
            }
            if ctl::find_connected(connected, name).is_some_and(edit_joystick) {
                // (not the hat: it moves the pointer, and only a gamepad's does)
                if let Some(b) = gamepad_profile::xbox_direct_input_button(*n, HAT_BUTTONS).map(|b| format!("{b:?}")).filter(|b| !b.starts_with("DPad")) {
                    pads.push((b, *down));
                }
            }
        }
        let edit = !inp.driving && inp.focused && !inp.capture && self.c.enabled;
        for (b, down) in pads {
            if down {
                if edit && !self.held_pad.contains(&b) {
                    sh.emit(EV_PAD, &b, true);
                    self.held_pad.push(b);
                }
            } else if let Some(i) = self.held_pad.iter().position(|h| *h == b) {
                self.held_pad.remove(i);
                sh.emit(EV_PAD, &b, false);
            }
        }
        // (also when the pad is unplugged with a button down: nothing says it was let go)
        if !edit || !connected.iter().any(|c| c.gamepad || edit_joystick(c)) {
            for b in self.held_pad.drain(..) {
                sh.emit(EV_PAD, &b, false);
            }
        }
        // a device that came with no set-up: guessed from how its axes rest, or not yet
        let notice = self.c.notice.take();
        if let Some(cfg) = self.c.auto_saved.take() {
            self.save();
            if let (Some(d), Some(_)) = (cfg.last(), &notice) {
                sh.emit(EV_SET_UP, &d.name, true);
            }
        } else if let Some(name) = notice.as_deref().and_then(|n| n.split_once(" is not set up")).map(|n| n.0) {
            sh.emit(EV_UNKNOWN, name, true);
        }
    }

    fn sticks(&mut self, connected: &[Connected]) -> Option<PadSticks> {
        if !self.c.enabled {
            return None;
        }
        if let Some(p) = self.c.pad_sticks() {
            return Some(p);
        }
        let c = connected.iter().find(|c| edit_joystick(c) && !self.c.disabled.iter().any(|d| names_match(d, &c.name)))?;
        let at = |k: usize| c.axes.iter().find(|(s, _)| *s == k).map_or(0.0, |(_, v)| *v);
        if !self.centred.contains(&c.name) {
            if at(0).abs() > 0.15 || at(1).abs() > 0.15 {
                return None;
            }
            self.centred.push(c.name.clone());
        }
        let dz = |v: f32| ctl::stick_deadzone_with(v, self.c.pad_deadzone.max(0.08));
        // (the twist of the stick turns the view; one without it has no axis there, or one that rests at an end)
        let twist = Some(at(5)).filter(|v| v.abs() < 0.98).map_or(0.0, dz);
        Some(PadSticks { left: [dz(at(0)), dz(-at(1))], right: [twist, 0.0], triggers: [0.0; 2] })
    }

    fn command(&mut self, sh: &Shared, cmd: Cmd, inp: &Input) {
        match cmd {
            Cmd::Set { device, what, .. } if what == "off" || what == "on" => {
                self.c.disabled.retain(|d| *d != device);
                if what == "off" {
                    self.c.disabled.push(device);
                }
            }
            Cmd::Set { device, what, index, value } => {
                let mut cfg = self.c.configuration();
                if set_cfg(&mut cfg, &device, &what, index, &value) {
                    self.c.install_cfg(cfg);
                    self.save();
                }
            }
            Cmd::Test(name) => {
                let axis = self.c.configuration().iter().find(|d| names_match(&d.name, &name))
                    .and_then(|d| d.axes.iter().position(|a| a.is_some_and(|(f, _)| f == Func::Steering))).unwrap_or(0);
                if inp.driving || !inp.focused || self.test.is_some() {
                    sh.emit(EV_TEST, &name, false);
                } else {
                    self.c.feedback(FfInput::default());
                    self.test = Some(Test { name, axis, run: Calibration::new(omsi_input::ffb_calibration::PULSE_FORCE), since: Instant::now() });
                }
            }
            Cmd::Sim(line) => simulate(&mut self.c.devices, &line),
        }
    }

    /// Two short, weak pushes, one to each side: which way the wheel went says how its motor is wired.
    fn test_step(&mut self, sh: &Shared, inp: &Input, connected: &[Connected], now: Instant) {
        let Some(t) = self.test.as_mut() else { return };
        let at = connected.iter().find(|c| c.name == t.name).and_then(|c| c.axes.iter().find(|(k, _)| *k == t.axis)).map(|(_, v)| *v);
        if inp.driving || !inp.focused {
            t.run.fail("interrupted");
        }
        if let Some(force) = t.run.update(now.saturating_duration_since(t.since).as_secs_f32(), at) {
            if !self.c.devices.calibration_pulse(&t.name, t.axis, force) {
                t.run.fail("no force feedback effect on this device");
            }
        }
        let Some(result) = t.run.result else { return };
        let name = std::mem::take(&mut t.name);
        self.test = None;
        // (the pulses left the effect 250 ms long: the wheel is opened again with its endless one)
        self.c.set_background(true);
        self.c.set_background(false);
        match result {
            Ok(invert) => {
                let mut cfg = self.c.configuration();
                if set_cfg(&mut cfg, &name, "invert", 0, if invert { "1" } else { "0" }) {
                    self.c.install_cfg(cfg);
                    self.save();
                }
                say(0, &format!("controllers: {name}: force direction measured, inverted: {invert}"));
            }
            Err(e) => say(1, &format!("controllers: {name}: force direction test: {e}")),
        }
        sh.emit(EV_TEST, &name, result.is_ok());
    }
}

/// One change of the settings page. False: nothing to do.
fn set_cfg(cfg: &mut Vec<DeviceCfg>, device: &str, what: &str, i: usize, value: &str) -> bool {
    let at = cfg.iter().position(|d| d.name == device).or_else(|| cfg.iter().position(|d| names_match(&d.name, device)));
    if what == "forget" {
        return at.map(|k| cfg.remove(k)).is_some();
    }
    let k = at.unwrap_or_else(|| {
        cfg.push(DeviceCfg { name: device.to_string(), second: "0".into(), ..Default::default() });
        cfg.len() - 1
    });
    let d = &mut cfg[k];
    let nums: Vec<f32> = value.split_whitespace().filter_map(|v| v.parse().ok()).collect();
    let num = |k: usize| nums.get(k).copied().unwrap_or(0.0);
    match what {
        // function, inverted, flags of the curve
        "axis" if i < 8 && nums.len() == 3 => {
            d.axes[i] = Func::from_code(num(0) as i32).map(|f| (f, num(1) != 0.0));
            d.axis_flags[i] = num(2) as i32 & !1;
        }
        "button" if i < HAT_BUTTONS + 16 && !value.contains(['\r', '\n']) => {
            if d.buttons.len() <= i {
                d.buttons.resize(i + 1, (String::new(), "0".into()));
            }
            d.buttons[i].0 = value.trim().to_string();
            if value.trim().is_empty() {
                d.latching.retain(|b| *b != i);
                d.more.retain(|(b, _)| *b != i);
            }
        }
        "repeat" if i < d.buttons.len() => d.buttons[i].1 = if num(0) != 0.0 { "1" } else { "0" }.into(),
        "latch" => {
            d.latching.retain(|b| *b != i);
            if num(0) != 0.0 {
                d.latching.push(i);
            }
        }
        "ff" if nums.len() == 2 => d.ff_scale = Some((num(0).clamp(0.0, 2.0), num(1).clamp(0.0, 2.0))),
        "tune" if nums.len() == 5 => d.ff_tune = Some(FfTune::from_values(&nums)),
        "invert" => d.ff_invert = Some(num(0) != 0.0),
        _ => return false,
    }
    true
}

/// The devices for the settings page, one line each thing, tabs between (names are cleaned of them):
/// `D name gamepad ff buttons set_up off`, `A slot value function inverted flags`, `B button repeat latching action`,
/// `F steering vibration centring damping parking min_force smoothing inverted`. A device set up but not there: `D` with -1 buttons.
fn list_text(connected: &[Connected], cfg: &[DeviceCfg], off: &[String]) -> String {
    let mut t = String::new();
    let clean = |s: &str| s.replace(['\t', '\n', '\r'], " ");
    let block = |name: &str, live: Option<&Connected>, d: Option<&DeviceCfg>| {
        let mut t = format!(
            "D\t{}\t{}\t{}\t{}\t{}\t{}\n",
            clean(name),
            live.is_some_and(|c| c.gamepad) as i32,
            live.is_some_and(|c| c.ff) as i32,
            live.map_or(-1, |c| c.buttons as i32),
            d.is_some() as i32,
            off.iter().any(|o| names_match(o, name)) as i32
        );
        for k in 0..8 {
            let v = live.and_then(|c| c.axes.iter().find(|(s, _)| *s == k)).map(|(_, v)| *v);
            let f = d.and_then(|d| d.axes[k]);
            if v.is_some() || f.is_some() {
                let flags = d.map_or(0, |d| d.axis_flags[k]);
                t += &format!("A\t{k}\t{:.3}\t{}\t{}\t{flags}\n", v.unwrap_or(0.0), Func::code(f.map(|f| f.0)), f.is_some_and(|f| f.1) as i32);
            }
        }
        if let Some(d) = d {
            for (b, (action, _)) in d.buttons.iter().enumerate().filter(|(_, b)| !b.0.is_empty()) {
                t += &format!("B\t{b}\t{}\t{}\t{}\n", d.continuous(b) as i32, d.latching.contains(&b) as i32, clean(action));
            }
        }
        let (s, v) = d.and_then(|d| d.ff_scale).unwrap_or((1.0, 1.0));
        t += &format!("F\t{s:.3}\t{v:.3}");
        for x in d.and_then(|d| d.ff_tune).unwrap_or_default().values() {
            t += &format!("\t{x:.3}");
        }
        t += &format!("\t{}\n", d.and_then(|d| d.ff_invert).unwrap_or(false) as i32);
        t
    };
    let of = |name: &str| cfg.iter().position(|d| d.name == name).or_else(|| cfg.iter().position(|d| names_match(&d.name, name)));
    let mut shown = Vec::new();
    for c in connected {
        let k = of(&c.name);
        shown.extend(k);
        t += &block(&c.name, Some(c), k.map(|k| &cfg[k]));
    }
    for (_, d) in cfg.iter().enumerate().filter(|(k, _)| !shown.contains(k)) {
        t += &block(&d.name, None, Some(d));
    }
    t
}

pub const SIM_WHEEL: &str = "Feditor sim wheel";
pub const SIM_PAD: &str = "Feditor sim DualSense";
pub const SIM_STICK: &str = "Feditor sim joystick";

/// Devices of the tests: `wheel`, `pad`, `stick` plugs one in, `unplug <kind>`, `axis <kind> <slot> <value>`,
/// `button <kind> <n> <0|1>`.
fn simulate(devices: &mut Devices, line: &str) {
    let w: Vec<&str> = line.split_whitespace().collect();
    let name = |k: &str| match k {
        "wheel" => SIM_WHEEL,
        "pad" => SIM_PAD,
        _ => SIM_STICK,
    };
    let num = |k: usize| w.get(k).and_then(|v| v.parse::<f32>().ok()).unwrap_or(0.0);
    match w.first().copied().unwrap_or("") {
        kind @ ("wheel" | "pad" | "stick") => {
            devices.sim.retain(|s| s.name != name(kind));
            devices.sim.push(match kind {
                // pedals at rest at one end, as a real set has them
                "wheel" => SimDevice { name: SIM_WHEEL.into(), axes: vec![(0, 0.0), (1, 1.0), (5, 1.0), (6, 1.0)], ff: true, buttons: 24, ..Default::default() },
                "pad" => SimDevice {
                    name: SIM_PAD.into(),
                    hardware_id: Some((0x054c, 0x0ce6)),
                    axes: vec![(0, 0.0), (1, 0.0), (2, 0.0), (3, -1.0), (4, -1.0), (5, 0.0)],
                    gamepad: true,
                    buttons: 14,
                    ..Default::default()
                },
                _ => SimDevice { name: SIM_STICK.into(), axes: vec![(0, 0.0), (1, 0.0), (5, 0.0), (6, 1.0)], buttons: 12, ..Default::default() },
            });
        }
        "unplug" => devices.sim.retain(|s| s.name != name(w.get(1).copied().unwrap_or(""))),
        "axis" => {
            if let Some(s) = devices.sim.iter_mut().find(|s| s.name == name(w.get(1).copied().unwrap_or(""))) {
                let k = num(2) as usize;
                match s.axes.iter_mut().find(|(a, _)| *a == k) {
                    Some(a) => a.1 = num(3).clamp(-1.0, 1.0),
                    None => s.axes.push((k, num(3).clamp(-1.0, 1.0))),
                }
            }
        }
        "button" => {
            if let Some(s) = devices.sim.iter_mut().find(|s| s.name == name(w.get(1).copied().unwrap_or(""))) {
                s.events.push((num(2) as usize, num(3) != 0.0));
            }
        }
        _ => {}
    }
}

struct Running {
    sh: Arc<Shared>,
    thread: std::thread::JoinHandle<()>,
}
static RUN: Mutex<Option<Running>> = Mutex::new(None);

fn shared() -> Option<Arc<Shared>> {
    lock(&RUN).as_ref().map(|r| r.sh.clone())
}
fn wake() {
    if let Some(r) = lock(&RUN).as_ref() {
        r.thread.thread().unpark();
    }
}

/// Start reading the devices. `own_cfg`: Feditor's own set-up file (OMSI's is read while there is none);
/// `window`: the editor's window (DirectInput gives the forces to the window in front). From any thread.
/// FEDITOR_SIM_CONTROLS set: no hardware, only the devices of `oo_ctl_sim`, and nothing is saved.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_start(omsi_root: *const c_char, own_cfg: *const c_char, window: *mut std::ffi::c_void, log_fn: Option<OoLogFn>) -> i32 {
    crate::install_log(log_fn);
    let (Some(root), Some(own)) = (unsafe { cstr(omsi_root) }, unsafe { cstr(own_cfg) }) else { return 0 };
    let (root, own, window) = (PathBuf::from(root), PathBuf::from(own), window as isize);
    guard(0, || {
        let mut run = lock(&RUN);
        if run.as_ref().is_some_and(|r| !r.thread.is_finished()) {
            return 1;
        }
        let sh = Arc::new(Shared::new());
        let s = sh.clone();
        let thread = std::thread::Builder::new().name("controllers".into()).spawn(move || {
            let sim = std::env::var_os("FEDITOR_SIM_CONTROLS").is_some();
            let done = catch_unwind(AssertUnwindSafe(|| {
                let mut w = open(&root, own, window, sim);
                while !s.stop.load(Ordering::Acquire) {
                    omsi_input::background::pump();
                    let rest = w.step(&s, Instant::now());
                    std::thread::park_timeout(rest);
                }
                // (dropping the devices stops their effects)
            }));
            *lock(&s.out) = Out::default();
            if done.is_err() {
                say(2, "controllers: the thread that reads them stopped; the forces are off");
            }
        });
        match thread {
            Ok(thread) => {
                *run = Some(Running { sh, thread });
                1
            }
            Err(e) => {
                say(1, &format!("controllers: no thread ({e})"));
                0
            }
        }
    })
}

fn open(root: &Path, own: PathBuf, window: isize, sim: bool) -> Worker {
    if sim {
        return Worker::new(Controllers::with_devices(Devices::none(), Vec::new()), PathBuf::new());
    }
    let mut c = Controllers::new(root, (window != 0).then_some(window));
    if let Ok(t) = std::fs::read(&own) {
        c.install_cfg(ctl::parse_cfg(&omsi_cfg::codepage::decode(&t)));
    }
    Worker::new(c, own)
}

/// Stop and let the wheel go; returns once the devices are closed.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_stop() {
    let run = lock(&RUN).take();
    if let Some(r) = run {
        r.sh.stop.store(true, Ordering::Release);
        r.thread.thread().unpark();
        let _ = r.thread.join();
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_settings(s: *const OoCtlSettings) {
    if let (Some(sh), false) = (shared(), s.is_null()) {
        *lock(&sh.settings) = Some(unsafe { *s });
        wake();
    }
}

// ---------------------------------------------------------------- the bus's side, on the editor's main thread

#[derive(Default)]
struct Drive {
    /// The controls are a controller's now.
    on: bool,
    /// Something on it was moved since the player got in: until then the keys have the bus.
    touched: bool,
    last: f32,
    still: f32,
    /// The wheel is where the device has it (after the keys had it, it goes there first).
    direct: bool,
    kmh: f32,
    target: f32,
    settled: Vec<f32>,
    doors: HashMap<String, Vec<String>>,
    blinker: u8,
    gate: Option<(i32, Instant)>,
}
static DRIVE: Mutex<Option<Drive>> = Mutex::new(None);

/// Seconds of a pad's stick from the middle to the full lock, and how it is smoothed (openOMSI's settings).
const PAD_STEER_S: f32 = 1.0;
const PAD_SMOOTH_S: f32 = 0.08;

/// The controls of `a` to the bus. The keys keep working beside it: the pedals add up to the further one, and the
/// steering keys have the wheel while the device's is left alone.
fn drive(b: &mut OoBus, st: &mut Drive, a: &Analog, dt: f32) {
    let moved = |v: Option<f32>| v.is_some_and(|v| v.abs() > 0.05);
    if !st.touched {
        if !(moved(a.steering) || moved(a.throttle) || moved(a.brake) || moved(a.clutch)) {
            return;
        }
        st.touched = true;
        st.direct = false;
        st.last = a.steering.unwrap_or(0.0);
    }
    if a.steering.is_none() && a.throttle.is_none() && a.brake.is_none() && a.clutch.is_none() {
        release(b, st); // (unplugged on the road: the keys have it)
        return;
    }
    let now = b.v.physics.controls.steering;
    let kmh = b.v.physics.velocity_kmh();
    st.kmh = ctl::smooth_toward(st.kmh, kmh.abs(), dt, 0.4);
    let keys = b.axes.left_key || b.axes.right_key || b.axes.steering.abs() > 0.001;
    let steer = a.steering.and_then(|x| {
        if (x - st.last).abs() > 0.01 {
            st.last = x;
            st.still = 0.0;
        } else {
            st.still += dt;
        }
        if keys && st.still > 0.5 {
            st.direct = false;
            st.target = now;
            return None;
        }
        if a.stick {
            st.target = ctl::smooth_toward(st.target, ctl::gamepad_steering(x, st.kmh), dt, PAD_SMOOTH_S);
            let step = dt / PAD_STEER_S * ctl::gamepad_reach(st.kmh);
            return Some(now + (st.target - now).clamp(-step, step));
        }
        if st.direct || (x - now).abs() < 0.03 {
            st.direct = true;
            return Some(x);
        }
        Some(now + (x - now).clamp(-2.0 * dt, 2.0 * dt))
    });
    let (thr, brk) = (a.throttle.unwrap_or(0.0), a.brake.unwrap_or(0.0));
    if thr > 0.1 && !b.axes.brake_key {
        b.axes.brake = 0.0; // (OMSI's brake key stays down until the throttle)
    }
    b.analog = Some((thr, brk, steer.unwrap_or(b.axes.steering)));
    b.pad_clutch = a.clutch;
    if let Some(w) = b.car.as_mut().and_then(|c| c.works.as_mut()) {
        w.pedals = !a.stick && a.steering.is_some();
    }
    st.on = true;
}

fn release(b: &mut OoBus, st: &mut Drive) {
    if st.on {
        b.analog = None;
    }
    b.pad_clutch = None;
    st.on = false;
    st.direct = false;
}

/// What the wheel is to feel of the bus.
fn feel(b: &OoBus, st: &mut Drive, dt: f32) -> FfInput {
    let v = &b.v;
    let kmh = v.physics.velocity_kmh();
    FfInput {
        on: true,
        kmh,
        lateral_accel: v.rigid.as_ref().map_or(0.0, |r| r.accel_body.x),
        wheel_bump: ctl::wheel_jolt(&mut st.settled, v.rigid.as_ref(), kmh, dt),
        wheel_bump_age: 0.0,
        vib_amp: v.var("FF_Vib_Amp").unwrap_or(0.0),
        vib_period: v.var("FF_Vib_Period").unwrap_or(0.0),
        street_cond: v.host.street_cond,
        surface: v.rigid.as_ref().and_then(|r| r.wheels.first()).map(|w| w.surface),
        engine_rpm: b.car.as_ref().map_or_else(|| omsi_sim::startup::engine_rpm(v).unwrap_or(0.0), |c| c.rpm),
        engine_load: v.physics.controls.throttle.clamp(0.0, 1.0),
        micro: 0.0,
        rack: v.rigid.as_ref().zip(b.car.as_ref().and_then(|c| c.works.as_ref())).and_then(|(rb, w)| w.rim(rb)),
        dt,
    }
}

/// Every frame, before `oo_tick`: the sign of life the forces need, the controls to `bus` (null: none) while it is
/// driven and `analog` is set (no autopilot, no mouse driving), and what the devices say. Returns 0 while nothing reads them.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_frame(bus: *mut OoBus, frame: *const OoCtlFrame, out: *mut OoCtlOut) -> i32 {
    if frame.is_null() || out.is_null() {
        return 0;
    }
    let f = unsafe { *frame };
    unsafe { *out = OoCtlOut::default() };
    let Some(sh) = shared() else { return 0 };
    let now = *lock(&sh.out);
    let mut g = lock(&DRIVE);
    let st = g.get_or_insert_with(Drive::default);
    let driving = f.driving != 0 && !bus.is_null();
    let mut ff = FfInput::default();
    with_bus(bus, (), |b| {
        if driving && f.paused == 0 {
            ff = feel(b, st, f.dt);
        } else {
            st.settled.clear();
        }
        if driving && f.analog != 0 && f.capture == 0 {
            if f.paused == 0 {
                drive(b, st, &now.analog, f.dt);
            }
        } else if driving {
            // (the autopilot or the mouse writes the controls itself)
            st.on = false;
            st.direct = false;
            b.pad_clutch = None;
        } else {
            release(b, st);
            st.touched = false;
        }
    });
    let used = st.on;
    drop(g);
    let next = Input { at: Instant::now(), focused: f.focused != 0, driving, forces: driving && f.paused == 0, capture: f.capture != 0, ff };
    let turned = {
        let mut i = lock(&sh.input);
        let t = (i.focused, i.driving, i.capture) != (next.focused, next.driving, next.capture);
        *i = next;
        t
    };
    if turned {
        wake();
    }
    let a = now.analog;
    let p = now.sticks.unwrap_or_default();
    unsafe {
        *out = OoCtlOut {
            devices: now.devices as i32,
            pad: now.sticks.is_some() as i32,
            used: used as i32,
            look: a.look,
            left: p.left,
            right: p.right,
            triggers: p.triggers,
            steering: a.steering.unwrap_or(0.0),
            throttle: a.throttle.unwrap_or(0.0),
            brake: a.brake.unwrap_or(0.0),
            clutch: a.clutch.unwrap_or(0.0),
            force: now.force,
        }
    };
    1
}

/// The next thing pressed or let go; its kind (EV_*), 0 when there is none.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_event(buf: *mut c_char, cap: usize, pressed: *mut i32) -> i32 {
    let Some((kind, name, down)) = shared().and_then(|sh| lock(&sh.events).pop_front()) else { return 0 };
    write_cstr(&name, buf, cap);
    if !pressed.is_null() {
        unsafe { *pressed = down as i32 };
    }
    kind
}

/// The devices as text (`list_text`); returns the length it needs. Asking keeps it fresh.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_devices(buf: *mut c_char, cap: usize) -> usize {
    let Some(sh) = shared() else { return write_cstr("", buf, cap) };
    let mut l = lock(&sh.list);
    l.1 = Some(Instant::now());
    write_cstr(&l.0, buf, cap);
    l.0.len()
}

/// Change a device's set-up (`set_cfg`): axis, button, repeat, latch, ff, tune, invert, forget; `off` / `on` leaves it unread.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_set(device: *const c_char, what: *const c_char, index: i32, value: *const c_char) {
    let (Some(device), Some(what)) = (unsafe { cstr(device) }, unsafe { cstr(what) }) else { return };
    let value = unsafe { cstr(value) }.unwrap_or("");
    if let (Some(sh), true) = (shared(), index >= 0) {
        lock(&sh.cmds).push(Cmd::Set { device: device.into(), what: what.into(), index: index as usize, value: value.into() });
        wake();
    }
}

/// Two short weak pushes on the wheel to learn its motor's direction; the answer comes as an event.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_test(device: *const c_char) {
    if let (Some(sh), Some(d)) = (shared(), unsafe { cstr(device) }) {
        lock(&sh.cmds).push(Cmd::Test(d.into()));
        wake();
    }
}

/// A command for the simulated devices (`simulate`); only with FEDITOR_SIM_CONTROLS.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_sim(line: *const c_char) {
    if std::env::var_os("FEDITOR_SIM_CONTROLS").is_none() {
        return;
    }
    if let (Some(sh), Some(l)) = (shared(), unsafe { cstr(line) }) {
        lock(&sh.cmds).push(Cmd::Sim(l.into()));
        wake();
    }
}

/// An action of a controller's button on the bus: what openOMSI's player does beyond the scripts' own triggers -
/// indicators that toggle, doors by number or all at once, the gear lever - and the rest as a key (`oo_key`).
#[unsafe(no_mangle)]
pub extern "C" fn oo_ctl_action(bus: *mut OoBus, action: *const c_char, pressed: i32, repeat: i32) {
    let Some(name) = (unsafe { cstr(action) }) else { return };
    let low = name.to_ascii_lowercase();
    let down = pressed != 0;
    let mut g = lock(&DRIVE);
    let st = g.get_or_insert_with(Drive::default);
    let done = with_bus(bus, true, |b| {
        // (a car with a box of its own: its gates and paddles, neutral when a lever leaves the gate)
        if let Some(w) = b.car.as_mut().and_then(|c| c.works.as_mut()) {
            if w.is_lever(&low) {
                return repeat != 0 || w.lever_key(&low, down, true);
            }
        }
        if repeat != 0 {
            match low.as_str() {
                "gear_up" | "gear_down" => shift(b, st, low == "gear_up"),
                _ if b.v.ty.program.trigger(name).is_some() => {
                    b.v.trigger(name);
                }
                _ => {}
            }
            return true;
        }
        match low.as_str() {
            "blinker_left_toggle" | "blinker_right_toggle" => {
                if down {
                    let act = indicator(b, st, if low == "blinker_left_toggle" { 1 } else { 2 });
                    press(b, act);
                }
                true
            }
            "gear_up" | "gear_down" => {
                if down {
                    shift(b, st, low == "gear_up");
                }
                true
            }
            "doors_release" => {
                door(b, st, &low, down, |b| b.v.door_release_trigger().map(str::to_string).into_iter().collect());
                true
            }
            _ => match omsi_input::actions::door_action(&low) {
                Some(n) => {
                    door(b, st, &low, down, |b| doors_to_fire(b, n));
                    true
                }
                // a gate of a gear lever: held while the lever is in it, neutral after; no clutch pedal, the clutch comes with it
                None => {
                    if down && b.pad_clutch.is_none() && omsi_input::hpattern::is_gate(&low) && b.v.ty.program.manual_gearbox() {
                        b.v.set_var("Clutch", 1.0);
                        b.axes.clutch = 1.0;
                    }
                    omsi_input::hpattern::action(&mut b.v, name, down, true).is_some()
                }
            },
        }
    });
    drop(g);
    if !done {
        crate::oo_key(bus, action, pressed);
    }
}

fn press(b: &mut OoBus, action: &str) {
    if let Ok(c) = std::ffi::CString::new(action) {
        crate::oo_key(b, c.as_ptr(), 1);
        crate::oo_key(b, c.as_ptr(), 0);
    }
}

/// The key an indicator toggle stands for, from where the lever is (the scripts put it back after a turn).
fn indicator(b: &OoBus, st: &mut Drive, want: u8) -> &'static str {
    if let Some(v) = b.v.var("lights_sw_blinker") {
        st.blinker = v.round().clamp(0.0, 2.0) as u8;
    }
    if st.blinker == want {
        st.blinker = 0;
        "blinker_off"
    } else {
        st.blinker = want;
        if want == 1 { "blinker_left_set" } else { "blinker_right_set" }
    }
}

/// A sequential shift, or the next gate of a lever with one trigger a gate, clutch down (openOMSI `shift_gear`).
fn shift(b: &mut OoBus, st: &mut Drive, up: bool) {
    let p = b.v.ty.program.clone();
    if p.trigger("kw_s_1").is_some() {
        let read = ["antrieb_getr_aktugang", "antrieb_getr_gang"].into_iter().find_map(|n| b.v.var(n)).map(|v| v.round() as i32);
        // (just shifted: the scripts have not got there yet)
        let cur = st.gate.filter(|g| g.1.elapsed() < Duration::from_secs(1)).map(|g| g.0).or(read).or(st.gate.map(|g| g.0)).unwrap_or(0);
        let to = if up { cur + 1 } else { cur - 1 };
        let gate = match to {
            -1 => "kw_s_R".to_string(),
            0 => "kw_s_N".to_string(),
            n => format!("kw_s_{n}"),
        };
        if to >= -1 && p.trigger(&gate).is_some() {
            b.v.set_var("Clutch", 1.0);
            b.axes.clutch = 1.0; // (it comes up by itself, as after the key)
            b.v.trigger(&gate);
            b.v.trigger(&format!("{gate}_off"));
            st.gate = Some((to, Instant::now()));
        }
        return;
    }
    let names: [&str; 8] = if up {
        ["kw_s_plus", "upshift", "gear_up", "gearup", "shift_up", "gang_hoch", "schalten_hoch", "manual_up"]
    } else {
        ["kw_s_minus", "downshift", "gear_down", "geardown", "shift_down", "gang_runter", "schalten_runter", "manual_down"]
    };
    match names.iter().find(|n| p.trigger(n).is_some()) {
        Some(n) => {
            b.v.trigger(n);
            b.v.trigger(&format!("{n}_off"));
        }
        None => say(0, "controllers: this bus has no manual gearbox to shift"),
    }
}

/// A door button: its triggers on the press, their `_off` when let go (held push buttons).
fn door(b: &mut OoBus, st: &mut Drive, key: &str, down: bool, which: impl FnOnce(&mut OoBus) -> Vec<String>) {
    if down {
        let fire = which(b);
        for t in &fire {
            b.v.trigger(t);
        }
        st.doors.insert(key.to_string(), fire);
    } else {
        for t in st.doors.remove(key).unwrap_or_default() {
            let off = format!("{t}_off");
            if b.v.ty.program.trigger(&off).is_some() {
                b.v.trigger(&off);
            }
        }
    }
}

// Which triggers open or close a door is openOMSI's (`omsi_sim::door_keys`); which of them to fire now follows its
// player (omsi-app player/doors.rs, an application and no library).

/// Door `n` front to back, 0 all of them: any open one closes and the others stay, else all open.
fn doors_to_fire(b: &mut OoBus, n: usize) -> Vec<String> {
    let groups = omsi_sim::door_keys::door_keys(&b.v.ty);
    if n > 0 {
        return groups.get(n - 1).map(|g| group_to_fire(b, g)).unwrap_or_default();
    }
    let doors: Vec<&Vec<String>> = groups.iter().filter(|g| !(g.len() == 1 && g[0] == "bus_dooraft")).collect();
    let open: Vec<bool> = doors.iter().map(|g| g.iter().any(|t| leaf_open(b, t) == Some(true))).collect();
    let any = open.iter().any(|o| *o);
    doors.iter().zip(&open).filter(|(_, o)| !any || **o).flat_map(|(g, _)| group_to_fire(b, g)).collect()
}

fn is_target(name: &str) -> bool {
    let n = name.to_ascii_lowercase();
    n.contains("target") || n.contains("soll")
}

/// Whether the leaf a trigger (or an `open|close` pair) works is open: what the trigger does to the doors' targets
/// when it is tried, else the target its script names.
fn leaf_open(b: &mut OoBus, trigger: &str) -> Option<bool> {
    if let Some((open, _)) = trigger.split_once('|') {
        let leaves = omsi_sim::door_keys::trigger_leaves(&b.v.ty.program, open);
        return Some(leaves.iter().any(|l| b.v.var(l).is_some_and(|x| x > 0.5)));
    }
    let program = b.v.ty.program.clone();
    let targets: Vec<usize> = program.var_names.iter().enumerate().filter(|(_, n)| is_target(n)).map(|(k, _)| k).collect();
    let up = |vars: &[f32], k: usize| vars.get(k).copied().unwrap_or(0.0) > 0.5;
    if !targets.is_empty() {
        let tried = b.v.trial_triggers(&[trigger]);
        if let Some(&k) = targets.iter().find(|&&k| up(&tried, k) != up(&b.v.state.vars, k)) {
            return Some(up(&b.v.state.vars, k));
        }
    }
    omsi_sim::door_keys::door_trigger_target(&program, trigger).map(|k| up(&b.v.state.vars, k as usize))
}

fn group_to_fire(b: &mut OoBus, group: &[String]) -> Vec<String> {
    let states: Vec<Option<bool>> = group.iter().map(|t| leaf_open(b, t)).collect();
    let names: Vec<String> = group.iter().zip(&states).map(|(t, s)| match t.split_once('|') {
        Some((open, close)) => (if *s == Some(true) { close } else { open }).to_string(),
        None => t.clone(),
    }).collect();
    if names.len() < 2 || states.iter().any(Option::is_none) {
        return names;
    }
    let any = states.contains(&Some(true));
    let fire: Vec<String> = names.into_iter().zip(&states).filter(|(_, s)| !any || **s == Some(true)).map(|(n, _)| n).collect();
    if fire.len() < 2 {
        return fire;
    }
    // (two triggers that undo each other are an open and a close key, not two leaves: only the one that moves them)
    let targets: Vec<usize> = group.iter()
        .filter_map(|t| omsi_sim::door_keys::door_trigger_target(&b.v.ty.program, t.split('|').next().unwrap_or(t))).map(|k| k as usize).collect();
    let at = |vars: &[f32]| -> Vec<bool> { targets.iter().map(|&k| vars.get(k).is_some_and(|x| *x > 0.5)).collect() };
    let base = at(&b.v.state.vars);
    let all: Vec<&str> = fire.iter().map(String::as_str).collect();
    if targets.is_empty() || at(&b.v.trial_triggers(&all)) != base {
        return fire;
    }
    match all.iter().find(|n| at(&b.v.trial_triggers(&[**n])) != base) {
        Some(one) => vec![one.to_string()],
        None => fire,
    }
}

#[cfg(test)]
#[path = "controllers_tests.rs"]
mod tests;
