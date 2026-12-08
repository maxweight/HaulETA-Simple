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

Requirements: **Visual Studio** with the *Desktop development with C++* workload. CMake and Ninja ship inside that installation and are resolved from it, so neither needs a separate install. The SCS Telemetry SDK headers are included in `thirdparty\scs_sdk_include\`.

Four PowerShell scripts are the entry points. Each one dots `Enter-DevShell.ps1`, which locates the Visual Studio installation with `vswhere.exe`, imports the `Microsoft.VisualStudio.DevShell` module, enters the x64 developer shell with `-SkipAutomaticLocation` so the caller's working directory survives, and exports the `cmake.exe`, `ctest.exe`, and `ninja.exe` paths it found, together with the repository root, the binary directory, and the configure, build, and process helpers the entry points share. The project scripts invoke no `cmd.exe`, and the `cmd.exe` invocation the removed build driver performed is gone. A command shell remains at two points outside the project scripts: the DevShell module itself runs `VsDevCmd.bat` through `cmd.exe`, and CMake's Ninja generator wraps each custom command in `cmd.exe /C`.

| Entry point | What it does |
|---|---|
| `.\Build.ps1` | Configures preset `default` and builds target `HaulETA`, the plugin DLL. |
| `.\Test.ps1` | Verifies the vendored doctest header digest, runs the gate harness, builds target `HaulETA.Tests`, and runs the suite through CTest. |
| `.\Render-Docs.ps1` | Builds target `Render-Docs` and regenerates `docs\preview.png` and `docs\settings.png`. |
| `.\Analyze.ps1` | Builds target `Analyze`, the two static analysis object libraries. |

```powershell
.\Build.ps1
.\Test.ps1
```

The output is `build\cmake\HaulETA.dll`, with `build\cmake\HaulETA.lib` as the import library. The test executable is `build\cmake\HaulETA.tests.exe` and the renderer is `build\cmake\Render-Docs.exe`. Every compiler and linker output stays under `build\`, which is not tracked. The documentation step is the one writer outside that tree: `Render-Docs.ps1` rewrites the tracked files `docs\preview.png` and `docs\settings.png`.

The six plugin modules under `src\` compile once for the default consumers into the `HaulETA.Modules` object library. The plugin DLL, the test executable, and the documentation renderer each link that library rather than recompiling the modules, so a `Build.ps1` followed by `Test.ps1` on an unchanged tree compiles nothing the earlier run already produced. The analysis step deliberately compiles every translation unit a second time under the analyser, the six modules included in `Analyze.Plugin`; that second compile is the cost the separation buys. The `Gate.Comments` and `Gate.CppRules` targets run `Check-Comments.ps1` and `Check-CppRules.ps1` and every compilation target depends on both, so a violating source fails before it produces an object file. The textures in `assets\` are compiled into the DLL as resources by `HaulETA.rc`. `Build.ps1` requires them to be present and points at `Prepare-Textures.ps1` when they are not.

`Test.ps1` exits non-zero when CTest reports a failing case, and names the suite executable and the exit code CTest reported; the suite timeout of 120 s is a CTest test property. The doctest header is vendored in `thirdparty\doctest\` and checked against a pinned SHA-256 digest before every run. The gate harness `tests\CppRules.Tests.ps1` runs ahead of the suite, so a gate regression fails the test run.

Regenerate documentation screenshots with:

```powershell
.\Render-Docs.ps1
```

Only if textures or panel dimensions change, regenerate the texture assets first:

```powershell
.\Prepare-Textures.ps1
```

### Static analysis

Analysis is a separate, explicit step. `Build.ps1`, `Test.ps1`, and `Render-Docs.ps1` do not run the analyser, so the routine edit-compile-test cycle pays neither the path-sensitive traversal nor the analysis portion of a compile.

```powershell
.\Analyze.ps1
```

`Analyze.ps1` builds the `Analyze` aggregate target, which pulls in two object libraries. `Analyze.Plugin` analyses every non-test translation unit — `HaulETA.cpp`, the six `src\` modules, and `tools\Render-Docs.cpp` — under the stricter rule set. `Analyze.Tests` analyses the test translation units under the relaxed rule set. The plugin modules are analysed only in `Analyze.Plugin`: the relaxed rule set includes the stricter one and removes a single rule they already satisfy, so analysing them twice would add cost and no coverage.

Analysis is slower than compilation and is the expensive part of a full verification cycle. Run it before handing off a change, not between every edit. A local iteration that skips it can still produce a warning-free build, because warnings-as-errors covers the compiler and not the analyser; the analyser's findings appear only when the analysis targets build.

### Strict compiler configuration

Every target compiles with `/W4 /WX /permissive- /sdl /GR- /EHsc`: every compiler warning fails the build, C++17 conformance and security checks are on, and RTTI is unavailable. Windows SDK and STL headers are isolated with `/external:W0`, and the vendored directories are additionally marked with `/external:I`, so third-party header warnings neither appear in the output nor fail the build. The DLL links the static C runtime, so it needs no Visual C++ redistributable.

The analysis targets add `/analyze /analyze:plugin EspXEngine.dll /analyze:external-` and select their rules with `/analyze:ruleset`. `rulesets\HaulETA.ruleset` covers `HaulETA.cpp`, the `src\` modules, and `tools\Render-Docs.cpp`; `rulesets\HaulETA.tests.ruleset` covers the test translation units, includes the first rule set, and relaxes one further rule for doctest test registration. Both rule sets include `NativeRecommendedRules` and `CppCoreCheckRules`.

`CMakePresets.json` is the single home of the flag, rule-set, include, and library data: the shared compiler flag list, the analyser flags, both rule set paths, the external include lists, and the per-target include and library lists. `CMakeLists.txt` holds the target graph, the analysis target definitions, and the gate wiring, and it refuses to configure when any of those preset variables is undefined, naming the preset as the way to configure. A plain `cmake` configure without the presets therefore fails immediately instead of building with missing flags. `Enter-DevShell.ps1` supplies the toolchain those presets run against and the helpers the entry points share. Changing a flag or a rule set path is therefore a change to the preset.

Thirteen Core Check rules are excluded, each because its suggested fix is structurally unavailable here rather than because the diagnostic is tolerated:

| Rules | Family | Reason for exclusion |
|---|---|---|
| `C26429`, `C26430`, `C26446`, `C26459`, `C26472`, `C26481`, `C26482`, `C26485`, `C26490`, `C26491` | GSL idioms: non-null contracts, span and bounds access, narrow casts, pointer casts | The suggested replacements come from the Guidelines Support Library, which is not vendored; the Win32 and SCS boundaries establish these contracts and the banned casts are enforced lexically instead. |
| `C26440`, `C26447`, `C26455` | `noexcept` adoption | The analyzer reports both functions that could be `noexcept` and existing `noexcept` functions whose STL allocations are considered throwing; resolving the pair needs a separate exception-safety design. |

The tests rule set additionally excludes `C26426` (global initializer): doctest's `TEST_CASE` macro registers a global object per test, and the analyzer attributes the third-party expansion to the invoking test file. `Analyze.Plugin`, which covers the plugin and the documentation renderer, keeps that rule enabled.

Native buffer-overrun and null-pointer checks (`C6001`, `C6385`, `C6386`) remain enabled through `NativeRecommendedRules`.

### Restricted C++ source rules

`Check-CppRules.ps1` is a lexical gate that scans project C++ sources with comments and literals stripped, so keywords inside comments, string literals and raw-string literals never match. The gate rejects `new`, `delete` (other than `= delete`), `malloc`, `calloc`, `realloc`, `free`, `goto`, `using namespace`, `try`, `catch`, `throw`, `dynamic_cast` and `typeid`; it permits only seven preprocessor directives (`WIN32_LEAN_AND_MEAN`, `NOMINMAX`, the two SCS telemetry declaration renames with their `#undef` lines, and `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`) and restricts `reinterpret_cast` to the Win32/SCS boundary functions `FontInstalled`, `FindGameWindowCallback` and `FindGameWindow`, listed in `$castAllowList` inside the gate. Findings print as `<path>:<line>: <message>` and exit 1. The `Gate.Comments` and `Gate.CppRules` CMake targets run both checkers, and every compilation target depends on both, so a finding aborts the build before an object file is written; `Test.ps1` also runs `tests\CppRules.Tests.ps1`. Both checkers walk the repository recursively and skip `thirdparty\` and `build\`.

### Repository layout

| Path | Content |
|---|---|
| `HaulETA.cpp` | SCS telemetry entry points and Win32 overlay host |
| `src\` | Plugin modules |
| `HaulETA.rc` | Texture resources |
| `CMakeLists.txt` | Target graph, analysis targets, gate wiring, and the refusal to configure without the preset variables |
| `CMakePresets.json` | Configure, build, and test presets: binary directory, shared compiler flag list, analyser flags, rule set paths, include and library lists |
| `Enter-DevShell.ps1` | Visual Studio discovery, DevShell entry, CMake, CTest, and Ninja resolution, and the process and build helpers used by all four entry points |
| `Build.ps1` | Builds the plugin DLL |
| `Test.ps1` | Builds and runs the doctest suite through CTest |
| `Render-Docs.ps1` | Builds the renderer and regenerates the documentation screenshots |
| `Analyze.ps1` | Builds the two static analysis object libraries |
| `Check-Comments.ps1` | Comment gate for project `.cpp`, `.h`, `.rc` and `.ps1` files |
| `Check-CppRules.ps1` | Lexical C++ rule gate and macro whitelist |
| `Scan-CppSource.ps1` | Shared comment and literal scanner, path and file enumeration helpers |
| `Prepare-Textures.ps1` | Regenerates the texture bitmaps from `textures_src\` |
| `tests\` | Doctest suite split by plugin module, its shared fixtures header, and the `CppRules.Tests.ps1` gate harness |
| `tools\` | Off-screen screenshot renderer (`Render-Docs.cpp`) |
| `bin\` | The built plugin DLL distributed with the repository |
| `assets\` | Pre-sized texture bitmaps |
| `textures_src\` | Source texture maps |
| `thirdparty\` | Vendored dependencies: SCS Telemetry SDK headers and doctest |
| `rulesets\` | MSVC static analysis rule sets |
| `docs\` | Documentation images, architecture decision records (`adr\`), and agent notes (`agents\`) |

## Credits & licenses

- **Built with an LLM.**
- **SCS Telemetry SDK** © SCS Software – see `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`.
- **Textures** – free CC0 materials from [ambientCG](https://ambientcg.com): Fabric004 (carbon weave), Metal009 (brushed metal), Plastic004 (frosted plastic diffuser).
- **Fonts** – Bahnschrift / Segoe UI, as installed with Windows (not bundled).

Euro Truck Simulator 2 and American Truck Simulator are trademarks of SCS Software. This is an unofficial fan project and is not affiliated with or endorsed by SCS Software.

## Translations

Translations into English, Russian, Turkish, German and Polish were made with an LLM. Corrections from native speakers are welcome via issues or pull requests.
