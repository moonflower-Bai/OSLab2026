# 验证结果

## 本机环境

- 分支：`Dev/Lab6/main`（保持当前分支，未创建分支、未提交、未推送、未归档）
- 工具链：
  - `riscv64-unknown-elf-gcc` 16.2.0
  - `riscv64-unknown-elf-ld` (GNU Binutils) 2.47.20260726
  - `riscv64-unknown-elf-gdb` 18.1
  - `qemu-system-riscv64` 11.1.2
  - `make` (GNU Make) 3.81
  - `python3` 3.9.6
  - `openspec` 1.13.1

## 编译与入口检查

1. `make -C lab6 clean && make -C lab6 -j2`：
   - 全部已回填的内核、库与用户态目标文件（含 `entry.S`、`init.c`、`default_pmm.c`、`kmalloc.c`、`pmm.c`、`vmm.c`、`trapentry.S`、`trap.c`、`syscall.c`、`switch.S`、`proc.c`、`sched.c` 与全部 `user/*.c`）均零编译错误通过（仅 `user/testbss.c` 保留原始故意越界测试触发的 `-Warray-bounds` 告警）。
   - 链接 `bin/kernel` 阶段在 `sched_init` 处预期中止：`undefined reference to 'default_sched_class'`，对应保留待实现的 Lab6 Exercise 2（`lab6/kern/schedule/default_sched.c`）。
2. `sh -n lab6/tools/grade.sh && make -C lab6 -n qemu debug`：
   - 语法与展开检查通过；`qemu`、`debug` 与 `grade.sh` 均已统一使用 `-kernel` 加载 `bin/ucore.img`，评分断言、测试用例与分值未改动。
3. 验证完成后已执行 `make -C lab6 clean`，工作区未遗留 `lab6/obj` 或 `lab6/bin` 编译产物。

## 隔离 QEMU 基线验证

- 执行 `sh openspec/changes/initialize-lab6-development/verify-baseline.sh`：
  - 在 `/tmp` 隔离副本中临时注入最小 FIFO 桩调度器（不改动工作区 `lab6/` 的练习空缺），分别构建并运行默认用户程序 `exit` 与 `build-forktest`：
  - `[PASS] exit`：完整通过 `default_pmm_manager`、`check_alloc_page()`、`check_pgdir()`、`check_boot_pgdir()`、`kmalloc_init()`、`check_vma_struct()`、`check_vmm()`、`++ setup timer interrupts`，启动用户程序 `exit` 完成 `fork`/`waitpid`/`exit`，输出 `all user-mode processes have quit.` 与 `init check memory pass.`，并通过 SBI 正常关机。
  - `[PASS] forktest`：完成 32 层子进程创建与 COW 写时复制、回收及内存检查，输出 `forktest pass.`、`all user-mode processes have quit.` 与 `init check memory pass.`，无 `user panic`。

## OpenSpec 与治理校验

- `openspec validate initialize-lab6-development --strict`：通过（`Change 'initialize-lab6-development' is valid`）。
- `python3 -B scripts/sync_ai_workflows.py --check`：通过（`AI 提示词检查通过：24 份。`）。
- `git diff --check`：通过（无空白/行尾问题）。
- `python3 -B scripts/check_governance.py --target Lab6`：
  - 本次变更的章节状态、范围限制、`Dev/Lab6/main -> Lab6` 分支规则、LF 行尾、OpenSpec 全量严格校验及本 change 的 `prompt.md` 均通过。
  - 仓库既有两项历史遗留失败（不在本次修改范围内，保持未改动）：
    - `openspec/changes/add-lab4-vmem-tests/prompt.md: 缺少带时区的 Prompt 时间`
    - `report/prompt.md: Prompt 证据路径不被允许`
