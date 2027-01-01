#include "interrupts.h"
#include "panic.h"
#include "port.h"
#include "program.h"
#include "task.h"

#define VECTOR_COUNT 50
#define IRQ_BASE 32

// The two chained interrupt controllers (8259 PICs), 8 IRQs each
#define PIC1_COMMAND 0x20
#define PIC1_DATA 0x21
#define PIC2_COMMAND 0xA0
#define PIC2_DATA 0xA1
#define PIC_EOI 0x20
#define PIC_READ_IN_SERVICE 0x0B

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
};

extern const uint64_t interrupt_stubs[VECTOR_COUNT];

static struct idt_entry idt[VECTOR_COUNT];
static void (*irq_handlers[16])(void);

static void pic_init(void) {
    // By default the PICs use vectors 8-15, which clash with CPU exceptions.
    // Move them to 32-47.
    outb(PIC1_COMMAND, 0x11);
    outb(PIC2_COMMAND, 0x11);
    outb(PIC1_DATA, IRQ_BASE);
    outb(PIC2_DATA, IRQ_BASE + 8);
    outb(PIC1_DATA, 4); // the second PIC hangs off IRQ 2 of the first
    outb(PIC2_DATA, 2);
    outb(PIC1_DATA, 1);
    outb(PIC2_DATA, 1);

    // Mask everything except the link between them; irq_register() unmasks.
    outb(PIC1_DATA, 0xFF & ~(1 << 2));
    outb(PIC2_DATA, 0xFF);
}

// Electrical noise shows up as IRQ 7 or 15 without the PIC marking it as being
// in service. Those must not be acknowledged like real ones.
static bool irq_is_spurious(int irq) {
    if (irq != 7 && irq != 15) {
        return false;
    }

    uint16_t command = irq == 7 ? PIC1_COMMAND : PIC2_COMMAND;
    outb(command, PIC_READ_IN_SERVICE);

    if (inb(command) & 0x80) {
        return false;
    }

    if (irq == 15) {
        outb(PIC1_COMMAND, PIC_EOI); // the first PIC did see a real IRQ 2
    }

    return true;
}

static void irq_handle(int irq) {
    if (irq_is_spurious(irq)) {
        return;
    }

    if (irq_handlers[irq]) {
        irq_handlers[irq]();
    }

    if (irq >= 8) {
        outb(PIC2_COMMAND, PIC_EOI);
    }
    outb(PIC1_COMMAND, PIC_EOI);
}

void interrupts_init(void) {
    for (int i = 0; i < VECTOR_COUNT; i++) {
        uint64_t address = interrupt_stubs[i];

        idt[i] = (struct idt_entry) {
            .offset_low = address & 0xFFFF,
            .offset_mid = address >> 16 & 0xFFFF,
            .offset_high = address >> 32,
            .selector = KERNEL_CODE,
            .ist = i == 8 ? 1 : 0, // double faults get their own stack
            // Present, interrupt gate. Programs may only raise the last one.
            .type = i == VECTOR_SYSCALL ? 0xEE : 0x8E,
        };
    }

    struct {
        uint16_t limit;
        uint64_t base;
    } __attribute__((packed)) pointer = { sizeof(idt) - 1, (uint64_t) idt };

    asm volatile ("lidt %0" : : "m"(pointer));
    pic_init();
}

void irq_register(int irq, void (*handler)(void)) {
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;

    irq_handlers[irq] = handler;
    outb(port, inb(port) & ~(1 << (irq % 8)));
}

// Called from interrupts.asm. Returns the registers to resume with.
struct registers *interrupt_dispatch(struct registers *regs) {
    if (regs->vector < IRQ_BASE) {
        if ((regs->cs & 3) == 3) {
            program_fault(regs); // a program's mistake is only its own problem
        }
        panic_exception(regs);
    }

    if (regs->vector == VECTOR_SYSCALL) {
        syscall_handle(regs);
        return regs;
    }

    if (regs->vector < IRQ_BASE + 16) {
        irq_handle(regs->vector - IRQ_BASE);
    }

    if (regs->vector == IRQ_BASE + IRQ_TIMER || regs->vector == VECTOR_YIELD) {
        return task_schedule(regs);
    }

    return regs;
}
