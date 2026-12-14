# Lab6：进程调度

当前章节由根目录 `lab-status.json` 指定为 `lab6`。源码和 Makefile 位于 `lab6/`；以下命令从仓库根目录或 `lab6/` 目录执行。

## 本机环境

初始化时已确认以下工具可执行，无需重新安装：

| 工具 | 本机版本 |
| --- | --- |
| RISC-V GCC | 16.2.0 |
| RISC-V binutils | 2.47.20260726 |
| RISC-V GDB | 18.1 |
| QEMU | 11.1.2 |
| GNU Make | 3.81 |
| Python | 3.9.6 |

默认交叉编译前缀为 `riscv64-unknown-elf-`，需要对应的 `gcc`、`ld`、`objcopy`、`objdump`；调试和现有评分脚本还使用对应的 `gdb`。工具链前缀不同时，可通过 `make GCCPREFIX=riscv64-elf-` 覆盖。`CMakeLists.txt` 仅用于编辑器索引，不是实际构建入口，请使用 `Makefile`。

## 构建和运行

```sh
cd lab6
make -j2
make qemu
```

输出文件为 `bin/kernel` 和 `bin/ucore.img`。QEMU 使用 `virt` 机器、默认 OpenSBI 固件和 `-kernel bin/ucore.img` 加载二进制（本机 QEMU 11.1.2 下原有 `-device loader` 无法使 OpenSBI 获得有效入口，已统一为 `-kernel`）。退出 QEMU 时先按 `Ctrl+a`，松开后再按 `x`。

## 调试和评分

在 `lab6/` 目录中运行：

```sh
make debug
```

在另一个终端进入 `lab6/` 后运行 `make gdb`，连接本机 1234 端口调试 `bin/kernel`。

评分目标会先清理产物、复制源码到临时目录并执行 `tools/inject.py` 注入调度器测试，再运行 `tools/grade.sh`。推荐使用独立临时目录覆盖 `GRADE_TMP`：

```sh
grade_dir=$(mktemp -d "${TMPDIR:-/tmp}/lab6-grade.XXXXXX")
make grade GRADE_TMP="$grade_dir"
```

## 当前初始化基线状态

- **已回填的前置能力（Lab2–Lab5）**：
  - 启动期 Sv39 恒等映射与高地址切换（`kern/init/entry.S`）
  - Best-Fit 物理页分配器与 Sv39 页表操作、写时复制（`kern/mm/default_pmm.c`、`kern/mm/pmm.c`、`kern/mm/vmm.c`）
  - 异常/中断入口与返回路径（`kern/trap/trapentry.S`、`kern/trap/trap.c`）
  - 系统调用分发（`kern/syscall/syscall.c` 与 `user/libs/syscall.c`，保留 `SYS_gettime` 与 `SYS_lab6_set_priority`）
  - 进程创建、装载、复制、等待、退出与回收（`kern/process/switch.S`、`kern/process/proc.c`）
  - 基于 `sched_class` 的 `schedule()` 调度主入口（`kern/schedule/sched.c`）
- **保留待实现的 Lab6 练习**：
  - `kern/process/proc.c`：`//lab6 function1-1 YOUR CODE update alloc_proc`（初始化 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`）
  - `kern/trap/trap.c`：`//lab6 function1-2 YOUR CODE update interrupt_handler`（时钟中断调用 `sched_class_proc_tick(current)`）
  - `kern/schedule/default_sched.c`：`//lab6 function2 YOUR CODE`（RR 调度器 `default_sched_class`）
  - `kern/schedule/default_sched_stride.c`：`//lab6 function3 YOUR CODE`（Stride 调度器 `stride_sched_class`）
- **说明**：
  - 由于 `default_sched_class` 属于待实现的 Lab6 Exercise 2，当前直接在 `lab6/` 执行 `make` 会在编译完所有目标文件后于链接阶段预期报错 `undefined reference to default_sched_class`。
  - 课程原始骨架中自带的 `kern/debug/Makefile` 与 `kern/process/tools/` 未被根 `Makefile` 和 `tools/inject.py` 使用，初始化阶段保持原样。
  - 详细基线验证与隔离 QEMU 运行记录见 [初始化验证记录](../openspec/changes/initialize-lab6-development/verification.md)。
