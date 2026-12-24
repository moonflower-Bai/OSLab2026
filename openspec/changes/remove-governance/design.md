# Design

## Context

`origin/Lab5` 的 `report/` 目录采用 `report/report.md`、`report/prompt.md` 与 Challenge 设计报告的平铺结构，且最终提交移除了治理工作流与脚本。

## Goals / Non-Goals

- Goals：移除 `.github/workflows/governance.yml` 和 `scripts/check_governance.py`，并按 Lab 5 格式整理 `report/` 下的 Lab 6 报告与提示词设计文件。
- Non-Goals：不修改 `lab6/` 实验代码与评分脚本。

## Decisions

- 删除 `.github/workflows/governance.yml` 与 `scripts/check_governance.py`。
- 将 `report/lab6-prompt-design.md` 合并/重命名为 `report/prompt.md`，移除 `report/report.md` 与 `report/prompt.md` 中的跨文件链接，并清理已合并入主报告的模块分报告与 Lab 5 遗留文件。
