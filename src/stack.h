/* stack.h - Process stack allocator (part of the Memory Manager)
 *
 * Owner : 2203136
 *
 * Every process needs its own kernel stack. Stacks come from a dedicated
 * pool placed right after the heap:
 *
 *   pool_base                                              pool_end
 *   | slot 0 (8 KB) | slot 1 (8 KB) | ... | slot MAX_STACKS-1 |
 *
 * Each slot is either free or owned by one PID. Stacks grow downward, so a
 * process starts with ESP = base + STACK_SIZE (the "top"). The lowest words
 * of every slot hold a canary; if they get overwritten the stack overflowed.
 * The rest of the slot is filled with a known pattern so we can measure how
 * deep a process has ever gone (high-water mark).
 */
#ifndef STACK_H
#define STACK_H

#include "types.h"

#define STACK_SIZE      8192            /* bytes per process stack        */
#define MAX_STACKS      32              /* number of slots in the pool    */
#define STACK_CANARY    0xDEADBEEF      /* overflow detector              */
#define CANARY_WORDS    4               /* canary words at the bottom     */
#define STACK_FILL      0xA5A5A5A5      /* pattern for high-water mark    */
#define STACK_NO_OWNER  (-1)

typedef struct {
    uint32_t pool_base;
    uint32_t pool_end;
    uint32_t slots_total;
    uint32_t slots_used;
    uint32_t allocs;
    uint32_t frees;
    uint32_t overflows;     /* overflows detected at free time */
} stack_stats_t;

void     stack_init(uint32_t pool_start);   /* pool starts at/after this */
void*    stack_alloc(int owner_pid);        /* returns slot base or NULL */
int      stack_free(void* base);            /* 0 ok, -1 invalid/double  */
uint32_t stack_top(void* base);             /* initial ESP for a slot    */

int      stack_check(void* base);           /* 1 = canary intact          */
uint32_t stack_high_water(void* base);      /* max bytes ever used        */
int      stack_owner(void* base);

void     stack_get_stats(stack_stats_t* s);
void     stack_dump(void);
int      stack_selftest(void);              /* returns number of failures */

#endif
