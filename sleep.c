/* sleep.c - Extra process states: SLEEPING and SUSPENDED
 *
 * Owner : 2203142
 */
#include "sleep.h"
#include "process.h"
#include "scheduler.h"
#include "timer.h"
#include "kprintf.h"
#include "interrupts.h"

int sleep_ticks(uint32_t ticks) {
    intmask m;
    pcb_t*  p;

    if (ticks == 0) {
        yield();
        return 0;
    }
    if (currpid == NULLPROC) {
        return -1;                        /* null process must stay runnable */
    }
    m = disable();
    p = &proctab[currpid];
    p->wake_tick = timer_ticks() + ticks;
    proc_set_state(p, PR_SLEEPING);
    resched();                            /* returns after we are woken */
    restore(m);
    return 0;
}

int sleep_ms(uint32_t ms) {
    uint32_t t = (ms * TIMER_HZ + 999) / 1000;   /* round up to whole ticks */
    return sleep_ticks(t);
}

/* Called from the timer interrupt every tick (interrupts are off). */
void sleep_tick(void) {
    uint32_t now = timer_ticks();
    int i;
    for (i = 1; i < NPROC; i++) {
        pcb_t* p = &proctab[i];
        /* signed difference so it still works when ticks wrap around */
        if (p->state == PR_SLEEPING && (int32_t)(now - p->wake_tick) >= 0) {
            ready(i);                     /* SLEEPING -> READY */
        }
    }
}

int suspend(int pid) {
    intmask m;
    pcb_t*  p;

    if (pid == NULLPROC) {
        return -1;
    }
    m = disable();
    p = proc_get(pid);
    if (p == NULL || (p->state != PR_READY && p->state != PR_CURRENT)) {
        restore(m);
        return -1;
    }
    if (p->state == PR_READY) {
        sched_remove(pid);
        proc_set_state(p, PR_SUSPENDED);
    } else {                              /* suspending ourselves */
        proc_set_state(p, PR_SUSPENDED);
        resched();                        /* returns after resume() */
    }
    restore(m);
    return 0;
}

int resume(int pid) {
    intmask m = disable();
    pcb_t*  p = proc_get(pid);
    if (p == NULL || p->state != PR_SUSPENDED) {
        restore(m);
        return -1;
    }
    ready(pid);                           /* SUSPENDED -> READY */
    restore(m);
    return 0;
}
