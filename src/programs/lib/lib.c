#include "darkos.h"
#include "syscall.h"

// Where the kernel starts the program
asm (
    ".globl start\n"
    "start:\n"
    "    call main\n"
    "    movl %eax, %edi\n"
    "    call exit\n"
);

static int64_t syscall(uint64_t number, uint64_t a, uint64_t b, uint64_t c) {
    int64_t result;
    asm volatile ("int $49" : "=a"(result) : "a"(number), "D"(a), "S"(b), "d"(c) : "memory");
    return result;
}

void exit(int status) {
    syscall(SYSCALL_EXIT, status, 0, 0);
    __builtin_unreachable();
}

void sleep(uint32_t milliseconds) {
    syscall(SYSCALL_SLEEP, milliseconds, 0, 0);
}

uint64_t milliseconds(void) {
    return syscall(SYSCALL_TIME, 0, 0, 0);
}

int64_t file_read(const char *path, void *buffer, size_t size) {
    return syscall(SYSCALL_FILE_READ, (uint64_t) path, (uint64_t) buffer, size);
}

enum fs_status file_write(const char *path, const void *data, size_t length) {
    return -syscall(SYSCALL_FILE_WRITE, (uint64_t) path, (uint64_t) data, length);
}

int random_between(int low, int high) {
    static uint32_t state;

    if (!state) {
        state = (uint32_t) milliseconds() * 2654435761u | 1;
    }
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return low + (int) (state % (uint32_t) (high - low + 1));
}

// ---- Keyboard and speaker ---------------------------------------------------

int keyboard_read(void) {
    int64_t key = syscall(SYSCALL_READ_KEY, true, 0, 0);
    if (key < 0) {
        print_error("this needs the keyboard, so it can't run in the background\n");
        exit(1);
    }
    return key;
}

int keyboard_try_read(void) {
    int64_t key = syscall(SYSCALL_READ_KEY, false, 0, 0);
    return key < 0 ? 0 : key;
}

bool keyboard_is_down(int scancode) {
    return syscall(SYSCALL_KEY_IS_DOWN, scancode, 0, 0) > 0;
}

void speaker_on(uint32_t frequency) {
    syscall(SYSCALL_SOUND, frequency, 0, 0);
}

void speaker_off(void) {
    syscall(SYSCALL_SOUND, 0, 0, 0);
}

// ---- Printing ---------------------------------------------------------------

// Collects characters, because asking the kernel for each one would be slow
struct output {
    char text[128];
    size_t length;
    int number; // of the system call
};

static void flush(struct output *output) {
    syscall(output->number, (uint64_t) output->text, output->length, 0);
    output->length = 0;
}

static void emit(char character, void *context) {
    struct output *output = context;

    output->text[output->length++] = character;
    if (output->length == sizeof(output->text)) {
        flush(output);
    }
}

static void print_with(int number, const char *format, va_list args) {
    struct output output;

    output.length = 0;
    output.number = number;
    str_vformat(emit, &output, format, args);
    flush(&output);
}

void print_fmt(const char *format, ...) {
    va_list args;
    va_start(args, format);
    print_with(SYSCALL_PRINT, format, args);
    va_end(args);
}

void print_error(const char *format, ...) {
    va_list args;
    va_start(args, format);
    print_with(SYSCALL_PRINT_ERROR, format, args);
    va_end(args);
}

void print_str(const char *str) {
    syscall(SYSCALL_PRINT, (uint64_t) str, str_len(str), 0);
}

void print_char(char character) {
    syscall(SYSCALL_PRINT, (uint64_t) &character, 1, 0);
}

// ---- Full screen ------------------------------------------------------------

static struct cell screen[SCREEN_ROWS][SCREEN_COLS];

void screen_begin(void) {
    if (syscall(SYSCALL_SCREEN_BEGIN, 0, 0, 0) < 0) {
        print_error("this needs the screen, so it can't run in the background\n");
        exit(1);
    }
}

void screen_end(void) {
    syscall(SYSCALL_SCREEN_END, 0, 0, 0);
}

void screen_show(void) {
    syscall(SYSCALL_SCREEN_SHOW, (uint64_t) screen, 0, 0);
}

void screen_put(int row, int col, char character, uint8_t color) {
    if (row >= 0 && row < SCREEN_ROWS && col >= 0 && col < SCREEN_COLS) {
        screen[row][col] = (struct cell) { character, color };
    }
}

void screen_text(int row, int col, const char *text, uint8_t color) {
    for (; *text; text++) {
        screen_put(row, col++, *text, color);
    }
}

void screen_centered(int row, const char *text, uint8_t color) {
    screen_text(row, (SCREEN_COLS - (int) str_len(text)) / 2, text, color);
}

void screen_clear(void) {
    for (int row = 0; row < SCREEN_ROWS; row++) {
        for (int col = 0; col < SCREEN_COLS; col++) {
            screen_put(row, col, ' ', PRINT_COLOR_LIGHT_GRAY);
        }
    }
}

int screen_ask(const char *title, const char *const *lines, const char *keys) {
    speaker_off();
    screen_centered(6, title, PRINT_COLOR_LIGHT_RED);
    for (int i = 0; lines[i]; i++) {
        screen_centered(9 + i, lines[i], PRINT_COLOR_LIGHT_GRAY);
    }
    screen_show();

    while (true) {
        int key = keyboard_read();
        for (const char *option = keys; *option; option++) {
            if (key == *option) {
                return key;
            }
        }
        if (key == 'q' || key == KEY_ESCAPE) {
            return 'q';
        }
    }
}
