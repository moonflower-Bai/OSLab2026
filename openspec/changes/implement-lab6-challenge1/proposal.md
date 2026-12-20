# Proposal
## Why
[2026 指导书](http://oslab.mobisys.top/lab2026/_book/lab6/lab6_2_1_exercises.html)要求比较基本调度算法。现有 RR 无法展示非抢占调度和历史预测的效果。
## What Changes
- 新增 FCFS、预测式 SJF 和静态优先级调度，支持编译选择。
- 增加独立内核线程测试、五组定量对比和实验报告。
- 不涉及 Stride、CFS、系统调用、原评分逻辑和完整评分。
## Capabilities
### New Capabilities
- `lab6-challenge1` 对比四种调度策略并验证历史预测。
### Modified Capabilities
无。
## Impact
涉及 lab6 的 PCB、调度、构建和测试，以及 report/lab6-challenge1.md。默认仍运行 RR。
