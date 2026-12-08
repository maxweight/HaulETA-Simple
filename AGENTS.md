## rules

- Source code MUST NOT contain comments.
- Record non-obvious rationale (why, invariants, trade-offs) in a dedicated `Rationale` section of the commit message.
- C++ code MUST conform to the restricted C++17 subset; read `CODING_STANDARD.md` before writing or modifying C++ sources, build scripts, or lint rules.
- Verify changes with `.\Build.ps1` and `.\Test.ps1` (and `.\Render-Docs.ps1` when rendering or documentation assets change).
- Verify a change under static analysis with `.\Analyze.ps1`. Analysis is a separate, deliberate step and is not part of the compilation entry points, so it MUST be run explicitly before handing off.

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues in `maxweight/HaulETA-Simple`; use the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default canonical vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: root `GLOSSARY.md` plus `docs/adr/`. See `docs/agents/domain.md`.
