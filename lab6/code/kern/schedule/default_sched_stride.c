#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

//lab6 function3 2413121 林科融 Stride调度器
// Modular comparisons require live pass values to differ by less than 2^31.
#define BIG_STRIDE 0x7fffffffU

static int proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *pa = le2proc(a, lab6_run_pool);
    struct proc_struct *pb = le2proc(b, lab6_run_pool);
    uint32_t delta = pa->lab6_stride - pb->lab6_stride;
    if (delta == 0) return 0;
    return (delta & 0x80000000U) ? -1 : 1;
}

static void stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0) rq->max_time_slice = MAX_TIME_SLICE;
}

static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc != idleproc && proc->rq == NULL);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
        proc->time_slice = rq->max_time_slice;
    // Newly runnable or waking tasks start at the live virtual-time floor.
    // Preserve a running task's accumulated pass on ordinary re-enqueue.
    if (current != NULL && proc != current) {
        struct proc_struct *base = rq->lab6_run_pool == NULL ? NULL :
            le2proc(rq->lab6_run_pool, lab6_run_pool);
        if (current != idleproc && current->state == PROC_RUNNABLE &&
            (base == NULL || proc_stride_comp_f(&current->lab6_run_pool,
                                               &base->lab6_run_pool) < 0))
            base = current;
        if (base != NULL) proc->lab6_stride = base->lab6_stride;
    }
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    rq->lab6_run_pool->parent = NULL;
    proc->rq = rq;
    rq->proc_num++;
}

static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    if (rq->lab6_run_pool != NULL) rq->lab6_run_pool->parent = NULL;
    skew_heap_init(&proc->lab6_run_pool);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL) return NULL;
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t priority = proc->lab6_priority;
    if (priority == 0) priority = 1;
    if (priority > BIG_STRIDE) priority = BIG_STRIDE;
    // Repair the heap after changing its root's key. The framework subsequently
    // dequeues this selected process; repeated picks remain valid as well.
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    proc->lab6_stride += BIG_STRIDE / priority;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                        &proc->lab6_run_pool, proc_stride_comp_f);
    rq->lab6_run_pool->parent = NULL;
    return proc;
}

static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice <= 0) proc->need_resched = 1;
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
