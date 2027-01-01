#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
    PRINT_COLOR_BLACK = 0,
    PRINT_COLOR_BLUE = 1,
    PRINT_COLOR_GREEN = 2,
    PRINT_COLOR_CYAN = 3,
    PRINT_COLOR_RED = 4,
    PRINT_COLOR_MAGENTA = 5,
    PRINT_COLOR_BROWN = 6,
    PRINT_COLOR_LIGHT_GRAY = 7,
    PRINT_COLOR_DARK_GRAY = 8,
    PRINT_COLOR_LIGHT_BLUE = 9,
    PRINT_COLOR_LIGHT_GREEN = 10,
    PRINT_COLOR_LIGHT_CYAN = 11,
    PRINT_COLOR_LIGHT_RED = 12,
    PRINT_COLOR_PINK = 13,
    PRINT_COLOR_YELLOW = 14,
    PRINT_COLOR_WHITE = 15,
};

// The top row of the screen is the status bar. The rest is for text.
#define SCREEN_COLS 80
#define SCREEN_ROWS 24

void print_init(void);
void print_clear(void);
void print_char(char character);
void print_str(const char *str);
void print_set_color(uint8_t foreground, uint8_t background);

// Like printf. Knows %d %u %x %c %s %%, widths, and l or z for 64-bit numbers.
void print_fmt(const char *format, ...) __attribute__((format(printf, 1, 2)));
void print_color(uint8_t foreground, const char *format, ...) __attribute__((format(printf, 2, 3)));

// Always goes to the screen, even if the command's output is redirected.
void print_error(const char *format, ...) __attribute__((format(printf, 1, 2)));

// Replaces the current line with a prompt and text that is being typed, and puts
// the cursor `cursor` characters into that text.
void print_edit(const char *prompt, const char *text, size_t length, size_t cursor);

void print_fresh_line(void);  // starts a new line, unless already at the start of one
void print_scroll(int rows); // positive goes back in history
void print_status(const char *left, const char *right);

// One character on the screen, the way the hardware wants it
struct cell {
    uint8_t character;
    uint8_t color; // text color, plus the background color << 4
};

// Full-screen programs. Text printed in the meantime appears afterwards.
void screen_begin(void);
void screen_put(int row, int col, char character, uint8_t color);
void screen_end(void);
