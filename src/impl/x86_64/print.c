#include "print.h"
#include "buffer.h"
#include "port.h"
#include "serial.h"
#include "string.h"
#include "task.h"

#define HISTORY_ROWS 512
#define VGA_INDEX 0x3D4
#define VGA_DATA 0x3D5

static volatile struct cell *const vga = (volatile struct cell*) 0xb8000;

// All text lives in this ring of rows. The screen shows a window into it.
static struct cell history[HISTORY_ROWS][SCREEN_COLS];
static size_t first = 0;    // which row of history is at the top of the screen
static size_t scrolled = 0; // how many rows the user has scrolled back

static size_t row = 0; // cursor position on the screen
static size_t col = 0;
static uint8_t color = PRINT_COLOR_LIGHT_GRAY;
static bool full_screen = false;

static struct cell *history_row(size_t index) {
    return history[index % HISTORY_ROWS];
}

static void clear_row(size_t index) {
    for (size_t i = 0; i < SCREEN_COLS; i++) {
        history_row(index)[i] = (struct cell) { ' ', PRINT_COLOR_LIGHT_GRAY };
    }
}

static void draw_cell(size_t r, size_t c) {
    if (!full_screen) {
        struct cell cell = history_row(first - scrolled + r)[c];
        vga[SCREEN_COLS * (r + 1) + c] = cell;
    }
}

static void draw_all(void) {
    for (size_t r = 0; r < SCREEN_ROWS; r++) {
        for (size_t c = 0; c < SCREEN_COLS; c++) {
            draw_cell(r, c);
        }
    }
}

static void draw_cursor(void) {
    size_t position = SCREEN_COLS * (row + 1) + (col < SCREEN_COLS ? col : SCREEN_COLS - 1);

    if (full_screen || scrolled) {
        position = SCREEN_COLS * (SCREEN_ROWS + 1); // off the screen
    }

    outb(VGA_INDEX, 0x0E);
    outb(VGA_DATA, position >> 8);
    outb(VGA_INDEX, 0x0F);
    outb(VGA_DATA, position & 0xFF);
}

static void set_scroll(size_t rows) {
    if (scrolled != rows) {
        scrolled = rows;
        draw_all();
    }
}

static void put_newline(void) {
    col = 0;

    if (row < SCREEN_ROWS - 1) {
        row++;
        return;
    }

    first++;
    clear_row(first + SCREEN_ROWS - 1);
    draw_all();
}

static void put_cell(char character) {
    if (col >= SCREEN_COLS) {
        put_newline();
    }

    history_row(first + row)[col] = (struct cell) { character, color };
    draw_cell(row, col);
    col++;
}

static void put_console(char character) {
    set_scroll(0);

    if (character == '\n') {
        serial_write('\n');
        put_newline();
    } else if (character == '\t') {
        do {
            put_console(' ');
        } while (col % 8 != 0);
    } else {
        // Raw control codes would garble the terminal on the serial port
        char shown = (unsigned char) character < ' ' || character == 0x7F ? '?' : character;
        serial_write(shown);
        put_cell(shown);
    }
}

// Commands print without knowing whether a pipe or file is collecting it
static void put(char character, void *unused) {
    (void) unused;
    struct buffer *output = task_current()->output;

    if (output) {
        buffer_append(output, &character, 1);
    } else {
        put_console(character);
    }
}

static void put_error(char character, void *unused) {
    (void) unused;
    put_console(character);
}

void print_init(void) {
    for (size_t i = 0; i < HISTORY_ROWS; i++) {
        clear_row(i);
    }

    // A two line high cursor at the bottom of the cell
    outb(VGA_INDEX, 0x0A);
    outb(VGA_DATA, 14);
    outb(VGA_INDEX, 0x0B);
    outb(VGA_DATA, 15);

    draw_all();
    draw_cursor();
}

void print_clear(void) {
    preempt_disable();
    first += SCREEN_ROWS; // what was on the screen stays in the history
    scrolled = 0;
    row = 0;
    col = 0;

    for (size_t i = 0; i < SCREEN_ROWS; i++) {
        clear_row(first + i);
    }

    serial_write_str("\x1b[2J\x1b[H");
    draw_all();
    draw_cursor();
    preempt_enable();
}

void print_char(char character) {
    preempt_disable();
    put(character, NULL);
    draw_cursor();
    preempt_enable();
}

void print_str(const char *str) {
    preempt_disable();
    while (*str) {
        put(*str++, NULL);
    }
    draw_cursor();
    preempt_enable();
}

void print_set_color(uint8_t foreground, uint8_t background) {
    color = foreground | background << 4;
}

void print_fmt(const char *format, ...) {
    va_list args;
    va_start(args, format);
    preempt_disable();
    str_vformat(put, NULL, format, args);
    draw_cursor();
    preempt_enable();
    va_end(args);
}

void print_color(uint8_t foreground, const char *format, ...) {
    va_list args;
    va_start(args, format);
    preempt_disable();
    uint8_t old_color = color;
    color = foreground | (color & 0xF0);
    str_vformat(put, NULL, format, args);
    color = old_color;
    draw_cursor();
    preempt_enable();
    va_end(args);
}

void print_error(const char *format, ...) {
    va_list args;
    va_start(args, format);
    preempt_disable();
    uint8_t old_color = color;
    color = PRINT_COLOR_LIGHT_RED;
    str_vformat(put_error, NULL, format, args);
    color = old_color;
    draw_cursor();
    preempt_enable();
    va_end(args);
}

static void serial_move_to(size_t column) {
    char sequence[16];
    serial_write('\r');

    if (column > 0) {
        str_format(sequence, sizeof(sequence), "\x1b[%zuC", column);
        serial_write_str(sequence);
    }
}

void print_fresh_line(void) {
    preempt_disable();
    if (col > 0) {
        print_char('\n');
    }
    preempt_enable();
}

void print_edit(const char *prompt, const char *text, size_t length, size_t cursor) {
    preempt_disable();
    uint8_t old_color = color;
    set_scroll(0);
    col = 0;
    serial_write('\r');

    color = PRINT_COLOR_LIGHT_RED;
    for (; *prompt && col < SCREEN_COLS; prompt++) {
        serial_write(*prompt);
        put_cell(*prompt);
    }
    color = old_color;

    size_t column = col;
    for (size_t i = 0; i < length && col < SCREEN_COLS; i++) {
        serial_write(text[i]);
        put_cell(text[i]);
    }

    for (size_t i = col; i < SCREEN_COLS; i++) {
        history_row(first + row)[i] = (struct cell) { ' ', PRINT_COLOR_LIGHT_GRAY };
        draw_cell(row, i);
    }

    serial_write_str("\x1b[K");
    serial_move_to(column + cursor);
    col = column + cursor;
    draw_cursor();
    preempt_enable();
}

void print_scroll(int rows) {
    preempt_disable();
    size_t limit = HISTORY_ROWS - SCREEN_ROWS;
    if (limit > first) {
        limit = first;
    }

    int target = (int) scrolled + rows;
    if (target < 0) {
        target = 0;
    }

    set_scroll((size_t) target > limit ? limit : (size_t) target);
    draw_cursor();
    preempt_enable();
}

void print_status(const char *left, const char *right) {
    size_t left_length = str_len(left);
    size_t right_length = str_len(right);
    uint8_t status_color = PRINT_COLOR_WHITE | PRINT_COLOR_RED << 4;

    preempt_disable();
    for (size_t i = 0; i < SCREEN_COLS; i++) {
        char character = ' ';

        if (i >= 1 && i - 1 < left_length) {
            character = left[i - 1];
        } else if (i + right_length + 1 >= SCREEN_COLS && i < SCREEN_COLS - 1) {
            character = right[i + right_length + 1 - SCREEN_COLS];
        }

        vga[i] = (struct cell) { character, status_color };
    }
    preempt_enable();
}

void screen_begin(void) {
    preempt_disable();
    full_screen = true;
    draw_cursor();

    for (int r = 0; r < SCREEN_ROWS; r++) {
        for (int c = 0; c < SCREEN_COLS; c++) {
            screen_put(r, c, ' ', PRINT_COLOR_LIGHT_GRAY);
        }
    }
    preempt_enable();
}

void screen_put(int r, int c, char character, uint8_t cell_color) {
    if (r >= 0 && r < SCREEN_ROWS && c >= 0 && c < SCREEN_COLS) {
        vga[SCREEN_COLS * (r + 1) + c] = (struct cell) { character, cell_color };
    }
}

void screen_end(void) {
    preempt_disable();
    if (full_screen) {
        full_screen = false;
        draw_all();
        draw_cursor();
    }
    preempt_enable();
}
