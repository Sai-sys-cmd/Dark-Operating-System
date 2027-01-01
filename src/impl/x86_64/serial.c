#include "serial.h"
#include "interrupts.h"
#include "keyboard.h"
#include "port.h"

#define COM1 0x3F8
#define LINE_STATUS (COM1 + 5)

static bool present = false;

void serial_init(void) {
    outb(COM1 + 1, 0x00); // no interrupts yet
    outb(COM1 + 3, 0x80); // next two bytes set the speed
    outb(COM1 + 0, 0x01); // 115200 baud
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03); // 8 bits, no parity, 1 stop bit
    outb(COM1 + 2, 0xC7); // turn on and clear the FIFOs

    // Loop the port back to itself and see whether a byte comes through
    outb(COM1 + 4, 0x1E);
    outb(COM1, 0xAE);
    present = inb(COM1) == 0xAE;

    outb(COM1 + 4, 0x0B); // normal operation, interrupts allowed
}

// Terminals send arrow keys as ESC [ A and so on
static void serial_receive(char character) {
    static enum { TEXT, ESCAPE, SEQUENCE } state = TEXT;

    if (state == SEQUENCE) {
        state = TEXT;
        switch (character) {
            case 'A': keyboard_push(KEY_UP); break;
            case 'B': keyboard_push(KEY_DOWN); break;
            case 'C': keyboard_push(KEY_RIGHT); break;
            case 'D': keyboard_push(KEY_LEFT); break;
            case 'H': keyboard_push(KEY_HOME); break;
            case 'F': keyboard_push(KEY_END); break;
        }
        return;
    }

    if (state == ESCAPE) {
        state = character == '[' ? SEQUENCE : TEXT;
        if (state == SEQUENCE) {
            return;
        }
        keyboard_push(KEY_ESCAPE);
    }

    switch (character) {
        case KEY_ESCAPE: state = ESCAPE; break;
        case '\r': keyboard_push('\n'); break;
        case 0x7F: keyboard_push('\b'); break;
        default: keyboard_push(character); break;
    }
}

static void serial_interrupt(void) {
    while (inb(LINE_STATUS) & 1) {
        serial_receive(inb(COM1) & 0x7F);
    }
}

void serial_enable_input(void) {
    if (present) {
        irq_register(IRQ_SERIAL, serial_interrupt);
        outb(COM1 + 1, 0x01);
    }
}

void serial_write(char character) {
    if (!present) {
        return;
    }

    if (character == '\n') {
        serial_write('\r');
    }

    while (!(inb(LINE_STATUS) & 0x20));
    outb(COM1, character);
}

void serial_write_str(const char *str) {
    while (*str) {
        serial_write(*str++);
    }
}
