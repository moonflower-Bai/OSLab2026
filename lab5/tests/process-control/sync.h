#ifndef TEST_SYNC_H
#define TEST_SYNC_H
#include <defs.h>
typedef volatile bool lock_t;
static inline void lock(lock_t *p) { (void)p; }
static inline void unlock(lock_t *p) { (void)p; }
extern int test_intr_enabled;
#define local_intr_save(x) do { (x) = test_intr_enabled; test_intr_enabled = 0; } while (0)
#define local_intr_restore(x) do { if (x) test_intr_enabled = 1; } while (0)
#define SSTATUS_SIE 0x02
#define SSTATUS_SPIE 0x20
#define SSTATUS_SPP 0x100
#define read_csr(x) (0UL)
#define write_csr(reg, val) do { (void)(val); } while (0)
#define RISCV_PGSHIFT 12
#endif
