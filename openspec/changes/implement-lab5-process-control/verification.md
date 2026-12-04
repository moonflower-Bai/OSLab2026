# 验证记录

## 集成基线

- `Dev/Lab5/main` 当时位于 `d58fb6d`，包含练习 1。
- `Dev/Lab5/hews/process-control` 基于练习 2 的远端提交 `867622b`，使用其用户态启动、ELF 装载和 `do_wait` 实现。
- 分支合并了远端练习 3 的 `7fe1ca5`，保留进程复制实现及专项测试的原始提交。练习 4 单独提交。

## OSLab 原版评分

2026-12-03 用 QEMU 10.2.1 和 OpenSBI 1.8 运行原版 `make grade`，退出码为 0，`Total Score: 130/130`。13 个用户程序的行为检查和启动输出检查均为 `OK`，包括进程创建、系统调用和进程控制的内核自检。评分脚本、注入的断言及用户程序源码原样执行。

QEMU 适配脚本将 `-device loader,file=bin/ucore.img,addr=0x80200000` 转换为 `-kernel bin/ucore.img`，以便 OpenSBI 获取内核入口。GDB 连接使用 `127.0.0.1:1234`。评分日志在 `/tmp/oslab5-grade-verified.qJbfD2/grade.log`。

```sh
grade_dir=$(mktemp -d /tmp/oslab5-grade.XXXXXX)
make -C lab5 grade \
    QEMU=/tmp/oslab5-control-sync.OihMWi/qemu-grade \
    GDB="$PWD/../Lab5准备/工具/gdb-multiarch" \
    GRADE_TMP="$grade_dir/run"
```

## 补充验证

- `make -C lab5 -j4` 构建通过。默认镜像在 QEMU 中完成 `exit` 和 initproc 回收检查，随后继续处理时钟中断。
- 单独运行原有 `waitkill` 和 `forktree`。`waitkill` 终止了正在等待的父进程及忙等子进程。`forktree` 输出全部 31 个进程节点。两例均完成 initproc 回收检查。
- `sh lab5/tests/process-control/run.sh` 通过，覆盖最后一个 mm 引用释放、共享引用保留、等待者唤醒、孤儿过继，以及进程在调度期间收到终止请求的场景。
- 练习 1 的 `tests/syscall`、练习 2 的 `tests/userprocess` 和练习 3 的 `tests/mmcopy` 均通过。练习 2 专项测试检查内核线程初始栈指针与保留 trapframe 的关系。练习 3 专项测试补齐独立链接所需的符号。
- `openspec validate implement-lab5-process-control --strict` 和 `git diff --check` 通过。

原版评分使用内核内嵌 ELF 启动首个用户进程。通过 `SYS_exec` 从旧用户地址传入 ELF 时，远端 `do_execve` 先切换页表再读取镜像，这条路径仍待联调。
