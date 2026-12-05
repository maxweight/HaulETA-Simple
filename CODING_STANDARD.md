# C++17 Coding Standard

## Compiler and static analysis baseline

All project C++ targets (`HaulETA.cpp`, `tests\HaulETA.tests.cpp`, and `tools\Render-Docs.cpp`) compile with:

- `/std:c++17 /W4 /WX /permissive- /sdl /GR- /EHsc`
- `/analyze /analyze:plugin EspXEngine.dll` with `rulesets\HaulETA.ruleset` (or `rulesets\HaulETA.tests.ruleset` for unit tests)
- `/external:W0 /analyze:external-` with `/external:I` isolating `thirdparty\`

All compiler and analyzer warnings are treated as errors. RTTI is disabled (`/GR-`). The flags live in `Invoke-MsvcBuild.ps1`; `Build.ps1`, `Test.ps1` and `Render-Docs.ps1` declare only their sources, rule set, extra external includes, extra libraries, the DLL switch, import library and output path.

## Language subset rules

| Prohibited construct | Required alternative |
|---|---|
| `new`, `delete` (except `= delete`), `malloc`, `calloc`, `realloc`, `free` | Automatic storage, `std::vector`, `std::string`, `std::optional` |
| `goto` | Loops, early returns, `break`, `continue` |
| `using namespace` | Explicit namespace qualification, or single-symbol `using` declarations |
| `try`, `catch`, `throw` | `std::optional`, `bool`, or explicit status/error-code returns |
| `dynamic_cast`, `typeid` | `static_cast`, tagged unions, or static dispatch |
| `reinterpret_cast` outside boundary allow-list | `static_cast` or a typed interface |
| `#define`, `#undef` outside whitelist | `constexpr`, `inline` functions, templates |
| Source comments (`//`, `/* ... */`) | Self-documenting identifiers and types |

Keywords inside string literals and raw-string literals are ignored by the lexical scanner.

## Preprocessor whitelist

Only the following seven whitespace-normalized directives are permitted in project C++ sources:

```text
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define scs_telemetry_init scs_telemetry_init_sdk_declaration
#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#undef scs_telemetry_init
#undef scs_telemetry_shutdown
```

Any new unavoidable directive must be added to `$macroWhitelist` in `Check-CppRules.ps1`.

## Win32/SCS boundary allow-list

`reinterpret_cast` is permitted only inside functions listed in `$castAllowList` in `Check-CppRules.ps1` for Win32 `LPARAM` pointer marshalling:

- `FontInstalled`
- `FindGameWindowCallback`
- `FindGameWindow`

## Enforcement and verification

- `thirdparty\` is exempt from comment and lexical gates; `build\` is excluded as generated output.
- `Check-Comments.ps1` and `Check-CppRules.ps1` print `<path>:<line>: <finding>` and exit `1` on any violation.
- `Invoke-MsvcBuild` runs both gates before compiling and aborts on failure, so every target that compiles through it is gated.
- `Test.ps1` additionally executes `tests\CppRules.Tests.ps1`.
