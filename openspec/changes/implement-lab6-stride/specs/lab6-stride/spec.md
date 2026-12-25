## ADDED Requirements

### Requirement: Stride 按权重分配调度次数
调度类 SHALL 选择最小 stride，并按优先级反比增加步长，支持计数回绕、时间片耗尽和空队列。

#### Scenario: 持续竞争
- **WHEN** 三个持续可运行的任务权重为 1、2、4，执行 700 次选取、出队和重新排队
- **THEN** 选中次数分别为 100、200、400

#### Scenario: 跨零排序
- **WHEN** 候选值为 0xfffffff0 和 8
- **THEN** 先选前者，更新后立即将其出队，队列计数与归属保持一致

#### Scenario: 时间片与空队列
- **WHEN** 运行进程耗尽时间片且无其他候选
- **THEN** 设置重调度标志，空队列选取返回 NULL
