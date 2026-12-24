# Lab 6 提示词设计

本文对应 Lab 6 实验报告中的模块一至模块三及 Challenge 1。每项任务先说明任务拆分与约束依据，再给出按实际实现与验证整理的实现提示词与验收提示词。

---

## 一、模块一：调度器框架

### 1.1 设计思路

模块一将进程控制块（PCB）与时钟中断接入 Lab 6 的 `struct sched_class` / `struct run_queue` 框架，而不提前实现具体调度算法。职责拆分为 PCB 字段初始化与时钟节拍转发两部分：

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| `alloc_proc()` 初始化 `rq = NULL`、`run_link`、`lab6_run_pool`、`time_slice = 0`、`lab6_stride = 0`、`lab6_priority = 1` | 未初始化的链表或斜堆指针会导致入队断言失败或野指针；默认优先级为 `1` 与 `lab6_set_priority()` 最低有效值一致。 |
| `interrupt_handler()` 在 `IRQ_S_TIMER` 分支递增 `ticks` 并调用 `sched_class_proc_tick(current)` | 时钟中断是抢占式调度的节拍源；框架层负责处理 `idleproc`，普通进程由当前调度类决定是否置位 `need_resched`。 |
| 仅在 `proc.c` 与 `trap.c` 改动，不实现 RR/Stride | 保持模块边界清晰，避免与模块二、模块三冲突。 |

### 1.2 实现提示词

```markdown
#### 任务与上下文

为 uCore Lab 6 完成模块一调度器框架接入。对照 `lab6/kern/process/proc.c`、`lab6/kern/process/proc.h`、`lab6/kern/trap/trap.c` 与 `lab6/kern/schedule/sched.h`，确认现有 `struct run_queue` 与 `struct sched_class` 接口定义。

#### 功能约束

1. 在 `lab6/kern/process/proc.c` 的 `alloc_proc()` 中初始化 Lab 6 调度字段：`rq = NULL`、`list_init(&proc->run_link)`、`skew_heap_init(&proc->lab6_run_pool)`、`time_slice = 0`、`lab6_stride = 0`、`lab6_priority = 1`。
2. 在 `lab6/kern/trap/trap.c` 的 `interrupt_handler()` `IRQ_S_TIMER` 分支中，保留下一次时钟事件设置与 `ticks++`，当 `current != NULL` 时调用 `sched_class_proc_tick(current)`。
3. 不实现具体调度类（RR、Stride），不修改评分脚本。
```

### 1.3 验收提示词

```markdown
检查 `alloc_proc()` 与 `interrupt_handler()` 的实现：
1. 新建 PCB 后所有调度字段均有确定初值，且链表节点与斜堆节点处于空闲自环/空指针状态。
2. 时钟中断到来时，`idleproc` 被置位 `need_resched = 1`，普通进程将节拍转发至当前 `sched_class->proc_tick`。
3. 记录 `sched_init()`、`wakeup_proc()`、`schedule()` 与 trap 返回路径的协作流程。
```

---

## 二、模块二：RR（Round-Robin）时间片轮转调度

### 2.1 设计思路

模块二在 `lab6/kern/schedule/default_sched.c` 中基于双向循环链表 `run_list` 实现 $O(1)$ 时间片轮转，并注册为默认调度类 `default_sched_class`：

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| `RR_init` 显式设置 `rq->max_time_slice = MAX_TIME_SLICE` | 评分用例可能传入清零的 `run_queue`，不能假定调用方已初始化上限。 |
| `RR_enqueue` 保留合法的剩余时间片，仅当 `<= 0` 或 `> max_time_slice` 时重置 | 进程提前让出或被抢占再入队时应保留有效余量，同时修正非法初值。 |
| `RR_pick_next` 只读队首，不提前出队；`RR_dequeue` 使用 `list_del_init` | `schedule()` 统一在选中后调用 `dequeue`，避免重复删除导致链表损坏。 |
| `RR_proc_tick` 扣减正时间片，耗尽时置 `need_resched = 1` | 保证在 trap 返回用户态时安全触发重调度，不在中断上下文内直接切换。 |

### 2.2 实现提示词

```markdown
#### 任务与上下文

在 `lab6/kern/schedule/default_sched.c` 实现 Lab 6 模块二 Round-Robin 调度器，并导出 `struct sched_class default_sched_class`（`.name = "RR_scheduler"`）。

#### 功能约束

1. `RR_init(rq)` 初始化 `rq->run_list`，`rq->proc_num = 0`，设置 `rq->max_time_slice = MAX_TIME_SLICE`。
2. `RR_enqueue(rq, proc)` 断言 `proc->rq == NULL && list_empty(&proc->run_link)`；若 `proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice`，重置为 `rq->max_time_slice`；尾插到 `rq->run_list`，设置 `proc->rq = rq` 并递增 `rq->proc_num`。
3. `RR_pick_next(rq)` 在队列空时返回 `NULL`，否则通过 `le2proc(list_next(&rq->run_list), run_link)` 返回队首。
4. `RR_dequeue(rq, proc)` 断言归属与非空后调用 `list_del_init(&proc->run_link)`，置空 `proc->rq` 并递减 `rq->proc_num`。
5. `RR_proc_tick(rq, proc)` 在 `time_slice > 0` 时递减，若 `time_slice <= 0` 则置 `proc->need_resched = 1`。
```

### 2.3 验收提示词

```markdown
在隔离临时目录执行两层验证（不修改仓库评分脚本）：
1. 编译内核并用 `tools/inject.py` 注入 RR 用例及边界检查（空队列、FIFO、重复选首、出队重入队、非法时间片修正、连续节拍、重复入队断言），确认输出 `[Test RR Scheduler] PASS` 与 `[Test RR edges] PASS`。
2. 运行 `make -C lab6 build-priority` 与 `make -C lab6 qemu`，确认输出 `sched result: 1 1 1 1 1`。
```

---

## 三、模块三：Stride 调度器

### 3.1 设计思路

模块三在 `lab6/kern/schedule/default_sched_stride.c` 中基于斜堆 `lab6_run_pool` 实现按优先级权重成比例分配 CPU 份额的 Stride 调度器：

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| `BIG_STRIDE = (1U << 20)`，零权重兜底为 1，最小步长为 1 | 防止除零与零步长导致的饥饿或死循环，同时使最大步长远小于 $2^{31}$。 |
| `proc_stride_comp_f` 用 `uint32_t delta = p->lab6_stride - q->lab6_stride` 检查 `delta >> 31` 并返回 `-1 / 0 / 1` | `skew_heap_merge` 只把 `-1` 视为严格小于；无符号差值在跨度小于 $2^{31}$ 时可正确处理 32 位回绕。 |
| `stride_pick_next` 选取堆根并立即累加 `lab6_stride`，由 `schedule()` 立即出队 | `skew_heap_remove` 合并左右有序子堆，不能在选中与出队之间再次选取。 |

### 3.2 实现提示词

```markdown
在 Lab 6 的 `lab6/kern/schedule/default_sched_stride.c` 实现 `stride_sched_class`（`.name = "stride_scheduler"`），保留现有 `SCHED` 策略切换机制。按 `sched_class` 提供五个回调，以 `lab6_run_pool` 组织斜堆；选取最小 stride 的堆根，按 `BIG_STRIDE / weight` 增加步长，使用 32 位无符号差值比较处理回绕并防止除零和零步长。维护 `rq`、`proc_num`、剩余时间片与 `need_resched`。用隔离 QEMU 副本验证空队列、跨零比较、权重比例和 `priority`，再运行原版评分 `make -C lab6 grade SCHED=stride`。
```

### 3.3 验收提示词

```markdown
运行 `make -C lab6 check-stride` 与 `make -C lab6 grade SCHED=stride GRADE_TMP="$(mktemp -d)"`：
1. 700 次选取中权重 1、2、4 应严格分配 100、200、400 次。
2. 跨 `0xffffffff` 回绕比较、零权重兜底、超大权重最小步长、出入队与时间片重置断言全部通过。
3. `SCHED=stride` 完整评分通过。
```

---

## 四、Challenge 1：基本调度算法的实现与比较

### 4.1 设计思路

在 `lab6/kern/schedule/basic_sched.c` 同一链表接口上实现 FCFS、预测式 SJF 与静态优先级调度，并通过真实内核线程与虚拟时钟双层测试对比四类算法（含 RR）：

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| 通过 `SCHED=fcfs\|sjf\|priority\|rr` 切换策略，不破坏默认 RR | 保持 `grade` 与 `challenge1` 独立可测、互不干扰。 |
| 预测式 SJF 采用放大 256 倍的定点数（初值 5 ticks），睡眠时按 `(pred + actual) / 2` 更新，主动让出保留历史 | 避免内核态浮点运算，在阻塞/唤醒工作负载中体现历史样本对短任务优先排序的作用。 |
| 双层验证：真实内核线程（QEMU）+ 5 组虚拟时钟定量指标 | 真实线程验证唤醒恢复顺序与 `need_resched` 语义；虚拟时钟精确统计等待、周转、响应、吞吐量、切换次数与 Jain 指数。 |

### 4.2 实现提示词

```markdown
在 Lab 6 新增 `lab6/kern/schedule/basic_sched.c`，按 `sched_class` 接口实现 `fcfs_sched_class`、`sjf_sched_class` 与 `priority_sched_class`，并在 `Makefile` / `sched.c` 支持 `SCHED=fcfs|sjf|priority`。其中 SJF 使用 256 倍定点指数平均（初值 5 ticks、权重 0.5）预测下一段 CPU 突发长度，仅在睡眠时更新预测并清零累计 tick。编写 `lab6/tools/challenge1.c` 与 `lab6/tools/challenge1.py` 完成真实内核线程顺序验证和 5 组虚拟时钟定量比较，通过 `make -C lab6 challenge1` 输出 `Challenge 1 PASS`。
```

### 4.3 验收提示词

```markdown
执行 `make -C lab6 challenge1`：
1. 四个内核镜像（RR、FCFS、SJF、Priority）均构建并启动通过，输出对应线程恢复顺序 `123`、`123`、`321`、`213`。
2. 5 组虚拟时钟指标完整输出平均等待、周转、响应、吞吐量、切换次数与 Jain 指数，第 5 组 SJF 从第 2 轮起收敛为 `321` 且平均等待由 8.00 降至 2.67 ticks。
```
