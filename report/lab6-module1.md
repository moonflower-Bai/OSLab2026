# Lab 6 模块 1 调度器框架

## 进程初始化和时钟中断

`alloc_proc()` 在 PCB 分配成功后，将队列归属 `rq` 设为空，用 `list_init()` 初始化 `run_link`，再用 `skew_heap_init()` 清空 `lab6_run_pool` 的父子指针。`time_slice` 从 0 开始，由调度类在首次入队时分配。`lab6_stride` 从 0 开始，`lab6_priority` 默认为 1，与 `lab6_set_priority()` 使用的最低有效优先级一致。

`interrupt_handler()` 收到 `IRQ_S_TIMER` 后，先设置下一次定时事件，再增加 `ticks`。如果 `current` 有效，处理函数调用 `sched_class_proc_tick(current)`。调度框架直接标记空闲进程可被重新调度，并把普通进程的节拍交给当前调度类。

## 调度类接口

| `struct sched_class` 成员 | 作用和调用时机 |
| --- | --- |
| `init` | `sched_init()` 选定调度类后初始化运行队列。 |
| `enqueue` | 唤醒其他进程时加入就绪队列，或在 `schedule()` 中重新放入仍可运行的当前进程。 |
| `dequeue` | `schedule()` 选定下一进程后将其移出运行队列。 |
| `pick_next` | 由调度策略选择下一进程。队列为空时，框架改选空闲进程。 |
| `proc_tick` | 定时器中断到来时处理当前普通进程的节拍，可消耗时间片并设置 `need_resched`。 |

函数指针使 `sched.c` 能以相同的控制流程调用不同的队列操作。各调度类决定候选进程的顺序和节拍的具体处理方式。

## 运行队列的变化

本仓库 Lab 5 的调度器直接沿全局 `proc_list` 遍历，选取另一个状态为 `PROC_RUNNABLE` 的进程。Lab 6 引入了独立的 `struct run_queue`，其中 `proc_num` 记录队列长度，`max_time_slice` 保存时间片上限。`run_list` 供 RR 按入队顺序选择进程，`lab6_run_pool` 供 Stride 使用斜堆查找最小 stride。同一个运行队列由当前调度类选用相应的结构。

## 启动和进程切换

内核入口进入 `kern_init()`，建立中断入口并完成内存相关初始化后调用 `sched_init()`。`sched_init()` 初始化 `timer_list`，将 `sched_class` 指向 `default_sched_class`，绑定静态运行队列、设置 `MAX_TIME_SLICE`，再调用调度类的 `init`。随后 `proc_init()` 建立空闲进程和第一个内核线程，`clock_init()` 设置定时器，内核打开中断并进入 `cpu_idle()`。

`wakeup_proc()` 在关本地中断的临界区内更新进程状态、清除等待原因，再将非当前的可运行进程交给调度类入队。`schedule()` 同样在关本地中断期间完成队列操作，先清除当前进程的 `need_resched`，再按进程状态决定是否将其放回队列。选出下一进程后，框架更新运行次数。如果选中的进程发生变化，`proc_run()` 切换地址空间和执行上下文。

`need_resched` 表示当前进程请求重新调度。用户态 trap 返回路径检查它，空闲循环也会检查自身的标志。常规内核态 trap 返回路径继续执行被打断的内核代码。

```mermaid
flowchart TD
    timer["时钟中断进入 trap"] --> handle["设置下一次定时事件，ticks 加一"]
    handle --> current{"current 有效？"}
    current -- "否" --> ret["返回被中断的代码"]
    current -- "是" --> idle{"当前为空闲进程？"}
    idle -- "是" --> flag["设置 need_resched，空闲循环检查标志"]
    idle -- "否" --> tick["调用 sched_class 的 proc_tick"]
    tick --> check{"将返回用户态且 need_resched 已置位？"}
    check -- "否" --> ret
    check -- "是" --> schedule["进入 schedule，清除当前进程标志"]
    flag --> schedule
    schedule --> runnable{"当前是普通可运行进程？"}
    runnable -- "是" --> enqueue["调用 enqueue"]
    runnable -- "否" --> pick["调用 pick_next"]
    enqueue --> pick
    pick --> choice{"选到可运行进程？"}
    choice -- "是" --> dequeue["调用 dequeue"]
    choice -- "否" --> fallback["选用 idleproc"]
    dequeue --> run_next["记录 runs，进程变化时调用 proc_run"]
    fallback --> run_next
```

## 切换调度算法

接入 Stride 时，可以在 `default_sched_stride.c` 定义符合相同接口的 `stride_sched_class`，复用 `default_sched.h` 中已有的声明，再把 `sched_init()` 的调度类指针切换过去。之后，入队、出队、选择和节拍都会经过原有入口，分别调用 Stride 的实现。
