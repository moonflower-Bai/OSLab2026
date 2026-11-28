# Proposal

## Why

Lab 5 基线尚未接通用户 ecall 和系统调用分发，用户程序无法请求内核服务。

## What Changes

- 接入用户 ecall，按实验约定分发系统调用并返回结果。
- 提供手册规定的系统调用包装，将请求转交现有进程接口。
- 验证无效编号、参数、指针检查及内核异常路径。
- 不实现练习四的进程控制和其他成员负责的 fork、wait、exec 内核语义。

## Capabilities

### New Capabilities

- `lab5-syscall-dispatch`: 用户态系统调用入口、参数分发及结果返回。

### Modified Capabilities

无。

## Impact

涉及 Lab 5 trap、syscall 和测试；依赖尚待实现的进程控制、fork、wait、exec 接口。
