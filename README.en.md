# HaulETA Simple

[English](README.en.md) | [简体中文](README.md)

> This English version is a translation of the Chinese original. The Chinese original is authoritative.

**A lightweight telemetry overlay plugin for Euro Truck Simulator 2 and American Truck Simulator.**

**Version 0.2.0** · see [CHANGELOG.md](CHANGELOG.md)

This repository (`maxweight/HaulETA-Simple`) is an independent, heavily customized fork of [Sosan992/HaulETA-Simple](https://github.com/Sosan992/HaulETA-Simple) and does not track upstream releases.

HaulETA Simple displays the current speed limit and the G-forces acting on the cab in one compact main panel. The panel supports dark and light themes, allows separating the G-meter into a separate card, and provides six languages.

![HaulETA Simple preview](docs/preview.png)

> Built with an **LLM** — the plugin's code, design, textures pipeline and documentation were created in collaboration with an LLM.

---

## Features

| | |
|---|---|
| **Speed limit** | Current speed limit from the GPS as a road-sign style speed limit badge. |
| **G-meter** | Displays cab lateral and longitudinal forces computed from `VehicleBodyVelocity`, orientation, and physics timestamps (including turning centripetal acceleration) in `Classic` (dial), `Compact`, or `Detailed` (bidirectional bars) mode, in `g` or `m/s²`. |
| **Themes** | *Dark (carbon)*: carbon fibre and brushed metal. *Light*: micro-dot card with soft shadow, violet accents, and a violet frame around the G-meter face. |
| **Separate G-meter** | Show the G-meter as a separate card anywhere on screen; the main panel shrinks to the speed limit column. |
| **Show / hide** | Show or hide the G-meter; the main panel adapts automatically. |
| **Units** | Speed limit in `km/h` or `mph`; acceleration in `g` or `m/s²`. |
| **Languages** | English (default), Magyar, Русский, Türkçe, Deutsch, Polski. |
| **TM Real Walk aware** | With the TM Real Walk plugin, the panels hide while walking outside the truck and return when sitting back inside. |
| **Smooth & light** | Anti-aliased drawing with per-pixel transparency; animations run only during active changes. |

## Requirements

- Windows 10 or 11, 64-bit
- Euro Truck Simulator 2 or American Truck Simulator (64-bit)

## Installation

1. Download [`bin/HaulETA.dll`](bin/HaulETA.dll) from this repository (or build from source using the instructions below).
2. Copy the DLL into the game's plugin folder, for example:
   ```text
   ...\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins\
   ```
   Create the `plugins` folder if absent. For ATS, use `American Truck Simulator\bin\win_x64\plugins\`.
3. Start the game. When SDK plugins are installed, confirm the startup SDK notice with OK.

> Only the single DLL is needed: all textures are embedded as resources. Keep only one HaulETA DLL in the `plugins` folder.

## Usage

The main panel appears when driving starts and hides while the game is paused or minimized.

| Hotkey | Action |
|---|---|
| **Ctrl+F11** | Moving mode: the panels show an accent-coloured rim and can be dragged with the mouse. Press again to lock and save positions. |
| **Ctrl+F12** | Open or close the settings window. |

### Settings window (Ctrl+F12)

A minimalist yellow-and-black window drawn directly by the plugin. Drag by the header; close with ×, **Done**, or Esc.

![HaulETA Simple settings](docs/settings.png)

- **Window transparency** of all panels (0–80%)
- **Background** – Dark (carbon) or Light
- **Language** – English, Magyar, Русский, Türkçe, Deutsch, Polski
- **Units** – Kilometres per hour · km/h, or Miles per hour · mph
- **Acceleration units** – `g` or `m/s²`
- **Show** – show or hide the G-meter
- **G-meter display** – `Classic`, `Compact`, or `Detailed`
- **Separate elements** – G-meter as a separate element
- **Preview** – live Main panel and G-meter preview in the selected theme, units, and display mode

Every panel stays clamped inside the game window. Settings are stored in `%LOCALAPPDATA%\HaulETA-Simple\settings.ini`:

```ini
; main panel position (set with Ctrl+F11)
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

Keep comments on their own lines — trailing comments on value lines become part of the value.

## How it works

HaulETA Simple is a native plugin for the official **SCS Telemetry SDK**. The plugin only reads telemetry and never modifies truck or game state.

| Telemetry channel / event | Used for |
|---|---|
| `truck.navigation.speed.limit` | Speed limit badge |
| `truck.local.velocity.linear`, `truck.world.placement`, `frame_start` / `frame_end` | G-meter (`VehicleBodyAcceleration` computed from `VehicleBodyVelocity`, orientation, and physics timestamps to include turning centripetal acceleration) |

The panels render as layered Windows windows with GDI into 32-bit bitmaps (anti-aliased signed-distance shapes and per-pixel alpha via `UpdateLayeredWindow`).

## Building from source

Requirements: **Visual Studio** with the *Desktop development with C++* workload (CMake and Ninja are included and resolved automatically). The SCS Telemetry SDK headers are included in `thirdparty\scs_sdk_include\`.

| Entry point | What it does |
| --- | --- |
| `.\Build.ps1` | Configures preset `default` and builds the plugin DLL (`build\cmake\HaulETA.dll`). |
| `.\Test.ps1` | Verifies the vendored doctest checksum, runs source gates, and executes `build\cmake\HaulETA.tests.exe` via CTest. |
| `.\Render-Docs.ps1` | Builds `build\cmake\Render-Docs.exe` and regenerates `docs\preview.png` and `docs\settings.png`. |
| `.\Analyze.ps1` | Runs MSVC `/analyze` static analysis across all plugin and test translation units. |

```powershell
.\Build.ps1
.\Test.ps1
```

All compiler and linker outputs are placed under `build\cmake\`. `Build.ps1` compiles the textures in `assets\` into the DLL as resources; if textures or panel dimensions change, regenerate them first with:

```powershell
.\Prepare-Textures.ps1
```

### Static analysis

Static analysis is decoupled from `Build.ps1`, `Test.ps1`, and `Render-Docs.ps1` to keep local iteration fast. Run it explicitly before submitting changes:

```powershell
.\Analyze.ps1
```

## Credits & licenses

- **Built with an LLM.**
- **SCS Telemetry SDK** © SCS Software – see `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`.
- **Textures** – free CC0 materials from [ambientCG](https://ambientcg.com): Fabric004 (carbon weave) and Metal009 (brushed metal).
- **Fonts** – Bahnschrift / Segoe UI, as installed with Windows (not bundled).

Euro Truck Simulator 2 and American Truck Simulator are trademarks of SCS Software. This is an unofficial fan project and is not affiliated with or endorsed by SCS Software.

## Translations

Translations into English, Russian, Turkish, German and Polish were made with an LLM. Corrections from native speakers are welcome via issues or pull requests.
