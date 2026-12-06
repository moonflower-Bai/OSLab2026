# Proposal

## Why

当前 uCore Lab5 基线（`aa6607b`）在普通用户进程 `fork()` 时对每个有效用户页都执行立即分配与整页拷贝，既造成不必要的物理内存开销，也未能利用 RISC-V Sv39 页表权限机制推迟私有页复制。为了在已完成 Lab5 基础题（用户进程启动、地址空间复制、系统调用分发和进程控制）之上完成扩展挑战，需要将普通 `fork()` 的用户数据页复制改造为写时复制（Copy-On-Write, COW），并在用户态缺页写入、内核 `copy_to_user()` 代写、资源回收与异常/分配失败路径上保持严格的隔离性与内存安全。

## What Changes

- 集成 Lab5 基础题基线提交 `aa6607b`（`origin/Dev/Lab5/hews/process-control`）到当前分支，并记录改造前的基线回归结果。
- 在 `lab5/` 中引入 Sv39 页表软件位 `PTE_COW`，将普通用户进程 `fork()`（非 `CLONE_VM`）的 `dup_mmap` / `copy_range` 改为只读共享映射并维护物理页引用计数与 TLB 一致性。
- 实现 `do_pgfault` 写缺页处理与 `exception_handler` 对用户态 `CAUSE_STORE_PAGE_FAULT` 的分发：共享引用大于 1 时分配并复制私有可写页，仅剩当前映射（`page_ref == 1`）时原地恢复写权限；对真正只读页、未映射页和内核地址继续拒绝。
- 加固 `copy_to_user()` 与 `do_wait()` 的内核代写路径：在持有 `mm_lock` 的状态下完成范围与权限校验、逐页 COW 解除与二次 PTE 校验后再写入，保证跨页写入隔离与部分失败时的写入完整性，防御 Dirty COW 类映射竞态。
- 修复 `do_fork` 进程数超限时的 `mm` 清理遗漏与 `exit_range` 释放级联页表时的空目录判定问题，保证 OOM、`exit` 与 `exec` 场景下零物理页泄漏。
- 更新既有地址空间复制测试以匹配 COW 契约，新增 QEMU 自动化内核与用户态 COW 回归测试（含 Dirty COW 防御性回归）并运行 `make grade`。
- 在 `lab5/cow-design-report.md` 提交中文设计报告，系统说明代码入口、页表状态转换、引用计数变化、权限与 TLB 不变量、失败路径、Dirty COW 竞态分析与实测证据。

### Scope and Non-Goals

- **Scope**：仅修改当前活跃章节 `lab5/` 下的内核代码、测试程序、设计报告以及当前 change 目录 `openspec/changes/implement-lab5-cow/` 下的工作流产物；基线集成仅快进到 `aa6607b`。
- **Non-Goals**：
  - 不实现按需分页（demand paging）、匿名零页分配或换页（swap）；未映射页继续作为非法缺页拒绝。
  - 不改变 `CLONE_VM` 共享同一 `mm_struct` 的线程语义，不改变普通只读页（如 `.text` / `.rodata`）的不可写语义。
  - 不引入多核 SMP TLB shootdown 或新的外部用户态系统调用 ABI。
  - 不修改其他章节目录，不在此轮中自动归档 change、创建 Git 提交或推送远端。

## Capabilities

### New Capabilities

- `lab5-cow`: 定义 uCore Lab5 在 RISC-V Sv39 上普通用户进程 `fork()` 的写时复制映射、写缺页按需分裂与独占原地恢复、`copy_to_user()` 内核隔离回写、失败清理与 `exit`/`exec` 回收以及 Dirty COW 防御性不变量。

### Modified Capabilities

- 无（现有 `openspec/specs/` 中尚未归档 Lab5 内存管理能力规格）。

## Impact

- 内核头文件与内存管理：`lab5/kern/mm/mmu.h`、`lab5/kern/mm/pmm.c`、`lab5/kern/mm/vmm.h`、`lab5/kern/mm/vmm.c`
- 异常与进程管理：`lab5/kern/trap/trap.c`、`lab5/kern/process/proc.c`
- 自动化测试：`lab5/tests/cow/`、`lab5/user/cowtest.c`、`lab5/tests/mmcopy/test.c`（同步 COW 共享契约）、`lab5/tests/syscall/test.c`、`lab5/tests/process-control/timer.c`（补充 `do_pgfault` 测试桩）
- 文档交付：`lab5/cow-design-report.md`
