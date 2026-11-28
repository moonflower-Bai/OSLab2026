## ADDED Requirements

### Requirement: 用户系统调用分发

内核 SHALL 对用户 ecall 推进返回地址，根据 a0 编号以 a1 至 a5 为参数调用相应服务，并将返回值写入 a0。

#### Scenario: 已知调用

- **WHEN** 用户发起受支持的系统调用
- **THEN** 内核按 ABI 传递参数并写回服务结果。

#### Scenario: 无效编号

- **WHEN** 编号不在表中或对应空项
- **THEN** 内核返回 `-E_INVAL`，不越界访问分发表。

#### Scenario: 无效用户指针

- **WHEN** 用户调用需要访问用户内存的服务且传入无效或权限不足的范围
- **THEN** 内核返回错误，不直接使用该内存。

#### Scenario: 原有内核异常

- **WHEN** 内核发生非用户 ecall 异常
- **THEN** 沿用既有异常处理语义，不误作为用户系统调用。
