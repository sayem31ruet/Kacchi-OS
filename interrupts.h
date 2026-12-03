/* interrupts.h - GDT, IDT, PIC and interrupt control for kacchiOS
 *
 * Owner : 2203150
 *
 * The original kacchiOS runs with interrupts disabled forever, so a
 * process could never be preempted. To support time slices we need:
 *   - our own GDT (the bootloader's one is not guaranteed to be valid)
 *   - an IDT with handlers for CPU exceptions (0-31) and IRQs (32-47)
 *   - the 8259 PIC remapped so IRQ0..15 land on vectors 32..47
 *
 * disable()/restore() protect critical sections: they save EFLAGS, clear
 * IF, and later put the old IF value back (so they nest correctly).
 */
#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include "types.h"

#define KERNEL_CS  0x08
#define KERNEL_DS  0x10
#define IRQ_BASE   32

typedef uint32_t intmask;
typedef void (*irq_handler_t)(void);

static inline intmask disable(void) {
    intmask flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void restore(intmask flags) {
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}

static inline void enable(void) {
    __asm__ volatile ("sti" : : : "memory");
}

static inline int interrupts_enabled(void) {
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0" : "=r"(flags));
    return (flags & 0x200) != 0;
}

/* register snapshot pushed by the stubs in isr.S */
typedef struct {
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;   /* pusha */
    uint32_t vector, error_code;
    uint32_t eip, cs, eflags;                                /* by CPU */
} regs_t;

void interrupts_init(void);          /* GDT + IDT + PIC, IRQs masked */
void irq_register(int irq, irq_handler_t handler);
void irq_unmask(int irq);
void irq_mask(int irq);
uint32_t irq_count(int irq);

/* called from isr.S */
void exception_handler(regs_t* r);
void irq_dispatch(uint32_t vector);

#endif
