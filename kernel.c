/* kernel.c - kacchiOS kernel entry, null process and shell
 *
 * Owner : 2203150 (rewritten from the original kacchiOS kernel.c)
 *
 * Boot sequence:
 *   1. serial console
 *   2. GDT / IDT / PIC          (interrupts.c)
 *   3. heap + stack pool        (memory.c, stack.c)
 *   4. process table, scheduler, IPC
 *   5. create the shell process
 *   6. start the timer and the serial-input IRQ, enable interrupts
 *   7. kmain itself continues as the NULL PROCESS (pid 0): it halts the
 *      CPU until the next interrupt whenever nothing else is ready.
 */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "kprintf.h"
#include "interrupts.h"
#include "timer.h"
#include "memory.h"
#include "stack.h"
#include "process.h"
#include "scheduler.h"
#include "ipc.h"
#include "sleep.h"
#include "demo.h"

#define MAX_INPUT   128
#define MAX_ARGS    8
#define SHELL_PRIO  25          /* above all demos, so the shell stays responsive */

/* ---------- keyboard (serial) input ---------- */

#define INPUT_TIMEOUT 500       /* ticks; safety net if an IRQ is ever missed */

static volatile int input_waiter = -1;

/* IRQ4: a character arrived on COM1 -> wake the process waiting for input */
static void serial_irq(void) {
    int pid = input_waiter;
    if (pid >= 0 && proctab[pid].state == PR_SLEEPING) {
        input_waiter = -1;
        ready(pid);             /* SLEEPING -> READY before the timeout */
    }
}

/* Blocks the calling process (SLEEPING, no CPU used) until a key arrives.
 * Interrupts stay off between the check and going to sleep, so a key that
 * arrives in between cannot be missed. */
static char shell_getc(void) {
    intmask m = disable();
    while (!serial_has_data()) {
        input_waiter = currpid;
        sleep_ticks(INPUT_TIMEOUT);
    }
    input_waiter = -1;
    restore(m);
    return serial_getc();
}

/* ---------- shell helpers ---------- */

static void read_line(char* buf, int max) {
    int pos = 0;
    for (;;) {
        char c = shell_getc();
        if (c == '\r' || c == '\n') {
            buf[pos] = '\0';
            serial_puts("\n");
            return;
        } else if ((c == '\b' || c == 0x7F) && pos > 0) {
            pos--;
            serial_puts("\b \b");
        } else if (c >= 32 && c < 127 && pos < max - 1) {
            buf[pos++] = c;
            serial_putc(c);
        }
    }
}

static int split_args(char* line, char* argv[], int max) {
    int argc = 0;
    while (*line && argc < max) {
        while (*line == ' ') *line++ = '\0';
        if (*line == '\0') break;
        argv[argc++] = line;
        while (*line && *line != ' ') line++;
    }
    return argc;
}

static int arg_int(int argc, char* argv[], int i, int* out) {
    return (i < argc) ? str_to_int(argv[i], out) : -1;
}

/* ---------- commands ---------- */

static void cmd_help(void) {
    kprintf("Processes : ps | run <demo> [prio] [arg] | demos | kill <pid>\n");
    kprintf("            suspend <pid> | resume <pid> | prio <pid> <0-31>\n");
    kprintf("            send <pid> <number> | ipc\n");
    kprintf("Scheduler : sched | quantum [ticks] | aging on|off [interval]\n");
    kprintf("Memory    : mem | stacks | malloc <bytes> | free <addr-hex>\n");
    kprintf("Other     : test | trace on|off | uptime | echo <text> | help\n");
}

static uint32_t parse_hex(const char* s) {
    uint32_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    while (*s) {
        char c = *s++;
        if (c >= '0' && c <= '9')      v = v * 16 + (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v = v * 16 + (uint32_t)(c - 'A' + 10);
        else break;
    }
    return v;
}

static void cmd_run(int argc, char* argv[]) {
    int prio = -1, arg = -1, pid;
    if (argc < 2) {
        demo_list();
        return;
    }
    arg_int(argc, argv, 2, &prio);
    arg_int(argc, argv, 3, &arg);
    pid = demo_spawn(argv[1], prio, arg);
    if (pid < 0) kprintf("run: unknown demo or no resources (try 'demos')\n");
    else         kprintf("started '%s' as pid %d (prio %d)\n", argv[1], pid, getprio(pid));
}

static void cmd_pid_action(int argc, char* argv[]) {
    int pid, r = -1;
    if (arg_int(argc, argv, 1, &pid) != 0) {
        kprintf("usage: %s <pid>\n", argv[0]);
        return;
    }
    if (strcmp(argv[0], "kill") == 0) {
        if (pid == getpid()) { kprintf("use 'exit' style demos; the shell will not kill itself\n"); return; }
        r = kill(pid);
    } else if (strcmp(argv[0], "suspend") == 0) {
        if (pid == getpid()) { kprintf("the shell will not suspend itself\n"); return; }
        r = suspend(pid);
    } else if (strcmp(argv[0], "resume") == 0) {
        r = resume(pid);
    }
    kprintf("%s %d: %s\n", argv[0], pid, r == 0 ? "ok" : "failed");
}

static void cmd_prio(int argc, char* argv[]) {
    int pid, prio, old;
    if (arg_int(argc, argv, 1, &pid) || arg_int(argc, argv, 2, &prio)) {
        kprintf("usage: prio <pid> <0-31>\n");
        return;
    }
    old = setprio(pid, prio);
    if (old < 0) kprintf("prio: failed\n");
    else         kprintf("pid %d priority %d -> %d\n", pid, old, prio);
}

static void cmd_quantum(int argc, char* argv[]) {
    int q;
    if (argc < 2) {
        kprintf("time quantum = %u ticks (%u ms)\n", sched_get_quantum(),
                sched_get_quantum() * 1000 / timer_hz());
        return;
    }
    if (arg_int(argc, argv, 1, &q) || q < 0 || sched_set_quantum((uint32_t)q)) {
        kprintf("usage: quantum <%d-%d>\n", QUANTUM_MIN, QUANTUM_MAX);
        return;
    }
    kprintf("time quantum set to %d ticks (%d ms)\n", q, q * 1000 / (int)timer_hz());
}

static void cmd_aging(int argc, char* argv[]) {
    int interval = 0;
    sched_stats_t s;
    if (argc < 2) {
        sched_get_stats(&s);
        kprintf("aging is %s, interval %u ticks\n", s.aging_enabled ? "ON" : "OFF",
                s.aging_interval);
        return;
    }
    arg_int(argc, argv, 2, &interval);
    if (interval < 0) interval = 0;
    if (strcmp(argv[1], "on") == 0)       sched_set_aging(1, (uint32_t)interval);
    else if (strcmp(argv[1], "off") == 0) sched_set_aging(0, (uint32_t)interval);
    else { kprintf("usage: aging on|off [interval]\n"); return; }
    cmd_aging(1, argv);
}

static void cmd_send(int argc, char* argv[]) {
    int pid, val, r;
    if (arg_int(argc, argv, 1, &pid) || arg_int(argc, argv, 2, &val)) {
        kprintf("usage: send <pid> <number>\n");
        return;
    }
    r = send(pid, (uint32_t)val);
    kprintf("send: %s\n", r == IPC_OK ? "ok" : r == IPC_EFULL ? "mailbox full" : "invalid pid");
}

static void cmd_malloc(int argc, char* argv[]) {
    int n;
    void* p;
    if (arg_int(argc, argv, 1, &n) || n <= 0) {
        kprintf("usage: malloc <bytes>\n");
        return;
    }
    p = kmalloc((size_t)n);
    kprintf("kmalloc(%d) = %p\n", n, p);
}

static void cmd_free(int argc, char* argv[]) {
    if (argc < 2) {
        kprintf("usage: free <address in hex>\n");
        return;
    }
    kprintf("kfree: %s\n", kfree((void*)parse_hex(argv[1])) == 0 ? "ok" : "failed");
}

static void cmd_test(void) {
    int f = mem_selftest();
    f += stack_selftest();
    kprintf("Self-test finished: %d failure(s)\n", f);
}

static void execute(int argc, char* argv[]) {
    const char* c = argv[0];

    if (strcmp(c, "help") == 0)            cmd_help();
    else if (strcmp(c, "ps") == 0)         proc_print_table();
    else if (strcmp(c, "run") == 0)        cmd_run(argc, argv);
    else if (strcmp(c, "demos") == 0)      demo_list();
    else if (strcmp(c, "kill") == 0 || strcmp(c, "suspend") == 0 ||
             strcmp(c, "resume") == 0)     cmd_pid_action(argc, argv);
    else if (strcmp(c, "prio") == 0)       cmd_prio(argc, argv);
    else if (strcmp(c, "sched") == 0)      sched_print();
    else if (strcmp(c, "quantum") == 0)    cmd_quantum(argc, argv);
    else if (strcmp(c, "aging") == 0)      cmd_aging(argc, argv);
    else if (strcmp(c, "send") == 0)       cmd_send(argc, argv);
    else if (strcmp(c, "ipc") == 0)        ipc_print();
    else if (strcmp(c, "mem") == 0)        mem_dump(16);
    else if (strcmp(c, "stacks") == 0)     stack_dump();
    else if (strcmp(c, "malloc") == 0)     cmd_malloc(argc, argv);
    else if (strcmp(c, "free") == 0)       cmd_free(argc, argv);
    else if (strcmp(c, "test") == 0)       cmd_test();
    else if (strcmp(c, "trace") == 0) {
        proc_set_trace(argc > 1 && strcmp(argv[1], "on") == 0);
        kprintf("state-transition trace %s\n", proc_get_trace() ? "ON" : "OFF");
    }
    else if (strcmp(c, "uptime") == 0)
        kprintf("uptime: %u ticks (%u ms), %d live processes\n",
                timer_ticks(), timer_ms(), proc_live_count());
    else if (strcmp(c, "echo") == 0) {
        int i;
        for (i = 1; i < argc; i++) kprintf("%s%s", argv[i], i + 1 < argc ? " " : "");
        kprintf("\n");
    }
    else kprintf("unknown command '%s' (type 'help')\n", c);
}

static void shell_main(uint32_t unused) {
    char  line[MAX_INPUT];
    char* argv[MAX_ARGS];
    int   argc;
    (void)unused;

    kprintf("Shell running as pid %d. Type 'help' for commands.\n\n", getpid());
    for (;;) {
        kprintf("kacchiOS> ");
        read_line(line, MAX_INPUT);
        argc = split_args(line, argv, MAX_ARGS);
        if (argc > 0) {
            execute(argc, argv);
        }
    }
}

/* ---------- kernel entry ---------- */

void kmain(void) {
    int shell;

    serial_init();
    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("    kacchiOS - Minimal Baremetal OS\n");
    serial_puts("========================================\n");

    interrupts_init();
    mem_init();
    stack_init(mem_heap_end());
    proc_init();
    sched_init();
    ipc_init();

    kprintf("Heap        : %p - %p (%u KB)\n", (void*)mem_heap_start(),
            (void*)mem_heap_end(), (uint32_t)HEAP_SIZE / 1024);
    kprintf("Stack pool  : %d x %d B\n", MAX_STACKS, STACK_SIZE);
    kprintf("Scheduler   : priority + round robin + aging, quantum %d ticks @ %d Hz\n",
            DEFAULT_QUANTUM, TIMER_HZ);

    shell = create_process("shell", shell_main, 0, SHELL_PRIO);
    kprintf("Null process: pid %d, shell: pid %d\n\n", NULLPROC, shell);

    timer_init(TIMER_HZ);
    irq_register(4, serial_irq);
    irq_unmask(4);
    serial_enable_rx_irq();
    enable();
    yield();                        /* hand the CPU to the shell */

    /* ---- the null process ---- */
    for (;;) {
        __asm__ volatile ("sti; hlt");
    }
}
