# 验证记录

## 环境与基线

- 分支：`Dev/Lab5/hews/first-user-process`
- 基线：`origin/Dev/Lab5/main` = `d58fb6d65f1ec93fd34daeb103e62af854c73c3c`
- RISC-V 编译器：`riscv64-amd-linux-gcc` 13.4.0（工作区没有默认的 `riscv64-unknown-elf-*`；测试脚本通过 `RISCV_CC` 等变量使用该编译器，并为内核启动代码补 `-fno-pie -fno-pic`，避免 Linux 交叉编译器默认 PIE 生成 GOT 依赖）
- QEMU：11.1.91（`qemu-system-riscv64`）
- OpenSpec CLI：本机 PATH 无 `openspec`；使用 Node 的 `npx @fission-ai/openspec@1.13.1` 完成校验

## 独立 Module 2 测试

`lab5/tests/userprocess/` 以自定义 `kern_init` 链接实际 `pmm.c`、`vmm.c`、`proc.c`、调度器、trap 入口和内核库，在 QEMU virt 的 S 态运行。测试直接包含 `proc.c`，以检查 `alloc_proc()`、`load_icode()`、`setup_pgdir()` 和 `put_pgdir()` 等静态函数。

```text
$ sh lab5/tests/userprocess/run.sh
...
M2 TEST START
M2 TEST: entering user mode
M2 USER MODE PASS
（退出码 0）
```

覆盖内容：

- `alloc_proc()` 返回未注册 PCB：`PROC_UNINIT`、pid `-1`、`mm/tf` 为空、`pgdir == boot_pgdir_pa`、等待和进程树字段清零、链表项自环。
- `proc_init()` 建立 idleproc/initproc；`kernel_thread()` 的 s0/s1、入口、SPP/SPIE/SIE、a0、sp、context.ra/sp 符合约定。
- 把子进程置为僵尸后，`do_wait()` 写出退出码、从哈希表和进程树移除、释放内核栈和 PCB、返回 `0`；`do_wait(9999, NULL)` 和 `do_wait(-1, NULL)` 返回 `-E_BAD_PROC`。
- `load_icode()` 拒绝空二进制、错误 magic 和 `p_filesz > p_memsz`，失败后不把 mm 留给当前进程。
- 合成 ELF 包含 R-X 代码段和 RW 数据段：验证段内容、BSS 清零、PTE 的 U/R/W/X 权限、VMA 权限、用户栈 VMA 和栈顶 4 页映射、`epc`/`sp`/`status`（清除 SPP/SIE，设置 SPIE，保留 SUM）、`mm_count == 1`、`current->pgdir` 与 Sv39 `satp`。
- `do_execve()` 从内核线程首次装载并设置进程名；再用用户栈 VMA 内的用户指针作为程序名，验证旧 mm 回收与新映像替换。
- 最后一次 `kernel_execve()` 经 `__trapret` 执行用户页中的 `lui/addi/ecall`；测试 `trap()` 在 S 态确认 `CAUSE_USER_ECALL`、SPP 已清零、`epc` 指向 ecall、用户 sp、a0 标记和 `satp`，输出 `M2 USER MODE PASS`。

未覆盖：

- `do_wait()` 的睡眠/唤醒路径需要可运行子进程随后退出，本测试只验证僵尸回收和错误返回。
- 真实用户程序（`hello`/`exit`）的完整启动、`fork` 和退出依赖功能模块三/四的 `copy_mm()`、`do_exit()`、`do_yield()`、`do_kill()`；本记录不声称完整 Lab5 启动或评分通过。

## OpenSpec 校验

```text
$ npx @fission-ai/openspec@1.13.1 validate implement-lab5-first-user-process --strict
Change 'implement-lab5-first-user-process' is valid

$ npx @fission-ai/openspec@1.13.1 validate --all --strict
Totals: 22 passed, 0 failed (22 items)
```

## 编译与构建

Lab5 全部源文件在 `riscv64-amd-linux-` 工具链下编译成功，包括 `kern/process/proc.c` 和全部用户程序；完整链接停在未实现的练习四符号：

```text
undefined reference to `do_kill'
undefined reference to `do_yield'
```

这两个符号属于功能模块四，不在本变更范围内。本记录不声称完整 Lab5 内核可链接或可启动，也没有运行 `lab5/tools/grade.sh`。

## 空白与治理

```text
$ git diff --check
（无输出，退出码 0）
```

治理检查仍失败，但两项均为基线已有问题：

```text
$ python3 -B scripts/check_governance.py \
    --base "$(git merge-base HEAD origin/Dev/Lab5/main)" \
    --branch Dev/Lab5/hews/first-user-process \
    --target Dev/Lab5/main \
    --self-test

治理检查失败：
- openspec/changes/add-lab4-vmem-tests/prompt.md: 缺少带时区的 Prompt 时间
- report/prompt.md: Prompt 证据路径不被允许
```

这两项在基线 `d58fb6d` 已存在，本变更没有修改它们。为让治理脚本调用 OpenSpec，本次验证使用了临时 `/tmp/amd-riscv` 工具链包装和 `/tmp/oslab-bin/openspec` 包装，均不进入提交。

## 交付状态

修改 `lab5/kern/process/proc.c`，新增 `lab5/tests/userprocess/` 和本 change。未 archive。
