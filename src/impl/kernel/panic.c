#include "panic.h"
#include "memory.h"
#include "port.h"
#include "power.h"
#include "print.h"
#include "symbols.h"
#include "task.h"
#include "timer.h"

#define VECTOR_DOUBLE_FAULT 8
#define VECTOR_PAGE_FAULT 14
#define SCANCODE_R 0x13

static const char *const exception_names[32] = {
    [0] = "Division by zero",
    [1] = "Debug",
    [2] = "Non-maskable interrupt",
    [3] = "Breakpoint",
    [4] = "Overflow",
    [5] = "Bound range exceeded",
    [6] = "Invalid instruction",
    [7] = "FPU not available",
    [8] = "Double fault",
    [10] = "Invalid TSS",
    [11] = "Segment not present",
    [12] = "Stack segment fault",
    [13] = "General protection fault",
    [14] = "Page fault",
    [16] = "FPU error",
    [17] = "Misaligned access",
    [18] = "Machine check",
    [19] = "SIMD error",
};

static void begin(void) {
    static bool panicking = false;

    interrupts_disable();
    if (panicking) {
        // The panic screen itself crashed. Don't make it worse.
        while (true) {
            asm volatile ("hlt");
        }
    }
    panicking = true;

    task_current()->output = NULL;
    speaker_off();
    screen_end();
    print_set_color(PRINT_COLOR_LIGHT_GRAY, PRINT_COLOR_BLACK);
    print_color(PRINT_COLOR_LIGHT_RED, "\n*** DarkOS crashed ***\n\n");
}

static void print_location(uint64_t address) {
    uint64_t offset;
    const char *name = symbols_find(address, &offset);

    if (name) {
        print_fmt("  %016lx  %s+0x%lx\n", address, name, offset);
    } else {
        print_fmt("  %016lx  ?\n", address);
    }
}

static bool is_valid_frame(uint64_t frame) {
    return frame >= PAGE_SIZE && frame % 8 == 0 && frame < 4ull * 1024 * 1024 * 1024 - 16;
}

// Every function starts by saving the caller's rbp and pointing rbp at it,
// which makes the stack a linked list of calls.
static void print_backtrace(uint64_t frame) {
    for (int i = 0; i < 8 && is_valid_frame(frame); i++) {
        const uint64_t *values = (const uint64_t*) frame;

        if (!values[1]) {
            break;
        }
        print_location(values[1]);
        if (values[0] <= frame) {
            break; // callers are always further up
        }
        frame = values[0];
    }
}

static void finish(void) __attribute__((noreturn));
static void finish(void) {
    print_str("\nFiles changed since the last sync are lost. Press R to restart.\n");

    while (!((inb(0x64) & 1) && inb(0x60) == SCANCODE_R));
    power_restart();
}

void panic(const char *message) {
    begin();
    print_fmt("%s\nTask: %s (%d)\n\nCalled from:\n", message, task_current()->name, task_current()->id);
    print_backtrace((uint64_t) __builtin_frame_address(0));
    finish();
}

void panic_exception(struct registers *regs) {
    uint64_t address;
    asm volatile ("mov %%cr2, %0" : "=r"(address));

    begin();
    const char *name = exception_names[regs->vector] ? exception_names[regs->vector] : "Unknown exception";
    struct task *task = task_current();
    uint64_t stack = (uint64_t) task->stack;

    if (regs->vector == VECTOR_DOUBLE_FAULT && stack && address >= stack && address < stack + PAGE_SIZE) {
        name = "Stack overflow";
    }

    print_fmt("%s (exception %lu, error code %lu)\n", name, regs->vector, regs->error_code);
    if (regs->vector == VECTOR_PAGE_FAULT) {
        print_fmt("Tried to %s address 0x%lx\n", regs->error_code & 2 ? "write to" : "read from", address);
    }
    print_fmt("Task: %s (%d)\n\n", task->name, task->id);

    print_fmt("rax %016lx  rbx %016lx  rcx %016lx\n", regs->rax, regs->rbx, regs->rcx);
    print_fmt("rdx %016lx  rsi %016lx  rdi %016lx\n", regs->rdx, regs->rsi, regs->rdi);
    print_fmt("rbp %016lx  rsp %016lx  rip %016lx\n", regs->rbp, regs->rsp, regs->rip);

    print_str("\nHappened in:\n");
    print_location(regs->rip);
    print_backtrace(regs->rbp);
    finish();
}
