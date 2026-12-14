# Proposal

## Why

当前分支为 `Dev/Lab6/main`，工作区已通过提交 `0d4ff7c` 拷入 `lab6/` 骨架，但仓库章节状态 `lab-status.json` 仍指向 `lab5`，根 `README.md` 的进度仍停留在 `lab4`。同时 `lab6/` 骨架缺少 Lab2–Lab5 的前置实现（物理内存管理、Sv39 页表操作、陷阱处理与返回、系统调用、进程管理与写时复制、调度入口），且在当前本机工具链（RISC-V GCC 16.2.0、QEMU 11.1.2）下存在启动映射、QEMU 加载参数和现代 C 编译兼容性问题。需要完成 Lab6 开发环境初始化和前置代码回填，形成可继续开展 Lab6 调度实验的可靠基线。

## What Changes

- 将 `lab-status.json` 的当前章节切换为 `lab6`，保持 `frozen` 列表为空；保留当前 `Dev/Lab6/main` 分支，改动留在工作区，不创建分支、不提交、不推送、不归档。
- 更新根 `README.md` 的开发进度说明，并编写 `lab6/README.md`，说明源码布局、工具链要求、构建/运行/调试/评分命令、前置回填状态与待完成的 Lab6 练习范围。
- 解决 `lab6/` 在本机工具链与 QEMU 11 下的环境兼容问题：
  - 在 `lab6/kern/init/entry.S` 补齐启动期恒等映射与高地址跳转撤销逻辑；
  - 将 `lab6/Makefile`（`qemu`、`debug`）与 `lab6/tools/grade.sh` 的 QEMU 加载参数统一为 `-kernel`，不修改任何评分断言、用例或分值；
  - 修正 `lab6/kern/init/init.c` 缺少 `#include <sched.h>`、`lab6/kern/mm/kmalloc.c` 中 `kva2page` 指针转换，以及 `lab6/user/libs/syscall.c` 在 RV64 下使用 `lw`/`sw` 截断 64 位参数的问题。
- 以 `lab5/` 的完整实现为基线，按 `lab6/` 接口回填 Lab2–Lab5 前置内核代码（`default_pmm.c`、`mmu.h`、`pmm.c`、`vmm.h`、`vmm.c`、`trapentry.S`、`trap.c`、`syscall.c`、`switch.S`、`proc.c`、`sched.c`），同时完整保留 Lab6 本章练习空缺（`alloc_proc` 中的 Lab6 字段初始化、`interrupt_handler` 中的时钟 tick 调度调用、`default_sched.c` 的 RR 调度器、`default_sched_stride.c` 的 Stride 调度器）。
- 通过编译检查、独立临时副本的 QEMU 端到端启动验证（验证内存、页表、VMM、时钟中断、用户进程 `fork`/`exec`/`wait`/`exit` 全流程）以及治理门禁检查，记录真实结果与预期练习阻塞。

### Non-Goals

- 不实现 Lab6 本章练习（`lab6 function1-1`、`lab6 function1-2`、`lab6 function2` RR 调度器、`lab6 function3` Stride 调度器）。
- 不修改 `lab6/tools/inject.py`、`lab6/tools/test_lab6.{c,h}` 或 `lab6/tools/grade.sh` 的评分规则与断言。
- 不修改 `lab4/`、`lab5/` 等其他章节代码，不修改其他 change 的历史记录或 `report/prompt.md`。
- 不冻结历史章节、不创建/切换分支、不提交、不推送、不归档。

## Capabilities

### New Capabilities

- `lab6-development`: 当前章节切换为 `lab6`，完成本机工具链/QEMU 环境适配与 Lab2–Lab5 前置内核回填，提供可复现的开发文档及隔离基线验证结果，同时保留 Lab6 本章练习空缺。

### Modified Capabilities

无。

## Impact

- 涉及 `lab-status.json`、`README.md`、`lab6/README.md`、`lab6/` 内的构建/启动/前置内核与用户库文件，以及本 change 的 OpenSpec 元数据与验证脚本。
- 验证依赖本机已有的 RISC-V GCC/binutils、QEMU、Make、Python 和 OpenSpec，不预设安装新软件。
- 本次初始化后，原始 `lab6/` 源码树会因未实现 Lab6 Exercise 2（`default_sched_class`）而在链接阶段预期中止；前置能力通过隔离临时副本中的最小桩调度器在 QEMU 中验证。
