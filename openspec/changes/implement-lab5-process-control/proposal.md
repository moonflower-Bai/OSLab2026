# Proposal

## Why

Lab 5 需要让进程能够退出、主动让出 CPU 和响应终止请求，并与父进程等待和内存回收闭合。

## What Changes

- 实现 `do_exit`、`do_yield`、`do_kill` 和相应边界测试。
- 修复时钟中断未请求重新调度，确保原有 `spin` 测试中忙等进程不会永久占用 CPU。
- 接入远端练习 2 的用户程序加载和等待实现，以及原版评分所需的练习 3 地址空间复制实现。
- 验证启动、退出、回收和终止路径，并通过未经修改的 OSLab `make grade`。

## Capabilities

### New Capabilities

- `lab5-process-control`: 进程退出、主动让出与终止请求。

### Modified Capabilities

无。

## Impact

影响 Lab 5 的进程管理和测试；依赖同组的等待、地址空间及调度接口。
