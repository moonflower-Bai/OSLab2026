# Design

## Context

当前工作区位于稳定分支 `Dev/Lab6/main`，最新提交 `0d4ff7c` 已将课程提供的 Lab6 骨架拷入 `lab6/`。`lab-status.json` 仍为 `{"current": "lab5", "frozen": []}`，`lab5/` 已包含完整的 Lab2–Lab5 实现（含 Best-Fit 分配器、Sv39 页表操作、陷阱入口与返回、系统调用、进程创建/装载/复制/回收与写时复制）。本机已安装 RISC-V GCC 16.2.0、QEMU 11.1.2、Make、GNU Make、Python 3 和 OpenSpec 1.13.1。

## Goals / Non-Goals

- **Goals**:
  - 使仓库状态与 `Dev/Lab6/main` 分支及 `lab6/` 源码一致。
  - 修复 `lab6/` 在 GCC 16 与 QEMU 11 + OpenSBI 下的环境兼容问题。
  - 完整回填 Lab2–Lab5 前置内核能力，并适配 Lab6 新增的 `sched_class` 调度框架、`SYS_gettime` 与 `SYS_lab6_set_priority`。
  - 通过编译验证与隔离 QEMU 运行验证确认所有前置能力正常，为后续实现 Lab6 练习打好基础。
- **Non-Goals**:
  - 不实现 Lab6 自身的 4 个功能点（`alloc_proc` 的 Lab6 调度字段初始化、`interrupt_handler` 的 `sched_class_proc_tick` 调用、`default_sched.c` 的 RR 调度器、`default_sched_stride.c` 的 Stride 调度器）。
  - 不删除课程骨架中自带的冗余文件（如 `lab6/kern/debug/Makefile` 与 `lab6/kern/process/tools/`），仅在文档中注明其不受构建入口使用。
  - 不修改 `lab5/` 或历史 change 文件，不执行 commit/push/archive。

## Decisions

1. **章节状态与分支角色**
   - 将 `lab-status.json.current` 改为 `"lab6"`，保留 `"frozen": []`。
   - 保持在 `Dev/Lab6/main` 分支工作，不创建分支、不提交，治理检查按 stable 角色以 `--target Lab6` 验证。

2. **启动与 QEMU 兼容适配**
   - `lab6/kern/init/entry.S` 沿用 Lab5 的启动期恒等映射方案：在 `boot_page_table_sv39` 根表第 2 项建立 1 GiB DRAM 恒等映射，写 `satp` 与 `sfence.vma` 后跳转至高地址 `.Lhigh_entry`，随后清零该恒等映射项并刷新 TLB。
   - 沿用 Lab4/Lab5 本机实测结论：QEMU 11 默认 OpenSBI 配合 `-device loader,file=...,addr=0x80200000` 时下一跳转地址为 0，配合 `-kernel` 可正常进入 `0x80200000`。因此将 `lab6/Makefile` 的 `qemu`/`debug` 与 `lab6/tools/grade.sh` 的 `qemuopts` 统一改为 `-kernel`，不改动任何评分断言、用例或分值。

3. **GCC 16 与 RV64 ABI 兼容修正**
   - `lab6/kern/init/init.c` 增加 `#include <sched.h>`，消除 GCC 16 下 `sched_init()` 的隐式声明错误。
   - `lab6/kern/mm/kmalloc.c` 中 `kva2page(kva)` 改为 `kva2page((void *)kva)`，消除 `-Wint-conversion` 错误。
   - `lab6/user/libs/syscall.c` 将 `lw`/`sw` 改为 `ld`/`sd` 并使用 `int64_t ret`，避免 RV64 64 位指针参数与返回值被 32 位加载/存储截断或误写栈邻近变量。

4. **Lab2–Lab5 前置代码回填策略**
   - **PMM / 页表 (`default_pmm.c`、`mmu.h`、`pmm.c`)**：迁入 Lab2 Best-Fit 分配器（`free_area` 按 `default_pmm.h` 保持外部链接，`basic_check` 与 `default_check` 保持不变），迁入 Lab5 的 `page_init`、Sv39 非叶项使用 `ptd_create` + `PTE_TABLE` 检查的 `get_pte`、`page_insert`、`page_remove`、`free_page_tables`、`copy_range`（支持写时复制）、`print_pgdir`、`check_pgdir` 与 `check_boot_pgdir`。
   - **VMM (`vmm.h`、`vmm.c`)**：迁入 `pgfault_num`、`dup_mmap` 与 `do_pgfault`（COW 写缺页处理），沿用 Lab5 的完整能力。
   - **陷阱与系统调用 (`trapentry.S`、`trap.c`、`syscall.c`)**：迁入 Lab3/Lab5 的 `SAVE_ALL`/`RESTORE_ALL`/`__alltraps`、`exception_handler` 与 `syscall()` 分发，保留 `lab6/kern/syscall/syscall.c` 新增的 `sys_gettime` 与 `sys_lab6_set_priority`。在 `trap.c` 中回填基础 `interrupt_handler` 以保证编译通过，并在 `IRQ_S_TIMER` 处保留 `//lab6 function1-2 YOUR CODE update interrupt_handler` 标记（不提前调用 `sched_class_proc_tick`，且不在 100 ticks 处提前 `panic`，以免未来运行需要 2000ms 的 `priority` 测试时被中断）。
   - **进程与调度框架 (`switch.S`、`proc.c`、`sched.c`)**：迁入 `switch_to` 及 Lab4/Lab5 的 `proc.c` 完整实现，保留 `lab6_set_priority` 并在 `alloc_proc` 内保留 `//lab6 function1-1 YOUR CODE update alloc_proc` 标记（不提前填写 Lab6 字段初始化）。`init_main` 在输出 `init check memory pass.` 后返回 `0`，沿用 ucore 标准退出路径。`sched.c` 补齐基于 `sched_class_enqueue`/`sched_class_pick_next`/`sched_class_dequeue` 的 `schedule()`；`default_sched.c` 与 `default_sched_stride.c` 保持原样留待 Lab6 练习实现。

5. **隔离验证策略**
   - 直接在 `lab6/` 运行 `make -C lab6 -j2` 验证全部已回填目标文件可零报错编译，并记录因未实现 `default_sched_class` 导致的预期链接中止。
   - 编写独立验证脚本 `openspec/changes/initialize-lab6-development/verify-baseline.sh`：在 `/tmp` 创建隔离临时副本，仅在该临时副本的 `default_sched.c` 中注入一个最小 FIFO 桩调度器（不污染仓库中的 `lab6/kern/schedule/default_sched.c`），并在临时副本中触发简单时钟重调度，构建 `bin/ucore.img` 并在 QEMU 限时运行，验证内存、页表、VMM、时钟中断及用户程序 `exit`（涵盖 `kernel_execve`、`fork`、`waitpid`、`exit` 与资源回收）全流程通过。

6. **安全与隐私权衡**
   - 本 change 的 `prompt.md` 仅经人工核验后收录当前一条与需求直接相关且不含姓名、学号、密钥或凭证的用户原文，不读取或迁移仓库内其他 change 或遗留会话的 Prompt 文件。

## Risks / Trade-offs

- **原始 `lab6/` 在初始化阶段无法链接成 `bin/kernel`** → 这是因为 `default_sched_class` 属于 Lab6 Exercise 2，初始化刻意不提前完成。通过在隔离临时副本中注入最小桩调度器验证所有前置代码，确保基线质量且不越界实现练习。
- **仓库级 `check_governance.py` 存在两个历史遗留失败**（`openspec/changes/add-lab4-vmem-tests/prompt.md` 与 `report/prompt.md`） → 严格遵守范围约束，不触碰历史 change 或 `report/`，在验证记录中区分本次改动全部通过与既有历史遗留项。
- **课程骨架自带的冗余副本**（`lab6/kern/debug/Makefile`、`lab6/kern/process/tools/`） → 当前构建与注入脚本均不引用它们，保持原样避免误删原始骨架文件。
