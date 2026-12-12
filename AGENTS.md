## 规则

- 源代码不得含注释。
- 非显然的取舍（如原因、不变量、权衡）应记入提交信息中专设的 `Rationale` 段。
- C++ 代码应遵循受限的 C++17 子集；编写或修改 C++ 源码、构建脚本或 lint 规则之前，应先读 `CODING_STANDARD.md`。
- 改动应以 .\Build.ps1、.\Test.ps1 与 .\Analyze.ps1 验证（渲染或 docs 资源变动时另加 .\Render-Docs.ps1）；.\Analyze.ps1 不在构建入口之内，交付前应显式执行。
- `CHANGELOG.md` 仅发布版本时可修改

## Agent skills

### Issue tracker

Issues and specs live as GitHub issues in `maxweight/HaulETA-Simple`; use the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default canonical vocabulary: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: root `GLOSSARY.md` plus `docs/adr/`. See `docs/agents/domain.md`.

## 双语文档

`README` 与 `CHANGELOG` 属双语文档，囊括：中文主文件 `X.md`、英文副本 `X.en.md`、同名一致性记录 `X.md.i18n.json`。文档以中文主文件为准，英文副本由中文主文件译出。

改动任一侧之后，应同改另一侧并以 `.\Check-Docs.ps1 -Write` 重新记录。记录文件的差异即维护者的确认凭据：评审时读记录改动了哪些节，即可知道本次确认了哪些内容。

门禁通过只意味着记录与当前内容相符，不意味着译文正确。

工程治理文档不设双语，见 ADR-0003。
