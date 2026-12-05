/* sleep.h - Extra process states: SLEEPING and SUSPENDED
 *
 * Owner : 2203142
 *
 *   sleep_ticks(n) / sleep_ms(ms)   CURRENT -> SLEEPING, the timer moves
 *                                   the process back to READY when its
 *                                   wake-up tick is reached.
 *   suspend(pid)                    CURRENT/READY -> SUSPENDED
 *   resume(pid)                     SUSPENDED -> READY
 */
#ifndef SLEEP_H
#define SLEEP_H

#include "types.h"

int  sleep_ticks(uint32_t ticks);     /* 0 = just yield              */
int  sleep_ms(uint32_t ms);
void sleep_tick(void);                /* timer hook: wake sleepers   */

int  suspend(int pid);                /* 0 ok, -1 error              */
int  resume(int pid);                 /* 0 ok, -1 error              */

#endif
