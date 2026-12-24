#include <assert.h>
#include <default_sched.h>
#include <proc.h>
#include <stdio.h>

void check_policy(void)
{
    struct sched_class *s = &stride_sched_class;
    struct run_queue rq = {0};
    struct proc_struct p[3] = {0};
    s->init(&rq);
    assert(s->pick_next(&rq) == NULL);
    p[0].lab6_stride = 0xfffffff0U;
    p[1].lab6_stride = 8;
    p[1].lab6_priority = ~0U;
    p[1].time_slice = 2;
    s->enqueue(&rq, &p[1]);
    s->enqueue(&rq, &p[0]);
    assert(p[1].time_slice == 2 && p[0].time_slice == MAX_TIME_SLICE);
    assert(s->pick_next(&rq) == &p[0]);
    s->dequeue(&rq, &p[0]);
    assert(p[0].lab6_stride == (1U << 20) - 16 && p[0].rq == NULL);
    assert(s->pick_next(&rq) == &p[1] && p[1].lab6_stride == 9);
    s->dequeue(&rq, &p[1]);
    assert(!rq.proc_num && !rq.lab6_run_pool);
    s->proc_tick(&rq, &p[1]);
    assert(!p[1].need_resched);
    s->proc_tick(&rq, &p[1]);
    assert(p[1].need_resched && !p[1].time_slice);

    int count[3] = {0};
    for (int i = 0; i < 3; i++)
    {
        p[i].lab6_stride = 0;
        p[i].lab6_priority = 1U << i;
        s->enqueue(&rq, &p[i]);
    }
    for (int i = 0; i < 700; i++)
    {
        struct proc_struct *next = s->pick_next(&rq);
        assert(next && next->rq == &rq && rq.proc_num == 3);
        s->dequeue(&rq, next);
        count[next - p]++;
        s->enqueue(&rq, next);
    }
    for (int i = 0; i < 3; i++)
    {
        assert(count[i] == (100 << i));
        s->dequeue(&rq, &p[i]);
    }
    assert(!rq.proc_num && !rq.lab6_run_pool);
    cprintf("stride checks PASS: %d %d %d\n", count[0], count[1], count[2]);
}
