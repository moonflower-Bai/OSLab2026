# Tasks

## 1. 实现

- [x] 1.1 实现 U 模式 ecall 接入与系统调用分发，通过 RISC-V 编译和独立测试验证合法编号、非法编号及返回地址。
- [x] 1.2 实现九个包装器和用户指针检查，使用替身验证参数传递、错误及返回值。

## 2. 验证与交付

- [x] 2.1 运行 `openspec validate implement-lab5-syscalls --strict`、隔离测试和相关编译；记录结果。
- [x] 2.2 尝试框架测试；系统测试依赖其他练习和 RISC-V QEMU/GDB，记录实际情况。
