#include <defs.h>
#include <pmm.h>
#include <proc.h>
#include <vmm.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
extern int printf(const char *, ...);
extern void abort(void) __attribute__((noreturn));
static pte_t tables[3][NPTEENTRY] __attribute__((aligned(PGSIZE)));
static struct proc_struct proc;
static struct mm_struct mm;
struct proc_struct *current = &proc;
static int leaf_count;
static uintptr_t leaf_va[2], leaf_pa[2];
static int leaf_level[2];
int cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (fmt[0] == ' ' && leaf_count < 2) {
        leaf_va[leaf_count] = va_arg(ap, uintptr_t);
        leaf_pa[leaf_count] = va_arg(ap, uintptr_t);
        leaf_level[leaf_count] = va_arg(ap, int);
        leaf_count++;
    }
    va_end(ap);
    return 0;
}
void __panic(const char *file, int line, const char *fmt, ...) { printf("panic %s:%d %s\n", file, line, fmt); abort(); }
int main(void)
{
    va_pa_offset = (uint_t)(uintptr_t)&tables[0][0];
    npage = 3;
    mm.pgdir = tables[0]; proc.mm = &mm;
    tables[0][0] = pte_create(1, 0);
    tables[1][1] = pte_create(2, PTE_R | PTE_W);
    tables[0][511] = pte_create(0x80000000UL >> PGSHIFT, PTE_R);
    print_pgdir();
    if (leaf_count != 2 || leaf_va[0] != 0x200000 || leaf_pa[0] != 0x2000 || leaf_level[0] != 1 ||
        leaf_va[1] != 0xffffffffc0000000ULL || leaf_pa[1] != 0x80000000 || leaf_level[1] != 2) {
        printf("page-table walk FAIL (%d)\n", leaf_count); return 1;
    }
    printf("page-table walk: PASS\n"); return 0;
}
