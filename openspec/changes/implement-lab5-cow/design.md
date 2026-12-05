# Design

## Context

uCore Lab5 运行在 64 位 RISC-V Sv39（QEMU `virt` 单核）环境下，基线提交 `aa6607b` 已完成第一用户进程启动、立即拷贝式 `copy_range`/`dup_mmap`/`copy_mm`、系统调用分发与 `do_exit`/`do_wait`/`do_kill`/`do_yield` 进程控制。当前存在以下结构现状：
- `mmu.h` 中 Sv39 PTE 保留软件位 `PTE_SOFT = 0x300`（bit 8~9）尚未分配，且 `PTE_ADDR(pte)` 已通过 `~0x3FF` 屏蔽低 10 位。
- `dup_mmap()` 调用 `copy_range(..., 0)`，对所有有效用户页直接分配新页并 `memcpy`。
- `trap.c` 的 `exception_handler()` 对所有非 `CAUSE_USER_ECALL` 的用户态异常均直接调用 `do_exit(-E_KILLED)`，尚未调用 `do_pgfault()`。
- `copy_to_user()` 仅调用 `user_mem_check()` 检查 VMA 后就直接 `memcpy()`；`do_wait()` 直接 `*code_store = proc->exit_code;`。在引入 COW 后，若目标页处于只读 COW 状态，S 态直接解引用会触发内核态 store page fault 导致 panic。
- `do_fork()` 在 `nr_process >= MAX_PROCESS` 分支直接跳转到 `bad_kstack`，遗漏了对 `proc->mm` 的回收；`exit_range()` 仅在局部循环中设置 `free_pd0`，在多个 VMA 共享同一级联页目录时可能提前释放或泄漏页表页。

## Goals / Non-Goals

**Goals:**
- 利用 Sv39 软件保留位 `PTE_COW` 明确区分“可触发 COW 的只读共享页”与“真正只读页”，避免仅靠 VMA `VM_WRITE` 误把只读映射当成 COW 页。
- 实现 `copy_range(..., share=1)` 的只读共享映射、`do_pgfault()` 的共享分裂与独占原地恢复，以及精确的 `sfence.vma` TLB 同步。
- 实现具备跨页原子性准备、二次 PTE 校验与 `mm_lock` 串行保护的 `copy_to_user()`，并使 `do_wait()` 通过 `copy_to_user()` 安全写回退出码。
- 修复 `do_fork()` 超限清理与 `exit_range()` 页表回收，确保 OOM、`exit` 与 `exec` 下零物理页与页表页泄漏。
- 构建覆盖所有状态转换、失败路径与 Dirty COW 防御性场景的 QEMU 自动化测试，并产出中文设计报告 `lab5/cow-design-report.md`。

**Non-Goals:**
- 不实现按需分页、写时分配零页、文件映射或页面置换（swap）。
- 不改造为多核 SMP（但仍保持锁边界清晰以便分析与防御竞态）。
- 不更改 `CLONE_VM` 共享 `mm_struct` 语义，不修改 `make grade` 既有评测框架。

## Decisions

### 1. 使用 Sv39 软件位 `PTE_COW = 0x100` 标识 COW 页
- **决策**：在 `lab5/kern/mm/mmu.h` 中定义 `#define PTE_COW 0x100`（位于 `PTE_SOFT` bit 8），不将其纳入 `PTE_USER`。
- **理由**：硬件 MMU 忽略软件位且 `PTE_ADDR` 已屏蔽 bit 0~9。使用独立 `PTE_COW` 位后，即使 VMA 带 `VM_WRITE` 但单个 PTE 被显式映射为只读（例如 `tests/mmcopy/test.c` 的只读页或撤销写权限后的页），内核也能严格区分“COW 页”与“真正只读页”。
- **备选方案**：仅靠 `vma->vm_flags & VM_WRITE` 且 `!(pte & PTE_W)` 推断 COW。被否决，因为无法区分“带可写 VMA 内的显式只读页”与“COW 页”，且在权限撤销场景下更易引入越权写风险。

### 2. 页表权限与物理页引用计数不变量
- **决策**：维护以下三条不变量：
  1. **互斥不变量**：任意有效用户叶 PTE 绝不同时置位 `PTE_W` 与 `PTE_COW`（`!((pte & PTE_W) && (pte & PTE_COW))`）。
  2. **独占可写不变量**：对普通私有进程（非同一 `mm_struct` 内的 `CLONE_VM` 线程），只要某物理页在某页表中带有 `PTE_W`，其引用计数 `page_ref(page) == 1`。
  3. **TLB 同步顺序**：每次收紧权限（清除 `PTE_W`）或替换物理页（`page_insert`）后，必须在恢复用户态或递减旧页引用计数释放物理页之前执行 `tlb_invalidate(pgdir, la)`（`sfence.vma la`）。

### 3. `copy_range(..., share=1)` 的顺序与回滚策略
- **决策**：在 `dup_mmap()` 中调用 `copy_range(to->pgdir, from->pgdir, vma->vm_start, vma->vm_end, 1)`。对每个有效源页：
  - 若 `perm & PTE_W`：先将源页表项降级为 `(perm & ~PTE_W) | PTE_COW` 并调用 `tlb_invalidate(from, start)`，再调用 `page_insert(to, page, start, perm)`。若 `page_insert` 返回 `-E_NO_MEM`，则立即恢复源页表项并再次刷新 TLB 后返回错误。
  - 若已有 `PTE_COW`（重复 `fork`）：保持源 PTE 不变，直接 `page_insert(to, page, start, perm)` 递增 `page_ref`。
  - 若既无 `PTE_W` 又无 `PTE_COW`（真正只读页）：保持原只读权限共享映射并递增 `page_ref`，不置 `PTE_COW`。
  - 当 `dup_mmap` 中途失败时，`copy_mm` 调用 `exit_mmap(mm)` 释放子进程已映射页（将父进程前期降级页的 `page_ref` 降回 1）；父进程已降级页保持合法 `PTE_COW` 状态，后续写入时自动触发独占原地恢复，不产生额外分配或泄漏。
  - 当 `share == 0` 时保留深拷贝语义（若源页带 `PTE_COW`，新拷贝恢复 `PTE_W` 并清除 `PTE_COW`）。

### 4. `do_pgfault` 与 `copy_to_user` 共用锁内单页可写保障逻辑
- **决策**：在 `lab5/kern/mm/vmm.c` 中抽出 `ensure_user_page_writable_locked(struct mm_struct *mm, uintptr_t addr)`：
  - 校验地址属于 `[USERBASE, USERTOP)`、命中 VMA、VMA 带 `VM_WRITE`、非 `VM_STACK` 保护页。
  - 以 `create = 0` 查询 PTE，要求 `ptep != NULL && (*ptep & PTE_V) && (*ptep & PTE_U)`；未映射页直接返回 `-E_INVAL`。
  - 若已有 `PTE_W` 且无 `PTE_COW`：刷新该页 TLB 后返回 `0`。
  - 若无 `PTE_W` 且无 `PTE_COW`：返回 `-E_INVAL`（拒绝真正只读页）。
  - 若带 `PTE_COW`：
    - 在关中断保护下判断 `page_ref(page) == 1`：若为 1，直接原地写回 `(perm | PTE_W | PTE_R) & ~PTE_COW` 并 `tlb_invalidate(mm->pgdir, la)`，不分配任何页。
    - 否则分配 `npage = alloc_page()`（失败则返回 `-E_NO_MEM`，保持原映射和引用计数完整），`memcpy` 拷贝整页，再调用 `page_insert(mm->pgdir, npage, la, new_perm)` 完成切换、TLB 失效与旧页引用递减。
- **`copy_to_user` 两阶段写回**：
  - 全程持有 `lock_mm(mm)`：第一阶段校验地址溢出、`user_mem_check(..., 1)` 并对 `[ROUNDDOWN(start, PGSIZE), end)` 内每一页执行 `ensure_user_page_writable_locked`；若任一页失败（未映射、只读或 OOM），立即解锁返回 `0`，不修改任何用户字节。
  - 第二阶段仍在同一 `mm_lock` 内逐页重查当前 PTE，二次验证 `(PTE_V | PTE_U | PTE_W)` 且 `!PTE_COW`，再通过内核直接映射 `page2kva(pte2page(*ptep)) + off` 拷贝字节。
  - 这样既支持 `mm != current->mm` 场景，又消除了权限检查与物理页写入之间的 TOCTOU 窗口。
- **`do_wait` 集成**：将 `do_wait()` 中 `*code_store = proc->exit_code` 替换为 `copy_to_user(current->mm, code_store, &(proc->exit_code), sizeof(int))`，避免父进程在栈页处于 COW 状态时于 S 态发生缺页崩溃。

### 5. 安全与隐私权衡（Dirty COW 与 Prompt 证据）
- **Dirty COW 映射竞态防护与对照模拟**：经典 Dirty COW（CVE-2016-5195）源于“检查/尝试 COW 失败后重试并跳过写检查，在竞争窗口内被并发 `madvise(MADV_DONTNEED)` 丢弃私有页，导致最终把写操作落到只读共享页缓存”。鉴于 uCore Lab5 缺少文件页缓存、`madvise` 与多核 SMP，在测试套 `lab5/tests/cow/test.c` 中通过可重复的 TOCTOU 模型对照模拟“缺陷写回路径（模拟检查与写入窗口内映射被降级/替换后跳过 PTE 权限复核，实际篡改共享只读页）”与“修复后路径（`mm_lock` 串行化 + `PTE_COW` 显式区分 + 写入前二次核验当前 PTE）”，形成完整的漏洞复现与方案验证闭环。
- **用户 Prompt 隐私权衡**：当前任务输入包含与个人姓名拼音一致的分支标识，依据 `prompts/README.md` 与 `AGENTS.md` 的人工敏感性审阅要求，不在 `prompt.md` 中保存原文或脱敏副本，而使用标准的 `omitted: sensitive-input` 省略记录。

### 6. 顺带修复基线中的两个资源清理边界缺陷及 QEMU 10 启动兼容
- `do_fork()` 在 `nr_process >= MAX_PROCESS` 时增加 `bad_mm` 清理标签，递减 `mm_count` 并在归零时释放 `exit_mmap`/`put_pgdir`/`mm_destroy`，防止 COW 引用泄漏。
- `exit_range()` 在释放完区间内的空叶页表后，扫描 `pd0[0..NPDEENTRY-1]` 全部表项确认全空后再释放 `pd0` 并清空 `pgdir[PDX1]`，防止多 VMA 共享同一 `pd0` 时发生误释放或叶页表泄漏。
- `lab5/Makefile` 与 `lab5/tools/grade.sh` 对齐 `lab4`，将 `-device loader,file=...,addr=0x80200000` 改为 `-kernel ...`，解决 QEMU 10.2.2 + OpenSBI v1.7 下 `Domain0 Next Address` 为 `0x0` 导致无法进入内核的问题。

## Risks / Trade-offs

- **[既有 `tests/mmcopy/test.c` 断言立即拷贝 `spage != tpage`]** → 同步更新 `tests/mmcopy/test.c` 为验证 COW 初始共享、写缺页分离与 `CLONE_VM` 语义，并新增独立的 `lab5/tests/cow/` 完整回归套件。
- **[独立主机/用户态测试 `tests/syscall/test.c` 与 `tests/process-control/timer.c` 链接 `trap.c` 但不链接 `vmm.c`]** → 在这两个测试文件中补充 `do_pgfault` 桩函数，保持测试可独立编译链接（同时如实说明本机未安装 `riscv64-linux-gnu-gcc` 与 `qemu-riscv64` 时的验证边界）。
- **[S 态单核下 `copy_to_user` 经 `page2kva` 写入用户页]** → 虽然通过内核直接映射写入物理 DRAM，用户态页表项在第一阶段已更新并执行 `sfence.vma`，后续用户态读取可立即看到新写入数据；但在 `copy_to_user` 失败时仍需注意部分页已触发 COW 分裂是良性状态（不泄露、不破坏隔离、不篡改字节）。
