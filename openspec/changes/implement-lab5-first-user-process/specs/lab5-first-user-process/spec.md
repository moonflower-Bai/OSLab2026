# Spec Delta

## Purpose

定义 Lab 5 从内核线程启动第一个用户程序的行为：进程创建、启动链、ELF 装载、地址空间替换、第一次返回用户态，以及父进程等待和回收用户进程。

## ADDED Requirements

### Requirement: 进程控制块可用于首次创建

`alloc_proc()` SHALL 返回一个未注册的进程控制块，其状态为 `PROC_UNINIT`，pid 为 `-1`，`mm` 和 `tf` 为空，进程树和等待字段为空，`pgdir` 指向内核页目录。

#### Scenario: 分配新的 PCB

- **WHEN** `alloc_proc()` 成功分配内存
- **THEN** 返回的 PCB 状态为 `PROC_UNINIT`，pid 为 `-1`，`mm == NULL`，`tf == NULL`，`wait_state == 0`，`exit_code == 0`，`cptr/yptr/optr == NULL`，`pgdir == boot_pgdir_pa`，链表项已初始化

#### Scenario: 内存不足

- **WHEN** PCB 内存分配失败
- **THEN** `alloc_proc()` 返回 `NULL`，不注册进程

### Requirement: 内核线程入口现场正确

`kernel_thread()` SHALL 把函数指针和参数放入新线程的 trapframe，并让新线程从内核线程入口经既有 trap 返回路径开始执行。

#### Scenario: 创建内核线程

- **WHEN** 调用 `kernel_thread(fn, arg, flags)`
- **THEN** 新 PCB 处于可运行状态，`tf->gpr.s0 == fn`，`tf->gpr.s1 == arg`，`tf->epc` 指向 `kernel_thread_entry`，`tf->status` 设置 `SSTATUS_SPP | SSTATUS_SPIE` 且清除 `SSTATUS_SIE`，返回新 pid

### Requirement: 启动链创建并等待用户进程

`init_main()` SHALL 创建 `user_main` 内核线程，并在其后的循环中等待所有子进程退出；所有用户进程退出后，initproc 不应再有子进程，进程表只保留 idleproc 和 initproc。

#### Scenario: 用户进程全部退出

- **WHEN** `init_main()` 创建的 `user_main` 及其派生用户进程全部退出并被回收
- **THEN** `do_wait(0, NULL)` 返回 `-E_BAD_PROC`，`initproc` 的 `cptr/yptr/optr` 均为空，`nr_process == 2`，`proc_list` 中只剩 initproc，启动链打印收尾信息并返回 0

#### Scenario: 创建 user_main 失败

- **WHEN** `kernel_thread(user_main, ...)` 返回非正 pid
- **THEN** `init_main()` 以 panic 终止，不继续进入等待循环

### Requirement: 选择第一个用户程序

`user_main()` SHALL 在定义 `TEST` 时执行镜像中对应的测试程序，否则执行 `exit` 程序；`kernel_execve()` 成功时不返回，失败时 `user_main()` 以 panic 终止。

#### Scenario: 默认启动

- **WHEN** 构建未定义 `TEST`
- **THEN** `user_main()` 通过 `KERNEL_EXECVE(exit)` 调用 `kernel_execve()`

#### Scenario: 评分或指定程序

- **WHEN** 构建定义 `TEST`、`TESTSTART` 和 `TESTSIZE`
- **THEN** `user_main()` 通过 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)` 调用 `kernel_execve()`

### Requirement: 地址空间替换先回收旧映像

`do_execve()` SHALL 校验并复制程序名，在装载新程序前切回内核页表并按引用计数回收旧 mm，然后调用 `load_icode()` 建立新映像，成功后更新进程名。

#### Scenario: 从内核线程首次 exec

- **WHEN** 当前进程 `mm == NULL`，程序名指针合法
- **THEN** `do_execve()` 不回收 mm，直接调用 `load_icode()`，成功后 `current->mm` 指向新 mm，进程名更新为程序名

#### Scenario: 从已有用户映像 exec

- **WHEN** 当前进程已有 mm 且程序名通过用户内存检查
- **THEN** 先切回内核页表，递减旧 mm 引用计数，计数归零时回收页映射、页目录和 mm，再装载新程序

#### Scenario: 程序名非法

- **WHEN** 程序名指针为空、长度为零或未通过 `user_mem_check()` 的读检查
- **THEN** `do_execve()` 返回 `-E_INVAL`，不改变当前地址空间

#### Scenario: 新程序装载失败

- **WHEN** 旧 mm 已回收而 `load_icode()` 返回错误
- **THEN** `do_execve()` 按既有语义调用 `do_exit()`，不把错误返回给已经失去旧地址空间的进程

### Requirement: ELF 映像装载

`load_icode()` SHALL 为当前进程建立新的 mm 和页目录，校验 ELF 结构，按 PT_LOAD 段建立 VMA 和用户页映射，清零 BSS，建立用户栈，并设置可从用户入口开始执行的 trapframe。

#### Scenario: 合法 ELF

- **WHEN** 二进制具有合法 ELF 头、程序头表和 PT_LOAD 段
- **THEN** 每个 PT_LOAD 段的文件内容进入对应虚拟地址，BSS 部分为零；代码段按 `p_flags` 获得可读/可写/可执行权限；mm 引用计数为 1，`current->mm` 指向新 mm，`current->pgdir` 为 `PADDR(mm->pgdir)`，Sv39 `satp` 指向新页目录

#### Scenario: 用户栈

- **WHEN** ELF 装载成功
- **THEN** `[USTACKTOP - USTACKSIZE, USTACKTOP)` 具有带 `VM_STACK` 的 VMA，栈顶至少 4 个页以 `PTE_USER` 映射，trapframe 的 `gpr.sp` 为 `USTACKTOP`

#### Scenario: 用户 trapframe

- **WHEN** ELF 装载成功
- **THEN** trapframe 的 `epc` 为 ELF 入口，`status` 清除 `SSTATUS_SPP`、`SSTATUS_SIE` 并设置 `SSTATUS_SPIE`，保留 SUM 等其他状态位

#### Scenario: 非法 ELF

- **WHEN** 二进制为空、ELF magic 错误、程序头表或段范围越界、`p_filesz > p_memsz` 或虚拟地址不在用户范围
- **THEN** `load_icode()` 返回 `-E_INVAL_ELF` 或 `-E_INVAL`，不把半成品 mm 留给当前进程，并按逆序释放已建立的页目录和 mm

#### Scenario: 内存不足

- **WHEN** 创建 mm、页目录、页表或用户页失败
- **THEN** `load_icode()` 返回 `-E_NO_MEM`，回收已经建立的映射、页目录和 mm

### Requirement: 第一次返回用户态

`kernel_execve()` SHALL 在 `do_execve()` 成功后使用当前 trapframe 进入 `__trapret`，由 `RESTORE_ALL` 和 `sret` 返回 U 态。

#### Scenario: 进入第一个用户程序

- **WHEN** `do_execve()` 成功且当前 trapframe 已由 `load_icode()` 设置
- **THEN** 执行流通过 `__trapret` 恢复用户寄存器并在 U 态从 `epc` 开始执行，用户栈指针为 `USTACKTOP`

#### Scenario: exec 失败

- **WHEN** `do_execve()` 返回错误
- **THEN** `kernel_execve()` 返回该错误，不跳转 `__trapret`

### Requirement: 等待和回收子进程

`do_wait()` SHALL 按 pid 或任意子进程等待僵尸态子进程；匹配的子进程尚未退出时睡眠并让出 CPU，找到僵尸后完成进程树移除和资源回收。

#### Scenario: 回收指定僵尸子进程

- **WHEN** pid 对应的子进程属于当前进程且状态为 `PROC_ZOMBIE`
- **THEN** `do_wait()` 把退出码写入 `code_store`（若非空），从哈希表和进程树移除该子进程，释放其内核栈和 PCB，返回 `0`

#### Scenario: 回收任意僵尸子进程

- **WHEN** pid 为 0 且当前进程至少有一个僵尸子进程
- **THEN** `do_wait()` 回收其中一个并返回 `0`

#### Scenario: 子进程尚未退出

- **WHEN** 存在匹配的子进程但都不是僵尸
- **THEN** 当前进程进入 `PROC_SLEEPING`、`wait_state` 为 `WT_CHILD` 并调用 `schedule()`；被唤醒后重新检查，若当前进程带 `PF_EXITING` 则退出

#### Scenario: 没有匹配的子进程

- **WHEN** pid 不为 0 且不存在该 pid 的子进程，或 pid 为 0 且当前进程没有子进程
- **THEN** `do_wait()` 返回 `-E_BAD_PROC`

#### Scenario: 退出码指针非法

- **WHEN** `code_store` 非空且未通过 `user_mem_check()` 的写检查
- **THEN** `do_wait()` 返回 `-E_INVAL`，不进入等待

#### Scenario: 禁止回收启动进程

- **WHEN** 匹配到的进程是 idleproc 或 initproc
- **THEN** `do_wait()` 以 panic 终止，不释放该进程
