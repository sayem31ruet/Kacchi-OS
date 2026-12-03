//Scheduler for kacchiOS
//Roll-2203149
 

#include "scheduler.h"
#include "process.h"
#include "kprintf.h"
#include "interrupts.h"

static int rq_head = -1;
static int rq_tail = -1;

static uint32_t quantum        = DEFAULT_QUANTUM;
static int      aging_enabled  = 1;
static uint32_t aging_interval = DEFAULT_AGING_INTERVAL;

static uint32_t n_switches, n_preempt, n_boosts, n_ticks;
static int      in_tick_resched;      //set while the timer calls resched

//ready queue

static void rq_enqueue(int pid) {
    proctab[pid].qnext = -1;
    if (rq_tail < 0) {
        rq_head = rq_tail = pid;
    } else {
        proctab[rq_tail].qnext = pid;
        rq_tail = pid;
    }
}

// used when a process is preempted before its slice ended: it keeps its place at the front so it continues as soon as the CPU is free again
static void rq_push_front(int pid) {
    proctab[pid].qnext = rq_head;
    rq_head = pid;
    if (rq_tail < 0) rq_tail = pid;
}

//pid of the best READY process (does not remove it), -1 if empty
static int rq_peek_best(void) {
    int best = -1, i;
    for (i = rq_head; i >= 0; i = proctab[i].qnext) {
        if (best < 0 || proctab[i].eff_prio > proctab[best].eff_prio) {
            best = i;
        }
    }
    return best;
}

static void rq_unlink(int pid) {
    int prev = -1, i;
    for (i = rq_head; i >= 0; prev = i, i = proctab[i].qnext) {
        if (i == pid) {
            if (prev < 0) rq_head = proctab[i].qnext;
            else          proctab[prev].qnext = proctab[i].qnext;
            if (rq_tail == pid) rq_tail = prev;
            proctab[i].qnext = -1;
            return;
        }
    }
}

void sched_init(void) {
    rq_head = rq_tail = -1;
    quantum        = DEFAULT_QUANTUM;
    aging_enabled  = 1;
    aging_interval = DEFAULT_AGING_INTERVAL;
    n_switches = n_preempt = n_boosts = n_ticks = 0;
    proctab[NULLPROC].quantum_left = quantum;
}

void ready(int pid) {
    intmask m = disable();
    pcb_t* p = &proctab[pid];
    if (proc_set_state(p, PR_READY) == 0) {
        p->wait_ticks   = 0;
        p->quantum_left = 0;            /* gets a fresh slice when dispatched */
        rq_enqueue(pid);
    }
    restore(m);
}

void sched_remove(int pid) {
    intmask m = disable();
    rq_unlink(pid);
    restore(m);
}

//context switching
uint32_t ctx_init_stack(uint32_t stack_top, void (*start)(void)) {
    uint32_t* sp = (uint32_t*)(stack_top & ~0xFu);    //16-byte aligned
    *--sp = 0;
    *--sp = (uint32_t)start;
    *--sp = 0;                  /* ebp */
    *--sp = 0;                  /* ebx */
    *--sp = 0;                  /* esi */
    *--sp = 0;                  /* edi */
    *--sp = 0x00000002;         /* eflags: reserved bit 1 set, IF clear */
    return (uint32_t)sp;
}

void resched(void) {
    intmask m = disable();
    pcb_t*  old = &proctab[currpid];
    pcb_t*  new;
    int     next;

    if (old->state == PR_CURRENT) {
        int best = rq_peek_best();
        //keep running if nobody is at least as important
        if (best < 0 || proctab[best].eff_prio < old->eff_prio) {
            if (old->quantum_left == 0) {
                old->quantum_left = quantum;    //start a new slice
            }
            restore(m);
            return;
        }
        if (old->quantum_left > 0) {
            /* Preempted by a higher-priority process in the middle of its
             * slice: go back to the FRONT and keep the remaining ticks, so
             * round robin among equals is not disturbed. */
            proc_set_state(old, PR_READY);
            old->wait_ticks = 0;
            rq_push_front(old->pid);
        } else {
            /* Slice used up (or yield): drop the aging boost, go to tail. */
            old->eff_prio = old->prio;
            ready(old->pid);
        }
    }

    next = rq_peek_best();
    if (next < 0) {
        //cannot happen: the null process is always READY or CURRENT 
        kprintf("[sched] PANIC: empty ready queue\n");
        for (;;) { __asm__ volatile ("cli; hlt"); }
    }
    rq_unlink(next);
    new = &proctab[next];
    proc_set_state(new, PR_CURRENT);
    if (new->quantum_left == 0) {
        new->quantum_left = quantum;            //fresh time slice 
    }
    new->wait_ticks = 0;
    currpid = next;

    if (new != old) {
        n_switches++;
        if (in_tick_resched) n_preempt++;
        ctxsw(&old->esp, new->esp);
        //we continue here when `old` is scheduled again
    }
    proc_cleanup();                         //free stacks of dead processes
    restore(m);
}

//Give up the rest of the slice; equal-priority processes run first.
void yield(void) {
    intmask m = disable();
    proctab[currpid].quantum_left = 0;
    resched();
    restore(m);
}

//Called from the timer interrupt (interrupts are off).
int sched_tick(void) {
    pcb_t* cur = &proctab[currpid];
    int    need = 0, best, i;

    n_ticks++;
    cur->cpu_ticks++;

    //aging of everything waiting in the ready queue
    for (i = rq_head; i >= 0; i = proctab[i].qnext) {
        pcb_t* p = &proctab[i];
        p->wait_ticks++;
        if (aging_enabled && i != NULLPROC &&
            p->wait_ticks % aging_interval == 0 && p->eff_prio < PRIO_MAX) {
            p->eff_prio++;
            n_boosts++;
        }
    }

    //time slice accounting
    if (cur->quantum_left > 0) {
        cur->quantum_left--;
    }
    if (cur->quantum_left == 0) {
        cur->eff_prio = cur->prio;          //used its slice: drop boost
        need = 1;
    }

    //preempt if someone more important is waiting
    best = rq_peek_best();
    if (best >= 0 && proctab[best].eff_prio > cur->eff_prio) {
        need = 1;
    }
    return need;
}

//Wrapper used by the timer so preemptions can be counted separately.
void sched_timer_resched(void) {
    in_tick_resched = 1;
    resched();
    in_tick_resched = 0;
}

//configuration

int sched_set_quantum(uint32_t ticks) {
    if (ticks < QUANTUM_MIN || ticks > QUANTUM_MAX) {
        return -1;
    }
    quantum = ticks;
    return 0;
}

uint32_t sched_get_quantum(void) {
    return quantum;
}

void sched_set_aging(int enabled, uint32_t interval) {
    intmask m = disable();
    int i;
    aging_enabled = enabled;
    if (interval > 0) {
        aging_interval = interval;
    }
    if (!enabled) {                         //remove existing boosts
        for (i = 0; i < NPROC; i++) {
            proctab[i].eff_prio = proctab[i].prio;
        }
    }
    restore(m);
}

//info

void sched_get_stats(sched_stats_t* s) {
    s->quantum          = quantum;
    s->aging_enabled    = aging_enabled;
    s->aging_interval   = aging_interval;
    s->context_switches = n_switches;
    s->preemptions      = n_preempt;
    s->aging_boosts     = n_boosts;
    s->ticks            = n_ticks;
}

void sched_print(void) {
    intmask m;
    int i;

    kprintf("Policy  : preemptive priority + round robin + aging\n");
    kprintf("Quantum : %u ticks | Aging: %s (every %u ticks waiting -> +1)\n",
            quantum, aging_enabled ? "ON" : "OFF", aging_interval);
    kprintf("Stats   : %u context switches (%u by timer), %u aging boosts, %u ticks\n",
            n_switches, n_preempt, n_boosts, n_ticks);
    kprintf("Running : pid %d (%s) eff prio %d, %u ticks left\n",
            currpid, proctab[currpid].name, proctab[currpid].eff_prio,
            proctab[currpid].quantum_left);

    m = disable();
    kprintf("Ready Q :");
    if (rq_head < 0) kprintf(" (empty)");
    for (i = rq_head; i >= 0; i = proctab[i].qnext) {
        kprintf(" [%d %s p%d/e%d w%u]", i, proctab[i].name,
                proctab[i].prio, proctab[i].eff_prio, proctab[i].wait_ticks);
    }
    kprintf("\n");
    restore(m);
}
