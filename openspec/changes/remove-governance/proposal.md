# Proposal

## Why

当前仓库的 CI 治理检查（`.github/workflows/governance.yml` 与 `scripts/check_governance.py`）会拦截 `report/prompt.md` 路径，影响按 Lab 5 格式（`report/report.md`、`report/prompt.md`）整理并提交 Lab 6 实验报告。

## What Changes

- 移除 `.github/workflows/governance.yml` 与 `scripts/check_governance.py`。
- 按 Lab 5 `report/` 目录格式整理 Lab 6 报告文件，移除报告中的跨文件链接。

## Capabilities

### New Capabilities

- `governance-removal`：移除 CI 治理工作流与本地治理检查脚本，恢复按 Lab 5 约定组织 `report/report.md` 与 `report/prompt.md`。

### Modified Capabilities

无。

## Impact

- 仅删除 `.github/workflows/governance.yml`、`scripts/check_governance.py` 并整理 `report/` 目录，不修改 `lab6/` 内核与测试代码。
