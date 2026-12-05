#include <stdio.h>
#include <string.h>
#include <ulib.h>

#define PGSIZE 4096

static volatile uint32_t shared_data[PGSIZE / sizeof(uint32_t)] __attribute__((aligned(PGSIZE)));
static const uint32_t ro_data[PGSIZE / sizeof(uint32_t)] __attribute__((aligned(PGSIZE))) = {
    0x13572468U,
    0x24681357U,
};

static void
test_parent_first_write(void)
{
    shared_data[0] = 0x11111111U;
    shared_data[1] = 0x22222222U;

    int pid = fork();
    assert(pid >= 0);
    if (pid == 0)
    {
        yield();
        yield();
        assert(shared_data[0] == 0x11111111U);
        assert(shared_data[1] == 0x22222222U);
        shared_data[0] = 0xccccccccU;
        assert(shared_data[0] == 0xccccccccU);
        exit(0x11);
    }

    shared_data[0] = 0xaaaaaaaaU;
    assert(shared_data[0] == 0xaaaaaaaaU);
    int code = 0;
    assert(waitpid(pid, &code) == 0 && code == 0x11);
    assert(shared_data[0] == 0xaaaaaaaaU);
    assert(shared_data[1] == 0x22222222U);
    cprintf("cowtest: parent-first write ok.\n");
}

static void
test_child_first_write(void)
{
    shared_data[0] = 0x33333333U;

    int pid = fork();
    assert(pid >= 0);
    if (pid == 0)
    {
        assert(shared_data[0] == 0x33333333U);
        shared_data[0] = 0x44444444U;
        assert(shared_data[0] == 0x44444444U);
        exit(0x22);
    }

    int code = 0;
    assert(waitpid(pid, &code) == 0 && code == 0x22);
    assert(shared_data[0] == 0x33333333U);
    shared_data[0] = 0x55555555U;
    assert(shared_data[0] == 0x55555555U);
    cprintf("cowtest: child-first write ok.\n");
}

static void
test_repeated_fork(void)
{
    shared_data[0] = 0x66666666U;
    int pids[4];
    for (int i = 0; i < 4; i++)
    {
        pids[i] = fork();
        assert(pids[i] >= 0);
        if (pids[i] == 0)
        {
            assert(shared_data[0] == 0x66666666U);
            shared_data[0] = 0x70000000U + (uint32_t)i;
            yield();
            assert(shared_data[0] == 0x70000000U + (uint32_t)i);
            exit(0x30 + i);
        }
    }

    for (int i = 0; i < 4; i++)
    {
        int code = 0;
        assert(waitpid(pids[i], &code) == 0 && code == 0x30 + i);
    }
    assert(shared_data[0] == 0x66666666U);
    shared_data[0] = 0x88888888U;
    assert(shared_data[0] == 0x88888888U);
    cprintf("cowtest: repeated fork ok.\n");
}

static void
test_true_readonly_fault(void)
{
    int pid = fork();
    assert(pid >= 0);
    if (pid == 0)
    {
        volatile uint32_t *ro_ptr = (volatile uint32_t *)(uintptr_t)ro_data;
        *ro_ptr = 0xdeadbeefU;
        panic("write to .rodata unexpectedly succeeded!");
    }

    int code = 0;
    assert(waitpid(pid, &code) == 0 && code != 0);
    assert(ro_data[0] == 0x13572468U && ro_data[1] == 0x24681357U);
    cprintf("cowtest: true readonly fault rejected ok.\n");
}

int
main(void)
{
    test_parent_first_write();
    test_child_first_write();
    test_repeated_fork();
    test_true_readonly_fault();
    cprintf("cowtest pass.\n");
    return 0;
}
