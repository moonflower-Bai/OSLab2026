# Lab 5 提示词设计

本文对应 Lab 5 实验报告中的练习 1～4 及 Challenge（COW）。每项任务先说明任务拆分和约束依据，再给出按实际实现与验证重新编写的实现提示词、验收提示词及联调修订。

## 一、练习 1 用户态系统调用

### 1.1 设计思路

将任务分为异常入口、系统调用分发和服务包装三个部分。异常入口只负责识别 U 态 `ecall` 和推进返回地址。分发器负责读写 trapframe 中的寄存器。各包装函数负责解释参数、检查用户地址，并调用对应的进程服务。这样的分工允许在其他练习尚未完成时，用替身验证系统调用的接口行为。

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| 使用 U 态 `ecall` 作为入口，`epc` 增加 4 字节 | 特权级与异常原因共同决定处理路径，返回地址在分发前推进也关系到 `fork` 复制后的子进程执行位置。 |
| `a0` 传调用号及返回值，`a1` 至 `a5` 传参数 | ABI 由项目的用户库和 trapframe 约定。测试可以直接构造保存帧并检查寄存器。 |
| 分发表先检查边界和空项 | 编号来自用户态。有效编号范围内仍可能存在空项，需要分别覆盖两种输入。 |
| `wait` 验证可写范围，`exec` 验证可读范围 | 两者的数据方向不同。检查必须覆盖整个区间及地址回绕，同时记录 ELF 指针切换页表后的生命周期属于装载接口的责任。 |
| 保留系统级验证阶段 | 分发专项测试可以确认参数和返回值，进程控制与 ELF 装载的协作需要运行实际内核。 |

### 1.2 实现提示词

```markdown
#### 任务与上下文

为 OSLab 的 Lab 5 接通用户态系统调用。先对照 `user/libs/syscall.c`、`libs/unistd.h`、`kern/trap/trapentry.S` 和 `kern/trap/trap.c`，确认用户库寄存器约定、保存帧和 C 语言入口。使用基线的进程与内存管理接口，修改 `kern/trap/trap.c`、`kern/syscall/syscall.c` 中的分发和包装逻辑，并在 `kern/mm/pmm.c` 补齐 `sys_pgdir` 依赖的页表输出。

#### 功能约束

1. 在 `exception_handler` 中同时检查异常来源和 `CAUSE_USER_ECALL`。仅在该路径将 `tf->epc` 加 4，再调用内核 `syscall`。其他异常按现有分支处理，包括内核断点的指令长度处理。
2. 在 `syscall` 中使用 `current->tf`。读取 `a0` 的编号和 `a1` 至 `a5` 的参数，检查编号范围及表项，再调用包装函数。越界和空表项返回 `-E_INVAL`，所有可返回的结果写回该帧的 `a0`，负错误码按 RV64 寄存器宽度传递。
3. `sys_exit` 转交退出码。`sys_fork` 以标志 0、保存的用户 `sp` 和当前 trapframe 调用 `do_fork`。`sys_yield` 与 `sys_kill` 转交进程控制请求。`sys_getpid` 返回当前 PID。`sys_putc` 输出一个字符并返回 0。
4. `sys_wait` 传递 PID 和退出码地址，允许空退出码指针。非空时验证整个 `sizeof(int)` 范围可写。`sys_exec` 按顺序传递名称、名称长度、镜像地址和镜像大小。两个输入分别校验为可读。范围检查应处理缺少用户 `mm`、长度为零、地址加法回绕以及 VMA 权限不符。检查失败返回 `-E_INVAL`。
5. `sys_pgdir` 调用 `print_pgdir` 并返回 0。遍历时判断 PTE 有效位以及中间级叶项，按 Sv39 规则表示高地址，输出虚拟地址、物理地址、级别和权限。

#### 交付与集成边界

给出实际变更、系统调用号和参数约定、验证结果以及仍依赖的内核接口。`do_fork`、`do_wait` 和 `do_execve` 的实现由对应练习提供。用户地址通过 VMA 检查后，仍要由装载实现确认 ELF 数据在地址空间切换期间可用。将该条件列为联调检查项。
```

### 1.3 验收提示词

```markdown
使用 RISC-V 用户态测试环境执行实际的系统调用分发和异常处理代码。尚未接齐的进程服务由受控替身提供。替身记录调用次数、入参及返回值，避免仅凭打印信息判断分发正确。

| 场景 | 应观察到的结果 |
| --- | --- |
| 用户态 `getpid` 从 `epc = 0x1000` 进入 | 处理后 `epc = 0x1004`，`a0` 为当前 PID。 |
| 空表项、越界编号和负编号 | 返回 `-E_INVAL`，服务替身没有被调用。 |
| `fork`、`exit`、`wait`、`exec` 等包装器 | 替身收到约定参数及当前保存帧，返回值传回 `a0`。 |
| `wait` 的空指针、不可写范围和回绕地址 | 空指针按接口约定传递，其他非法范围拒绝且不调用下游服务。 |
| `exec` 的有效输入和越界输入 | 两段有效范围按读权限检查并传递，名称或镜像越界时返回 `-E_INVAL`。 |
| 内核压缩断点 | 沿原有内核异常分支处理，返回地址按真实指令长度推进。 |
| 页表输出 | 模拟页表包含中间级叶项、根级大页和高地址映射，遍历输出应与构造的映射一致。 |

运行 `sh lab5/tests/syscall/run.sh`。待其他模块接齐后，用原版 `make grade` 验证用户程序的实际调用路径，记录专项测试和全系统评分各自的结果。
```

### 1.4 联调反馈与修订

初次集成时 `do_wait`、`do_execve`、`do_yield` 和 `do_kill` 仍缺失，构建停在链接阶段。因此验收分为专项和全系统两步。专项以实际分发函数和测试替身验证寄存器、参数及错误码，随后补上模拟页表的输出检查。模块接齐后，`hello` 的 GDB 观察确认 `ecall` 原因码为 8、调用号 `a0=18`，分发结束后 `a0=2`。

用户态 `SYS_exec` 的输入检查仍以调用时的旧用户地址空间为准。合并版的 `do_execve` 会在读取镜像前切换旧页表，因此仍需单独验证旧用户地址中 ELF 的可读性。已通过的系统评分覆盖内核使用内嵌 ELF 启动用户程序。

## 二、练习 2 加载应用程序并执行

### 2.1 设计思路

将第一个用户进程的启动链路拆分为“PCB 初始化与启动收尾”、“程序选择与用户态切换”、“地址空间替换与 ELF 装载”以及“子进程等待与僵尸回收”四个部分。`kernel_execve` 不采用内核态 `ebreak` 取巧路径，而是直接调用 `do_execve` 后把 `sp` 指向 `current->tf` 并跳转 `__trapret`，从而沿标准 `RESTORE_ALL` 与 `sret` 进入用户态。

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| `alloc_proc()` 显式清零/初始化 Lab 5 字段并保持 `pgdir = boot_pgdir_pa` | 未注册 PCB 在 `proc_init` 和 `kernel_thread` 之前必须有确定的初始状态。 |
| `kernel_execve` 直接调用 `do_execve`，成功后切 `sp` 到 `current->tf` 并跳 `__trapret` | 复用 trap 返回路径首次从 S 态进入 U 态，避免依赖内核 `ebreak` 系统调用模拟。 |
| `do_execve` 先校验并复制程序名，再切回 `boot_pgdir_pa` 并回收旧 `mm` | 保证切换页表前已完成旧用户空间名称读取，且旧地址空间不会泄漏。 |
| `load_icode` 校验 ELF、按段建 VMA 与页映射、建栈后再切换 `satp` 与设置 trapframe | 保证装载失败可按逆序完整回滚；`sstatus` 清除 `SPP/SIE`、置位 `SPIE` 并保留 `SUM`。 |
| `do_wait` 先校验可写 `code_store`，再区分指定 `pid` 与 `pid == 0` 处理等待和回收 | 覆盖正常回收、无匹配子进程（`-E_BAD_PROC`）和带 `PF_EXITING` 醒来等分支。 |

### 2.2 实现提示词

```markdown
#### 任务与上下文

在 Lab 5 的 `kern/process/proc.c` 中完善 `alloc_proc()`、`init_main()`、`user_main()`、`kernel_execve()`、`do_execve()`、`load_icode()` 和 `do_wait()`。先对照 `proc_struct`、`mm_struct`、`vma_struct`、`trapframe`、`elfhdr`/`proghdr`、`KERNEL_EXECVE`/`KERNEL_EXECVE2` 宏及 `pmm`/`vmm` 既有接口，不修改 `copy_mm()`/`dup_mmap()`/`copy_range()`，不修改 `do_exit()`/`do_yield()`/`do_kill()`，也不更改系统调用 ABI 或 trap 入口。

#### 启动链与等待回收

1. `alloc_proc()` 保留清零并显式初始化 `mm = NULL`、`tf = NULL`、`wait_state = 0`、`exit_code = 0`、`cptr = yptr = optr = NULL` 和内核页目录 `pgdir`。
2. `init_main()` 创建 `user_main` 内核线程，循环调用 `do_wait(0, NULL)` 并让出 CPU；所有子进程退出后检查 `initproc` 无子进程、`nr_process == 2` 且 `proc_list` 仅剩 `initproc`，打印 `all user-mode processes have quit.` 和 `init check memory pass.`。
3. `user_main()` 在定义 `TEST` 宏时调用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`，否则调用 `KERNEL_EXECVE(exit)`；失败则 `panic`。
4. `do_wait(int pid, int *code_store)` 在 `code_store != NULL` 时校验 `sizeof(int)` 写权限。`pid != 0` 查找子进程且 `parent == current`；`pid == 0` 遍历 `current->cptr`。无匹配子进程返回 `-E_BAD_PROC`；有未退出子进程则置 `PROC_SLEEPING` / `WT_CHILD` 并 `schedule()`，醒来后若带 `PF_EXITING` 则退出。找到僵尸后拒绝 `idleproc`/`initproc`，写回退出码并在关中断保护下 `unhash_proc`、`remove_links`，最后释放内核栈和 PCB。

#### ELF 装载与用户态切换

1. `kernel_execve()` 调用 `do_execve()`；成功后通过内联汇编将 `sp` 指向 `current->tf` 并跳转 `__trapret`，失败原样返回错误码。
2. `do_execve()` 用 `user_mem_check()` 校验并复制程序名（截断到 `PROC_NAME_LEN`）；若存在旧 `mm`，先切换 `satp` 回 `boot_pgdir_pa` 并执行 `sfence.vma`，递减引用计数并在归零时依次 `exit_mmap`、`put_pgdir`、`mm_destroy`。随后调用 `load_icode()`，成功则 `set_proc_name()`，失败则调用 `do_exit()`。
3. `load_icode()` 要求 `current->mm == NULL`，校验 ELF magic、程序头表范围及各 `PT_LOAD` 的 `p_filesz <= p_memsz`、文件范围与用户地址范围；依次创建 `mm`、建立页目录、按段 `mm_map` 并通过 `pgdir_alloc_page` 复制文件数据与清零 BSS；映射用户栈 `[USTACKTOP - USTACKSIZE, USTACKTOP)` 并预分配栈顶 4 页；最后置 `mm_count = 1`、更新 `current->pgdir` 与 Sv39 `satp` 并 `sfence.vma`，配置 trapframe 的 `gpr.sp = USTACKTOP`、`epc = e_entry`、`status`（清 `SPP`/`SIE`，置 `SPIE`，保留 `SUM`）。任何失败按逆序释放页映射、页目录和 `mm`。
```

### 2.3 验收提示词

```markdown
新增 `lab5/tests/userprocess/` 独立测试，以自定义 `kern_init` 链接实际 `pmm.c`、`vmm.c`、`proc.c`、调度器和 trap 入口，在 QEMU virt 的 S 态运行并检查以下场景：

| 场景 | 应观察到的结果 |
| --- | --- |
| `alloc_proc` 与 `kernel_thread` | 未注册 PCB 字段清零且 `pgdir == boot_pgdir_pa`；内核线程 `s0`/`s1`/`epc`/`status`/`context` 符合约定。 |
| `do_wait` 僵尸回收与错误码 | 子进程置为 `PROC_ZOMBIE` 后可取回退出码并释放内核栈与 PCB；`do_wait(9999, NULL)` 与 `do_wait(-1, NULL)` 返回 `-E_BAD_PROC`。 |
| `load_icode` 边界拒绝 | 空二进制、错误 magic、`p_filesz > p_memsz` 均返回错误且不残留 `mm`。 |
| 合成 ELF 装载与权限 | R-X 代码段、RW 数据段与 BSS 清零正确；PTE 的 `U/R/W/X` 与 VMA 权限一致；用户栈顶 4 页已映射；`satp` 与 `status` 符合约定。 |
| `do_execve` 与首次进入 U 态 | 支持内核线程首次装载及用户指针传参替换旧 `mm`；最后通过 `kernel_execve` 经 `__trapret` 与 `sret` 执行用户页 `ecall`，在 S 态捕获 `CAUSE_USER_ECALL` 并输出 `M2 USER MODE PASS`。 |

运行 `sh lab5/tests/userprocess/run.sh`，如实记录尚未接齐模块四（`do_kill`/`do_yield`）时的完整内核链接边界。
```

### 2.4 联调反馈与修订

| 实际现象 | 提示词补充的要求 | 验证依据 |
| --- | --- | --- |
| 宿主机使用 `riscv64-amd-linux-gcc` 默认启用 PIE，内核启动代码出现 GOT 依赖 | 测试脚本显式传递 `-fno-pie -fno-pic` 编译内核启动与测试代码。 | `lab5/tests/userprocess/run.sh` 编译并在 QEMU 正常运行。 |
| `kernel_execve` 若尝试复用内核 `ebreak` 需要额外 trap 分支 | 明确要求直接调用 `do_execve` 后切 `sp` 至 `current->tf` 并跳转 `__trapret`。 | `M2 USER MODE PASS` 在 U 态成功触发 `CAUSE_USER_ECALL`。 |
| 模块四尚未合入时，完整内核链接报 `do_kill`/`do_yield` 未定义 | 在验收记录中区分“独立模块测试通过”与“完整内核链接待模块四”。 | `userprocess` 专项通过；模块四合入后 `make grade` 130/130。 |

## 三、练习 3 用户进程地址空间复制

### 3.1 设计思路

把 `fork` 的地址空间复制拆成策略、布局和页三层。`copy_mm` 决定内核线程跳过、`CLONE_VM` 共享还是普通 fork 复制；`dup_mmap` 按 VMA 复制区间和权限；`copy_range` 只处理页对齐区间内的有效页。先固定失败回滚的资源所有权，再固定父子进程的返回值和 trapframe 约定，避免把“复制成功”与“进程可运行”混为一谈。

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| 内核线程不建立用户 `mm`，`CLONE_VM` 共享并增加引用，普通 fork 新建 `mm` 和页目录 | 三条路径的资源所有权不同，必须在同一接口内区分。 |
| `mm_create` 后计数为 0，`dup_mmap` 成功后再加一 | `exit_mmap` 和 `mm_destroy` 都以计数为 0 为前置条件，决定回滚顺序。 |
| 先 `mm_map` 再 `copy_range` | 已复制的页必须有 VMA 覆盖，失败回滚才能按区间回收。 |
| 逐页检查源 PTE，跳过无页表区间和未映射页 | VMA 允许稀疏映射，不能按 VMA 长度假设页都存在。 |
| 保持 `PTE_USER` 权限并分配独立物理页 | 子进程必须能独立读写，且写操作不能影响父进程。 |
| `share` 参数保留但不启用 | 本练习交付独立复制，COW 由后续扩展实现。 |

### 3.2 实现提示词

```markdown
#### 任务与上下文

在 Lab 5 的 `kern/process/proc.c` 实现 `copy_mm`，在 `kern/mm/vmm.c` 实现 `dup_mmap`，在 `kern/mm/pmm.c` 实现 `copy_range`。先核对 `do_fork`、`alloc_proc`、`mm_create`、`setup_pgdir`、`copy_thread` 的既有约定，不重写 `do_fork` 的调度和进程树流程。

#### 地址空间策略

1. `current->mm == NULL` 时直接返回 0，保持内核线程的 `proc->mm == NULL` 和内核页目录。
2. 带 `CLONE_VM` 时在 `lock_mm` 保护下增加父 `mm` 引用计数，让新进程共享同一 `mm` 和页表，`proc->pgdir` 使用 `PADDR(oldmm->pgdir)`。
3. 普通 fork 先 `mm_create`、`setup_pgdir`，再在 `lock_mm(oldmm)` 下调用 `dup_mmap`；成功后把新 `mm` 计数加一。

#### VMA 与页复制

1. `dup_mmap` 按源 `mmap_list` 顺序遍历，对每个 VMA 调用 `mm_map` 复制区间和权限，再调用 `copy_range` 复制该区间。
2. `copy_range` 对页对齐区间逐页执行：源地址无页表时跳过整个 `PTSIZE`；源 PTE 无效时跳过该页；有效时分配新页、复制整页，并用源 PTE 的 `PTE_USER` 权限调用 `page_insert`。
3. 分配或映射失败返回 `-E_NO_MEM`，释放本函数刚分配但尚未映射的页；已复制的部分由调用者回滚。

#### 失败回滚与集成

1. `dup_mmap` 失败时立即返回，不自行清理；`copy_mm` 依次调用 `exit_mmap`、`put_pgdir`、`mm_destroy`，再返回错误。
2. 回滚时新 `mm` 的计数必须仍为 0；`do_fork` 随后沿既有失败路径释放内核栈和 PCB。
3. 核对子进程 `a0 == 0`、用户 `sp` 和 `epc` 保持 `fork` 语义；`share` 固定传 0，不实现 COW。
```

### 3.3 验收提示词

```markdown
使用链接实际 `pmm.c`、`vmm.c`、`proc.c` 的独立测试，在 QEMU 的 S 态运行，避免只检查返回值。

| 场景 | 应观察到的结果 |
| --- | --- |
| VMA 内有 2 个已映射页、1 个未映射页，另有空 VMA | 目标 VMA 数量、顺序、区间和权限与源一致；已映射页被复制，未映射页和空 VMA 不建立映射。 |
| 复制后的页写入 | 目标页与源页物理地址不同，内容初始一致；写入后父进程同一虚拟地址不变。 |
| 普通 `do_fork` | 子进程得到独立 `mm`、独立页表和 `mm_count == 1`，`a0 == 0`，`sp`、`epc` 符合 fork 语义。 |
| `CLONE_VM` | 子进程与父进程共享同一 `mm` 和页表，引用计数增加一次。 |
| 内核线程路径 | 不建立用户 `mm`，继续使用内核页目录。 |

运行 `sh lab5/tests/mmcopy/run.sh`，确认输出 `M3 TEST START` 与 `M3 TEST PASS`。分配失败注入未覆盖时如实说明，不把代码审查写成运行验证。
```

### 3.4 联调反馈与修订

| 实际现象 | 提示词补充的要求 | 验证依据 |
| --- | --- | --- |
| `copy_mm` 仍是占位实现，`fork` 直接返回错误 | 先实现三条路径，再用独立测试验证新 `mm` 和页表。 | 普通 `do_fork` 测试通过。 |
| `dup_mmap` 未实现导致链接失败 | 按 `vmm.c` 标记补齐函数，并把 VMA 登记与页复制拆成两步。 | 目标 VMA 顺序、区间和权限检查通过。 |
| `copy_range` 使用 `false`、`kmalloc` 类型时缺少声明 | 按目标文件逐个编译，先补齐头文件和类型。 | 三个目标文件编译成功。 |
| 子进程返回非 0 或父进程页被改写 | 核对 `copy_thread` 的 `a0 = 0`、独立页分配和 `PTE_USER` 权限，加入写入隔离检查。 | 页内容隔离和 fork 返回值断言通过。 |
| 回滚路径触发 `mm_count == 0` 断言 | 把 `mm_count_inc` 放在 `dup_mmap` 成功之后。 | 失败路径代码审查与回滚顺序核对。 |

## 四、练习 4 其他进程控制

### 4.1 设计思路

先规定每类资源由谁释放，再规定进程状态与唤醒时序。`do_exit` 可以解除退出者对用户地址空间的引用，但执行退出代码时仍依赖当前内核栈，PCB 也保存了父进程要读取的退出码。因此，退出者负责进入僵尸态并通知等待者，`do_wait` 承担最终回收。

| 设计决定 | 写入提示词的理由 |
| --- | --- |
| 先切离旧页表，最后一个 `mm` 引用才回收地址空间 | 防止执行中的 CPU 使用将被释放的页表，保留其他进程共享的映射。 |
| 同时更新退出状态、父子指针和唤醒条件 | 父进程可以立即发现僵尸，过继的子进程也能由 `initproc` 正确等待。 |
| `kill` 设置退出请求，按等待状态决定是否唤醒 | 目标进程在自己的上下文结束。可中断睡眠需要被唤醒，不可中断睡眠继续等待。 |
| `yield` 和时钟都通过 `need_resched` 接入返回路径 | 主动让出和用户态忙等都能触发调度，调度恢复后还有机会处理新收到的终止请求。 |

### 4.2 实现提示词

```markdown
#### 任务与上下文

在 Lab 5 的 `kern/process/proc.c` 实现 `do_exit`、`do_yield` 和 `do_kill`，在 `kern/trap/trap.c` 接入时钟调度和返回前的退出检查。复用已有的 `schedule`、`wakeup_proc`、PID 查找、地址空间回收和练习 2 的 `do_wait`。结合练习 3 的普通 fork 运行父子进程测试。

#### 退出与回收

1. 保护 `idleproc` 和 `initproc` 的退出路径。普通进程拥有 `mm` 时，先切换到 `boot_pgdir_pa` 并刷新 TLB，再解除当前进程的 `mm` 引用。引用归零时按 `exit_mmap → put_pgdir → mm_destroy` 的顺序回收。
2. 在本地中断保护下把当前进程设为 `PROC_ZOMBIE`，保存 `exit_code`。父进程处于 `PROC_SLEEPING` 且以 `WT_CHILD` 等待时唤醒父进程。
3. 遍历退出者的子链表，将子进程过继给 `initproc`，使 `parent`、`cptr`、`optr`、`yptr` 相互一致。当过继对象已经是僵尸且 `initproc` 正在等待子进程时，唤醒 `initproc`。
4. 恢复进入临界区前的中断状态，调用 `schedule()` 交出 CPU。内核栈和 PCB 交给 `do_wait` 回收。若僵尸被再次调度到退出函数后续语句，使用内核断言或错误报告暴露状态问题。

#### 让出与终止

1. `do_yield` 设置 `current->need_resched` 并返回 0。时钟中断更新时间并安排下一次事件，同时为存在的当前进程设置重调度标记，保证忙等用户进程也能让出 CPU。
2. `do_kill` 在本地中断保护下按 PID 查找目标。目标不存在、受保护、已是僵尸或已收到退出请求时返回 `-E_INVAL`。对有效目标设置 `PF_EXITING`，仅在目标处于可中断睡眠时唤醒，成功返回 0。
3. 等待中的目标恢复后由 `do_wait` 检查 `PF_EXITING`。从 U 态进入的 trap 在返回前先按需完成 `schedule()`，再读取当前进程的退出标记。若标记已设置，调用 `do_exit(-E_KILLED)`，覆盖调度期间收到请求的情况。

#### 集成约束

核对内核线程初始栈与预留 trapframe 的边界，以及 `initproc` 回收完子进程后留在内核的行为。沿用原版评分脚本、测试程序和断言。工具链或 QEMU 启动差异通过构建和运行配置处理，记录变更的触发条件。
```

### 4.3 验收提示词

```markdown
对进程控制代码执行专项测试，用替身记录切换 `satp`、刷新 TLB、内存释放、唤醒和调度的调用。对进程关系检查双向指针，对共享资源分别观察引用仍存在和引用清零两种状态。

| 场景 | 应观察到的结果 |
| --- | --- |
| 普通进程持有最后一个 `mm` 引用 | 切回内核页表并刷新 TLB，按序释放映射、根页表及 `mm`，保存退出码并进入僵尸态。 |
| 两个进程共享一个 `mm`，其中一个退出 | 引用计数由 2 减到 1，另一个进程的地址空间仍保留，释放函数未执行。 |
| 父进程或 `initproc` 正在等待 | 退出状态对等待者可见，已成为僵尸的孤儿过继后触发对应唤醒。 |
| 非法 PID、已退出或重复 `kill` | 返回 `-E_INVAL`。有效目标收到 `PF_EXITING`，只有可中断睡眠会被唤醒。 |
| 时钟中断与用户态返回 | 时钟更新并设置 `need_resched`。在模拟 `schedule()` 内设置 `PF_EXITING` 后，用户态恢复前以 `-E_KILLED` 退出。 |
| 内核线程初始化栈 | 默认 `sp` 位于保留 trapframe 的起始地址，显式用户 `sp` 原样保留。 |

运行 `sh lab5/tests/process-control/run.sh`。使用原版 `make grade` 验证 `exit` 的退出码与二次等待、`yield` 的返回，以及 `spin` 的时钟抢占、终止与回收。报告专项测试输出、原版评分及所用 QEMU 启动参数。
```

### 4.4 联调反馈与修订

| 实际现象 | 提示词补充的要求 | 验证依据 |
| --- | --- | --- |
| `spin` 子进程忙等后，父进程拿不到 CPU | 把时钟中断设置重调度标记写成验收条件，并要求在 `schedule()` 后处理终止请求。 | `spin` 通过，时钟专项测试观察到 `do_exit(-E_KILLED)` 在恢复用户态之前执行。 |
| 首个用户进程装载时，内核栈可能覆盖预留帧 | 检查内核线程初始 `sp` 与 trapframe 边界，保留显式传入的用户栈。 | 内核线程栈边界专项断言和用户程序实际启动通过。 |
| `init_main` 完成回收后若直接返回，会进入受保护的退出路径 | 要求 `initproc` 完成一致性检查后睡眠，将 CPU 交回 `idleproc`。 | `exit` 输出 `all user-mode processes have quit.` 和 `init check memory pass.`，普通内核之后仍能处理时钟中断。 |
| 原版评分依赖除法指令结果、启动标识和结束断点 | 仅对 `divzero` 关闭优化，保留物理页分配器的 Best Fit 回调，以评分预期的名称输出启动标识，并在评分第一次构建时启用 `DEBUG_GRADE`。QEMU 10.2.1 的启动包装将镜像加载改为 `-kernel`。 | 集成版原版评分 13 项全部通过，`Total Score: 130/130`。 |

## 五、Challenge 写时复制（COW）

### 5.1 设计思路

在已完成基础题的基础上，将普通 `fork()` 的整页深拷贝改造为按需写时复制（COW）。设计的核心在于先用 Sv39 保留软件位 `PTE_COW` 严格区分“可写共享页”与“真正只读页”，再以“页表权限状态机 + 5 条权限/TLB 不变量 + `mm_lock` 串行两阶段写回”约束所有读写与回收路径，从而同时解决性能共享、内核代写缺页、OOM 泄漏和 Dirty COW 类 TOCTOU 竞态。

| 需要固定的约束 | 写入提示词的理由 |
| --- | --- |
| 在 `mmu.h` 定义 `PTE_COW = 0x100`（不纳入 `PTE_USER`） | 仅靠 `VM_WRITE` 与 `!PTE_W` 无法区分可写 VMA 内的显式只读 PTE 与 COW 页。 |
| `copy_range(..., share=1)` 先降级父 PTE 再插入子 PTE，并支持失败回滚 | 父进程返回后不得命中旧可写 TLB；`page_insert` 失败时必须恢复父 PTE 并刷新 TLB。 |
| `do_pgfault` 与 `copy_to_user` 共用 `ensure_user_page_writable_locked` | 统一锁内校验范围、VMA `VM_WRITE`、非栈保护页及 `PTE_COW`，实现 `ref == 1` 零分配恢复与 `ref > 1` 分裂拷贝。 |
| `copy_to_user` 持 `mm_lock` 两阶段执行，第二阶段写入前重查 PTE | 消除“权限检查/COW 解除”与“写入物理页”之间的 TOCTOU 竞态窗口，并保证跨页部分失败不写入任何字节。 |
| 修复 `do_fork` `bad_mm` 与 `exit_range` `pd0` 全扫描 | 确保 `MAX_PROCESS` 超限与多 VMA 共享页目录场景下零物理页与页表页泄漏。 |
| 构造 Dirty COW 等价复现与对照测试 | uCore 无文件页缓存与 `madvise`，需通过 TOCTOU 模型对照验证漏洞复现与四层防御拦截。 |

### 5.2 实现提示词

```markdown
#### 任务与上下文

在 Lab 5 基础题之上，修改 `lab5/kern/mm/mmu.h`、`pmm.c`、`vmm.h`、`vmm.c`、`kern/trap/trap.c` 和 `kern/process/proc.c`，实现普通用户进程 `fork()` 的写时复制（COW）机制。不实现按需分页或换页，不改变 `CLONE_VM` 语义，不修改外部系统调用 ABI。

#### COW 共享与写缺页处理

1. 在 `mmu.h` 定义 `#define PTE_COW 0x100`。`dup_mmap()` 调用 `copy_range(..., 1)`。
2. `copy_range(..., share=1)` 对有效源页分类处理：带 `PTE_W` 时先将父 PTE 改写为 `(perm & ~PTE_W) | PTE_COW` 并 `tlb_invalidate(from, start)`，再为子进程建立相同物理页映射（失败则恢复父 PTE 并刷新 TLB）；已带 `PTE_COW` 或真正只读页直接共享映射；`share == 0` 保留深拷贝语义。
3. 在 `trap.c` 的 `exception_handler()` 中拦截用户态 `CAUSE_STORE_PAGE_FAULT`，调用 `do_pgfault(current->mm, tf->cause, tf->tval)`；返回 `0` 时不递增 `tf->epc` 直接重试存储指令，返回非 `0` 时打印现场并 `do_exit(-E_KILLED)`。
4. 在 `vmm.c` 实现 `ensure_user_page_writable_locked()` 与 `do_pgfault()`：持 `mm_lock` 校验地址范围、VMA 含 `VM_WRITE`、非栈保护页、当前 PTE 含 `PTE_V | PTE_U` 且不同时存在 `PTE_W` 与 `PTE_COW`。对 `PTE_COW` 页在关中断下检查 `page_ref(page)`：`== 1` 时原地置 `PTE_W` 清 `PTE_COW` 并 `tlb_invalidate`（0 分配）；`> 1` 时分配新页拷贝 4 KiB 并调用 `page_insert` 切换映射。对真正只读页与未映射页返回 `-E_INVAL`。

#### 内核安全写回与资源回收

1. 实现 `copy_to_user(mm, dst, src, len)`：全程持 `mm_lock`，第一阶段校验全部页可写或解除 COW；若任一页失败立即解锁返回 `0`。第二阶段逐页重新 `get_pte(..., 0)` 核验 `(PTE_V | PTE_U | PTE_W)` 且 `!PTE_COW` 后再经 `page2kva` 写入。
2. 将 `do_wait()` 中的 `*code_store = proc->exit_code` 替换为 `copy_to_user(current->mm, code_store, &(proc->exit_code), sizeof(int))`。
3. 修复 `do_fork()` 在 `nr_process >= MAX_PROCESS` 时增加 `bad_mm` 回收 `mm`；修复 `exit_range()` 对 `pd0[0..NPDEENTRY-1]` 全量扫描全空后再释放 `pd0`。
```

### 5.3 验收提示词

```markdown
新增 QEMU 裸机 + 硬件 U 态测试套件 `lab5/tests/cow/` 与用户态端到端程序 `lab5/user/cowtest.c`，同步更新 `lab5/tests/mmcopy/test.c`，并产出设计报告 `lab5/cow-design-report.md`（含有限状态自动机与 Dirty COW 分析）：

| 场景 | 应观察到的结果 |
| --- | --- |
| 父先写 / 子先写 / 多代 `fork` | 共享阶段 `Page.ref` 递增；先写方分裂新页后，最后剩余持有者 `page_ref == 1` 走零分配原地恢复（PPN 不变）。 |
| 真正只读页、未映射页、栈保护页、`CLONE_VM` | 只读与未映射页写入被拒绝且只读页内容字节级完好；`CLONE_VM` 不置 `PTE_COW` 且不递增 `Page.ref`。 |
| 硬件 U 态 store fault | 真实 U 态写入分别触发分裂、原地恢复以及写 `.rodata` 被 `-E_KILLED` 终止。 |
| `copy_to_user` 与 `do_wait` COW 栈 | 跨页写入原子性成立；部分页不可写时 0 字节被修改；父进程栈页处于 COW 时 `do_wait` 正常写回退出码。 |
| OOM 与 `exit`/`exec` 回收 | `page_ref == 1` 在 `nr_free_pages() == 0` 时仍原地恢复；`page_ref > 1` OOM 保持原页完整；全部测试前后 `nr_free_pages()` 严格守恒（0 页泄漏）。 |
| Dirty COW 等价对照（TEST 10） | 10a 缺陷重试路径被篡改共享只读页；10b 真实内核完全拦截写入，受害者只读页 4096 字节完好。 |

分别运行 `sh lab5/tests/cow/run.sh`、`sh lab5/tests/mmcopy/run.sh`、`sh lab5/tests/userprocess/run.sh`、`make -C lab5 build-cowtest` 与 `make -C lab5 grade`。
```

### 5.4 联调反馈与修订

| 实际现象 | 提示词补充的要求 | 验证依据 |
| --- | --- | --- |
| QEMU 10.2.2 + OpenSBI v1.7 使用 `-device loader` 时跳转 `0x0` | 对齐 `lab4`，将 `lab5/Makefile` 与 `lab5/tools/grade.sh` 统一为 `-kernel bin/ucore.img`。 | 基线与 COW 改造后 `make grade` 均 130/130。 |
| 既有 `tests/mmcopy/test.c` 断言 `fork` 立即拷贝 `spage != tpage` | 同步更新 `mmcopy` 用例以匹配 COW 初始共享、写缺页分离与原地恢复契约。 | `sh lab5/tests/mmcopy/run.sh` 输出 `M3 TEST PASS`。 |
| `tests/syscall/test.c` 与 `tests/process-control/timer.c` 链接 `trap.c` 但未链接 `vmm.c` | 在两份独立测试文件中补充 `do_pgfault` 桩函数，保持链接兼容。 | `lab5` 完整构建与测试桩编译通过。 |
| `do_fork` 超限分支及 `exit_range` 多 VMA 共享页目录存在回收边界缺陷 | 在 `do_fork` 增加 `bad_mm` 回收，在 `exit_range` 全扫描 `pd0` 确认全空后再释放。 | `COW TEST 6`/`7` 全部测试前后 `nr_free_pages()` 0 页泄漏。 |
