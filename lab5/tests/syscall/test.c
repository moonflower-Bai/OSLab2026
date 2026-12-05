#include <defs.h>
#include <proc.h>
#include <vmm.h>
#include <trap.h>
#include <unistd.h>
#include <error.h>
#include <riscv.h>
#include <string.h>

extern int printf(const char *, ...);
extern void abort(void) __attribute__((noreturn));
extern void syscall(void);
extern void exception_handler(struct trapframe *tf);
static struct proc_struct process;
static struct mm_struct memory;
static struct trapframe frame;
struct proc_struct *current = &process;
static int called, last_value, check_write;
static uintptr_t last_stack;
static struct trapframe *last_tf;
static uintptr_t valid_start = 0x4000, valid_end = 0x9000;
int cprintf(const char *fmt, ...) { (void)fmt; return 0; }
void __panic(const char *file, int line, const char *fmt, ...) { printf("panic %s:%d %s\n", file, line, fmt); abort(); }
int do_exit(int x) { called = SYS_exit; last_value = x; return -11; }
int do_fork(uint32_t f, uintptr_t s, struct trapframe *t) { called=SYS_fork; last_value=f; last_stack=s; last_tf=t; return 23; }
int do_wait(int p, int *out) { called=SYS_wait; last_value=p; last_stack=(uintptr_t)out; return 24; }
int do_execve(const char *name,size_t n,unsigned char *bin,size_t size) { called=SYS_exec; last_stack=(uintptr_t)name; last_value=(int)(n+size); last_tf=(struct trapframe *)bin; return -8; }
int do_yield(void) { called=SYS_yield; return 25; }
int do_kill(int x) { called=SYS_kill; last_value=x; return 26; }
void cputchar(int x) { called=SYS_putc; last_value=x; }
void print_pgdir(void) { called=SYS_pgdir; }
bool user_mem_check(struct mm_struct *mm, uintptr_t start, size_t len, bool write) { check_write=write; return mm == &memory && start >= valid_start && start + len <= valid_end && start + len > start; }
int do_pgfault(struct mm_struct *mm, uint32_t error_code, uintptr_t addr) { (void)mm; (void)error_code; (void)addr; return -E_INVAL; }
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
static int invoke(uintptr_t id, uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4)
{
    memset(&frame,0,sizeof(frame)); process.tf=&frame; frame.gpr.a0=id; frame.gpr.a1=a1; frame.gpr.a2=a2; frame.gpr.a3=a3; frame.gpr.a4=a4; frame.gpr.sp=0x5000; called=0; syscall(); return (int)(intptr_t)frame.gpr.a0;
}
int main(void)
{
    process.pid=42; process.mm=&memory;
    CHECK(invoke(SYS_getpid,0,0,0,0)==42);
    CHECK(invoke(0,0,0,0,0)==-E_INVAL && called==0);
    CHECK(invoke(32,0,0,0,0)==-E_INVAL && called==0);
    CHECK(invoke((uintptr_t)-1,0,0,0,0)==-E_INVAL && called==0);
    CHECK(invoke(SYS_fork,0,0,0,0)==23 && called==SYS_fork && last_value==0 && last_stack==0x5000 && last_tf==&frame);
    CHECK(invoke(SYS_exit,7,0,0,0)==-11 && called==SYS_exit && last_value==7);
    CHECK(invoke(SYS_wait,9,0,0,0)==24 && called==SYS_wait && last_value==9 && last_stack==0);
    CHECK(invoke(SYS_wait,9,0x5000,0,0)==24 && called==SYS_wait && check_write);
    CHECK(invoke(SYS_wait,9,0x9000,0,0)==-E_INVAL && called==0);
    CHECK(invoke(SYS_wait,9,(uintptr_t)-2,0,0)==-E_INVAL && called==0);
    process.mm=NULL; CHECK(invoke(SYS_wait,9,0x5000,0,0)==-E_INVAL && called==0); process.mm=&memory;
    CHECK(invoke(SYS_exec,0x4000,4,0x5000,100)==-8 && called==SYS_exec && last_stack==0x4000 && last_value==104 && (uintptr_t)last_tf==0x5000);
    CHECK(invoke(SYS_exec,0x4000,4,0x8fff,2)==-E_INVAL && called==0);
    CHECK(invoke(SYS_exec,(uintptr_t)-2,8,0x5000,1)==-E_INVAL && called==0);
    CHECK(invoke(SYS_yield,0,0,0,0)==25 && called==SYS_yield);
    CHECK(invoke(SYS_kill,19,0,0,0)==26 && called==SYS_kill && last_value==19);
    CHECK(invoke(SYS_putc,'Z',0,0,0)==0 && called==SYS_putc && last_value=='Z');
    CHECK(invoke(SYS_pgdir,0,0,0,0)==0 && called==SYS_pgdir);
    memset(&frame,0,sizeof(frame)); frame.cause=CAUSE_USER_ECALL; frame.epc=0x1000; frame.gpr.a0=SYS_getpid; process.tf=&frame;
    exception_handler(&frame); CHECK(frame.epc==0x1004 && frame.gpr.a0==42);
    frame.cause=CAUSE_USER_ECALL; frame.status=0; frame.epc=0x1000; frame.gpr.a0=0;
    exception_handler(&frame); CHECK(frame.epc==0x1004 && (int)(intptr_t)frame.gpr.a0==-E_INVAL);
    uint16_t compressed_breakpoint = 1;
    frame.cause=CAUSE_BREAKPOINT; frame.status=SSTATUS_SPP; frame.epc=(uintptr_t)&compressed_breakpoint;
    exception_handler(&frame); CHECK(frame.epc==(uintptr_t)&compressed_breakpoint+2);
    printf("syscall dispatch and user ecall: PASS\n"); return 0;
}
