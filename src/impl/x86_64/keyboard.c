#include "keyboard.h"
#include "interrupts.h"
#include "port.h"
#include "task.h"

#define KEYBOARD_DATA 0x60
#define KEYBOARD_STATUS 0x64

#define SCANCODE_EXTENDED 0xE0
#define SCANCODE_RELEASED 0x80
#define SCANCODE_CTRL 0x1D
#define SCANCODE_LEFT_SHIFT 0x2A
#define SCANCODE_RIGHT_SHIFT 0x36
#define SCANCODE_CAPS_LOCK 0x3A

#define QUEUE_SIZE 256

// US layout, indexed by scancode
static const char keys[] =
    "\0\x1b" "1234567890-=\b\t"
    "qwertyuiop[]\n\0"
    "asdfghjkl;'`\0\\"
    "zxcvbnm,./\0*\0 ";

static const char keys_shifted[] =
    "\0\x1b" "!@#$%^&*()_+\b\t"
    "QWERTYUIOP{}\n\0"
    "ASDFGHJKL:\"~\0|"
    "ZXCVBNM<>?\0*\0 ";

static volatile int queue[QUEUE_SIZE];
static volatile unsigned queue_start = 0;
static volatile unsigned queue_end = 0;

static volatile bool down[256];
static bool extended = false;
static bool caps_lock = false;

void keyboard_push(int key) {
    // Ctrl+C stops the running command. If there isn't one, it's a normal key.
    if (key == CTRL('c') && task_interrupt_foreground()) {
        return;
    }

    if (queue_end - queue_start < QUEUE_SIZE) {
        queue[queue_end % QUEUE_SIZE] = key;
        queue_end++;
        task_wake((void*) queue);
    }
}

static int translate_extended(uint8_t scancode) {
    switch (scancode) {
        case 0x1C: return '\n'; // keypad enter
        case 0x35: return '/';  // keypad slash
        case 0x47: return KEY_HOME;
        case 0x48: return KEY_UP;
        case 0x49: return KEY_PAGE_UP;
        case 0x4B: return KEY_LEFT;
        case 0x4D: return KEY_RIGHT;
        case 0x4F: return KEY_END;
        case 0x50: return KEY_DOWN;
        case 0x51: return KEY_PAGE_DOWN;
        case 0x53: return KEY_DELETE;
        default: return 0;
    }
}

static int translate(uint8_t scancode) {
    if (scancode >= sizeof(keys) - 1) {
        return 0;
    }

    char key = keys[scancode];
    bool letter = key >= 'a' && key <= 'z';

    if (letter && (down[SCANCODE_CTRL] || down[SCANCODE_CTRL | 0x80])) {
        return CTRL(key);
    }

    bool shift = down[SCANCODE_LEFT_SHIFT] || down[SCANCODE_RIGHT_SHIFT];
    if (letter && caps_lock) {
        shift = !shift;
    }

    return shift ? keys_shifted[scancode] : key;
}

static void keyboard_interrupt(void) {
    uint8_t data = inb(KEYBOARD_DATA);

    if (data == SCANCODE_EXTENDED) {
        extended = true;
        return;
    }

    bool released = data & SCANCODE_RELEASED;
    uint8_t scancode = data & ~SCANCODE_RELEASED;
    bool was_extended = extended;
    extended = false;

    down[was_extended ? scancode | 0x80 : scancode] = !released;

    if (released) {
        return;
    }

    if (scancode == SCANCODE_CAPS_LOCK) {
        caps_lock = !caps_lock;
        return;
    }

    int key = was_extended ? translate_extended(scancode) : translate(scancode);
    if (key) {
        keyboard_push(key);
    }
}

void keyboard_init(void) {
    while (inb(KEYBOARD_STATUS) & 1) {
        inb(KEYBOARD_DATA); // drop anything typed before we were ready
    }

    irq_register(IRQ_KEYBOARD, keyboard_interrupt);
}

int keyboard_try_read(void) {
    uint64_t flags = interrupts_save();
    int key = 0;

    if (queue_start != queue_end) {
        key = queue[queue_start % QUEUE_SIZE];
        queue_start++;
    }

    interrupts_restore(flags);
    return key;
}

int keyboard_read(void) {
    // Interrupts stay off between checking and waiting, so a key can't arrive
    // in between and be missed. task_block() lets other tasks run meanwhile.
    uint64_t flags = interrupts_save();
    int key;

    while (!(key = keyboard_try_read())) {
        task_block((void*) queue);
    }

    interrupts_restore(flags);
    return key;
}

bool keyboard_is_down(int scancode) {
    return down[scancode];
}
