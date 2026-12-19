#pragma once

namespace omsi::sound {

// Set this process's audio sessions (every active output device) to 100 % and unmuted, logging what
// they were. Windows remembers a per-.exe session volume; returns how many sessions were changed.
int restore_app_session_volume();

// Mute / unmute this process's audio sessions (the drive pause: the bus, the traffic and the world sounds go quiet
// as in OMSI's pause). The sessions' volume levels are left alone. Returns how many sessions were set.
int set_app_session_mute(bool mute);

} // namespace omsi::sound
