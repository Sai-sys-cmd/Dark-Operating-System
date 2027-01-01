#pragma once

#include <stdbool.h>
#include <stddef.h>

// Bytes that grow as needed. Start with { 0 }.
struct buffer {
    char *data;
    size_t length;
    size_t capacity;
    bool failed; // ran out of memory, so something is missing
};

void buffer_append(struct buffer *buffer, const void *data, size_t length);
void buffer_free(struct buffer *buffer);
