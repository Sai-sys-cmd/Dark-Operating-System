#include "darkos.h"

// Tries to do things programs must not be able to do. Every one of these should
// end with this program being stopped or refused, and DarkOS carrying on.

#define KERNEL_ADDRESS 0x100000

int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "read";
    volatile uint64_t *kernel = (volatile uint64_t*) KERNEL_ADDRESS;

    if (argc == 1) {
        print_str("Other attacks to try: intruder write, ask, freeze, inject, overflow\n");
    }

    if (str_equal(what, "read")) {
        print_str("Reading the kernel's memory...\n");
        print_fmt("It says %lx.\n", *kernel);

    } else if (str_equal(what, "write")) {
        print_str("Writing over the kernel...\n");
        *kernel = 0;

    } else if (str_equal(what, "ask")) {
        // The kernel can read its own memory, so maybe it does it for us?
        print_str("Asking the kernel to save its own memory in a file...\n");
        enum fs_status status = file_write("/tmp/stolen", (const void*) KERNEL_ADDRESS, 4096);
        if (status == FS_REFUSED) {
            print_str("It refused.\n");
            return 0;
        }

    } else if (str_equal(what, "freeze")) {
        print_str("Turning off interrupts, so nothing else can run...\n");
        asm volatile ("cli");

    } else if (str_equal(what, "inject")) {
        // How many real attacks work: get data in, then run it as code
        print_str("Running code from the stack...\n");
        volatile uint8_t code[] = { 0xC3 }; // return
        ((void (*)(void)) code)();

    } else if (str_equal(what, "overflow")) {
        print_str("Using up the whole stack...\n");
        volatile char *stack = __builtin_frame_address(0);
        while (true) {
            *stack = 0;
            stack -= 1024;
        }

    } else {
        print_error("usage: intruder [read|write|ask|freeze|inject|overflow]\n");
        return 1;
    }

    print_str("That worked. It shouldn't have.\n");
    return 1;
}
