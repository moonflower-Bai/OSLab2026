# Design

## 模块接口函数

### `alloc_proc`

- 函数名：`alloc_proc`
- 签名：`static struct proc_struct *alloc_proc(void);`
- 参数：无。
- 返回值：成功返回初始化后的 `struct proc_struct *`；失败返回 `NULL`。
- 作用：分配并初始化一个进程控制块。

### `do_wait`

- 函数名：`do_wait`
- 签名：`int do_wait(int pid, int *code_store);`
- 参数：
  - `pid`：要等待的子进程 pid；`0` 表示任意子进程。
  - `code_store`：用于保存子进程退出码的指针，可为 `NULL`。
- 返回值：成功返回 `0`；失败返回负错误码（如 `-E_BAD_PROC`）。
- 作用：等待子进程退出，并回收僵尸子进程的资源。

### `do_execve`

- 函数名：`do_execve`
- 签名：`int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);`
- 参数：
  - `name`：程序名。
  - `len`：程序名长度。
  - `binary`：ELF 程序镜像。
  - `size`：ELF 镜像大小。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：用新的 ELF 程序替换当前进程的地址空间和执行上下文。

### `load_icode`

- 函数名：`load_icode`
- 签名：`static int load_icode(unsigned char *binary, size_t size);`
- 参数：
  - `binary`：ELF 程序镜像。
  - `size`：ELF 镜像大小。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：解析 ELF 文件，建立用户地址空间、用户栈和进入用户态所需的 trapframe。

### `kernel_execve`

- 函数名：`kernel_execve`
- 签名：`static int kernel_execve(const char *name, unsigned char *binary, size_t size);`
- 参数：
  - `name`：程序名。
  - `binary`：ELF 程序镜像。
  - `size`：ELF 镜像大小。
- 返回值：失败返回负错误码；成功进入用户态后不返回。
- 作用：从内核线程调用 `do_execve`，并切换到用户程序执行。

### `user_main`

- 函数名：`user_main`
- 签名：`static int user_main(void *arg);`
- 参数：
  - `arg`：内核线程参数。
- 返回值：成功进入用户态后不返回；失败时返回负错误码或触发内核异常。
- 作用：选择并执行用户程序。

### `init_main`

- 函数名：`init_main`
- 签名：`static int init_main(void *arg);`
- 参数：
  - `arg`：启动时传入的字符串参数。
- 返回值：创建并等待用户进程完成后返回 `0`。
- 作用：创建 `user_main` 内核线程，并等待用户进程结束。

### `do_exit`

- 函数名：`do_exit`
- 签名：`int do_exit(int error_code);`
- 参数：
  - `error_code`：退出码，返回给父进程。
- 返回值：成功退出时不返回。
- 作用：结束当前进程，保存退出码并让出 CPU。

### `do_yield`

- 函数名：`do_yield`
- 签名：`int do_yield(void);`
- 参数：无。
- 返回值：返回 `0`。
- 作用：设置当前进程的 `need_resched`，请求调度器重新调度。

### `do_kill`

- 函数名：`do_kill`
- 签名：`int do_kill(int pid);`
- 参数：
  - `pid`：要终止的目标进程 pid。
- 返回值：成功返回 `0`；pid 非法或目标不存在返回 `-E_INVAL`。
- 作用：标记目标进程退出，并唤醒目标进程使其执行退出流程。

### `copy_mm`

- 函数名：`copy_mm`
- 签名：`static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);`
- 参数：
  - `clone_flags`：进程创建标志。
  - `proc`：新创建的子进程控制块。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：为新进程创建或共享内存管理结构。

### `dup_mmap`

- 函数名：`dup_mmap`
- 签名：`int dup_mmap(struct mm_struct *to, struct mm_struct *from);`
- 参数：
  - `to`：目标进程的 `mm_struct`。
  - `from`：源进程的 `mm_struct`。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：复制源进程的虚拟内存区域到目标进程。

### `copy_range`

- 函数名：`copy_range`
- 签名：`int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);`
- 参数：
  - `to`：目标页表。
  - `from`：源页表。
  - `start`：复制起始虚拟地址。
  - `end`：复制结束虚拟地址。
  - `share`：是否共享页面的标志。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：复制指定虚拟地址范围内的页面内容并建立目标页表映射。

### `exception_handler`

- 函数名：`exception_handler`
- 签名：`void exception_handler(struct trapframe *tf);`
- 参数：
  - `tf`：当前陷阱帧。
- 返回值：无。
- 作用：处理异常；用户态 `ecall` 时推进 `epc` 并调用 `syscall`。

### `syscall`

- 函数名：`syscall`
- 签名：`void syscall(void);`
- 参数：无。
- 返回值：无；结果写入当前 trapframe 的 `a0`。
- 作用：从当前 trapframe 取出系统调用号和参数，分发给对应的 `sys_*` 函数。

### `sys_exit`

- 函数名：`sys_exit`
- 签名：`static int sys_exit(uint64_t arg[]);`
- 参数：
  - `arg[0]`：退出码。
- 返回值：返回 `do_exit` 的结果；成功退出时不返回。
- 作用：把退出系统调用转交给 `do_exit`。

### `sys_fork`

- 函数名：`sys_fork`
- 签名：`static int sys_fork(uint64_t arg[]);`
- 参数：无。
- 返回值：成功返回子进程 pid；失败返回负错误码。
- 作用：把 fork 系统调用转交给 `do_fork`。

### `sys_wait`

- 函数名：`sys_wait`
- 签名：`static int sys_wait(uint64_t arg[]);`
- 参数：
  - `arg[0]`：要等待的子进程 pid；`0` 表示任意子进程。
  - `arg[1]`：保存退出码的用户指针，可为 `0`。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：把 wait 系统调用转交给 `do_wait`。

### `sys_exec`

- 函数名：`sys_exec`
- 签名：`static int sys_exec(uint64_t arg[]);`
- 参数：
  - `arg[0]`：程序名指针。
  - `arg[1]`：程序名长度。
  - `arg[2]`：ELF 程序镜像指针。
  - `arg[3]`：ELF 镜像大小。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：把 exec 系统调用转交给 `do_execve`。

### `sys_yield`

- 函数名：`sys_yield`
- 签名：`static int sys_yield(uint64_t arg[]);`
- 参数：无。
- 返回值：返回 `do_yield` 的结果。
- 作用：把 yield 系统调用转交给 `do_yield`。

### `sys_kill`

- 函数名：`sys_kill`
- 签名：`static int sys_kill(uint64_t arg[]);`
- 参数：
  - `arg[0]`：目标进程 pid。
- 返回值：成功返回 `0`；失败返回负错误码。
- 作用：把 kill 系统调用转交给 `do_kill`。

### `sys_getpid`

- 函数名：`sys_getpid`
- 签名：`static int sys_getpid(uint64_t arg[]);`
- 参数：无。
- 返回值：当前进程的 pid。
- 作用：返回当前进程的进程号。

### `sys_putc`

- 函数名：`sys_putc`
- 签名：`static int sys_putc(uint64_t arg[]);`
- 参数：
  - `arg[0]`：要输出的字符。
- 返回值：返回 `0`。
- 作用：向控制台输出一个字符。

### `sys_pgdir`

- 函数名：`sys_pgdir`
- 签名：`static int sys_pgdir(uint64_t arg[]);`
- 参数：无。
- 返回值：返回 `0`。
- 作用：打印当前页表信息。

### `kernel_thread`

- 函数名：`kernel_thread`
- 签名：`int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);`
- 参数：
  - `fn`：内核线程入口函数。
  - `arg`：传给入口函数的参数。
  - `clone_flags`：进程创建标志。
- 返回值：成功返回子进程 pid；失败返回负错误码。
- 作用：创建并启动一个内核线程。

### `do_fork`

- 函数名：`do_fork`
- 签名：`int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);`
- 参数：
  - `clone_flags`：进程创建标志。
  - `stack`：子进程使用的栈指针；`0` 表示使用内核栈顶。
  - `tf`：父进程或内核线程的 trapframe。
- 返回值：成功返回子进程 pid；失败返回负错误码。
- 作用：创建子进程，复制或共享地址空间，并把子进程接入调度。

## 交互依赖函数

| 函数 | 签名 | 参数 | 返回值 | 作用 |
|---|---|---|---|---|
| `copy_thread` | `static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf)` | `proc` 子进程；`stack` 栈指针；`tf` trapframe | 无 | 复制 trapframe，设置子进程上下文 |
| `setup_kstack` | `static int setup_kstack(struct proc_struct *proc)` | `proc` 目标进程 | `0` 成功；`-E_NO_MEM` 失败 | 分配内核栈 |
| `put_kstack` | `static void put_kstack(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 释放内核栈 |
| `set_links` | `static void set_links(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 加入进程链表和父子链，增加进程计数 |
| `remove_links` | `static void remove_links(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 从进程链表和父子链移除，减少进程计数 |
| `get_pid` | `static int get_pid(void)` | 无 | 唯一 pid | 分配进程号 |
| `hash_proc` | `static void hash_proc(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 加入 pid 哈希表 |
| `unhash_proc` | `static void unhash_proc(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 从 pid 哈希表移除 |
| `find_proc` | `struct proc_struct *find_proc(int pid)` | `pid` 目标进程号 | 进程指针；找不到返回 `NULL` | 按 pid 查找进程 |
| `wakeup_proc` | `void wakeup_proc(struct proc_struct *proc)` | `proc` 目标进程 | 无 | 把进程置为可运行并清除等待状态 |
| `schedule` | `void schedule(void)` | 无 | 无 | 选择可运行进程并切换 |
| `mm_create` | `struct mm_struct *mm_create(void)` | 无 | `mm_struct` 指针；失败返回 `NULL` | 分配并初始化内存管理结构 |
| `setup_pgdir` | `static int setup_pgdir(struct mm_struct *mm)` | `mm` 目标内存结构 | `0` 成功；`-E_NO_MEM` 失败 | 分配页目录并复制内核页目录 |
| `mm_map` | `int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags, struct vma_struct **vma_store)` | `mm` 内存结构；`addr/len` 区间；`vm_flags` 权限；`vma_store` 输出 | `0` 成功；负错误码失败 | 创建并插入一个 VMA |
| `exit_mmap` | `void exit_mmap(struct mm_struct *mm)` | `mm` 目标内存结构 | 无 | 解除并释放 mm 的映射 |
| `put_pgdir` | `static void put_pgdir(struct mm_struct *mm)` | `mm` 目标内存结构 | 无 | 释放页目录 |
| `mm_destroy` | `void mm_destroy(struct mm_struct *mm)` | `mm` 目标内存结构 | 无 | 释放 VMA 列表和 mm |
| `pgdir_alloc_page` | `struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)` | `pgdir` 页表；`la` 虚拟地址；`perm` 权限 | 页指针；失败返回 `NULL` | 分配页面并建立映射 |
| `page_insert` | `int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)` | `pgdir` 页表；`page` 页面；`la` 虚拟地址；`perm` 权限 | `0` 成功；负错误码失败 | 把页面插入页表并维护引用计数 |
| `get_pte` | `pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)` | `pgdir` 页表；`la` 虚拟地址；`create` 是否创建页表 | PTE 指针；失败返回 `NULL` | 查找或创建页表项 |
| `alloc_page` | `#define alloc_page() alloc_pages(1)` | 无 | 页指针；失败返回 `NULL` | 分配一个物理页 |
| `page2kva` | `static inline void *page2kva(struct Page *page)` | `page` 物理页 | 内核虚拟地址 | 把页结构转换为内核虚拟地址 |
| `pte2page` | `static inline struct Page *pte2page(pte_t pte)` | `pte` 页表项 | 页指针 | 从页表项取得物理页 |
| `lock_mm` | `static inline void lock_mm(struct mm_struct *mm)` | `mm` 目标内存结构 | 无 | 获取 mm 锁 |
| `unlock_mm` | `static inline void unlock_mm(struct mm_struct *mm)` | `mm` 目标内存结构 | 无 | 释放 mm 锁 |
| `mm_count_inc` | `static inline int mm_count_inc(struct mm_struct *mm)` | `mm` 目标内存结构 | 增加后的引用计数 | 增加 mm 引用计数 |
| `mm_count_dec` | `static inline int mm_count_dec(struct mm_struct *mm)` | `mm` 目标内存结构 | 减少后的引用计数 | 减少 mm 引用计数 |
