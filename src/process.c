
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "stack.h"
#include "ipc.h"
#include "timer.h"
#include "string.h"
#include "kprintf.h"
#include "interrupts.h"

pcb_t proctab[NPROC];
int   currpid = NULLPROC;

static int trace_on     = 0;
static int trace_ignore = -1;    

static const char* state_names[PR_NSTATES] = {
    "FREE", "CURRENT", "READY", "TERMINATED", "WAITING", "SLEEPING", "SUSPENDED"
};

/* legal[from][to] = 1 if the transition is allowed */
static const uint8_t legal[PR_NSTATES][PR_NSTATES] = {
    /*            FREE CUR RDY TERM WAIT SLP SUSP */
    /* FREE   */ { 0,   0,  1,  0,   0,   0,  0 },
    /* CURRENT*/ { 0,   0,  1,  1,   1,   1,  1 },
    /* READY  */ { 0,   1,  0,  1,   0,   0,  1 },
    /* TERM   */ { 1,   0,  0,  0,   0,   0,  0 },
    /* WAITING*/ { 0,   0,  1,  1,   0,   0,  0 },
    /* SLEEP  */ { 0,   0,  1,  1,   0,   0,  0 },
    /* SUSP   */ { 0,   0,  1,  1,   0,   0,  0 },
};

/* ---------- state transitions ---------- */

int proc_set_state(pcb_t* p, pstate_t next) {
    pstate_t cur = p->state;
    if (next >= PR_NSTATES || !legal[cur][next]) {
        kprintf("[proc] illegal transition pid %d: %s -> %s\n",
                p->pid, state_names[cur],
                next < PR_NSTATES ? state_names[next] : "?");
        return -1;
    }
    /* the tracer itself (the shell) and the null process are skipped, they
     * change state on every key press and would hide everything else */
    if (trace_on && p->pid != trace_ignore && p->pid != NULLPROC) {
        kprintf("[trace] pid %d %-8s %s -> %s\n",
                p->pid, p->name, state_names[cur], state_names[next]);
    }
    p->state = next;
    return 0;
}

/* ---------- initialisation ---------- */

void proc_init(void) {
    int i;
    pcb_t* n;

    for (i = 0; i < NPROC; i++) {
        memset(&proctab[i], 0, sizeof(pcb_t));
        proctab[i].pid   = i;
        proctab[i].state = PR_FREE;
        proctab[i].qnext = -1;
    }

    /* The code that is running right now (kmain) becomes the null process.
     * It already has a stack (the 16 KB boot stack in boot.S). */
    n = &proctab[NULLPROC];
    strncpy(n->name, "null", PNAME_LEN);
    n->state      = PR_CURRENT;
    n->prio       = PRIO_MIN;
    n->eff_prio   = PRIO_MIN;
    n->stack_base = NULL;
    n->stack_size = 16384;
    n->parent     = -1;
    currpid       = NULLPROC;
}

/* ---------- creation ---------- */

/* Every new process starts here (see ctx_init_stack in scheduler.c).
 * It runs on the new process's own stack with interrupts still disabled
 * from resched(). */
static void proc_start(void) {
    pcb_t* p = &proctab[currpid];
    proc_cleanup();             /* the process we switched away from may be dead */
    enable();
    p->entry(p->arg);
    process_exit(0);            /* entry returned normally */
}

static int find_free_slot(void) {
    int i;
    for (i = 1; i < NPROC; i++) {             /* prefer never-used slots */
        if (proctab[i].state == PR_FREE) return i;
    }
    for (i = 1; i < NPROC; i++) {             /* then recycle dead ones  */
        if (proctab[i].state == PR_TERMINATED && proctab[i].stack_base == NULL) {
            proc_set_state(&proctab[i], PR_FREE);
            return i;
        }
    }
    return -1;
}

int create_process(const char* name, proc_entry_t entry, uint32_t arg, int prio) {
    intmask m;
    int     pid;
    pcb_t*  p;
    void*   stack;

    if (entry == NULL) {
        return -1;
    }
    if (prio < PRIO_MIN) prio = PRIO_MIN;
    if (prio > PRIO_MAX) prio = PRIO_MAX;

    m = disable();
    proc_cleanup();

    pid = find_free_slot();
    if (pid < 0) {
        restore(m);
        kprintf("[proc] create: process table full\n");
        return -1;
    }
    stack = stack_alloc(pid);
    if (stack == NULL) {
        restore(m);
        kprintf("[proc] create: no free stack\n");
        return -1;
    }

    p = &proctab[pid];
    memset(p, 0, sizeof(pcb_t));
    p->pid          = pid;
    p->state        = PR_FREE;
    strncpy(p->name, name ? name : "proc", PNAME_LEN);
    p->stack_base   = stack;
    p->stack_size   = STACK_SIZE;
    p->prio         = prio;
    p->eff_prio     = prio;
    p->qnext        = -1;
    p->entry        = entry;
    p->arg          = arg;
    p->parent       = currpid;
    p->created_tick = timer_ticks();

    /* build the first context so ctxsw() "returns" into proc_start */
    p->esp = ctx_init_stack(stack_top(stack), proc_start);

    ipc_reset(pid);
    ready(pid);                 /* FREE -> READY, joins the ready queue */

    restore(m);
    return pid;
}

/* ---------- termination ---------- */

/* Release everything except the stack. The stack of the *running* process
 * cannot be freed while we are still executing on it, so proc_cleanup()
 * frees it after the next context switch. */
static void release_resources(pcb_t* p) {
    mem_free_owner(p->pid);     /* heap blocks the process forgot */
    ipc_reset(p->pid);
}

void process_exit(int code) {
    pcb_t* p;
    disable();                  /* never re-enabled for this process */

    p = &proctab[currpid];
    if (p->pid == NULLPROC) {
        kprintf("[proc] the null process cannot exit\n");
        enable();
        return;
    }
    p->exit_code = code;
    release_resources(p);
    proc_set_state(p, PR_TERMINATED);
    resched();                  /* picks another process, never comes back */

    for (;;) { __asm__ volatile ("hlt"); }
}

int kill(int pid) {
    intmask m;
    pcb_t*  p;

    if (pid == NULLPROC) {
        kprintf("[proc] kill: refusing to kill the null process\n");
        return -1;
    }
    m = disable();
    p = proc_get(pid);
    if (p == NULL || p->state == PR_TERMINATED) {
        restore(m);
        return -1;
    }
    if (pid == currpid) {
        restore(m);
        process_exit(-1);       /* does not return */
    }
    if (p->state == PR_READY) {
        sched_remove(pid);
    }
    p->exit_code = -1;
    release_resources(p);
    proc_set_state(p, PR_TERMINATED);
    proc_cleanup();             /* not running, so its stack can go now */
    restore(m);
    return 0;
}

/* Free the stacks of terminated processes. Safe to call any time we are
 * not running on one of those stacks. */
void proc_cleanup(void) {
    intmask m = disable();
    int i;
    for (i = 1; i < NPROC; i++) {
        pcb_t* p = &proctab[i];
        if (p->state == PR_TERMINATED && p->stack_base != NULL && i != currpid) {
            stack_free(p->stack_base);
            p->stack_base = NULL;
        }
    }
    restore(m);
}

/* ---------- utility functions ---------- */

int getpid(void) {
    return currpid;
}

pcb_t* proc_get(int pid) {
    if (pid < 0 || pid >= NPROC || proctab[pid].state == PR_FREE) {
        return NULL;
    }
    return &proctab[pid];
}

int proc_is_alive(int pid) {
    pcb_t* p = proc_get(pid);
    return p != NULL && p->state != PR_TERMINATED;
}

pstate_t proc_state(int pid) {
    if (pid < 0 || pid >= NPROC) return PR_FREE;
    return proctab[pid].state;
}

const char* proc_name(int pid) {
    pcb_t* p = proc_get(pid);
    return p ? p->name : "?";
}

const char* proc_state_name(pstate_t s) {
    return (s < PR_NSTATES) ? state_names[s] : "?";
}

int getprio(int pid) {
    pcb_t* p = proc_get(pid);
    return p ? p->prio : -1;
}

int setprio(int pid, int prio) {
    intmask m;
    pcb_t*  p;
    int     old;

    if (prio < PRIO_MIN || prio > PRIO_MAX || pid == NULLPROC) {
        return -1;
    }
    m = disable();
    p = proc_get(pid);
    if (p == NULL || p->state == PR_TERMINATED) {
        restore(m);
        return -1;
    }
    old         = p->prio;
    p->prio     = prio;
    p->eff_prio = prio;
    restore(m);
    return old;
}

uint32_t proc_cpu_ticks(int pid) {
    pcb_t* p = proc_get(pid);
    return p ? p->cpu_ticks : 0;
}

int proc_find(const char* name) {
    int i;
    for (i = 0; i < NPROC; i++) {
        if (proc_is_alive(i) && strcmp(proctab[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int proc_count(pstate_t s) {
    int i, n = 0;
    for (i = 0; i < NPROC; i++) {
        if (proctab[i].state == s) n++;
    }
    return n;
}

int proc_live_count(void) {
    int i, n = 0;
    for (i = 0; i < NPROC; i++) {
        if (proc_is_alive(i)) n++;
    }
    return n;
}

void proc_print_table(void) {
    int i;
    kprintf("PID NAME            STATE       PRIO EFF  CPU(ticks) PARENT STACK(B) HEAP(B)\n");
    for (i = 0; i < NPROC; i++) {
        pcb_t* p = &proctab[i];
        if (p->state == PR_FREE) continue;
        kprintf("%3d %-15s %-11s %4d %3d  %10u %6d %8u %7u\n",
                p->pid, p->name, state_names[p->state], p->prio, p->eff_prio,
                p->cpu_ticks, p->parent,
                p->stack_base ? stack_high_water(p->stack_base) : 0,
                mem_owned_bytes(p->pid));
    }
    kprintf("live: %d  ready: %d  waiting: %d  sleeping: %d  suspended: %d  terminated: %d\n",
            proc_live_count(), proc_count(PR_READY), proc_count(PR_WAITING),
            proc_count(PR_SLEEPING), proc_count(PR_SUSPENDED),
            proc_count(PR_TERMINATED));
}

void proc_set_trace(int on) {
    trace_on     = on;
    trace_ignore = currpid;
}
int  proc_get_trace(void)   { return trace_on; }
