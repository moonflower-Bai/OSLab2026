# Spec Delta

## Purpose

建立 Lab6 的开发基线：使章节状态与 `lab6/` 源码一致，确保在本机 RISC-V 工具链与 QEMU 11 + OpenSBI 环境下可构建并启动前置内核能力，同时保留 Lab6 本章调度练习空缺。

## ADDED Requirements

### Requirement: 章节状态与开发文档一致

仓库 SHALL 将当前开发章节指向 `lab6` 且保持 `frozen` 列表有效，并同步根说明进度与 `lab6/README.md`，准确说明 Lab6 源码入口、工具链依赖、构建/运行/评分命令与初始化基线状态。

#### Scenario: 校验章节状态与文档一致性

- **WHEN** 检查 `lab-status.json`、`README.md` 与 `lab6/README.md`
- **THEN** `lab-status.json.current` 为 `lab6` 且 `lab6/` 目录存在，`lab6/README.md` 列出实际有效的构建、QEMU 启动、调试与评分命令以及待完成的 Lab6 练习范围

### Requirement: 本机工具链与 QEMU 环境兼容

`lab6/` SHALL 兼容本机 RISC-V GCC 16 与 QEMU 11 + OpenSBI 的编译、启动与评分加载方式，且 MUST NOT 修改评分脚本的断言内容、测试用例或分值。

#### Scenario: 编译前置内核与用户库目标

- **WHEN** 在 `lab6/` 中使用本机 `riscv64-unknown-elf-` 工具链编译内核与用户程序目标
- **THEN** 全部已回填的内核与用户库目标文件无编译错误，`Makefile` 与 `tools/grade.sh` 统一使用 `-kernel` 加载 `bin/ucore.img`，且 `tools/grade.sh` 的评分项与总分保持不变

### Requirement: 继承 Lab2 至 Lab5 前置内核能力并保留 Lab6 练习空缺

`lab6/` SHALL 具备从 Lab2–Lab5 继承的物理页分配、Sv39 页表管理、虚拟内存与写时复制、异常与中断分发、系统调用分发、进程创建/装载/复制/回收与 `sched_class` 调度入口，同时 MUST 保留 `default_sched.c`、`default_sched_stride.c` 以及 `alloc_proc`/`interrupt_handler` 的 Lab6 练习空缺。

#### Scenario: 隔离基线启动并运行用户进程

- **WHEN** 在临时副本中提供最小桩调度器以补齐未实现的 `default_sched_class`，构建 `bin/ucore.img` 并在 QEMU virt 中限时启动
- **THEN** 内核完成物理内存、页表、启动页表、`kmalloc` 与 VMM 自检，成功启动用户进程并完成 `fork`、`waitpid`、`exit` 与资源回收，输出 `all user-mode processes have quit.` 与 `init check memory pass.`

#### Scenario: 保持 Lab6 练习未提前实现

- **WHEN** 检查工作区 `lab6/` 的调度器与练习标记
- **THEN** `lab6/kern/schedule/default_sched.c` 与 `lab6/kern/schedule/default_sched_stride.c` 仍保留原始 `YOUR CODE` 空缺，原始 `make -C lab6` 仅因 `default_sched_class` 未定义在链接阶段中止
