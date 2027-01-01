#include "power.h"
#include "interrupts.h"
#include "port.h"

void power_off(void) {
    // Real machines need an ACPI driver to turn off. Emulators have shortcuts.
    outw(0x604, 0x2000);  // QEMU
    outw(0xB004, 0x2000); // Bochs and old QEMU
    outw(0x4004, 0x3400); // VirtualBox
}

void power_restart(void) {
    interrupts_disable();

    // The keyboard controller can pull the CPU's reset line
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++);
    outb(0x64, 0xFE);
    for (int i = 0; i < 100000; i++) {
        inb(0x80);
    }

    // If that did nothing, crash without a way to handle it, which also resets
    struct {
        uint16_t limit;
        uint64_t base;
    } __attribute__((packed)) nothing = { 0, 0 };
    asm volatile ("lidt %0; int3" : : "m"(nothing));

    while (true);
}
