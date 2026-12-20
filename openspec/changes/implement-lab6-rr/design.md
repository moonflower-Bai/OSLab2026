# Design

## Context

以 origin/Dev/Lab6/main 的 85c6e55 为基线。模块一已初始化 run_link 和 rq，并转发时钟节拍。sched.c 负责过滤 idleproc、清除调度请求、出队和切换。

## Goals / Non-Goals

按[指导书 RR 章节](http://oslab.mobisys.top/lab2026/_book/lab6/lab6_3_4_RR.html)完成常数时间的轮转操作。保持通用调度和其他算法不变。

## Decisions

- 使用循环链表尾插，le2proc 只读队首。由 schedule 单独出队，避免重复删除。断言节点空闲及队列归属，出队用 list_del_init 恢复自环。
- 评分用例传入清零的队列，因此 init 显式设置 MAX_TIME_SLICE。入队保留有效余量，非正或超限才重置。节拍只扣减正值，到零请求调度，避免在中断内切换。

## Risks / Trade-offs

注入测试同时引用 stride_sched_class。先运行原始评分，再在临时副本单独运行原始 RR 用例和多进程边界检查，不改仓库评分逻辑。
