#include "interrupts.h"

// The boot code's GDT only has what it takes to reach 64-bit mode. This one
// adds segments for programs, and a TSS. The TSS tells the CPU which stack to
// switch to when it leaves a program, and when it hits a double fault. Without
// the second, overflowing a kernel stack would just reboot the machine.

struct tss {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map;
} __attribute__((packed));

static struct tss tss;
static uint8_t double_fault_stack[8192] __attribute__((aligned(16)));

static uint64_t gdt[] = {
    0,
    0x00AF9A000000FFFF, // 0x08: kernel code, 64-bit
    0x00CF92000000FFFF, // 0x10: kernel data
    0x00CFF2000000FFFF, // 0x18: program data
    0x00AFFA000000FFFF, // 0x20: program code, 64-bit
    0, 0,               // 0x28: TSS, filled in below (takes two entries)
};

void gdt_set_kernel_stack(uint64_t top) {
    tss.rsp[0] = top;
}

void gdt_init(void) {
    uint64_t base = (uint64_t) &tss;
    uint64_t limit = sizeof(tss) - 1;

    tss.ist[0] = (uint64_t) double_fault_stack + sizeof(double_fault_stack);
    tss.io_map = sizeof(tss);

    gdt[5] = limit | (base & 0xFFFFFF) << 16 | (uint64_t) 0x89 << 40 | (base >> 24 & 0xFF) << 56;
    gdt[6] = base >> 32;

    struct {
        uint16_t limit;
        uint64_t base;
    } __attribute__((packed)) pointer = { sizeof(gdt) - 1, (uint64_t) gdt };

    asm volatile (
        "lgdt %0\n"
        // Reload the code segment with a far return
        "pushq $0x08\n"
        "leaq 1f(%%rip), %%rax\n"
        "pushq %%rax\n"
        "lretq\n"
        "1:\n"
        "movw $0x10, %%ax\n"
        "movw %%ax, %%ds\n"
        "movw %%ax, %%es\n"
        "movw %%ax, %%ss\n"
        "movw $0x28, %%ax\n"
        "ltr %%ax\n"
        : : "m"(pointer) : "rax", "memory"
    );
}
