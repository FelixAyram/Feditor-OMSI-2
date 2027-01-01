//! What the service vehicles of the editor's own cars carry over an ordinary car (`assets/own_cars/catalogo_servicio.txt`):
//! the light bar, the siren, the taxi's roof sign and its "free". No script turns them on: they are variables written
//! here, for the traffic's (`own_cars::look`) and the player's (`car_drive`). An ordinary car costs one comparison.

use omsi_sim::VehicleInstance;
use omsi_sim::ai_traffic::curb::dice;

#[derive(Debug, Clone, Copy, PartialEq)]
enum Kind {
    Police,
    Ambulance,
    Taxi,
    /// Its beacons, by hand; at work the editor's own job moves them (`mod_refuse`).
    Lorry,
}

const NAMES: [&str; 8] = ["serv_baliza_A", "serv_baliza_B", "serv_frente_A", "serv_frente_B", "serv_cartel", "serv_libre", "serv_trabajo", "serv_sirena"];

/// What it is about as its lamps show it.
#[derive(Debug, Clone, Copy, Default)]
pub struct Now {
    pub clock: f32,
    /// Its headlights are on.
    pub night: bool,
    /// Somebody at the wheel.
    pub driven: bool,
    /// Somebody else in it.
    pub taken: bool,
    /// m/s
    pub speed: f32,
}

#[derive(Debug, Clone)]
pub struct Lamps {
    kind: Option<Kind>,
    /// 0 nothing, 1 the light bar, 2 the siren too. A taxi: 1 is "not free" by hand.
    pub state: u8,
    was: [f32; NAMES.len()],
}

impl Lamps {
    pub fn new(class: &str) -> Self {
        let kind = match class {
            "patrullero" => Some(Kind::Police),
            "ambulancia" => Some(Kind::Ambulance),
            "taxi" => Some(Kind::Taxi),
            "recolector" | "grua" => Some(Kind::Lorry),
            _ => None,
        };
        Self { kind, state: 0, was: [0.0; NAMES.len()] }
    }

    /// One of the traffic, met for the first time: now and then one is on a call.
    pub fn meets(&mut self, seed: u64) {
        let share = match self.kind {
            Some(Kind::Police) => 0.05,
            Some(Kind::Ambulance) => 0.25,
            _ => return,
        };
        self.state = if dice(seed, 733) < share { 2 } else { 0 };
    }

    /// The driver's key: the next of what it has. None: nothing to switch on it.
    pub fn next(&mut self) -> Option<u8> {
        let many = match self.kind? {
            Kind::Police | Kind::Ambulance => 3,
            Kind::Taxi | Kind::Lorry => 2,
        };
        self.state = (self.state + 1) % many;
        Some(self.state)
    }

    fn values(&self, kind: Kind, n: &Now) -> [f32; NAMES.len()] {
        let on = |b: bool| if b { 1.0 } else { 0.0 };
        // (one side, then the other, a time and a half a second: no quicker, for those whom flashes harm)
        let beat = (n.clock * 1.5).rem_euclid(1.0);
        let (a, b) = (on(beat < 0.5), on(beat >= 0.5));
        let mut v = [0.0; NAMES.len()];
        match kind {
            Kind::Taxi => {
                v[4] = on(n.driven && n.night);
                v[5] = on(n.driven && !n.taken && self.state == 0);
            }
            _ if self.state == 0 => {}
            Kind::Lorry => (v[0], v[1]) = (a, b),
            Kind::Police | Kind::Ambulance => {
                (v[0], v[1], v[2], v[3]) = (a, b, b, a);
                v[6] = on(kind == Kind::Ambulance && n.night && n.speed < 0.5);
                v[7] = on(self.state == 2 && n.driven);
            }
        }
        v
    }

    /// Writes what has changed.
    pub fn show(&mut self, v: &mut VehicleInstance, n: &Now) {
        let Some(kind) = self.kind else { return };
        let now = self.values(kind, n);
        for k in 0..NAMES.len() {
            if now[k] != self.was[k] {
                v.set_var(NAMES[k], now[k]);
            }
        }
        self.was = now;
    }
}

/// The player's own: the next state of what it carries (see `Lamps::state`), -1 it carries nothing.
#[unsafe(no_mangle)]
pub extern "C" fn oo_own_lamps(bus: *mut crate::OoBus) -> i32 {
    crate::with_bus(bus, -1, |b| b.car.as_mut().and_then(|c| c.own_mut()).and_then(|o| o.lamps.next()).map_or(-1, i32::from))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_ordinary_car_has_nothing_to_switch() {
        assert_eq!((Lamps::new("sedan").next(), Lamps::new("recolector").next()), (None, Some(1)));
        let mut l = Lamps::new("patrullero");
        assert_eq!([l.next(), l.next(), l.next()], [Some(1), Some(2), Some(0)]);
    }

    #[test]
    fn the_bar_goes_from_side_to_side_and_not_too_quickly() {
        let mut l = Lamps::new("patrullero");
        l.state = 2;
        let (mut changes, mut was) = (0, 0.0);
        for k in 0..100 {
            let v = l.values(Kind::Police, &Now { clock: k as f32 * 0.1, driven: true, ..Now::default() });
            assert!(v[0] + v[1] == 1.0 && v[2] == v[1] && v[7] == 1.0);
            changes += (v[0] > was) as i32;
            was = v[0];
        }
        assert!((14..=16).contains(&changes), "{changes} flashes in ten seconds");
        assert_eq!(l.values(Kind::Police, &Now::default())[7], 0.0, "no siren with nobody in it");
    }

    #[test]
    fn a_taxi_is_free_until_somebody_gets_in() {
        let l = Lamps::new("taxi");
        let sign = |n: Now| (l.values(Kind::Taxi, &n)[4], l.values(Kind::Taxi, &n)[5]);
        assert_eq!(sign(Now { driven: true, night: true, ..Now::default() }), (1.0, 1.0));
        assert_eq!(sign(Now { driven: true, taken: true, ..Now::default() }), (0.0, 0.0));
        assert_eq!(sign(Now { night: true, ..Now::default() }), (0.0, 0.0), "parked");
    }

    #[test]
    fn few_are_on_a_call() {
        let calls = |class: &str| {
            (0..4000u64).filter(|s| {
                let mut l = Lamps::new(class);
                l.meets(s.wrapping_mul(0x9E37_79B9_7F4A_7C15));
                l.state == 2
            }).count()
        };
        assert!((140..260).contains(&calls("patrullero")) && (850..1150).contains(&calls("ambulancia")), "{} {}", calls("patrullero"), calls("ambulancia"));
        assert_eq!(calls("taxi") + calls("sedan"), 0);
    }
}
