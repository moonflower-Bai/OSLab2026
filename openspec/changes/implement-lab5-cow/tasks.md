# Tasks

> 外部工具前提：`riscv64-unknown-elf-gcc` / `ld` / `objcopy`、`qemu-system-riscv64`、`make`、`python3`、`openspec`；若运行宿主/用户态独立测试（`tests/syscall/run.sh`、`tests/process-control/run.sh`）另需 `riscv64-linux-gnu-gcc` 与 `qemu-riscv64`。

## 1. 基线集成与回归

- [x] 1.1 核对当前分支、`lab-status.json` 与 `aa6607b` 祖先关系，快进当前分支到 `aa6607b`（`git merge --ff-only aa6607b`），并通过 `git rev-parse HEAD` 验证 HEAD 为 `aa6607b`。
- [x] 1.2 在 COW 改动前运行现有 Lab5 基线回归（`make -C lab5 grade`、`sh lab5/tests/userprocess/run.sh`、`sh lab5/tests/mmcopy/run.sh`），记录全部基线执行结果。

## 2. COW 内核实现

- [x] 2.1 在 `lab5/kern/mm/mmu.h` 中定义 `PTE_COW` 软件位，改造 `lab5/kern/mm/pmm.c` 中的 `copy_range()`（支持 `share=1` 只读 COW 映射、失败回滚与 `tlb_invalidate`）、修复 `exit_range()` 空页目录回收，并在 `lab5/kern/mm/vmm.c` 的 `dup_mmap()` 中启用 COW 共享；通过编译与静态检查验证。
- [x] 2.2 在 `lab5/kern/mm/vmm.h`、`lab5/kern/mm/vmm.c` 与 `lab5/kern/trap/trap.c` 中实现 `do_pgfault()` 与用户态 `CAUSE_STORE_PAGE_FAULT` 分发，支持共享页按需分配复制与 `page_ref == 1` 原地恢复写权限，并保持普通只读页、未映射页与 `CLONE_VM` 原有语义；通过编译验证。
- [x] 2.3 加固 `lab5/kern/mm/vmm.c` 的 `copy_to_user()`（锁内两阶段校验、跨页 COW 解除与二次 PTE 核验后写入），改造 `lab5/kern/process/proc.c` 的 `do_wait()` 通过 `copy_to_user()` 写回退出码并修复 `do_fork()` 进程数超限时的 `mm` 清理路径；通过编译验证。

## 3. 自动化测试与回归验证

- [x] 3.1 同步更新 `lab5/tests/mmcopy/test.c`（匹配 COW 共享契约）并为 `lab5/tests/syscall/test.c`、`lab5/tests/process-control/timer.c` 补充 `do_pgfault` 桩函数，运行 `sh lab5/tests/mmcopy/run.sh` 与 `sh lab5/tests/userprocess/run.sh` 验证通过。
- [x] 3.2 新增 QEMU 自动化 COW 测试套件 `lab5/tests/cow/`（含 `run.sh` 与 `test.c`）及用户态测试 `lab5/user/cowtest.c`，在 `qemu-system-riscv64` 中验证写入前物理页共享、父先写与子先写隔离、独占原地恢复 PPN 不变、重复 `fork`、真正只读页、未映射页、`CLONE_VM`、跨页 `copy_to_user`、分配失败、`exit`/`exec` 零泄漏回收以及 Dirty COW 防御性回归；运行 `sh lab5/tests/cow/run.sh` 与用户态 `cowtest` 验证全部通过。
- [x] 3.3 运行 `make -C lab5 grade`，确认所有既有 Lab5 评分项全部通过并记录每项实际结果。
- [x] 3.4 在 `lab5/tests/cow/test.c` 中新增 Dirty COW“缺陷路径复现 vs 修复实现拦截”对照模拟测试，在 QEMU 中运行 `sh lab5/tests/cow/run.sh` 实际复现无二次 PTE 校验/忽略 `PTE_COW` 导致的只读共享页篡改，并验证当前修复版 `do_pgfault` / `copy_to_user` 对同一攻击序列的拦截效果。

## 4. 中文设计报告与治理检查

- [x] 4.1 编写并完善中文设计报告 `lab5/cow-design-report.md`，涵盖代码入口、拆分为 `COW_Shared`/`COW_Exclusive` 的确定性有限状态自动机（FSM 五元组 + 状态图 + 状态转移矩阵表）、物理页引用计数变化、权限与 TLB 不变量、失败路径、Dirty COW 与 uCore 环境差异分析、缺陷复现 vs 修复拦截对照以及完整测试证据。
- [x] 4.2 运行 `openspec validate implement-lab5-cow --strict` 与 `python3 scripts/check_governance.py --self-test`，确认本次变更的规格、Prompt 证据、LF 行尾、章节范围与分支治理全部通过（注：仓库既有的两个历史文件 `openspec/changes/add-lab4-vmem-tests/prompt.md` 与 `report/prompt.md` 触发遗留告警，按规则不读取不修改）。
