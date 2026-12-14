# Tasks

## 1. 章节状态与文档

- [x] 1.1 保持当前 `Dev/Lab6/main` 分支，将 `lab-status.json.current` 更新为 `lab6`，保持 `frozen` 为空。
- [x] 1.2 更新根 `README.md` 的开发进度说明，并编写 `lab6/README.md`，写明源码入口、工具链依赖、构建/运行/调试/评分命令、前置回填情况与待实现的 Lab6 练习。

## 2. 环境兼容适配与 Lab2–Lab5 前置代码回填

- [x] 2.1 修复 `lab6/` 的环境兼容问题：`kern/init/entry.S` 补齐启动期恒等映射，`Makefile` 与 `tools/grade.sh` 统一使用 `-kernel` 加载镜像（不改评分断言与分值），修复 `kern/init/init.c`、`kern/mm/kmalloc.c` 与 `user/libs/syscall.c` 的编译与 RV64 ABI 问题。
- [x] 2.2 回填 Lab2–Lab5 前置内核代码：`kern/mm/default_pmm.c`、`kern/mm/mmu.h`、`kern/mm/pmm.c`、`kern/mm/vmm.h`、`kern/mm/vmm.c`、`kern/trap/trapentry.S`、`kern/trap/trap.c`、`kern/syscall/syscall.c`、`kern/process/switch.S`、`kern/process/proc.c` 与 `kern/schedule/sched.c`；完整保留 `lab6 function1-1`、`function1-2`、`function2`、`function3` 练习空缺。

## 3. 验证与记录

- [x] 3.1 执行 `make -C lab6 clean && make -C lab6 -j2` 验证全部前置目标文件编译通过，并记录因 Lab6 Exercise 2 未实现导致的预期链接阻塞；执行 `sh -n lab6/tools/grade.sh` 与 `make -C lab6 -n qemu debug` 检查入口语法。
- [x] 3.2 编写并运行 `sh openspec/changes/initialize-lab6-development/verify-baseline.sh`，在隔离临时副本中验证 QEMU virt 启动、PMM/页表/kmalloc/VMM 自检、时钟中断及用户进程 `exit` 全流程，清理 `lab6/` 编译产物后记录结果至 `verification.md`。
- [x] 3.3 执行 `openspec validate initialize-lab6-development --strict`、`python3 -B scripts/sync_ai_workflows.py --check`、`python3 -B scripts/check_governance.py --target Lab6` 和 `git diff --check`，如实记录通过项及仓库既有历史遗留项。

外部前提：本机已具备 `riscv64-unknown-elf-gcc`/binutils、`qemu-system-riscv64`、`make`/`gmake`、`python3` 与 `openspec`；若缺少任一工具则如实报告阻塞而不声称通过。
