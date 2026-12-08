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

Requirements: **Visual Studio** with the *Desktop development with C++* workload. The SCS Telemetry SDK headers are included in `thirdparty\scs_sdk_include\`.

```powershell
.\Build.ps1
```

The output is `build\cmake\HaulETA.dll`. `Build.ps1` enters the Visual Studio DevShell through `Enter-DevShell.ps1`, then configures and builds the `default` CMake preset with the Ninja generator. The build targets `Gate.Comments` and `Gate.CppRules` run `Check-Comments.ps1` and `Check-CppRules.ps1` before any compilation, and the textures in `assets\` are compiled into the DLL as resources by `HaulETA.rc`.

Run the unit tests with:

```powershell
.\Test.ps1
```

`Test.ps1` compiles `tests\HaulETA.tests.cpp` with the `src\` modules and runs the doctest suite; a non-zero exit code indicates failure. The doctest header is vendored in `thirdparty\doctest\` and checked against a pinned SHA-256 digest before every run.

Regenerate documentation screenshots from the plugin renderer with:

```powershell
.\Render-Docs.ps1
```

Only if textures or panel dimensions change, regenerate the texture assets first:

```powershell
.\Prepare-Textures.ps1
```

### Strict compiler configuration

All three workflows compile with `/W4 /WX /permissive- /sdl /GR- /EHsc`: every compiler and analyzer warning fails the build, C++17 conformance and security checks are on, and RTTI is unavailable. `/analyze` runs the C++ Core Check engine, `EspXEngine.dll`, and the analysis rules come from a rule set file instead of the default selection. `CMakeLists.txt` and `CMakePresets.json` carry the plugin flags; `Invoke-MsvcBuild.ps1` carries them for the test and documentation workflows.

Windows SDK and STL headers are isolated with `/external:W0 /analyze:external-`, and the vendored directories are additionally marked with `/external:I`, so third-party header warnings neither appear in the output nor fail the build. `rulesets\HaulETA.ruleset` covers `HaulETA.cpp`, the `src\` modules, and `tools\Render-Docs.cpp`; `rulesets\HaulETA.tests.ruleset` covers `tests\HaulETA.tests.cpp`, includes the first rule set, and relaxes one further rule for doctest test registration. Both rule sets include `NativeRecommendedRules` and `CppCoreCheckRules`.

Thirteen Core Check rules are excluded, each because its suggested fix is structurally unavailable here rather than because the diagnostic is tolerated:

| Rules | Family | Reason for exclusion |
|---|---|---|
| `C26429`, `C26430`, `C26446`, `C26459`, `C26472`, `C26481`, `C26482`, `C26485`, `C26490`, `C26491` | GSL idioms: non-null contracts, span and bounds access, narrow casts, pointer casts | The suggested replacements come from the Guidelines Support Library, which is not vendored; the Win32 and SCS boundaries establish these contracts and the banned casts are enforced lexically instead. |
| `C26440`, `C26447`, `C26455` | `noexcept` adoption | The analyzer reports both functions that could be `noexcept` and existing `noexcept` functions whose STL allocations are considered throwing; resolving the pair needs a separate exception-safety design. |

The tests rule set additionally excludes `C26426` (global initializer): doctest's `TEST_CASE` macro registers a global object per test, and the analyzer attributes the third-party expansion to the invoking test file. The plugin build and the documentation renderer keep that rule enabled.
Native buffer-overrun and null-pointer checks (`C6001`, `C6385`, `C6386`) remain enabled through `NativeRecommendedRules`.

### Restricted C++ source rules

`Check-CppRules.ps1` is a lexical gate that scans project C++ sources with comments and literals stripped, so keywords inside comments, string literals and raw-string literals never match. The gate rejects `new`, `delete` (other than `= delete`), `malloc`, `calloc`, `realloc`, `free`, `goto`, `using namespace`, `try`, `catch`, `throw`, `dynamic_cast` and `typeid`; it permits only seven preprocessor directives (`WIN32_LEAN_AND_MEAN`, `NOMINMAX`, the two SCS telemetry declaration renames with their `#undef` lines, and `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`) and restricts `reinterpret_cast` to the Win32/SCS boundary functions `FontInstalled`, `FindGameWindowCallback` and `FindGameWindow`, listed in `$castAllowList` inside the gate. Findings print as `<path>:<line>: <message>` and exit 1. `Invoke-MsvcBuild.ps1` runs the gate and `Check-Comments.ps1` before compiling and fails immediately on any finding, and the `Gate.Comments` and `Gate.CppRules` CMake targets do the same for the plugin build; `Test.ps1` also runs `tests\CppRules.Tests.ps1`. Both checkers walk the repository recursively and skip `thirdparty\` and `build\`.

| Path | Content |
|---|---|
| `HaulETA.cpp` | SCS telemetry entry points and Win32 overlay host |
| `src\` | Plugin modules |
| `HaulETA.rc` | Texture resources |
| `Check-Comments.ps1` | Comment gate for project `.cpp`, `.h`, `.rc` and `.ps1` files |
| `Check-CppRules.ps1` | Lexical C++ rule gate and macro whitelist |
| `Scan-CppSource.ps1` | Shared comment and literal scanner, path and file enumeration helpers |
| `Invoke-MsvcBuild.ps1` | Shared Visual Studio discovery, source gates, resource compilation, and MSVC build pipeline for the test and documentation workflows |
| `Enter-DevShell.ps1` | Visual Studio discovery and DevShell entry shared by the CMake build workflows |
| `CMakeLists.txt` | CMake targets for the plugin DLL and the `Gate.Comments` and `Gate.CppRules` gates |
| `CMakePresets.json` | Configure and build presets for the Ninja generator, including flags, rule set, and per-target include and library lists |
| `tests\` | Doctest suite and the `CppRules.Tests.ps1` gate harness |
| `tools\` | Off-screen screenshot renderer (`Render-Docs.cpp`) |
| `assets\` | Pre-sized texture bitmaps |
| `textures_src\` | Source texture maps |
| `thirdparty\` | Vendored dependencies: SCS Telemetry SDK headers and doctest |
| `rulesets\` | MSVC static analysis rule sets |
| `docs\` | Documentation images and architecture decision records (`adr\`) |

## Credits & licenses

- **Built with an LLM.**
- **SCS Telemetry SDK** © SCS Software – see `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`.
- **Textures** – free CC0 materials from [ambientCG](https://ambientcg.com): Fabric004 (carbon weave), Metal009 (brushed metal), Plastic004 (frosted plastic diffuser).
- **Fonts** – Bahnschrift / Segoe UI, as installed with Windows (not bundled).

Euro Truck Simulator 2 and American Truck Simulator are trademarks of SCS Software. This is an unofficial fan project and is not affiliated with or endorsed by SCS Software.

## Translations

Translations into English, Russian, Turkish, German and Polish were made with an LLM. Corrections from native speakers are welcome via issues or pull requests.
