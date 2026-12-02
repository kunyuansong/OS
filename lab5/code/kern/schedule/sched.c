#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>

//lab5 function4 2413121 林科融 第三部分 进程复制与进程控制 等待进程唤醒与状态维护
void wakeup_proc(struct proc_struct *proc)
{
    assert(proc->state != PROC_ZOMBIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        if (proc->state != PROC_RUNNABLE)
        {
            proc->state = PROC_RUNNABLE;
            proc->wait_state = 0;
        }
        else
        {
            warn("wakeup runnable process.\n");
        }
    }
    local_intr_restore(intr_flag);
}

//LAB4 function3 2413121 林科融
void schedule(void)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        current->need_resched = 0;
        struct proc_struct *next = NULL;
        list_entry_t *last = current == idleproc ? &proc_list : &current->list_link;
        list_entry_t *le = last;
        do
        {
            le = list_next(le);
            if (le != &proc_list)
            {
                struct proc_struct *proc = le2proc(le, list_link);
                if (proc->state == PROC_RUNNABLE)
                {
                    next = proc;
                    break;
                }
            }
        } while (le != last);

        if (next == NULL)
        {
            next = idleproc;
        }
        next->runs++;
        if (next != current)
        {
            proc_run(next);
        }
    }
    local_intr_restore(intr_flag);
}



