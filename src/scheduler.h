/* scheduler.h - Scheduler for kacchiOS
 *
 * Owner : 2203149
 *
 * POLICY: preemptive priority scheduling with round robin inside each
 * priority level, plus aging.
 *
 *   1. The READY process with the highest effective priority runs.
 *   2. Processes with the same priority take turns (FIFO ready queue):
 *      each one runs for at most one time quantum, then goes to the back.
 *   3. A process is preempted immediately if a READY process with a
 *      strictly higher effective priority appears.
 *   4. AGING: every AGING_INTERVAL ticks a process spends waiting in the
 *      ready queue, its effective priority goes up by 1 (up to PRIO_MAX).
 *      When it leaves the CPU its effective priority drops back to its
 *      base priority. This guarantees low-priority processes cannot starve.
 *   5. The null process (pid 0, priority 0) is never aged and runs only
 *      when nothing else is ready.
 *
 * The time quantum is configurable at run time (sched_set_quantum, or the
 * shell command "quantum <ticks>"). One tick = 1000/TIMER_HZ ms.
 *
 * CONTEXT SWITCH: ctxsw() in ctxsw.S saves the callee-saved registers and
 * EFLAGS on the old process's stack, stores its ESP in the PCB, loads the
 * new process's ESP and restores its registers.
 */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "types.h"

#define DEFAULT_QUANTUM        5      /* ticks (50 ms at 100 Hz)         */
#define QUANTUM_MIN            1
#define QUANTUM_MAX            1000
#define DEFAULT_AGING_INTERVAL 10     /* ticks of waiting per +1 priority */

typedef struct {
    uint32_t quantum;
    int      aging_enabled;
    uint32_t aging_interval;
    uint32_t context_switches;
    uint32_t preemptions;         /* switches forced by the timer        */
    uint32_t aging_boosts;        /* times a priority was raised         */
    uint32_t ticks;               /* ticks seen by the scheduler         */
} sched_stats_t;

void     sched_init(void);

/* ready queue */
void     ready(int pid);              /* make pid READY and enqueue it  */
void     sched_remove(int pid);       /* take pid out of ready queue    */

/* switching */
void     resched(void);               /* run the best READY process     */
void     yield(void);                 /* give the CPU away voluntarily  */
int      sched_tick(void);            /* timer hook, 1 = resched needed */
void     sched_timer_resched(void);   /* resched() called by the timer  */

/* configuration */
int      sched_set_quantum(uint32_t ticks);   /* 0 ok, -1 out of range  */
uint32_t sched_get_quantum(void);
void     sched_set_aging(int enabled, uint32_t interval);

/* info */
void     sched_get_stats(sched_stats_t* s);
void     sched_print(void);

/* context switch support */
void     ctxsw(uint32_t* old_esp, uint32_t new_esp);         /* ctxsw.S */
uint32_t ctx_init_stack(uint32_t stack_top, void (*start)(void));

#endif
