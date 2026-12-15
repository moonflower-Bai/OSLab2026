## ADDED Requirements

### Requirement: 新进程调度状态

成功分配 PCB 时，`alloc_proc()` SHALL 初始化调度器所需的队列归属、链表节点、斜堆节点、时间片、stride 和优先级，同时保留既有 PCB 初始化逻辑。

#### Scenario: 分配后首次入队

- **WHEN** 调用 `alloc_proc()` 并成功创建进程控制块
- **THEN** `rq` 为空，`run_link` 是空链表节点，斜堆节点无父节点及子节点，`time_slice` 和 `lab6_stride` 为 0，`lab6_priority` 为 1
- **AND** 实际入队仍由唤醒或调度路径负责

### Requirement: 时钟节拍转发

收到 supervisor timer interrupt 时，`interrupt_handler()` SHALL 重设下一次时钟并递增 `ticks`，在当前进程有效时通过 `sched_class_proc_tick()` 转发节拍。

#### Scenario: 当前进程有效

- **WHEN** 时钟中断到来，且 `current` 指向有效进程
- **THEN** 时钟继续运行，计数增加一次，调度框架收到当前进程的一次节拍

#### Scenario: 进程尚未初始化

- **WHEN** 时钟中断到来，且 `current` 为空
- **THEN** 时钟继续运行，计数增加一次，调度框架的节拍入口保持未调用
