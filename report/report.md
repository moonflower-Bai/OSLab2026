# 操作系统实验报告 Lab 6 进程调度

### 小组分工

| 成员 | 负责的练习/模块 | 主要工作 |
| --- | --- | --- |
| 2411783 何闻硕 | 模块一：调度器框架 | `alloc_proc` 调度字段初始化、`interrupt_handler` 时钟节拍转发、`sched_class` 与 `run_queue` 框架及进程切换流程整理 |
| 2413597 白景仁 | 模块二：RR 时间片轮转调度 | `default_sched.c` 中 `RR_*` 五个回调实现、`default_sched_class` 注册与隔离注入/边界验证 |
| 2412731 陈彦兴 | 模块三：Stride 调度器 | `default_sched_stride.c` 中斜堆调度、`BIG_STRIDE` 步长与 32 位回绕比较实现及权重比例验证 |
| 2413597 白景仁 | Challenge 1：基本调度算法比较 | `basic_sched.c` 实现 FCFS、预测式 SJF 与静态优先级调度，完成真实内核线程与虚拟时钟定量对比 |

本报告汇总并整合了 Lab 6 三个基础功能模块（模块一调度器框架、模块二 RR 调度、模块三 Stride 调度）与 Challenge 1（基本调度算法比较），对应的提示词设计文档见同目录下的 `prompt.md`。各模块围绕统一的 `struct sched_class` 与 `struct run_queue` 抽象展开，逐步构建起支持多策略切换的 RISC-V uCore 进程调度子系统。

---

## 一、实验目的

1. 理解操作系统调度框架与具体调度策略解耦的设计思想，掌握 `struct sched_class` 与 `struct run_queue` 的接口契约。
2. 掌握时钟中断驱动的抢占机制，理解 `need_resched` 在 `interrupt_handler()`、用户态 trap 返回路径及 `schedule()` 中的协作关系。
3. 实现基于双向循环链表的 Round-Robin（RR）时间片轮转调度器，掌握时间片分配、扣减与余量保留语义。
4. 实现基于斜堆（Skew Heap）的 Stride 调度器，掌握 32 位无符号步长回绕比较及长期 CPU 份额与权重成正比的原理。
5. 通过 Challenge 1 实现并定量比较 FCFS、预测式 SJF、静态优先级与 RR 在冷启动、护航效应、优先级等待、响应时间与公平性上的权衡。

---

## 二、实验环境

| 工具 | 版本或用途 |
| --- | --- |
| 交叉编译工具链 | `riscv64-unknown-elf-gcc` 16.2.0、GNU Binutils 2.47.20260726、`riscv64-unknown-elf-gdb` 18.1 |
| 仿真平台 | `qemu-system-riscv64` 11.1.2（`virt` 机器、默认 OpenSBI 固件、`-kernel` 加载方式） |
| 构建与测试工具 | GNU Make 3.81、Python 3.9.6、`tools/inject.py`、`tools/grade.sh` |
| 工程与规格管理 | OpenSpec 规格与变更管理、AI 编程助手协同开发与隔离验证 |

---

## 三、实验整体逻辑分析

### 3.1 从全局遍历到可插拔调度框架

在 Lab 5 中，`schedule()` 直接沿全局 `proc_list` 遍历查找下一个 `PROC_RUNNABLE` 进程。Lab 6 引入了独立的 `struct run_queue` 与 `struct sched_class`：

- `run_queue` 通过 `proc_num` 记录就绪队列长度，通过 `max_time_slice` 保存时间片上限（`MAX_TIME_SLICE = 5`）；`run_list` 供 RR、FCFS、SJF、Priority 等链表类策略使用，`lab6_run_pool` 供 Stride 使用斜堆查找最小步长。
- `sched_init()` 初始化 `timer_list`，根据 `SCHED` 编译选项（默认 `RR`）选定调度类并绑定静态运行队列，随后调用 `sched_class->init(rq)`。
- `wakeup_proc()` 与 `schedule()` 在关本地中断期间通过 `sched_class_enqueue`、`sched_class_dequeue` 与 `sched_class_pick_next` 驱动就绪队列流转；若队列为空，框架统一回退至 `idleproc`。
- `interrupt_handler()` 收到 `IRQ_S_TIMER` 后更新定时事件并递增 `ticks`，当 `current != NULL` 时调用 `sched_class_proc_tick(current)`。真正上下文切换并不在中断处理内部发生，而是在用户态 trap 返回路径或 `cpu_idle()` 检查到 `need_resched` 后进入 `schedule()` 完成。

### 3.2 模块与扩展的衔接关系

1. **模块一（调度器框架）**：在 `alloc_proc()` 初始化进程的调度字段并接通 `trap.c` 时钟节拍转发，是后续所有调度算法运行的前提。
2. **模块二（RR 调度）**：利用 `run_list` 实现 $O(1)$ 先进先出时间片轮转，使内核具备默认的抢占式多任务调度能力。
3. **模块三（Stride 调度）**：利用 `lab6_run_pool` 斜堆实现 $O(\log n)$ 最小步长选取，使 CPU 份额按 `lab6_priority` 权重成比例分配，补齐完整评分链路。
4. **Challenge 1**：复用同一 `sched_class` 接口，对比 FCFS、预测式 SJF、Priority 与 RR 的调度表现。

---

## 四、实验内容与实现

### 4.1 模块一：调度器框架

**负责人：** 2411783 何闻硕

#### 进程初始化与时钟中断接入

- **`lab6/kern/process/proc.c` (`alloc_proc`)**：在 PCB 分配成功后，将 `rq` 设为 `NULL`，通过 `list_init(&proc->run_link)` 与 `skew_heap_init(&proc->lab6_run_pool)` 清空队列节点指针；`time_slice` 与 `lab6_stride` 从 `0` 开始（首次入队时由调度类分配时间片），`lab6_priority` 默认设为 `1`（与 `lab6_set_priority()` 的最低有效优先级一致）。
- **`lab6/kern/trap/trap.c` (`interrupt_handler`)**：收到 `IRQ_S_TIMER` 后先调用 `clock_set_next_event()` 设置下一次定时事件，再递增 `ticks`；当 `current != NULL` 时调用 `sched_class_proc_tick(current)`。调度框架直接置位 `idleproc->need_resched = 1`，并将普通进程的节拍交给当前调度类的 `proc_tick`。

#### 调度类接口与运行队列

| `struct sched_class` 成员 | 作用与调用时机 |
| --- | --- |
| `init` | `sched_init()` 选定调度类后初始化运行队列。 |
| `enqueue` | `wakeup_proc()` 唤醒其他进程时加入就绪队列，或在 `schedule()` 中放回仍可运行的当前进程。 |
| `dequeue` | `schedule()` 选定下一进程后立即将其移出运行队列。 |
| `pick_next` | 由调度策略选择下一进程；队列为空时框架改选 `idleproc`。 |
| `proc_tick` | 定时器中断到来时处理当前普通进程的节拍，扣减时间片或累计运行时间，并在需要时置位 `need_resched`。 |

#### 启动与进程切换流程

内核从 `kern_init()` 建立中断入口与内存子系统后调用 `sched_init()`，随后 `proc_init()` 创建 `idleproc` 与 `initproc`，`clock_init()` 开启定时器并进入 `cpu_idle()`。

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

---

### 4.2 模块二：RR（Round-Robin）时间片轮转调度

**负责人：** 2413597 白景仁

#### 设计与实现（`lab6/kern/schedule/default_sched.c`）

- **`RR_init`**：初始化 `rq->run_list`，`rq->proc_num = 0`，显式设置 `rq->max_time_slice = MAX_TIME_SLICE`（避免评分用例传入清零后的 `run_queue` 时上限为 0）。
- **`RR_enqueue`**：断言 `proc->rq == NULL && list_empty(&proc->run_link)`；若 `time_slice <= 0` 或 `time_slice > rq->max_time_slice`，重置为 `rq->max_time_slice`，否则保留此前未用完的剩余时间片；通过 `list_add_before(&rq->run_list, &proc->run_link)` 尾插，设置 `proc->rq = rq` 并递增 `rq->proc_num`。
- **`RR_pick_next`**：队列为空返回 `NULL`，否则用 `le2proc(list_next(&rq->run_list), run_link)` 返回队首进程（不提前出队，由 `schedule()` 统一出队）。
- **`RR_dequeue`**：断言节点归属与队列非空后使用 `list_del_init` 恢复自环，将 `proc->rq` 置空并递减 `rq->proc_num`。
- **`RR_proc_tick`**：若 `proc->time_slice > 0` 则递减；当 `proc->time_slice <= 0` 时置位 `proc->need_resched = 1`。
- **注册调度类**：导出 `struct sched_class default_sched_class`（`.name = "RR_scheduler"`）。

#### 测试与验证

- `make -C lab6 -j2` 成功编译生成内核与镜像。
- 在隔离临时副本通过 `tools/inject.py` 保留原始 RR 用例并加入边界断言，执行 `make -C lab6 qemu` 输出 `[Test RR Scheduler] PASS` 与 `[Test RR edges] PASS`（覆盖空队列、双进程 FIFO、重复选首、出队重入队、非法时间片校正、连续节拍与重复入队断言）。
- 运行 `make -C lab6 -j2 build-priority` 与 `make -C lab6 qemu`，5 个子进程均完成并输出 `sched result: 1 1 1 1 1`，符合 RR 等份轮转语义；默认 RR 下完整评分 `make -C lab6 grade` 取得 `60/60`。

---

### 4.3 模块三：Stride 调度器

**负责人：** 2412731 陈彦兴

#### 设计与接口（`lab6/kern/schedule/default_sched_stride.c`）

调度器通过 `SCHED=stride` 注册到 `ACTIVE_SCHED` 选择机制，运行队列保存斜堆根 `lab6_run_pool`，每个进程通过 `lab6_run_pool` 节点接入（同一节点同一时刻只能属于一个队列）：

| 回调 | 行为与约束 |
| --- | --- |
| `stride_init` | 清空斜堆根、链表与计数，设置 `max_time_slice = MAX_TIME_SLICE`（5 ticks）。 |
| `stride_enqueue` | 检查 `proc->rq == NULL`，保留合法剩余时间片并修正无效值；调用 `skew_heap_insert` 插入斜堆，记录 `proc->rq` 与 `proc_num`。 |
| `stride_pick_next` | 空队列返回 `NULL`；否则取堆根，`weight = p->lab6_priority ? p->lab6_priority : 1`，按 `step = BIG_STRIDE / weight`（最小为 `1`）累加 `p->lab6_stride`。 |
| `stride_dequeue` | 调用 `skew_heap_remove` 移出节点并 `skew_heap_init` 重置，清空 `proc->rq` 并递减 `proc_num`。 |
| `stride_proc_tick` | 递减 `time_slice`，耗尽时置位 `need_resched`。 |

`schedule()` 在 `stride_pick_next` 选中后立即调用 `stride_dequeue` 移除堆根，此时左右子堆仍有序，斜堆合并即可恢复堆序（不能在选中与出队之间再次选取）。查根复杂度 $O(1)$，斜堆插入与删除均摊复杂度 $O(\log n)$。

#### 长期份额与权重成正比的原理

设所有进程同时开始、持续可运行、初始 `lab6_stride` 相同且每次用满等长时间片。令 $B = \text{BIG\_STRIDE} = 2^{20}$，进程 $i$ 的步长 $d_i \approx B / w_i$。每轮只推进最小 stride $m$：若推进前所有值均在 $[m, m + \max(d)]$ 内，推进后仍落在该区间内且最小值单调前进。由归纳可知任意时刻任意两进程的 stride 差值有界（不超过最大步长）。当进程 $i$ 获选 $n_i$ 次后累计值为 $n_i d_i$，随调度次数增加，$n_i / n_j \to d_j / d_i \approx w_i / w_j$（受整数除法、极大权重步长下限 1 与提前阻塞影响）。

#### 32 位回绕处理

`skew_heap_merge` 仅把返回值 `-1` 识别为严格小于，因此比较函数 `proc_stride_comp_f` 对 `uint32_t delta = p->lab6_stride - q->lab6_stride` 检查最高位 `delta >> 31` 并归一化返回 `-1`、`0`、`1`。以 `0xfffffff0` 与 `8` 为例，无符号差值为 `0xffffffe8`，最高位为 1，故前者更小并优先运行。该比较在逻辑跨度小于 $2^{31}$ 时成立，本实现取 $B = 2^{20}$ 以留出充足安全裕度。

#### 验证与复现

```sh
make -C lab6 check-stride
make -C lab6 grade SCHED=stride GRADE_TMP="$(mktemp -d)"
```

- `check-stride` 使用真实调度类执行 700 次选取，权重 1、2、4 分别获得 **100、200、400 次**；跨零回绕、零权重、超大权重、出入队与时间片断言全部通过。
- `stride_sched_class` 补齐后，`SCHED=stride` 下的课程评分通过。

---

### 4.4 Challenge 1：基本调度算法的实现与比较

**负责人：** 2413597 白景仁

在同一套 uCore 接口上通过 `lab6/kern/schedule/basic_sched.c` 新增 `fcfs_sched_class`、`sjf_sched_class` 与 `priority_sched_class`（`make -C lab6 challenge1` 复现，支持 `SCHED=fcfs|sjf|priority|rr`）。

#### 调度策略对比

| 策略 | 选取规则 | 选取复杂度 | 时钟行为 |
| --- | --- | --- | --- |
| FCFS | 取队首 | $O(1)$ | 不主动抢占 |
| SJF | 取下一段预计 CPU 时间最短者 | $O(n)$ | 累计当前段执行时间 |
| Priority | 取 `lab6_priority` 数值最大者 | $O(n)$ | 不主动抢占 |
| RR | 取队首 | $O(1)$ | 时间片上限 5 ticks，耗尽请求重调度 |

- **预测式 SJF 学习机制**：每个 PCB 预测值初始为 5 ticks（以 `SJF_SCALE = 256` 放大为定点数）；时钟中断累计当前执行节拍，进程进入睡眠时按指数平均 $\text{next} = (\text{pred} + \text{actual}) / 2$ 更新并清零累计值（主动让出 CPU 保留该段历史）。

#### 第一层：真实内核线程测试

`lab6/tools/challenge1.c` 创建三个线程，分别计算约 10、4、2 个时钟节拍，优先级依次为 2、3、1，阻塞后由父进程按 P1、P2、P3 顺序唤醒，观测恢复执行顺序：

| QEMU 输出 | 恢复顺序的原因 |
| --- | --- |
| `THREADS RR_scheduler 123` | 三个线程按唤醒顺序进入队尾 |
| `THREADS FCFS 123` | 最早唤醒者先运行 |
| `THREADS SJF 321` | 首段实测时间使 P3 的预测最短，其次为 P2 |
| `THREADS Priority 213` | P2 优先级最高（3），P3 最低（1） |

#### 第二层：虚拟时钟定量比较

5 组实验分别观察冷启动（组 1）、护航效应（组 2）、低优先级等待（组 3）、高并发响应/公平性与切换开销（组 4：12 任务各 10 ticks）、多轮预测收敛（组 5：10/4/2 ticks 共 6 轮）：

| 组 | 算法 | 等待 | 周转 | 响应 | 吞吐量 | 切换 | Jain 指数 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | FCFS、SJF、Priority | 8.00 | 13.33 | 8.00 | 0.1875 | 2 | 0.605 |
| 1 | RR | 6.67 | 12.00 | 4.67 | 0.1875 | 3 | 0.840 |
| 2 | FCFS、SJF、Priority | 17.50 | 22.50 | 17.50 | 0.2000 | 5 | 0.331 |
| 2 | RR | 6.67 | 11.67 | 5.00 | 0.2000 | 6 | 0.810 |
| 3 | FCFS、SJF | 10.00 | 13.00 | 10.00 | 0.3333 | 5 | 0.455 |
| 3 | Priority | 5.00 | 8.00 | 5.00 | 0.3333 | 5 | 0.747 |
| 3 | RR | 9.17 | 12.17 | 7.50 | 0.3333 | 6 | 0.835 |
| 4 | FCFS、SJF、Priority | 55.00 | 65.00 | 55.00 | 0.1000 | 11 | 0.513 |
| 4 | RR | 82.50 | 92.50 | 27.50 | 0.1000 | 23 | 0.963 |
| 5（第 6 轮） | FCFS、Priority | 8.00 | 13.33 | 8.00 | 0.1875 | 2 | 0.605 |
| 5（第 6 轮） | SJF | 2.67 | 8.00 | 2.67 | 0.1875 | 2 | 0.954 |
| 5（第 6 轮） | RR | 6.67 | 12.00 | 4.67 | 0.1875 | 3 | 0.840 |

第 5 组中 SJF 经首轮学习后，从第 2 轮起稳定输出 `321` 顺序，平均等待从 8.00 ticks 降至 2.67 ticks（降幅约 67%）：

```text
同一批任务的 SJF 执行时间线（每格 1 tick）
            0         10    16
首次执行    |1111111111222233|
积累历史后  |3322221111111111|
```

---

## 五、总结

Lab 6 通过 `sched_class` 与 `run_queue` 成功将通用调度控制流与具体调度策略解耦：
- 基础部分完成了框架接入、RR 轮转与基于斜堆和 32 位回绕比较的 Stride 加权调度，打通了 `60/60` 课程评分。
- 扩展部分在相同框架上实现了 FCFS、预测式 SJF与静态优先级调度，并通过内核线程与虚拟时钟/QEMU 实测验证了各算法在响应时间、平均等待、吞吐量与公平性之间的经典权衡。
