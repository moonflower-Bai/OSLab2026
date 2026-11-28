# 验证记录

- `sh lab5/tests/syscall/run.sh`：通过。使用 RISC-V Linux 编译器及 qemu-riscv64；系统调用测试链接实际 syscall.c、trap.c，并使用进程服务替身，覆盖 ecall、非法编号、所有包装器、指针越界及写权限、既有内核断点路径。页表打印测试链接实际 pmm.c，在模拟页表上检查中间级页和根级大页遍历及高地址符号扩展。
- `openspec validate implement-lab5-syscalls --strict`：通过。
- `make -C lab5 -j2` 和隔离目录的 `make grade`：练习一源码编译成功，整体链接由于待实现的 `do_wait`、`do_execve`、`do_yield`、`do_kill` 失败；系统评分未运行。
- `python3 -B scripts/check_governance.py`：失败，报告基线已有 Lab 4 历史 Prompt 时间格式及 `report/prompt.md` 路径问题；本变更未修改这些文件。
- 与练习二联调时必须确认 `do_execve` 会在销毁旧 mm 之前安全复制或取得输入数据；syscall 层的用户范围检查不能保证销毁地址空间后原指针继续有效。当前尚无 do_execve 实现可验证该生命周期。
