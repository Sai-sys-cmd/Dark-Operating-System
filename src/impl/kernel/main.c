#include "commands.h"
#include "disk.h"
#include "fs.h"
#include "interrupts.h"
#include "keyboard.h"
#include "memory.h"
#include "multiboot.h"
#include "panic.h"
#include "print.h"
#include "program.h"
#include "serial.h"
#include "shell.h"
#include "store.h"
#include "string.h"
#include "symbols.h"
#include "task.h"
#include "timer.h"

extern char boot_stack_guard[];

// Keeps the status bar up to date, whatever else is running
static void clock_run(void *unused) {
    (void) unused;

    while (true) {
        char left[SCREEN_COLS];
        char right[SCREEN_COLS];
        struct datetime now = clock_now();
        uint64_t uptime = timer_ticks() / TIMER_HZ;

        str_format(left, sizeof(left), "DarkOS   up %lu:%02lu:%02lu   memory %zu/%zu MiB",
            uptime / 3600, uptime / 60 % 60, uptime % 60,
            pages_used() * PAGE_SIZE >> 20, pages_total() * PAGE_SIZE >> 20);
        str_format(right, sizeof(right), "%d-%02d-%02d %02d:%02d:%02d",
            now.year, now.month, now.day, now.hour, now.minute, now.second);

        print_status(left, right);
        task_sleep(250);
    }
}

static void print_banner(void) {
    print_set_color(PRINT_COLOR_RED, PRINT_COLOR_BLACK);
    print_str("========================================\n");
    print_str("||          Welcome to DarkOS         ||\n");
    print_str("||        Created by Sai-Sys-Cmd      ||\n");
    print_str("========================================\n\n");
    print_set_color(PRINT_COLOR_LIGHT_GRAY, PRINT_COLOR_BLACK);
}

void kernel_main(const struct multiboot_info *info) {
    serial_init();
    print_init();
    tasks_init();
    gdt_init();
    interrupts_init();
    symbols_init(info);
    pages_init(info);
    paging_init();
    paging_set_guard(boot_stack_guard, true);

    timer_init();
    keyboard_init();
    serial_enable_input();
    interrupts_enable();

    fs_init();
    disk_init();
    store_init();
    programs_install(info);

    print_banner();
    print_system_information();
    print_str("\nType 'help' for a list of commands.\n\n");

    if (!task_create("clock", clock_run, NULL) || !task_create("shell", shell_run, NULL)) {
        panic("Not enough memory to start");
    }

    // From here on this is the idle task: sleep until something happens, then
    // let whoever was waiting for it continue.
    while (true) {
        task_cleanup();
        task_yield();
        asm volatile ("hlt");
    }
}
