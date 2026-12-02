/* process.h - Process manager for kacchiOS
 *
 * Owner : 2203137
 *
 * Every process is described by a Process Control Block (PCB) stored in the
 * fixed-size process table proctab[NPROC]. The PID is the index into the
 * table. PID 0 is the null process (the original kacchiOS boot context); it
 * never terminates and runs only when nothing else is ready.
 *
 * States (the three required ones first, extra ones are a bonus):
 *
 *   PR_CURRENT     running on the CPU right now (exactly one process)
 *   PR_READY       runnable, waiting in the scheduler's ready queue
 *   PR_TERMINATED  finished or killed; resources released
 *   PR_WAITING     blocked in receive() until a message arrives  (IPC)
 *   PR_SLEEPING    blocked in sleep for a number of timer ticks
 *   PR_SUSPENDED   stopped by suspend() until resume()
 *   PR_FREE        table slot not in use
 *
 * Legal transitions (enforced by proc_set_state):
 *
 *   FREE       -> READY                       (create)
 *   READY      -> CURRENT                     (dispatch)
 *   CURRENT    -> READY                       (preempt / yield)
 *   CURRENT    -> WAITING | SLEEPING | SUSPENDED
 *   WAITING | SLEEPING | SUSPENDED -> READY   (message / timeout / resume)
 *   READY      -> SUSPENDED
 *   any live   -> TERMINATED                  (exit / kill)
 *   TERMINATED -> FREE                        (slot recycled)
 */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

#define NPROC         32          /* size of the process table        */
#define PNAME_LEN     16
#define NULLPROC      0           /* pid of the null process          */

#define PRIO_MIN      0
#define PRIO_MAX      31
#define PRIO_DEFAULT  10

typedef enum {
    PR_FREE = 0,
    PR_CURRENT,
    PR_READY,
    PR_TERMINATED,
    PR_WAITING,
    PR_SLEEPING,
    PR_SUSPENDED,
    PR_NSTATES
} pstate_t;

typedef void (*proc_entry_t)(uint32_t arg);

typedef struct pcb {
    int          pid;
    pstate_t     state;
    char         name[PNAME_LEN];

    /* CPU context: everything else is saved on the process's own stack */
    uint32_t     esp;

    /* memory */
    void*        stack_base;      /* from stack_alloc(), NULL for pid 0 */
    uint32_t     stack_size;

    /* scheduling (used by scheduler.c) */
    int          prio;            /* base priority, higher = more urgent */
    int          eff_prio;        /* effective priority after aging      */
    uint32_t     wait_ticks;      /* ticks spent READY since enqueued    */
    uint32_t     quantum_left;    /* ticks left in the current slice     */
    uint32_t     cpu_ticks;       /* total ticks spent CURRENT           */
    int          qnext;           /* next pid in ready queue, -1 = end   */

    /* sleeping (used by sleep.c) */
    uint32_t     wake_tick;

    /* bookkeeping */
    proc_entry_t entry;
    uint32_t     arg;
    int          parent;
    uint32_t     created_tick;
    int          exit_code;
} pcb_t;

extern pcb_t proctab[NPROC];
extern int   currpid;

/* ---- core ---- */
void        proc_init(void);
int         create_process(const char* name, proc_entry_t entry,
                           uint32_t arg, int prio);    /* returns pid or -1 */
void        process_exit(int code);                    /* never returns     */
int         kill(int pid);                             /* 0 ok, -1 error    */
int         proc_set_state(pcb_t* p, pstate_t next);   /* 0 ok, -1 illegal  */
void        proc_cleanup(void);                        /* free dead stacks  */

/* ---- utility functions ---- */
int         getpid(void);
pcb_t*      proc_get(int pid);              /* NULL if pid invalid/free */
int         proc_is_alive(int pid);
pstate_t    proc_state(int pid);
const char* proc_name(int pid);
const char* proc_state_name(pstate_t s);
int         getprio(int pid);
int         setprio(int pid, int prio);     /* returns old prio or -1   */
uint32_t    proc_cpu_ticks(int pid);
int         proc_find(const char* name);    /* first live pid or -1     */
int         proc_count(pstate_t s);         /* how many in a state      */
int         proc_live_count(void);
void        proc_print_table(void);
void        proc_set_trace(int on);         /* log state changes (except
                                               caller and null process)  */
int         proc_get_trace(void);

#endif
