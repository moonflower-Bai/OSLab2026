// Built only in the isolated challenge1 test tree.
#include <assert.h>
#include <clock.h>
#include <default_sched.h>
#include <proc.h>
#include <sbi.h>
#include <stdio.h>
#include <string.h>

static struct sched_class *policy = &ACTIVE_SCHED;
static const int lengths[] = {10, 4, 2};
static const int priorities[] = {2, 3, 1};
static int ready, order;

static int
worker(void *arg)
{
    int id = (uintptr_t)arg;
    current->lab6_priority = priorities[id];
    size_t start = ticks;
    while (ticks - start < lengths[id])
        ;
    // Kernel traps only set the reschedule flag. Inspect it before blocking.
    if (id == 0)
        assert(!!current->need_resched == (policy == &default_sched_class));
    if (++ready == 3)
        wakeup_proc(initproc);
    current->state = PROC_SLEEPING;
    schedule();
    order = order * 10 + id + 1;
    return 0;
}

static void
threads(void)
{
    int pid[3];
    for (int i = 0; i < 3; i++)
    {
        pid[i] = kernel_thread(worker, (void *)(uintptr_t)i, 0);
        assert(pid[i] > 0);
    }
    initproc->state = PROC_SLEEPING;
    schedule();
    assert(ready == 3);
    for (int i = 0; i < 3; i++)
    {
        struct proc_struct *p = find_proc(pid[i]);
        assert(p && p->state == PROC_SLEEPING);
        wakeup_proc(p);
    }
    for (int i = 0; i < 3; i++)
        assert(do_wait(pid[i], NULL) == 0);
    int expected = policy == &sjf_sched_class ? 321 :
                   policy == &priority_sched_class ? 213 : 123;
    assert(order == expected);
    cprintf("THREADS %s %d\n", policy->name, order);
}

#define MAX_JOBS 12
struct job {
    struct proc_struct pcb;
    int arrival, duration, left, first, finish;
};
static struct job jobs[MAX_JOBS];

static void
prepare(int test, int n)
{
    memset(jobs, 0, sizeof(jobs));
    for (int i = 0; i < n; i++)
    {
        struct job *j = &jobs[i];
        list_init(&j->pcb.run_link);
        j->pcb.pid = i;
        j->pcb.predicted_burst = SJF_INITIAL;
        j->pcb.lab6_priority = 1;
        switch (test)
        {
        case 1: j->duration = lengths[i]; break;
        case 2:
            j->arrival = i;
            j->duration = i == 0 ? 20 : 2;
            break;
        case 3:
            j->duration = i == 0 ? 8 : 2;
            j->pcb.lab6_priority = i == 0 ? 1 : 3;
            break;
        case 4: j->duration = 10; break;
        case 5: j->duration = lengths[i]; break;
        }
    }
}

// Each round starts at a barrier. The scheduler sees no future burst lengths.
static void
simulate(int test, int n, int rounds)
{
    struct run_queue rq = {0};
    policy->init(&rq);
    prepare(test, n);
    for (int r = 1; r <= rounds; r++)
    {
        struct proc_struct *running = NULL;
        int now = 0, done = 0, previous = -1, switches = 0;
        int sequence = 0;
        for (int i = 0; i < n; i++)
        {
            jobs[i].first = -1;
            jobs[i].left = jobs[i].duration;
        }
        while (done < n)
        {
            assert(now < 1000);
            for (int i = 0; i < n; i++)
                if (jobs[i].arrival == now)
                    policy->enqueue(&rq, &jobs[i].pcb);
            if (running && running->need_resched)
            {
                assert(policy == &default_sched_class);
                running->need_resched = 0;
                policy->enqueue(&rq, running);
                running = NULL;
            }
            if (!running)
            {
                running = policy->pick_next(&rq);
                assert(running && running->rq == &rq);
                policy->dequeue(&rq, running);
                assert(!running->rq && list_empty(&running->run_link));
                int id = running->pid;
                if (previous >= 0 && id != previous)
                    switches++;
                previous = id;
                if (jobs[id].first < 0)
                {
                    jobs[id].first = now;
                    if (n == 3)
                        sequence = sequence * 10 + id + 1;
                }
            }
            struct job *j = &jobs[running->pid];
            policy->proc_tick(&rq, running);
            now++;
            if (--j->left == 0)
            {
                j->finish = now;
                running->need_resched = 0;
                if (test == 5 && policy == &sjf_sched_class)
                    sjf_block(running);
                running = NULL;
                done++;
            }
        }
        assert(!rq.proc_num && !policy->pick_next(&rq));
        cprintf("ROUND %d %d %d %d %d\n", test, r, now, switches, sequence);
        for (int i = 0; i < n; i++)
        {
            struct job *j = &jobs[i];
            cprintf("JOB %d %d %d %d %d\n", j->arrival, j->duration,
                    j->first, j->finish, (int)j->pcb.predicted_burst);
        }
    }
}

static void
check_yield(void)
{
    // Exercise the real schedule() path with only init runnable.
    size_t start = ticks;
    while (ticks - start < 2)
        ;
    uint64_t before = current->predicted_burst;
    uint32_t used = current->burst_ticks;
    assert(used >= 2);
    do_yield();
    schedule();
    assert(current->predicted_burst == before && current->burst_ticks >= used);

    struct run_queue rq = {0};
    struct proc_struct *p = &jobs[0].pcb;
    prepare(1, 1);
    policy->init(&rq);
    policy->proc_tick(&rq, p);
    policy->proc_tick(&rq, p);
    policy->enqueue(&rq, p);
    assert(policy->pick_next(&rq) == p);
    policy->dequeue(&rq, p);
    assert(p->predicted_burst == SJF_INITIAL && p->burst_ticks == 2);
    policy->proc_tick(&rq, p);
    sjf_block(p);
    assert(p->predicted_burst == 4 * SJF_SCALE && p->burst_ticks == 0);
}

void
challenge1(void)
{
    threads();
    if (policy == &sjf_sched_class)
        check_yield();
    simulate(1, 3, 1);
    simulate(2, 6, 1);
    simulate(3, 6, 1);
    simulate(4, MAX_JOBS, 1);
    simulate(5, 3, 6);
    cprintf("CHALLENGE1 PASS\n");
    sbi_shutdown();
}
