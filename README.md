# HaulETA Simple

**A lightweight telemetry overlay plugin for Euro Truck Simulator 2 and American Truck Simulator.**

**Version 0.2.0** · see [CHANGELOG.md](CHANGELOG.md)

This repository (`maxweight/HaulETA-Simple`) is an independent, heavily customized fork of [Sosan992/HaulETA-Simple](https://github.com/Sosan992/HaulETA-Simple) and does not track upstream releases.

HaulETA Simple displays the current speed limit and the G-forces acting on the cab in one compact main panel. The panel edge reacts to headlights and indicators with a back-lit edge glow, supports dark and light themes, allows separating the G-meter into a separate card, and provides six languages.

![HaulETA Simple preview](docs/preview.png)

> Built with an **LLM** — the plugin's code, design, textures pipeline and documentation were created in collaboration with an LLM.

---

## Features

| | |
|---|---|
| **Speed limit** | Current speed limit from the GPS as a road-sign style speed limit badge. |
| **G-meter** | Displays cab lateral and longitudinal forces computed from `VehicleBodyVelocity`, orientation, and physics timestamps (including turning centripetal acceleration) in `Classic` (dial), `Compact`, or `Detailed` (bidirectional bars) mode, in `g` or `m/s²`. |
| **Headlight edge glow** | The panel edge glows faint white with parking lights, brighter white with low beam, and blue with high beam. |
| **Indicator edge glow** | The left or right side of the panel pulses amber in step with the indicator (both sides for hazard lights). |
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
| `truck.light.parking`, `truck.light.beam.low`, `truck.light.beam.high` | Headlight edge glow |
| `truck.light.lblinker`, `truck.light.rblinker` | Indicator edge glow |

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

### Strict compiler configuration

Every target compiles with `/W4 /WX /permissive- /sdl /GR- /EHsc` against the static C runtime, with Windows SDK, STL, and vendored headers isolated via `/external:W0` and `/external:I`. All compiler flags, analyzer flags, rule set paths, and target dependencies are centralized in `CMakePresets.json` and enforced by `CMakeLists.txt`.

Static analysis adds `/analyze /analyze:plugin EspXEngine.dll /analyze:external-` using `rulesets\HaulETA.ruleset` for plugin and renderer sources (`rulesets\HaulETA.tests.ruleset` for unit tests). Both rule sets include `NativeRecommendedRules` and `CppCoreCheckRules`.

Thirteen Core Check rules are excluded because their suggested fixes are structurally unavailable here:

| Excluded rules | Category | Reason |
| --- | --- | --- |
| `C26429`, `C26430`, `C26446`, `C26459`, `C26472`, `C26481`, `C26482`, `C26485`, `C26490`, `C26491` | GSL idioms | Guidelines Support Library is not vendored; Win32/SCS boundaries establish these contracts and banned casts are enforced lexically. |
| `C26440`, `C26447`, `C26455` | `noexcept` adoption | Conflicts between functions that could be `noexcept` and existing `noexcept` functions calling throwing STL allocations. |

The test rule set additionally excludes `C26426` (global initializer) due to doctest's `TEST_CASE` macro expansion. Native buffer-overrun and null-pointer checks (`C6001`, `C6385`, `C6386`) remain enabled.

### Restricted C++ source rules

`Check-CppRules.ps1` is a lexical gate that scans project C++ sources with comments and literals stripped, so keywords inside comments, string literals and raw-string literals never match. The gate rejects `new`, `delete` (other than `= delete`), `malloc`, `calloc`, `realloc`, `free`, `goto`, `using namespace`, `try`, `catch`, `throw`, `dynamic_cast` and `typeid`; it permits only seven preprocessor directives (`WIN32_LEAN_AND_MEAN`, `NOMINMAX`, the two SCS telemetry declaration renames with their `#undef` lines, and `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`) and restricts `reinterpret_cast` to the Win32/SCS boundary functions `FontInstalled`, `FindGameWindowCallback` and `FindGameWindow`, listed in `$castAllowList` inside the gate. Findings print as `<path>:<line>: <message>` and exit 1. The `Gate.Comments` and `Gate.CppRules` CMake targets run both checkers, and every compilation target depends on both, so a finding aborts the build before an object file is written; `Test.ps1` also runs `tests\CppRules.Tests.ps1`. Both checkers walk the repository recursively and skip `thirdparty\` and `build\`.

### Repository layout

| Path | Content |
| --- | --- |
| `HaulETA.cpp` | SCS telemetry entry points and Win32 overlay host |
| `src\` | Plugin modules |
| `HaulETA.rc` | Texture resources |
| `CMakeLists.txt` | CMake targets, analysis targets, and source gate dependencies |
| `CMakePresets.json` | Configure, build, and test presets with centralized compiler and analyzer flags |
| `Enter-DevShell.ps1` | Visual Studio DevShell initialization and shared build helpers |
| `Build.ps1` | Builds the plugin DLL |
| `Test.ps1` | Builds and runs the doctest suite via CTest |
| `Render-Docs.ps1` | Builds the renderer and regenerates documentation screenshots |
| `Analyze.ps1` | Runs static analysis across plugin and test targets |
| `Check-Comments.ps1` | Comment gate for project `.cpp`, `.h`, `.rc`, and `.ps1` files |
| `Check-CppRules.ps1` | Lexical C++ rule gate and macro whitelist |
| `Scan-CppSource.ps1` | Shared comment and literal scanner helpers |
| `Prepare-Textures.ps1` | Regenerates texture bitmaps from `textures_src\` |
| `tests\` | Doctest suite split by plugin module, shared test fixtures, and `CppRules.Tests.ps1` |
| `tools\` | Off-screen screenshot renderer (`Render-Docs.cpp`) |
| `bin\` | Built plugin DLL distributed with the repository |
| `assets\` | Pre-sized texture bitmaps |
| `textures_src\` | Source texture maps |
| `thirdparty\` | Vendored dependencies (SCS Telemetry SDK headers and doctest) |
| `rulesets\` | MSVC static analysis rule sets |
| `docs\` | Documentation images, ADRs (`adr\`), and agent notes (`agents\`) |

## Credits & licenses

- **Built with an LLM.**
- **SCS Telemetry SDK** © SCS Software – see `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`.
- **Textures** – free CC0 materials from [ambientCG](https://ambientcg.com): Fabric004 (carbon weave), Metal009 (brushed metal), Plastic004 (frosted plastic diffuser).
- **Fonts** – Bahnschrift / Segoe UI, as installed with Windows (not bundled).

Euro Truck Simulator 2 and American Truck Simulator are trademarks of SCS Software. This is an unofficial fan project and is not affiliated with or endorsed by SCS Software.

## Translations

Translations into English, Russian, Turkish, German and Polish were made with an LLM. Corrections from native speakers are welcome via issues or pull requests.
