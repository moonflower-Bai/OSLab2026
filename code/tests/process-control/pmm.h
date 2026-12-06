#ifndef TEST_PMM_H
#define TEST_PMM_H
#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
extern uintptr_t boot_pgdir_pa;
extern pde_t *boot_pgdir_va;
extern char bootstack[];
struct Page *alloc_pages(size_t n);
void free_pages(struct Page *, size_t);
void *page2kva(struct Page *);
struct Page *kva2page(void *);
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm);
#define PADDR(kva) ((uintptr_t)(kva))
#define alloc_page() alloc_pages(1)
#define free_page(p) free_pages((p), 1)
void test_lsatp(uintptr_t pa);
void test_flush_tlb(void);
#define lsatp(pa) test_lsatp(pa)
#define flush_tlb() test_flush_tlb()
#endif
