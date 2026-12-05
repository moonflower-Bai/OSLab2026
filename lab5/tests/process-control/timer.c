#include <defs.h>
#include <error.h>
#include <proc.h>
#include <trap.h>
#include <riscv.h>
#include <clock.h>
extern int printf(const char *, ...);
extern void abort(void) __attribute__((noreturn));
extern void interrupt_handler(struct trapframe *tf);
static struct proc_struct proc;
struct proc_struct *current = &proc;
volatile size_t ticks;
static int resets;
static int exit_code;
void clock_set_next_event(void) { resets++; }
int cprintf(const char *fmt, ...) { (void)fmt; return 0; }
void syscall(void) { abort(); }
int do_pgfault(struct mm_struct *mm, uint32_t error_code, uintptr_t addr) { (void)mm; (void)error_code; (void)addr; return -E_INVAL; }
void __panic(const char *file, int line, const char *fmt, ...) { abort(); }

void schedule(void)
{
    current->need_resched = 0;
    current->flags |= PF_EXITING;
}

int do_exit(int code)
{
    exit_code = code;
    return 0;
}

int main(void)
{
    struct trapframe tf = {0};
    tf.cause = ((uintptr_t)1 << 63) | IRQ_S_TIMER;
    interrupt_handler(&tf);
    if (ticks != 1 || resets != 1 || !proc.need_resched) return 1;
    current = NULL;
    interrupt_handler(&tf);
    if (ticks != 2 || resets != 2) return 1;

    current = &proc;
    trap(&tf);
    if (ticks != 3 || resets != 3 || proc.need_resched || exit_code != -E_KILLED) return 1;
    printf("timer rescheduling and kill on return to userspace: PASS\n");
    return 0;
}
