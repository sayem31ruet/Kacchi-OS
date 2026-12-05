#include "interrupts.h"
#include "io.h"
#include "kprintf.h"


typedef struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  gran;
    uint8_t  base_high;
} __attribute__((packed)) gdt_entry_t;

typedef struct {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed)) table_ptr_t;

static gdt_entry_t gdt[3];
static table_ptr_t gdt_ptr;

extern void gdt_flush(table_ptr_t* p);        /* isr.S */

static void gdt_set(int i, uint32_t base, uint32_t limit,
                    uint8_t access, uint8_t gran) {
    gdt[i].base_low  = base & 0xFFFF;
    gdt[i].base_mid  = (base >> 16) & 0xFF;
    gdt[i].base_high = (base >> 24) & 0xFF;
    gdt[i].limit_low = limit & 0xFFFF;
    gdt[i].gran      = ((limit >> 16) & 0x0F) | (gran & 0xF0);
    gdt[i].access    = access;
}

static void gdt_init(void) {
    gdt_set(0, 0, 0, 0, 0);                   /* null descriptor     */
    gdt_set(1, 0, 0xFFFFF, 0x9A, 0xCF);       /* 0x08: ring 0 code   */
    gdt_set(2, 0, 0xFFFFF, 0x92, 0xCF);       /* 0x10: ring 0 data   */
    gdt_ptr.limit = sizeof(gdt) - 1;
    gdt_ptr.base  = (uint32_t)&gdt;
    gdt_flush(&gdt_ptr);
}


typedef struct {
    uint16_t base_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  flags;
    uint16_t base_high;
} __attribute__((packed)) idt_entry_t;

static idt_entry_t idt[256];
static table_ptr_t idt_ptr;

extern uint32_t isr_table[32];                
extern uint32_t irq_table[16];                

static void idt_set(int n, uint32_t handler) {
    idt[n].base_low  = handler & 0xFFFF;
    idt[n].base_high = (handler >> 16) & 0xFFFF;
    idt[n].selector  = KERNEL_CS;
    idt[n].zero      = 0;
    idt[n].flags     = 0x8E;                  
}

static void idt_init(void) {
    int i;
    for (i = 0; i < 32; i++) idt_set(i, isr_table[i]);
    for (i = 0; i < 16; i++) idt_set(IRQ_BASE + i, irq_table[i]);
    idt_ptr.limit = sizeof(idt) - 1;
    idt_ptr.base  = (uint32_t)&idt;
    __asm__ volatile ("lidt %0" : : "m"(idt_ptr));
}

/*  8259 PIC --- */

#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1
#define PIC_EOI    0x20

static void io_wait(void) {
    outb(0x80, 0);
}

static void pic_remap(void) {
    outb(PIC1_CMD, 0x11);  io_wait();         /* ICW1: init + ICW4 */
    outb(PIC2_CMD, 0x11);  io_wait();
    outb(PIC1_DATA, IRQ_BASE);     io_wait(); /* ICW2: vector offsets */
    outb(PIC2_DATA, IRQ_BASE + 8); io_wait();
    outb(PIC1_DATA, 0x04); io_wait();         /* ICW3: slave on IRQ2 */
    outb(PIC2_DATA, 0x02); io_wait();
    outb(PIC1_DATA, 0x01); io_wait();         /* ICW4: 8086 mode */
    outb(PIC2_DATA, 0x01); io_wait();
    outb(PIC1_DATA, 0xFF);                    /* mask everything */
    outb(PIC2_DATA, 0xFF);
}

void irq_unmask(int irq) {
    if (irq < 8) {
        outb(PIC1_DATA, inb(PIC1_DATA) & ~(1 << irq));
    } else {
        outb(PIC2_DATA, inb(PIC2_DATA) & ~(1 << (irq - 8)));
        outb(PIC1_DATA, inb(PIC1_DATA) & ~(1 << 2));   /* cascade */
    }
}

void irq_mask(int irq) {
    if (irq < 8) outb(PIC1_DATA, inb(PIC1_DATA) | (1 << irq));
    else         outb(PIC2_DATA, inb(PIC2_DATA) | (1 << (irq - 8)));
}

/* dispatch - */

static irq_handler_t handlers[16];
static uint32_t      counts[16];

void irq_register(int irq, irq_handler_t handler) {
    if (irq >= 0 && irq < 16) handlers[irq] = handler;
}

uint32_t irq_count(int irq) {
    return (irq >= 0 && irq < 16) ? counts[irq] : 0;
}

void irq_dispatch(uint32_t vector) {
    int irq = (int)vector - IRQ_BASE;

    if (irq < 0 || irq >= 16) return;
    counts[irq]++;

    /* Acknowledge - the handler may context-switch away (timer) and
    the PIC must be ready to deliver the next tick to the new process. */
    if (irq >= 8) outb(PIC2_CMD, PIC_EOI);
    outb(PIC1_CMD, PIC_EOI);

    if (handlers[irq]) handlers[irq]();
}

static const char* exception_names[32] = {
    "Divide by zero", "Debug", "NMI", "Breakpoint", "Overflow",
    "Bound range", "Invalid opcode", "Device not available",
    "Double fault", "Coprocessor overrun", "Invalid TSS",
    "Segment not present", "Stack fault", "General protection fault",
    "Page fault", "Reserved", "x87 FPU error", "Alignment check",
    "Machine check", "SIMD error", "Virtualization", "Control protection",
    "Reserved", "Reserved", "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor injection", "VMM communication", "Security", "Reserved"
};

void exception_handler(regs_t* r) {
    kprintf("\n*** CPU EXCEPTION %u: %s ***\n", r->vector,
            exception_names[r->vector & 31]);
    kprintf("    eip=%p err=%x eflags=%x\n", (void*)r->eip, r->error_code, r->eflags);
    kprintf("    eax=%x ebx=%x ecx=%x edx=%x\n", r->eax, r->ebx, r->ecx, r->edx);
    kprintf("    esi=%x edi=%x ebp=%x\n", r->esi, r->edi, r->ebp);
    kprintf("System halted.\n");
    for (;;) { __asm__ volatile ("cli; hlt"); }
}

void interrupts_init(void) {
    gdt_init();
    pic_remap();
    idt_init();
}
