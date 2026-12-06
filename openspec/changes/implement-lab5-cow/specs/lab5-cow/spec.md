# lab5-cow Specification

## Purpose

定义 uCore Lab5 在 RISC-V Sv39 架构上普通用户进程 `fork()` 的写时复制（Copy-On-Write, COW）行为契约，包括地址空间只读共享、写缺页按需分裂与独占原地恢复、`copy_to_user()` 内核隔离回写、失败清理与进程回收，以及针对映射竞态的防御性不变量。

## ADDED Requirements

### Requirement: Fork Copy-On-Write Mapping
当普通用户进程调用不带 `CLONE_VM` 的 `fork()` 且调用成功时，系统 SHALL 为子进程建立独立的地址空间与页表，并将父进程原有的私有可写用户页在父子双方页表中映射为指向同一物理页的只读 COW 页；普通只读页、未映射页和 `CLONE_VM` 的原有语义 MUST 保持不变。

#### Scenario: Private writable page shared read-only after fork
- **WHEN** 用户进程拥有一个私有可写用户页并执行不带 `CLONE_VM` 的 `fork()`
- **THEN** 父进程和子进程拥有不同的 `mm_struct` 与根页表，且该虚拟地址在双方页表中指向同一物理页号
- **AND** 双方页表项均清除可写位、设置 COW 标记，物理页引用计数增加 1，且当前活跃地址空间的 TLB 项失效

#### Scenario: Repeated fork preserves COW sharing
- **WHEN** 父进程或子进程对已处于 COW 状态的页再次执行 `fork()`
- **THEN** 新子进程继续共享同一物理页并保留只读与 COW 标记，物理页引用计数相应递增

#### Scenario: True read-only and unmapped pages keep original semantics
- **WHEN** 用户进程地址空间包含普通只读页（如代码段或只读数据页）或 VMA 内未映射空洞并执行 `fork()`
- **THEN** 普通只读页保持不可写且不设置 COW 标记，未映射空洞在子进程中仍保持未映射

#### Scenario: CLONE_VM thread creation bypasses COW duplication
- **WHEN** 进程携带 `CLONE_VM` 创建共享地址空间的子线程
- **THEN** 父子共享同一 `mm_struct` 与根页表，既不降级页表写权限，也不增加用户物理页引用计数

### Requirement: Store Page Fault COW Resolution
当用户态写入触发 RISC-V store page fault（`CAUSE_STORE_PAGE_FAULT`）时，内核 SHALL 检查目标地址的 VMA 写权限与当前 PTE 的用户及 COW 权限：对共享 COW 页分配并复制新的私有可写页，对仅剩当前映射持有的 COW 页原地恢复写权限；对非法写入 MUST 拒绝并终止故障用户进程。

#### Scenario: Shared COW page splits on first write
- **WHEN** 父进程或子进程首次向引用计数大于 1 的 COW 页写入（无论父先写还是子先写）
- **THEN** 内核分配一个新的物理页并复制原页全部内容，将写入方页表项切换至新物理页并恢复写权限、清除 COW 标记，刷新对应地址的 TLB
- **AND** 原物理页引用计数减 1，未写入方保持原有物理页映射与原始内容不受影响，写入指令在 `sret` 后成功重新执行

#### Scenario: Exclusive COW page recovers write permission in place
- **WHEN** 某进程向仅剩当前映射持有（引用计数等于 1）的 COW 页写入
- **THEN** 内核不分配新物理页，保持物理页号不变，原地恢复该页表项的写权限并清除 COW 标记，同时刷新对应地址的 TLB

#### Scenario: Write to true read-only or unmapped page is rejected
- **WHEN** 用户进程尝试写入真正只读页（无 `VM_WRITE` 或 PTE 无写权限且无 COW 标记）、未映射页、栈保护页或内核地址
- **THEN** 内核拒绝该缺页，不修改任何只读共享页内容，并终止该故障用户进程

### Requirement: Kernel Write-Back Isolation via copy_to_user
当内核通过 `copy_to_user()`（包括 `do_wait()` 写回退出码等路径）向用户缓冲区写入数据时，系统 SHALL 在写入前确保目标范围内每一页均为合法映射且处于写入方私有可写状态，保证跨页写入隔离，并在任一页校验或 COW 处理失败时保持写入完整性。

#### Scenario: Cross-page copy_to_user isolates COW pages
- **WHEN** 内核通过 `copy_to_user()` 向跨越多个 COW 共享页的用户缓冲区写入数据
- **THEN** 所有涉及的 COW 页在写入前均完成私有化或独占恢复，新数据仅对目标进程可见，共享原物理页的其他进程内容保持不变

#### Scenario: Kernel write-back rejects read-only, unmapped, or revoked mappings without partial corruption
- **WHEN** `copy_to_user()` 的目标区间包含真正只读页、未映射页、超界地址或已撤销写权限的映射，或在 COW 分配阶段内存耗尽
- **THEN** `copy_to_user()` 返回失败（`0`），目标缓冲区未被部分篡改，且所有共享只读页内容保持完整

### Requirement: Failure Cleanup and Process Reclamation
当 `fork()`、`do_pgfault()` 或 `copy_to_user()` 遇到物理内存分配失败、进程数上限，或进程执行 `exit`／`exec` 释放地址空间时，内核 SHALL 正确回滚或释放所有已分配的页表页、结构与物理页引用，不产生内存泄漏或悬空引用。

#### Scenario: Allocation failure during COW fault preserves shared state
- **WHEN** 共享 COW 页（引用计数大于 1）在写缺页或 `copy_to_user()` 期间物理页分配失败
- **THEN** 原映射保持只读 COW 状态，原物理页引用计数与内容均不变；仅剩独占映射（引用计数等于 1）的 COW 页原地恢复在零空闲页条件下仍可成功

#### Scenario: Failed fork cleans up partial mappings and restores reference counts
- **WHEN** `fork()` 在复制地址空间或检查进程数上限阶段失败
- **THEN** 部分建立的子进程地址空间、页表与页目录全部释放，父进程共享物理页的引用计数恢复原值且后续读写正常

#### Scenario: Exit and exec reclaim COW references and page tables
- **WHEN** 共享 COW 页的子进程或父进程调用 `exit()` 或 `do_execve()`
- **THEN** 退出或被替换的地址空间解除映射并递减物理页引用计数，仅当引用计数归零时释放物理页，同时完整回收空的各级页表页

### Requirement: Dirty COW Race Defense and Invariants
内核在权限判定与实际写入之间 MUST 以地址空间锁保护的当前 PTE 权限为准，绝不依据陈旧检查结果向只读或共享页直接写入，并始终维持 PTE 权限与引用计数不变量。

#### Scenario: Stale permission check cannot overwrite read-only shared page
- **WHEN** 某映射在 VMA 允许写但当前 PTE 为只读且无 COW 标记，或映射权限被降级/撤销后触发内核代写或写缺页
- **THEN** 内核按锁内最新 PTE 状态拒绝写入，原共享只读页内容字节级完整，且不变量“可写位与 COW 位互斥”始终成立
