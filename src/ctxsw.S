/* ctxsw.S - Context switch for kacchiOS
 *
 * Owner : 2203149
 *
 * void ctxsw(uint32_t *old_esp, uint32_t new_esp);
 *
 * Called from resched() with interrupts disabled.
 *
 * The cdecl ABI lets a function clobber EAX, ECX and EDX, so only the
 * callee-saved registers (EBP, EBX, ESI, EDI) and EFLAGS have to be kept.
 * They are pushed on the *current* stack, the resulting ESP is stored in
 * the old PCB, then we load the new process's ESP and pop its registers in
 * reverse order. The final 'ret' jumps to wherever the new process called
 * ctxsw() from (or to proc_start for a brand-new process).
 *
 * Stack of the old process after the pushes:
 *
 *     28(%esp)  new_esp          (2nd argument)
 *     24(%esp)  old_esp pointer  (1st argument)
 *     20(%esp)  return address
 *     16(%esp)  ebp
 *     12(%esp)  ebx
 *      8(%esp)  esi
 *      4(%esp)  edi
 *      0(%esp)  eflags           <- saved into *old_esp
 */
    .text
    .globl ctxsw
    .type  ctxsw, @function
ctxsw:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushfl

    movl  24(%esp), %eax        /* eax = old_esp pointer */
    movl  28(%esp), %edx        /* edx = new_esp          */
    movl  %esp, (%eax)          /* save old stack pointer */
    movl  %edx, %esp            /* switch stacks          */

    popfl
    popl  %edi
    popl  %esi
    popl  %ebx
    popl  %ebp
    ret
    .size ctxsw, . - ctxsw

    .section .note.GNU-stack,"",@progbits
