//! Who is seen in our own cars near the eye: the map's own people (`humans.txt`), sitting, in place of the simple
//! figures of the cars' models. They are the poses the people on foot are drawn from, a few figures only: the editor
//! draws equal ones in one go. Whoever gets out is the one who sat there. Part of `traffic`.

use std::sync::Arc;

use glam::{DVec3, Mat4, Vec3};
use omsi_sim::ai_traffic::curb::dice;

use super::OoTraffic;
use super::car_people::Wears;
use super::own_cars;

/// As far as they are seen (m), and how many figures share the seats.
const NEAR: f64 = 45.0;
pub const FIGURES: usize = 12;
/// The roof is this thick, and nobody is let down further than so (m).
const ROOF: f32 = 0.07;
const LOWEST: f32 = 0.22;

/// A figure in one of its clothes that may sit in a car: (its address, clothes), the look, how high it is all in all and
/// up to its seat.
#[derive(Clone, Copy)]
pub struct Figure {
    pub worn: (usize, usize),
    pub look: i32,
    pub tall: f32,
    pub seat: f32,
}

pub struct Sitter {
    pub id: u32,
    pub car: u64,
    pub look: i32,
    pub pos: DVec3,
    pub heading: f64,
    /// the car's lean, and how far back they lean in their seat
    pub tilt: Mat4,
    pub over: Mat4,
}

/// How far down somebody of `f` sits in a seat at `hip` leaning back by `back` (deg), under a roof at `roof`.
fn lower(f: &Figure, hip: f32, back: f32, roof: f32) -> f32 {
    let top = hip + (f.tall - f.seat) * back.to_radians().cos();
    (top - (roof - ROOF)).clamp(0.0, LOWEST)
}

/// `figures` evenly thinned out to a few.
pub fn few(mut figures: Vec<Figure>) -> Vec<Figure> {
    figures.sort_by_key(|f| f.look);
    let n = figures.len();
    if n <= FIGURES { figures } else { (0..FIGURES).map(|k| figures[k * n / FIGURES]).collect() }
}

/// Everybody in the cars near `eye`.
pub fn list(t: &mut OoTraffic, figures: &[Figure], wears: &mut Wears, eye: DVec3, out: &mut Vec<Sitter>) {
    out.clear();
    if figures.is_empty() {
        return;
    }
    let near: Vec<usize> = (0..t.sim.cars.len()).filter(|&k| (t.sim.cars[k].vehicle.position - eye).length_squared() < NEAR * NEAR).collect();
    for k in near {
        let c = &t.sim.cars[k];
        let (id, seed) = (c.id, c.seed);
        let Some(b) = own_cars::near_body(t, id) else { continue };
        let (m, seats) = (b.model, b.seats);
        let c = &t.sim.cars[k];
        let turn = c.vehicle.body_rotation();
        let heading = c.vehicle.heading;
        let level = turn * Mat4::from_rotation_z((heading as f32).to_radians());
        for (s, seat) in m.seats.iter().enumerate().filter(|(s, _)| seats[*s] > 0) {
            let worn = *wears.entry((id, s)).or_insert_with(|| figures[(dice(seed, 140 + s as u64) * figures.len() as f32) as usize % figures.len()].worn);
            // (somebody who came on foot in clothes that are not among the few: the nearest thing)
            let f = figures.iter().find(|f| f.worn == worn).or_else(|| figures.iter().find(|f| f.worn.0 == worn.0)).unwrap_or(&figures[seed as usize % figures.len()]);
            let hip = Vec3::from_array(seat.hip);
            let down = lower(f, hip.z, seat.back_deg, m.size[2]);
            let back = Mat4::from_axis_angle(turn.transform_vector3(Vec3::X).normalize_or(Vec3::X), seat.back_deg.to_radians());
            let up = turn.transform_vector3(Vec3::Z) * f.seat;
            out.push(Sitter {
                id: 0x8000_0000 | ((id as u32).wrapping_mul(4).wrapping_add(s as u32) & 0x7FFF_FFFF),
                car: id,
                look: f.look,
                pos: c.vehicle.position + turn.transform_vector3(hip - Vec3::Z * (f.seat + down)).as_dvec3(),
                heading,
                tilt: level,
                over: Mat4::from_translation(up) * back * Mat4::from_translation(-up),
            });
        }
        own_cars::seen_as_people(t, id);
    }
    if wears.len() > 400 {
        wears.retain(|(id, _), _| t.sim.index_of.contains_key(id));
    }
}

/// The figure at address `ty` among those of the people.
pub fn kind(types: &[Arc<omsi_sim::human::HumanType>], ty: usize) -> Option<usize> {
    types.iter().position(|x| Arc::as_ptr(x) as usize == ty)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn figure(look: i32, tall: f32) -> Figure {
        Figure { worn: (look as usize, 0), look, tall, seat: 0.82 }
    }

    #[test]
    fn heads_stay_under_the_roof() {
        for tall in [1.55, 1.7, 1.85] {
            let f = figure(0, tall);
            let down = lower(&f, 0.6, 20.0, 1.45);
            let top = 0.6 - down + (tall - 0.82) * 20f32.to_radians().cos();
            assert!(top <= 1.45 - ROOF + 1e-3 || down == LOWEST, "{tall}: {top}");
        }
        assert_eq!(lower(&figure(0, 1.7), 0.97, 20.0, 2.3), 0.0, "room enough in an ambulance");
    }

    #[test]
    fn a_few_of_many() {
        let all: Vec<Figure> = (0..50).rev().map(|k| figure(k, 1.7)).collect();
        let few = few(all);
        assert_eq!(few.len(), FIGURES);
        assert!(few.windows(2).all(|w| w[0].look < w[1].look));
    }
}
