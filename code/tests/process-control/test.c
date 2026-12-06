#include <defs.h>
#include <proc.h>
#include <vmm.h>
#include <pmm.h>
#include <error.h>
#include <string.h>
extern int printf(const char *, ...);
extern void abort(void) __attribute__((noreturn));
extern int _setjmp(void *) __attribute__((returns_twice));
extern void longjmp(void *, int) __attribute__((noreturn));
static uintptr_t jump_buffer[64];
static int capture_panic, schedule_calls, free_maps, free_roots, free_mm, satp_calls, tlb_calls, wake_calls;
int test_intr_enabled = 1;
uintptr_t boot_pgdir_pa = 0x12345000;
pde_t *boot_pgdir_va;
char bootstack[8192];
static struct Page fake_page;
void test_lsatp(uintptr_t pa) { if (pa != boot_pgdir_pa) abort(); satp_calls++; }
void test_flush_tlb(void) { tlb_calls++; }
void exit_mmap(struct mm_struct *mm) { if (mm->mm_count != 0 || satp_calls == 0 || tlb_calls == 0) abort(); free_maps++; }
void mm_destroy(struct mm_struct *mm) { if (mm->mm_count != 0) abort(); free_mm++; }
struct Page *kva2page(void *p) { (void)p; return &fake_page; }
void free_pages(struct Page *p, size_t n) { if (p != &fake_page || n != 1) abort(); free_roots++; }
void schedule(void) { schedule_calls++; longjmp(jump_buffer, 1); }
void forkrets(struct trapframe *tf) { (void)tf; abort(); }
void wakeup_proc(struct proc_struct *p) { if (p->state != PROC_SLEEPING) abort(); p->state=PROC_RUNNABLE; p->wait_state=0; wake_calls++; }
void __panic(const char *file, int line, const char *fmt, ...) { (void)file; (void)line; (void)fmt; if (capture_panic) longjmp(jump_buffer, 2); abort(); }
#include "../../kern/process/proc.c"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static struct proc_struct idle, init, parent, victim, child1, child2, existing;
static struct mm_struct mm;
static char test_kstack[KSTACKSIZE] __attribute__((aligned(16)));
static void reset_state(void)
{
    memset(&idle,0,sizeof(idle)); memset(&init,0,sizeof(init)); memset(&parent,0,sizeof(parent));
    memset(&victim,0,sizeof(victim)); memset(&child1,0,sizeof(child1)); memset(&child2,0,sizeof(child2));
    memset(&existing,0,sizeof(existing)); memset(&mm,0,sizeof(mm));
    list_init(&proc_list);
    for (int i=0; i<HASH_LIST_SIZE; ++i) list_init(&hash_list[i]);
    idleproc=&idle; initproc=&init; current=&victim; test_intr_enabled=1;
    schedule_calls=free_maps=free_roots=free_mm=satp_calls=tlb_calls=wake_calls=0;
    victim.pid=11; victim.state=PROC_RUNNABLE; victim.parent=&parent; hash_proc(&victim);
}
int main(void)
{
    struct trapframe template_tf;
    memset(&template_tf, 0, sizeof(template_tf));
    reset_state(); victim.kstack=(uintptr_t)test_kstack;
    copy_thread(&victim, 0, &template_tf);
    CHECK(victim.tf->gpr.sp==(uintptr_t)victim.tf && (victim.tf->gpr.sp & 15)==0);
    CHECK(victim.tf->gpr.sp >= victim.kstack && victim.tf->gpr.sp < victim.kstack+KSTACKSIZE);
    copy_thread(&victim, 0x8000, &template_tf); CHECK(victim.tf->gpr.sp==0x8000);
    reset_state(); CHECK(do_yield()==0 && victim.need_resched);
    CHECK(do_kill(-1)==-E_INVAL && do_kill(0)==-E_INVAL);
    victim.state=PROC_SLEEPING; victim.wait_state=WT_CHILD;
    CHECK(do_kill(11)==0 && (victim.flags & PF_EXITING) && victim.state==PROC_RUNNABLE && wake_calls==1 && test_intr_enabled);
    CHECK(do_kill(11)==-E_INVAL && wake_calls==1);
    reset_state(); victim.state=PROC_SLEEPING; victim.wait_state=1;
    CHECK(do_kill(11)==0 && victim.state==PROC_SLEEPING && wake_calls==0);
    reset_state(); victim.state=PROC_ZOMBIE; CHECK(do_kill(11)==-E_INVAL && victim.flags==0);
    reset_state(); init.pid=12; init.state=PROC_RUNNABLE; hash_proc(&init); CHECK(do_kill(12)==-E_INVAL && init.flags==0);
    reset_state(); test_intr_enabled=0; CHECK(do_kill(11)==0 && test_intr_enabled==0);
    reset_state(); parent.state=PROC_SLEEPING; parent.wait_state=WT_CHILD;
    init.state=PROC_SLEEPING; init.wait_state=WT_CHILD; init.cptr=&existing; existing.parent=&init;
    victim.cptr=&child1; child1.parent=&victim; child1.optr=&child2; child1.state=PROC_ZOMBIE;
    child2.parent=&victim; child2.yptr=&child1; child2.state=PROC_RUNNABLE;
    mm.mm_count=1; mm.pgdir=(pde_t *)0x1000; victim.mm=&mm; victim.pgdir=0x2000;
    if (_setjmp(jump_buffer)==0) { do_exit(37); CHECK(0); }
    CHECK(schedule_calls==1 && victim.state==PROC_ZOMBIE && victim.exit_code==37 && victim.mm==NULL && victim.pgdir==boot_pgdir_pa);
    CHECK(mm.mm_count==0 && satp_calls==1 && tlb_calls==1 && free_maps==1 && free_roots==1 && free_mm==1);
    CHECK(parent.state==PROC_RUNNABLE && init.state==PROC_RUNNABLE && wake_calls==2);
    CHECK(victim.cptr==NULL && child1.parent==&init && child2.parent==&init);
    CHECK(init.cptr==&child2 && child2.yptr==NULL && child2.optr==&child1 && child1.yptr==&child2 && child1.optr==&existing && existing.yptr==&child1);
    CHECK(test_intr_enabled);
    reset_state(); mm.mm_count=2; mm.pgdir=(pde_t *)0x1000; victim.mm=&mm;
    if (_setjmp(jump_buffer)==0) { do_exit(-9); CHECK(0); }
    CHECK(mm.mm_count==1 && victim.mm==NULL && free_maps==0 && free_roots==0 && free_mm==0 && victim.exit_code==-9);
    reset_state(); parent.state=PROC_SLEEPING; parent.wait_state=1; test_intr_enabled=0;
    if (_setjmp(jump_buffer)==0) { do_exit(8); CHECK(0); }
    CHECK(victim.state==PROC_ZOMBIE && victim.exit_code==8 && parent.state==PROC_SLEEPING);
    CHECK(wake_calls==0 && satp_calls==0 && free_maps==0 && test_intr_enabled==0);
    reset_state(); capture_panic=1; current=idleproc;
    CHECK(_setjmp(jump_buffer)==0 ? (do_exit(0), 0) : 1);
    current=initproc; CHECK(_setjmp(jump_buffer)==0 ? (do_exit(0), 0) : 1);
    printf("process control and resource lifecycle: PASS\n"); return 0;
}
