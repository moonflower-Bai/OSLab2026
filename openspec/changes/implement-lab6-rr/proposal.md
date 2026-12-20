# Proposal

## Why

Lab6 的 sched_init 已引用 default_sched_class，模块二仍为空，内核无法链接。按[指导书练习](http://oslab.mobisys.top/lab2026/_book/lab6/lab6_2_1_exercises.html)补全时间片轮转。

## What Changes

在 lab6/kern/schedule/default_sched.c 实现 RR 的五个回调并注册默认调度类。保留框架和评分脚本，不实现 Stride，不编写实验报告。

## Capabilities

### New Capabilities

- `lab6-rr` 提供先进先出的运行队列和时间片耗尽后的重调度请求。

### Modified Capabilities

无。

## Impact

沿用 sched.h 和 proc.h。实际进程轮转依赖模块一的节点初始化和时钟分发，完整评分还依赖模块三。
