#include <defs.h>
#include <assert.h>
#include <console.h>
#include <dtb.h>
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

#define TEST_VA 0x40000000UL
#define TEST_EMPTY_VA 0x60000000UL
#define TEST_PAGES 3

static struct Page *src_pages[2];

/* The init thread is created by proc_init but never runs in this test. */
unsigned char _binary_obj___user_exit_out_start[] = {0};
unsigned char _binary_obj___user_exit_out_size[] = {0};

#define CHECK(x)                                                         \
    do                                                                   \
    {                                                                    \
        if (!(x))                                                        \
        {                                                                \
            cprintf("M3 TEST FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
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

void forkrets(struct trapframe *tf)
{
    (void)tf;
    CHECK(0);
}

void __trapret(void)
{
    CHECK(0);
}

static int
setup_test_pgdir(struct mm_struct *mm)
{
    struct Page *page = alloc_page();
    if (page == NULL)
    {
        return -E_NO_MEM;
    }
    mm->pgdir = page2kva(page);
    memcpy(mm->pgdir, boot_pgdir_va, PGSIZE);
    return 0;
}

static void
free_test_pgdir(struct mm_struct *mm)
{
    if (mm->pgdir != NULL)
    {
        free_page(kva2page(mm->pgdir));
        mm->pgdir = NULL;
    }
}

static void
destroy_test_mm(struct mm_struct *mm)
{
    CHECK(mm_count(mm) == 0);
    exit_mmap(mm);
    free_test_pgdir(mm);
    mm_destroy(mm);
}

static struct mm_struct *
build_source_mm(void)
{
    struct mm_struct *mm = mm_create();
    CHECK(mm != NULL);
    CHECK(setup_test_pgdir(mm) == 0);
    CHECK(mm_map(mm, TEST_VA, TEST_PAGES * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    CHECK(mm_map(mm, TEST_EMPTY_VA, PGSIZE, VM_READ, NULL) == 0);

    src_pages[0] = pgdir_alloc_page(mm->pgdir, TEST_VA, PTE_U | PTE_R | PTE_W);
    src_pages[1] = pgdir_alloc_page(mm->pgdir, TEST_VA + PGSIZE, PTE_U | PTE_R);
    CHECK(src_pages[0] != NULL && src_pages[1] != NULL);

    memset(page2kva(src_pages[0]), 0x11, PGSIZE);
    memset(page2kva(src_pages[1]), 0x22, PGSIZE);
    return mm;
}

static void
check_vmas(struct mm_struct *to, struct mm_struct *from)
{
    list_entry_t *fl = list_next(&(from->mmap_list));
    list_entry_t *tl = list_next(&(to->mmap_list));
    while (fl != &(from->mmap_list) && tl != &(to->mmap_list))
    {
        struct vma_struct *fv = le2vma(fl, list_link);
        struct vma_struct *tv = le2vma(tl, list_link);
        CHECK(fv->vm_start == tv->vm_start);
        CHECK(fv->vm_end == tv->vm_end);
        CHECK(fv->vm_flags == tv->vm_flags);
        fl = list_next(fl);
        tl = list_next(tl);
    }
    CHECK(fl == &(from->mmap_list));
    CHECK(tl == &(to->mmap_list));
}

static void
check_mapping(struct mm_struct *to, struct mm_struct *from, uintptr_t va, bool expect_cow)
{
    pte_t *spte = get_pte(from->pgdir, va, 0);
    pte_t *tpte = get_pte(to->pgdir, va, 0);
    CHECK(spte != NULL && tpte != NULL);
    CHECK((*spte & PTE_V) && (*tpte & PTE_V));
    CHECK((*tpte & (PTE_USER | PTE_COW)) == (*spte & (PTE_USER | PTE_COW)));
    CHECK((*spte & PTE_W) == 0 && (*tpte & PTE_W) == 0);
    if (expect_cow)
    {
        CHECK((*spte & PTE_COW) != 0 && (*tpte & PTE_COW) != 0);
    }
    else
    {
        CHECK((*spte & PTE_COW) == 0 && (*tpte & PTE_COW) == 0);
    }

    struct Page *spage = pte2page(*spte);
    struct Page *tpage = pte2page(*tpte);
    CHECK(spage == tpage);
    CHECK(page_ref(spage) >= 2);
}

static void
check_copied_mm(struct mm_struct *to, struct mm_struct *from)
{
    CHECK(to != from);
    CHECK(to->map_count == from->map_count);
    check_vmas(to, from);
    check_mapping(to, from, TEST_VA, 1);
    check_mapping(to, from, TEST_VA + PGSIZE, 0);
    CHECK(get_page(to->pgdir, TEST_VA + 2 * PGSIZE, NULL) == NULL);
    CHECK(get_page(to->pgdir, TEST_EMPTY_VA, NULL) == NULL);
}

static struct proc_struct *
make_fake_user_proc(struct mm_struct *mm, struct trapframe *tf)
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));
    CHECK(proc != NULL);
    memset(proc, 0, sizeof(*proc));
    proc->state = PROC_RUNNABLE;
    proc->pid = 42;
    proc->parent = idleproc;
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    proc->tf = tf;
    return proc;
}

static void
check_fork_child(struct proc_struct *child, struct mm_struct *parent_mm, struct trapframe *tf)
{
    CHECK(child != NULL);
    CHECK(child->parent == current);
    CHECK(child->mm != NULL && child->mm != parent_mm);
    CHECK(child->pgdir == PADDR(child->mm->pgdir));
    CHECK(mm_count(child->mm) == 1);
    CHECK(child->tf->gpr.a0 == 0);
    CHECK(child->tf->gpr.sp == tf->gpr.sp);
    CHECK(child->tf->epc == tf->epc);
    check_copied_mm(child->mm, parent_mm);
}

int kern_init(void) __attribute__((noreturn));
int kern_init(void)
{
    extern char edata[], end[];
    memset(edata, 0, end - edata);

    dtb_init();
    cons_init();
    pmm_init();

    cprintf("\nM3 TEST START\n");
    struct mm_struct *from = build_source_mm();
    struct mm_struct *to = mm_create();
    CHECK(to != NULL);
    CHECK(setup_test_pgdir(to) == 0);
    CHECK(dup_mmap(to, from) == 0);
    CHECK(mm_count(to) == 0);
    check_copied_mm(to, from);

    struct Page *spage = get_page(from->pgdir, TEST_VA, NULL);
    struct Page *tpage = get_page(to->pgdir, TEST_VA, NULL);
    CHECK(spage != NULL && tpage != NULL && spage == tpage);
    CHECK(page_ref(spage) == 2);
    CHECK(do_pgfault(to, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    tpage = get_page(to->pgdir, TEST_VA, NULL);
    CHECK(tpage != NULL && tpage != spage);
    CHECK(page_ref(spage) == 1 && page_ref(tpage) == 1);
    memset(page2kva(tpage), 0x5a, 16);
    CHECK(((unsigned char *)page2kva(spage))[0] == 0x11);
    CHECK(do_pgfault(from, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(get_page(from->pgdir, TEST_VA, NULL) == spage);
    destroy_test_mm(to);

    proc_init();
    CHECK(initproc != NULL);
    CHECK(initproc->mm == NULL);
    CHECK(initproc->pgdir == boot_pgdir_pa);

    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.status = SSTATUS_SPIE;
    tf.epc = TEST_VA;
    tf.gpr.sp = 0x7ffff000;
    tf.gpr.a0 = 0x1234;

    struct proc_struct *fake = make_fake_user_proc(from, &tf);
    current = fake;

    int child_pid = do_fork(0, tf.gpr.sp, &tf);
    CHECK(child_pid > 0);
    struct proc_struct *child = find_proc(child_pid);
    check_fork_child(child, from, &tf);

    int shared_pid = do_fork(CLONE_VM, 0, &tf);
    CHECK(shared_pid > 0);
    struct proc_struct *shared = find_proc(shared_pid);
    CHECK(shared != NULL);
    CHECK(shared->mm == from);
    CHECK(shared->pgdir == fake->pgdir);
    CHECK(mm_count(from) == 1);

    cprintf("M3 TEST PASS\n");
    sbi_shutdown();
    while (1)
    {
    }
}
