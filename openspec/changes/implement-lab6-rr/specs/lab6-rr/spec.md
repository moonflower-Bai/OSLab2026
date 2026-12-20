# Spec Delta

## Purpose

为 Lab6 提供默认时间片轮转策略，让多个可运行进程按入队顺序分享处理器，并让通用调度框架在时间片耗尽后获得重调度请求。

## ADDED Requirements

### Requirement: 默认调度类与队列

default_sched_class SHALL 以 RR_scheduler 名称提供五项操作，按先进先出顺序维护队列、进程归属和数量。

#### Scenario: 初始化空队列
- **WHEN** 初始化清零的队列
- **THEN** 最大时间片为 MAX_TIME_SLICE，数量为零，选择返回 NULL

#### Scenario: 轮转与重新入队
- **WHEN** A、B 依次入队并连续选择两次
- **THEN** 两次均返回 A，数量仍为二，二者均属于该队列
- **AND** 移除 A 后其归属清空，节点恢复自环，数量为一，再将 A 入队后队首为 B

#### Scenario: 重复入队
- **WHEN** 已在队列中的进程再次尝试入队
- **THEN** 在改变链表或计数前触发断言

### Requirement: 时间片管理

RR SHALL 保留有效的剩余时间片，在耗尽时请求重新调度。

#### Scenario: 入队校正
- **WHEN** 进程入队
- **THEN** 非正或超过上限的时间片重置为上限，其他值保持原样

#### Scenario: 节拍耗尽
- **WHEN** 剩余两拍且没有调度请求的进程连续收到三个节拍
- **THEN** 余量依次为一、零、零，第一拍不请求调度，后两拍 need_resched 为真
