/* isr.S - Low-level interrupt entry points for kacchiOS
 *
 * Owner : 2203150
 *
 * Every stub pushes the same frame so C code can read it as regs_t:
 *   [error code or 0] [vector] then pusha.
 * Interrupt gates clear IF on entry, so handlers run with interrupts off.
 */
    .text

/* void gdt_flush(table_ptr_t *p) - load GDT and reload segment registers */
    .globl gdt_flush
gdt_flush:
    movl  4(%esp), %eax
    lgdt  (%eax)
    movw  $0x10, %ax
    movw  %ax, %ds
    movw  %ax, %es
    movw  %ax, %fs
    movw  %ax, %gs
    movw  %ax, %ss
    ljmp  $0x08, $1f            /* far jump reloads CS */
1:  ret

/* ---------- CPU exceptions 0..31 ---------- */
/* These vectors push an error code themselves: 8,10,11,12,13,14,17,21,29,30 */
.macro ISR n
    .globl isr\n
isr\n:
    .if (\n == 8) || (\n == 10) || (\n == 11) || (\n == 12) || (\n == 13) || (\n == 14) || (\n == 17) || (\n == 21) || (\n == 29) || (\n == 30)
    .else
    pushl $0                    /* dummy error code */
    .endif
    pushl $\n
    jmp   isr_common
.endm

.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    ISR \n
.endr

isr_common:
    pusha
    cld
    pushl %esp                  /* regs_t* argument */
    call  exception_handler     /* prints and halts */
    addl  $4, %esp
    popa
    addl  $8, %esp
    iret

/* ---------- hardware IRQs 0..15 (vectors 32..47) ---------- */
.macro IRQ n
    .globl irq\n
irq\n:
    pushl $0
    pushl $(32 + \n)
    jmp   irq_common
.endm

.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    IRQ \n
.endr

/* The timer handler may call resched() and switch to another process from
 * inside irq_dispatch. That is fine: this frame stays on the interrupted
 * process's own stack and is unwound when that process runs again. */
irq_common:
    pusha
    cld
    pushl 32(%esp)              /* vector (just above the pusha block) */
    call  irq_dispatch
    addl  $4, %esp
    popa
    addl  $8, %esp
    iret

/* ---------- address tables used by interrupts.c ---------- */
    .data
    .globl isr_table
isr_table:
.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .long isr\n
.endr

    .globl irq_table
irq_table:
.irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    .long irq\n
.endr

    .section .note.GNU-stack,"",@progbits
