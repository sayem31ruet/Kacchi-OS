/* demo.c - Demo processes used to show the OS features in the video/viva
 *
 * Owner : 2203142
 *
 * Each demo exercises one feature:
 *   counter  - round robin between equal priorities (run two of them)
 *   slice    - prints the length of every time slice it gets (quantum)
 *   hog      - CPU-bound forever; combine with "low" to show aging
 *   low      - low-priority process that reports each time it gets CPU
 *   alloc    - allocates heap memory and exits WITHOUT freeing it;
 *              the process manager reclaims it automatically
 *   ipc      - producer/consumer pair using send()/receive()
 *   sleeper  - SLEEPING state with sleep_ms()
 *   stack    - recursion to show stack usage / high-water mark
 */
#include "demo.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "stack.h"
#include "ipc.h"
#include "sleep.h"
#include "timer.h"
#include "string.h"
#include "kprintf.h"

/* Burn CPU for n ticks of *this process's* CPU time (preemptible). */
static void burn_cpu(uint32_t n) {
    uint32_t start = proc_cpu_ticks(getpid());
    while (proc_cpu_ticks(getpid()) - start < n) {
        __asm__ volatile ("pause");
    }
}

static void demo_counter(uint32_t n) {
    uint32_t i;
    for (i = 1; i <= n; i++) {
        kprintf("  [pid %d %s] count %u/%u (tick %u)\n",
                getpid(), proc_name(getpid()), i, n, timer_ticks());
        burn_cpu(15);
    }
    kprintf("  [pid %d %s] done\n", getpid(), proc_name(getpid()));
}

static void demo_hog(uint32_t report_every) {
    uint32_t next = report_every;
    for (;;) {
        burn_cpu(1);
        if (proc_cpu_ticks(getpid()) >= next) {
            kprintf("  [pid %d hog] still running, cpu=%u ticks\n",
                    getpid(), proc_cpu_ticks(getpid()));
            next += report_every;
        }
    }
}

/* Prints one line per time slice it receives, so the effect of the time
 * quantum is visible: run two of these, then change "quantum" and repeat. */
static void demo_slice(uint32_t total) {
    uint32_t last = timer_ticks(), slice_start = last, slices = 0;
    uint32_t start_cpu = proc_cpu_ticks(getpid());

    while (proc_cpu_ticks(getpid()) - start_cpu < total) {
        uint32_t now = timer_ticks();
        if (now - last > 1) {                     /* we were switched out */
            kprintf("  [pid %d slice] slice %u: ticks %u-%u (%u ticks)\n",
                    getpid(), ++slices, slice_start, last, last - slice_start + 1);
            slice_start = now;
        }
        last = now;
        __asm__ volatile ("pause");
    }
    kprintf("  [pid %d slice] done after %u slices\n", getpid(), slices + 1);
}

static void demo_low(uint32_t rounds) {
    uint32_t i;
    for (i = 1; i <= rounds; i++) {
        kprintf("  [pid %d low] got the CPU (round %u/%u, base prio %d, tick %u)\n",
                getpid(), i, rounds, getprio(getpid()), timer_ticks());
        burn_cpu(3);
    }
    kprintf("  [pid %d low] finished - it was not starved\n", getpid());
}

static void demo_alloc(uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) {
        uint32_t size = 64u << i;
        void* p = kmalloc(size);
        kprintf("  [pid %d alloc] kmalloc(%u) -> %p\n", getpid(), size, p);
    }
    kprintf("  [pid %d alloc] holding %u B; sleeping 5 s (try 'mem' and 'ps')\n",
            getpid(), mem_owned_bytes(getpid()));
    sleep_ms(5000);
    kprintf("  [pid %d alloc] exiting WITHOUT kfree() - watch 'mem' again\n", getpid());
}

static void demo_consumer(uint32_t unused) {
    int from;
    (void)unused;
    for (;;) {
        uint32_t msg = receive(&from);       /* blocks in WAITING */
        if (msg == 0) {
            kprintf("  [pid %d consumer] got stop message, exiting\n", getpid());
            return;
        }
        kprintf("  [pid %d consumer] received %u from pid %d\n", getpid(), msg, from);
    }
}

static void demo_producer(uint32_t consumer) {
    uint32_t i;
    for (i = 1; i <= 5; i++) {
        int r = send((int)consumer, i * 100);
        kprintf("  [pid %d producer] send(%u) to pid %u -> %s\n",
                getpid(), i * 100, consumer, r == IPC_OK ? "ok" : "error");
        sleep_ms(200);
    }
    send((int)consumer, 0);                  /* stop signal */
}

static void demo_ipc(uint32_t prio) {
    int c = create_process("consumer", demo_consumer, 0, (int)prio);
    int p = create_process("producer", demo_producer, (uint32_t)c, (int)prio);
    kprintf("  [pid %d ipc] started consumer pid %d and producer pid %d\n",
            getpid(), c, p);
}

static void demo_sleeper(uint32_t ms) {
    int i;
    for (i = 1; i <= 3; i++) {
        kprintf("  [pid %d sleeper] going to sleep for %u ms (tick %u)\n",
                getpid(), ms, timer_ticks());
        sleep_ms(ms);
        kprintf("  [pid %d sleeper] woke up (tick %u)\n", getpid(), timer_ticks());
    }
}

static uint32_t recurse(uint32_t depth) {
    volatile uint8_t pad[64];
    pad[0] = (uint8_t)depth;
    if (depth == 0) return pad[0];
    return recurse(depth - 1) + pad[0];
}

static void demo_stack(uint32_t depth) {
    pcb_t* me = proc_get(getpid());
    recurse(depth);
    kprintf("  [pid %d stack] recursion depth %u used %u of %u stack bytes, canary %s\n",
            getpid(), depth, stack_high_water(me->stack_base), (uint32_t)STACK_SIZE,
            stack_check(me->stack_base) ? "ok" : "BROKEN");
}

const demo_t demos[] = {
    { "counter", demo_counter, 5,   10, "prints 5 counts; run 2 to see round robin" },
    { "slice",   demo_slice,   40,  10, "prints each time slice; shows the quantum" },
    { "hog",     demo_hog,     200, 15, "CPU-bound forever (kill it when done)"     },
    { "low",     demo_low,     5,   2,  "low priority; survives a hog via aging"     },
    { "alloc",   demo_alloc,   4,   10, "kmalloc without kfree; auto-reclaimed"      },
    { "ipc",     demo_ipc,     12,  10, "producer/consumer with send/receive"        },
    { "sleeper", demo_sleeper, 500, 10, "sleeps 3 x 500 ms (SLEEPING state)"         },
    { "stack",   demo_stack,   40,  10, "recursion; shows stack high-water mark"     },
};
const int demo_count = sizeof(demos) / sizeof(demos[0]);

int demo_spawn(const char* name, int prio, int arg) {
    int i;
    for (i = 0; i < demo_count; i++) {
        if (strcmp(demos[i].name, name) == 0) {
            return create_process(demos[i].name, demos[i].entry,
                                  arg  < 0 ? demos[i].default_arg  : (uint32_t)arg,
                                  prio < 0 ? demos[i].default_prio : prio);
        }
    }
    return -1;
}

void demo_list(void) {
    int i;
    kprintf("Demos (run <name> [prio] [arg]):\n");
    for (i = 0; i < demo_count; i++) {
        kprintf("  %-8s prio %2d arg %4u  %s\n", demos[i].name,
                demos[i].default_prio, demos[i].default_arg, demos[i].help);
    }
}
