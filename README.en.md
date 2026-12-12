# HaulETA Simple

[English](README.en.md) | [简体中文](README.md)

> This English version is a translation of the Chinese original. The Chinese original is authoritative.

**A lightweight telemetry overlay plugin for Euro Truck Simulator 2 and American Truck Simulator.**

**Version 0.2.0** · see [CHANGELOG.md](CHANGELOG.md)

This repository (`maxweight/HaulETA-Simple`) is an independent fork of [Sosan992/HaulETA-Simple](https://github.com/Sosan992/HaulETA-Simple), heavily customized and not following upstream releases.

HaulETA Simple shows the current speed limit and the acceleration acting on the vehicle in one compact Main panel. The panel provides dark and light themes, can detach the G-meter into a separate card, and is available in six languages.

![HaulETA Simple preview](docs/preview.png)

![HaulETA Simple G-meter display modes](docs/gmeter.png)

From left to right: the `Classic`, `Compact` and `Detailed` display modes. The top row uses the dark theme, the bottom row the light theme; the `Detailed` longitude band carries the throttle and brake pedal cursors.

> Built with an **LLM**. The plugin's code, design, texture pipeline, and documentation were all produced in collaboration with an LLM.

---

## Features

| | |
| --- | --- |
| **Speed limit** | The current speed limit as a speed-limit sign, in `km/h` or `mph`. |
| **G-meter** | The acceleration acting on the vehicle, covering centripetal and longitudinal acceleration, in several visual styles and with `g` or `m/s²` as the unit; the G-meter can be detached from the Main panel or hidden |
| **Themes** | *Dark (carbon)*: carbon fibre and brushed metal. *Light*: micro-dot card with a soft shadow, violet accents, and a violet frame around the G-meter face. |
| **Languages** | English (default), Magyar, Русский, Türkçe, Deutsch, Polski. |
| **TM Real Walk aware** | With the TM Real Walk plugin, the panels hide while walking outside the truck and return once the driver sits back inside. |
| **Smooth & light** | Anti-aliased drawing with per-pixel transparency; animations run only while values actually change. |

## Requirements

- Windows 10 or 11, 64-bit
- Euro Truck Simulator 2 or American Truck Simulator (64-bit)

## Installation

Download the plugin from a release, or build the DLL from source.

Copy the DLL into the game's plugin directory, e.g. `...\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins\`. If the `plugins` directory does not exist, create it.

### Building from source

Requirements: **Visual Studio** with the *Desktop development with C++* workload (CMake and Ninja are included and resolved automatically). The SCS Telemetry SDK headers are in `thirdparty\scs_sdk_include\`.

| Entry point | What it does |
| --- | --- |
| `.\Build.ps1` | Configures preset `default` and builds the plugin DLL (`build\cmake\HaulETA.dll`). |
| `.\Test.ps1` | Verifies the checksum of the vendored doctest, runs the source gates, and runs `build\cmake\HaulETA.tests.exe` through CTest. |
| `.\Render-Docs.ps1` | Builds `build\cmake\Render-Docs.exe` and regenerates `docs\preview.png`, `docs\settings.png` and `docs\gmeter.png`. |
| `.\Analyze.ps1` | Runs MSVC `/analyze` static analysis on all plugin and test translation units. |

```powershell
.\Build.ps1
.\Test.ps1
```

All compiler and linker output is placed in `build\cmake\`. `Build.ps1` compiles the textures in `assets\` into DLL resources; if textures or panel dimensions change, regenerate the textures first with:

```powershell
.\Prepare-Textures.ps1
```

## Usage

The Main panel appears when driving starts and hides while the game is paused or minimized.

| Hotkey | Action |
| --- | --- |
| **Ctrl+F11** | Moving mode: the panel shows an accent-coloured border and can be dragged with the mouse. Pressing the key again locks the panel and saves its position. |
| **Ctrl+F12** | Open or close the Settings menu. |

### Settings menu (Ctrl+F12)

A minimalist yellow-and-black window drawn directly by the plugin. Drag the title bar to move the window; close the window with ×, **Done**, or Esc.

![HaulETA Simple settings](docs/settings.png)

- **Window transparency** – applies to all panels (0–80%)
- **Background** – Dark (carbon) or Light
- **Language** – English, Magyar, Русский, Türkçe, Deutsch, Polski
- **Units** – Kilometres per hour · km/h, or Miles per hour · mph
- **Acceleration units** – `g` or `m/s²`
- **Show** – show or hide the G-meter
- **G-meter display** – `Classic`, `Compact`, or `Detailed`
- **Separate elements** – show the G-meter as a separate element
- **Preview** – live preview of the Main panel and the G-meter in the selected theme, units, and display mode

All panels are clamped inside the game window. Settings are stored in `%LOCALAPPDATA%\HaulETA-Simple\settings.ini`:

```ini
; Main panel position (set with Ctrl+F11)
[simple]
x=1881
y=1333
saved=1
; transparency in percent, 0-80
[transparency]
slider=4
; theme: 0 = dark, 1 = light / language: en, hu, ru, tr, de, pl / units: kmh or mph / acceleration_units: g or ms2
[appearance]
theme=0
language=en
units=kmh
acceleration_units=g
; separate: 1 = shown as a separate element / show: 0 = hidden / gmeter_display: classic, compact, or detailed
[layout]
gmeter_separate=0
show_gmeter=1
gmeter_display=classic
```

A comment at the end of a value line becomes part of the value, so comments must be on their own line.

## How it works

HaulETA Simple is a native plugin for the official **SCS Telemetry SDK**. The plugin only reads telemetry and never modifies the truck or the game state.

| Telemetry channel / event | Purpose |
| --- | --- |
| `truck.navigation.speed.limit` | Speed-limit sign |
| `truck.local.velocity.linear`, `truck.world.placement`, `frame_start` / `frame_end` | G-meter (`VehicleBodyAcceleration` computed from `VehicleBodyVelocity`, orientation, and physics timestamps, so that turning centripetal acceleration is included) |

The panel is rendered as a layered window, drawn with GDI into 32-bit bitmaps (anti-aliased signed-distance shapes, with per-pixel alpha applied through `UpdateLayeredWindow`).

## Credits & licenses

- **Built with an LLM**
- **SCS Telemetry SDK** © SCS Software – see `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`
- **Textures** – free CC0 assets from [ambientCG](https://ambientcg.com): Fabric004 (carbon weave) and Metal009 (brushed metal)
- **Fonts** – Bahnschrift / Segoe UI, installed with Windows and not bundled

Euro Truck Simulator 2 and American Truck Simulator are trademarks of SCS Software. This project is an unofficial fan project, not affiliated with or endorsed by SCS Software.

## Translations

The English, Russian, Turkish, German, and Polish translations were produced with an LLM. Corrections from native speakers are welcome via issues or pull requests.
