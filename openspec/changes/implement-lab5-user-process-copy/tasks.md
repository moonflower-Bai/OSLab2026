# Tasks

## 1. 测试与实现

- [x] 1.1 新增 `lab5/tests/mmcopy/` 独立测试，覆盖 `copy_range()`、`dup_mmap()`、普通 fork 和 `CLONE_VM` 路径。
- [x] 1.2 实现 `copy_range()`，验证页内容、权限、目标映射和失败清理。
- [x] 1.3 实现 `dup_mmap()`，验证 VMA 区间、顺序、权限和按页复制。
- [x] 1.4 实现 `copy_mm()` 的普通复制、`CLONE_VM` 共享和失败回滚，并核对 `do_fork()` 集成。

## 2. 验证与交付

- [x] 2.1 运行 `sh lab5/tests/mmcopy/run.sh`，记录实际输出。
- [x] 2.2 编译本次涉及的 Lab5 目标文件，记录完整构建在未实现模块上的实际阻塞。
- [x] 2.3 运行 `openspec validate implement-lab5-user-process-copy --strict`。
- [x] 2.4 运行 `git diff --check` 和 `scripts/check_governance.py`，区分基线问题与本次问题。
- [x] 2.5 按逻辑阶段分多次 commit；不 push、不 archive，等待用户后续操作。
