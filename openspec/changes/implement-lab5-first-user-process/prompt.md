# User Prompts

change: implement-lab5-first-user-process
reviewed_for_relevance: true
reviewed_for_sensitive_data: true

## 2026-12-03 09:22:58 +0800

功能模块二：创建加载第一个用户进程功能（设计提示词借助ai完成）
需要更新和完善的函数有：

static int init_main(void *arg) (kern/process/proc.c)
static struct proc_struct *alloc_proc(void) (kern/process/proc.c)
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags) (kern/process/proc.c)
int do_wait(int pid, int *code_store) (kern/process/proc.c)
static int user_main(void *arg) (kern/process/proc.c)
static int kernel_execve(const char *name, unsigned char *binary, size_t size) (kern/process/proc.c)
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size) (kern/process/proc.c)
static int load_icode(unsigned char *binary, size_t size) (kern/process/proc.c)
整个功能模块的具体功能为：这一部分负责把系统从只有内核线程在运行推进到第一个用户程序真正开始执行。proc_init 先建立 idleproc，再由它创建 init_main 所在的内核线程；init_main 继续创建 user_main，并通过 do_wait 等待后续用户进程退出，保证第一个用户进程建立后，内核仍然能够收束整个启动流程。user_main 的职责不是长期执行业务逻辑，而是充当一个过渡内核线程，它通过嵌入到镜像中的用户程序二进制符号，调用 kernel_execve 把自己从内核线程转换成用户进程。kernel_execve 负责搭出从内核态回到用户态所需的执行上下文，do_execve 负责回收旧地址空间并触发新程序加载，load_icode 则负责解析 ELF、建立新的虚拟内存布局、装入代码段和数据段、创建用户栈并设置 trapframe，最终让 CPU 能从用户程序入口开始执行。

整个功能模块的注意事项为：这一条链路最容易出问题的地方是上下文没有接上。kernel_execve 不能只调用 do_execve，因为那样只完成了内存和进程映像的准备，却没有真正进入 trap 返回路径；load_icode 必须把用户态入口地址、用户栈指针和 sstatus 中的特权级信息设置正确，否则即使程序已经装入内存，也可能无法从 sret 正常回到用户态；do_execve 在替换当前进程映像时必须先处理旧 mm 的回收，再继续装载新程序，避免旧地址空间残留；do_wait 则要保证父子进程关系、僵尸态回收和睡眠唤醒逻辑一致，否则 init_main 可能无法正确等到用户进程退出。

整个功能模块应该满足的对外的接口为：从启动路径上看，proc_init、kernel_thread、init_main、user_main、kernel_execve、do_execve、load_icode 和 do_wait 组成了从内核启动到用户程序启动的完整对外接口；从用户可见行为上看，系统最终应该表现为第一个用户程序能够被正确装入、正确切换到用户态、并且在退出后被父进程正确等待和回收。init_main 还应该持续作为系统启动后的收尾控制点，确保用户进程链路结束后内核状态稳定。


整个功能模块可以借助的接口函数、结构体、数据结构为：proc_struct、mm_struct、vma_struct、trapframe、elfhdr、proghdr、KERNEL_EXECVE 与 KERNEL_EXECVE2 宏、mm_map、dup_mmap、exit_mmap、page_insert、pgdir_alloc_page、lcr3/lsatp、user_mem_check、set_proc_name、wakeup_proc、schedule 等接口都可能参与其中。KSTACKSIZE、USTACKTOP、USTACKSIZE、SSTATUS_SPP、SSTATUS_SPIE、PTE_U、PTE_R/W/X/V 等常量则决定了用户栈、权限位和 trapframe 的最终形态。

这一组函数共同构成的是从内核线程过渡到第一个用户程序的启动链。init_main 负责把启动过程拉到用户程序入口，user_main 负责选择真正要执行的用户二进制，kernel_execve 负责把执行流送进 trap 返回路径，do_execve 和 load_icode 负责完成地址空间替换与程序装载，而 do_wait 负责让启动阶段的父进程在逻辑上闭合。 你帮我还是按照之前的流程，先设计单元测试和实现的Prompt，但是这次直接交给你全流程完成
