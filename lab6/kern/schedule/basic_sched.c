#include <assert.h>
#include <proc.h>
#include <default_sched.h>

static void
queue_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
}

static void
enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL && list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link) && rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
fcfs_pick(struct run_queue *rq)
{
    list_entry_t *head = &rq->run_list;
    return list_empty(head) ? NULL : le2proc(list_next(head), run_link);
}

// Strict comparisons preserve arrival order on ties.
static struct proc_struct *
best_ready(struct run_queue *rq, bool shortest)
{
    struct proc_struct *best = NULL;
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *e = list_next(head); e != head; e = list_next(e))
    {
        struct proc_struct *p = le2proc(e, run_link);
        if (best == NULL || (shortest ? p->predicted_burst < best->predicted_burst
                                      : p->lab6_priority > best->lab6_priority))
        {
            best = p;
        }
    }
    return best;
}

static struct proc_struct *
sjf_pick(struct run_queue *rq)
{
    return best_ready(rq, 1);
}

static struct proc_struct *
priority_pick(struct run_queue *rq)
{
    return best_ready(rq, 0);
}

static void
nonpreempt_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // Keep running until the process yields, blocks or exits.
}

static void
sjf_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->burst_ticks != (uint32_t)-1)
        proc->burst_ticks++;
}

void
sjf_block(struct proc_struct *proc)
{
    // A yield leaves the current burst open. Only a block ends the sample.
    proc->predicted_burst = (proc->predicted_burst + proc->burst_ticks * SJF_SCALE) / 2;
    proc->burst_ticks = 0;
}

struct sched_class fcfs_sched_class = {
    .name = "FCFS", .init = queue_init, .enqueue = enqueue, .dequeue = dequeue,
    .pick_next = fcfs_pick, .proc_tick = nonpreempt_tick,
};

struct sched_class sjf_sched_class = {
    .name = "SJF", .init = queue_init, .enqueue = enqueue, .dequeue = dequeue,
    .pick_next = sjf_pick, .proc_tick = sjf_tick,
};

struct sched_class priority_sched_class = {
    .name = "Priority", .init = queue_init, .enqueue = enqueue, .dequeue = dequeue,
    .pick_next = priority_pick, .proc_tick = nonpreempt_tick,
};
