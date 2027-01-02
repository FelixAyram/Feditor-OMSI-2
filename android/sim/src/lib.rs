//! Everything of `omsi_vehicle_ffi` (its C functions are exported from there), and what only a phone needs.
pub use omsi_vehicle_ffi::*;

/// The sound library asks Android for its speaker through the app's Java side.
///
/// # Safety
/// `vm` is the app's JavaVM and `context` a global reference to its Context; both stay for the life of the app.
#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn feditor_sim_context(vm: *mut std::ffi::c_void, context: *mut std::ffi::c_void) {
    unsafe { ndk_context::initialize_android_context(vm, context) }
}
