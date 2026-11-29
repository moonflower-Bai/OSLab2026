# Spec Delta

## Purpose

定义 Lab 5 普通用户 fork 的地址空间复制、`CLONE_VM` 共享、VMA 复制和页面复制行为，使子进程拥有独立或受引用计数的地址空间，并在失败时回到可回收状态。

## ADDED Requirements

### Requirement: 内核线程不建立用户地址空间

`copy_mm()` SHALL 在当前进程没有 `mm_struct` 时直接成功返回 `0`，不创建 mm、不改变 `proc->mm`，并保持 `proc->pgdir` 为内核页目录。

#### Scenario: 创建内核线程

- **WHEN** 当前内核线程的 `current->mm == NULL`
- **THEN** `copy_mm()` 返回 `0`，新进程的 `mm` 仍为 `NULL`，内核线程可以继续使用内核页目录

### Requirement: 普通 fork 复制用户地址空间

`copy_mm()` SHALL 在没有 `CLONE_VM` 且父进程有用户 mm 时创建新的 `mm_struct` 和页目录，复制父进程的全部 VMA 和有效数据页，并把新 mm 的引用计数置为 1。

#### Scenario: 父进程拥有 VMA 和已映射页

- **WHEN** 父进程有用户 mm、一个或多个 VMA 以及有效用户页，普通 fork 调用 `copy_mm()`
- **THEN** 子进程得到不同的 mm 和不同物理页，VMA 区间、顺序和权限与父进程一致，子进程页内容与调用时父进程页内容一致

#### Scenario: 子进程写入复制出的页

- **WHEN** 子进程修改复制后页面中的字节
- **THEN** 父进程同一虚拟地址的内容保持不变，子进程和父进程不共享该物理页

#### Scenario: 父进程页表存在未映射的 VMA 页面

- **WHEN** VMA 范围内某些页在源页表中没有有效 PTE
- **THEN** 这些页不建立目标映射，复制继续处理后续页，不因空页返回错误

### Requirement: 共享地址空间路径维护引用计数

`copy_mm()` SHALL 在 `CLONE_VM` 且父进程有用户 mm 时把父进程的 mm 引用计数增加一次，并让新进程指向同一个 mm 和同一个页表。

#### Scenario: 线程创建共享 mm

- **WHEN** `clone_flags` 包含 `CLONE_VM` 且当前进程有用户 mm
- **THEN** 新进程的 `mm` 与父进程相同，父 mm 的引用计数增加一次，新进程使用与父进程相同的物理页目录

### Requirement: VMA 复制保持区间和顺序

`dup_mmap()` SHALL 按源 mm 的 VMA 链表顺序复制每个 VMA，保持相同的起始地址、结束地址和权限，并对每个区间调用页复制。

#### Scenario: 多个 VMA 按地址有序

- **WHEN** 源 mm 有多个按地址排序的 VMA
- **THEN** 目标 mm 的 VMA 数量、顺序、区间和权限与源 mm 一致，目标 VMA 不重叠

#### Scenario: 区间复制失败

- **WHEN** `mm_map()` 或页复制在某个 VMA 上失败
- **THEN** `dup_mmap()` 返回负错误码，不继续复制后续 VMA，已建立的部分由调用者回滚

### Requirement: 页面复制保持内容和权限

`copy_range()` SHALL 对指定页对齐区间内的每个有效源页复制整页内容，并在目标页表中建立使用源页权限的映射。

#### Scenario: 复制有效页

- **WHEN** 区间内某页有有效源 PTE
- **THEN** 目标页被分配、内容与源页相同，目标 PTE 有效且权限位与源页的用户权限一致

#### Scenario: 页分配或映射失败

- **WHEN** 目标页分配失败或目标 PTE 无法建立
- **THEN** `copy_range()` 返回 `-E_NO_MEM`，释放刚分配但未成功映射的目标页，且不把错误返回值当作成功

### Requirement: 失败回滚不留半成品

普通 fork 的地址空间复制失败时，`copy_mm()` SHALL 释放新 mm 已建立的部分映射、页目录和 VMA，并返回负错误码；不得把未完成的 mm 交给子进程。

#### Scenario: 复制过程中内存不足

- **WHEN** `dup_mmap()` 在新 mm 上复制到一半后失败
- **THEN** `copy_mm()` 回收新 mm 的部分映射、页目录和 VMA，子进程不持有该 mm
