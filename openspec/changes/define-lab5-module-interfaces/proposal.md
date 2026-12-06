# Proposal

## Why

Lab 5 需要一份统一的函数说明，明确要实现的函数、函数名、参数、返回值和作用，避免不同实现者对同一个接口产生不同理解。

## What Changes

- 新增 `lab5-module-interfaces` 能力。
- 在 `design.md` 中列出模块接口函数和交互依赖函数，并为每个函数给出函数名、签名、参数、返回值和作用。
- 本变更只写函数说明，不实现函数，不修改源码、测试或构建文件。

## Capabilities

### New Capabilities

- `lab5-module-interfaces`: Lab5 待实现函数的名称、参数、返回值和作用说明。

### Modified Capabilities

无。

## Impact

- 只新增 OpenSpec 文档。
- 不修改 `lab5/kern/`、`lab5/user/`、`lab5/tests/`、`lab5/tools/`、Makefile 或 CMake。
- 不声称 Lab5 构建或评分通过。
