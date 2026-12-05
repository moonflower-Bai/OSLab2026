#include <defs.h>
#include <assert.h>
#include <clock.h>
#include <console.h>
#include <dtb.h>
#include <elf.h>
#include <error.h>
#include <kmalloc.h>
#include <mmu.h>
#include <pmm.h>
#include <proc.h>
#include <riscv.h>
#include <sbi.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <trap.h>
#include <unistd.h>
#include <vmm.h>

#define TEST_VA 0x40000000UL
#define TEST_RO_VA 0x40010000UL
#define TEST_HOLE_VA 0x40020000UL
#define TEST_STACK_TOP 0x7ff00000UL
#define TEST_STACK_SIZE (4 * PGSIZE)

#define HW_USER_ENTRY 0x00800000UL
#define HW_USER_DATA 0x00801000UL
#define HW_USER_RO 0x00802000UL
#define HW_ELF_SIZE 0x4000

unsigned char _binary_obj___user_exit_out_start[] = {0};
unsigned char _binary_obj___user_exit_out_size[] = {0};

#define CHECK(x)                                                         \
    do                                                                   \
    {                                                                    \
        if (!(x))                                                        \
        {                                                                \
            cprintf("COW TEST FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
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
destroy_mm_direct(struct mm_struct *mm)
{
    CHECK(mm != NULL && mm_count(mm) == 0);
    exit_mmap(mm);
    free_page(kva2page(mm->pgdir));
    mm->pgdir = NULL;
    mm_destroy(mm);
}

static void
reap_child_direct(struct proc_struct *child)
{
    CHECK(child != NULL);
    if (child->mm != NULL)
    {
        struct mm_struct *mm = child->mm;
        child->mm = NULL;
        child->pgdir = boot_pgdir_pa;
        if (mm_count_dec(mm) == 0)
        {
            destroy_mm_direct(mm);
        }
    }
    child->state = PROC_ZOMBIE;
    child->exit_code = 0;
    CHECK(do_wait(child->pid, NULL) == 0);
}

static void
assert_mm_invariants(struct mm_struct *mm, bool private_mm)
{
    list_entry_t *list = &(mm->mmap_list), *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *vma = le2vma(le, list_link);
        for (uintptr_t va = vma->vm_start; va < vma->vm_end; va += PGSIZE)
        {
            pte_t *ptep = get_pte(mm->pgdir, va, 0);
            if (ptep == NULL || !(*ptep & PTE_V))
            {
                continue;
            }
            pte_t pte = *ptep;
            CHECK(!((pte & PTE_W) && (pte & PTE_COW)));
            if ((pte & PTE_U) && (pte & PTE_W) && private_mm)
            {
                CHECK(page_ref(pte2page(pte)) == 1);
            }
        }
    }
}

static struct mm_struct *
make_basic_mm(unsigned char fill0, unsigned char fill1, unsigned char fill_ro)
{
    struct mm_struct *mm = mm_create();
    CHECK(mm != NULL);
    CHECK(setup_test_pgdir(mm) == 0);

    CHECK(mm_map(mm, TEST_VA, 3 * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    CHECK(mm_map(mm, TEST_RO_VA, PGSIZE, VM_READ, NULL) == 0);
    CHECK(mm_map(mm, TEST_HOLE_VA, PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    CHECK(mm_map(mm, TEST_STACK_TOP - TEST_STACK_SIZE, TEST_STACK_SIZE,
                 VM_READ | VM_WRITE | VM_STACK, NULL) == 0);

    struct Page *p0 = pgdir_alloc_page(mm->pgdir, TEST_VA, PTE_U | PTE_R | PTE_W);
    struct Page *p1 = pgdir_alloc_page(mm->pgdir, TEST_VA + PGSIZE, PTE_U | PTE_R);
    struct Page *pro = pgdir_alloc_page(mm->pgdir, TEST_RO_VA, PTE_U | PTE_R);
    struct Page *pstack = pgdir_alloc_page(mm->pgdir, TEST_STACK_TOP - PGSIZE, PTE_USER);
    CHECK(p0 != NULL && p1 != NULL && pro != NULL && pstack != NULL);

    memset(page2kva(p0), fill0, PGSIZE);
    memset(page2kva(p1), fill1, PGSIZE);
    memset(page2kva(pro), fill_ro, PGSIZE);
    memset(page2kva(pstack), 0xee, PGSIZE);
    return mm;
}

/* ---------- Test 1: Pre-write sharing, parent-first write, child in-place restore ---------- */
static void
test_cow_share_and_parent_first_write(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *parent_mm = make_basic_mm(0x11, 0x22, 0x33);
    struct Page *orig_page = get_page(parent_mm->pgdir, TEST_VA, NULL);
    ppn_t orig_ppn = page2ppn(orig_page);
    CHECK(page_ref(orig_page) == 1);

    struct mm_struct *child_mm = mm_create();
    CHECK(child_mm != NULL && setup_test_pgdir(child_mm) == 0);
    CHECK(dup_mmap(child_mm, parent_mm) == 0);

    pte_t *ppte = get_pte(parent_mm->pgdir, TEST_VA, 0);
    pte_t *cpte = get_pte(child_mm->pgdir, TEST_VA, 0);
    CHECK(ppte != NULL && cpte != NULL);
    CHECK(page2ppn(pte2page(*ppte)) == orig_ppn);
    CHECK(page2ppn(pte2page(*cpte)) == orig_ppn);
    CHECK((*ppte & PTE_W) == 0 && (*ppte & PTE_COW) != 0);
    CHECK((*cpte & PTE_W) == 0 && (*cpte & PTE_COW) != 0);
    CHECK(page_ref(orig_page) == 2);
    assert_mm_invariants(parent_mm, 1);
    assert_mm_invariants(child_mm, 1);

    // Parent writes first -> allocates private copy, child remains untouched on orig_ppn.
    CHECK(do_pgfault(parent_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + 128) == 0);
    ppte = get_pte(parent_mm->pgdir, TEST_VA, 0);
    cpte = get_pte(child_mm->pgdir, TEST_VA, 0);
    CHECK((*ppte & PTE_W) != 0 && (*ppte & PTE_COW) == 0);
    CHECK((*cpte & PTE_W) == 0 && (*cpte & PTE_COW) != 0);
    struct Page *pnew = pte2page(*ppte);
    CHECK(page2ppn(pnew) != orig_ppn);
    CHECK(page_ref(pnew) == 1 && page_ref(orig_page) == 1);
    CHECK(memcmp(page2kva(pnew), page2kva(orig_page), PGSIZE) == 0);
    memset(page2kva(pnew), 0xaa, 64);
    CHECK(((unsigned char *)page2kva(orig_page))[0] == 0x11);
    CHECK(((unsigned char *)page2kva(orig_page))[63] == 0x11);

    // Child now writes -> sole owner (ref == 1), recovers write permission in place.
    size_t free_before = nr_free_pages();
    CHECK(do_pgfault(child_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + 256) == 0);
    CHECK(nr_free_pages() == free_before);
    cpte = get_pte(child_mm->pgdir, TEST_VA, 0);
    CHECK((*cpte & PTE_W) != 0 && (*cpte & PTE_COW) == 0);
    CHECK(page2ppn(pte2page(*cpte)) == orig_ppn);
    CHECK(page_ref(orig_page) == 1);
    memset(page2kva(orig_page), 0xbb, 64);
    CHECK(((unsigned char *)page2kva(pnew))[0] == 0xaa);

    assert_mm_invariants(parent_mm, 1);
    assert_mm_invariants(child_mm, 1);
    destroy_mm_direct(child_mm);
    destroy_mm_direct(parent_mm);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 1] pre-write share + parent-first write + child in-place restore: PASS\n");
}

/* ---------- Test 2: Child-first write and parent exclusive in-place restore ---------- */
static void
test_cow_child_first_write(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *parent_mm = make_basic_mm(0x42, 0x24, 0x36);
    struct Page *orig_page = get_page(parent_mm->pgdir, TEST_VA, NULL);
    ppn_t orig_ppn = page2ppn(orig_page);

    struct mm_struct *child_mm = mm_create();
    CHECK(child_mm != NULL && setup_test_pgdir(child_mm) == 0);
    CHECK(dup_mmap(child_mm, parent_mm) == 0);
    CHECK(page_ref(orig_page) == 2);

    // Child writes first -> splits.
    CHECK(do_pgfault(child_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + 8) == 0);
    struct Page *cpage = get_page(child_mm->pgdir, TEST_VA, NULL);
    CHECK(cpage != NULL && page2ppn(cpage) != orig_ppn);
    CHECK(page_ref(cpage) == 1 && page_ref(orig_page) == 1);
    memset(page2kva(cpage), 0xcd, 32);
    CHECK(((unsigned char *)page2kva(orig_page))[0] == 0x42);

    // Parent writes second -> ref == 1, restores in place with same PPN and 0 allocation.
    size_t free_before = nr_free_pages();
    CHECK(do_pgfault(parent_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + 8) == 0);
    CHECK(nr_free_pages() == free_before);
    pte_t *ppte = get_pte(parent_mm->pgdir, TEST_VA, 0);
    CHECK(ppte != NULL && (*ppte & PTE_W) != 0 && (*ppte & PTE_COW) == 0);
    CHECK(page2ppn(pte2page(*ppte)) == orig_ppn);
    CHECK(((unsigned char *)page2kva(orig_page))[0] == 0x42);

    destroy_mm_direct(child_mm);
    destroy_mm_direct(parent_mm);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 2] child-first write + parent exclusive in-place restore: PASS\n");
}

/* ---------- Test 3: Repeated fork (4-way sharing -> progressive split -> in-place) ---------- */
static void
test_cow_repeated_fork(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *m0 = make_basic_mm(0x77, 0x88, 0x99);
    struct Page *orig_page = get_page(m0->pgdir, TEST_VA, NULL);
    ppn_t orig_ppn = page2ppn(orig_page);

    struct mm_struct *m1 = mm_create();
    struct mm_struct *m2 = mm_create();
    struct mm_struct *m3 = mm_create();
    CHECK(m1 && m2 && m3);
    CHECK(setup_test_pgdir(m1) == 0 && setup_test_pgdir(m2) == 0 && setup_test_pgdir(m3) == 0);

    CHECK(dup_mmap(m1, m0) == 0); // ref 1 -> 2
    CHECK(page_ref(orig_page) == 2);
    CHECK(dup_mmap(m2, m0) == 0); // ref 2 -> 3 (fork already-COW parent)
    CHECK(page_ref(orig_page) == 3);
    CHECK(dup_mmap(m3, m1) == 0); // ref 3 -> 4 (fork already-COW child)
    CHECK(page_ref(orig_page) == 4);

    // m1 writes: 4 -> 3
    CHECK(do_pgfault(m1, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(page_ref(orig_page) == 3);
    struct Page *p1 = get_page(m1->pgdir, TEST_VA, NULL);
    CHECK(page2ppn(p1) != orig_ppn);
    ((unsigned char *)page2kva(p1))[0] = 0x11;

    // m2 writes: 3 -> 2
    CHECK(do_pgfault(m2, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(page_ref(orig_page) == 2);
    struct Page *p2 = get_page(m2->pgdir, TEST_VA, NULL);
    CHECK(page2ppn(p2) != orig_ppn && page2ppn(p2) != page2ppn(p1));
    ((unsigned char *)page2kva(p2))[0] = 0x22;

    // m0 writes: 2 -> 1
    CHECK(do_pgfault(m0, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(page_ref(orig_page) == 1);
    struct Page *p0 = get_page(m0->pgdir, TEST_VA, NULL);
    CHECK(page2ppn(p0) != orig_ppn);
    ((unsigned char *)page2kva(p0))[0] = 0x33;

    // m3 is sole remaining owner: ref == 1 -> in-place restore with exact orig_ppn.
    size_t free_before = nr_free_pages();
    CHECK(do_pgfault(m3, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(nr_free_pages() == free_before);
    CHECK(page2ppn(get_page(m3->pgdir, TEST_VA, NULL)) == orig_ppn);
    CHECK(((unsigned char *)page2kva(orig_page))[0] == 0x77);
    CHECK(((unsigned char *)page2kva(p1))[0] == 0x11);
    CHECK(((unsigned char *)page2kva(p2))[0] == 0x22);
    CHECK(((unsigned char *)page2kva(p0))[0] == 0x33);

    destroy_mm_direct(m3);
    destroy_mm_direct(m2);
    destroy_mm_direct(m1);
    destroy_mm_direct(m0);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 3] repeated fork multi-generation sharing & recovery: PASS\n");
}

/* ---------- Test 4: True RO pages, unmapped pages, guard page, CLONE_VM ---------- */
static void
test_cow_ro_unmapped_and_clone_vm(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *parent_mm = make_basic_mm(0x51, 0x52, 0x53);
    mm_count_inc(parent_mm);

    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.status = SSTATUS_SPIE;
    tf.epc = TEST_VA;
    tf.gpr.sp = TEST_STACK_TOP - 16;

    struct proc_struct *saved_current = current;
    struct proc_struct *fake = kmalloc(sizeof(*fake));
    CHECK(fake != NULL);
    memset(fake, 0, sizeof(*fake));
    fake->state = PROC_RUNNABLE;
    fake->pid = 100;
    fake->parent = idleproc;
    fake->mm = parent_mm;
    fake->pgdir = PADDR(parent_mm->pgdir);
    fake->tf = &tf;
    current = fake;

    // 4a. CLONE_VM preserves shared mm, keeps PTE_W, does NOT set PTE_COW or bump page_ref.
    int tid = do_fork(CLONE_VM, 0, &tf);
    CHECK(tid > 0);
    struct proc_struct *thread = find_proc(tid);
    CHECK(thread != NULL && thread->mm == parent_mm && thread->pgdir == fake->pgdir);
    CHECK(mm_count(parent_mm) == 2);
    pte_t *ppte = get_pte(parent_mm->pgdir, TEST_VA, 0);
    CHECK(ppte != NULL && (*ppte & PTE_W) != 0 && (*ppte & PTE_COW) == 0);
    CHECK(page_ref(pte2page(*ppte)) == 1);

    // 4b. Normal fork creates COW child; true RO pages keep !PTE_W and !PTE_COW.
    int cid = do_fork(0, tf.gpr.sp, &tf);
    CHECK(cid > 0);
    struct proc_struct *child = find_proc(cid);
    CHECK(child != NULL && child->mm != parent_mm && mm_count(child->mm) == 1);

    struct Page *ro_vma_page = get_page(child->mm->pgdir, TEST_RO_VA, NULL);
    struct Page *ro_pte_page = get_page(child->mm->pgdir, TEST_VA + PGSIZE, NULL);
    CHECK(ro_vma_page != NULL && ro_pte_page != NULL);
    CHECK(page_ref(ro_vma_page) == 2 && page_ref(ro_pte_page) == 2);

    // Reject writes to true RO VMA page and explicit RO PTE inside writable VMA.
    unsigned char buf[16];
    memset(buf, 0xfe, sizeof(buf));
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, TEST_RO_VA) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + PGSIZE) == -E_INVAL);
    CHECK(copy_to_user(child->mm, (void *)TEST_RO_VA, buf, sizeof(buf)) == 0);
    CHECK(copy_to_user(child->mm, (void *)(TEST_VA + PGSIZE), buf, sizeof(buf)) == 0);
    CHECK(((unsigned char *)page2kva(ro_vma_page))[0] == 0x53);
    CHECK(((unsigned char *)page2kva(ro_pte_page))[0] == 0x52);

    // Reject non-store faults on COW page.
    CHECK(do_pgfault(child->mm, CAUSE_LOAD_PAGE_FAULT, TEST_VA) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_FETCH_PAGE_FAULT, TEST_VA) == -E_INVAL);

    // Reject unmapped holes, stack guard page, unmapped address, and kernel address.
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, TEST_VA + 2 * PGSIZE) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, TEST_HOLE_VA) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, TEST_STACK_TOP - TEST_STACK_SIZE) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, 0x50000000UL) == -E_INVAL);
    CHECK(do_pgfault(child->mm, CAUSE_STORE_PAGE_FAULT, KERNBASE) == -E_INVAL);
    CHECK(copy_to_user(child->mm, (void *)TEST_HOLE_VA, buf, sizeof(buf)) == 0);
    CHECK(copy_to_user(child->mm, (void *)KERNBASE, buf, sizeof(buf)) == 0);

    reap_child_direct(child);
    reap_child_direct(thread);
    CHECK(mm_count(parent_mm) == 1);
    current = saved_current;
    CHECK(mm_count_dec(parent_mm) == 0);
    destroy_mm_direct(parent_mm);
    kfree(fake);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 4] true RO, unmapped, guard page, and CLONE_VM semantics: PASS\n");
}

/* ---------- Test 5: Cross-page copy_to_user and do_wait on COW stack ---------- */
static void
test_cow_cross_page_copy_to_user_and_do_wait(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *parent_mm = mm_create();
    CHECK(parent_mm != NULL && setup_test_pgdir(parent_mm) == 0);
    CHECK(mm_map(parent_mm, TEST_VA, 5 * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);

    struct Page *pages3[3];
    ppn_t orig_ppns[3];
    for (int i = 0; i < 3; i++)
    {
        pages3[i] = pgdir_alloc_page(parent_mm->pgdir, TEST_VA + i * PGSIZE,
                                     PTE_U | PTE_R | PTE_W);
        CHECK(pages3[i] != NULL);
        orig_ppns[i] = page2ppn(pages3[i]);
        memset(page2kva(pages3[i]), (unsigned char)(0x30 + i), PGSIZE);
    }
    // Page 3 is writable COW, page 4 is explicit RO (for partial-failure atomicity test).
    struct Page *p3 = pgdir_alloc_page(parent_mm->pgdir, TEST_VA + 3 * PGSIZE,
                                       PTE_U | PTE_R | PTE_W);
    struct Page *p4_ro = pgdir_alloc_page(parent_mm->pgdir, TEST_VA + 4 * PGSIZE,
                                          PTE_U | PTE_R);
    CHECK(p3 != NULL && p4_ro != NULL);
    memset(page2kva(p3), 0x66, PGSIZE);
    memset(page2kva(p4_ro), 0x77, PGSIZE);

    struct mm_struct *child_mm = mm_create();
    CHECK(child_mm != NULL && setup_test_pgdir(child_mm) == 0);
    CHECK(dup_mmap(child_mm, parent_mm) == 0);
    for (int i = 0; i < 3; i++)
    {
        CHECK(page_ref(pages3[i]) == 2);
    }

    // 5a. Cross-page copy_to_user spanning pages 0, 1, 2 (PGSIZE + 64 bytes).
    static unsigned char payload[PGSIZE + 64];
    for (size_t i = 0; i < sizeof(payload); i++)
    {
        payload[i] = (unsigned char)((i * 7 + 3) & 0xff);
    }
    uintptr_t dst = TEST_VA + PGSIZE - 32;
    CHECK(copy_to_user(child_mm, (void *)dst, payload, sizeof(payload)) == 1);

    for (int i = 0; i < 3; i++)
    {
        struct Page *cp = get_page(child_mm->pgdir, TEST_VA + i * PGSIZE, NULL);
        CHECK(cp != NULL && page2ppn(cp) != orig_ppns[i]);
        CHECK(page_ref(cp) == 1 && page_ref(pages3[i]) == 1);
        // Verify parent still has 100% original bytes.
        unsigned char *pkva = page2kva(pages3[i]);
        for (size_t j = 0; j < PGSIZE; j++)
        {
            CHECK(pkva[j] == (unsigned char)(0x30 + i));
        }
    }
    // Verify child received exact cross-page payload.
    unsigned char *c0 = page2kva(get_page(child_mm->pgdir, TEST_VA, NULL));
    unsigned char *c1 = page2kva(get_page(child_mm->pgdir, TEST_VA + PGSIZE, NULL));
    unsigned char *c2 = page2kva(get_page(child_mm->pgdir, TEST_VA + 2 * PGSIZE, NULL));
    CHECK(memcmp(c0 + PGSIZE - 32, payload, 32) == 0);
    CHECK(memcmp(c1, payload + 32, PGSIZE) == 0);
    CHECK(memcmp(c2, payload + 32 + PGSIZE, 32) == 0);

    // 5b. Cross-page partial failure (page 3 COW-writable, page 4 true RO) must write 0 bytes.
    unsigned char bad_payload[64];
    memset(bad_payload, 0xde, sizeof(bad_payload));
    uintptr_t partial_dst = TEST_VA + 4 * PGSIZE - 32;
    CHECK(copy_to_user(child_mm, (void *)partial_dst, bad_payload, sizeof(bad_payload)) == 0);
    unsigned char *c3 = page2kva(get_page(child_mm->pgdir, TEST_VA + 3 * PGSIZE, NULL));
    CHECK(c3[PGSIZE - 32] == 0x66 && c3[PGSIZE - 1] == 0x66);
    CHECK(((unsigned char *)page2kva(p3))[PGSIZE - 1] == 0x66);
    CHECK(((unsigned char *)page2kva(p4_ro))[0] == 0x77);

    // 5c. do_wait() writing exit_code into a COW-shared user stack page.
    struct mm_struct *wait_parent_mm = make_basic_mm(0x10, 0x20, 0x30);
    mm_count_inc(wait_parent_mm);
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.status = SSTATUS_SPIE;
    tf.epc = TEST_VA;
    tf.gpr.sp = TEST_STACK_TOP - 64;

    struct proc_struct *saved_current = current;
    struct proc_struct *wait_parent = kmalloc(sizeof(*wait_parent));
    CHECK(wait_parent != NULL);
    memset(wait_parent, 0, sizeof(*wait_parent));
    wait_parent->state = PROC_RUNNABLE;
    wait_parent->pid = 101;
    wait_parent->parent = idleproc;
    wait_parent->mm = wait_parent_mm;
    wait_parent->pgdir = PADDR(wait_parent_mm->pgdir);
    wait_parent->tf = &tf;
    current = wait_parent;

    int sib_pid = do_fork(0, tf.gpr.sp, &tf);
    int zom_pid = do_fork(0, tf.gpr.sp, &tf);
    CHECK(sib_pid > 0 && zom_pid > 0);
    struct proc_struct *sib = find_proc(sib_pid);
    struct proc_struct *zom = find_proc(zom_pid);
    CHECK(sib != NULL && zom != NULL);

    struct Page *orig_stack_page = get_page(wait_parent_mm->pgdir, TEST_STACK_TOP - PGSIZE, NULL);
    ppn_t orig_stack_ppn = page2ppn(orig_stack_page);
    CHECK(page_ref(orig_stack_page) == 3);

    // Release zombie's mm (as do_exit would) and mark zombie.
    struct mm_struct *zmm = zom->mm;
    zom->mm = NULL;
    zom->pgdir = boot_pgdir_pa;
    CHECK(mm_count_dec(zmm) == 0);
    destroy_mm_direct(zmm);
    zom->state = PROC_ZOMBIE;
    zom->exit_code = -0x10384;
    CHECK(page_ref(orig_stack_page) == 2);

    uintptr_t code_va = TEST_STACK_TOP - 16;
    CHECK(do_wait(zom_pid, (int *)code_va) == 0);
    struct Page *pstack_after = get_page(wait_parent_mm->pgdir, TEST_STACK_TOP - PGSIZE, NULL);
    CHECK(pstack_after != NULL && page2ppn(pstack_after) != orig_stack_ppn);
    CHECK(*(int *)((unsigned char *)page2kva(pstack_after) + (PGSIZE - 16)) == -0x10384);
    // Sibling's stack page must remain untouched on orig_stack_ppn.
    struct Page *sstack = get_page(sib->mm->pgdir, TEST_STACK_TOP - PGSIZE, NULL);
    CHECK(sstack != NULL && page2ppn(sstack) == orig_stack_ppn && page_ref(sstack) == 1);
    CHECK(((unsigned char *)page2kva(sstack))[PGSIZE - 16] == 0xee);

    reap_child_direct(sib);
    current = saved_current;
    CHECK(mm_count_dec(wait_parent_mm) == 0);
    destroy_mm_direct(wait_parent_mm);
    kfree(wait_parent);
    destroy_mm_direct(child_mm);
    destroy_mm_direct(parent_mm);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 5] cross-page copy_to_user, partial-failure atomicity & do_wait COW stack: PASS\n");
}

/* ---------- Test 6: OOM in do_pgfault, copy_to_user, in-place restore, and fork rollback ---------- */
static void
drain_free_pages(list_entry_t *stash, size_t leave_free)
{
    list_init(stash);
    while (nr_free_pages() > leave_free)
    {
        struct Page *p = alloc_page();
        CHECK(p != NULL);
        list_add(stash, &(p->page_link));
    }
}

static void
restore_free_pages(list_entry_t *stash)
{
    while (!list_empty(stash))
    {
        list_entry_t *le = list_next(stash);
        list_del(le);
        struct Page *p = le2page(le, page_link);
        free_page(p);
    }
}

static void
test_cow_oom_and_fork_failure(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *parent_mm = make_basic_mm(0x91, 0x92, 0x93);
    struct mm_struct *child_mm = mm_create();
    CHECK(child_mm != NULL && setup_test_pgdir(child_mm) == 0);
    CHECK(dup_mmap(child_mm, parent_mm) == 0);

    struct Page *shared = get_page(parent_mm->pgdir, TEST_VA, NULL);
    ppn_t shared_ppn = page2ppn(shared);
    CHECK(page_ref(shared) == 2);

    list_entry_t stash;
    drain_free_pages(&stash, 0);
    CHECK(nr_free_pages() == 0);

    // 6a. OOM during shared COW fault (ref == 2) fails cleanly with -E_NO_MEM.
    CHECK(do_pgfault(child_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA) == -E_NO_MEM);
    pte_t *cpte = get_pte(child_mm->pgdir, TEST_VA, 0);
    CHECK(cpte != NULL && (*cpte & PTE_COW) != 0 && (*cpte & PTE_W) == 0);
    CHECK(page2ppn(pte2page(*cpte)) == shared_ppn);
    CHECK(page_ref(shared) == 2);
    CHECK(((unsigned char *)page2kva(shared))[0] == 0x91);

    // 6b. OOM during copy_to_user on shared COW page returns 0 without mutating data.
    unsigned char byte = 0xff;
    CHECK(copy_to_user(child_mm, (void *)TEST_VA, &byte, 1) == 0);
    CHECK(((unsigned char *)page2kva(shared))[0] == 0x91);

    // 6c. Destroy child so ref drops to 1; exclusive in-place restore MUST succeed with 0 free pages!
    restore_free_pages(&stash);
    destroy_mm_direct(child_mm);
    CHECK(page_ref(shared) == 1);

    drain_free_pages(&stash, 0);
    CHECK(nr_free_pages() == 0);
    CHECK(do_pgfault(parent_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    pte_t *ppte = get_pte(parent_mm->pgdir, TEST_VA, 0);
    CHECK(ppte != NULL && (*ppte & PTE_W) != 0 && (*ppte & PTE_COW) == 0);
    CHECK(page2ppn(pte2page(*ppte)) == shared_ppn);

    // 6d. OOM midway through dup_mmap / copy_mm rolls back cleanly without ref/page leaks.
    restore_free_pages(&stash);
    // Leave only 3 free pages: enough for mm_create/pgdir/one PT, not enough for all child PTs.
    drain_free_pages(&stash, 3);
    struct mm_struct *fail_mm = mm_create();
    if (fail_mm != NULL)
    {
        if (setup_test_pgdir(fail_mm) == 0)
        {
            int ret = dup_mmap(fail_mm, parent_mm);
            CHECK(ret == -E_NO_MEM);
            destroy_mm_direct(fail_mm);
        }
        else
        {
            mm_destroy(fail_mm);
        }
    }
    restore_free_pages(&stash);

    // Parent page_ref must be back to 1 and writable (or self-healing in place).
    CHECK(page_ref(shared) == 1);
    CHECK(do_pgfault(parent_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    CHECK(page2ppn(get_page(parent_mm->pgdir, TEST_VA, NULL)) == shared_ppn);

    destroy_mm_direct(parent_mm);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 6] OOM fault, zero-free in-place restore, and fork OOM rollback: PASS\n");
}

/* ---------- Minimal ELF builder for exec / hardware U-mode tests ---------- */
static unsigned char hw_elf_image[HW_ELF_SIZE];

static const uint32_t hw_user_code[] = {
    0x008012b7U, // lui t0, 0x801       -> t0 = 0x00801000 (HW_USER_DATA)
    0x0002a583U, // lw a1, 0(t0)        -> a1 = initial value (0x112)
    0x55600613U, // addi a2, zero, 0x556
    0x00c2a023U, // sw a2, 0(t0)        -> Stage 1: shared COW hardware store fault
    0x0002a503U, // lw a0, 0(t0)        -> a0 = 0x556
    0x00000073U, // ecall               -> Stage 1 verify in kernel
    0x77800613U, // addi a2, zero, 0x778
    0x00c2a023U, // sw a2, 0(t0)        -> Stage 2: exclusive COW hardware store fault
    0x0002a503U, // lw a0, 0(t0)        -> a0 = 0x778
    0x00000073U, // ecall               -> Stage 2 verify in kernel
    0x00802337U, // lui t1, 0x802       -> t1 = 0x00802000 (HW_USER_RO)
    0x00c32023U, // sw a2, 0(t1)        -> Stage 3: true RO store fault -> killed
    0x0000006fU, // j . (unreachable)
};

static void
build_hw_elf(void)
{
    memset(hw_elf_image, 0, sizeof(hw_elf_image));
    struct elfhdr *eh = (struct elfhdr *)hw_elf_image;
    eh->e_magic = ELF_MAGIC;
    eh->e_type = 2;
    eh->e_machine = 243;
    eh->e_version = 1;
    eh->e_entry = HW_USER_ENTRY;
    eh->e_phoff = sizeof(struct elfhdr);
    eh->e_phentsize = sizeof(struct proghdr);
    eh->e_phnum = 3;

    struct proghdr *ph = (struct proghdr *)(hw_elf_image + eh->e_phoff);
    // Segment 0: RX code at HW_USER_ENTRY
    ph[0].p_type = ELF_PT_LOAD;
    ph[0].p_flags = ELF_PF_R | ELF_PF_X;
    ph[0].p_offset = 0x1000;
    ph[0].p_va = HW_USER_ENTRY;
    ph[0].p_filesz = sizeof(hw_user_code);
    ph[0].p_memsz = sizeof(hw_user_code);

    // Segment 1: RW data at HW_USER_DATA
    ph[1].p_type = ELF_PT_LOAD;
    ph[1].p_flags = ELF_PF_R | ELF_PF_W;
    ph[1].p_offset = 0x2000;
    ph[1].p_va = HW_USER_DATA;
    ph[1].p_filesz = sizeof(uint32_t);
    ph[1].p_memsz = PGSIZE;

    // Segment 2: RO data at HW_USER_RO
    ph[2].p_type = ELF_PT_LOAD;
    ph[2].p_flags = ELF_PF_R;
    ph[2].p_offset = 0x3000;
    ph[2].p_va = HW_USER_RO;
    ph[2].p_filesz = sizeof(uint32_t);
    ph[2].p_memsz = PGSIZE;

    memcpy(hw_elf_image + 0x1000, hw_user_code, sizeof(hw_user_code));
    uint32_t init_data = 0x112U;
    uint32_t init_ro = 0x33445566U;
    memcpy(hw_elf_image + 0x2000, &init_data, sizeof(init_data));
    memcpy(hw_elf_image + 0x3000, &init_ro, sizeof(init_ro));
}

/* ---------- Test 7: exit & exec reclamation (zero physical & page-table leaks) ---------- */
static void
test_cow_exit_and_exec_reclamation(void)
{
    size_t free_base = nr_free_pages();
    build_hw_elf();

    struct proc_struct *saved_current = current;
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    struct proc_struct *p = kmalloc(sizeof(*p));
    CHECK(p != NULL);
    memset(p, 0, sizeof(*p));
    p->state = PROC_RUNNABLE;
    p->pid = 102;
    p->parent = idleproc;
    p->pgdir = boot_pgdir_pa;
    p->tf = &tf;
    current = p;

    CHECK(do_execve("cow_parent", 10, hw_elf_image, sizeof(hw_elf_image)) == 0);
    struct Page *data_page = get_page(p->mm->pgdir, HW_USER_DATA, NULL);
    ppn_t data_ppn = page2ppn(data_page);
    CHECK(data_page != NULL && page_ref(data_page) == 1);

    // Fork child -> shared ref == 2.
    int c1_pid = do_fork(0, p->tf->gpr.sp, p->tf);
    CHECK(c1_pid > 0);
    struct proc_struct *c1 = find_proc(c1_pid);
    CHECK(c1 != NULL && page_ref(data_page) == 2);

    // Simulate child calling do_execve with a user-space name pointer:
    // old mm is freed, parent's shared page ref drops 2 -> 1.
    current = c1;
    lsatp(c1->pgdir);
    flush_tlb();
    const char *uname_src = "cow_execd";
    CHECK(copy_to_user(c1->mm, (void *)(USTACKTOP - PGSIZE), uname_src, 10) == 1);
    CHECK(do_execve((const char *)(USTACKTOP - PGSIZE), 9, hw_elf_image, sizeof(hw_elf_image)) == 0);
    CHECK(page_ref(data_page) == 1);
    struct Page *c1_new_data = get_page(c1->mm->pgdir, HW_USER_DATA, NULL);
    CHECK(c1_new_data != NULL && page2ppn(c1_new_data) != data_ppn && page_ref(c1_new_data) == 1);

    // Switch back to parent, reap c1, verify parent recovers in place with 0 allocation.
    current = p;
    lsatp(p->pgdir);
    flush_tlb();
    reap_child_direct(c1);

    size_t free_before = nr_free_pages();
    CHECK(do_pgfault(p->mm, CAUSE_STORE_PAGE_FAULT, HW_USER_DATA) == 0);
    CHECK(nr_free_pages() == free_before);
    CHECK(page2ppn(get_page(p->mm->pgdir, HW_USER_DATA, NULL)) == data_ppn);

    // Fork second child, destroy via exit path, verify parent's ref drops 2 -> 1 again.
    int c2_pid = do_fork(0, p->tf->gpr.sp, p->tf);
    CHECK(c2_pid > 0);
    struct proc_struct *c2 = find_proc(c2_pid);
    CHECK(page_ref(data_page) == 2);
    reap_child_direct(c2);
    CHECK(page_ref(data_page) == 1);

    // Tear down parent cleanly and verify zero leaked pages.
    lsatp(boot_pgdir_pa);
    flush_tlb();
    struct mm_struct *pmm = p->mm;
    p->mm = NULL;
    p->pgdir = boot_pgdir_pa;
    CHECK(mm_count_dec(pmm) == 0);
    destroy_mm_direct(pmm);
    current = saved_current;
    kfree(p);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 7] exit & exec reclamation (zero physical/PT page leaks): PASS\n");
}

/* ---------- Test 8: Dirty COW defensive regression ---------- */
static void
test_cow_dirty_cow_defensive_regression(void)
{
    size_t free_base = nr_free_pages();
    struct mm_struct *m_parent = make_basic_mm(0x5c, 0x6d, 0x7e);
    struct mm_struct *m_child = mm_create();
    CHECK(m_child != NULL && setup_test_pgdir(m_child) == 0);
    CHECK(dup_mmap(m_child, m_parent) == 0);

    struct Page *shared = get_page(m_child->pgdir, TEST_VA, NULL);
    CHECK(shared != NULL && page_ref(shared) == 2);

    // Case A: VMA has VM_WRITE, but PTE is revoked to true read-only (no PTE_W, no PTE_COW),
    // mimicking a mapping downgrade/invalidation race window.
    pte_t *cpte = get_pte(m_child->pgdir, TEST_VA, 0);
    CHECK(cpte != NULL && (*cpte & PTE_COW) != 0);
    *cpte = pte_create(page2ppn(shared), PTE_U | PTE_R);
    tlb_invalidate(m_child->pgdir, TEST_VA);

    unsigned char evil[32];
    memset(evil, 0x99, sizeof(evil));
    CHECK(do_pgfault(m_child, CAUSE_STORE_PAGE_FAULT, TEST_VA) == -E_INVAL);
    CHECK(copy_to_user(m_child, (void *)TEST_VA, evil, sizeof(evil)) == 0);
    // Shared physical page must remain bit-for-bit intact!
    unsigned char *skva = page2kva(shared);
    for (size_t i = 0; i < PGSIZE; i++)
    {
        CHECK(skva[i] == 0x5c);
    }

    // Case B: Mapping unmapped (like concurrent MADV_DONTNEED) inside writable VMA.
    page_remove(m_child->pgdir, TEST_VA);
    CHECK(page_ref(shared) == 1);
    CHECK(do_pgfault(m_child, CAUSE_STORE_PAGE_FAULT, TEST_VA) == -E_INVAL);
    CHECK(copy_to_user(m_child, (void *)TEST_VA, evil, sizeof(evil)) == 0);
    CHECK(skva[0] == 0x5c);

    // Case C: Defensive invariant check if corrupted PTE has both PTE_W and PTE_COW.
    pte_t *ppte = get_pte(m_parent->pgdir, TEST_VA, 0);
    CHECK(ppte != NULL);
    pte_t saved_pte = *ppte;
    *ppte = pte_create(page2ppn(shared), PTE_U | PTE_R | PTE_W | PTE_COW);
    CHECK(do_pgfault(m_parent, CAUSE_STORE_PAGE_FAULT, TEST_VA) == -E_INVAL);
    CHECK(copy_to_user(m_parent, (void *)TEST_VA, evil, sizeof(evil)) == 0);
    CHECK(skva[0] == 0x5c);
    *ppte = saved_pte;
    tlb_invalidate(m_parent->pgdir, TEST_VA);

    // Case D: Verify invariants across repeated copy_to_user + re-fork cycles.
    for (int round = 0; round < 3; round++)
    {
        struct mm_struct *m_tmp = mm_create();
        CHECK(m_tmp != NULL && setup_test_pgdir(m_tmp) == 0);
        CHECK(dup_mmap(m_tmp, m_parent) == 0);
        assert_mm_invariants(m_parent, 1);
        assert_mm_invariants(m_tmp, 1);

        unsigned char tag = (unsigned char)(0xa0 + round);
        CHECK(copy_to_user(m_tmp, (void *)TEST_VA, &tag, 1) == 1);
        assert_mm_invariants(m_parent, 1);
        assert_mm_invariants(m_tmp, 1);
        CHECK(skva[0] == 0x5c);
        CHECK(copy_to_user(m_tmp, (void *)TEST_RO_VA, &tag, 1) == 0);
        CHECK(((unsigned char *)page2kva(get_page(m_parent->pgdir, TEST_RO_VA, NULL)))[0] == 0x7e);

        destroy_mm_direct(m_tmp);
    }

    destroy_mm_direct(m_child);
    destroy_mm_direct(m_parent);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 8] Dirty COW defensive regression & mapping invariants: PASS\n");
}

/* ---------- Test 9: Real hardware U-mode store page fault (shared split, in-place, RO kill) ---------- */
static struct mm_struct *hw_sibling_mm = NULL;
static ppn_t hw_orig_data_ppn = 0;
static ppn_t hw_stage1_ppn = 0;
static unsigned int hw_faults_before_s1 = 0;
static unsigned int hw_faults_before_s2 = 0;
static size_t hw_free_before_s2 = 0;
static int hw_stage = 0;
static int hw_stage1_ok = 0;
static int hw_stage2_ok = 0;

void syscall(void)
{
    struct trapframe *tf = current->tf;
    if (hw_stage == 1)
    {
        CHECK(tf->gpr.a1 == 0x112U);
        CHECK(tf->gpr.a0 == 0x556U);
        CHECK(pgfault_num == hw_faults_before_s1 + 1);

        pte_t *ptep = get_pte(current->mm->pgdir, HW_USER_DATA, 0);
        CHECK(ptep != NULL && (*ptep & PTE_W) != 0 && (*ptep & PTE_COW) == 0);
        hw_stage1_ppn = page2ppn(pte2page(*ptep));
        CHECK(hw_stage1_ppn != hw_orig_data_ppn);
        CHECK(page_ref(pte2page(*ptep)) == 1);

        struct Page *sib_page = get_page(hw_sibling_mm->pgdir, HW_USER_DATA, NULL);
        CHECK(sib_page != NULL && page2ppn(sib_page) == hw_orig_data_ppn);
        CHECK(page_ref(sib_page) == 1);
        CHECK(*(uint32_t *)page2kva(sib_page) == 0x112U);
        hw_stage1_ok = 1;

        // Prepare Stage 2: mark current's exclusive (ref == 1) page COW and flush TLB.
        uint32_t cow_perm = ((uint32_t)(*ptep & PTE_USER) & ~PTE_W) | PTE_COW;
        *ptep = pte_create(hw_stage1_ppn, cow_perm);
        tlb_invalidate(current->mm->pgdir, HW_USER_DATA);
        hw_faults_before_s2 = pgfault_num;
        hw_free_before_s2 = nr_free_pages();
        hw_stage = 2;
        return;
    }
    if (hw_stage == 2)
    {
        CHECK(tf->gpr.a0 == 0x778U);
        CHECK(pgfault_num == hw_faults_before_s2 + 1);
        CHECK(nr_free_pages() == hw_free_before_s2);

        pte_t *ptep = get_pte(current->mm->pgdir, HW_USER_DATA, 0);
        CHECK(ptep != NULL && (*ptep & PTE_W) != 0 && (*ptep & PTE_COW) == 0);
        CHECK(page2ppn(pte2page(*ptep)) == hw_stage1_ppn);
        hw_stage2_ok = 1;
        hw_stage = 3;
        return;
    }
    CHECK(0);
}

static int
hw_umode_worker(void *arg)
{
    (void)arg;
    CHECK(do_execve("hw_cow", 6, hw_elf_image, sizeof(hw_elf_image)) == 0);

    // Share current->mm into hw_sibling_mm via dup_mmap so HW_USER_DATA starts COW with ref == 2.
    hw_sibling_mm = mm_create();
    CHECK(hw_sibling_mm != NULL && setup_test_pgdir(hw_sibling_mm) == 0);
    CHECK(dup_mmap(hw_sibling_mm, current->mm) == 0);

    struct Page *orig = get_page(current->mm->pgdir, HW_USER_DATA, NULL);
    CHECK(orig != NULL && page_ref(orig) == 2);
    hw_orig_data_ppn = page2ppn(orig);

    hw_faults_before_s1 = pgfault_num;
    hw_stage = 1;

    struct trapframe *tf = current->tf;
    CHECK(tf != NULL);
    asm volatile("mv sp, %0\n\tj __trapret" : : "r"(tf) : "memory");
    CHECK(0);
    return 0;
}

static void
test_cow_hardware_umode_store_fault(void)
{
    build_hw_elf();
    size_t free_base = nr_free_pages();

    int pid = kernel_thread(hw_umode_worker, NULL, 0);
    CHECK(pid > 0);

    // Yield from idleproc to run hw_umode_worker; worker runs Stages 1, 2, and dies on Stage 3.
    schedule();

    int exit_code = 0;
    CHECK(do_wait(pid, &exit_code) == 0);
    CHECK(hw_stage1_ok == 1);
    CHECK(hw_stage2_ok == 1);
    CHECK(hw_stage == 3);
    CHECK(exit_code == -E_KILLED);

    // Verify true RO page shared in hw_sibling_mm was NOT modified by Stage 3 store attempt.
    struct Page *ro_page = get_page(hw_sibling_mm->pgdir, HW_USER_RO, NULL);
    CHECK(ro_page != NULL && page_ref(ro_page) == 1);
    CHECK(*(uint32_t *)page2kva(ro_page) == 0x33445566U);

    destroy_mm_direct(hw_sibling_mm);
    hw_sibling_mm = NULL;
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 9] real hardware U-mode store fault (split, in-place, RO kill): PASS\n");
}

/* ---------- Test 10: Dirty COW vulnerable-vs-fixed comparative simulation ---------- */
/*
 * Simulates the CVE-2016-5195 (Dirty COW) TOCTOU bug inside a test-only helper:
 *   1) First pass checks VMA VM_WRITE and breaks COW to create a private page.
 *   2) Race window (analogous to concurrent madvise(MADV_DONTNEED) after dropping
 *      the mm lock): private page is discarded and TEST_VA is remapped back to the
 *      shared read-only backing page (PTE_U | PTE_R, no PTE_W, no PTE_COW).
 *   3) Vulnerable retry skips PTE write/COW re-verification (like pre-patch Linux
 *      dropping FOLL_WRITE on retry) and writes directly to page2kva(current page),
 *      corrupting the victim's read-only shared page!
 */
static void
simulate_madvise_dontneed_race(struct mm_struct *attacker_mm, struct Page *ro_backing)
{
    CHECK(page_insert(attacker_mm->pgdir, ro_backing, TEST_VA, PTE_U | PTE_R) == 0);
}

static bool
vulnerable_dirty_cow_write(struct mm_struct *attacker_mm, uintptr_t va,
                           const void *src, size_t len,
                           struct Page *ro_backing)
{
    if (!user_mem_check(attacker_mm, va, len, 1))
    {
        return 0;
    }
    // Pass 1: break COW as if get_user_pages() first resolved a COW fault.
    if (do_pgfault(attacker_mm, CAUSE_STORE_PAGE_FAULT, va) != 0)
    {
        return 0;
    }
    // Race window: lock released before retry; concurrent thread discards the
    // private copy and remaps va back to the shared read-only backing page.
    simulate_madvise_dontneed_race(attacker_mm, ro_backing);

    // Vulnerable Pass 2 (BUG): assumes COW already succeeded and omits PTE_W/PTE_COW
    // re-check on retry, writing directly into whatever physical page is mapped now.
    struct Page *cur_page = get_page(attacker_mm->pgdir, ROUNDDOWN(va, PGSIZE), NULL);
    if (cur_page == NULL)
    {
        return 0;
    }
    memcpy((unsigned char *)page2kva(cur_page) + PGOFF(va), src, len);
    return 1;
}

static void
test_cow_dirty_cow_repro_vs_fix(void)
{
    static const char golden[] = "SAFE_RO_SECRET!";
    static const char attack[] = "PWNED_DIRTYCOW!";
    size_t msg_len = sizeof(golden); // includes NUL terminator
    size_t free_base = nr_free_pages();

    struct mm_struct *victim_mm = mm_create();
    struct mm_struct *attacker_mm = mm_create();
    CHECK(victim_mm != NULL && attacker_mm != NULL);
    CHECK(setup_test_pgdir(victim_mm) == 0 && setup_test_pgdir(attacker_mm) == 0);

    // Victim holds a strictly read-only mapping to the shared backing page.
    CHECK(mm_map(victim_mm, TEST_VA, PGSIZE, VM_READ, NULL) == 0);
    struct Page *ro_backing = pgdir_alloc_page(victim_mm->pgdir, TEST_VA, PTE_U | PTE_R);
    CHECK(ro_backing != NULL && page_ref(ro_backing) == 1);
    memset(page2kva(ro_backing), 0x55, PGSIZE);
    memcpy(page2kva(ro_backing), golden, msg_len);

    // Attacker maps the same backing page in a writable VMA with initial PTE_COW.
    CHECK(mm_map(attacker_mm, TEST_VA, PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    CHECK(page_insert(attacker_mm->pgdir, ro_backing, TEST_VA, PTE_U | PTE_R | PTE_COW) == 0);
    CHECK(page_ref(ro_backing) == 2);

    // Part A: Reproduce the Dirty COW corruption via the vulnerable retry model.
    CHECK(vulnerable_dirty_cow_write(attacker_mm, TEST_VA, attack, msg_len, ro_backing) == 1);
    CHECK(memcmp(page2kva(ro_backing), attack, msg_len) == 0);
    pte_t *apte = get_pte(attacker_mm->pgdir, TEST_VA, 0);
    CHECK(apte != NULL && (*apte & PTE_W) == 0 && (*apte & PTE_COW) == 0);
    cprintf("[COW TEST 10a] Dirty COW vulnerable path reproduced: victim RO page corrupted (\"%s\" -> \"%s\")\n",
            golden, (const char *)page2kva(ro_backing));

    // Part B: Restore golden content, repeat the exact same COW-break + race remap,
    // and verify the fixed kernel (do_pgfault + copy_to_user) blocks corruption!
    memset(page2kva(ro_backing), 0x55, PGSIZE);
    memcpy(page2kva(ro_backing), golden, msg_len);
    CHECK(page_insert(attacker_mm->pgdir, ro_backing, TEST_VA, PTE_U | PTE_R | PTE_COW) == 0);
    CHECK(do_pgfault(attacker_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA) == 0);
    simulate_madvise_dontneed_race(attacker_mm, ro_backing);

    // Fixed kernel strictly re-checks current PTE under mm_lock and rejects non-COW RO PTE.
    CHECK(do_pgfault(attacker_mm, CAUSE_STORE_PAGE_FAULT, TEST_VA) == -E_INVAL);
    CHECK(copy_to_user(attacker_mm, (void *)TEST_VA, attack, msg_len) == 0);
    CHECK(memcmp(page2kva(ro_backing), golden, msg_len) == 0);
    for (size_t i = msg_len; i < PGSIZE; i++)
    {
        CHECK(((unsigned char *)page2kva(ro_backing))[i] == 0x55);
    }
    cprintf("[COW TEST 10b] Dirty COW fixed kernel blocked write: victim RO page intact (\"%s\")\n",
            (const char *)page2kva(ro_backing));

    destroy_mm_direct(attacker_mm);
    destroy_mm_direct(victim_mm);
    CHECK(nr_free_pages() == free_base);
    cprintf("[COW TEST 10] Dirty COW vulnerable-vs-fixed comparative simulation: PASS\n");
}

int kern_init(void) __attribute__((noreturn));
int kern_init(void)
{
    extern char edata[], end[];
    memset(edata, 0, end - edata);

    dtb_init();
    cons_init();
    pmm_init();
    idt_init();
    vmm_init();
    proc_init();

    // Keep initproc asleep so schedule() only dispatches our explicit test worker.
    initproc->state = PROC_SLEEPING;

    cprintf("\n=== COW AUTOMATED TEST SUITE START ===\n");
    test_cow_share_and_parent_first_write();
    test_cow_child_first_write();
    test_cow_repeated_fork();
    test_cow_ro_unmapped_and_clone_vm();
    test_cow_cross_page_copy_to_user_and_do_wait();
    test_cow_oom_and_fork_failure();
    test_cow_exit_and_exec_reclamation();
    test_cow_dirty_cow_defensive_regression();
    test_cow_hardware_umode_store_fault();
    test_cow_dirty_cow_repro_vs_fix();

    cprintf("ALL COW TESTS PASS\n");
    sbi_shutdown();
    while (1)
    {
    }
}
