# uCore Lab5（用户程序与 COW Challenge）答辩提问整理

## 实验指导书链接

来源：仓库根目录 `README.md`

- **指导书总入口**：`http://oslab.mobisys.top/lab2026/_book/`
- **Lab5 主页**：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5.html`
- **Lab5 子章节**：
  - 实验目的：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_1_goals.html`
  - 练习与四大功能模块：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_2_1_exercises.html`
  - 创建用户进程：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_2_create_user_process.html`
  - 系统调用实现：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_3_syscall.html`
  - 第一次进入用户态：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_4_first_user.html`
  - 中断处理（用户栈/内核栈）：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_5_trap_process.html`
  - 进程退出：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_3_6_process_exit.html`
  - 分支任务（双重 GDB 调试 `ecall`/`sret`）：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_4_gdb_ecall.html`
  - 实验报告要求：`http://oslab.mobisys.top/lab2026/_book/lab5/lab5_5_lab_requirement.html`

---

## 一、模块一：系统调用与 U/S 态双向中断切换

### Q1. 为什么 `RESTORE_ALL` 不能直接沿用 Lab3 的版本？`sscratch` 在 `SAVE_ALL` 和 `RESTORE_ALL` 中起什么作用？
- **原因**：Lab3 只有纯内核态中断（单栈）；Lab5 中每个用户进程同时拥有**用户栈**和**内核栈**两套栈，必须支持 U ↔ S 态双向异常进入与返回。
- **机制**（`lab5/kern/trap/trapentry.S`）：
  - 约定：S 态运行时 `sscratch == 0`，U 态运行时 `sscratch == 当前进程内核栈顶`。
  - `SAVE_ALL`：执行 `csrrw sp, sscratch, sp`。若来自 U 态，交换后 `sp` 变为内核栈顶、`sscratch` 暂存用户 `sp`，随后把用户 `sp` 存入 `tf->gpr.sp` 并清零 `sscratch`（保证嵌套内核异常不切换栈）；若来自 S 态，交换后 `sp == 0`，再从 `sscratch` 读回原内核栈继续压栈。
  - `RESTORE_ALL`：检查 `sstatus.SPP`：
    - 若返回 S 态（`SPP == 1`），置 `sscratch = 0`；
    - 若返回 U 态（`SPP == 0`），将 `sp + 36 * REGBYTES`（内核栈顶）写回 `sscratch`，最后恢复所有通用寄存器和用户 `sp`，执行 `sret`。

### Q2. 用户态执行 `ecall` 后，为什么 `exception_handler` 必须把 `tf->epc += 4`？哪些异常不能 `+ 4`？
- `ecall` 是同步异常，RISC-V 硬件存入 `sepc` 的是 `ecall` 指令本身的地址（4 字节非压缩指令）。若不把 `tf->epc += 4`，`sret` 返回后会再次执行同一条 `ecall`，造成死循环。
- **不能 `+ 4` 的典型场景**：COW 触发的 `CAUSE_STORE_PAGE_FAULT` 解决后**不能**移动 `epc`，因为 `sret` 后需要重新执行刚才缺页失败的那条存储指令（`sb`/`sh`/`sw`/`sd` 等）。

### Q3. 系统调用的参数如何传递、返回值如何带回？为什么不能直接信任用户传入的指针？
- **传参约定**：`user/libs/syscall.c` 将系统调用号放入 `a0`，最多 5 个参数放入 `a1`~`a5`，执行 `ecall`；内核在 `kern/syscall/syscall.c` 从 `current->tf->gpr` 取出编号和参数，查分发表执行对应 `sys_*`，再将返回值写回 `tf->gpr.a0`。
- **安全性**：用户指针可能越界、整数溢出、指向内核地址（如 `badarg` 测试传入 `0xC0000000`）、指向未映射空洞或只读页。内核必须先做溢出检查与 `user_mem_check()`，写回用户空间时（如 `do_wait`）必须经 `copy_to_user()` 核验并隔离 COW。

---

## 二、模块二：第一个用户进程的创建与首次进入 U 态

### Q4. 请串讲从 `proc_init` 到第一个用户程序执行第一条指令的完整链路。
1. `proc_init()` 创建 `idleproc`（PID 0）并调用 `kernel_thread()` 创建 `initproc`（PID 1，入口 `init_main`）。
2. `init_main()` 创建过渡内核线程 `user_main`（PID 2），随后循环调用 `do_wait(0, NULL)` 等待所有用户进程退出并校验内存/进程链表收尾。
3. `user_main()` 通过 `KERNEL_EXECVE` / `KERNEL_EXECVE2` 宏取出编译链接进内核镜像（`--format=binary`）的用户 ELF 二进制符号，调用 `kernel_execve()`。
4. `kernel_execve()` 调用 `do_execve()` 释放旧 `mm` 并调用 `load_icode()`：解析 ELF 头与程序头、建立新 `mm_struct` 与根页表、映射各 `PT_LOAD` 段（按权限设置 `VM_READ/WRITE/EXEC` 与 `PTE_U/R/W/X`）并拷贝/清零 BSS、映射用户栈（`USTACKTOP - USTACKSIZE` 起，预分配顶层 4 页）、切换 `satp` 与刷新 TLB，并初始化 `current->tf`。
5. `kernel_execve()` 将 `sp` 置为 `current->tf` 并跳转到 `__trapret`，经 `RESTORE_ALL` + `sret` 首次切入 U 态，从 `elf->e_entry` 开始执行。

### Q5. 为什么 `kernel_execve()` 不能只调用 `do_execve()` 就直接返回？
- `do_execve()` 仅完成地址空间替换、ELF 加载与 `trapframe` 初始化，此时 CPU 仍处于 S 态。
- 正常用户态 `sys_exec` 是通过 `ecall` 陷入内核的，返回时自然走 `__trapret` → `sret`；而 `user_main` 是内核线程，不存在外层用户态异常返回路径。
- 因此 `kernel_execve()` 必须手动把 `sp` 切到 `current->tf` 并跳转 `__trapret`，复用中断返回路径执行 `sret` 完成 S → U 切换。

### Q6. `load_icode()` 中 `trapframe` 的哪三个核心字段决定正确进入用户态？`sstatus` 各位如何设置？
- 三个核心字段：
  1. `tf->epc = elf->e_entry`（用户程序入口地址）；
  2. `tf->gpr.sp = USTACKTOP`（用户栈顶指针）；
  3. `tf->status`：清除 `SSTATUS_SPP`（确保 `sret` 返回 U 态）、清除 `SSTATUS_SIE`、置位 `SSTATUS_SPIE`（确保 `sret` 后开启中断，以便时钟中断能正常抢占用户进程）。

### Q7. 为什么用户态 `cprintf` 不能直接调用内核的 `sbi_console_putchar`，而要通过 `sys_putc`？
- 特权级隔离：U 态程序没有权限访问内核代码/数据或直接发起面向硬件/固件的底层控制台操作，必须通过 `user/libs/stdio.c` → `sys_putc()` → `ecall` 请求 S 态内核代为输出。

---

## 三、模块三：`fork()` 进程复制与 COW 扩展挑战

### Q8. `fork()` 为什么在父进程返回子进程 PID、在子进程返回 0？子进程首次被调度时从哪里执行？
- `do_fork()` 调用 `copy_thread()` 复制父进程 `trapframe`，但特意将子进程的 `proc->tf->gpr.a0 = 0`，同时设置 `proc->context.ra = forkret`、`proc->context.sp = proc->tf`。
- 父进程沿 `do_fork()` → `sys_fork()` 返回 `proc->pid` 并写入父进程 `tf->gpr.a0`。
- 子进程首次被 `proc_run()` 的 `switch_to()` 调度时，从 `forkret` → `forkrets(current->tf)` → `__trapret` → `sret` 返回用户态，落到父进程 `ecall` 之后的下一条指令，看到的返回值 `a0` 即为 `0`。

### Q9. 普通 `fork()` 与带 `CLONE_VM` 的线程创建有什么区别？
- `CLONE_VM` 在 `copy_mm()` 中直接共享父进程的 `mm_struct` 与根页表（仅递增 `mm->mm_count`），**不降级**任何 PTE 写权限，也**不增加**物理页 `Page.ref`。
- 普通 `fork()`（不带 `CLONE_VM`）分配独立 `mm_struct` 与根页表，经 `dup_mmap()` → `copy_range(..., share=1)` 将私有可写页设为只读 COW 共享并递增 `Page.ref`。

### Q10. COW 如何区分“可写时复制的共享只读页”与“真正只读页（如 `.text`/`.rodata`）”？只靠 VMA 的 `VM_WRITE` 够吗？
- **不够**：若某 VMA 带 `VM_WRITE` 但单个 PTE 被显式映射为只读（或写权限已被撤销），仅根据 `VM_WRITE && !PTE_W` 推断 COW 会错误地将只读页升级为可写。
- **本实现方案**：利用 Sv39 页表项保留软件位 `PTE_SOFT` 中的 bit 8 定义 `PTE_COW = 0x100`（`lab5/kern/mm/mmu.h`，不加入 `PTE_USER`）：
  - `copy_range(..., share=1)` 仅对原带 `PTE_W` 的页清 `PTE_W`、置 `PTE_COW`；真正只读页保持 `!PTE_W && !PTE_COW` 直接只读共享。
  - `ensure_user_page_writable_locked()` 要求同时满足 `vma->vm_flags & VM_WRITE` 且 `pte & PTE_COW` 才允许 COW 解除。

### Q11. 写缺页发生时，为什么 `page_ref == 1` 要原地恢复写权限而不是重新分配拷贝？
- 若原共享物理页因对方进程已先分裂或已 `exit`/`exec` 而只剩当前映射持有（`page_ref(page) == 1`），当前进程已是唯一所有者。
- 直接原地置 `PTE_W`、清 `PTE_COW` 并执行 `tlb_invalidate()`：
  - 物理页号（PPN）不变，省去一次 `alloc_page()` 与 4 KiB 拷贝；
  - 即使在系统 `nr_free_pages() == 0`（内存耗尽）时依然可以成功恢复，不触发无谓 OOM。

### Q12. 哪些时机必须执行 `sfence.vma` 刷新 TLB？顺序颠倒会有什么问题？
1. **`copy_range()` 收紧父进程权限后**：清除父 PTE 的 `PTE_W` 后必须立即 `tlb_invalidate(from, start)`，否则父进程回到用户态可能命中陈旧的可写 TLB 表项直接改写共享物理页，破坏隔离。
2. **`do_pgfault()` 独占原地恢复后**：写回带 `PTE_W` 的新 PTE 后立即 `tlb_invalidate(mm->pgdir, la)`，否则 `sret` 重试存储指令可能命中旧只读 TLB 导致无限缺页。
3. **`page_insert()` 切换至新物理页时**：必须严格遵循“写新 PTE → `tlb_invalidate` → `page_ref_dec(old_page)`（归零则 `free_page`）”的顺序，防止释放物理页后 TLB 仍残留旧映射（use-after-free）。
4. **`do_exit()` / `do_execve()` 销毁旧 `mm` 前**：先切换 `satp` 到 `boot_pgdir_pa` 并 `sfence.vma`，再释放旧页表和物理页。

### Q13. 为什么内核的 `copy_to_user()` 和 `do_wait()` 也必须支持 COW？
- 例如用户程序调用 `waitpid(pid, &code)` 时，局部变量 `code` 位于用户栈；若此前 `fork()` 将栈页标为只读 COW，内核 `do_wait()` 若直接解引用 `*code_store = proc->exit_code`，会在 S 态触发 store page fault 导致内核 panic（或错误污染其他共享栈页的进程）。
- 本实现在 `copy_to_user()` 中全程持 `mm_lock` 分两阶段执行：
  1. 校验地址溢出与 `user_mem_check(..., 1)`，对跨页区间内每一页执行 `ensure_user_page_writable_locked()`；若任一页失败（未映射、真正只读或 OOM），立即解锁返回 `0`，**零字节写入**；
  2. 仍在同一 `mm_lock` 下逐页重查当前 PTE，二次核验 `PTE_V | PTE_U | PTE_W` 且 `!PTE_COW`，再通过 `page2kva(pte2page(*ptep)) + off` 写回。
- `do_wait()` 改为调用 `copy_to_user(current->mm, code_store, &(proc->exit_code), sizeof(int))`。

### Q14. Dirty COW（CVE-2016-5195）的原理是什么？能否在 uCore 中模拟？如何防御？
- **原版漏洞原理**：Linux `get_user_pages`（带 `FOLL_WRITE | FOLL_FORCE`）首次遇到只读映射时触发 COW；随后在释放锁的重试窗口内，并发线程调用 `madvise(MADV_DONTNEED)` 丢弃新创建的私有匿名页；而重试路径清除了 `FOLL_WRITE` 检查，直接取回底层只读共享页缓存并写入，造成只读文件被篡改（TOCTOU 映射竞态）。
- **uCore 环境差异**：uCore Lab5 缺少文件页缓存、`mmap` 文件映射、`madvise(MADV_DONTNEED)`、`/proc/self/mem` 与多核 SMP，因此不能直接运行 Linux 原版用户态 PoC。
- **uCore 等价模拟与对照**（`lab5/tests/cow/test.c` 的 `[COW TEST 10]`）：
  - 在测试中构造只读共享后备页 `ro_backing`；
  - 缺陷路径（`COW TEST 10a`）模拟“初次 COW 分裂 → 窗口内 `simulate_madvise_dontneed_race` 重映射回只读页（`!PTE_W && !PTE_COW`）→ 重试跳过 PTE 写复核直接落盘”，实测复现受害者只读页被篡改（`"SAFE_RO_SECRET!" -> "PWNED_DIRTYCOW!"`）；
  - 修复实现（`COW TEST 10b`）对同一攻击序列调用真实 `do_pgfault()` 与 `copy_to_user()`，依靠四层防御（`PTE_COW` 显式标记 + 全程 `mm_lock` + 写入前二次 PTE 核验 + 拒绝异常双标志 PTE）完全拦截，受害者只读页 4096 字节字节级完好。

### Q15. 请说明 COW 的有限状态自动机（FSM）模型。
详见 `lab5/cow-design-report.md` 第 3 节，确定性五元组 $M = (S, \Sigma, \delta, s_0, F)$：
- **5 个互斥状态**：
  1. `Unmapped`（`PTE_V = 0`）
  2. `Private_RW`（`PTE_W = 1, PTE_COW = 0, ref = 1`）
  3. `COW_Shared`（`PTE_W = 0, PTE_COW = 1, ref >= 2`）
  4. `COW_Exclusive`（`PTE_W = 0, PTE_COW = 1, ref = 1`）
  5. `True_RO`（`PTE_W = 0, PTE_COW = 0, ref >= 1`）
- **核心转移**：
  - `Private_RW` 经 `fork` → `COW_Shared`（`ref: 1 -> 2`）；经 `clone_vm` 保持 `Private_RW`。
  - `COW_Shared` 经重复 `fork` 保持 `COW_Shared`（`ref++`）；经 `write_ok` 分裂新页 → `Private_RW`（旧页 `ref--`）；经 `write_oom` 保持 `COW_Shared`；当其他共享者释放使 `ref` 降至 1 → `COW_Exclusive`。
  - `COW_Exclusive` 经 `write_ok`/`write_oom` 零分配原地恢复 → `Private_RW`（PPN 不变）；经 `fork` → `COW_Shared`。
  - `True_RO` 与 `Unmapped` 对一切写操作均拒绝并返回错误，不改变原状态或共享内容。

---

## 四、模块四：进程退出、等待、回收与调度

### Q16. 为什么进程在 `do_exit()` 中不能直接释放自己的内核栈和 `proc_struct`，而要变成 `PROC_ZOMBIE` 让父进程 `do_wait()` 回收？
- `do_exit()` 本身就执行在当前进程的内核栈上，如果直接 `put_kstack()` 或 `kfree(current)`，后续唤醒父进程、过继子进程以及调用 `schedule()` 进行上下文切换都会踩踏已释放内存。
- 因此 `do_exit()` 仅释放用户态地址空间（先切 `satp` 到 `boot_pgdir_pa` 再 `exit_mmap`/`put_pgdir`/`mm_destroy`），保存 `exit_code` 并标为 `PROC_ZOMBIE`，唤醒等待中的父进程后让出 CPU；最后由父进程在 `do_wait()` 中摘链并释放子进程的内核栈与 `proc_struct`。

### Q17. 父进程先于子进程退出（孤儿进程）如何处理？若孤儿子进程已是僵尸态怎么办？
- `do_exit()` 遍历 `current->cptr` 链表，将所有子进程重新挂到 `initproc->cptr` 下并将其 `parent` 改为 `initproc`。
- 若过继的子进程中已有 `PROC_ZOMBIE` 状态，且 `initproc` 正处于 `PROC_SLEEPING` 且 `wait_state == WT_CHILD`，必须立即 `wakeup_proc(initproc)`，避免遗留永久僵尸进程。

### Q18. `do_kill()` 为什么不直接销毁目标进程？`spin` 测试如何工作？
- 目标进程可能正在占用内核栈或在调度队列中，异步强行销毁会破坏内核状态。
- `do_kill()` 仅设置 `proc->flags |= PF_EXITING`（若处于可中断睡眠则唤醒之）。
- 在 `spin` 测试中，子进程在用户态死循环不主动 `yield`，依靠时钟中断在 `interrupt_handler` 中置 `current->need_resched = 1` 触发抢占，父进程得以运行并调用 `kill(pid)`；子进程在中断/异常返回用户态前的 `trap()` 末尾检测到 `PF_EXITING`，调用 `do_exit(-E_KILLED)` 完成自清理。

### Q19. Lab5 中进程的完整状态转换图是什么？
- `PROC_UNINIT`（`alloc_proc`）
- → `PROC_RUNNABLE`（`wakeup_proc` / `proc_init`）
- ↔ `PROC_SLEEPING`（`do_wait` 等待子进程等阻塞事件 / `wakeup_proc` 唤醒）
- → `PROC_ZOMBIE`（`do_exit` 释放用户 `mm` 后进入僵尸态）
- → 销毁回收（父进程或 `initproc` 在 `do_wait` 中释放 `kstack` 与 `proc_struct`）

---

## 五、分支任务：双重 GDB 调试 `ecall` / `sret`

### Q20. 为什么 `make gdb` 直接对用户态 `syscall` 下断点会找不到符号？如何解决？
- `make gdb` 默认只加载了内核 ELF `bin/kernel` 的调试符号；用户程序是以原始二进制（`--format=binary`）嵌入内核镜像的，内核符号表中不包含用户程序函数符号。
- 解决方法：在 GDB 中使用 `add-symbol-file obj/__user_<prog>.out` 加载目标用户程序 ELF 的调试符号，再用 `si` 单步定位到内联汇编中的 `ecall` 指令。

### Q21. QEMU 如何通过 TCG 软件模拟硬件执行 `ecall` 和 `sret`？
- QEMU 先用 TCG（Tiny Code Generator）将 RISC-V 指令翻译为宿主机可执行代码块（TB）：
  - `ecall` 翻译为触发 `RISCV_EXCP_U_ECALL` 的异常 helper，进入 `riscv_cpu_do_interrupt()`：检查 `medeleg` 将用户态 `ecall` 委托给 S 态，写入 `sepc`/`scause`，将当前特权级记录到 `sstatus.SPP`、把 `SIE` 保存到 `SPIE` 并关 `SIE`，切换特权级至 S-mode，将 `pc` 跳转至 `stvec`（即 `__alltraps`）。
  - `sret` 翻译为 `helper_sret()`：读取 `sstatus.SPP` 恢复目标特权级（U-mode），执行 `SIE <- SPIE`、`SPIE <- 1`、`SPP <- 0`，并将 `pc` 恢复为 `sepc`。

---

## 六、实验报告与 AI 协作工程提问

### Q22. Lab5 整章的逻辑主线是什么？
按“请求入口 → 首个用户进程落地 → 进程派生与共享优化 → 进程终结闭环”四步推进：
1. 系统调用与双向 trap（打通 U/S 态边界）；
2. `init_main` → `user_main` → `kernel_execve` → `load_icode`（跑起第一个用户程序）；
3. `do_fork` → `copy_mm` → `dup_mmap` → `copy_range` + COW（安全高效派生子进程）；
4. `do_exit` / `do_wait` / `do_kill` / 孤儿过继（完成进程生命周期与资源零泄漏回收）。

### Q23. 本实验与 OS 原理课程的对应关系及简化差异是什么？
- **对应知识点**：CPU 特权级隔离、异常/系统调用机制、进程控制块与进程状态转换、虚拟地址空间与多级页表（Sv39）、ELF 装载、写时复制（COW）与引用计数、僵尸/孤儿进程回收。
- **实验简化/未覆盖的 OS 原理内容**：无真实文件系统与磁盘按需加载（ELF 直接链接在内核中）、无按需分页（demand paging）与页面置换（swap）、无文件 `mmap` 页缓存与 `madvise`、单核无多核 SMP 与跨核 TLB shootdown、调度器为最简时间片轮转（多级调度算法留待 Lab6）。

### Q24. 实验实现与 AI 协作调试中遇到了哪些实际 Bug，如何定位和修复的？
1. **`do_fork()` 进程数超限内存/引用泄漏**：原 `nr_process >= MAX_PROCESS` 分支直接跳转到 `bad_kstack`，遗漏释放已复制的 `proc->mm`，在 COW 下会永久泄漏共享物理页引用计数；通过新增 `bad_mm` 标签释放 `mm` 修复。
2. **`exit_range()` 页目录回收缺陷**：原实现仅靠局部循环变量判定 `free_pd0`，当多个 VMA 共享同一 `pd0` 时可能误释放仍有有效项的 `pd0` 或泄漏叶页表；改为全量扫描 `pd0[0..NPDEENTRY-1]` 后修复，并在 10 项 COW 测试中以 `nr_free_pages()` 前后守恒验证零泄漏。
3. **`do_wait()` 在 COW 栈页上直接解引用风险**：原 `*code_store = proc->exit_code` 在父进程栈页处于只读 COW 状态时会引发 S 态缺页；改为通过两阶段加锁 `copy_to_user()` 安全写回。
4. **QEMU 10.2.2 + OpenSBI v1.7 启动地址为 `0x0`**：旧版 `-device loader,file=bin/ucore.img,addr=0x80200000` 未填充 `fw_dynamic_info.next_addr`，对照 Lab4 统一改为 `-kernel bin/ucore.img` 后 `make grade` 13/13 满分通过。

> **提交前小提醒**（对应指导书 `lab5_5_lab_requirement.html`）：如课程提交前要求检查基础题注释，请核对代码中所有标注 `lab5` / `YOUR CODE` 的位置是否已保留标记并按组内分工填写对应学号。
