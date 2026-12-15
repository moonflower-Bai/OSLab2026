## Context

`alloc_proc()` 已用 `memset` 将 PCB 清零。RR 的 `run_link` 则需要一个指向自身的链表节点，调度类才能可靠检查它是否已入队。时钟分支已重设下一次时钟并递增 `ticks`，通用框架已提供 `sched_class_proc_tick()`。

## Decisions

- 在既有 PCB 初始化后显式设置调度字段。`rq` 为空，`run_link` 和 `lab6_run_pool` 通过现有接口初始化，剩余时间片与 stride 从零开始，默认优先级为 1。第一次入队时由调度类发放时间片。
- 时钟分支依次重设下一次时钟事件、递增计数、在 `current` 有效时调用 `sched_class_proc_tick(current)`。调度框架负责处理空闲进程，并将普通进程的节拍交给当前调度类。用户态 trap 返回前根据 `need_resched` 决定是否切换。
- 保留现有的调度类选择和调度入口。端到端验证在临时副本中接入 RR 和 Stride，使用课程的现有评分程序。
