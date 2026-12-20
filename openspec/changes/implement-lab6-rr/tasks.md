# Tasks

## 1. 实现调度策略

- [x] 1.1 在模块二实现队列初始化、尾插、出队和选首，用双进程轮转检查顺序、计数和节点归属。
- [x] 1.2 实现节拍处理并注册 RR_scheduler，验证时间片校正、保留及耗尽标记。

## 2. 集成验证

需要 GNU Make、RISC-V GCC 和 binutils、QEMU、GDB、Python 3 及 OpenSpec。

- [x] 2.1 在干净副本运行 `make -C lab6 -j2` 和 `make -C lab6 grade GRADE_TMP="$(mktemp -d)"`，记录构建和完整评分结果。
- [x] 2.2 在隔离副本运行 `make -C lab6 qemu`，核对原有 RR Scheduler 测试和边界断言，再执行 `openspec validate implement-lab6-rr --strict` 与 `git diff --check`。
