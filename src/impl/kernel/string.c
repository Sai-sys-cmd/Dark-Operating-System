#include "string.h"

void *memcpy(void *to, const void *from, size_t size) {
    void *start = to;
    asm volatile ("rep movsb" : "+D"(to), "+S"(from), "+c"(size) : : "memory");
    return start;
}

void *memmove(void *to, const void *from, size_t size) {
    if (to <= from || (char*) to >= (const char*) from + size) {
        return memcpy(to, from, size);
    }

    // They overlap, so copy from the end backwards
    char *target = to;
    const char *source = from;
    while (size--) {
        ((volatile char*) target)[size] = source[size];
    }
    return to;
}

void *memset(void *to, int value, size_t size) {
    void *start = to;
    asm volatile ("rep stosb" : "+D"(to), "+c"(size) : "a"(value) : "memory");
    return start;
}

int memcmp(const void *a, const void *b, size_t size) {
    const uint8_t *x = a;
    const uint8_t *y = b;

    for (size_t i = 0; i < size; i++) {
        if (x[i] != y[i]) {
            return x[i] - y[i];
        }
    }
    return 0;
}

size_t str_len(const char *str) {
    size_t length = 0;
    while (str[length]) {
        length++;
    }
    return length;
}

int str_compare(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (uint8_t) *a - (uint8_t) *b;
}

bool str_equal(const char *a, const char *b) {
    return str_compare(a, b) == 0;
}

bool str_starts_with(const char *str, const char *prefix) {
    while (*prefix) {
        if (*str++ != *prefix++) {
            return false;
        }
    }
    return true;
}

bool str_contains(const char *str, size_t length, const char *part) {
    size_t part_length = str_len(part);

    for (size_t i = 0; i + part_length <= length; i++) {
        if (memcmp(str + i, part, part_length) == 0) {
            return true;
        }
    }
    return false;
}

void str_copy(char *to, const char *from, size_t size) {
    size_t i = 0;
    while (i + 1 < size && from[i]) {
        to[i] = from[i];
        i++;
    }
    to[i] = '\0';
}

bool str_to_int(const char *str, int *result) {
    int value = 0;

    if (!*str) {
        return false;
    }

    for (; *str; str++) {
        if (*str < '0' || *str > '9' || value > (INT32_MAX - 9) / 10) {
            return false;
        }
        value = value * 10 + (*str - '0');
    }

    *result = value;
    return true;
}

void str_vformat(void (*emit)(char, void*), void *context, const char *format, va_list args) {
    for (; *format; format++) {
        if (*format != '%') {
            emit(*format, context);
            continue;
        }
        format++;

        bool left = false;
        char padding = ' ';
        int width = 0;
        bool is_long = false;

        for (; *format == '-' || *format == '0'; format++) {
            if (*format == '-') {
                left = true;
            } else {
                padding = '0';
            }
        }
        if (*format == '*') {
            width = va_arg(args, int);
            format++;
        }
        for (; *format >= '0' && *format <= '9'; format++) {
            width = width * 10 + (*format - '0');
        }
        for (; *format == 'l' || *format == 'z'; format++) {
            is_long = true;
        }

        char digits[21];
        const char *text = digits;
        size_t length = 0;
        bool negative = false;

        switch (*format) {
            case 'c':
                digits[0] = va_arg(args, int);
                length = 1;
                break;

            case 's':
                text = va_arg(args, const char*);
                length = str_len(text);
                break;

            case 'd':
            case 'u':
            case 'x': {
                uint64_t value;
                unsigned base = *format == 'x' ? 16 : 10;

                if (*format == 'd') {
                    int64_t number = is_long ? va_arg(args, int64_t) : va_arg(args, int);
                    negative = number < 0;
                    value = negative ? -(uint64_t) number : (uint64_t) number;
                } else {
                    value = is_long ? va_arg(args, uint64_t) : va_arg(args, unsigned);
                }

                // Digits come out last first, so fill the buffer from the end
                char *next = digits + sizeof(digits);
                do {
                    *--next = "0123456789abcdef"[value % base];
                    value /= base;
                } while (value);

                text = next;
                length = digits + sizeof(digits) - next;
                break;
            }

            case '%':
                digits[0] = '%';
                length = 1;
                break;

            default:
                return; // not a format we know, or the string ended early
        }

        int fill = width - (int) length - negative;

        if (negative && padding == '0') {
            emit('-', context);
        }
        for (; !left && fill > 0; fill--) {
            emit(padding, context);
        }
        if (negative && padding != '0') {
            emit('-', context);
        }
        for (size_t i = 0; i < length; i++) {
            emit(text[i], context);
        }
        for (; fill > 0; fill--) {
            emit(' ', context);
        }
    }
}

struct target {
    char *next;
    char *last;
};

static void emit_to_string(char character, void *context) {
    struct target *target = context;
    if (target->next < target->last) {
        *target->next++ = character;
    }
}

void str_format(char *to, size_t size, const char *format, ...) {
    struct target target = { to, to + size - 1 };
    va_list args;

    va_start(args, format);
    str_vformat(emit_to_string, &target, format, args);
    va_end(args);
    *target.next = '\0';
}
