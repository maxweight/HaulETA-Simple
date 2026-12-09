# C++17 Coding Standard

## Compiler and static analysis baseline

All project C++ targets (`HaulETA.cpp`, the `src\` modules, the `tests\` translation units, and `tools\Render-Docs.cpp`) compile against the static C runtime with:

- `/std:c++17 /W4 /WX /permissive- /sdl /GR- /EHsc`
- `/external:W0` with `/external:I` isolating `thirdparty\`

The static analysis targets (`Analyze.Plugin` and `Analyze.Tests`) additionally apply:

- `/analyze /analyze:plugin EspXEngine.dll /analyze:external-`
- `/analyze:ruleset` pointing at `rulesets\HaulETA.ruleset` for non-test translation units, or `rulesets\HaulETA.tests.ruleset` for test translation units

All compiler and analyzer warnings are treated as errors. RTTI is disabled (`/GR-`). Compiler flags, analyzer flags, and rule set paths are centralized in `CMakePresets.json`.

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
- The `Gate.Comments` and `Gate.CppRules` CMake targets run both gates before any compilation target builds, aborting on any violation.
- `Test.ps1` additionally executes `tests\CppRules.Tests.ps1`.
- Static analysis runs separately via `Analyze.ps1` (`rulesets\HaulETA.ruleset` for non-test units; `rulesets\HaulETA.tests.ruleset` for tests). Because `Build.ps1`, `Test.ps1`, and `Render-Docs.ps1` do not run the analyzer, contributors MUST run `Analyze.ps1` before handing off a change.

<!-- RFC 2119 / RFC 8174 Conformance Clause -->
The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED", "NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14 [RFC2119] [RFC8174] when, and only when, they appear in all capitals.

## Module seam and test quality rules

### 1. Module seams and visibility
- Helper types, sub-state machines, and internal functions called by only one implementation file MUST remain private to that implementation and MUST NOT be exposed in public headers.
- Public headers MUST NOT export internal constants, layout geometry, hit-test bounds, or low-level primitives solely for test fixtures; tests MUST cross the same public seam as production callers.

### 2. Behavioral assertions and implementation decoupling
- Tests MUST assert observable behavior and invariants (state transitions, direction, sign, monotonicity, convergence, or relative proportions).
- Tests MUST NOT duplicate internal formulas, hardcode internal magic numbers or private coordinates, or couple assertions to internal registration order or log-line indices.

### 3. Assertion validity and falsifiable fixtures
- Assertions MUST NOT use the function under test to compute both expected and actual values (e.g., `f(x) == f(y)`), MUST NOT assert compile-time constant identities, and SHOULD NOT use bare `!=` checks in place of asserting the resulting state or properties.
- Test doubles and fixtures MUST fail immediately when required preconditions (such as expected channel registrations) are missing or setup writes fail, and MUST NOT silently skip and allow negative-path assertions to pass vacuously.

### 4. Test deduplication
- Each behavioral contract SHOULD have a single representative test case; tests MUST NOT duplicate equivalent scenarios by varying unrelated inputs or weakening preconditions.
