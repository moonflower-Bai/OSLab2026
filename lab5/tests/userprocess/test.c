#include <defs.h>
#include <assert.h>
#include <console.h>
#include <dtb.h>
#include <elf.h>
#include <error.h>
#include <kmalloc.h>
#include <pmm.h>
#include <proc.h>
#include <riscv.h>
#include <sbi.h>
#include <stdarg.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <vmm.h>

// Include the implementation so the test can exercise the static helpers
// (alloc_proc, load_icode, setup_pgdir, put_pgdir) directly.
#include "../../kern/process/proc.c"

#define USER_ENTRY 0x800000UL
#define USER_DATA 0x900000UL
#define CODE_OFFSET PGSIZE
#define DATA_OFFSET (2 * PGSIZE)
#define DATA_FILESZ 16
#define DATA_MEMSZ 32
#define IMAGE_SIZE (DATA_OFFSET + DATA_FILESZ)

// user_main keeps the default KERNEL_EXECVE(exit) branch in this translation
// unit even though the test never calls it; provide the embedded-image symbols.
unsigned char _binary_obj___user_exit_out_start[] = {0};
unsigned char _binary_obj___user_exit_out_size[sizeof(unsigned char)] = {0};

static unsigned char image[4 * PGSIZE] __attribute__((aligned(PGSIZE)));
static unsigned char test_kstack[KSTACKSIZE] __attribute__((aligned(16)));
static struct proc_struct fake;
static struct trapframe *fake_tf;

// lui a0, 0x12345 ; addi a0, a0, 0x678 ; ecall ; j .
static const unsigned char user_code[] = {
    0x37, 0x55, 0x34, 0x12,
    0x13, 0x05, 0x85, 0x67,
    0x73, 0x00, 0x00, 0x00,
    0x6f, 0x00, 0x00, 0x00,
};

#define CHECK(x)                                                         \
    do                                                                   \
    {                                                                    \
        if (!(x))                                                        \
        {                                                                \
            cprintf("M2 TEST FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            sbi_shutdown();                                              \
            while (1)                                                    \
            {                                                            \
            }                                                            \
        }                                                                \
    } while (0)

void __noreturn __panic(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    cprintf("kernel panic at %s:%d: ", file, line);
    vcprintf(fmt, ap);
    cprintf("\n");
    va_end(ap);
    sbi_shutdown();
    while (1)
    {
    }
}

void __warn(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    cprintf("kernel warning at %s:%d: ", file, line);
    vcprintf(fmt, ap);
    cprintf("\n");
    va_end(ap);
}

static void
build_image(void)
{
    memset(image, 0, sizeof(image));

    struct elfhdr *elf = (struct elfhdr *)image;
    elf->e_magic = ELF_MAGIC;
    elf->e_entry = USER_ENTRY;
    elf->e_phoff = sizeof(struct elfhdr);
    elf->e_phentsize = sizeof(struct proghdr);
    elf->e_phnum = 2;

    struct proghdr *ph = (struct proghdr *)(image + sizeof(struct elfhdr));
    ph[0].p_type = ELF_PT_LOAD;
    ph[0].p_flags = ELF_PF_R | ELF_PF_X;
    ph[0].p_offset = CODE_OFFSET;
    ph[0].p_va = USER_ENTRY;
    ph[0].p_filesz = sizeof(user_code);
    ph[0].p_memsz = sizeof(user_code) + 16;
    ph[0].p_align = PGSIZE;
    memcpy(image + CODE_OFFSET, user_code, sizeof(user_code));

    ph[1].p_type = ELF_PT_LOAD;
    ph[1].p_flags = ELF_PF_R | ELF_PF_W;
    ph[1].p_offset = DATA_OFFSET;
    ph[1].p_va = USER_DATA;
    ph[1].p_filesz = DATA_FILESZ;
    ph[1].p_memsz = DATA_MEMSZ;
    ph[1].p_align = PGSIZE;
    memset(image + DATA_OFFSET, 0xa5, DATA_FILESZ);
}

static void
reset_fake_proc(void)
{
    memset(&fake, 0, sizeof(fake));
    fake.state = PROC_RUNNABLE;
    fake.pid = 100;
    fake.kstack = (uintptr_t)test_kstack;
    fake.tf = fake_tf;
    fake.pgdir = boot_pgdir_pa;
    current = &fake;
}

static void
release_current_mm(void)
{
    struct mm_struct *mm = current->mm;
    if (mm == NULL)
    {
        return;
    }
    lsatp(boot_pgdir_pa);
    asm volatile("sfence.vma" ::: "memory");
    CHECK(mm_count_dec(mm) == 0);
    exit_mmap(mm);
    put_pgdir(mm);
    mm_destroy(mm);
    current->mm = NULL;
    current->pgdir = boot_pgdir_pa;
}

static void
test_alloc_proc(void)
{
    struct proc_struct *p = alloc_proc();
    CHECK(p != NULL);
    CHECK(p->state == PROC_UNINIT && p->pid == -1);
    CHECK(p->mm == NULL && p->tf == NULL);
    CHECK(p->pgdir == boot_pgdir_pa);
    CHECK(p->wait_state == 0 && p->exit_code == 0);
    CHECK(p->cptr == NULL && p->yptr == NULL && p->optr == NULL);
    CHECK(p->list_link.prev == &p->list_link && p->list_link.next == &p->list_link);
    CHECK(p->hash_link.prev == &p->hash_link && p->hash_link.next == &p->hash_link);
    kfree(p);
}

static int
thread_fn(void *arg)
{
    return (int)(uintptr_t)arg;
}

static void
test_kernel_thread_and_wait(void)
{
    proc_init();
    CHECK(idleproc != NULL && idleproc->pid == 0 && idleproc->state == PROC_RUNNABLE);
    CHECK(initproc != NULL && initproc->pid == 1 && initproc->parent == idleproc);
    CHECK(initproc->tf != NULL);
    CHECK(initproc->tf->gpr.s0 == (uintptr_t)init_main);
    CHECK(initproc->tf->epc == (uintptr_t)kernel_thread_entry);

    int pid = kernel_thread(thread_fn, (void *)0x42, 0);
    CHECK(pid == 2);
    struct proc_struct *child = find_proc(pid);
    CHECK(child != NULL && child->parent == current);
    CHECK(child->state == PROC_RUNNABLE);
    CHECK(child->tf->gpr.s0 == (uintptr_t)thread_fn);
    CHECK(child->tf->gpr.s1 == 0x42);
    CHECK(child->tf->gpr.a0 == 0);
    CHECK((uintptr_t)child->tf + sizeof(*child->tf) == child->kstack + KSTACKSIZE);
    CHECK(child->tf->gpr.sp == (uintptr_t)child->tf);
    CHECK(child->tf->epc == (uintptr_t)kernel_thread_entry);
    CHECK((child->tf->status & (SSTATUS_SPP | SSTATUS_SPIE | SSTATUS_SIE)) ==
          (SSTATUS_SPP | SSTATUS_SPIE));
    CHECK(child->context.ra == (uintptr_t)forkret);
    CHECK(child->context.sp == (uintptr_t)child->tf);

    child->state = PROC_ZOMBIE;
    child->exit_code = 7;
    int code = -1;
    CHECK(do_wait(pid, &code) == 0);
    CHECK(code == 7);
    CHECK(find_proc(pid) == NULL);
    CHECK(nr_process == 2);
    CHECK(do_wait(9999, NULL) == -E_BAD_PROC);
    CHECK(do_wait(-1, NULL) == -E_BAD_PROC);
}

static void
test_load_icode_errors(void)
{
    reset_fake_proc();
    current = idleproc; // kernel thread: mm == NULL, tf == NULL

    unsigned char bad[sizeof(struct elfhdr)];
    memset(bad, 0, sizeof(bad));
    CHECK(load_icode(bad, sizeof(bad)) == -E_INVAL_ELF);
    CHECK(current->mm == NULL && current->pgdir == boot_pgdir_pa);
    CHECK(load_icode(NULL, 0) == -E_INVAL_ELF);

    build_image();
    struct proghdr *ph = (struct proghdr *)(image + sizeof(struct elfhdr));
    size_t saved = ph[0].p_memsz;
    ph[0].p_memsz = ph[0].p_filesz - 1;
    CHECK(load_icode(image, IMAGE_SIZE) == -E_INVAL_ELF);
    CHECK(current->mm == NULL && current->pgdir == boot_pgdir_pa);
    ph[0].p_memsz = saved;
}

static void
test_load_icode_success(void)
{
    build_image();
    reset_fake_proc();
    CHECK(load_icode(image, IMAGE_SIZE) == 0);

    struct mm_struct *mm = current->mm;
    CHECK(mm != NULL);
    CHECK(mm_count(mm) == 1);
    CHECK(current->pgdir == PADDR(mm->pgdir));
    CHECK(read_csr(satp) == (0x8000000000000000UL | (current->pgdir >> PGSHIFT)));

    CHECK(fake_tf->epc == USER_ENTRY);
    CHECK(fake_tf->gpr.sp == USTACKTOP);
    CHECK((fake_tf->status & SSTATUS_SPP) == 0);
    CHECK((fake_tf->status & SSTATUS_SPIE) != 0);
    CHECK((fake_tf->status & SSTATUS_SIE) == 0);
    CHECK((fake_tf->status & SSTATUS_SUM) != 0);

    pte_t *pte = get_pte(mm->pgdir, USER_ENTRY, 0);
    CHECK(pte != NULL && (*pte & PTE_V) && (*pte & PTE_U) && (*pte & PTE_R) &&
          (*pte & PTE_X) && !(*pte & PTE_W));
    unsigned char *code = page2kva(pte2page(*pte));
    CHECK(memcmp(code, user_code, sizeof(user_code)) == 0);
    CHECK(code[sizeof(user_code)] == 0);

    pte = get_pte(mm->pgdir, USER_DATA, 0);
    CHECK(pte != NULL && (*pte & PTE_V) && (*pte & PTE_U) && (*pte & PTE_R) &&
          (*pte & PTE_W) && !(*pte & PTE_X));
    unsigned char *data = page2kva(pte2page(*pte));
    CHECK(data[0] == 0xa5 && data[DATA_FILESZ - 1] == 0xa5);
    CHECK(data[DATA_FILESZ] == 0 && data[DATA_MEMSZ - 1] == 0);

    struct vma_struct *vma = find_vma(mm, USER_ENTRY);
    CHECK(vma != NULL && (vma->vm_flags & VM_EXEC) && (vma->vm_flags & VM_READ) &&
          !(vma->vm_flags & VM_WRITE));
    vma = find_vma(mm, USER_DATA);
    CHECK(vma != NULL && (vma->vm_flags & VM_READ) && (vma->vm_flags & VM_WRITE));
    vma = find_vma(mm, USTACKTOP - 1);
    CHECK(vma != NULL && (vma->vm_flags & VM_STACK) && (vma->vm_flags & VM_WRITE));
    CHECK(vma->vm_start == USTACKTOP - USTACKSIZE && vma->vm_end == USTACKTOP);

    for (int i = 1; i <= 4; i++)
    {
        pte = get_pte(mm->pgdir, USTACKTOP - i * PGSIZE, 0);
        CHECK(pte != NULL && (*pte & PTE_V) && (*pte & PTE_U));
    }

    release_current_mm();
}

static void
test_do_execve_and_user_entry(void)
{
    build_image();
    reset_fake_proc();

    const char *first = "m2prog";
    CHECK(do_execve(first, strlen(first), image, IMAGE_SIZE) == 0);
    CHECK(current->mm != NULL && mm_count(current->mm) == 1);
    CHECK(current->pgdir == PADDR(current->mm->pgdir));
    CHECK(strcmp(get_proc_name(current), "m2prog") == 0);
    CHECK(fake_tf->epc == USER_ENTRY && fake_tf->gpr.sp == USTACKTOP);

    int code = 0;
    CHECK(do_wait(9999, &code) == -E_INVAL);

    struct Page *spage = get_page(current->mm->pgdir, USTACKTOP - PGSIZE, NULL);
    CHECK(spage != NULL);
    strcpy((char *)page2kva(spage), "m2user");
    CHECK(do_execve((const char *)(USTACKTOP - PGSIZE), 6, image, IMAGE_SIZE) == 0);
    CHECK(strcmp(get_proc_name(current), "m2user") == 0);
    CHECK(current->pgdir == PADDR(current->mm->pgdir));

    release_current_mm();
    reset_fake_proc();

    cprintf("M2 TEST: entering user mode\n");
    kernel_execve("m2user", image, IMAGE_SIZE);
    CHECK(0);
}

// Runs after the first sret, in S mode, on the user process's kernel stack.
void trap(struct trapframe *tf)
{
    CHECK(tf->cause == CAUSE_USER_ECALL);
    CHECK((tf->status & SSTATUS_SPP) == 0);
    CHECK(tf->epc == USER_ENTRY + 8);
    CHECK(tf->gpr.sp == USTACKTOP);
    CHECK(tf->gpr.a0 == 0x12345678);
    CHECK(read_csr(satp) == (0x8000000000000000UL | (current->pgdir >> PGSHIFT)));
    cprintf("M2 USER MODE PASS\n");
    sbi_shutdown();
    while (1)
    {
    }
}

int kern_init(void) __attribute__((noreturn));
int kern_init(void)
{
    extern char edata[], end[];
    memset(edata, 0, end - edata);

    dtb_init();
    cons_init();
    pmm_init();

    extern void __alltraps(void);
    write_csr(sscratch, 0);
    write_csr(stvec, (uintptr_t)__alltraps);
    set_csr(sstatus, SSTATUS_SUM);

    fake_tf = (struct trapframe *)(test_kstack + KSTACKSIZE - sizeof(struct trapframe));

    cprintf("\nM2 TEST START\n");
    test_alloc_proc();
    test_kernel_thread_and_wait();
    test_load_icode_errors();
    test_load_icode_success();
    test_do_execve_and_user_entry();

    cprintf("M2 TEST FAIL: kernel_execve returned\n");
    sbi_shutdown();
    while (1)
    {
    }
}
