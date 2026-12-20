# Spec Delta
## Purpose
在同一套内核调度接口上比较四种基本调度策略，验证真实进程的选择顺序、历史预测效果与不同负载下的性能差异，供实验复现。
## ADDED Requirements
### Requirement: 可选调度策略
内核 SHALL 默认使用 RR，支持选择 fcfs、sjf、priority，三者均不因时间片耗尽而抢占，空队列返回空。
#### Scenario: 多个候选者
- **WHEN** 多个任务就绪
- **THEN** FCFS 取最早入队者，SJF 取预测值最小者，静态优先级取数值最大者，同值按入队顺序
### Requirement: 纯历史预测
SJF SHALL 从 5 ticks 开始，以定点数记录预测，阻塞时取本段实测值与旧预测的平均值并清零累计时间。
#### Scenario: 主动让出
- **WHEN** 进程运行 2 ticks 后主动让出，再执行 1 tick 后阻塞
- **THEN** 让出时预测不变，阻塞后预测为 4 ticks
### Requirement: 可复现实验
make challenge1 SHALL 独立验证四类真实内核调度，复用相同调度器对五组负载输出定量指标并验证预测收敛。
#### Scenario: 比较结果
- **WHEN** 测试完成
- **THEN** 报告区分真实线程和模拟时间，给出等待、周转、响应、吞吐、切换、公平性及适用场景
