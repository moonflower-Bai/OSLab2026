# Design

## Context

基线 `d58fb6d` 的 Lab 5 已经在 `proc.c` 中提供 `alloc_proc()`、`kernel_thread()`、`do_fork()`、`proc_init()`、`proc_run()` 和 `cpu_idle()`，并在 `syscall.c` 中完成用户 ecall 分发。`init_main()` 仍是 Lab 4 的打印版本，`user_main()`、`kernel_execve()`、`do_execve()`、`load_icode()` 和 `do_wait()` 尚未实现，`do_exit()` 是 panic 占位。

`proc_struct` 已经包含 `mm`、`tf`、`pgdir`、`exit_code`、`wait_state` 和 `cptr/yptr/optr`。`mm_create()`、`setup_pgdir()`、`mm_map()`、`exit_mmap()`、`mm_destroy()`、`pgdir_alloc_page()` 和 `user_mem_check()` 可用；`proc_run()` 按 Sv39 写 `satp`，页表的物理地址保存在 `proc->pgdir`。

## Goals / Non-Goals

**Goals:**

- 让 `init_main()` 创建 `user_main`，并等到所有用户进程退出后完成启动阶段的收尾。
- 让 `user_main()` 从镜像中选择用户程序并通过 `kernel_execve()` 进入用户态。
- 让 `do_execve()`/`load_icode()` 安全地替换当前地址空间、装载 ELF、建立用户栈并准备好从 `sret` 返回的用户现场。
- 让 `do_wait()` 正确处理父子关系、睡眠唤醒、僵尸态回收和错误返回。
- 用可在 QEMU virt 的 S 态运行的独立测试验证上述行为，包括第一次 `sret` 进入 U 态。

**Non-Goals:**

- 不实现用户 fork 的地址空间复制（`copy_mm()`、`dup_mmap()`、`copy_range()`）。
- 不实现 `do_exit()`、`do_yield()`、`do_kill()` 或完整用户进程生命周期。
- 不实现 COW，不改变系统调用 ABI、trap 入口、pmm/vmm 或调度器。
- 不声称完整 Lab 5 评分通过；完整启动仍依赖功能模块三和四。

## Decisions

- **`alloc_proc()` 显式初始化 Lab 5 字段**：保留 `memset` 零初始化，同时显式写出 `mm = NULL`、`tf = NULL`、`wait_state = 0`、`exit_code = 0` 和 `cptr/yptr/optr = NULL`，让未注册 PCB 的字段语义清楚；`pgdir` 保持内核页目录物理地址。
- **`kernel_thread()` 保持既有约定**：`s0` 保存函数指针，`s1` 保存参数，`epc` 指向 `kernel_thread_entry`，`status` 设置 SPP/SPIE 并关闭 SIE。新线程仍通过 `forkret` 和 trap 返回路径进入入口，不改变 Lab 4 行为。
- **`init_main()` 作为启动收尾点**：创建 `user_main` 后循环调用 `do_wait(0, NULL)`，每次成功回收后让出 CPU；没有子进程时 `do_wait()` 返回 `-E_BAD_PROC`，循环结束。随后检查 initproc 没有子进程、`nr_process == 2` 且 `proc_list` 只剩 initproc，打印 `all user-mode processes have quit.` 和 `init check memory pass.`。
- **`user_main()` 只负责选择程序**：有 `TEST` 宏时使用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`，否则使用 `KERNEL_EXECVE(exit)`；执行失败时 panic，不返回业务逻辑。
- **`kernel_execve()` 不复用内核 ebreak 取巧路径**：直接调用 `do_execve()`；成功后取 `current->tf`，用内联汇编把 `sp` 指向该 trapframe 并跳转 `__trapret`。这样复用 `RESTORE_ALL` 和 `sret`，不依赖 trap 层把内核 ebreak 解释成系统调用。成功路径不返回；`do_execve()` 返回错误时原样返回。
- **`do_execve()` 的替换顺序**：先用 `user_mem_check()` 校验并复制程序名（长度截到 `PROC_NAME_LEN`）；若当前进程已有 mm，先切回 `boot_pgdir_pa` 并 `sfence.vma`，再递减引用计数，计数归零时依次 `exit_mmap()`、`put_pgdir()`、`mm_destroy()`，然后清空 `current->mm` 并把 `current->pgdir` 恢复为内核页目录。之后调用 `load_icode()`；成功时用 `set_proc_name()` 更新名字，失败时沿用既有语义调用 `do_exit()`，不把错误返回给已经失去旧地址空间的进程。
- **`load_icode()` 的校验与清理**：
  - 要求 `current->mm == NULL`，校验二进制非空、ELF 头范围、magic、程序头表范围和每个 PT_LOAD 的 `p_filesz <= p_memsz`、文件范围以及用户地址范围。
  - 按 `mm_create()` → `setup_pgdir()` → 逐段 `mm_map()`/`pgdir_alloc_page()` 的顺序建立映像；文件内容按页复制，BSS 按页清零；每个段的 VMA 权限由 `p_flags` 映射为 `VM_*`，PTE 权限由 `VM_*` 映射为 `PTE_U|PTE_V|R/W/X`。
  - 用户栈固定映射 `[USTACKTOP - USTACKSIZE, USTACKTOP)`，带 `VM_STACK`，并在栈顶预分配 4 个 `PTE_USER` 页。
  - 成功后才把新 mm 计数加一、挂到 `current->mm`，把 `current->pgdir` 设为 `PADDR(mm->pgdir)` 并用 Sv39 写 `satp`，随后执行 `sfence.vma`。
  - 复用当前 trapframe：清零后设置 `gpr.sp = USTACKTOP`、`epc = e_entry`、`status = (sstatus 清除 SPP/SIE/SPIE) | SPIE`，保留 SUM 等其他位，使用户态中断在 `sret` 后可用。
  - 失败时按“页映射 → 页目录 → mm”的逆序清理，返回负错误码。
- **`do_wait()` 的等待语义**：先校验非空 `code_store` 的用户写权限。`pid != 0` 时只接受 `find_proc(pid)` 且 `parent == current` 的子进程；`pid == 0` 时遍历 `current->cptr`。没有匹配子进程时返回 `-E_BAD_PROC`；有子进程但都不是僵尸时把当前进程置为 `PROC_SLEEPING`、`wait_state = WT_CHILD` 并调用 `schedule()`，醒来后若带 `PF_EXITING` 则退出，否则重新查找。找到僵尸后拒绝 idleproc/initproc，写退出码，在关中断临界区内 `unhash_proc()` 和 `remove_links()`，随后释放内核栈和 PCB，返回 `0`。
- **测试策略**：新增 `lab5/tests/userprocess/`，用自定义 `kern_init` 链接实际 `pmm.c`、`vmm.c`、`proc.c`、调度器、trap 入口和内核库，在 QEMU virt 的 S 态运行。测试直接包含 `proc.c` 以检查静态函数；构造合成 ELF，验证 `alloc_proc()`/`kernel_thread()`、`load_icode()` 的映像和 trapframe、`do_execve()` 的地址空间替换与命名、`do_wait()` 的僵尸回收，最后用 `kernel_execve()` → `__trapret` → `sret` 执行用户页中的 `lui/addi/ecall`，由测试 `trap()` 确认已进入 U 态并关停 QEMU。

## Risks / Trade-offs

- **依赖未完成模块**：`do_exit()` 仍是 panic 占位，`copy_mm()` 不支持用户 fork，因此完整用户程序的退出和 fork 测试要等功能模块三/四。本变更只保证第一个用户程序能装入、进入 U 态并在异常路径上被观察到。
- **页表切换风险**：`load_icode()` 切换 `satp` 后必须保证内核代码、内核栈和当前执行路径仍被新页表映射；`setup_pgdir()` 复制内核页目录正是依赖这一点。切换前不做其他可能触发缺页或调度的操作。
- **ELF 边界**：测试使用合成 ELF；真实用户程序的重叠段、异常 `p_align` 等边界由范围检查和 `mm_map()` 的重叠检查拒绝，而不是猜测修复。
- **工具链**：测试需要 RISC-V 交叉编译器和 `qemu-system-riscv64`；缺少时如实记录环境条件，不把未运行写成通过。

## Migration Plan

无接口迁移。实现完成后，`init_main()` 的旧打印行为被启动链替代，`alloc_proc()`/`kernel_thread()` 的 Lab 4 约定保持不变。需要回退时只撤回本变更涉及的函数和测试目录。
