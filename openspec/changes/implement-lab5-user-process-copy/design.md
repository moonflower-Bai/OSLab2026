# Design

## Context

基线 `d58fb6d` 中，`do_fork()` 已负责 `alloc_proc()`、`setup_kstack()`、`copy_thread()`、`get_pid()`、`set_links()` 和 `wakeup_proc()`。`copy_mm()` 仍是“当前进程有 mm 就返回 `-E_INVAL`”的占位；`vmm.c` 和 `pmm.c` 只留下 `//lab5 function3` 标记。

`alloc_proc()` 用 `memset` 清零，因此内核线程路径的 `proc->mm == NULL`、`proc->pgdir == boot_pgdir_pa` 已经成立。`mm_create()` 把新 mm 的引用计数初始化为 0，`exit_mmap()` 和 `mm_destroy()` 都要求计数为 0；`mm_count_inc()` 把新用户 mm 的计数置为 1。

## Goals / Non-Goals

**Goals:** 让普通用户 fork 得到与父进程内容相同但物理页独立的地址空间；让 `CLONE_VM` 路径共享 `mm_struct` 并正确增加引用；失败时释放已分配的部分；保持 `do_fork()` 的父子返回值和 trapframe 约定。

**Non-Goals:** 不实现 COW，不把 `share=true` 用作写时复制；不实现练习二的 ELF 装载和首个用户进程，不实现练习四的进程退出、让出、终止，不修改练习一的 syscall ABI，不重写 `do_fork()` 的调度和进程树流程。

## Decisions

- **`copy_mm()` 的三条路径**
  - `current->mm == NULL`：内核线程，直接返回 0，不建立 mm，保持 `proc->mm == NULL`。
  - `clone_flags & CLONE_VM`：共享父进程 mm，`mm_count_inc(oldmm)`，`proc->mm = oldmm`，`proc->pgdir` 使用父进程已保存的物理 pgdir。
  - 普通 fork：`mm_create()` + `setup_pgdir()`，在 `lock_mm(oldmm)` 下调用 `dup_mmap()`；成功后把新 mm 计数加一，设置 `proc->mm` 和 `PADDR(mm->pgdir)`。
- **失败回滚顺序**：普通 fork 的 `dup_mmap()` 失败时先解锁父 mm，再对新 mm 执行 `exit_mmap()`、`put_pgdir()`、`mm_destroy()`。此时新 mm 计数仍为 0，满足 `exit_mmap()` 和 `mm_destroy()` 的断言；已复制的页和页表由 `exit_mmap()` 回收，VMA 由 `mm_destroy()` 回收。
- **`dup_mmap()`**：按源 VMA 链表顺序逐个调用 `mm_map()`，区间长度、权限与原 VMA 一致；随后对同一区间调用 `copy_range(..., false)`。不改写源 VMA，不改变源页权限。失败时直接返回负错误码，由调用者负责回滚；`mm_map()` 的 `-E_INVAL` 原样传播。
- **`copy_range()`**：从 `start` 到 `end` 逐页扫描。源地址没有页表路径时跳过整个 PTSIZE 区间；源 PTE 无效时跳过该页；源 PTE 有效时分配新页、复制整页、用源 PTE 的 `PTE_USER` 权限通过 `page_insert()` 建立目标映射。`page_insert()` 负责目标页引用计数和可能的中间页表分配。分配或映射失败返回 `-E_NO_MEM`，并释放本函数刚分配但尚未成功映射的页。基础 fork 始终复制页面，`share` 参数保留为后续 COW 扩展的接口，不在此变更中启用共享页。
- **`do_fork()` 集成**：不重写现有流程。`copy_mm()` 成功后，`copy_thread()` 把子进程 `a0` 置 0、恢复父进程用户栈，父进程从 `do_fork()` 得到子进程 pid。若 `copy_mm()` 返回错误，`do_fork()` 走现有 `bad_kstack` 路径释放内核栈和 PCB。

## Risks / Trade-offs

- 复制期间父进程可能修改 VMA 或页表；`copy_mm()` 用 `lock_mm(oldmm)` 覆盖 `dup_mmap()` 的遍历，但 Linux 风格的并发修改不在本实验范围。
- `copy_range()` 复制每个有效页会消耗较多物理页；这是普通 fork 的预期成本，不是 COW 优化。
- `do_fork()` 在 `copy_mm()` 成功后若进程数达到上限，现有基线路径不会回收新 mm；该上限路径不属于本次正文验收，未额外改写 `do_fork()` 的全局流程。
- 测试依赖 RISC-V 交叉编译器和 QEMU virt；缺少工具时记录环境条件，不把未运行写成通过。

## Migration Plan

无接口迁移。实现完成后，普通 fork 使用新地址空间，内核线程路径保持原样。若需要回退，只撤回 `copy_mm()`、`dup_mmap()`、`copy_range()` 和对应测试。
