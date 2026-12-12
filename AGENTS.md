## 规则

- 源代码不得包含注释。
- 非显然的取舍（原因、不变量、权衡）应记入提交信息中专设的 `Rationale` 段。
- C++ 代码应遵循受限的 C++17 子集；编写或修改 C++ 源码、构建脚本或 lint 规则之前，应先读 `CODING_STANDARD.md`。
- 改动应以 .\Build.ps1、.\Test.ps1 与 .\Analyze.ps1 验证（渲染或 docs 资源变动时另加 .\Render-Docs.ps1）；.\Analyze.ps1 不在构建入口之内，交接前应显式执行。
- `CHANGELOG.md` 仅在用户明确要求发版时可修改。

## Agent 技能

### 议题跟踪

议题与规格以 GitHub issue 的形式存于 `maxweight/HaulETA-Simple`；应使用 `gh` CLI。见 `docs/agents/issue-tracker.md`。

### 分诊标签

默认规范词表：`needs-triage`、`needs-info`、`ready-for-agent`、`ready-for-human`、`wontfix`。见 `docs/agents/triage-labels.md`。

### 领域文档

单上下文：根目录的 `GLOSSARY.md` 加 `docs/adr/`。见 `docs/agents/domain.md`。

## 双语文档

`README` 与 `CHANGELOG` 属配对文档，以三件套存在：中文主文件 `X.md`、英文副本 `X.en.md`、同名的一致性记录 `X.md.i18n.json`。中文主文件为准，英文副本由中文主文件译出。

改动任一侧之后，应同改另一侧并以 `.\Check-Docs.ps1 -Write` 重新记录。记录文件的差异即维护者的确认凭据：评审时读记录改动了哪些节，即可知道本次确认了哪些内容。

门禁通过只意味着记录与当前内容相符，不意味着译文正确。两侧是否说了同一件事，归评审判断。

工程治理文档不设英文副本，也不设一致性记录，包括 `AGENTS.md`、`CODING_STANDARD.md`、`GLOSSARY.md`、`docs/adr/` 与 `docs/agents/`。`Check-Docs.ps1` 不枚举此类文件，对其保持沉默。
