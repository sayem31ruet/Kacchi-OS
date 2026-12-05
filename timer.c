/* timer.c - Programmable Interval Timer (8253/8254 PIT) driver
 *
 * Owner : 2203150
 */
#include "timer.h"
#include "interrupts.h"
#include "scheduler.h"
#include "sleep.h"
#include "io.h"

#define PIT_CH0  0x40
#define PIT_CMD  0x43

static volatile uint32_t ticks;
static uint32_t hz = TIMER_HZ;

/* IRQ0 handler: runs with interrupts disabled, EOI already sent */
static void timer_isr(void) {
    ticks++;
    sleep_tick();                 /* SLEEPING -> READY when due      */
    if (sched_tick()) {           /* quantum over or better process  */
        sched_timer_resched();    /* may switch to another process   */
    }
}

void timer_init(uint32_t freq) {
    uint32_t divisor;
    if (freq == 0) freq = TIMER_HZ;
    hz      = freq;
    divisor = PIT_BASE_FREQ / freq;

    outb(PIT_CMD, 0x36);                       /* ch 0, lo/hi, mode 3 */
    outb(PIT_CH0, divisor & 0xFF);
    outb(PIT_CH0, (divisor >> 8) & 0xFF);

    irq_register(0, timer_isr);
    irq_unmask(0);
}

uint32_t timer_ticks(void) { return ticks; }
uint32_t timer_hz(void)    { return hz; }
uint32_t timer_ms(void)    { return ticks * (1000 / hz); }
