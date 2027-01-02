//! The controllers without any hardware: simulated devices through the same way as real ones.

use super::*;

struct Bench {
    w: Worker,
    sh: Shared,
    now: Instant,
}

impl Bench {
    fn new(cfg: Vec<DeviceCfg>) -> Bench {
        let mut b = Bench { w: Worker::new(Controllers::with_devices(Devices::none(), cfg), PathBuf::new()), sh: Shared::new(), now: Instant::now() };
        b.w.last = b.now;
        b.input(|i| {
            i.focused = true;
        });
        b
    }
    fn input(&mut self, f: impl FnOnce(&mut Input)) {
        f(&mut lock(&self.sh.input));
    }
    fn sim(&mut self, line: &str) {
        simulate(&mut self.w.c.devices, line);
    }
    /// `n` rounds of 11 ms; the editor gives its sign of life unless `dead`.
    fn run(&mut self, n: usize, dead: bool) -> Out {
        for _ in 0..n {
            self.now += Duration::from_millis(11);
            if !dead {
                lock(&self.sh.input).at = self.now;
            }
            self.w.step(&self.sh, self.now);
        }
        *lock(&self.sh.out)
    }
    fn events(&mut self) -> Vec<(i32, String, bool)> {
        lock(&self.sh.events).drain(..).collect()
    }
    fn drive(&mut self, kmh: f32) {
        self.input(|i| {
            i.driving = true;
            i.forces = true;
            i.ff = FfInput { on: true, kmh, ..Default::default() };
        });
    }
}

fn wheel() -> DeviceCfg {
    let mut d = DeviceCfg { name: SIM_WHEEL.into(), second: "0".into(), ..Default::default() };
    d.axes[0] = Some((Func::Steering, false));
    d.axes[1] = Some((Func::Throttle, true));
    d.axes[5] = Some((Func::Brake, true));
    d.axes[6] = Some((Func::Clutch, true));
    d.buttons = vec![("horn".into(), "0".into()), ("retarder_up".into(), "1".into())];
    d
}

#[test]
fn a_wheel_steers_its_pedals_press_and_it_pulls_back_to_the_middle() {
    let mut b = Bench::new(vec![wheel()]);
    b.sim("wheel");
    b.drive(40.0);
    let o = b.run(20, false);
    assert_eq!((o.analog.steering, o.analog.throttle, o.analog.brake), (Some(0.0), Some(0.0), Some(0.0)));
    b.sim("axis wheel 0 0.4");
    b.sim("axis wheel 1 -1");
    let o = b.run(60, false);
    assert!((o.analog.steering.unwrap() - 0.4).abs() < 1e-3 && !o.analog.stick);
    assert_eq!(o.analog.throttle, Some(1.0));
    let right = o.force;
    assert!(right < -0.03, "turned right it pulls left: {right}");
    b.sim("axis wheel 0 -0.4");
    let left = b.run(60, false).force;
    assert!(left > 0.03, "{left}");
}

#[test]
fn the_forces_grow_with_speed() {
    let force = |kmh: f32| {
        let mut b = Bench::new(vec![wheel()]);
        b.sim("wheel");
        b.drive(kmh);
        b.sim("axis wheel 0 0.3");
        b.w.settings(&OoCtlSettings { ff_road: 0.0, ff_engine: 0.0, ..stock() });
        b.run(80, false).force.abs()
    };
    let (still, town, road) = (force(0.0), force(25.0), force(80.0));
    assert!(still < 0.01 && still < town && town < road, "{still} {town} {road}");
}

fn stock() -> OoCtlSettings {
    OoCtlSettings { enabled: 1, ff_enabled: 1, ff_gain: 1.0, ff_road: 1.0, ff_engine: 1.0, deadzone: 0.0, pad_deadzone: 0.08, steer_gain: 1.0, pedal_throttle: 1.0, pedal_brake: 1.0 }
}

#[test]
fn the_wheel_is_let_go_paused_in_the_background_switched_off_and_when_the_editor_hangs() {
    let ready = || {
        let mut b = Bench::new(vec![wheel()]);
        b.sim("wheel");
        b.sim("axis wheel 0 0.5");
        b.drive(60.0);
        assert!(b.run(40, false).force.abs() > 0.03);
        b
    };
    let mut b = ready();
    b.input(|i| i.forces = false);
    assert_eq!(b.run(1, false).force, 0.0, "paused");
    b.input(|i| i.forces = true);
    assert!(b.run(40, false).force.abs() > 0.03, "and on again");

    let mut b = ready();
    b.input(|i| i.focused = false);
    b.run(1, false);
    let o = b.run(1, false);
    assert_eq!((o.force, o.analog.steering), (0.0, None), "in the background");

    let mut b = ready();
    b.w.settings(&OoCtlSettings { ff_enabled: 0, ..stock() });
    assert_eq!(b.run(1, false).force, 0.0, "switched off");

    let mut b = ready();
    b.w.settings(&OoCtlSettings { ff_gain: 0.0, ..stock() });
    assert_eq!(b.run(1, false).force, 0.0, "strength 0");

    let mut b = ready();
    assert!(b.run(10, true).force.abs() > 0.03, "110 ms without a frame is a slow frame");
    assert_eq!(b.run(20, true).force, 0.0, "330 ms is a hang");
}

#[test]
fn a_wheel_that_turns_further_than_the_bus_meets_a_stop_at_the_full_lock() {
    let force = |gain: f32| {
        let mut b = Bench::new(vec![wheel()]);
        b.sim("wheel");
        b.sim("axis wheel 0 0.6");
        b.drive(5.0);
        b.w.settings(&OoCtlSettings { steer_gain: gain, ff_road: 0.0, ff_engine: 0.0, ..stock() });
        let o = b.run(40, false);
        (o.analog.steering.unwrap(), o.force)
    };
    let (whole, stopped) = (force(1.0), force(2.0));
    assert!((whole.0 - 0.6).abs() < 1e-3 && stopped.0 == 1.0);
    assert!(stopped.1 < whole.1 - 0.5, "{} {}", whole.1, stopped.1);
}

#[test]
fn plugged_in_while_running_set_up_by_itself_and_unplugged() {
    let mut b = Bench::new(Vec::new());
    b.drive(20.0);
    assert_eq!(b.run(3, false).devices, 0);
    b.sim("wheel");
    b.run(30, false);
    b.sim("axis wheel 0 0.5");
    let o = b.run(10, false);
    assert!(o.devices == 1 && o.analog.steering.is_some_and(|s| s > 0.3), "{:?}", o.analog);
    assert!(b.events().iter().any(|e| e.0 == EV_SET_UP && e.1 == SIM_WHEEL));
    b.sim("unplug wheel");
    let o = b.run(2, false);
    assert_eq!((o.devices, o.analog.steering, o.force), (0, None, 0.0));
}

#[test]
fn buttons_do_the_bus_only_while_driving_and_are_let_go_on_the_way_out() {
    let mut b = Bench::new(vec![wheel()]);
    b.sim("wheel");
    b.run(2, false);
    b.sim("button wheel 0 1");
    b.sim("button wheel 0 0");
    b.run(2, false);
    assert!(b.events().is_empty(), "nobody drives");
    b.drive(0.0);
    b.sim("button wheel 0 1");
    b.run(1, false);
    assert_eq!(b.events(), [(EV_ACTION, "horn".to_string(), true)]);
    b.input(|i| i.driving = false);
    b.run(1, false);
    assert_eq!(b.events(), [(EV_ACTION, "horn".to_string(), false)]);
    b.sim("button wheel 0 0");
    b.run(1, false);
    assert!(b.events().is_empty());
    // the "continuous" one goes on while it is held
    b.drive(0.0);
    b.sim("button wheel 1 1");
    b.run(40, false);
    let ev = b.events();
    assert!(ev.iter().filter(|e| e.0 == EV_REPEAT && e.1 == "retarder_up").count() >= 3, "{ev:?}");
}

#[test]
fn a_gamepad_edits_while_nobody_drives_and_drives_in_the_bus() {
    let mut b = Bench::new(Vec::new());
    b.sim("pad");
    b.run(2, false);
    b.sim("axis pad 0 1");
    b.sim("axis pad 1 -1"); // (up)
    b.sim("axis pad 4 1");
    b.sim("button pad 1 1");
    let p = b.run(1, false).sticks.unwrap();
    assert_eq!((p.left, p.triggers), ([1.0, 1.0], [0.0, 1.0]));
    assert_eq!(b.events(), [(EV_PAD, "South".to_string(), true)]);
    // into the bus with the button still down: it is let go for the editor and does nothing to the bus
    b.drive(0.0);
    let o = b.run(1, false);
    assert!(o.sticks.is_none() && o.analog.stick && o.analog.throttle == Some(1.0) && o.analog.steering == Some(1.0));
    assert_eq!(b.events(), [(EV_PAD, "South".to_string(), false)]);
    b.sim("button pad 1 0");
    b.sim("button pad 1 1");
    b.run(1, false);
    assert_eq!(b.events().last(), Some(&(EV_ACTION, "doors_all".to_string(), true)));
}

#[test]
fn a_joystick_edits_once_it_was_seen_at_rest_and_a_wheel_never_does() {
    let mut b = Bench::new(vec![wheel()]);
    b.sim("wheel");
    b.sim("axis wheel 0 0.8");
    assert!(b.run(3, false).sticks.is_none());
    b.sim("stick");
    b.sim("axis stick 0 0.9");
    assert!(b.run(1, false).sticks.is_none(), "not at rest yet");
    b.sim("axis stick 0 0");
    b.run(1, false);
    b.sim("axis stick 0 0.9");
    assert!(b.run(1, false).sticks.unwrap().left[0] > 0.8);
}

#[test]
fn assigning_takes_the_press_and_does_nothing_else_with_it() {
    let mut b = Bench::new(vec![wheel()]);
    b.sim("wheel");
    b.drive(0.0);
    b.input(|i| i.capture = true);
    b.run(1, false);
    b.sim("button wheel 0 1");
    b.run(1, false);
    assert_eq!(b.events(), [(EV_RAW, format!("{SIM_WHEEL}\t0"), true)]);
}

#[test]
fn the_page_changes_the_set_up_and_the_file_keeps_it() {
    let mut cfg = Vec::new();
    assert!(set_cfg(&mut cfg, "My wheel", "axis", 5, "2 1 8"));
    assert!(set_cfg(&mut cfg, "My wheel", "button", 3, "doors_all"));
    assert!(set_cfg(&mut cfg, "My wheel", "repeat", 3, "1"));
    assert!(set_cfg(&mut cfg, "My wheel", "latch", 3, "1"));
    assert!(set_cfg(&mut cfg, "My wheel", "ff", 0, "0.5 1.5"));
    assert!(set_cfg(&mut cfg, "My wheel", "invert", 0, "1"));
    assert!(!set_cfg(&mut cfg, "My wheel", "axis", 9, "0 0 0") && !set_cfg(&mut cfg, "My wheel", "nothing", 0, ""));
    let back = ctl::parse_cfg(&ctl::cfg_text(&cfg));
    assert_eq!(back, cfg);
    let d = &back[0];
    assert_eq!((d.axes[5], d.axis_flags[5], d.buttons[3].0.as_str(), d.continuous(3), &d.latching[..], d.ff_scale, d.ff_invert),
        (Some((Func::Brake, true)), 8, "doors_all", true, &[3usize][..], Some((0.5, 1.5)), Some(true)));
    let text = list_text(&[], &cfg, &[]);
    assert!(text.starts_with("D\tMy wheel\t0\t0\t-1\t1\t0\n") && text.contains("B\t3\t1\t1\tdoors_all\n"), "{text}");
    assert!(set_cfg(&mut cfg, "My wheel", "forget", 0, "") && cfg.is_empty());
}

#[test]
fn a_hat_held_from_before_waits_until_it_is_let_go_and_a_joysticks_never_moves_the_pointer() {
    let up = HAT_BUTTONS;
    let mut b = Bench::new(Vec::new());
    b.sim("pad");
    b.sim(&format!("button pad {up} 1"));
    b.run(300, false);
    assert!(b.events().iter().all(|e| e.0 != EV_PAD), "up since it was plugged in");
    b.sim(&format!("button pad {up} 0"));
    b.run(1, false);
    b.events();
    b.sim(&format!("button pad {up} 1"));
    b.run(1, false);
    assert_eq!(b.events(), [(EV_PAD, "DPadUp".to_string(), true)]);

    let mut b = Bench::new(Vec::new());
    b.sim("stick");
    b.run(300, false);
    b.events();
    b.sim(&format!("button stick {up} 1"));
    b.run(1, false);
    assert!(b.events().iter().all(|e| e.0 != EV_PAD));
}

#[test]
fn a_stick_that_drifts_does_not_turn_the_view() {
    let mut b = Bench::new(Vec::new());
    b.sim("pad");
    b.sim("axis pad 2 0.3");
    b.sim("axis pad 0 0.9");
    let p = b.run(300, false).sticks.unwrap();
    assert_eq!((p.left, p.right), ([0.0; 2], [0.0; 2]), "as it came");
    b.sim("axis pad 2 1");
    b.sim("axis pad 0 0");
    b.run(1, false);
    b.sim("axis pad 0 0.9");
    let p = b.run(1, false).sticks.unwrap();
    assert!(p.right[0] > 0.9 && p.left[0] > 0.8, "a hand");
    b.sim("axis pad 2 0.3");
    assert_eq!(b.run(1, false).sticks.unwrap().right[0], 0.0, "back to where it rests");
    // worn while in use: let go, it stays a little off
    b.sim("axis pad 5 0");
    b.run(1, false);
    b.sim("axis pad 5 -0.25");
    b.run(300, false);
    assert_eq!(b.run(1, false).sticks.unwrap().right[1], 0.0);
}
