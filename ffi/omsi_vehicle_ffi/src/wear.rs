//! The state a vehicle is in (the story's lent, rented and own ones): how hard it still pulls and brakes, a gearbox
//! that howls, and nothing left in the tank or the battery.

use std::sync::{Arc, OnceLock};

use glam::Vec3;
use omsi_audio::{AudioEngine, Clip, VoiceParams};
use omsi_audio::soundset::{Heard, cab_lowpass_hz};
use omsi_sim::VehicleInstance;

use super::traffic_audio::{Layer, RATE, WIDE, to_clip};

pub(crate) struct Wear {
    /// Shares of what the driver's pedals ask: 1 as new.
    pub power: f32,
    pub brakes: f32,
    /// 0 quiet .. 1 howls.
    pub gears: f32,
    pub dry: bool,
    pedal: f32,
    howl: Layer,
}

impl Default for Wear {
    fn default() -> Self {
        Wear { power: 1.0, brakes: 1.0, gears: 0.0, dry: false, pedal: 0.0, howl: Layer::default() }
    }
}

fn clip() -> Option<&'static Arc<Clip>> {
    static MADE: OnceLock<Arc<Clip>> = OnceLock::new();
    static ASKED: std::sync::Once = std::sync::Once::new();
    ASKED.call_once(|| {
        let _ = std::thread::Builder::new().name("gear-clip".into()).spawn(|| {
            // worn teeth: a whine with its overtones, beating against the shaft next to it (whole turns in two seconds)
            let v: Vec<f32> = (0..RATE * 2)
                .map(|i| {
                    let t = i as f32 / RATE as f32 * std::f32::consts::TAU;
                    let beat = 0.62 + 0.25 * (t * 11.0).sin() + 0.13 * (t * 23.5).sin();
                    ((t * 430.0).sin() + 0.75 * (t * 441.0 + 0.6 * (t * 11.0).sin()).sin() + 0.4 * (t * 860.0).sin() + 0.28 * (t * 1290.5).sin() + 0.12 * (t * 2150.0).sin()) * beat
                })
                .collect();
            let _ = MADE.set(to_clip(v, 0.55));
        });
    });
    MADE.get()
}

impl Wear {
    /// The pedals as they arrive: weak brakes also bite late.
    pub fn pedals(&mut self, throttle: f32, brake: f32, dt: f32) -> (f32, f32) {
        let late = (1.0 - self.brakes).clamp(0.0, 1.0) * 1.4;
        self.pedal = if brake <= self.pedal || late < 0.02 { brake } else { self.pedal + (brake - self.pedal) * (dt / (late * 0.5 + dt)).min(1.0) };
        (if self.dry { 0.0 } else { throttle * self.power.clamp(0.1, 1.0) }, self.pedal * self.brakes.clamp(0.2, 1.0))
    }

    pub fn sound(&mut self, audio: &AudioEngine, v: &VehicleInstance, throttle: f32, heard: (f32, f32, f32), dt: f32) {
        if self.gears < 0.05 && !self.howl.playing() {
            return;
        }
        let Some(c) = clip() else { return };
        let speed = v.physics.speed.abs();
        // (up through the gears: the pitch falls back at each)
        let steps = [0.0, 4.5, 9.0, 14.5, 21.0, 60.0];
        let k = steps.iter().rposition(|s| speed >= *s).unwrap_or(0).min(4);
        let in_gear = ((speed - steps[k]) / (steps[k + 1] - steps[k])).clamp(0.0, 1.0);
        let gain = 0.42 * self.gears * (speed / 2.0).min(1.0) * (0.35 + 0.65 * throttle) * heard.0;
        let inside = heard.1 * (1.0 - heard.2);
        let lowpass_hz = if inside > 0.02 { cab_lowpass_hz(0.45 + 0.5 * (1.0 - inside)) } else { 0.0 };
        let h = Heard { gain: 1.0, pitch: 1.0, lowpass_hz, own_doppler: true, wide: WIDE, placed: true };
        let at: Vec3 = v.position.as_vec3() + Vec3::Z * 0.6;
        self.howl.play(audio, c, VoiceParams { gain, pitch: 0.55 + 0.75 * in_gear + 0.06 * k as f32, position: Some(at), range: 7.0, ..Default::default() }, &h, dt);
    }

    pub fn stop(&mut self, audio: &AudioEngine) {
        self.howl.stop(audio);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn as_new_nothing_changes_and_worn_brakes_bite_late_and_less() {
        let mut w = Wear::default();
        assert_eq!(w.pedals(0.7, 1.0, 0.016), (0.7, 1.0));
        w.brakes = 0.6;
        w.power = 0.5;
        w.pedals(0.0, 0.0, 0.016);
        let first = w.pedals(1.0, 1.0, 0.016);
        assert!(first.1 < 0.1 && (first.0 - 0.5).abs() < 1e-6, "{first:?}");
        for _ in 0..200 {
            w.pedals(1.0, 1.0, 0.016);
        }
        assert!((w.pedals(1.0, 1.0, 0.016).1 - 0.6).abs() < 0.03);
        w.dry = true;
        assert_eq!(w.pedals(1.0, 0.0, 0.016), (0.0, 0.0));
    }
}
