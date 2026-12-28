.section .text
.code64

.global switch_to
.global task_trampoline

.extern task_exit
.extern task_context_switch_saved

# struct context:
#   0: r15
#   8: r14
#  16: r13
#  24: r12
#  32: rbx
#  40: rbp
#  48: return RIP (位于 context 之后，不属于 struct context)

switch_to:
    /* No interrupt may observe the scheduler's half-switched current task. */
    cli
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15

    /*
     * Keep the destination context in callee-saved R13 while the post-save
     * hook finalizes any TASK_BLOCKING -> BLOCKED/READY transition.
     */
    mov %rsi, %r13
    mov %rsp, (%rdi)
    /*
     * Switch to the destination stack before publishing a woken task.  The
     * outgoing stack is now fully parked and no longer touched by this CPU.
     * Align the destination stack for the C hook, then restore its exact saved
     * RSP before popping the destination context.
     */
    mov %r13, %rsp
    and $-16, %rsp
    call task_context_switch_saved
    mov %r13, %rsp

    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret

task_trampoline:
    /* New tasks can first be entered from a timer IRQ context switch. */
    sti
    mov %r13, %rdi
    mov %r12, %rax
    sub $8, %rsp
    call *%rax
    call task_exit

1:
    cli
    hlt
    jmp 1b

.section .note.GNU-stack,"",@progbits
