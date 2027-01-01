//! The volume wheels of the player's bus (openOMSI `rigid::volume`) and its physics thread
//! (`rigid::thread`) over the C ABI: setup per wheel, what each wheel does now, the ground
//! as any thread may ask for it.

use std::ffi::c_void;
use std::sync::Arc;

use glam::{DVec3, Vec3};
pub use omsi_sim::rigid::volume::WheelSetup as OoWheelSetup;

use crate::{OoBus, say, with_bus};

/// The ground at (x, y), from any thread: the highest face at or under `top` and the lowest one over it.
/// Returns 1 for the first, 2 for the second, 3 for both, 0 when there is none.
pub type OoSharedGroundFn = extern "C" fn(user: *mut c_void, x: f64, y: f64, top: f64, out_below: *mut f64, out_above: *mut f64) -> i32;

#[derive(Clone, Copy)]
struct SharedCb {
    f: OoSharedGroundFn,
    user: *mut c_void,
}
// The editor gives a function that may be called from any thread, and takes it back
// (oo_set_shared_ground with none) before what `user` points to goes.
unsafe impl Send for SharedCb {}
unsafe impl Sync for SharedCb {}

/// What one wheel does now.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct OoWheelState {
    pub hub: [f64; 3],
    pub point: [f64; 3],
    pub fwd: [f32; 3],
    pub right: [f32; 3],
    pub normal: [f32; 3],
    pub radius: f32,
    pub stand: f32,
    pub rim: f32,
    pub width: f32,
    pub gap: f32,
    pub load: f32,
    pub rest_load: f32,
    pub flat: f32,
    pub travel: f32,
    pub up: f32,
    pub down: f32,
    pub pressure: f32,
    pub slip: f32,
    pub slip_angle: f32,
    pub f_lat: f32,
    pub f_long: f32,
    pub on_ground: i32,
    pub driven: i32,
    pub axle: i32,
    pub side: i32,
    pub dots: i32,
}

// (the same bytes as in oo_vehicle.h)
const _: () = assert!(std::mem::size_of::<OoWheelSetup>() == 60 && std::mem::size_of::<OoWheelState>() == 168);

/// A wheel of a car on its own physics (no shape of its tyre: that is the volume wheels').
fn of_car(rb: &omsi_sim::rigid::RigidBody, w: &omsi_sim::rigid::RigidWheel, c: &omsi_sim::rigid::car::CarWheel, k: usize) -> OoWheelState {
    let rot = rb.orientation;
    let hub = rb.position + rot.mul_vec3(w.attach - rb.cog + Vec3::Z * w.compression).as_dvec3();
    let (s, cs) = w.steer.sin_cos();
    OoWheelState {
        hub: hub.to_array(),
        point: DVec3::new(hub.x, hub.y, w.ground_z).to_array(),
        fwd: rot.mul_vec3(Vec3::new(s, cs, 0.0)).to_array(),
        right: rot.mul_vec3(Vec3::new(cs, -s, 0.0)).to_array(),
        normal: [0.0, 0.0, 1.0],
        radius: w.radius,
        stand: w.radius,
        rim: w.radius * 0.62,
        width: w.radius * 0.66,
        gap: 0.0,
        load: w.load,
        rest_load: w.rest_load,
        flat: 0.0,
        travel: w.compression,
        up: 0.1,
        down: 0.1,
        pressure: 1.0,
        slip: c.along,
        slip_angle: 0.0,
        f_lat: c.force[1],
        f_long: c.force[0],
        on_ground: w.on_ground as i32,
        driven: w.driven as i32,
        axle: rb.wheel_axle.get(k).copied().unwrap_or(0) as i32,
        side: i32::from(k % 2 == 1),
        dots: 0,
    }
}

/// Turns the volume wheels on or off. Returns how many wheels have them (0: off, or a rail vehicle).
#[unsafe(no_mangle)]
pub extern "C" fn oo_volume_wheels(bus: *mut OoBus, on: i32) -> i32 {
    with_bus(bus, 0, |b| {
        let rail = b.v.ty.def.is_rail();
        let Some(rb) = b.v.rigid.as_mut() else { return 0 };
        rb.set_volume(on != 0 && !rail);
        rb.volume.len() as i32
    })
}

/// The volume wheels in strips: the whole tread, five strips across a tyre, laid over ground read every 4 cm.
/// 0 = as they were (three rows, 12.5 cm). Returns whether they are in strips now (0 without volume wheels).
#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_strips(bus: *mut OoBus, on: i32) -> i32 {
    with_bus(bus, 0, |b| {
        let Some(rb) = b.v.rigid.as_mut() else { return 0 };
        rb.set_strips(on != 0);
        rb.strips() as i32
    })
}

/// Wheels of the bus itself (two per axle, left then right; not those of a coupled section).
#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_count(bus: *mut OoBus) -> i32 {
    with_bus(bus, 0, |b| b.v.rigid.as_ref().map(|rb| rb.volume.len() as i32).unwrap_or(0))
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_setup_get(bus: *mut OoBus, i: i32, out: *mut OoWheelSetup) -> i32 {
    if out.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some(v) = b.v.rigid.as_ref().and_then(|rb| rb.volume.get(i as usize)) else { return 0 };
        unsafe { *out = v.setup };
        1
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_setup_set(bus: *mut OoBus, i: i32, setup: *const OoWheelSetup) -> i32 {
    if setup.is_null() || i < 0 {
        return 0;
    }
    let setup = unsafe { *setup };
    with_bus(bus, 0, |b| {
        let Some(rb) = b.v.rigid.as_mut() else { return 0 };
        if i as usize >= rb.volume.len() {
            return 0;
        }
        rb.set_wheel_setup(i as usize, setup);
        1
    })
}

#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_state(bus: *mut OoBus, i: i32, out: *mut OoWheelState) -> i32 {
    if out.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let k = i as usize;
        let Some(rb) = b.v.rigid.as_ref() else { return 0 };
        if let (Some(c), Some(w)) = (rb.car.as_ref().and_then(|c| c.wheels.get(k)), rb.wheels.get(k)) {
            unsafe { *out = of_car(rb, w, c, k) };
            return 1;
        }
        let (Some(v), Some(w)) = (rb.volume.get(k), rb.wheels.get(k)) else { return 0 };
        let rot = rb.orientation;
        let hub = rb.position + rot.mul_vec3(w.attach - rb.cog + Vec3::Z * w.compression).as_dvec3();
        let (s, c) = w.steer.sin_cos();
        let (lo, hi) = v.limits();
        let s = OoWheelState {
            hub: hub.to_array(),
            point: v.point.to_array(),
            fwd: rot.mul_vec3(Vec3::new(s, c, 0.0)).to_array(),
            right: rot.mul_vec3(Vec3::new(c, -s, 0.0)).to_array(),
            normal: v.normal.to_array(),
            radius: v.r,
            stand: v.stand,
            rim: v.rim,
            width: v.half_width * 2.0,
            gap: v.gap,
            load: w.load,
            rest_load: v.rest_load(),
            flat: v.flat,
            travel: w.compression - v.xref,
            up: hi - v.xref,
            down: v.xref - lo,
            pressure: v.setup.psi / v.setup.psi_nominal.max(1.0),
            slip: v.slip,
            slip_angle: v.slip_angle,
            f_lat: v.f_lat,
            f_long: v.f_long,
            on_ground: w.on_ground as i32,
            driven: w.driven as i32,
            axle: rb.wheel_axle.get(k).copied().unwrap_or(0) as i32,
            side: i32::from(k % 2 == 1),
            dots: v.dots.len() as i32,
        };
        unsafe { *out = s };
        1
    })
}

/// The points wheel `i` touches the ground at, 4 floats each: place against the hub (world axes), force (N).
#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_dots(bus: *mut OoBus, i: i32, out: *mut f32, cap: usize) -> usize {
    if out.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let k = i as usize;
        let Some(rb) = b.v.rigid.as_ref() else { return 0 };
        let (Some(v), Some(w)) = (rb.volume.get(k), rb.wheels.get(k)) else { return 0 };
        let hub: DVec3 = rb.position + rb.orientation.mul_vec3(w.attach - rb.cog + Vec3::Z * w.compression).as_dvec3();
        let n = v.dots.len().min(cap / 4);
        let out = unsafe { std::slice::from_raw_parts_mut(out, n * 4) };
        for (o, d) in out.chunks_exact_mut(4).zip(&v.dots) {
            let p = (d.at - hub).as_vec3();
            o.copy_from_slice(&[p.x, p.y, p.z, d.force]);
        }
        n
    })
}

/// A kerb at the flank of wheel `i`, 8 floats: how far the sidewall is pressed in (m), what pushes it out, the
/// scrape along the way it rolls and up (N), where against the hub (world axes), which side (-1 left, 1 right).
/// Returns 1 while one is touched.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_flank(bus: *mut OoBus, i: i32, out: *mut f32) -> i32 {
    if out.is_null() || i < 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let Some(v) = b.v.rigid.as_ref().and_then(|rb| rb.volume.get(i as usize)) else { return 0 };
        let f = v.flank;
        let out = unsafe { std::slice::from_raw_parts_mut(out, 8) };
        out.copy_from_slice(&[f.squash, f.force, f.drag, f.lift, f.at.x, f.at.y, f.at.z, f.side]);
        (f.force > 0.0) as i32
    })
}

/// Bends a drawn tyre over what the physics has wheel `i` on: `n` points of 3 floats in the wheel's frame (x along
/// the axle to the right, y ahead, z up, from the hub), `drawn` the radius of its tread. Returns 1 when any moved.
#[unsafe(no_mangle)]
pub extern "C" fn oo_wheel_bend(bus: *mut OoBus, i: i32, drawn: f32, points: *mut f32, n: usize) -> i32 {
    if points.is_null() || i < 0 || n == 0 {
        return 0;
    }
    with_bus(bus, 0, |b| {
        let k = i as usize;
        let Some(rb) = b.v.rigid.as_ref() else { return 0 };
        let (Some(v), Some(w)) = (rb.volume.get(k), rb.wheels.get(k)) else { return 0 };
        let (s, c) = w.steer.sin_cos();
        let (fwd, right) = (rb.orientation.mul_vec3(Vec3::new(s, c, 0.0)), rb.orientation.mul_vec3(Vec3::new(c, -s, 0.0)));
        let points = unsafe { std::slice::from_raw_parts_mut(points as *mut [f32; 3], n) };
        v.bend(right, fwd, drawn, points) as i32
    })
}

/// The ground for the physics thread; none takes it back (the thread is ended first).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_shared_ground(bus: *mut OoBus, f: Option<OoSharedGroundFn>, user: *mut c_void) {
    with_bus(bus, (), |b| {
        b.v.physics_thread = None;
        b.v.shared_ground = f.map(|f| {
            let cb = SharedCb { f, user };
            Arc::new(move |x: f64, y: f64, top: f64| {
                let cb = cb;
                let (mut below, mut above) = (0.0f64, 0.0f64);
                let found = (cb.f)(cb.user, x, y, top, &mut below, &mut above);
                omsi_sim::rigid::GroundProbe { below: (found & 1 != 0).then_some(below), above: (found & 2 != 0).then_some(above) }
            }) as omsi_sim::rigid::thread::SharedGround
        });
    })
}

/// The ground changed (edited, or the part around the bus moved on): its heights are asked for again.
#[unsafe(no_mangle)]
pub extern "C" fn oo_ground_changed(bus: *mut OoBus) {
    with_bus(bus, (), |b| b.v.shared_ground_rev = b.v.shared_ground_rev.wrapping_add(1))
}

/// Step the body on a thread of its own, 240 times a second whatever the frame rate (needs volume wheels
/// and oo_set_shared_ground; without them the frame steps it).
#[unsafe(no_mangle)]
pub extern "C" fn oo_set_physics_thread(bus: *mut OoBus, on: i32) {
    with_bus(bus, (), |b| {
        if b.v.threaded != (on != 0) {
            say(0, if on != 0 { "vehicle physics: on its own thread, 240 steps a second" } else { "vehicle physics: stepped with the picture" });
        }
        b.v.threaded = on != 0;
        if on == 0 {
            b.v.physics_thread = None;
        }
    })
}

/// Hold the physics thread (the simulation is paused) or let it go on.
#[unsafe(no_mangle)]
pub extern "C" fn oo_physics_hold(bus: *mut OoBus, on: i32) {
    with_bus(bus, (), |b| {
        b.v.physics_hold = on != 0;
        if let Some(t) = &b.v.physics_thread {
            t.hold(on != 0);
        }
    })
}

/// Microseconds one step takes on the physics thread; 0 when the frame steps the body.
#[unsafe(no_mangle)]
pub extern "C" fn oo_physics_cost(bus: *mut OoBus) -> f32 {
    with_bus(bus, 0.0, |b| b.v.physics_thread.as_ref().map(|t| t.cost()).unwrap_or(0.0))
}
