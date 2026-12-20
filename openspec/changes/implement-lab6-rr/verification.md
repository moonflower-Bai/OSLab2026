# 模块二验证记录

基线为 85c6e55，干净副本仅覆盖 lab6/kern/schedule/default_sched.c。仓库内未修改其他模块或测试。

- `make -C lab6 -j2` 成功生成内核和镜像。
- `make -C lab6 grade GRADE_TMP="$(mktemp -d)"` 退出码为 2。macOS 的 expr 不支持 tools/grade.sh 使用的 substr 语法。在注入后的目录执行 `gmake -j2 build-priority DEFS+=-DDEBUG_GRADE`，确认链接缺少模块三的 stride_sched_class。未取得完整评分。
- 在临时副本使用 tools/inject.py，保留原始 RR 用例，移除 Stride 测试函数和调用，加入边界断言。运行 `make -C lab6 qemu` 得到 `[Test RR Scheduler] PASS` 和 `[Test RR edges] PASS`。检查空队列、双进程先进先出、重复选首、移除及重新入队、队列归属、无效时间片校正及连续节拍。另一次故意重复入队，在写链表前触发预期断言。
- 未注入测试的副本执行 `make -C lab6 -j2 build-priority` 后运行 `make -C lab6 qemu`，五个子进程均完成，输出 `sched result: 1 1 1 1 1`，符合 RR 等份轮转。
- 默认 exit 用例和 priority 用例均输出 `init check memory pass.`，随后出现 `idle or init process cannot exit`。现有 init_main 返回后，kern/process/entry.S 调用 do_exit，触发 proc.c 对 initproc 的退出保护。此路径未改动，未实现正常关机。
