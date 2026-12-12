# 领域文档

工程类技能在探索代码库时应如何使用本仓库的领域文档。

## 探索之前，先读这些

- 仓库根目录的 **`GLOSSARY.md`**，或
- 仓库根目录的 **`GLOSSARY-MAP.md`**：若存在，该文件指向每个上下文各自的 `GLOSSARY.md`。读其中与主题相关的每一份。
- **`docs/adr/`**：读取涉及你即将着手的领域的 ADR。多上下文仓库中还应检查 `src/<context>/docs/adr/` 下按上下文划分的决策。

上述文件若不存在，**静默继续**。不要指出其缺失，也不要建议预先创建。`/domain-modeling` 技能（经 `/grill-with-docs` 与 `/improve-codebase-architecture` 到达）在术语或决策真正定案时才按需创建它们。

## 文件结构

单上下文仓库（大多数仓库）：

```
/
├── GLOSSARY.md
├── docs/adr/
│   ├── 0001-event-sourced-orders.md
│   └── 0002-postgres-for-write-model.md
└── src/
```

多上下文仓库，即根目录存在 `GLOSSARY-MAP.md` 的仓库：

```
/
├── GLOSSARY-MAP.md
├── docs/adr/                          ← system-wide decisions
└── src/
    ├── ordering/
    │   ├── GLOSSARY.md
    │   └── docs/adr/                  ← context-specific decisions
    └── billing/
        ├── GLOSSARY.md
        └── docs/adr/
```

## 使用术语表的词汇

输出中命名领域概念时（在议题标题、重构提案、假设或测试名中），应使用 `GLOSSARY.md` 所定义的术语，不得漂移到术语表明确避免的同义词。

所需概念尚未出现在术语表中，是一个信号：要么你在创造项目不使用的说法（重新考虑），要么确实存在缺口（记为 `/domain-modeling` 的输入）。

## 标出 ADR 冲突

输出与既有 ADR 相矛盾时，应显式提出，而非静默覆盖：

> _与 ADR-0007（事件溯源订单）相矛盾，但值得重新讨论，因为……_
