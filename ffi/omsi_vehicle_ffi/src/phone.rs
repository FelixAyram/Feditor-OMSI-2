//! What a screen of buttons asks of the player's bus (the Android app): which keys its scripts answer, and the
//! destinations of its depot file.

use crate::{OoBus, cstr, with_bus, write_cstr};
use std::os::raw::c_char;

/// 1 when the bus does something with this action (`oo_ctl_action`): a door it has, a trigger of its scripts, one of the
/// names an action stands for.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_has_key(bus: *mut OoBus, action: *const c_char) -> i32 {
    let Some(name) = (unsafe { cstr(action) }) else { return 0 };
    with_bus(bus, 0, |b| {
        let low = name.to_ascii_lowercase();
        if let Some(n) = omsi_input::actions::door_action(&low) {
            return (omsi_sim::door_keys::door_keys(&b.v.ty).len() >= n.max(1)) as i32;
        }
        match low.as_str() {
            "doors_release" => b.v.door_release_trigger().is_some() as i32,
            "blinker_left_toggle" => has(b, "blinker_left_set"),
            "blinker_right_toggle" => has(b, "blinker_right_set"),
            "gear_up" | "gear_down" => b.v.ty.program.manual_gearbox() as i32,
            _ => has(b, name),
        }
    })
}
fn has(b: &OoBus, name: &str) -> i32 {
    let p = &b.v.ty.program;
    (p.trigger(name).is_some() || crate::key_aliases(name).iter().any(|a| p.trigger(a).is_some())) as i32
}

/// Every key its scripts answer, a line each, without those of letting go (`_off`). Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_keys(bus: *mut OoBus, buf: *mut c_char, cap: usize) -> usize {
    with_bus(bus, 0, |b| {
        let mut names = b.v.ty.program.trigger_names();
        names.retain(|n| !n.to_ascii_lowercase().ends_with("_off") && !n.to_ascii_lowercase().starts_with("ai_"));
        write_cstr(&names.join("\n"), buf, cap)
    })
}

/// The destinations of its depot file (`oo_bus_set_depot`), a line each. Returns the bytes written.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_termini(bus: *mut OoBus, buf: *mut c_char, cap: usize) -> usize {
    with_bus(bus, 0, |b| {
        let names: Vec<String> = b.v.host.hof.iter().flat_map(|h| h.termini.iter().map(|t| t.display_name().replace('\n', " "))).collect();
        write_cstr(&names.join("\n"), buf, cap)
    })
}

/// Destination i of that list on its signs, with this line. 1: done.
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_set_terminus(bus: *mut OoBus, i: i32, line: *const c_char) -> i32 {
    let line = unsafe { cstr(line) }.unwrap_or("").to_string();
    with_bus(bus, 0, |b| {
        let Some(hof) = b.v.host.hof.clone() else { return 0 };
        if i < 0 || i as usize >= hof.termini.len() {
            return 0;
        }
        if let (false, Some(k)) = (line.is_empty(), b.v.ty.program.str_var("Linie")) {
            b.v.state.str_vars[k as usize] = line.clone();
        }
        omsi_sim::timetable_run::set_ai_destination_at(&mut b.v, &hof, &line, i as usize, &[]);
        1
    })
}

/// The date its scripts read (ticket printers, destination signs by the day).
#[unsafe(no_mangle)]
pub extern "C" fn oo_bus_set_date(bus: *mut OoBus, year: i32, month: i32, day: i32) -> i32 {
    with_bus(bus, 0, |b| {
        b.v.host.clock.set_date(year, month, day);
        1
    })
}
