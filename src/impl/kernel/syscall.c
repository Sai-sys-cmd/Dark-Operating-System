#include "syscall.h"
#include "fs.h"
#include "keyboard.h"
#include "memory.h"
#include "print.h"
#include "program.h"
#include "string.h"
#include "task.h"
#include "timer.h"

// Programs can pass anything here, so nothing is used before checking it. The
// important one is addresses: without paging_check(), a program could have the
// kernel read or write memory for it that it can't get at itself.

#define REFUSED -FS_REFUSED
#define MAX_SLEEP (24 * 60 * 60 * 1000)

static bool copy_path(char *path, uint64_t address) {
    for (size_t i = 0; i < FS_PATH_MAX; i++) {
        if (!paging_check(address + i, 1, false)) {
            return false;
        }
        path[i] = ((const char*) address)[i];
        if (!path[i]) {
            return true;
        }
    }
    return false;
}

static int64_t print_text(uint64_t address, size_t length, bool error) {
    if (!paging_check(address, length, false)) {
        return REFUSED;
    }

    // In pieces, so other tasks get a turn while a lot is printed
    const char *text = (const char*) address;
    while (length > 0) {
        char part[129];
        size_t size = length < sizeof(part) - 1 ? length : sizeof(part) - 1;

        for (size_t i = 0; i < size; i++) {
            part[i] = text[i] ? text[i] : '?';
        }
        part[size] = '\0';
        if (error) {
            print_error("%s", part);
        } else {
            print_str(part);
        }
        text += size;
        length -= size;
    }
    return 0;
}

static int64_t show_screen(uint64_t address) {
    const struct cell *cells = (const struct cell*) address;

    if (!task_is_foreground() || !paging_check(address, SCREEN_ROWS * SCREEN_COLS * sizeof(struct cell), false)) {
        return REFUSED;
    }
    for (int row = 0; row < SCREEN_ROWS; row++) {
        for (int col = 0; col < SCREEN_COLS; col++, cells++) {
            screen_put(row, col, cells->character, cells->color);
        }
    }
    return 0;
}

static int64_t read_file(uint64_t path_address, uint64_t address, size_t size) {
    char path[FS_PATH_MAX];
    struct buffer data = { 0 };

    if (!copy_path(path, path_address) || !paging_check(address, size, true)) {
        return REFUSED;
    }

    enum fs_status status = fs_read(path, &data);
    int64_t length = data.length;
    if (status == FS_OK) {
        memcpy((void*) address, data.data, data.length < size ? data.length : size);
    }
    buffer_free(&data);
    return status == FS_OK ? length : -(int64_t) status;
}

static int64_t write_file(uint64_t path_address, uint64_t address, size_t length) {
    char path[FS_PATH_MAX];

    if (!copy_path(path, path_address) || !paging_check(address, length, false)) {
        return REFUSED;
    }
    return -(int64_t) fs_write(path, (const void*) address, length, false);
}

static int64_t handle(uint64_t number, uint64_t a, uint64_t b, uint64_t c) {
    // The screen, keyboard and speaker belong to the command in the foreground
    bool foreground = task_is_foreground();

    switch (number) {
        case SYSCALL_EXIT:
            program_exit(a);

        case SYSCALL_PRINT:
        case SYSCALL_PRINT_ERROR:
            return print_text(a, b, number == SYSCALL_PRINT_ERROR);

        case SYSCALL_READ_KEY:
            return !foreground ? REFUSED : a ? keyboard_read() : keyboard_try_read();

        case SYSCALL_KEY_IS_DOWN:
            return !foreground || a > 255 ? REFUSED : keyboard_is_down(a);

        case SYSCALL_SLEEP:
            task_sleep(a < MAX_SLEEP ? a : MAX_SLEEP);
            return 0;

        case SYSCALL_TIME:
            return timer_ticks() * 1000 / TIMER_HZ;

        case SYSCALL_SOUND:
            if (!foreground || (a != 0 && (a < 20 || a > 20000))) {
                return REFUSED;
            }
            if (a) {
                speaker_on(a);
            } else {
                speaker_off();
            }
            return 0;

        case SYSCALL_SCREEN_BEGIN:
            if (!foreground) {
                return REFUSED;
            }
            screen_begin();
            return 0;

        case SYSCALL_SCREEN_SHOW:
            return show_screen(a);

        case SYSCALL_SCREEN_END:
            if (!foreground) {
                return REFUSED;
            }
            screen_end();
            return 0;

        case SYSCALL_FILE_READ:
            return read_file(a, b, c);

        case SYSCALL_FILE_WRITE:
            return write_file(a, b, c);

        default:
            return REFUSED;
    }
}

void syscall_handle(struct registers *regs) {
    interrupts_enable(); // this can take a while, so let other tasks run
    regs->rax = handle(regs->rax, regs->rdi, regs->rsi, regs->rdx);
    interrupts_disable();
}
