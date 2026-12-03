# 验证记录

## 环境与基线

- 分支：`Dev/Lab5/cyx/user-process-copy`
- 基线：`origin/Dev/Lab5/main` = `d58fb6d65f1ec93fd34daeb103e62af854c73c3c`
- 工具链：`riscv64-unknown-elf-gcc`、`riscv64-unknown-elf-ld`、`riscv64-unknown-elf-objcopy`、`qemu-system-riscv64`（均在 PATH 上）。
- OpenSpec CLI：本机 PATH 无 `openspec`；使用 Node `v22.23.1` 运行 `@fission-ai/openspec@1.13.1` 的缓存 CLI 完成校验。

## 独立 Module 3 测试

`lab5/tests/mmcopy/` 以自定义 `kern_init` 链接实际的 `pmm.c`、`vmm.c`、`proc.c`、`sched.c`、物理页分配器和内核库，在 QEMU virt 的 S 态运行。

```text
$ sh lab5/tests/mmcopy/run.sh
...
M3 TEST START
M3 TEST PASS
（退出码 0）
```

覆盖内容：

- `dup_mmap()` 复制 3 页 VMA 中已映射的 2 页，跳过同一 VMA 内未映射的第 3 页；另有一个没有页表路径的空 VMA。
- `copy_range()` 生成不同物理页、保持页内容和 `PTE_USER` 权限，并对复制后的页做写入隔离检查。
- `proc_init()` 的内核线程路径不建立用户 mm。
- 普通 `do_fork()` 生成独立 mm、独立页表、`mm_count == 1`，子进程 `a0 == 0`、`sp` 和 `epc` 保持 fork 语义。
- `CLONE_VM` 路径共享父 mm、`mm_count` 增加一次并复用父页表。

未覆盖：分配失败注入下的 `copy_mm()` 回滚路径；该路径按代码审查核对清理顺序，但没有在本测试中人为制造页分配失败。

## OpenSpec 校验

```text
$ /tmp/openspec-cli/openspec validate implement-lab5-user-process-copy --strict
Change 'implement-lab5-user-process-copy' is valid

$ /tmp/openspec-cli/openspec validate --all --strict
Totals: 23 passed, 0 failed (23 items)
```

## 编译与构建

本次涉及的三个目标文件编译成功：

```text
$ make -C lab5 obj/kern/mm/pmm.o obj/kern/mm/vmm.o obj/kern/process/proc.o
（退出码 0，三个目标均为 up to date）
```

完整 `make -C lab5 -j2` 已运行：所有源文件编译成功，但链接失败，原因是其他练习尚未实现的符号：

```text
undefined reference to `do_kill'
undefined reference to `do_yield'
undefined reference to `do_wait'
undefined reference to `do_execve'
```

这些符号属于练习二和练习四，不在本变更范围内。本记录不声称完整 Lab5 内核可链接或可启动，也没有运行 `lab5/tools/grade.sh`。

## 空白与治理

```text
$ git diff --check
（无输出，退出码 0）

$ rg -n $'\r|[ \t]+$' lab5/tests/mmcopy openspec/changes/implement-lab5-user-process-copy
（无输出）
```

治理检查仍失败，但两项均为基线已有问题：

```text
$ python3 -B scripts/check_governance.py \
    --base "$(git merge-base HEAD origin/Dev/Lab5/main)" \
    --branch Dev/Lab5/cyx/user-process-copy \
    --target Dev/Lab5/main \
    --self-test

治理检查失败：
- openspec/changes/add-lab4-vmem-tests/prompt.md: 缺少带时区的 Prompt 时间
- report/prompt.md: Prompt 证据路径不被允许
```

`openspec/changes/add-lab4-vmem-tests/prompt.md` 和 `report/prompt.md` 在基线 `d58fb6d` 已存在，本变更没有修改它们。

## 交付状态

已按逻辑阶段分多次 commit，未 push，未 archive。`openspec/changes/define-lab5-module-interfaces/` 是并行未提交的接口文档 change，不属于本变更。
