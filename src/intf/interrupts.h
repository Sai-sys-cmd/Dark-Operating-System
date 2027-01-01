#pragma once

#include <stdbool.h>
#include <stdint.h>

#define IRQ_TIMER 0
#define IRQ_KEYBOARD 1
#define IRQ_SERIAL 4

// Software interrupt a task raises to give up the CPU.
#define VECTOR_YIELD 48

// Software interrupt a program raises to ask the kernel for something.
#define VECTOR_SYSCALL 49

// Segment selectors, see gdt.c. The 3 is the privilege level programs run at.
#define KERNEL_CODE 0x08
#define KERNEL_DATA 0x10
#define USER_DATA (0x18 | 3)
#define USER_CODE (0x20 | 3)

// What interrupts.asm leaves on the stack, lowest address first.
struct registers {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error_code;
    uint64_t rip, cs, rflags, rsp, ss;
};

void gdt_init(void);
void gdt_set_kernel_stack(uint64_t top); // used when a program is interrupted
void interrupts_init(void);
void irq_register(int irq, void (*handler)(void));

static inline void interrupts_enable(void) {
    asm volatile ("sti" : : : "memory");
}

static inline void interrupts_disable(void) {
    asm volatile ("cli" : : : "memory");
}

// Turn interrupts off and return the old state, for interrupts_restore().
static inline uint64_t interrupts_save(void) {
    uint64_t flags;
    asm volatile ("pushfq; pop %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void interrupts_restore(uint64_t flags) {
    if (flags & (1 << 9)) {
        interrupts_enable();
    }
}
