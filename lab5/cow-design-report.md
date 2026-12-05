# uCore Lab5 `fork()` 写时复制（Copy-On-Write）设计报告

## 1. 背景与基线集成

本设计在 `Dev/Lab5/baijingren/challenge` 分支上完成，首先快进集成了 Lab5 基础题提交 `aa6607b`（`origin/Dev/Lab5/hews/process-control`），涵盖第一用户进程启动（`load_icode` / `do_execve` / `kernel_execve`）、地址空间复制（`copy_range` / `dup_mmap` / `copy_mm`）、系统调用分发（`syscall` / `exception_handler`）以及进程控制（`do_exit` / `do_wait` / `do_kill` / `do_yield`）。

在改造前的基线回归中发现，宿主机运行的 QEMU 10.2.2（内置 OpenSBI v1.7）在使用旧版 `-device loader,file=bin/ucore.img,addr=0x80200000` 启动时不会填充 `fw_dynamic_info.next_addr`（导致 OpenSBI 跳转到 `0x0000000000000000`）。参考本仓库 `lab4/Makefile` 与 `lab4/tools/grade.sh` 的一致做法，将 `lab5/Makefile` 与 `lab5/tools/grade.sh` 的启动参数统一为 `-kernel bin/ucore.img`，并在改动前完成了基线 `aa6607b` 的全量回归（`grade.sh` 13/13 满分 130/130、`userprocess` 与 `mmcopy` 通过）。

在基线之上，本实现将普通用户进程 `fork()`（不携带 `CLONE_VM`）的用户页复制由立即整页深拷贝改造为按需写时复制（COW），并同时覆盖 RISC-V 用户态写缺页处理、`copy_to_user()` 内核隔离回写、失败清理与 `exit`/`exec` 资源回收，以及针对 Dirty COW 类映射竞态的防御性保障。

---

## 2. 核心代码入口与调用链

| 模块 | 文件与函数入口 | 职责说明 |
| :--- | :--- | :--- |
| PTE 软件位定义 | `lab5/kern/mm/mmu.h` (`PTE_COW`) | 利用 RISC-V Sv39 保留软件位 `PTE_SOFT`（`0x300`）中的 bit 8 定义 `PTE_COW = 0x100`，与 `PTE_USER` 解耦。 |
| 地址空间共享映射 | `lab5/kern/mm/vmm.c` (`dup_mmap`)<br>`lab5/kern/mm/pmm.c` (`copy_range`) | `dup_mmap()` 以 `share = 1` 调用 `copy_range()`；将父进程可写页降级为只读 + `PTE_COW` 并失效 TLB，子进程映射同一物理页递增引用计数；普通只读页不置 `PTE_COW` 直接只读共享；未映射空洞跳过。 |
| 写缺页异常分发 | `lab5/kern/trap/trap.c` (`exception_handler`) | 拦截用户态 `CAUSE_STORE_PAGE_FAULT`（`scause == 15`），调用 `do_pgfault(current->mm, tf->cause, tf->tval)`；返回 `0` 时不递增 `tf->epc`，由 `sret` 重试原存储指令；返回非 `0` 时打印现场并 `do_exit(-E_KILLED)`。 |
| COW 缺页解除 | `lab5/kern/mm/vmm.c` (`do_pgfault`, `ensure_user_page_writable_locked`) | 持 `mm_lock` 校验地址范围、VMA 写权限、栈保护页及当前 PTE 权限；`page_ref == 1` 时原地恢复 `PTE_W` 并清 `PTE_COW`；`page_ref > 1` 时分配新页、拷贝 4 KiB 并调用 `page_insert()` 切换映射、失效 TLB、递减旧页引用。 |
| 内核安全回写 | `lab5/kern/mm/vmm.c` (`copy_to_user`)<br>`lab5/kern/process/proc.c` (`do_wait`) | `copy_to_user()` 全程持 `mm_lock` 执行两阶段写回：先校验全部页并解除 COW，再逐页重查当前 PTE 权限后经 `page2kva()` 写入；`do_wait()` 改为调用 `copy_to_user()` 写回退出码，防止父进程在 COW 栈页上发生内核态缺页。 |
| 进程与页表回收 | `lab5/kern/process/proc.c` (`do_fork`, `do_exit`, `do_execve`)<br>`lab5/kern/mm/pmm.c` (`unmap_range`, `exit_range`) | `do_fork()` 进程数超限时经 `bad_mm` 回收 `mm` 防止引用泄漏；`exit_range()` 全扫描 `pd0[0..511]` 确保空页目录安全回收；`do_exit`/`do_execve` 通过 `exit_mmap()` 递减共享页引用计数。 |

主要控制流调用链如下：
1. **建立共享**：`sys_fork` -> `do_fork(0, ...)` -> `copy_mm` -> `lock_mm(oldmm)` -> `dup_mmap(mm, oldmm)` -> `copy_range(to->pgdir, from->pgdir, start, end, 1)`。
2. **用户态写入缺页**：用户存储指令 -> `__alltraps` -> `trap` -> `exception_handler`（`CAUSE_STORE_PAGE_FAULT`）-> `do_pgfault` -> `lock_mm` -> `ensure_user_page_writable_locked` -> `__trapret` -> `sret` 重试原存储指令。
3. **内核代写用户缓冲区**：`do_wait` / 内核调用者 -> `copy_to_user(mm, dst, src, len)` -> `lock_mm` -> `user_mem_check` -> 逐页 `ensure_user_page_writable_locked` -> 逐页二次校验 PTE 并 `memcpy(page2kva(page) + off, ...)` -> `unlock_mm`。

---

## 3. COW 页表映射有限状态自动机（FSM）

从单个进程页表中某虚拟页 `va` 的视角，可将写时复制生命周期建模为一个确定性有限状态自动机 $M = (S, \Sigma, \delta, s_0, F)$：

- **状态集合 $S$**（由当前叶 PTE 权限位与物理页引用计数 `Page.ref` 共同确定，5 个状态两两互斥）：
  1. `Unmapped`：`PTE_V = 0`（或中间级页表缺失）。
  2. `Private_RW`：`PTE_V = 1, PTE_U = 1, PTE_R = 1, PTE_W = 1, PTE_COW = 0`，且（对独立 `mm`）`Page.ref == 1`。
  3. `COW_Shared`：`PTE_V = 1, PTE_U = 1, PTE_R = 1, PTE_W = 0, PTE_COW = 1`，且 `Page.ref >= 2`（多进程共享，写时必须分配并拷贝）。
  4. `COW_Exclusive`：`PTE_V = 1, PTE_U = 1, PTE_R = 1, PTE_W = 0, PTE_COW = 1`，且 `Page.ref == 1`（仅剩当前映射持有，写时零分配原地恢复）。
  5. `True_RO`：`PTE_V = 1, PTE_U = 1, PTE_R = 1, PTE_W = 0, PTE_COW = 0`（如 `.text`、`.rodata` 或显式只读映射，`Page.ref >= 1`）。
- **初始状态 $s_0$**：`Unmapped`。
- **终止（回收）状态集合 $F$**：`{Unmapped}`（进程 `exit` / `exec` 释放映射并回收页表）。
- **输入事件集合 $\Sigma$**：`map_rw`（加载可写段/栈）、`map_ro`（加载只读段）、`fork`（不带 `CLONE_VM` 的 `dup_mmap`）、`clone_vm`（共享 `mm`）、`write_ok`（用户态 store fault 或 `copy_to_user` 且内存充足）、`write_oom`（共享页写入时 `alloc_page()` 失败）、`peer_release`（其他共享者分裂、`exit` 或 `exec` 使 `Page.ref` 递减）、`unmap`（本进程 `exit`/`exec`/`unmap_range`）。

### 3.1 确定性状态转移图

```mermaid
stateDiagram-v2
    [*] --> Unmapped
    Unmapped --> Private_RW : map_rw (PTE_W=1, ref=1)
    Unmapped --> True_RO : map_ro (PTE_W=0, PTE_COW=0, ref=1)
    Unmapped --> Unmapped : write_ok / write_oom [拒绝 -E_INVAL, 不按需分配]

    Private_RW --> COW_Shared : fork() [清 PTE_W, 置 PTE_COW, sfence.vma, ref 1->2]
    Private_RW --> Private_RW : clone_vm [共享同一 mm, PTE 与 ref 不变]
    Private_RW --> Private_RW : write_ok [硬件直接写入, 无缺页]
    Private_RW --> Unmapped : unmap [ref 1->0, free_page]

    COW_Shared --> COW_Shared : fork() [重复 fork, 保持 PTE_COW, ref++]
    COW_Shared --> COW_Shared : peer_release [递减后仍 ref >= 2]
    COW_Shared --> COW_Exclusive : peer_release [递减后 ref == 1]
    COW_Shared --> Private_RW : write_ok [alloc+memcpy+page_insert, 新页 ref=1, 旧页 ref--, sfence.vma]
    COW_Shared --> COW_Shared : write_oom [返回 -E_NO_MEM / 0, 保持原状]
    COW_Shared --> Unmapped : unmap [ref--, 仍 >= 1 不释放]

    COW_Exclusive --> COW_Shared : fork() [ref 1->2]
    COW_Exclusive --> Private_RW : write_ok / write_oom [原地置 PTE_W 清 PTE_COW, PPN 不变, 0 分配, sfence.vma]
    COW_Exclusive --> Unmapped : unmap [ref 1->0, free_page]

    True_RO --> True_RO : fork() [只读共享, 不置 PTE_COW, ref++]
    True_RO --> True_RO : write_ok / write_oom [拒绝 -E_INVAL / 0, 终止用户进程]
    True_RO --> Unmapped : unmap [ref--, 归零释放]
```

### 3.2 FSM 状态转移矩阵表

| 当前状态 | 输入事件 | 下一状态 | PTE / `Page.ref` / TLB 与错误处理动作 |
| :--- | :--- | :--- | :--- |
| `Unmapped` | `map_rw` | `Private_RW` | 分配物理页（`ref=1`），写 `PTE_U\|PTE_R\|PTE_W`，`sfence.vma`。 |
| `Unmapped` | `map_ro` | `True_RO` | 分配物理页（`ref=1`），写 `PTE_U\|PTE_R`（可选 `PTE_X`，无 `PTE_W`/`PTE_COW`）。 |
| `Unmapped` | `write_ok` / `write_oom` | `Unmapped` | 拒绝（`do_pgfault` 返回 `-E_INVAL` 终止进程；`copy_to_user` 返回 `0`）。 |
| `Private_RW` | `fork` | `COW_Shared` | 父 PTE 清 `PTE_W` 置 `PTE_COW` 并 `sfence.vma`；子页表映射同页，`ref: 1 -> 2`（子初始也为 `COW_Shared`）。 |
| `Private_RW` | `clone_vm` | `Private_RW` | 仅 `mm_count++`，不改动 PTE，不增加 `Page.ref`。 |
| `Private_RW` | `unmap` | `Unmapped` | 清 PTE，`sfence.vma`，`ref: 1 -> 0` 释放物理页。 |
| `COW_Shared` | `fork` | `COW_Shared` | 保持 `!PTE_W & PTE_COW`，子页表共享同页，`ref++`。 |
| `COW_Shared` | `peer_release`（仍 `ref >= 2`） | `COW_Shared` | 另一共享者分裂或退出使 `ref--`，本进程 PTE 无需修改。 |
| `COW_Shared` | `peer_release`（降至 `ref == 1`） | `COW_Exclusive` | 另一共享者分裂或退出使 `ref` 降至 `1`，本进程成为独占持有者（延迟至下次写时原地恢复）。 |
| `COW_Shared` | `write_ok` | `Private_RW` | 分配新页拷贝 4 KiB，`page_insert` 切换 PPN 并置 `PTE_W` 清 `PTE_COW`，`sfence.vma`，旧页 `ref--`，新页 `ref=1`。 |
| `COW_Shared` | `write_oom` | `COW_Shared` | `alloc_page()` 失败返回 `-E_NO_MEM`（用户态杀进程释放引用；`copy_to_user` 返回 `0`），原页内容与 `ref` 不变。 |
| `COW_Shared` | `unmap` | `Unmapped` | 清 PTE，`sfence.vma`，`ref--`（其他共享者继续安全持有）。 |
| `COW_Exclusive` | `fork` | `COW_Shared` | 保持 `!PTE_W & PTE_COW`，子页表共享同页，`ref: 1 -> 2`。 |
| `COW_Exclusive` | `write_ok` / `write_oom` | `Private_RW` | **零分配原地恢复**：原 PPN 不变，置 `PTE_W` 清 `PTE_COW`，`sfence.vma`；即使 `nr_free_pages() == 0` 仍成功。 |
| `COW_Exclusive` | `unmap` | `Unmapped` | 清 PTE，`sfence.vma`，`ref: 1 -> 0` 释放物理页。 |
| `True_RO` | `fork` | `True_RO` | 不置 `PTE_COW`，直接只读共享同页，`ref++`。 |
| `True_RO` | `write_ok` / `write_oom` | `True_RO` | 严格拒绝（`-E_INVAL` / `0`），共享只读页内容字节级完好，用户进程被 `-E_KILLED` 终止。 |
| `True_RO` | `unmap` | `Unmapped` | 清 PTE，`sfence.vma`，`ref--`（归零释放）。 |

---

## 4. 物理页引用计数（`Page.ref`）变化

`struct Page.ref` 精确统计当前所有活跃页表中指向该物理页的有效叶 PTE 数量（注意：`CLONE_VM` 线程共享同一个 `mm_struct` 与根页表，因此只递增 `mm->mm_count`，不重复增加 `Page.ref`）。

### 4.1 典型场景 `Page.ref` 演化表

| 场景阶段 | 操作 | 原物理页 `P0.ref` | 新物理页 `P1.ref` | 父 PTE 权限 | 子 PTE 权限 |
| :--- | :--- | :---: | :---: | :--- | :--- |
| 初始状态 | 父进程拥有私有数据页 `P0` | `1` | — | `U\|R\|W` | — |
| 首次 `fork()` | `copy_range(..., share=1)` | `1 -> 2` | — | `U\|R\|COW` | `U\|R\|COW` |
| 父先写（或子先写） | `do_pgfault` 发现 `ref == 2` | `2 -> 1` | `0 -> 1` | 写入方：`U\|R\|W` (`P1`) | 另一方：`U\|R\|COW` (`P0`) |
| 另一方随后写 | `do_pgfault` 发现 `ref == 1` | `1`（不变） | `1`（不变） | `U\|R\|W` (`P1`) | `U\|R\|W` (`P0`，**PPN 不变**) |
| 重复 `fork()`（4 进程共享） | 连续 3 次 `fork()` | `1 -> 2 -> 3 -> 4` | — | 全为 `U\|R\|COW` | 全为 `U\|R\|COW` |
| 前 3 个进程依次写 | 3 次分裂分配 `P1/P2/P3` | `4 -> 3 -> 2 -> 1` | 各为 `1` | 各自 `U\|R\|W` | 最后 1 个仍为 `U\|R\|COW` |
| 最后 1 个进程写 | `do_pgfault` 发现 `ref == 1` | `1`（原地恢复） | — | — | `U\|R\|W` (`P0`，**PPN 不变**) |
| 共享状态下子 `exit`/`exec` | `exit_mmap` -> `unmap_range` | `2 -> 1` | — | `U\|R\|COW` (`ref == 1`) | 已释放 |
| 随后父进程写入 | `do_pgfault` 发现 `ref == 1` | `1`（原地恢复） | — | `U\|R\|W` (`P0`，0 分配) | — |
| 最后一个持有者 `exit`/`exec` | `page_remove_pte` | `1 -> 0`（`free_page`） | — | 已释放 | — |
| `CLONE_VM` 线程创建 | `mm_count_inc(oldmm)` | `1`（不变） | — | 共享同一 `pgdir` (`U\|R\|W`) | 同左 |

---

## 5. 权限与 TLB 不变量

内核在所有路径中严格维护以下 5 条不变量：

1. **互斥不变量（Write / COW Mutually Exclusive）**：任意有效用户叶 PTE 绝不出现 `(pte & PTE_W) && (pte & PTE_COW)`。若发现违背（防御性检查），`ensure_user_page_writable_locked()` 直接返回 `-E_INVAL` 拒绝写入。
2. **私有独占可写不变量**：对非 `CLONE_VM` 共享的独立 `mm_struct`，凡叶 PTE 置位 `PTE_W` 的用户页，其底层物理页必满足 `page_ref(page) == 1`；任何 `page_ref(page) > 1` 的用户页必满足 `!(pte & PTE_W)`。
3. **真正只读页不可升级不变量**：若原始映射无 `PTE_W`（或 VMA 无 `VM_WRITE`），`copy_range()` 绝不置位 `PTE_COW`；`ensure_user_page_writable_locked()` 要求同时满足 `vma->vm_flags & VM_WRITE` 且 `pte & PTE_COW` 才允许 COW 解除，保证 `.text` / `.rodata` 和显式只读 PTE 永远不可写。
4. **未映射页语义不变量**：`ensure_user_page_writable_locked()` 使用 `get_pte(mm->pgdir, la, 0)`（`create = 0`），且要求 `(*ptep & (PTE_V | PTE_U)) == (PTE_V | PTE_U)`，绝不为未映射空洞、栈保护页（`[vm_start, vm_start + PGSIZE)`）或越界地址按需分配物理页。
5. **TLB 失效顺序不变量**：
   - 在 `copy_range()` 清除父进程 `PTE_W`、置位 `PTE_COW` 后，**立即**调用 `tlb_invalidate(from, start)`（`sfence.vma la`），确保父进程返回用户态后无法借旧的可写 TLB 表项绕过 COW 故障。
   - 在 `do_pgfault()` 独占原地恢复写权限时，写回新 PTE 后立即执行 `tlb_invalidate(mm->pgdir, la)`，避免重试 store 指令时命中陈旧只读 TLB 造成无限缺页循环。
   - 在 `page_insert()` 切换至新物理页时，严格按“写入新 PTE -> `tlb_invalidate(pgdir, la)` -> `page_ref_dec(old_page)`（归零则 `free_page`）”顺序执行，杜绝释放后残留 TLB 指针（use-after-free）。
   - 在 `do_exit()` 与 `do_execve()` 中，先切换到 `boot_pgdir_pa` 并 `sfence.vma`，再释放旧 `mm` 及其页表。

---

## 6. 失败路径与资源清理

1. **`copy_range()` 单页插入失败回滚**：若 `from` 页表项已从 `PTE_W` 降级为 `PTE_COW`，而随后 `page_insert(to, page, start, perm)` 因分配子进程页表页失败返回 `-E_NO_MEM`，则立即恢复 `*ptep = orig_pte` 并调用 `tlb_invalidate(from, start)` 后返回错误。
2. **`dup_mmap()` / `copy_mm()` 中途 OOM 清理**：`copy_mm()` 在 `dup_mmap()` 返回非零时依次调用 `exit_mmap(mm)`、`put_pgdir(mm)`、`mm_destroy(mm)`。`exit_mmap(mm)` 将已映射的共享页从子页表移除并递减 `page_ref`（父进程对应物理页引用计数准确回退至 1）；父进程已降级的页仍处于合法 `PTE_COW`（`ref == 1`）状态，下一次写入将零分配原地恢复写权限。
3. **`do_fork()` 进程数超限清理（修复基线遗漏）**：原 `proc.c` 在 `nr_process >= MAX_PROCESS` 时直接跳至 `bad_kstack`，未释放 `copy_mm()` 已创建的 `proc->mm`。现新增 `bad_mm` 标签，递减 `mm_count(mm)` 并在归零时完整调用 `exit_mmap`/`put_pgdir`/`mm_destroy`，避免子进程 `mm` 与父进程共享物理页引用永久泄漏。
4. **`exit_range()` 页目录回收（修复基线缺陷）**：原 `exit_range()` 仅依据当前 VMA 循环局部标志判断 `free_pd0`，当多个 VMA 共享同一 `pd0` 时可能误释放仍有有效表项的 `pd0` 或泄漏叶页表。现改为在清理区间叶页表后全量扫描 `pd0[0..NPDEENTRY-1]`，仅当全部 512 项均无效时才释放 `pd0` 并清空 `pgdir[PDX1]`。
5. **`do_pgfault()` 内存耗尽路径**：
   - 当 `page_ref > 1` 且 `alloc_page()` 返回 `NULL` 时，直接返回 `-E_NO_MEM`，原 PTE 保持 `PTE_COW` 且 `!PTE_W`，原物理页引用计数和内容完全不变；用户态由 `exception_handler` 调用 `do_exit(-E_KILLED)` 退出并释放其持有的引用，保护其他共享进程不受影响。
   - 当 `page_ref == 1` 时走原地恢复分支，**不调用 `alloc_page()`**，即便在系统 `nr_free_pages() == 0` 条件下也能成功恢复写权限。
6. **`copy_to_user()` 跨页部分失败路径**：第一阶段先完成全部目标页的 `ensure_user_page_writable_locked()`；若后半段任一页为真正只读、未映射或 OOM，立即解锁返回 `0`，**不向用户缓冲区写入任何字节**，保证跨页写回的写入完整性。

---

## 7. Dirty COW 映射竞态分析与防御性回归测试

### 7.1 Dirty COW（CVE-2016-5195）成因剖析

经典 Linux Dirty COW 漏洞本质上是**权限判断（及 COW 解除尝试）与实际写入落盘之间的 TOCTOU（Time-of-Check to Time-of-Use）映射竞态**：
1. 线程 A 经 `/proc/self/mem` 或 `ptrace` 写入只读私密映射（`MAP_PRIVATE`，只读文件页缓存），内核路径（`get_user_pages` 带 `FOLL_WRITE | FOLL_FORCE`）第一次尝试发现目标页只读并触发 COW；
2. 内核在故障重试循环中释放 `mmap_sem` / 页表锁后重新获取页面，并清除 `FOLL_WRITE` 标志（默认以为刚完成的 COW 已建立私有可写页）；
3. 与此同时，线程 B 并发调用 `madvise(MADV_DONTNEED)` 丢弃该进程刚建立的私有匿名页，使映射重新回退为指向底层只读页缓存；
4. 线程 A 在下一次重试时因已跳过 `FOLL_WRITE` 检查，直接拿到底层只读共享页缓存的 `struct page *` 并向其写入，从而绕过只读权限篡改了所有进程共享的只读文件页。

### 7.2 能否在 uCore 中复现原版 Dirty COW？环境差异与等价模拟模型

与 `https://dirtycow.ninja/` 展示的 Linux 用户态 PoC 相比，当前 uCore Lab5 存在四项架构差异，因此**无法直接照搬 Linux 用户态多线程 PoC**：
1. **无文件系统页缓存与文件 `mmap`**：uCore Lab5 尚未实现文件系统和只读文件共享页缓存。
2. **无 `madvise(MADV_DONTNEED)` 与 `/proc/self/mem` 系统调用**：用户态无法在内核写回重试的窗口内主动并发撤销自身私有页。
3. **单核 QEMU 运行环境**：单核下无多核真并行同时修改同一 `mm_struct` 的页表（仅在释放锁或时钟抢占切换 `CLONE_VM` 线程时可能交叉）。

尽管如此，Dirty COW 的核心缺陷机制——**“权限判定／初次 COW 解除”与“最终写入物理页”之间脱离锁保护且重试时跳过当前 PTE 写权限复核（TOCTOU）”**——在 uCore Lab5 的内核代写用户缓冲区（`copy_to_user`、`do_wait`）与缺页处理（`do_pgfault`）中完全可以**等价建模并确定性复现**：
- 在 `lab5/tests/cow/test.c` 的 `[COW TEST 10]` 中，构造了一个只读共享后备页 `ro_backing`（`victim_mm` 仅持有 `VM_READ` + `PTE_U|PTE_R` 只读映射，`attacker_mm` 持有 `VM_READ|VM_WRITE` VMA 且初始以 `PTE_COW` 共享 `ro_backing`）：
  1. **缺陷路径复现（`vulnerable_dirty_cow_write`）**：模拟补丁前 Linux `get_user_pages` 的重试漏洞——第一遍通过 `user_mem_check` 并完成一次 `do_pgfault` 分裂出私有页；在释放锁后的竞争窗口执行 `simulate_madvise_dontneed_race()`，丢弃私有页并将 `TEST_VA` 重新映射回只读共享页 `ro_backing`（`PTE_U|PTE_R`，无 `PTE_W`、无 `PTE_COW`）；随后缺陷重试路径默认之前已完成 COW、跳过当前 PTE 权限复核，直接通过 `get_page()` 取物理页并经 `page2kva()` 写入 `"PWNED_DIRTYCOW!"`。实测 `victim_mm` 所见的只读页内容被篡改（`"SAFE_RO_SECRET!" -> "PWNED_DIRTYCOW!"`）。
  2. **修复路径拦截（真实内核 `do_pgfault` + `copy_to_user`）**：恢复原内容后重演完全相同的“初次 COW 分裂 + 竞态窗口重映射回只读页”步骤，再调用真实内核实现。由于四层防御机制，写入被完全拦截，`victim_mm` 共享只读页 4096 字节全部完好。

### 7.3 本内核的四层解决方案

本实现通过以下四层机制从结构上根除该类映射竞态：
1. **显式软件位 `PTE_COW`**：绝不以“VMA 有 `VM_WRITE` 且 PTE 无 `PTE_W`”推断可写，必须同时满足 `VM_WRITE` 与 `PTE_COW` 才允许执行写时复制，阻止只读页被误升级。
2. **全程 `mm_lock` 串行保护**：`copy_mm`/`dup_mmap`、`do_pgfault` 与 `copy_to_user` 对同一 `mm_struct` 的页表检查、COW 分裂与写入均在 `lock_mm(mm)` 临界区内完成，消除无锁重试窗口。
3. **`copy_to_user` 两阶段校验与写入前二次 PTE 核验**：第一阶段在锁内完成所有跨页 COW 解除后，第二阶段在同一 `mm_lock` 下逐页重新执行 `get_pte(mm->pgdir, la, 0)`，再次核验 `(*ptep & (PTE_V | PTE_U | PTE_W)) == (PTE_V | PTE_U | PTE_W)` 且 `!(*ptep & PTE_COW)`，最后才向核验后的 `page2kva(pte2page(*ptep)) + off` 写入字节。
4. **严格拒绝异常状态**：对 `PTE_W` 与 `PTE_COW` 同时置位、无 `PTE_U`、未映射页及非 `CAUSE_STORE_PAGE_FAULT` 故障一律返回失败，绝不降级放宽检查重试。

### 7.4 防御性回归与对照复现测试结果

在 `lab5/tests/cow/test.c` 的 `[COW TEST 8]`、`[COW TEST 9]` 与 `[COW TEST 10]` 中完成了全面验证：

| 测试项 | 模拟场景 | 实测结果 |
| :--- | :--- | :--- |
| `COW TEST 10a`（缺陷复现） | COW 分裂后窗口内重映射回只读共享页，缺陷重试跳过 PTE 写复核 | **成功复现漏洞**：受害者只读页被篡改（`"SAFE_RO_SECRET!" -> "PWNED_DIRTYCOW!"`） |
| `COW TEST 10b`（修复拦截） | 与 10a 完全相同的分裂 + 竞态重映射后，调用真实 `do_pgfault` 与 `copy_to_user` | **成功拦截**：返回 `-E_INVAL` 与 `0`，受害者只读页 4096 字节完全保持 `"SAFE_RO_SECRET!"` |
| `COW TEST 8` Case A / B / C | 可写 VMA 下 PTE 降级为只读、映射被 `page_remove` 移除、非法叠加 `PTE_W\|PTE_COW` | 均被 `do_pgfault` 与 `copy_to_user` 拒绝，共享页内容字节级完好 |
| `COW TEST 8` Case D | 多轮 `fork` -> `copy_to_user` -> 只读页拒写 -> 回收压力循环 | 全部 VMA 始终满足 `!(PTE_W && PTE_COW)` 与私有可写页 `page_ref == 1` |
| `COW TEST 9` Stage 3 | 真实 U 态 `sw` 指令写入只读数据页 `0x00802000` | 触发硬件 `CAUSE_STORE_PAGE_FAULT`（`scause=15`）后以 `-E_KILLED` 终止，只读页原值 `0x33445566` 完好 |

---

## 8. 测试证据

### 8.1 改造前基线回归（提交 `aa6607b`）

| 测试项 | 执行命令 | 实测结果 |
| :--- | :--- | :--- |
| 第一用户进程测试 | `sh lab5/tests/userprocess/run.sh < /dev/null` | **PASS**（`M2 USER MODE PASS`） |
| 原始地址空间复制测试 | `sh lab5/tests/mmcopy/run.sh < /dev/null` | **PASS**（`M3 TEST PASS`） |
| 基线 Lab5 评分回归 | 临时副本 `-kernel bin/ucore.img` 运行 `tools/grade.sh` | **PASS**（13/13，Total Score: **130/130**） |

> 注：仓库中原有的两个用户态独立脚本 `lab5/tests/syscall/run.sh` 与 `lab5/tests/process-control/run.sh` 依赖 `riscv64-linux-gnu-gcc` 与 `qemu-riscv64`，当前宿主机未安装该用户态交叉工具链，故未运行该两项独立脚本（但已为 `tests/syscall/test.c` 与 `tests/process-control/timer.c` 补充 `do_pgfault` 桩函数以保持链接兼容，且 `make grade` 已在 QEMU 系统态中运行内置 `[Test Syscall] PASS` 与 `[Test Process Control] PASS`）。

### 8.2 COW 改造后自动化测试结果

1. **QEMU 裸机 + 硬件 U 态 COW 综合测试套件**（`sh lab5/tests/cow/run.sh`）：
   - `[COW TEST 1] pre-write share + parent-first write + child in-place restore: PASS`
   - `[COW TEST 2] child-first write + parent exclusive in-place restore: PASS`
   - `[COW TEST 3] repeated fork multi-generation sharing & recovery: PASS`
   - `[COW TEST 4] true RO, unmapped, guard page, and CLONE_VM semantics: PASS`
   - `[COW TEST 5] cross-page copy_to_user, partial-failure atomicity & do_wait COW stack: PASS`
   - `[COW TEST 6] OOM fault, zero-free in-place restore, and fork OOM rollback: PASS`
   - `[COW TEST 7] exit & exec reclamation (zero physical/PT page leaks): PASS`
   - `[COW TEST 8] Dirty COW defensive regression & mapping invariants: PASS`
   - `[COW TEST 9] real hardware U-mode store fault (split, in-place, RO kill): PASS`（其中 Stage 3 实测硬件陷入 `epc = 0x0080002c`, `tval = 0x00802000`, `cause = 0x0000000f`，进程以 `-E_KILLED` 退出且共享只读页保持 `0x33445566`）
   - `[COW TEST 10a] Dirty COW vulnerable path reproduced: victim RO page corrupted ("SAFE_RO_SECRET!" -> "PWNED_DIRTYCOW!")`
   - `[COW TEST 10b] Dirty COW fixed kernel blocked write: victim RO page intact ("SAFE_RO_SECRET!")`
   - `[COW TEST 10] Dirty COW vulnerable-vs-fixed comparative simulation: PASS`
   - 汇总输出：`ALL COW TESTS PASS`，且全部 10 项测试前后 `nr_free_pages()` 严格守恒（0 页泄漏）。

2. **既有单元测试回归**：
   - `sh lab5/tests/mmcopy/run.sh < /dev/null`：**PASS**（`M3 TEST PASS`，已更新验证 COW 初始共享、写缺页隔离、独占原地恢复与 `CLONE_VM`）。
   - `sh lab5/tests/userprocess/run.sh < /dev/null`：**PASS**（`M2 USER MODE PASS`）。

3. **完整内核用户态端到端测试 `user/cowtest.c`**（`make -C lab5 build-cowtest` + `qemu-system-riscv64`）：
   - `cowtest: parent-first write ok.`
   - `cowtest: child-first write ok.`
   - `cowtest: repeated fork ok.`
   - `cowtest: true readonly fault rejected ok.`（子进程写 `.rodata` 在 `epc = 0x00800a52, tval = 0x00802000, cause = 0x0000000f` 被内核终止，父进程 `.rodata` 保持完整）
   - `cowtest pass.` + `all user-mode processes have quit.` + `init check memory pass.`

4. **COW 改造后 `make -C lab5 grade` 逐项实测结果**：

| 序号 | 测试程序 | 用时 | check result | check output | 结果 |
| :---: | :--- | :---: | :---: | :---: | :---: |
| 1 | `badsegment` | 2.0s | OK | OK | PASS |
| 2 | `divzero` | 2.0s | OK | OK | PASS |
| 3 | `softint` | 2.0s | OK | OK | PASS |
| 4 | `faultread` | 2.0s | OK | OK | PASS |
| 5 | `faultreadkernel` | 2.0s | OK | OK | PASS |
| 6 | `hello` | 2.0s | OK | OK | PASS |
| 7 | `testbss` | 2.0s | OK | OK | PASS |
| 8 | `pgdir` | 2.0s | OK | OK | PASS |
| 9 | `yield` | 2.0s | OK | OK | PASS |
| 10 | `badarg` | 2.0s | OK | OK | PASS |
| 11 | `exit` | 2.0s | OK | OK | PASS |
| 12 | `spin` | 2.0s | OK | OK | PASS |
| 13 | `forktest` | 2.0s | OK | OK | PASS |
| **总分** | **Total Score** | — | — | — | **130/130** |
