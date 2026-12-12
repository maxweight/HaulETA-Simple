# 议题跟踪：GitHub

本仓库的议题与规格以 GitHub issue 的形式存在。所有操作均应使用 `gh` CLI。

## 约定

- **创建议题**：`gh issue create --title "..." --body "..."`。多行正文用 heredoc。
- **读取议题**：`gh issue view <number> --json number,title,body,labels,comments`。
- **列出议题**：`gh issue list --state open --json number,title,body,labels,comments --jq '[.[] | {number, title, body, labels: [.labels[].name], comments: [.comments[].body]}]'`，并按需配合 `--label` 与 `--state` 过滤。
- **将议题设为某父议题的子议题**：`gh issue create --parent <parent> ...`，或事后 `gh issue edit <parent> --add-sub-issue <child>`（`gh` 2.94+）。更旧的 `gh`：`gh api --method POST repos/<owner>/<repo>/issues/<parent>/sub_issues -F sub_issue_id=<child-db-id>`，其中 `<child-db-id>` 为子议题的数字数据库 id，见下文**阻塞**。无子议题功能时，在子议题正文顶部写 `Part of #<parent>`。
- **阻塞**：GitHub 的**原生议题依赖**，即规范且界面可见的表示。以 `gh issue create --blocked-by <n>,<n> ...` 或 `gh issue edit <child> --add-blocked-by <blocker>`（`gh` 2.94+）添加边。更旧的 `gh`：`gh api --method POST repos/<owner>/<repo>/issues/<child>/dependencies/blocked_by -F issue_id=<blocker-db-id>`，其中 `<blocker-db-id>` 为阻塞者的数字**数据库 id**（`gh api repos/<owner>/<repo>/issues/<n> --jq .id`，_不是_ `#number` 或 `node_id`）。依赖功能不可用时，退化为在子议题正文顶部写 `Blocked by: #<n>, #<n>` 一行。所有阻塞者均关闭后，工单即解除阻塞。
- **统计未关闭的阻塞者**：`gh api repos/<owner>/<repo>/issues/<n> --jq .issue_dependencies_summary.blocked_by`。该字段仅计未关闭的阻塞者，为 0 表示可开工。`gh issue view <n> --json blockedBy` 也会列出已关闭的阻塞者，故应过滤：`--jq '[.blockedBy.nodes[] | select(.state == "OPEN")] | length'`。
- **评论议题**：`gh issue comment <number> --body "..."`
- **添加 / 移除标签**：`gh issue edit <number> --add-label "..."` / `--remove-label "..."`
- **关闭**：先以 `gh issue comment <number> --body "..."` 发布说明，再 `gh issue close <number>`。对已关闭的议题，`gh issue close --comment` 会丢弃评论，但仍以 0 退出。

仓库由 `git remote -v` 推断；在克隆内运行 `gh` 时会自动推断。

仅向用户自己的仓库提交议题。除非用户拥有 `mattpocock/skills`（这些技能的来源仓库），否则不得向其提交。在分支仓库中，`gh` 可能默认指向上游父仓库，因此在会话中首次执行 `gh issue create` 之前，应以 `gh repo view --json nameWithOwner` 核对目标；若非用户的仓库，应与用户确认。

## 拉取请求作为分诊面

**拉取请求作为需求面：否。** _（若本仓库将外部拉取请求视为功能请求，则改为 `yes`；`/triage` 读取该标志。）_

置为 `yes` 时，拉取请求与议题走同一套标签与状态，改用 `gh pr` 中的对应命令：

- **读取拉取请求**：`gh pr view <number>`，然后 `gh pr view <number> --comments`，再以 `gh pr diff <number>` 取差异。`--comments` 在非 TTY 环境下只打印评论，不打印正文。
- **列出待分诊的外部拉取请求**：`gh api --paginate 'repos/{owner}/{repo}/pulls?state=open' --jq '.[] | select(.author_association | IN("OWNER","MEMBER","COLLABORATOR") | not) | {number, title, author: .user.login, author_association, labels: [.labels[].name]}'`。
- **评论 / 加标签 / 关闭**：`gh pr comment`、`gh pr edit --add-label`/`--remove-label`、`gh pr close`。

GitHub 的议题与拉取请求共用同一编号空间，故裸 `#42` 可能指任一者：先以 `gh pr view 42` 解析，失败时退回 `gh issue view 42`。

## 技能要求「发布到议题跟踪器」时

创建一个 GitHub issue。

## 技能要求「取得相关工单」时

按上文**读取议题**所述读取。

## 寻路操作

供 `/wayfinder` 使用。**地图**为一个议题，其**子议题**即工单。

- **地图**：一个带 `wayfinder:map` 标签的议题，正文承载 Notes / Decisions-so-far / Fog 三段。`gh issue create --label wayfinder:map`。
- **子工单**：以 GitHub 子议题形式链接到地图的议题（见**将议题设为某父议题的子议题**）。未启用子议题时，把子工单加入地图正文的任务列表，并在子工单正文顶部写 `Part of #<map>`。标签：`wayfinder:<type>`（`research`/`prototype`/`grilling`/`task`）。认领后，工单指派给负责推进的开发者。
- **阻塞**：见约定中的**阻塞**。
- **前沿查询**：列出地图的未关闭子议题（`gh issue list --state open`，限定为地图的子议题 / 任务列表），剔除存在未关闭阻塞者（见**统计未关闭的阻塞者**，或 `Blocked by` 行中的未关闭议题）或有指派者的项；地图顺序中的第一项胜出。
- **认领**：`gh issue edit <n> --add-assignee @me`，即本会话的首次写入。
- **解决**：先 `gh issue comment <n> --body "<answer>"`，再 `gh issue close <n>`，然后把上下文指针（要点与链接）追加到地图的 Decisions-so-far。
