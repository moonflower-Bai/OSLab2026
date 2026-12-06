# User Prompts

change: implement-lab5-cow
reviewed_for_relevance: true
reviewed_for_sensitive_data: true

## 2026-12-04 21:30:57 +0800

omitted: sensitive-input

## 2026-12-04 21:59:55 +0800

扩展练习 Challenge
实现 Copy on Write （COW）机制

这个扩展练习涉及到本实验和上一个实验“虚拟内存管理”。在 ucore 操作系统中，当一个用户父进程创建自己的子进程时，父进程会把其申请的用户空间设置为只读，子进程可共享父进程占用的用户内存空间中的页面，这就是一个共享的资源。当其中任何一个进程修改此用户内存空间中的某页面时，ucore 会通过 page fault 异常获知该操作，并完成拷贝内存页面，使得两个进程都有各自的内存页面。这样一个进程所做的修改不会被另外一个进程可见了。请在 ucore 中实现这样的 COW 机制。

由于 COW 实现比较复杂，容易引入 bug，请参考 https://dirtycow.ninja/ 看看能否在 ucore 的 COW 实现中模拟这个错误和解决方案。需要有解释。

请提供实现代码、测试用例和设计报告（包括在 COW 情况下的各种状态转换，类似有限状态自动机的说明）。这是作业要求原文，你帮我看看有没有漏下的

## 2026-12-04 22:00:49 +0800

补全这两项任务
