## rules

- Source code MUST NOT contain comments.

## Restricted C++17 subset

Write C++17 that compiles under `/std:c++17 /W4 /WX /permissive- /sdl /GR- /EHsc`: every warning fails the build, and neither exceptions nor RTTI are available. `Check-CppRules.ps1` enforces the lexical rules below; `Check-Comments.ps1` enforces the comment ban.

### Banned constructs

| Banned | Write instead |
|---|---|
| `new`, `delete`, `malloc`, `calloc`, `realloc`, `free` | automatic storage, `std::vector`, `std::string`, `std::optional` |
| `goto` | loops, early returns, `break` and `continue` |
| `using namespace` | explicit qualification, or a using-declaration for one name |
| `try`, `catch`, `throw` | `std::optional`, `bool`, or an error-code return |
| `dynamic_cast`, `typeid` | `static_cast`, a tagged union, or static dispatch |
| `reinterpret_cast` outside the boundary allow-list | `static_cast`, or an approved extension of the allow-list |
| `#define`, `#undef` outside the whitelist | `constexpr`, `inline` functions, templates |

`= delete` on deleted special members is permitted. Keywords inside comments, string literals and raw-string literals are inert.

### Macro whitelist

These seven directives are the only permitted `#define` and `#undef` lines:

```text
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define scs_telemetry_init scs_telemetry_init_sdk_declaration
#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#undef scs_telemetry_init
#undef scs_telemetry_shutdown
```

Match is by whitespace-normalised directive text, not by macro name. Add an entry only when the directive is unavoidable, and change the list in `Check-CppRules.ps1` together with the code that needs it.

### `reinterpret_cast` boundary allow-list

`reinterpret_cast` is permitted only inside `FontInstalled`, `FindGameWindowCallback` and `FindGameWindow`, which marshal pointers through the Win32 `LPARAM` channel. The list is `$castAllowList` in `Check-CppRules.ps1`; extend that list deliberately in the same change that adds a new boundary site. Every other function, including all domain, rendering and log-scanning code, must use `static_cast` or a typed interface.

### Scope and enforcement

`thirdparty\` is exempt from the comment and lexical rules; `build\` is skipped as generated output. Run the checkers directly when editing sources:

```powershell
.\Check-Comments.ps1
.\Check-CppRules.ps1
```

Both print `<path>:<line>: <finding>` and exit 1 on any finding. `Build.ps1`, `Test.ps1` and `Render-Docs.ps1` invoke both checkers before compiling and stop on the first failure; `Test.ps1` also runs `tests\CppRules.Tests.ps1`, which asserts the gate's exit codes and diagnostic lines against temporary fixtures.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues in `maxweight/HaulETA-Simple`; use the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default canonical vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: root `GLOSSARY.md` plus `docs/adr/`. See `docs/agents/domain.md`.
