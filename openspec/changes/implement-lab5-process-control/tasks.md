# Tasks

## 1. 进程控制

- [x] 1.1 实现退出时地址空间引用释放、僵尸状态、父子关系和通知；测试最后引用、共享引用及孤儿过继。
- [x] 1.2 实现 yield 和 kill；测试非法 PID、重复终止、可中断及不可中断睡眠。
- [x] 1.3 同步远端练习 2 和练习 3，验证调度后的终止处理及 initproc 的最终状态。

## 2. 验证

- [x] 2.1 运行 `openspec validate implement-lab5-process-control --strict`、RISC-V 编译及进程控制隔离测试；记录结果。
- [x] 2.2 在远端依赖接入后运行原版 `make grade`，记录实际结果。
