/* stack.c - Process stack allocator (part of the Memory Manager)
 *
 * Owner : 2203136
 *
 * Fixed-size slot allocator. Allocation and deallocation are O(MAX_STACKS)
 * and can never fragment, because every stack has the same size.
 */
#include "stack.h"
#include "kprintf.h"
#include "interrupts.h"
#include "process.h"

static uint32_t pool_base;
static int      slot_owner[MAX_STACKS];   /* STACK_NO_OWNER when free */
static uint32_t n_allocs, n_frees, n_overflows;

/* ---------- helpers ---------- */

static uint32_t slot_addr(int i) {
    return pool_base + (uint32_t)i * STACK_SIZE;
}

/* Returns the slot index for a base address, or -1 if it is not a slot. */
static int slot_index(void* base) {
    uint32_t a = (uint32_t)base;
    if (a < pool_base || a >= pool_base + MAX_STACKS * STACK_SIZE) {
        return -1;
    }
    if ((a - pool_base) % STACK_SIZE != 0) {
        return -1;
    }
    return (int)((a - pool_base) / STACK_SIZE);
}

/* ---------- public API ---------- */

void stack_init(uint32_t pool_start) {
    int i;
    pool_base = (pool_start + 4095) & ~4095u;     /* page aligned */
    for (i = 0; i < MAX_STACKS; i++) {
        slot_owner[i] = STACK_NO_OWNER;
    }
    n_allocs = n_frees = n_overflows = 0;
}

void* stack_alloc(int owner_pid) {
    intmask m = disable();
    int i;

    for (i = 0; i < MAX_STACKS; i++) {
        if (slot_owner[i] == STACK_NO_OWNER) {
            uint32_t* w = (uint32_t*)slot_addr(i);
            uint32_t  j;

            slot_owner[i] = owner_pid;
            n_allocs++;

            /* canary at the bottom, fill pattern everywhere else */
            for (j = 0; j < CANARY_WORDS; j++) {
                w[j] = STACK_CANARY;
            }
            for (j = CANARY_WORDS; j < STACK_SIZE / 4; j++) {
                w[j] = STACK_FILL;
            }
            restore(m);
            return (void*)w;
        }
    }
    restore(m);
    return NULL;                                  /* pool exhausted */
}

int stack_free(void* base) {
    intmask m = disable();
    int i = slot_index(base);

    if (i < 0) {
        restore(m);
        kprintf("[stack] free: %p is not a stack slot\n", base);
        return -1;
    }
    if (slot_owner[i] == STACK_NO_OWNER) {
        restore(m);
        kprintf("[stack] free: double free of slot %d\n", i);
        return -1;
    }
    if (!stack_check(base)) {
        n_overflows++;
        kprintf("[stack] WARNING: pid %d overflowed its stack (slot %d)\n",
                slot_owner[i], i);
    }
    slot_owner[i] = STACK_NO_OWNER;
    n_frees++;
    restore(m);
    return 0;
}

uint32_t stack_top(void* base) {
    return (uint32_t)base + STACK_SIZE;
}

int stack_check(void* base) {
    uint32_t* w = (uint32_t*)base;
    uint32_t  j;
    if (slot_index(base) < 0) {
        return 0;
    }
    for (j = 0; j < CANARY_WORDS; j++) {
        if (w[j] != STACK_CANARY) {
            return 0;
        }
    }
    return 1;
}

uint32_t stack_high_water(void* base) {
    uint32_t* w = (uint32_t*)base;
    uint32_t  j;
    if (slot_index(base) < 0) {
        return 0;
    }
    /* first word (from the bottom) that no longer holds the fill pattern */
    for (j = CANARY_WORDS; j < STACK_SIZE / 4; j++) {
        if (w[j] != STACK_FILL) {
            return STACK_SIZE - j * 4;
        }
    }
    return 0;
}

int stack_owner(void* base) {
    int i = slot_index(base);
    return (i < 0) ? STACK_NO_OWNER : slot_owner[i];
}

void stack_get_stats(stack_stats_t* s) {
    int i;
    s->pool_base   = pool_base;
    s->pool_end    = pool_base + MAX_STACKS * STACK_SIZE;
    s->slots_total = MAX_STACKS;
    s->slots_used  = 0;
    for (i = 0; i < MAX_STACKS; i++) {
        if (slot_owner[i] != STACK_NO_OWNER) s->slots_used++;
    }
    s->allocs    = n_allocs;
    s->frees     = n_frees;
    s->overflows = n_overflows;
}

void stack_dump(void) {
    stack_stats_t s;
    int i;
    stack_get_stats(&s);
    kprintf("Stack pool %p - %p : %u/%u slots used, %u B each\n",
            (void*)s.pool_base, (void*)s.pool_end,
            s.slots_used, s.slots_total, (uint32_t)STACK_SIZE);
    kprintf("  allocs=%u frees=%u overflows=%u\n",
            s.allocs, s.frees, s.overflows);
    for (i = 0; i < MAX_STACKS; i++) {
        if (slot_owner[i] != STACK_NO_OWNER) {
            void* b = (void*)slot_addr(i);
            kprintf("  slot %2d  pid %2d  base %p  top %p  used %4u B  canary %s\n",
                    i, slot_owner[i], b, (void*)stack_top(b),
                    stack_high_water(b), stack_check(b) ? "ok" : "BROKEN");
        }
    }
}

/* ---------- self test ---------- */

#define CHECK(cond, msg)                                         \
    do {                                                         \
        if (cond) { kprintf("  [PASS] %s\n", msg); }             \
        else      { kprintf("  [FAIL] %s\n", msg); fails++; }    \
    } while (0)

int stack_selftest(void) {
    int fails = 0;
    void *a, *b, *c;
    stack_stats_t before, after;

    kprintf("Stack allocator self-test\n");
    stack_get_stats(&before);

    a = stack_alloc(getpid());
    b = stack_alloc(getpid());
    CHECK(a != NULL && b != NULL, "allocate two stacks");
    CHECK(a != b && ((uint32_t)a + STACK_SIZE <= (uint32_t)b ||
                     (uint32_t)b + STACK_SIZE <= (uint32_t)a),
          "stacks do not overlap");
    CHECK(stack_top(a) == (uint32_t)a + STACK_SIZE, "top = base + STACK_SIZE");
    CHECK(stack_check(a) && stack_high_water(a) == 0,
          "fresh stack: canary ok, nothing used");

    ((uint32_t*)stack_top(a))[-10] = 0x12345678;   /* simulate usage */
    CHECK(stack_high_water(a) == 40, "high-water mark tracks usage");

    CHECK(stack_free(a) == 0, "free first stack");
    kprintf("  (next line is an expected error)\n");
    CHECK(stack_free(a) == -1, "double free is rejected");
    c = stack_alloc(getpid());
    CHECK(c == a, "freed slot is reused");

    stack_free(b);
    stack_free(c);
    stack_get_stats(&after);
    CHECK(after.slots_used == before.slots_used, "all test slots returned");
    return fails;
}
