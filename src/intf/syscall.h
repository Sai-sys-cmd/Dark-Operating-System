#pragma once

// What programs can ask the kernel for. The number goes in rax and arguments
// in rdi, rsi and rdx. The result comes back in rax, and is negative if the
// request was refused.

enum {
    SYSCALL_EXIT,         // status
    SYSCALL_PRINT,        // text, length
    SYSCALL_PRINT_ERROR,  // text, length; not affected by pipes
    SYSCALL_READ_KEY,     // whether to wait -> key, or 0
    SYSCALL_KEY_IS_DOWN,  // scancode -> 0 or 1
    SYSCALL_SLEEP,        // milliseconds
    SYSCALL_TIME,         // -> milliseconds since DarkOS started
    SYSCALL_SOUND,        // frequency, or 0 for silence
    SYSCALL_SCREEN_BEGIN, // take over the screen
    SYSCALL_SCREEN_SHOW,  // struct cell[SCREEN_ROWS][SCREEN_COLS]
    SYSCALL_SCREEN_END,
    SYSCALL_FILE_READ,    // path, buffer, size -> length of the file, or -fs_status
    SYSCALL_FILE_WRITE,   // path, data, length -> 0, or -fs_status
};
