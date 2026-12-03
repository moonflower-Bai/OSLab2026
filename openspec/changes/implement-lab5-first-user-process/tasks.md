# Tasks

## 1. 测试与实现

- [x] 1.1 新增 `lab5/tests/userprocess/` 独立测试，构造合成 ELF，覆盖进程创建、ELF 装载、地址空间替换、`do_wait()` 回收和第一次进入用户态。
- [x] 1.2 完善 `alloc_proc()` 并核对 `kernel_thread()` 的 trapframe 约定。
- [x] 1.3 实现 `init_main()` 和 `user_main()` 的启动链。
- [x] 1.4 实现 `kernel_execve()` 和 `do_execve()` 的地址空间替换与用户态返回。
- [x] 1.5 实现 `load_icode()` 的 ELF 校验、PT_LOAD/BSS/用户栈装载和 trapframe 设置。
- [x] 1.6 实现 `do_wait()` 的子进程选择、睡眠唤醒和僵尸回收。

## 2. 验证与交付

- [x] 2.1 运行 `sh lab5/tests/userprocess/run.sh`，记录实际输出。
- [x] 2.2 编译本次涉及的 Lab 5 目标文件，记录完整构建在未实现模块上的实际阻塞。
- [x] 2.3 运行 `openspec validate implement-lab5-first-user-process --strict`。
- [x] 2.4 运行 `git diff --check` 和 `scripts/check_governance.py`，区分基线问题与本次问题。
- [x] 2.5 按逻辑阶段提交本变更；不 archive。
