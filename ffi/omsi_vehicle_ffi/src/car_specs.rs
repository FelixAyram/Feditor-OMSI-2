//! What the player's cars are made of to drive (`assets/own_cars/fisica.txt`, made by `tools/own_cars/fisica.py`, which
//! names its sources): the sheet of each of our own, and a guess from size and weight for any other car of the traffic.

use std::collections::HashMap;
use std::sync::OnceLock;

use omsi_sim::rigid::car::{CarSpec, Gearbox, Link};
use omsi_vehicle::Vehicle as VehicleDef;

use crate::traffic::own_cars::{self, Model};

const SHEETS: &str = include_str!("../../../assets/own_cars/fisica.txt");
const SERVICE: &str = include_str!("../../../assets/own_cars/fisica_servicio.txt");

fn sheets() -> HashMap<String, CarSpec> {
    let mut all = parse(SHEETS);
    all.extend(parse(SERVICE));
    all
}

fn parse(text: &str) -> HashMap<String, CarSpec> {
    let mut out: HashMap<String, CarSpec> = HashMap::new();
    for line in text.lines() {
        let w: Vec<&str> = line.split_whitespace().collect();
        let (Some(&what), Some(&file)) = (w.first(), w.get(1)) else { continue };
        if !file.ends_with(".ovh") {
            continue;
        }
        let n = |k: usize| w.get(k + 2).and_then(|x| x.parse::<f32>().ok()).unwrap_or(0.0);
        let s = out.entry(file.to_string()).or_default();
        match what {
            "fisica" if w.len() >= 19 => {
                (s.drive_front, s.front, s.cog_z) = (n(0), n(1), n(2));
                (s.grip, s.peak_deg, s.ride) = ([n(3), n(4)], n(5), [n(6), n(7)]);
                (s.roll, s.roll_front, s.brake_g) = (n(8), n(9), n(10));
                (s.abs, s.traction, s.esp) = (n(11) > 0.5, n(12) > 0.5, n(13) > 0.5);
                (s.lsd, s.assist, s.cd_a) = (n(14), n(15), n(16));
            }
            "chasis" if w.len() >= 14 => {
                let link = |k: usize| match w[2].as_bytes().get(k) {
                    Some(b't') => Link::Wishbones,
                    Some(b'b') => Link::Beam,
                    Some(b'r') => Link::Axle,
                    _ => Link::Strut,
                };
                (s.link, s.camber, s.lift) = ([link(0), link(1)], [n(1), n(2)], [n(3), n(4)]);
                (s.turbo, s.turbo_lag, s.lsd_coast, s.preload) = (n(5), n(6), n(7), n(8));
                (s.centre, s.best_c, s.bar) = (n(9), n(10), n(11));
            }
            "motor" if w.len() >= 8 => (s.torque, s.torque_rpm, s.power_rpm, s.idle, s.limit, s.flywheel) = (n(0), n(1), n(2), n(3), n(4), n(5)),
            "caja" if w.len() >= 9 => {
                s.gearbox = match w[2] {
                    "convertidor" => Gearbox::Converter,
                    "doble" => Gearbox::Dual,
                    _ => Gearbox::Manual,
                };
                (s.shift, s.last, s.reverse) = (n(1), n(2), n(3));
                s.gears = w[6..].iter().filter_map(|x| x.parse().ok()).collect();
            }
            _ => {}
        }
    }
    out
}

/// The brakes' share in front that uses the grip of both axles at `z` g, a little past it: the front locks first (UN R13-H).
fn brakes(s: &mut CarSpec, wheelbase: f32) {
    let ideal = s.front + 0.75 * s.cog_z / wheelbase.max(1.5);
    s.brake_front = (ideal + if s.abs { 0.0 } else { 0.05 }).clamp(0.55, 0.9);
    let disc = (s.mass / 1250.0).clamp(0.6, 2.4);
    s.disc_kg = [6.2 * disc, 3.8 * disc];
}

pub fn own(m: &Model) -> CarSpec {
    static ALL: OnceLock<HashMap<String, CarSpec>> = OnceLock::new();
    let mut s = ALL.get_or_init(sheets).get(m.file).cloned().unwrap_or_default();
    (s.mass, s.power) = (m.mass_kg, m.power_kw * 1000.0);
    brakes(&mut s, m.wheelbase);
    s
}

/// Any other car or van: a plain one of its weight. None: a lorry, or something not on two axles.
fn guess(def: &VehicleDef) -> Option<CarSpec> {
    let mass = if def.mass < 100.0 { def.mass * 1000.0 } else { def.mass };
    if def.axles.len() != 2 || def.axles.iter().any(|a| a.max_width < 0.7) || !(450.0..=4500.0).contains(&mass) {
        return None;
    }
    let base = (def.axles[0].long - def.axles[1].long).abs();
    let [w, l, h] = def.bounding_box.map_or([1.7, 4.3, 1.45], |b| [b[0], b[1], b[2]]);
    if !(1.6..5.0).contains(&base) || !(1.1..2.8).contains(&w) || !(2.2..8.0).contains(&l) {
        return None;
    }
    let mut s = CarSpec { mass, ..Default::default() };
    s.power = (mass * 62.0).clamp(35_000.0, 200_000.0);
    s.torque = s.power / (s.power_rpm * std::f32::consts::TAU / 60.0) * 1.17;
    s.cog_z = (h * 0.38).clamp(0.45, 1.0);
    let front = def.axles.iter().max_by(|a, b| a.long.total_cmp(&b.long)).is_some_and(|a| a.driven);
    (s.drive_front, s.front) = if front { (1.0, 0.6) } else { (0.0, 0.54) };
    s.cd_a = (0.36 * w * h * 0.84).clamp(0.5, 3.0);
    let radius = def.axles[0].wheel_diameter.max(0.4) * 0.5;
    let top = (s.power * 0.88 / (0.6 * s.cd_a)).cbrt();
    s.last = s.power_rpm * std::f32::consts::TAU / 60.0 / (top / radius) / 0.76;
    brakes(&mut s, base);
    Some(s)
}

pub fn of(def: &VehicleDef) -> Option<CarSpec> {
    match own_cars::model_of(def) {
        Some(m) => Some(own(m)),
        None => guess(def),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_car_has_a_whole_sheet() {
        let all = sheets();
        for m in own_cars::models() {
            let s = all.get(m.file).unwrap_or_else(|| panic!("{} has no sheet", m.file));
            assert!((0.35..0.7).contains(&s.front) && (0.4..if m.class == "recolector" { 1.6 } else { 1.1 }).contains(&s.cog_z), "{}", m.file);
            assert!((3..=8).contains(&s.gears.len()) && s.gears.windows(2).all(|g| g[0] > g[1]), "{}: {:?}", m.file, s.gears);
            assert!((2.0..7.0).contains(&s.last) && (0.4..6.0).contains(&s.cd_a), "{}", m.file);
            assert!(s.idle < s.torque_rpm && s.torque_rpm < s.power_rpm && s.power_rpm < s.limit, "{}", m.file);
            let own = own(m);
            // the curve gives the power of the catalogue where it says
            let kw = own.full_torque(own.power_rpm) * own.power_rpm * std::f32::consts::TAU / 60.0 / 1000.0;
            assert!((kw / m.power_kw - 1.0).abs() < 0.01, "{}: {kw} kW", m.file);
            assert!(!s.esp || s.abs, "{}", m.file);
        }
    }

    #[test]
    fn a_box_with_other_gears_keeps_its_ends() {
        let s = own(own_cars::models().iter().find(|m| m.file == "hatch_a.ovh").unwrap());
        let t = s.clone().with_gears(7, 1.0);
        assert_eq!(t.gears.len(), 7);
        assert!((t.gears[0] - s.gears[0]).abs() < 1e-3 && (t.gears[6] - s.gears[4]).abs() < 1e-3 && t.gears.windows(2).all(|g| g[0] > g[1]));
        assert!(s.clone().with_gears(0, 1.2).last < s.last);
    }
}
