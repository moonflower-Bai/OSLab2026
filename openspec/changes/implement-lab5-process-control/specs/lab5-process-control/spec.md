## ADDED Requirements

### Requirement: 安全退出并通知父进程

系统 SHALL 防止 idleproc 和 initproc 退出；普通进程退出时释放其地址空间引用、保存退出码并变为僵尸状态，将子进程转交 initproc，唤醒有需要的等待者，再调度且不返回。

#### Scenario: 最后一个地址空间引用退出

- **WHEN** 普通进程退出且其 mm 引用计数减至零
- **THEN** 内核切换到内核页表，解除该 mm 的映射并释放页表及 mm，而 PCB 和内核栈保留给父进程回收。

#### Scenario: 存在共享地址空间

- **WHEN** 普通进程退出但 mm 仍有其他引用
- **THEN** 系统只减少引用计数，不销毁共享 mm。

#### Scenario: 孤儿转交及等待通知

- **WHEN** 退出进程存在子进程或有父进程等待
- **THEN** 系统将子进程转交 initproc，并唤醒等待相应僵尸子进程的父进程或 initproc。

#### Scenario: initproc 完成回收

- **WHEN** initproc 回收完全部用户进程并完成一致性检查
- **THEN** initproc 睡眠，由 idleproc 接管 CPU。

### Requirement: 让出与终止

系统 SHALL 允许进程请求重新调度并按 PID 请求其他进程退出。

#### Scenario: 让出

- **WHEN** 当前进程调用 do_yield
- **THEN** 设置 need_resched 并返回 0。

#### Scenario: 时钟驱动重新调度

- **WHEN** 当前进程运行期间发生时钟中断
- **THEN** 内核设置重新调度标志，使忙等用户线程在后续返回路径能够让出 CPU。

#### Scenario: 终止可中断睡眠进程

- **WHEN** 有效目标尚未标记退出并处于可中断睡眠
- **THEN** 设置 PF_EXITING、唤醒目标并返回 0。

#### Scenario: 在 trap 调度期间收到终止请求

- **WHEN** 进程在返回用户态前让出 CPU，并在重新获得 CPU 前被标记退出
- **THEN** 进程在恢复用户态指令前以 `-E_KILLED` 退出。

#### Scenario: 无效、受保护或已终止目标

- **WHEN** PID 无效、目标不存在、目标为 idleproc 或 initproc、已为僵尸或已经收到退出请求
- **THEN** 返回 -E_INVAL，不修改进程树或错误唤醒目标。
