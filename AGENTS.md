## rules

- Source code MUST NOT contain comments.
- Record non-obvious rationale (why, invariants, trade-offs) in a dedicated `Rationale` section of the commit message.
- C++ code MUST conform to the restricted C++17 subset; read `CODING_STANDARD.md` before writing or modifying C++ sources, build scripts, or lint rules.
- Verify changes with .\Build.ps1, .\Test.ps1, and .\Analyze.ps1 (plus .\Render-Docs.ps1 when rendering or docs assets change); .\Analyze.ps1 is excluded from the build entry points and MUST be run explicitly before handing off.
- `CHANGELOG.md` MUST ONLY be modified when the user explicitly requests a release.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues in `maxweight/HaulETA-Simple`; use the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default canonical vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: root `GLOSSARY.md` plus `docs/adr/`. See `docs/agents/domain.md`.
