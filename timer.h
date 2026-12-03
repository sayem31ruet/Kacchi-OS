/* timer.h - Programmable Interval Timer (8253/8254 PIT) driver
 *
 * Owner : 2203150
 *
 * The PIT fires IRQ0 TIMER_HZ times per second. Each interrupt is one
 * "tick": the timer wakes sleeping processes and asks the scheduler
 * whether the running process has used up its time quantum.
 */
#ifndef TIMER_H
#define TIMER_H

#include "types.h"

#define TIMER_HZ      100            /* 1 tick = 10 ms */
#define PIT_BASE_FREQ 1193182

void     timer_init(uint32_t hz);
uint32_t timer_ticks(void);
uint32_t timer_ms(void);
uint32_t timer_hz(void);

#endif
