# Proposal

## Why

Lab 5 基线已经具备内核线程创建、调度和用户系统调用分发，但 `init_main` 仍然只打印信息后返回，`user_main`、`kernel_execve`、`do_execve`、`load_icode` 和 `do_wait` 尚未实现。系统因此只能停留在内核线程阶段，无法装入并启动第一个用户程序，也无法在用户进程退出后由父进程完成等待和回收。

## What Changes

- 完善 `alloc_proc()` 的 Lab 5 字段初始化，使 PCB 在注册前就具备可检查的 mm、trapframe、等待状态和进程树字段。
- 实现 `init_main()`：创建 `user_main` 内核线程，循环等待并回收用户进程，最后确认启动阶段收尾。
- 实现 `user_main()`：按 `TEST` 宏选择镜像内的用户程序，缺省执行 `exit`。
- 实现 `kernel_execve()`：先调用 `do_execve()` 准备新映像，再把执行流送入 `__trapret`，第一次从 S 态返回 U 态。
- 实现 `do_execve()`：校验并复制程序名，切换到内核页表后回收旧 mm，调用 `load_icode()` 装载新程序并更新进程名。
- 实现 `load_icode()`：解析 ELF、建立新 mm 和页目录、按 PT_LOAD 建立 VMA 与页映射、清零 BSS、建立用户栈，最后设置入口地址、用户栈指针和 `sstatus`。
- 实现 `do_wait()`：按 pid 或任意子进程等待，处理睡眠、唤醒、僵尸态回收和错误返回。
- 新增 `lab5/tests/userprocess/` 独立测试，覆盖进程创建、ELF 装载、地址空间替换、`do_wait()` 回收，以及 `kernel_execve()` 经 `__trapret` 第一次进入用户态并触发用户 ecall 的完整路径。

## Capabilities

### New Capabilities

- `lab5-first-user-process`: 第一个用户进程的创建、ELF 装载、用户态切换、等待与回收。

### Modified Capabilities

无。

## Impact

- 修改 `lab5/kern/process/proc.c`。
- 新增 `lab5/tests/userprocess/` 测试文件。
- 依赖 Lab 2 的物理内存管理、Lab 4 的虚拟内存与内核线程框架、Lab 5 功能模块一的系统调用入口以及作业提供的 RISC-V 工具链和 QEMU。
- 不实现 Lab 5 功能模块三的 `copy_mm()`、`dup_mmap()`、`copy_range()` 和用户 fork 地址空间复制。
- 不实现 Lab 5 功能模块四的 `do_exit()`、`do_yield()`、`do_kill()`。
- 不实现 COW 扩展，不修改系统调用 ABI、trap 入口或 pmm/vmm 实现。
