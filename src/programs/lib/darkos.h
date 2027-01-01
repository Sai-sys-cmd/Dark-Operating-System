#pragma once

// Everything a program can use. A program is a file in src/programs/ with an
// ordinary main(argc, argv), and becomes a command with the same name.
//
// Many functions are named like the kernel's, and share its headers, but these
// ones ask the kernel to do the work (see syscall.h). Available are:

#include "fs.h"       // fs_error
#include "keyboard.h" // keyboard_read, keyboard_try_read, keyboard_is_down
#include "print.h"    // colors, print_char, print_str, print_fmt, print_error, screen_*
#include "string.h"   // all of it
#include "timer.h"    // speaker_on, speaker_off

void exit(int status) __attribute__((noreturn));
void sleep(uint32_t milliseconds);
uint64_t milliseconds(void); // since DarkOS started

// Returns the length of the file, which can be more than fits in the buffer, or
// -fs_status if it failed
int64_t file_read(const char *path, void *buffer, size_t size);
enum fs_status file_write(const char *path, const void *data, size_t length);

int random_between(int low, int high); // both included

// ---- Full screen ------------------------------------------------------------
//
// screen_begin(), then screen_clear() and draw with the others as often as you
// like. Nothing is visible until screen_show().

void screen_clear(void);
void screen_text(int row, int col, const char *text, uint8_t color);
void screen_centered(int row, const char *text, uint8_t color);
void screen_show(void);

// Shows a title and some lines (ending with NULL) on top of what is there, and
// waits for one of the keys. Q and Escape always work too, and return 'q'.
int screen_ask(const char *title, const char *const *lines, const char *keys);
