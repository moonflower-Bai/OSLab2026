# 操作系统实验报告 Lab 5 用户进程

### 小组分工

| 成员 | 负责的练习 | 主要工作 |
| --- | --- | --- |
| 2411783 何闻硕 | 练习 1 用户态系统调用 | 用户态 `ecall` 处理、系统调用分发、参数检查和页表输出 |
| 2413597 白景仁 | 练习 2 加载应用程序并执行 | `alloc_proc`、`init_main`、`user_main`、`kernel_execve`、`do_execve`、`load_icode`、`do_wait` 与 `userprocess` 测试 |
| 2412731 陈彦兴 | 练习 3 用户进程地址空间复制 | `copy_mm`、`dup_mmap`、`copy_range` 的分层实现与 `mmcopy` 专项测试 |
| 2411783 何闻硕 | 练习 4 其他进程控制 | 进程退出、主动让出、按 PID 请求终止，以及时钟调度和评分联调 |
| 2413597 白景仁 | Challenge 写时复制（COW） | `PTE_COW` 共享映射、`do_pgfault` 缺页分裂/原地恢复、`copy_to_user` 安全写回、Dirty COW 防御测试与设计报告 |

本报告汇总了 Lab 5 四个基础功能模块与 Challenge 写时复制扩展。练习 1、2、3、4 分别负责系统调用入口、首个用户程序装载与等待回收、地址空间复制及进程生命周期控制，Challenge 在此基础上将普通 `fork` 升级为写时复制并完善了内核写回与回收路径。

## 一、实验目的

1. 掌握 RISC-V 用户程序通过 `ecall` 进入内核、传递参数并取得返回值的过程。
2. 掌握从内核线程经 `kernel_execve`、`do_execve` 与 `load_icode` 解析 ELF、建立用户地址空间与用户栈，并通过 `sret` 首次进入用户态执行的过程。
3. 理解用户栈、内核栈、trapframe 和调度上下文的用途，能够说明 `sret` 恢复特权级及执行地址的过程。
4. 掌握 `fork` 为子进程建立独立地址空间的过程，理解 `copy_mm`、`dup_mmap`、`copy_range` 的分层，以及 `CLONE_VM` 共享路径的引用计数。
5. 实现进程退出、主动让出和终止请求，结合 `wait` 验证地址空间释放、僵尸进程回收和孤儿过继。
6. 掌握写时复制（COW）机制下的页表状态转换（FSM）、物理页引用计数、TLB 一致性，以及 `copy_to_user` 对 Dirty COW 类映射竞态的防御。
7. 将规格中的接口和状态约束落实到专项测试和原版评分，验证各练习在真实内核中的协作。

## 二、实验环境

| 工具 | 版本或用途 |
| --- | --- |
| 宿主系统 | Windows 上的 WSL2 Linux |
| `riscv64-unknown-elf-gcc` / `riscv64-amd-linux-gcc` | `14.2.0` / `13.4.0`，用于构建 RV64 内核、用户程序及专项测试（Linux 交叉编译器配合 `-fno-pie -fno-pic`） |
| `riscv64-unknown-elf-ld` | GNU Binutils 2.45.50.20251209 |
| `qemu-system-riscv64`、OpenSBI | QEMU 10.2.1（OpenSBI 1.8）、QEMU 10.2.2（OpenSBI v1.7）、QEMU 11.1.91，用于 `virt` 机器的系统级验证 |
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

### 3.2 报告模块的衔接

练习 1 建立用户态请求到内核服务的统一入口。`sys_*` 包装函数解释寄存器参数，具体进程语义由 `do_*` 函数执行。练习 2 在此基础上完成从内核线程到首个用户进程的跃迁：`init_main` 启动 `user_main`，`kernel_execve` 经 `do_execve` 与 `load_icode` 装载 ELF 并借 `__trapret` 首次进入 U 态，`do_wait` 则承接父进程等待与僵尸回收。练习 3 在 `do_fork` 中为子进程建立地址空间：`copy_mm` 选择跳过、共享或复制策略，`dup_mmap` 按 VMA 复制布局，`copy_range` 复制页内容和映射。练习 4 实现退出、让出和终止，使用练习 2 提供的 `do_wait` 完成回收，并通过练习 3 创建的父子进程验证行为。`trap` 的用户态返回检查将系统调用、时钟中断和调度连接起来。Challenge（COW）将 `dup_mmap` 的 `share` 设为 `1`，通过 `PTE_COW`、写缺页分发 `do_pgfault` 以及两阶段 `copy_to_user` 把立即拷贝演进为按需写时复制。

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

### 功能模块二 加载应用程序并执行

负责人：`2413597 白景仁`

#### 模块功能描述

本模块负责将系统从内核线程推进到第一个用户程序执行，并在用户进程结束后由父进程完成等待与回收，涉及 `lab5/kern/process/proc.c` 中的 `alloc_proc`、`init_main`、`user_main`、`kernel_execve`、`do_execve`、`load_icode` 和 `do_wait`。

##### `alloc_proc` 与启动收尾（`init_main` / `user_main`）

`alloc_proc` 在清零 PCB 的基础上显式初始化 `mm = NULL`、`tf = NULL`、`wait_state = 0`、`exit_code = 0`、`cptr = yptr = optr = NULL` 以及内核页目录 `pgdir`。`init_main` 创建 `user_main` 内核线程后循环调用 `do_wait(0, NULL)` 并让出 CPU；当所有用户子进程退出、`do_wait` 返回 `-E_BAD_PROC` 后，核对 `initproc` 无子进程、`nr_process == 2` 且 `proc_list` 仅剩 `initproc`，输出 `all user-mode processes have quit.` 和 `init check memory pass.`。`user_main` 根据 `TEST` 宏选择内嵌用户程序（默认 `exit`），调用 `KERNEL_EXECVE` / `KERNEL_EXECVE2` 进入 `kernel_execve`。

##### `kernel_execve` 与 `do_execve` 地址空间替换

`kernel_execve` 直接调用 `do_execve` 完成新映像准备，成功后通过内联汇编把 `sp` 指向 `current->tf` 并跳转 `__trapret`，借标准 `RESTORE_ALL` 与 `sret` 首次从 S 态进入 U 态（不依赖内核 `ebreak` 取巧路径）。`do_execve` 先通过 `user_mem_check` 校验并复制程序名（截断至 `PROC_NAME_LEN`）；若当前进程已有 `mm`，先切换 `satp` 回 `boot_pgdir_pa` 并执行 `sfence.vma`，再递减 `mm_count`，归零时依次调用 `exit_mmap`、`put_pgdir`、`mm_destroy`；随后调用 `load_icode` 装载新程序并更新进程名，若装载失败则调用 `do_exit` 退出。

##### `load_icode` ELF 装载与现场构造

`load_icode` 校验 `current->mm == NULL`、ELF magic、程序头表范围及各 `PT_LOAD` 段的 `p_filesz <= p_memsz` 与用户地址范围；按 `mm_create` → `setup_pgdir` → 逐段 `mm_map` / `pgdir_alloc_page` 复制文件内容并清零 BSS；随后映射用户栈 `[USTACKTOP - USTACKSIZE, USTACKTOP)`（`VM_STACK`）并在栈顶预分配 4 页。全部成功后置 `mm_count = 1`、更新 `current->pgdir` 与 Sv39 `satp` 并刷新 TLB，最后设置 trapframe：

```c
tf->gpr.sp = USTACKTOP;
tf->epc = elf->e_entry;
tf->status = (read_csr(sstatus) & ~(SSTATUS_SPP | SSTATUS_SIE | SSTATUS_SPIE)) | SSTATUS_SPIE;
```

若装载过程中任一步骤失败，按“页映射 → 页目录 → `mm`”逆序清理并返回负错误码，避免把半成品 `mm` 留给当前进程。

##### `do_wait` 等待与僵尸回收

`do_wait(int pid, int *code_store)` 在 `code_store != NULL` 时校验 `sizeof(int)` 写权限。`pid != 0` 时查找 `parent == current` 的指定子进程，`pid == 0` 时遍历 `current->cptr`。若无匹配子进程返回 `-E_BAD_PROC`；若子进程尚未退出则将当前进程置为 `PROC_SLEEPING`、`wait_state = WT_CHILD` 并调用 `schedule()`，唤醒后若带 `PF_EXITING` 则退出。找到 `PROC_ZOMBIE` 子进程（拒绝 `idleproc`/`initproc`）后写回退出码，在关中断保护下执行 `unhash_proc` 和 `remove_links`，最后释放内核栈与 PCB。

#### 规格与提示词设计

OpenSpec 变更 `implement-lab5-first-user-process` 将“启动控制”“ELF 装载与用户态切换”和“等待与僵尸回收”拆为可独立验收的规格条目：明确 `kernel_execve` 经 `__trapret` 返回 U 态的约束、`load_icode` 失败逆序回滚不变量、`sstatus` 清除 `SPP/SIE` 并置位 `SPIE`（保留 `SUM`），以及 `do_wait` 对不存在 PID 和合法僵尸子进程的边界行为。

[练习 2 提示词设计](prompt-design.md#二练习-2-加载应用程序并执行)

#### 实现迭代过程

| 联调现象 | 原因与处理 |
| --- | --- |
| 宿主机使用 `riscv64-amd-linux-gcc`（13.4.0）默认启用 PIE，内核启动代码产生 GOT 依赖 | 在 `lab5/tests/userprocess/run.sh` 中为内核启动与测试代码显式添加 `-fno-pie -fno-pic`。 |
| `kernel_execve` 方案选择：`ebreak` 取巧 vs 直接跳转 `__trapret` | 采用直接调用 `do_execve` 后将 `sp` 切换至 `current->tf` 并跳转 `__trapret`，避免在 trap 层维护内核 `ebreak` 模拟系统调用的额外分支。 |
| 模块四未合入前，完整内核链接报 `do_kill`、`do_yield` 未定义 | 先以 `lab5/tests/userprocess/` 自定义 `kern_init` 链接实际 `pmm.c`、`vmm.c`、`proc.c` 在 QEMU S 态运行合成 ELF 并首次进入 U 态触发 `CAUSE_USER_ECALL`（输出 `M2 USER MODE PASS`），待模块四合入后再跑完整 `make grade`。 |

### 功能模块三 用户进程地址空间复制

#### 模块功能描述

`fork` 的执行现场由 `copy_thread` 复制，地址空间则由 `copy_mm` 建立。`copy_mm` 按三种情况分支：内核线程没有用户 `mm`，直接返回 0；带 `CLONE_VM` 的线程共享父进程的 `mm_struct` 与页表，只增加引用计数；普通 `fork` 调用 `mm_create` 和 `setup_pgdir` 新建空地址空间，再在父进程 `mm_lock` 保护下调用 `dup_mmap`。普通路径成功后把新 `mm` 的引用计数置为 1，并让 `proc->pgdir` 指向 `PADDR(mm->pgdir)`。

`dup_mmap` 以 VMA 为单位复制。它按 `mmap_list` 的地址顺序遍历父进程的每个 VMA，先调用 `mm_map` 在子进程中登记相同的区间和权限，再调用 `copy_range` 复制该区间内的有效页。先登记 VMA 再复制页，保证任何已经写入的页都有 VMA 覆盖，失败时可以由 `exit_mmap` 按区间回收。

```c
int dup_mmap(struct mm_struct *to, struct mm_struct *from)
{
    list_entry_t *list = &(from->mmap_list), *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        int ret = mm_map(to, vma->vm_start,
                         vma->vm_end - vma->vm_start,
                         vma->vm_flags, NULL);
        if (ret != 0)
            return ret;
        ret = copy_range(to->pgdir, from->pgdir,
                         vma->vm_start, vma->vm_end, 0);
        if (ret != 0)
            return ret;
    }
    return 0;
}
```

`copy_range` 逐页扫描区间。源地址没有页表路径时，跳过整个 `PTSIZE`（2 MiB）区间；源 PTE 无效时跳过该页；源 PTE 有效时分配新页、用 `memcpy` 复制整页内容，再以源 PTE 的 `PTE_USER` 权限调用 `page_insert` 建立子进程映射。父子虚拟地址和内容相同，但物理页独立，子进程写入不会影响父进程。

```c
pte_t *ptep = get_pte(from, start, 0);
if (ptep == NULL)
{
    start = ROUNDDOWN(start + PTSIZE, PTSIZE);
    continue;
}
if (*ptep & PTE_V)
{
    uint32_t perm = *ptep & PTE_USER;
    struct Page *page = alloc_page();
    if (page == NULL)
        return -E_NO_MEM;
    memcpy(page2kva(page), page2kva(pte2page(*ptep)), PGSIZE);
    if (page_insert(to, page, start, perm) != 0)
    {
        free_page(page);
        return -E_NO_MEM;
    }
}
start += PGSIZE;
```

失败回滚按分配的反序进行。`dup_mmap` 遇到错误立即返回，不自行清理；`copy_mm` 对新 `mm` 依次调用 `exit_mmap`、`put_pgdir` 和 `mm_destroy`，分别撤销已复制的页和下级页表、释放根页表、释放 VMA 与 `mm_struct`。此时新 `mm` 的引用计数仍为 0，满足 `exit_mmap` 的断言；随后 `do_fork` 沿既有失败路径释放内核栈和 PCB。

`copy_thread` 在 `copy_mm` 之后执行，把父进程的 trapframe 复制到子进程内核栈顶，将 `a0` 置 0，并设置 `context.ra = forkret`、`context.sp = tf`。父进程从 `do_fork` 得到子进程 PID；子进程第一次被调度时经 `forkret → forkrets → __trapret → sret` 返回同一个 `ecall` 之后，取得返回值 0。

本模块的交付基线是普通 `fork` 的独立复制，`share` 参数保留但未启用。后续集成的 COW 扩展把 `dup_mmap` 的 `share` 改为 1，并给 `copy_range` 增加“清除 `PTE_W`、设置 `PTE_COW` 并共享页引用”的分支，详见 `cow-design-report.md`；本节的描述对应模块三自身的实现。

#### 规格与提示词设计

规格把地址空间复制拆成可分别验收的行为：内核线程路径不建立用户 `mm`；普通 `fork` 生成独立 `mm`、独立页表和独立物理页，VMA 的顺序、区间与权限保持一致；`CLONE_VM` 共享同一 `mm` 并增加引用计数；失败时不得把半成品 `mm` 交给子进程。提示词要求先核对 `do_fork`、`alloc_proc`、`mm_create`、`setup_pgdir` 的既有约定，再实现三个函数，并把页内容隔离、空洞跳过、权限保持、引用计数和回滚顺序写成验收场景。

[练习 3 提示词设计](prompt-design.md#三练习-3-用户进程地址空间复制)

#### 实现迭代过程

| 联调现象 | 原因与处理 |
| --- | --- |
| `copy_mm` 仍是占位实现时，`fork` 直接返回错误，测试无法进入子进程分支 | 先替换占位的 `-E_INVAL`，实现内核线程、`CLONE_VM` 和普通复制三条路径，再用独立测试验证新 `mm` 和页表。 |
| `dup_mmap` 未实现导致链接失败 | 按 `vmm.c` 的标记补齐函数，把 VMA 登记与页复制拆成 `mm_map`、`copy_range` 两步。 |
| `copy_range` 使用 `false`、`kmalloc` 类型时缺少声明 | 按目标文件逐个编译，先补齐头文件和类型。 |
| 子进程返回非 0 或父进程页被改写 | 核对 `copy_thread` 的 `a0 = 0`、独立页分配和 `PTE_USER` 权限，并在 `mmcopy` 测试中加入写入隔离检查。 |
| 回滚路径触发 `mm_count == 0` 断言 | 把 `mm_count_inc` 放在 `dup_mmap` 成功之后，保证 `exit_mmap` 看到的计数仍为 0。 |

本模块用 `lab5/tests/mmcopy/` 直接链接实际的 `pmm.c`、`vmm.c` 和 `proc.c`，在 QEMU 的 S 态运行。完整内核构建当时仍因练习 2、4 的 `do_wait`、`do_execve`、`do_yield`、`do_kill` 缺失而停在链接阶段，因此先以专项测试完成模块内验证，待其他模块合入后再运行原版评分。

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

[练习 4 提示词设计](prompt-design.md#四练习-4-其他进程控制)

#### 实现迭代过程

| 联调现象 | 原因与处理 |
| --- | --- |
| `spin` 的子进程忙等后，父进程无法继续执行终止请求 | 时钟路径原先只更新计数。加入 `need_resched` 请求，由用户态 trap 的返回路径调用调度器。 |
| 进程在一次调度切换期间收到终止请求 | 将 `PF_EXITING` 检查放在 `schedule()` 返回后，使用专项测试模拟该时序。 |
| 内核线程装载首个用户程序时，预留的 trapframe 可能被覆盖 | 内核栈向低地址增长。无显式栈指针的线程从预留帧起始地址开始使用栈，给后续装载保留 trapframe。 |
| 用户进程回收完毕后，`init_main` 返回会走到受保护的退出路径 | 保留 `initproc`，让它进入睡眠，由调度器继续运行 `idleproc`。 |
| 原版评分在工具链和启动环境间存在差异 | `divzero` 单独用 `-O0` 保留实际除法指令，评分首次构建即启用 `DEBUG_GRADE`，启动标识使用评分所需的 `default_pmm_manager`，其分配回调仍为 Best Fit。QEMU 启动适配见第五节。 |

### Challenge 写时复制（Copy-On-Write, COW）

负责人：`2413597 白景仁`

#### 模块功能描述

在基础题实现之上，将普通用户进程 `fork()`（不带 `CLONE_VM`）由立即整页深拷贝升级为按需写时复制（COW），涵盖页表软件位定义、共享映射、用户态写缺页处理、内核隔离回写以及资源回收修复，完整设计详见 [COW 设计报告](cow-design-report.md)。

##### Sv39 软件位与共享映射（`mmu.h` / `vmm.c` / `pmm.c`）

在 `mmu.h` 利用 Sv39 保留软件位 `PTE_SOFT` 定义 `PTE_COW = 0x100`（不纳入 `PTE_USER`），从结构上区分“可写入触发 COW 的只读共享页”与“真正只读页（`.text`/`.rodata` 或显式只读 PTE）”。`dup_mmap()` 将 `copy_range()` 的 `share` 参数改为 `1`：`copy_range()` 对带 `PTE_W` 的源页先降级为 `(perm & ~PTE_W) | PTE_COW` 并立即 `tlb_invalidate(from, start)`，再映射给子进程递增 `Page.ref`（若子进程 `page_insert` 失败则恢复父 PTE 并刷新 TLB）；真正只读页不置 `PTE_COW` 直接只读共享。

##### 写缺页分发与 COW 解除（`trap.c` / `vmm.c`）

`exception_handler()` 拦截用户态 `CAUSE_STORE_PAGE_FAULT`（`scause == 15`）并调用 `do_pgfault(current->mm, tf->cause, tf->tval)`；返回 `0` 时不递增 `tf->epc`，由 `sret` 重试原存储指令；返回非 `0` 时打印现场并 `do_exit(-E_KILLED)`。`do_pgfault()` 与 `copy_to_user()` 共用 `ensure_user_page_writable_locked()`，在 `mm_lock` 保护下校验地址范围、VMA `VM_WRITE`、非 `VM_STACK` 保护页及当前 PTE 权限：
- 若 `page_ref(page) == 1`（`COW_Exclusive`）：零分配原地恢复 `PTE_W`、清除 `PTE_COW` 并 `tlb_invalidate`，即使 `nr_free_pages() == 0` 仍可成功。
- 若 `page_ref(page) > 1`（`COW_Shared`）：分配新页拷贝 4 KiB，调用 `page_insert()` 切换映射、失效 TLB 并递减旧页引用计数；若 `alloc_page()` 失败返回 `-E_NO_MEM`，保持原页与引用计数完整。

##### 页表映射有限状态自动机（FSM）与 5 条不变量

单个虚拟页 `va` 在页表中的生命周期由 5 个互斥状态构成——`Unmapped`、`Private_RW`（`PTE_W=1, PTE_COW=0, ref=1`）、`COW_Shared`（`PTE_W=0, PTE_COW=1, ref>=2`）、`COW_Exclusive`（`PTE_W=0, PTE_COW=1, ref=1`）和 `True_RO`（`PTE_W=0, PTE_COW=0`）。所有路径严格维持 5 条不变量：互斥不变量（绝不同时置位 `PTE_W` 与 `PTE_COW`）、私有独占可写不变量（带 `PTE_W` 的私有页必有 `page_ref == 1`）、真正只读页不可升级不变量、未映射页不按需分配不变量，以及先写 PTE / 再 `sfence.vma` / 后递减释放物理页的 TLB 失效顺序不变量。

##### 内核安全写回与资源回收加固（`vmm.c` / `proc.c` / `pmm.c`）

`copy_to_user()` 全程持 `mm_lock` 执行两阶段写回——第一阶段校验全部目标页并逐页解除 COW（任一页失败则直接解锁返回 `0`，不写入任何字节），第二阶段重新 `get_pte` 二次校验 `(PTE_V | PTE_U | PTE_W)` 且 `!PTE_COW` 后再经 `page2kva` 写入；`do_wait()` 改为调用 `copy_to_user()` 写回退出码，防止父进程在 COW 栈页上触发内核态缺页。同时修复了 `do_fork()` 进程数超限时未走 `bad_mm` 回收 `mm` 的遗漏，以及 `exit_range()` 未全扫描 `pd0[0..511]` 导致多 VMA 共享页目录时误释放或泄漏的问题。

##### Dirty COW（CVE-2016-5195）竞态分析与四层防御

uCore Lab5 无文件系统页缓存、`madvise(MADV_DONTNEED)` 与多核 SMP，无法直接照搬 Linux 用户态多线程 PoC，但可在 `copy_to_user()` 与 `do_pgfault()` 中等价建模其核心 TOCTOU 漏洞（“初次 COW 分裂后在无锁窗口被重映射回只读共享页，重试时跳过当前 PTE 写复核直接写入物理页”）。本内核通过显式 `PTE_COW` 位、全程 `mm_lock` 串行化、`copy_to_user` 写入前二次 PTE 核验与严格拒绝异常状态四层机制从结构上根除该类竞态，并在 `COW TEST 10` 完成“缺陷复现（10a）vs 修复拦截（10b）”对照验证。

#### 规格与提示词设计

OpenSpec 变更 `implement-lab5-cow` 将 COW 改造拆解为软件位与状态机、缺页分裂与零分配恢复、`copy_to_user` 两阶段原子写回、泄漏修复及 Dirty COW 对照模拟五个部分，明确“未映射页与真正只读页必须拒绝”、“OOM 保持共享原页完整”及“测试前后 `nr_free_pages()` 严格守恒”等可验收不变量。

[Challenge 提示词设计](prompt-design.md#五challenge-写时复制cow)

#### 实现迭代过程

| 联调现象 | 原因与处理 |
| --- | --- |
| QEMU 10.2.2（内置 OpenSBI v1.7）使用 `-device loader` 跳转到 `0x0` | 对齐 `lab4`，将 `lab5/Makefile` 与 `lab5/tools/grade.sh` 启动参数统一为 `-kernel bin/ucore.img`，并先完成基线全量回归（130/130）。 |
| 既有 `tests/mmcopy/test.c` 断言 `fork` 立即分配新物理页 | 同步更新 `mmcopy` 测试以匹配 COW 初始共享、写缺页分裂及独占原地恢复契约。 |
| `tests/syscall/test.c` 与 `tests/process-control/timer.c` 链接 `trap.c` 但未链接 `vmm.c` | 在两份独立测试桩文件中补充 `do_pgfault` 桩函数，保持链接兼容。 |
| `do_fork` 超限分支与多 VMA 共享 `pd0` 场景存在页/页表泄漏风险 | 在 `do_fork` 新增 `bad_mm` 回收标签，在 `exit_range` 改为全扫描 `pd0[0..511]` 全空后再释放，实测 10 项 COW 测试 0 页泄漏。 |

## 五、测试与验证

### 5.1 构建与原版评分

在基础题集成后的 Lab 5 源码上运行原版 `make grade`。评分注入进程创建、系统调用和进程控制的内核自检，并运行 13 个用户程序。行为检查和启动输出检查全部为 `OK`，评分进程返回 0。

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

`exit` 校验父进程取回的退出码及重复等待的错误，`spin` 校验忙等子进程可以被终止并回收，`forktest` 校验批量创建和回收。原始验证使用 QEMU 10.2.1，启动时通过 `QEMU` 命令的包装将评分脚本中的 `-device loader` 替换为 `-kernel bin/ucore.img`，使 OpenSBI 获得内核入口。后续集成 COW 扩展后在评分脚本中直接使用 `-kernel`。GDB 调试连接使用本机端口 `1234`。

报告提交前在集成 COW 扩展后的源码上再次运行原版 `make grade`，同样通过 13 个用例，得分 130/130。

### 5.2 专项测试与运行观察

| 验证项目 | 实际结果 |
| --- | --- |
| `sh lab5/tests/syscall/run.sh` | 通过，核对分发入口、包装函数、非法编号、指针权限及 Sv39 页表遍历。 |
| `sh lab5/tests/userprocess/run.sh` | 通过，输出 `M2 TEST START` 与 `M2 USER MODE PASS`，覆盖 `alloc_proc`、`kernel_thread`、`do_wait`、`load_icode`、`do_execve` 与首次 `sret` 进入用户态。 |
| `sh lab5/tests/process-control/run.sh` | 通过，覆盖共享 `mm`、最后引用回收、终止边界、等待者唤醒、孤儿过继和调度后的退出检查。 |
| `sh lab5/tests/mmcopy/run.sh` | 通过，输出 `M3 TEST PASS`；在同步 COW 契约后继续覆盖共享映射、写缺页隔离、独占原地恢复及 `CLONE_VM` 引用计数。 |
| `sh lab5/tests/cow/run.sh` | 通过，输出 `ALL COW TESTS PASS`（10 项全部通过），覆盖父/子先写、多代 `fork`、只读/未映射/栈保护页、`copy_to_user` 跨页原子性与 `do_wait` COW 栈、OOM、硬件 U 态 store fault（`scause=15`）及 Dirty COW 对照测试（`TEST 10a` 复现篡改、`10b` 拦截完好），全过程 0 页泄漏。 |
| `make -C lab5 build-cowtest`（QEMU 端到端） | 通过，输出 `cowtest: parent-first write ok.`、`child-first write ok.`、`repeated fork ok.`、`true readonly fault rejected ok.`、`cowtest pass.` 及 `init check memory pass.`。 |
| 单独运行 `waitkill` | 成功终止等待中的父进程及忙等子进程，完成 `initproc` 回收检查。 |
| 单独运行 `forktree` | 输出 31 个进程节点，完成 `initproc` 回收检查。 |

专项测试在 RISC-V 用户态模拟环境执行实际的部分内核代码，并用替身控制页表切换、调度等环境依赖。模块三的 `mmcopy` 测试链接实际的 `pmm.c`、`vmm.c` 和 `proc.c`，在 QEMU 的 S 态输出 `M3 TEST PASS`。用户程序的系统行为以全系统 QEMU 的评分及单独运行结果为依据。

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
| ELF 装载与首个用户进程切换 | `do_execve` 切回内核页表并回收旧 `mm`，`load_icode` 建新页表、映射段与用户栈并配置 `sstatus`/`epc`/`sp`，`kernel_execve` 借 `__trapret` 首次进入 U 态。 |
| 调度上下文与异常现场 | `switch_to` 切换内核执行所需的 `context`，trap 返回汇编恢复异常进入前的通用寄存器和返回状态。 |
| 进程创建与地址空间隔离 | `fork` 复制执行现场后，由 `copy_mm`、`dup_mmap`、`copy_range` 分层建立独立地址空间；`CLONE_VM` 以引用计数共享同一 `mm`。 |
| 写时复制（COW）与页表不变量 | `PTE_COW` 区分共享可写与真正只读页，写缺页按 `Page.ref` 分裂或零分配原地恢复；权限降级、分裂与 `copy_to_user` 二次 PTE 核验全程受 `mm_lock` 与 `sfence.vma` 保护。 |
| 地址空间与页表一致性 | 进程退出时先切换根页表并刷新 TLB，再按引用计数释放旧地址空间。 |
| 进程生命周期与同步 | `WT_CHILD` 使父进程在等待时睡眠，子进程退出后唤醒等待者。僵尸状态保留退出码，最终回收由另一进程完成。 |

基础题验证基线的普通 `fork` 立即复制已映射的用户页。后续集成 COW 扩展后，普通 `fork` 可以先共享映射，等写入引起缺页时再完成复制或恢复独占页权限。本报告的练习 1～4 继续使用既有的分发、复制、调度和回收接口；练习 3 的交付基线是独立复制，COW 集成后由共享分支扩展。当前进程状态和链表更新依赖单核本地中断保护，多核并发下的锁与跨核 TLB 同步是进一步学习的内容。

### AI 协作开发的经验

接口任务适合先明确寄存器约定、指针权限、返回值及失败行为，再用小测试验证各包装函数。启动链路任务（模块二）适合在依赖模块未齐前，用自定义 `kern_init` 与合成 ELF 在 QEMU S 态单独验证至首次 `sret` 进入 U 态，再做系统联调。生命周期任务需要先写清资源归属和状态变化，尤其是退出者与等待者各自释放什么，以及在调度期间收到终止请求后应从哪里继续。地址空间复制任务则要先固定三条路径和失败回滚的资源所有权，再把页内容隔离、VMA 顺序和空洞跳过写成断言，避免只验证 `fork` 的返回值。对于 COW 这类涉及硬件异常、TLB 同步和并发竞态的挑战任务，先用有限状态自动机（FSM）与 5 条权限/TLB 不变量锁定状态边界，再通过对照测试（`10a` 缺陷复现 vs `10b` 修复拦截）验证防御有效，能够大幅降低遗漏边界与引入隐蔽泄漏的风险。把正常路径和边界时序写入 OpenSpec 后，可以分别用专项断言、GDB 断点和原版系统评分验证，定位问题时也能区分实现缺陷、模块依赖和运行环境差异。
