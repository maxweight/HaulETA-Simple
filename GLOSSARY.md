# HaulETA Simple

## Language

**Telemetry**:
The plugin's single entry point for live driving readings: it subscribes to the game's channels and publishes them as one snapshot.
_Avoid_: data layer, telemetry feed

**TelemetrySnapshot**:
One consistent set of driving readings taken at one moment — driving activity, effective pedal inputs, and SI readings — where an unreported numeric reading is absent rather than zero.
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

**Speed column**:
The left-hand part of the `Main panel`, carrying the speed limit sign and its unit.
_Avoid_: speed area, left panel, speed widget

**G-meter column**:
The part of the `Main panel` beside the `Speed column`, carrying the G-meter; the `G-meter card` reproduces it when the G-meter is detached.
_Avoid_: g-meter area, right panel, dial column

**G-meter card**:
The detached overlay that carries the G-meter when the G-meter is separated from the `Main panel`.
_Avoid_: widget, popup, side panel

**Panel layer**:
One of the four visual layers a panel is composited from: `background` (the theme weave or micro-dot backdrop), `base` (the speed limit sign, G-meter dial, and unit labels), `dynamic` (the needle, trail, readings, and pedal cursors), and `surface` (the panel mask, shadow, and rim).
_Avoid_: paint pass, cache tier, dirty set

**Panel region**:
One place the compositor draws a panel at — the speed limit sign, the G-meter dial, the unit label, each display mode's captions, readings and peak, and the two readout bands with their divider — named in the layout value, expressed in panel coordinates, and addressed by name from both the drawing code and the tests.
_Avoid_: area, zone, hit box, layout constant

**Settings menu**:
The window opened with Ctrl+F12 where the player sets transparency, language, units and the G-meter controls.
_Avoid_: options dialog, preferences, config window

**Menu field**:
One setting inside the `Settings menu`, carrying a label, a set of options and the currently selected one.
_Avoid_: dropdown, combo box, selector
