# Proposal

## Why

Lab 5 的 `do_fork()` 已经具备创建进程控制块、内核栈、trapframe 和进程树关系的框架，但 `copy_mm()` 仍是占位实现，`dup_mmap()` 和 `copy_range()` 尚未实现。普通用户进程调用 fork 时，子进程无法获得独立的用户地址空间，因而不能独立运行、调度和退出。

## What Changes

- 实现 `copy_mm()`：普通 fork 创建新的 `mm_struct`，复制父进程的 VMA 和数据页；`CLONE_VM` 路径共享父进程的 `mm_struct` 并维护引用计数。
- 实现 `dup_mmap()`：按 VMA 复制区间、顺序和权限，并调用页复制接口。
- 实现 `copy_range()`：逐页复制有效映射并建立子进程页表映射，保持原页权限。
- 保留 `do_fork()` 现有创建流程，在用户 fork 路径中验证它与 `copy_mm()` 的返回值、子进程 trapframe 和 pgdir 正确衔接。
- 增加独立的 Module 3 测试，使用实际 `pmm.c`、`vmm.c` 和 `proc.c` 验证页复制、VMA 复制、普通 fork 和共享地址空间路径。

## Capabilities

### New Capabilities

- `lab5-user-process-copy`: 用户进程 fork 时复制或共享虚拟地址空间的行为、错误回滚和引用计数。

### Modified Capabilities

无。

## Impact

- 修改 `lab5/kern/process/proc.c`、`lab5/kern/mm/vmm.c`、`lab5/kern/mm/pmm.c`。
- 新增 `lab5/tests/mmcopy/` 测试文件。
- 不实现练习二（首个用户进程与 ELF 装载）、练习四（退出、让出、终止）、练习一的系统调用分发或 COW 扩展。
- 不声称完整 Lab5 构建或评分通过；完整构建仍依赖其他模块补齐。
