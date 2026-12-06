# HaulETA Simple

## Language

**Telemetry**:
The plugin's single entry point for live driving readings: it subscribes to the game's channels and publishes them as one snapshot.
_Avoid_: data layer, telemetry feed

**TelemetrySnapshot**:
One consistent set of driving readings taken at one moment — driving activity, exterior lamp states, effective pedal inputs, and SI readings — where an unreported numeric reading is absent rather than zero and an unreported lamp is off.
_Avoid_: telemetry frame, sample, payload

**VehicleBodyVelocity**:
The vehicle's velocity in body axes, in m/s.
_Avoid_: body velocity, truck velocity, velocity

**VehicleBodyAcceleration**:
The vehicle's acceleration in body axes, in m/s², including the centripetal term `truck.local.acceleration.linear` does not include.
_Avoid_: g-force, accel, derived value, acceleration channel

**MotionFrame**:
One physics frame's readings — `VehicleBodyVelocity`, orientation as Euler angles in SDK unit range, and the frame's physics timestamp — where a reading the game did not report is absent rather than zero.
_Avoid_: sample, packet

**Physics timestamp**:
The game's physics clock expressed as a microsecond timestamp: `scs_telemetry_frame_start_t::paused_simulation_time`, carried on every `MotionFrame`; it stops while the simulation is paused.
_Avoid_: physics time, simulation time, render time, wall clock

**Main panel**:
The plugin's main overlay, carrying the speed limit and, unless the G-meter is separated or hidden, the G-meter.
_Avoid_: dashboard, HUD, widget

**G-meter card**:
The detached overlay that carries the G-meter when the G-meter is separated from the `Main panel`.
_Avoid_: widget, popup, side panel

**Panel glow**:
The illuminated edge around the plugin's overlay panels, following the vehicle's exterior lamps: an amber wash while an indicator flashes, white for parking lights and low beams, blue for high beams.
_Avoid_: glow effect, halo, backlight
