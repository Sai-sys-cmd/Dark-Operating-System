#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The compiler generates calls to these four, so the names are fixed.
void *memcpy(void *to, const void *from, size_t size);
void *memmove(void *to, const void *from, size_t size);
void *memset(void *to, int value, size_t size);
int memcmp(const void *a, const void *b, size_t size);

size_t str_len(const char *str);
bool str_equal(const char *a, const char *b);
int str_compare(const char *a, const char *b);
bool str_starts_with(const char *str, const char *prefix);
bool str_contains(const char *str, size_t length, const char *part);
void str_copy(char *to, const char *from, size_t size); // always terminates
bool str_to_int(const char *str, int *result);

// Formats like printf, handing each character to `emit`
void str_vformat(void (*emit)(char, void*), void *context, const char *format, va_list args);
void str_format(char *to, size_t size, const char *format, ...) __attribute__((format(printf, 3, 4)));
