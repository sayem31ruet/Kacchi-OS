/* ipc.c - Inter-process communication (message passing) for kacchiOS
 *
 * Owner : 2203142
 */
#include "ipc.h"
#include "process.h"
#include "scheduler.h"
#include "kprintf.h"
#include "interrupts.h"

typedef struct {
    message_t q[IPC_QUEUE_LEN];
    int       head;               /* next message to read  */
    int       count;              /* messages in the queue */
} mailbox_t;

static mailbox_t boxes[NPROC];
static uint32_t  n_sent, n_received, n_rejected;

void ipc_init(void) {
    int i;
    for (i = 0; i < NPROC; i++) {
        ipc_reset(i);
    }
    n_sent = n_received = n_rejected = 0;
}

void ipc_reset(int pid) {
    if (pid >= 0 && pid < NPROC) {
        boxes[pid].head  = 0;
        boxes[pid].count = 0;
    }
}

int send(int pid, uint32_t msg) {
    intmask    m = disable();
    mailbox_t* b;
    pcb_t*     p = proc_get(pid);

    if (p == NULL || p->state == PR_TERMINATED) {
        n_rejected++;
        restore(m);
        return IPC_EINVAL;
    }
    b = &boxes[pid];
    if (b->count == IPC_QUEUE_LEN) {
        n_rejected++;
        restore(m);
        return IPC_EFULL;
    }

    b->q[(b->head + b->count) % IPC_QUEUE_LEN].from = currpid;
    b->q[(b->head + b->count) % IPC_QUEUE_LEN].data = msg;
    b->count++;
    n_sent++;

    if (p->state == PR_WAITING) {
        ready(pid);                       /* WAITING -> READY */
        if (p->eff_prio > proctab[currpid].eff_prio) {
            resched();                    /* receiver is more urgent */
        }
    }
    restore(m);
    return IPC_OK;
}

static void take(mailbox_t* b, uint32_t* msg, int* from) {
    message_t* x = &b->q[b->head];
    if (msg)  *msg  = x->data;
    if (from) *from = x->from;
    b->head = (b->head + 1) % IPC_QUEUE_LEN;
    b->count--;
    n_received++;
}

uint32_t receive(int* from) {
    intmask    m = disable();
    mailbox_t* b = &boxes[currpid];
    uint32_t   msg;

    while (b->count == 0) {
        proc_set_state(&proctab[currpid], PR_WAITING);
        resched();                        /* back here once send() wakes us */
    }
    take(b, &msg, from);
    restore(m);
    return msg;
}

int try_receive(uint32_t* msg, int* from) {
    intmask    m = disable();
    mailbox_t* b = &boxes[currpid];
    if (b->count == 0) {
        restore(m);
        return IPC_EEMPTY;
    }
    take(b, msg, from);
    restore(m);
    return IPC_OK;
}

int ipc_pending(int pid) {
    if (pid < 0 || pid >= NPROC) return 0;
    return boxes[pid].count;
}

void ipc_print(void) {
    int i;
    kprintf("IPC: %u sent, %u received, %u rejected (queue length %d)\n",
            n_sent, n_received, n_rejected, IPC_QUEUE_LEN);
    for (i = 0; i < NPROC; i++) {
        if (boxes[i].count > 0 && proc_is_alive(i)) {
            kprintf("  pid %d (%s): %d message(s) pending\n",
                    i, proc_name(i), boxes[i].count);
        }
    }
}
