# 操作系统实验报告 Lab 5 用户进程

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| 实验名称 | Lab 5 用户进程管理 |
| 负责人 | 2411783 何闻硕（`hews`） |
| 报告范围 | 练习 1 用户态系统调用、练习 4 其他进程控制 |
| 练习 1、4 的原始验证基线 | `Dev/Lab5/main` 的 `321c06e` |
| 报告提交基线 | `2365028`，已集成同组的 COW 扩展 |

### 小组分工

| 负责的练习 | 主要工作 | 实现提交 |
| --- | --- | --- |
| 练习 1 用户态系统调用 | 用户态 `ecall` 处理、系统调用分发、参数检查和页表输出 | `b4da73c` |
| 练习 4 其他进程控制 | 进程退出、主动让出、按 PID 请求终止，以及时钟调度和评分联调 | `aa6607b` |

组内练习 2 提供用户程序装载和 `do_wait`，练习 3 提供用户进程地址空间复制。两项实现分别以 `867622b` 和 `7fe1ca5` 为集成依据，与本报告的两个模块共同参与系统验证。

## 一、实验目的

1. 掌握 RISC-V 用户程序通过 `ecall` 进入内核、传递参数并取得返回值的过程。
2. 理解用户栈、内核栈、trapframe 和调度上下文的用途，能够说明 `sret` 恢复特权级及执行地址的过程。
3. 实现进程退出、主动让出和终止请求，结合 `wait` 验证地址空间释放、僵尸进程回收和孤儿过继。
4. 将规格中的接口和状态约束落实到专项测试和原版评分，验证各练习在真实内核中的协作。

## 二、实验环境

| 工具 | 版本或用途 |
| --- | --- |
| 宿主系统 | Windows 上的 WSL2 Linux |
| `riscv64-unknown-elf-gcc` | 14.2.0，用于构建 RV64 内核和用户程序 |
| `riscv64-unknown-elf-ld` | GNU Binutils 2.45.50.20251209 |
| `qemu-system-riscv64`、OpenSBI | QEMU 10.2.1、OpenSBI 1.8，用于 `virt` 机器的系统级验证 |
| `gdb-multiarch` | 17.1，用于原版评分和远程内核调试 |
| `riscv64-linux-gnu-gcc`、`qemu-riscv64` | 用于执行系统调用和进程控制专项测试 |
| Codex、OpenSpec | 用于检查代码、组织需求和记录验收条件 |

## 三、实验整体逻辑分析

### 3.1 从用户进程启动到回收

本实验在前序实验的物理内存、异常入口和内核线程调度基础上引入用户进程。`proc_init` 建立 `idleproc` 和 `initproc`，`init_main` 再创建运行 `user_main` 的内核线程。练习 2 从链接进内核的 ELF 建立用户地址空间，构造初始 trapframe，通过 `__trapret` 和 `sret` 让该线程从用户程序入口开始执行。

```text
kern_init → proc_init → init_main → user_main
    → kernel_execve → do_execve → load_icode → __trapret → sret → 用户程序
用户程序 → ecall → __alltraps → trap → syscall → 内核服务
    ├─ fork  → do_fork → 复制地址空间与执行现场
    ├─ yield → do_yield → 请求调度
    ├─ kill  → do_kill  → 标记目标退出
    └─ exit  → do_exit  → 僵尸态 → 父进程 do_wait → 最终回收
```

以 `user/exit.c` 为例，父进程调用 `fork` 得到子 PID，子进程从同一处恢复但得到返回值 0。父进程调用 `waitpid(pid, &code)` 等待子进程。子进程执行 `exit(magic)` 后释放地址空间引用，记录退出码并唤醒等待者。父进程取回 `magic`，释放子进程的内核栈和 PCB。父进程自身退出后，`initproc` 完成最后一次回收。

### 3.2 两个负责模块的衔接

练习 1 建立用户态请求到内核服务的统一入口。`sys_*` 包装函数解释寄存器参数，具体进程语义由 `do_*` 函数执行。练习 4 实现退出、让出和终止，使用练习 2 提供的 `do_wait` 完成回收，并通过练习 3 创建的父子进程验证行为。`trap` 的用户态返回检查将系统调用、时钟中断和调度连接起来。

## 四、实验内容与实现

### 功能模块一 用户态系统调用

#### 模块功能描述

用户态封装按照实验约定把调用号放入 `a0`、最多五个参数放入 `a1` 至 `a5`，然后执行 `ecall`。异常入口将现场保存到当前进程的内核栈，`trap` 临时把 `current->tf` 指向这份 trapframe。`exception_handler` 识别用户态 `ecall`，将保存的 `epc` 增加 4 字节，从而在返回后执行下一条指令。

内核 `syscall` 先从 trapframe 取出调用号和参数，再检查数组边界与表项。处理结果写回同一个 trapframe 的 `a0`，返回汇编恢复该寄存器后，用户库取得结果。

```c
struct trapframe *tf = current->tf;
uintptr_t num = tf->gpr.a0;
uint64_t args[5] = {tf->gpr.a1, tf->gpr.a2, tf->gpr.a3,
                    tf->gpr.a4, tf->gpr.a5};
int ret = -E_INVAL;
if (num < NUM_SYSCALLS && syscalls[num] != NULL)
    ret = syscalls[num](args);
tf->gpr.a0 = (uintptr_t)(intptr_t)ret;
```

| 包装函数 | 转交的工作 |
| --- | --- |
| `sys_exit`、`sys_yield`、`sys_kill` | 调用 `do_exit`、`do_yield`、`do_kill` |
| `sys_fork` | 以标志 0、当前用户栈指针及 trapframe 调用 `do_fork` |
| `sys_wait` | 校验非空的退出码地址可写，再传递 PID 与地址 |
| `sys_exec` | 校验程序名与 ELF 字节范围可读，再传给 `do_execve` |
| `sys_getpid`、`sys_putc`、`sys_pgdir` | 取得当前 PID、输出一个字符、输出有效页表项 |

用户地址检查先验证 `current->mm`、长度和 `start + len` 是否回绕，再由 `user_mem_check` 按用户区间和 VMA 权限检查整段范围。`sys_pgdir` 调用的 `print_pgdir` 遍历 Sv39 页表，区分下级页表和叶项，输出虚拟地址、物理地址、页表级别和权限位。

#### 规格与提示词设计

规格先固定 U 态入口、调用号与寄存器约定，再描述可观察的结果。有效调用写回 `a0`，越界或空表项返回 `-E_INVAL`。`wait` 的退出码地址按写权限检查，`exec` 的输入按读权限检查。提示词明确列出涉及的源文件、各包装函数需要转交的参数和原有内核异常处理的约束，并将有效调用、非法编号、地址回绕及权限错误写成验收场景。

[练习 1 提示词设计](prompt-design.md#一练习-1-用户态系统调用)

#### 实现迭代过程

初次接入分发后，练习 2 和练习 4 的部分内核接口尚未接齐，完整构建在链接阶段报告 `do_wait`、`do_execve`、`do_yield` 和 `do_kill` 缺失。先让专项测试调用实际的异常处理和分发代码，以测试替身提供进程服务，核对调用号、参数、错误码和 `epc`。另外在模拟 Sv39 页表上验证页表输出，覆盖中间级叶项、根级大页及高地址符号扩展。随后在各模块集成后运行原版评分。

`sys_exec` 的 VMA 检查针对调用时的旧用户空间。当前 `do_execve` 先切换旧页表，再由 `load_icode` 使用传入的 ELF 指针，因此用户提供的镜像地址仍有生命周期问题。集成测试验证的是内核使用内嵌 ELF 启动用户程序的路径。

### 功能模块四 其他进程控制

#### 模块功能描述

`do_exit` 负责当前进程的前半段退出。它保护 `idleproc` 和 `initproc`。对于有用户地址空间的进程，先将 `satp` 切回内核页表并刷新 TLB，再解除 `current->mm` 引用。`mm_count_dec` 返回 0 时，依次调用 `exit_mmap`、`put_pgdir` 和 `mm_destroy`，分别撤销用户映射并清理下级页表、释放根页表、销毁 VMA 与 `mm_struct`。共享者继续持有的地址空间由最后一个引用者回收。

退出进程在本地中断保护下保存 `exit_code` 并进入 `PROC_ZOMBIE`。父进程若正在以 `WT_CHILD` 等待，则由 `wakeup_proc` 唤醒。退出者的子进程通过修改 `parent`、`cptr`、`optr` 和 `yptr` 过继给 `initproc`。过继的子进程已经是僵尸且 `initproc` 正在等待时，同样需要唤醒。退出者随后调用 `schedule()`。它执行到这里仍占用自己的内核栈，父进程或 `initproc` 在 `do_wait` 中读取退出码、解除 PID 哈希和链表关系，最后释放内核栈与 PCB。

```c
current->state = PROC_ZOMBIE;
current->exit_code = error_code;
if (current->parent != NULL &&
    current->parent->state == PROC_SLEEPING &&
    current->parent->wait_state == WT_CHILD)
    wakeup_proc(current->parent);
```

`do_yield` 设置 `current->need_resched` 并返回 0。`do_kill` 在本地中断保护下查找合法目标、设置 `PF_EXITING`，并唤醒处于可中断睡眠的目标。任务已经退出、已经收到终止请求或属于受保护进程时返回 `-E_INVAL`。等待中的目标在被唤醒后检查该标记，运行中的用户进程则在 trap 返回路径检查，随后在自己的上下文中执行 `do_exit(-E_KILLED)`。

时钟中断重新设置计时事件、更新 tick 并请求重调度。`trap` 在用户态返回路径先按需调用 `schedule()`，恢复执行后再检查 `PF_EXITING`。这样在调度切换期间收到终止请求的进程也会在恢复用户执行前退出。

```c
if (!in_kernel) {
    if (current->need_resched)
        schedule();
    if (current->flags & PF_EXITING)
        do_exit(-E_KILLED);
}
```

#### 规格与提示词设计

将退出拆成两个可以独立验收的阶段。退出者释放地址空间引用、保存退出码、通知等待者并交出 CPU。等待者负责最后的 PCB 和内核栈回收。提示词按现有 `proc_struct`、等待状态和引用计数定义可检查的约束，要求覆盖共享地址空间、僵尸孤儿、重复终止、可中断睡眠，以及调度期间目标收到终止请求的情况。集成验收使用原版 `make grade` 的行为检查和内核断言。

[练习 4 提示词设计](prompt-design.md#二练习-4-其他进程控制)

#### 实现迭代过程

| 联调现象 | 原因与处理 |
| --- | --- |
| `spin` 的子进程忙等后，父进程无法继续执行终止请求 | 时钟路径原先只更新计数。加入 `need_resched` 请求，由用户态 trap 的返回路径调用调度器。 |
| 进程在一次调度切换期间收到终止请求 | 将 `PF_EXITING` 检查放在 `schedule()` 返回后，使用专项测试模拟该时序。 |
| 内核线程装载首个用户程序时，预留的 trapframe 可能被覆盖 | 内核栈向低地址增长。无显式栈指针的线程从预留帧起始地址开始使用栈，给后续装载保留 trapframe。 |
| 用户进程回收完毕后，`init_main` 返回会走到受保护的退出路径 | 保留 `initproc`，让它进入睡眠，由调度器继续运行 `idleproc`。 |
| 原版评分在工具链和启动环境间存在差异 | `divzero` 单独用 `-O0` 保留实际除法指令，评分首次构建即启用 `DEBUG_GRADE`，启动标识使用评分所需的 `default_pmm_manager`，其分配回调仍为 Best Fit。QEMU 启动适配见第五节。 |

## 五、测试与验证

### 5.1 构建与原版评分

在 `321c06e` 的 Lab 5 源码上运行原版 `make grade`。评分注入进程创建、系统调用和进程控制的内核自检，并运行 13 个用户程序。行为检查和启动输出检查全部为 `OK`，评分进程返回 0。

```text
exit:                    (2.4s)
  -check result:                             OK
  -check output:                             OK
spin:                    (2.2s)
  -check result:                             OK
  -check output:                             OK
forktest:                (2.2s)
  -check result:                             OK
  -check output:                             OK
Total Score: 130/130
```

`exit` 校验父进程取回的退出码及重复等待的错误，`spin` 校验忙等子进程可以被终止并回收，`forktest` 校验批量创建和回收。原始验证使用 QEMU 10.2.1，启动时通过 `QEMU` 命令的包装将评分脚本中的 `-device loader` 替换为 `-kernel bin/ucore.img`，使 OpenSBI 获得内核入口。后续集成的 `2365028` 在评分脚本中直接使用 `-kernel`。GDB 调试连接使用本机端口 `1234`。

报告提交前在 `2365028` 的源码上再次运行原版 `make grade`，同样通过 13 个用例，得分 130/130。

### 5.2 专项测试与运行观察

| 验证项目 | 实际结果 |
| --- | --- |
| `sh lab5/tests/syscall/run.sh` | 通过，核对分发入口、包装函数、非法编号、指针权限及 Sv39 页表遍历。 |
| `sh lab5/tests/process-control/run.sh` | 通过，覆盖共享 `mm`、最后引用回收、终止边界、等待者唤醒、孤儿过继和调度后的退出检查。 |
| 单独运行 `waitkill` | 成功终止等待中的父进程及忙等子进程，完成 `initproc` 回收检查。 |
| 单独运行 `forktree` | 输出 31 个进程节点，完成 `initproc` 回收检查。 |

专项测试在 RISC-V 用户态模拟环境执行实际的部分内核代码，并用替身控制页表切换、调度等环境依赖。用户程序的系统行为以全系统 QEMU 的评分及单独运行结果为依据。

| 观察位置 | 实测结果 |
| --- | --- |
| `hello` 的 `getpid` 进入及离开内核分发 | `cause=8`，`epc-4` 处为 `ecall`。同一 trapframe 的 `a0` 从调用号 `18` 变为返回值 `2`。 |
| `spin` 的 `do_kill` 和 `do_exit` 断点 | PID 2 请求终止 PID 3。随后 PID 3 在自己的上下文中以 `-9` 退出。 |
| `exit` 的终端输出 | 依次打印 `waitpid 3 ok.`、`exit pass.`、`init check memory pass.`。最后一项对应 `init_main` 的进程计数和链表一致性检查。 |

## 六、实验总结与收获

### 对操作系统的理解

| OS 原理 | 本实验中的对应机制 |
| --- | --- |
| 特权级与系统调用 | `ecall` 提交受控请求，内核依据 trapframe 分发，`sret` 恢复用户执行。用户指针须核对访问范围和权限。 |
| 调度上下文与异常现场 | `switch_to` 切换内核执行所需的 `context`，trap 返回汇编恢复异常进入前的通用寄存器和返回状态。 |
| 地址空间与页表一致性 | 进程退出时先切换根页表并刷新 TLB，再按引用计数释放旧地址空间。 |
| 进程生命周期与同步 | `WT_CHILD` 使父进程在等待时睡眠，子进程退出后唤醒等待者。僵尸状态保留退出码，最终回收由另一进程完成。 |

原始验证基线 `321c06e` 的普通 `fork` 立即复制已映射的用户页。后续同组在 `2365028` 集成 COW 扩展，普通 `fork` 可以先共享映射，等写入引起缺页时再完成复制或恢复独占页权限。本报告的练习 1、4 继续使用既有的分发、调度和回收接口。当前进程状态和链表更新依赖单核本地中断保护，多核并发下的锁与跨核 TLB 同步是进一步学习的内容。

### AI 协作开发的经验

接口任务适合先明确寄存器约定、指针权限、返回值及失败行为，再用小测试验证各包装函数。生命周期任务需要先写清资源归属和状态变化，尤其是退出者与等待者各自释放什么，以及在调度期间收到终止请求后应从哪里继续。把正常路径和边界时序写入 OpenSpec 后，可以分别用专项断言、GDB 断点和原版系统评分验证，定位问题时也能区分实现缺陷、模块依赖和运行环境差异。
