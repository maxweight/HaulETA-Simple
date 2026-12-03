# HaulETA Simple

The overlay that draws a speed limit badge and a G-force meter over the game window.

## Language

**Telemetry**:
The plugin's single entry point for live driving readings: it subscribes to the game's channels and publishes them as one snapshot.
_Avoid_: data layer, telemetry feed

**TelemetrySnapshot**:
One consistent set of driving readings taken at one moment, in SI units, where a reading the game has not reported is absent rather than zero.
_Avoid_: telemetry frame, sample, payload
