# Lab 6 模块 1 验证

## 本地构建

- RISC-V GCC 14.2 成功编译 `obj/kern/process/proc.o` 和 `obj/kern/trap/trap.o`。
- 单独构建模块 1 的工作树时，Lab 6 源文件均可编译，整核链接仍依赖模块 2 提供 `default_sched_class`。
- `openspec validate implement-lab6-module1 --strict` 和 `git diff --check` 通过。
- 仓库级治理检查仍报告两条基线错误，分别是 `add-lab4-vmem-tests` 的 Prompt 时间格式和 `report/prompt.md` 的路径。

## QEMU 集成验证

在临时副本中加入本地 RR 和 Stride 实现，并使用基线选定的 RR。验证代码在 `alloc_proc()` 返回前检查每个 PCB 的全部六个调度字段。在 `sched_init()` 和 `proc_init()` 之间模拟一次计时器 trap，确认 `current` 仍为空、时钟计数增加一次，内核随后继续初始化。

运行课程原版 `make grade`，得到 **60/60**。QEMU 串口输出包含 `[Module 1] early timer tick PASS`、RR 和 Stride 调度类测试通过、五个子进程均在首个子进程退出前设置优先级、`sched result: 1 1 1 1 1` 和 `init check memory pass.`。五个子进程都是持续运行的计算任务，这验证了实际时钟节拍让它们在退出前轮流运行。

用户程序和内存检查结束后，基线 `init_main()` 返回并触发 `idle or init process cannot exit`。课程评分正常完成。

模块 1 的框架分析和流程图见 [实验报告](../../../report/lab6-module1.md)。
