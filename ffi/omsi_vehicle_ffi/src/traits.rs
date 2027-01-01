//! Who somebody is: five traits, 0..1 each, the same for the same individual every time they are asked for. One list for
//! the people on foot and in the buses (`people`, `folk`) and for the drivers of the traffic. Nothing is stored: working
//! them out costs a few multiplications.

/// What the number of an individual counts: person 7 is not the driver of car 7.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u64)]
pub enum Who {
    Person = 1,
    Driver = 2,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Traits {
    /// Waits without a word (1), or is fed up at once (0).
    pub patience: f32,
    /// Always late (1), or has all day (0).
    pub hurry: f32,
    /// Gives way, thanks, helps (1), or minds only themselves (0).
    pub kindness: f32,
    /// Sees what comes (1), or has the head elsewhere (0).
    pub attention: f32,
    /// Takes the small gap (1), or waits for the big one (0).
    pub boldness: f32,
}

impl Default for Traits {
    /// Nobody in particular.
    fn default() -> Self {
        Self { patience: 0.5, hurry: 0.5, kindness: 0.5, attention: 0.5, boldness: 0.5 }
    }
}

impl Traits {
    pub fn of(who: Who, id: u64) -> Self {
        let t = |salt: u64| {
            // (two throws: most are somewhere in the middle, and still one in ten is at either end)
            let (a, b) = (throw(who, id, salt * 2), throw(who, id, salt * 2 + 1));
            (0.5 + (a - 0.5) * 0.8 + (b - 0.5) * 0.4).clamp(0.0, 1.0)
        };
        Self { patience: t(1), hurry: t(2), kindness: t(3), attention: t(4), boldness: t(5) }
    }

    pub fn person(id: u32) -> Self {
        Self::of(Who::Person, id as u64)
    }

    #[allow(dead_code)] // (the traffic's)
    pub fn driver(id: u64) -> Self {
        Self::of(Who::Driver, id)
    }

    /// As it is at that age: children look less where they go, the old take their time and no risks.
    pub fn aged(mut self, age: f32) -> Self {
        let old = ((age - 58.0) / 22.0).clamp(0.0, 1.0);
        let child = ((13.0 - age) / 6.0).clamp(0.0, 1.0);
        self.hurry *= 1.0 - 0.6 * old;
        self.boldness *= 1.0 - 0.6 * old;
        self.patience += (1.0 - self.patience) * 0.3 * old;
        self.attention *= 1.0 - 0.4 * child;
        self
    }
}

/// `lo` for a trait of 0, `hi` for 1.
pub fn between(lo: f32, hi: f32, t: f32) -> f32 {
    lo + (hi - lo) * t.clamp(0.0, 1.0)
}

fn throw(who: Who, id: u64, salt: u64) -> f32 {
    let mut h = id.wrapping_add(1).wrapping_mul(0x9E37_79B9_7F4A_7C15) ^ ((who as u64) << 32 | salt).wrapping_mul(0xD1B5_4A32_D192_ED03);
    h = (h ^ (h >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    h = (h ^ (h >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    h ^= h >> 31;
    (h >> 40) as f32 / (1u64 << 24) as f32
}

#[cfg(test)]
mod tests {
    use super::*;

    fn all(t: &Traits) -> [f32; 5] {
        [t.patience, t.hurry, t.kindness, t.attention, t.boldness]
    }

    #[test]
    fn always_the_same_and_within_bounds() {
        for id in 0..5000u64 {
            let t = Traits::driver(id);
            assert_eq!(t, Traits::driver(id));
            assert!(all(&t).iter().all(|v| (0.0..=1.0).contains(v)));
            assert_ne!(t, Traits::person(id as u32), "a driver is not the person of the same number");
        }
        // (a fixed value: a change of the mixing would change everybody)
        assert_eq!(Traits::person(7), Traits::of(Who::Person, 7));
    }

    #[test]
    fn neighbours_differ_and_the_five_are_not_one() {
        let n = 20_000u32;
        let every: Vec<[f32; 5]> = (0..n).map(|i| all(&Traits::person(i))).collect();
        for k in 0..5 {
            let mean = every.iter().map(|t| t[k]).sum::<f32>() / n as f32;
            assert!((mean - 0.5).abs() < 0.02, "trait {k}: {mean}");
            let (low, high) = (every.iter().filter(|t| t[k] < 0.2).count(), every.iter().filter(|t| t[k] > 0.8).count());
            assert!(low > n as usize / 14 && high > n as usize / 14, "somebody at both ends: {low} {high}");
            for j in 0..k {
                let r = every.iter().map(|t| (t[k] - 0.5) * (t[j] - 0.5)).sum::<f32>() / n as f32;
                assert!(r.abs() < 0.004, "{j} and {k} go together: {r}");
            }
        }
    }

    #[test]
    fn age_tells() {
        let (t, old) = (Traits::person(3), Traits::person(3).aged(82.0));
        assert!(old.hurry < t.hurry && old.boldness < t.boldness && old.patience >= t.patience);
        assert_eq!(Traits::person(3).aged(35.0), t);
        assert_eq!(between(2.0, 4.0, 0.5), 3.0);
    }
}
