## ADDED Requirements

### Requirement: Remove governance workflow and script

仓库 SHALL 移除 `.github/workflows/governance.yml` 与 `scripts/check_governance.py`，使 Pull Request 与 `report/prompt.md` 不再受 CI 治理脚本拦截。

#### Scenario: Governance files removed

- **WHEN** 检查仓库根目录与 `.github/workflows/`
- **THEN** `.github/workflows/governance.yml` 与 `scripts/check_governance.py` 均不存在
