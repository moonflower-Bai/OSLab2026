## Why

Lab 6 基线已回填前序实验并提供调度框架。模块 1 负责初始化新进程的调度字段，以及将时钟节拍接入该框架。

## What Changes

- 在 `alloc_proc()` 初始化 Lab 6 调度字段。
- 在 `interrupt_handler()` 的时钟分支转发当前进程的节拍。
- 完成模块 1 调度框架理解题与验证记录。

## Capabilities

### New Capabilities

- `lab6-scheduler-foundation`：定义进程初始化和时钟节拍进入调度框架时的行为。

## Impact

- 实现范围为 `lab6/kern/process/proc.c` 和 `lab6/kern/trap/trap.c`。
- 集成目标为 `Dev/Lab6/main`。QEMU 整体验证依赖独立交付的调度类。
