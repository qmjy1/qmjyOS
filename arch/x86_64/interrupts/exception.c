#include "serial.h"
#include "qmjy/process_runtime.h"
#include "qmjy/x86_64_trap.h"
#include "qmjy/user_access.h"
#include "qmjy/smp.h"
#include <stdint.h>

static const char *exception_messages[] = {
    "Division Error", "Debug", "Non-maskable Interrupt", "Breakpoint",
    "Overflow", "Bound Range Exceeded", "Invalid Opcode", "Device Not Available",
    "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS", "Segment Not Present",
    "Stack-Segment Fault", "General Protection Fault", "Page Fault", "Reserved",
    "x87 Floating-Point Exception", "Alignment Check", "Machine Check", "SIMD Floating-Point Exception",
    "Virtualization Exception", "Control Protection Exception", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor Injection Exception", "VMM Communication Exception", "Security Exception", "Reserved"
};

static void panic_putc(char value)
{
    __asm__ volatile("outb %0, %1" :: "a"((uint8_t)value), "Nd"((uint16_t)0xE9));
    if (serial_is_initialized())
        serial_putc(value);
}

static void panic_puts(const char *text)
{
    while (*text) {
        if (*text == '\n')
            panic_putc('\r');
        panic_putc(*text++);
    }
}

static void panic_hex(uint64_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned int i;
    panic_putc('0');
    panic_putc('x');
    for (i = 0; i < 16; ++i)
        panic_putc(digits[(value >> (60U - i * 4U)) & 0x0FU]);
}

static void panic_dec(uint64_t value)
{
    char buffer[21];
    unsigned int i = sizeof(buffer);

    buffer[--i] = '\0';
    do {
        buffer[--i] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U && i > 0U);
    panic_puts(&buffer[i]);
}

/*
 * Serialise the panic dump.  A fault on one CPU while another keeps printing
 * (an AP in its idle loop, for example) used to interleave the two streams byte
 * by byte, which made the vector unreadable and sent the first investigation
 * after the wrong exception.  The lock is best effort: it never waits for a CPU
 * that has already halted.
 */
static volatile int panic_lock;

static void panic_dump_begin(void)
{
    __asm__ volatile("cli" ::: "memory");
    while (__atomic_exchange_n(&panic_lock, 1, __ATOMIC_ACQ_REL) != 0)
        __asm__ volatile("pause" ::: "memory");
}

qm_u64_t exception_handler(qm_x86_64_trap_frame_t *frame)
{
    uint64_t cr2 = 0;
    if (frame == NULL)
        goto kernel_panic;

    /* QM_USERCOPY_R1_20261121: recover only registered kernel copy spans. */
    if (frame->vector == 14U && (frame->cs & 3U) == 0U &&
        qm_usercopy_handle_page_fault(frame))
        return QM_X86_64_TRAP_RESUME;

    /* A CPL3 exception belongs to the current user process, not the kernel. */
    if ((frame->cs & 3U) == 3U) {
        if (qm_process_runtime_fault_current((qm_u32_t)frame->vector) ==
            QM_OK) {
            panic_puts("\n[Ring 3] User process faulted; isolated process terminated.\n");
            return QM_X86_64_TRAP_EXIT_TO_KERNEL;
        }
        panic_puts("\n[Ring 3] User exception could not be contained.\n");
    }

kernel_panic:
    panic_dump_begin();
    panic_puts("\n\n!!! KERNEL PANIC !!!\nException: ");
    if (frame != NULL && frame->vector < 32)
        panic_puts(exception_messages[frame->vector]);
    else
        panic_puts("Unknown");
    {
        qm_smp_cpu_local_t *cpu = qm_smp_cpu_local_current();
        if (cpu != NULL) {
            panic_puts("\nCPU logical="); panic_dec(cpu->logical_id);
            panic_puts(" apic="); panic_hex(cpu->apic_id);
            panic_puts(" current_task="); panic_hex((uint64_t)(uintptr_t)cpu->current_task);
        } else {
            panic_puts("\nCPU logical=<unregistered>");
        }
    }
    if (frame != NULL) {
        panic_puts("\nFrame: ");       panic_hex((uint64_t)(uintptr_t)frame);
        panic_puts("\nVector: ");      panic_hex(frame->vector);
        panic_puts("\nVector Dec: ");  panic_dec(frame->vector);
        panic_puts("\nError Code: ");  panic_hex(frame->error_code);
        panic_puts("\nRIP: ");         panic_hex(frame->rip);
        panic_puts("\nCS: ");          panic_hex(frame->cs);
        panic_puts("\nRFLAGS: ");      panic_hex(frame->rflags);
        if ((frame->cs & 3U) == 3U) {
            panic_puts("\nInterrupted RSP: "); panic_hex(frame->user_rsp);
        } else {
            panic_puts("\nInterrupted RSP: ");
            panic_hex((uint64_t)(uintptr_t)frame + 160U);
        }
        panic_puts("\nRAX: "); panic_hex(frame->rax);
        panic_puts(" RBX: "); panic_hex(frame->rbx);
        panic_puts(" RCX: "); panic_hex(frame->rcx);
        panic_puts(" RDX: "); panic_hex(frame->rdx);
        panic_puts("\nRBP: "); panic_hex(frame->rbp);
        panic_puts(" RSI: "); panic_hex(frame->rsi);
        panic_puts(" RDI: "); panic_hex(frame->rdi);
        panic_puts("\nR8: ");  panic_hex(frame->r8);
        panic_puts(" R9: ");    panic_hex(frame->r9);
        panic_puts(" R10: ");   panic_hex(frame->r10);
        panic_puts(" R11: ");   panic_hex(frame->r11);
        panic_puts("\nR12: "); panic_hex(frame->r12);
        panic_puts(" R13: ");   panic_hex(frame->r13);
        panic_puts(" R14: ");   panic_hex(frame->r14);
        panic_puts(" R15: ");   panic_hex(frame->r15);
    }
    if (frame != NULL && frame->vector == 14) {
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        panic_puts("\nCR2: ");
        panic_hex(cr2);
    }
    panic_puts("\n\nSystem Halted.\n");
    for (;;)
        __asm__ volatile("cli; hlt" ::: "memory");
}
